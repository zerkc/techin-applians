#ifndef BUZZER_HPP
#define BUZZER_HPP

// Buzzer notifier for the Arduino Nano buzzer (firmware/buzzer_nano/buzzer_nano.ino).
//
// Pure parts (no serial, no GStreamer, no curl): buzzer_byte() and BuzzerRetryQueue.
// The POSIX serial parts (BuzzerNotifier::start and its worker) are compiled on Linux only,
// so this header still compiles on macOS for host tests. On other platforms start() logs and stays off.
//
// Cloud event code -> byte written to the Nano:
//   10 -> '1' (no helmet), 11 -> '2' (short sleeves), 5 -> '3' (column obstructed).
//   Every other code is silent and returns '\0'.
//
// Retry queue (dead-letter style):
//   - at most 3 attempts in total per notification
//   - a notification older than 5 s is dropped and never retried
//   - a failed notification waits about 1 s before its next attempt
//   - a notification waiting for its retry never blocks newer ones
//   - the clock is injected as milliseconds, so tests do not sleep
//
// Serial I/O (Linux):
//   - the port is tried once in start(): O_WRONLY | O_NOCTTY | O_NONBLOCK, termios 9600 8N1 raw.
//     A failure there is logged and does not stop the worker
//   - after that the port is opened lazily, only when a notification is due (no idle polling)
//   - a failed open counts as a failed attempt of that notification, like a failed write
//   - the Nano resets when the port opens (DTR), so the first write waits 2 s after every open
//   - a failed write closes the port; the next attempt reopens it
//   - a worker thread drains the queue, so notify() never blocks the DeepStream probe thread
//
// The shared alert cooldown in send_cooldown.hpp gates notify(): the probe calls notify() only
// after alert_cooldown().allow_now(...) succeeds, so the buzzer and the cloud share one window.

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstring>
#include <deque>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>

#if defined(__linux__)
#include <cerrno>
#include <fcntl.h>
#include <termios.h>
#include <unistd.h>
#endif

// Maximum delivery attempts per notification (the first try counts).
const int kBuzzerMaxAttempts = 3;
// A notification older than this (milliseconds since it was enqueued) is dropped.
const long long kBuzzerRetentionMs = 5000;
// Minimum time between two attempts of the same notification.
const long long kBuzzerRetrySpacingMs = 1000;
// Wait after every open before the first write: the Nano resets on DTR.
const long long kBuzzerWarmupMs = 2000;

// Maps a cloud event code to the byte for the Nano. Returns '\0' when the code does not sound.
inline char buzzer_byte(int cloud_code) {
    switch (cloud_code) {
        case 10: return '1';
        case 11: return '2';
        case 5:  return '3';
        default: return '\0';
    }
}

// Time the Nano is busy after it receives `byte`, in milliseconds. Returns 0 for any other byte.
// Why this exists: the Nano firmware (firmware/buzzer_nano/buzzer_nano.ino) blocks in delay() while a pattern
// plays, and then flushes its serial input. A byte received during a pattern is discarded, so the writer must
// wait this long before the next byte. The values are the firmware pattern lengths (1570, 1320 and 1380 ms)
// plus a small margin.
inline long long buzzer_pattern_ms(char byte) {
    switch (byte) {
        case '1': return 1750;
        case '2': return 1500;
        case '3': return 1550;
        default:  return 0;
    }
}

// Tracks when the Nano is free again, so the writer never sends a byte while a pattern is still playing.
// Pure: the clock is injected in milliseconds. Not thread-safe: the single worker thread is the only user.
class BuzzerPacer {
public:
    BuzzerPacer() : busy_until_ms_(0) {}

    // Records a successful write of `byte` at now_ms: the Nano is busy for buzzer_pattern_ms(byte).
    void wrote(char byte, long long now_ms) {
        busy_until_ms_ = now_ms + buzzer_pattern_ms(byte);
    }

    // Milliseconds left before the next byte may be written. 0 when free; never negative.
    long long wait_ms(long long now_ms) const {
        long long left = busy_until_ms_ - now_ms;
        return left > 0 ? left : 0;
    }

private:
    long long busy_until_ms_;
};

struct BuzzerEntry {
    char byte;               // byte to write to the Nano
    long long enqueued_ms;   // clock value when the notification was enqueued
    int attempts;            // attempts handed out so far (0 = never tried)
    long long last_attempt_ms;  // clock value of the last attempt (valid when attempts > 0)
};

