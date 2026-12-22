// Host-side tests for src/buzzer.hpp. Pure parts only: the cloud-code byte map and the retry queue.
// No serial port, GStreamer or DeepStream is touched; the clock is injected as milliseconds.
//
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -pthread -o /tmp/t_buzzer tests/test_buzzer.cpp && /tmp/t_buzzer
//
// Do not compile with -DNDEBUG: the asserts below would be compiled out.

#include <atomic>
#include <cassert>
#include <cstddef>
#include <thread>
#include <vector>
#include "../src/buzzer.hpp"

int main() {
    // ---- buzzer_byte: only 10, 11 and 5 sound ----
    assert(buzzer_byte(10) == '1');
    assert(buzzer_byte(11) == '2');
    assert(buzzer_byte(5) == '3');
    {
        const int silent[] = {0, 1, 4, 6, 9, 12, 20, 21, 100, -1};
        for (std::size_t i = 0; i < sizeof(silent) / sizeof(silent[0]); ++i) {
            assert(buzzer_byte(silent[i]) == '\0');
        }
    }

    // ---- buzzer_pattern_ms: how long the Nano is busy after each byte ----
    assert(buzzer_pattern_ms('1') == 1750);
    assert(buzzer_pattern_ms('2') == 1500);
    assert(buzzer_pattern_ms('3') == 1550);
    assert(buzzer_pattern_ms('\0') == 0);
    assert(buzzer_pattern_ms('4') == 0);
    assert(buzzer_pattern_ms('x') == 0);

    // ---- BuzzerPacer: free at start, busy for the pattern length after a write ----
    {
        BuzzerPacer p;
        assert(p.wait_ms(0) == 0);
        assert(p.wait_ms(123456) == 0);
    }
    {
        BuzzerPacer p;
        p.wrote('1', 1000);
        assert(p.wait_ms(1000) == 1750);
        assert(p.wait_ms(2000) == 750);   // counts down
        assert(p.wait_ms(2750) == 0);     // exactly free at the end of the pattern
        assert(p.wait_ms(9999) == 0);     // never negative
    }
    {
        // A second write restarts the busy window from its own time.
        BuzzerPacer p;
        p.wrote('1', 0);                  // busy until 1750
        p.wrote('2', 1000);               // busy until 1000 + 1500 = 2500
        assert(p.wait_ms(1000) == 1500);
        assert(p.wait_ms(2500) == 0);
    }
    {
        // Unknown byte: no busy time.
        BuzzerPacer p;
        p.wrote('\0', 500);
        assert(p.wait_ms(500) == 0);
    }

    // ---- Success: a delivered entry is removed and never handed out again ----
    {
        BuzzerRetryQueue q;
        q.push('1', 0);
        BuzzerEntry e;
        assert(q.take_due(0, e) == true);
        assert(e.byte == '1');
        assert(e.attempts == 1);
        // No requeue_failed() call means success: the entry is gone.
        assert(q.size() == 0);
        assert(q.take_due(1500, e) == false);
    }

    // ---- Failure: up to 3 attempts in total, spaced about 1 s apart ----
    {
        BuzzerRetryQueue q;
        q.push('2', 0);
        BuzzerEntry e;
        assert(q.take_due(0, e) && e.attempts == 1);
        assert(q.requeue_failed(e, 0) == true);      // attempt 1 failed, 2 left
        assert(q.take_due(500, e) == false);          // spacing not elapsed
        assert(q.take_due(1000, e) && e.attempts == 2);
        assert(q.requeue_failed(e, 1000) == true);   // attempt 2 failed, 1 left
        assert(q.take_due(1500, e) == false);
        assert(q.take_due(2000, e) && e.attempts == 3);
        assert(q.requeue_failed(e, 2000) == false);  // attempt 3 failed: dropped
        assert(q.size() == 0);
        assert(q.take_due(3000, e) == false);        // never retried again
        assert(q.take_due(60000, e) == false);
    }

    // ---- Retention: an entry older than 5 s is dropped and never retried ----
    {
        BuzzerRetryQueue q;
        q.push('3', 0);
        BuzzerEntry e;
        assert(q.take_due(5001, e) == false);        // older than 5 s: dropped
        assert(q.size() == 0);
        assert(q.take_due(6000, e) == false);
    }
    {
        // Exactly 5 s old is still within retention.
        BuzzerRetryQueue q;
        q.push('3', 10000);
        BuzzerEntry e;
        assert(q.take_due(15000, e) == true);
        assert(e.byte == '3');
    }
    {
        // A failing entry that ages out while waiting for its retry is dropped, not retried.
        BuzzerRetryQueue q;
        q.push('1', 0);
        BuzzerEntry e;
        assert(q.take_due(0, e) == true);
        assert(q.requeue_failed(e, 0) == true);
        assert(q.take_due(4000, e) == true);         // second attempt at 4 s: still valid
        assert(q.requeue_failed(e, 4000) == true);   // 4 s old: one attempt left, requeued
        assert(q.take_due(5500, e) == false);        // 5.5 s old: dropped before its retry
        assert(q.size() == 0);
        assert(q.take_due(9000, e) == false);
    }
    {
        // Requeueing an entry that is already older than 5 s drops it.
        BuzzerRetryQueue q;
        q.push('2', 0);
        BuzzerEntry e;
        assert(q.take_due(0, e) == true);
        assert(q.requeue_failed(e, 5001) == false);
        assert(q.size() == 0);
    }

    // ---- drop_expired: removes entries older than 5 s, keeps the rest, returns the count ----
    {
        // Empty queue returns 0.
        BuzzerRetryQueue q;
        assert(q.drop_expired(10000) == 0);
        assert(q.size() == 0);
    }
    {
        // Exactly 5000 ms old is kept (retention is inclusive).
        BuzzerRetryQueue q;
        q.push('1', 0);
        assert(q.drop_expired(5000) == 0);
        assert(q.size() == 1);
    }
    {
        // 5001 ms old is removed.
        BuzzerRetryQueue q;
        q.push('1', 0);
        assert(q.drop_expired(5001) == 1);
        assert(q.size() == 0);
    }
    {
        // Removes every expired entry, returns the count, leaves newer entries untouched.
        BuzzerRetryQueue q;
        q.push('1', 0);       // 6000 ms old at now=6000: expired
        q.push('2', 500);     // 5500 ms old: expired
        q.push('3', 1000);    // 5000 ms old: kept
        q.push('1', 4000);    // 2000 ms old: kept
        assert(q.drop_expired(6000) == 2);
        assert(q.size() == 2);
        BuzzerEntry e;
        assert(q.take_due(6000, e) && e.byte == '3');
        assert(q.take_due(6000, e) && e.byte == '1');
        assert(q.size() == 0);
    }
    {
        // Nothing expired: returns 0 and keeps everything.
        BuzzerRetryQueue q;
        q.push('2', 1000);
        q.push('3', 2000);
        assert(q.drop_expired(3000) == 0);
        assert(q.size() == 2);
    }

    // ---- Isolation: a failing entry waiting for its retry does not block newer ones ----
    {
        BuzzerRetryQueue q;
        q.push('1', 0);
        BuzzerEntry e;
        assert(q.take_due(0, e) && e.byte == '1');
        assert(q.requeue_failed(e, 0) == true);
        q.push('2', 100);
        assert(q.take_due(100, e) == true);
        assert(e.byte == '2');                       // newer entry served first
        assert(q.take_due(500, e) == false);         // '1' still waiting for its spacing
        assert(q.take_due(1000, e) == true);
        assert(e.byte == '1' && e.attempts == 2);
    }

    // ---- Thread safety: concurrent producers and a consumer lose no entry ----
    {
        BuzzerRetryQueue q;
        constexpr int producers = 4;
        constexpr int per_producer = 250;
        constexpr int total = producers * per_producer;

        std::vector<std::thread> threads;
        for (int p = 0; p < producers; ++p) {
            threads.emplace_back([&q]() {
                for (int i = 0; i < per_producer; ++i) q.push('1', 0);
            });
        }

        std::atomic<int> delivered(0);
        std::thread consumer([&q, &delivered]() {
            BuzzerEntry e;
            long long spins = 0;
            while (delivered.load() < total && spins < 50000000LL) {
                if (q.take_due(0, e)) {
                    delivered.fetch_add(1);
                }
                ++spins;
            }
        });

        for (std::size_t i = 0; i < threads.size(); ++i) threads[i].join();
        consumer.join();
        assert(delivered.load() == total);
        assert(q.size() == 0);
    }

    // ---- BuzzerNotifier: disabled by default, so notify() queues nothing ----
    {
        BuzzerNotifier n;
        assert(n.enabled() == false);
        n.notify(10);
        n.notify(5);
        assert(n.pending() == 0);
    }

    return 0;
}