// Thread-safe queue of pending buzzer notifications. Every method takes the current time explicitly.
class BuzzerRetryQueue {
public:
    // Adds a new notification that is due immediately.
    void push(char byte, long long now_ms) {
        BuzzerEntry e;
        e.byte = byte;
        e.enqueued_ms = now_ms;
        e.attempts = 0;
        e.last_attempt_ms = 0;
        std::lock_guard<std::mutex> lock(mtx_);
        entries_.push_back(e);
    }

    // Drops expired entries, then hands out the oldest entry that may be attempted now.
    // The entry leaves the queue and its attempt counter is incremented. The caller reports
    // a failed attempt with requeue_failed(); a successful attempt needs no call.
    bool take_due(long long now_ms, BuzzerEntry& out) {
        std::lock_guard<std::mutex> lock(mtx_);
        drop_expired_locked(now_ms);
        for (std::deque<BuzzerEntry>::iterator it = entries_.begin(); it != entries_.end(); ++it) {
            bool due = it->attempts == 0 || (now_ms - it->last_attempt_ms) >= kBuzzerRetrySpacingMs;
            if (!due) continue;
            out = *it;
            out.attempts += 1;
            out.last_attempt_ms = now_ms;
            entries_.erase(it);
            return true;
        }
        return false;
    }

    // Puts back an entry whose attempt failed. Returns true when it was requeued for another
    // attempt, false when it was dropped: no attempts left, or older than the retention window.
    bool requeue_failed(const BuzzerEntry& failed, long long now_ms) {
        if (failed.attempts >= kBuzzerMaxAttempts) return false;
        if ((now_ms - failed.enqueued_ms) > kBuzzerRetentionMs) return false;

        std::lock_guard<std::mutex> lock(mtx_);
        // Keep the queue ordered by enqueue time, so the oldest notification is tried first.
        std::deque<BuzzerEntry>::iterator it = entries_.begin();
        while (it != entries_.end() && it->enqueued_ms <= failed.enqueued_ms) ++it;
        entries_.insert(it, failed);
        return true;
    }

    // Drops every entry older than the retention window. Returns how many were removed.
    std::size_t drop_expired(long long now_ms) {
        std::lock_guard<std::mutex> lock(mtx_);
        std::size_t before = entries_.size();
        drop_expired_locked(now_ms);
        return before - entries_.size();
    }

    std::size_t size() const {
        std::lock_guard<std::mutex> lock(mtx_);
        return entries_.size();
    }

private:
    // Caller must hold mtx_.
    void drop_expired_locked(long long now_ms) {
        std::deque<BuzzerEntry>::iterator it = entries_.begin();
        while (it != entries_.end()) {
            if ((now_ms - it->enqueued_ms) > kBuzzerRetentionMs) {
                it = entries_.erase(it);
            } else {
                ++it;
            }
        }
    }

    mutable std::mutex mtx_;
    std::deque<BuzzerEntry> entries_;
};

// Process-wide notifier. Off until start() is called with the feature enabled.
class BuzzerNotifier {
public:
    BuzzerNotifier() : enabled_(false), stop_(false) {
#if defined(__linux__)
        fd_ = -1;
        ready_at_ms_ = 0;
        open_failure_logged_ = false;
#endif
    }

    ~BuzzerNotifier() { stop(); }

    BuzzerNotifier(const BuzzerNotifier&) = delete;
    BuzzerNotifier& operator=(const BuzzerNotifier&) = delete;

    bool enabled() const { return enabled_.load(); }

    // Tries the port once (the startup diagnostic) and starts the worker thread. Called only when BUZZER_ENABLED is on.
    // A failed open here does not disable the worker: the port is opened lazily when a notification is due.
    // Without a usable serial API (non-Linux) it logs one line and stays off: no port, no thread.
    void start(const std::string& device) {
#if defined(__linux__)
        if (enabled_.load()) return;
        device_ = device;
        stop_.store(false);
        // A failed open is logged by open_port(); the worker tries again when a notification is due.
        open_port();
        enabled_.store(true);
        worker_ = std::thread(&BuzzerNotifier::worker_loop, this);
#else
        (void)device;
        std::cout << "[BUZZER] serial output needs Linux: buzzer stays off" << std::endl;
#endif
    }

    // Stops the worker and closes the port. Safe to call more than once.
    void stop() {
        {
            std::lock_guard<std::mutex> lock(wake_mtx_);
            stop_.store(true);
        }
        wake_cv_.notify_all();
        if (worker_.joinable()) worker_.join();
        close_fd();
    }

    // Cheap and non-blocking: maps the cloud code and queues the byte. Silent codes and a disabled notifier do nothing.
    void notify(int cloud_code) {
        if (!enabled_.load()) return;
        char byte = buzzer_byte(cloud_code);
        if (byte == '\0') return;
        queue_.push(byte, now_ms());
        {
            std::lock_guard<std::mutex> lock(wake_mtx_);
        }
        wake_cv_.notify_one();
    }

    std::size_t pending() const { return queue_.size(); }

private:
    static long long now_ms() {
        return std::chrono::duration_cast<std::chrono::milliseconds>(
                   std::chrono::steady_clock::now().time_since_epoch())
            .count();
    }

    // Sleeps up to `ms`, returning early when stop() is requested.
    void pause(long long ms) {
        std::unique_lock<std::mutex> lock(wake_mtx_);
        wake_cv_.wait_for(lock, std::chrono::milliseconds(ms), [this]() { return stop_.load(); });
    }

#if defined(__linux__)
    // Opens and configures the port. Logs the first failure of a streak only, so a missing device does not flood the log.
    bool open_port() {
        int fd = ::open(device_.c_str(), O_WRONLY | O_NOCTTY | O_NONBLOCK);
        if (fd < 0) {
            if (!open_failure_logged_) {
                std::cout << "[BUZZER] open " << device_ << " failed: " << std::strerror(errno) << std::endl;
                open_failure_logged_ = true;
            }
            return false;
        }

        struct termios tio;
        if (tcgetattr(fd, &tio) != 0) {
            ::close(fd);
            return false;
        }
        cfmakeraw(&tio);
        cfsetispeed(&tio, B9600);
        cfsetospeed(&tio, B9600);
        tio.c_cflag &= ~(CSIZE | PARENB | CSTOPB | CRTSCTS);
        tio.c_cflag |= CS8 | CLOCAL | CREAD;
        if (tcsetattr(fd, TCSANOW, &tio) != 0) {
            ::close(fd);
            return false;
        }

        fd_ = fd;
        ready_at_ms_ = now_ms() + kBuzzerWarmupMs;
        open_failure_logged_ = false;
        std::cout << "[BUZZER] opened " << device_ << " at 9600 8N1" << std::endl;
        return true;
    }



    // One byte per call. Any short write or error counts as a failure.
    bool write_byte(char byte) {
        ssize_t n = ::write(fd_, &byte, 1);
        return n == 1;
    }

    // Puts a failed notification back for another attempt, or logs that it was dropped.
    void requeue_or_drop(const BuzzerEntry& entry) {
        if (queue_.requeue_failed(entry, now_ms())) return;
        std::cout << "[BUZZER] notification dropped after " << entry.attempts << " attempt(s)" << std::endl;
    }

    // Worker thread: the only user of fd_, so the port needs no lock.
    // Idle means no open attempts: the port is opened only when a due notification needs it.
    void worker_loop() {
        while (!stop_.load()) {
            BuzzerEntry entry;
            if (!queue_.take_due(now_ms(), entry)) {
                pause(50);
                continue;
            }

            if (fd_ < 0 && !open_port()) {
                // The failed open is this notification's attempt: requeue it or drop it.
                requeue_or_drop(entry);
                continue;
            }

            // Any open, including the one in start(), starts a warmup: wait it out before writing.
            long long now = now_ms();
            if (now < ready_at_ms_) pause(ready_at_ms_ - now);

            if (write_byte(entry.byte)) continue;

            // Write failed: close so the next attempt reopens the port, then requeue or drop the notification.
            std::cout << "[BUZZER] write failed on " << device_ << " (attempt " << entry.attempts << " of "
                      << kBuzzerMaxAttempts << ")" << std::endl;
            close_fd();
            requeue_or_drop(entry);
        }
    }
#endif

    // Closes the port if it is open. Every platform may call it; only Linux ever opens one.
    void close_fd() {
#if defined(__linux__)
        if (fd_ >= 0) {
            ::close(fd_);
            fd_ = -1;
        }
#endif
    }

    std::atomic<bool> enabled_;
    std::atomic<bool> stop_;
    BuzzerRetryQueue queue_;
    std::mutex wake_mtx_;
    std::condition_variable wake_cv_;
    std::thread worker_;
    std::string device_;
#if defined(__linux__)
    int fd_;                     // -1 when closed; touched only by start()/stop() and the worker
    long long ready_at_ms_;      // earliest steady-clock ms for the first write after an open
    bool open_failure_logged_;
#endif
};

// The one notifier shared by the PPE path, the column path and main. Off until main calls start().
inline BuzzerNotifier& buzzer_notifier() {
    static BuzzerNotifier instance;
    return instance;
}

#endif  // BUZZER_HPP
