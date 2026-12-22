// Host-side tests for src/buzzer_repeat.hpp. Pure parts only: the repeat gate, the process-wide
// interval setter/getter and the default interval. No serial port, GStreamer or DeepStream is touched;
// the gate clock is injected as milliseconds.
//
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -pthread -o /tmp/test_buzzer_repeat tests/test_buzzer_repeat.cpp && /tmp/test_buzzer_repeat
//
// Do not compile with -DNDEBUG: the asserts below would be compiled out.

#include <cassert>
#include <cstdio>
#include <stdexcept>
#include <vector>
#include "../src/buzzer_repeat.hpp"

// Returns true when fn throws std::invalid_argument.
template <typename Fn>
static bool throws_invalid_argument(Fn fn) {
    try {
        fn();
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

static void test_first_allow_is_true() {
    BuzzerRepeatGate g;
    assert(g.allow(1, 10, 0, 5000) == true);
}

static void test_second_inside_interval_is_false() {
    BuzzerRepeatGate g;
    assert(g.allow(1, 10, 0, 5000) == true);
    assert(g.allow(1, 10, 4999, 5000) == false);
}

static void test_exactly_at_interval_is_true() {
    BuzzerRepeatGate g;
    assert(g.allow(1, 10, 0, 5000) == true);
    assert(g.allow(1, 10, 5000, 5000) == true);
}

static void test_false_does_not_move_the_clock() {
    BuzzerRepeatGate g;
    assert(g.allow(1, 10, 0, 5000) == true);
    assert(g.allow(1, 10, 3000, 5000) == false);  // blocked: last allowed stays at 0
    assert(g.allow(1, 10, 5000, 5000) == true);   // 5000 - 0 >= 5000
}

static void test_cameras_are_independent() {
    BuzzerRepeatGate g;
    assert(g.allow(1, 10, 0, 5000) == true);
    assert(g.allow(2, 10, 0, 5000) == true);      // other camera, same code: its own key
    assert(g.allow(1, 10, 1000, 5000) == false);
    assert(g.allow(2, 10, 1000, 5000) == false);
}

static void test_codes_are_independent() {
    BuzzerRepeatGate g;
    assert(g.allow(1, 10, 0, 5000) == true);
    assert(g.allow(1, 11, 0, 5000) == true);      // other code, same camera: its own key
    assert(g.allow(1, 10, 100, 5000) == false);
    assert(g.allow(1, 11, 100, 5000) == false);
}

static void test_frame_rate_calls_sound_only_every_interval() {
    // Detections arrive every 40 ms for 12 s. Sounds must be at 0, 5 s and 10 s only.
    BuzzerRepeatGate g;
    std::vector<long long> sounds;
    for (long long t = 0; t <= 12000; t += 40) {
        if (g.allow(1, 10, t, 5000)) sounds.push_back(t);
    }
    assert(sounds.size() == 3);
    assert(sounds[0] == 0);
    assert(sounds[1] == 5000);
    assert(sounds[2] == 10000);
}

static void test_repeat_seconds_default_and_setter() {
    // Default is 5 s. Runs first: the process-wide value must not have been changed yet.
    assert(buzzer_repeat_seconds() == 5);

    set_buzzer_repeat_seconds(7);
    assert(buzzer_repeat_seconds() == 7);

    // Below the minimum of 2 is rejected and the stored value stays unchanged.
    assert(throws_invalid_argument([] { set_buzzer_repeat_seconds(1); }));
    assert(buzzer_repeat_seconds() == 7);

    set_buzzer_repeat_seconds(2);
    assert(buzzer_repeat_seconds() == 2);

    set_buzzer_repeat_seconds(5);
    assert(buzzer_repeat_seconds() == 5);
}

static void test_allow_now_uses_the_shared_gate_and_configured_interval() {
    // Camera 9001 is used only here, so the shared instance has no earlier state for it.
    assert(buzzer_repeat_allow_now(9001, 10) == true);   // first time for this key
    assert(buzzer_repeat_allow_now(9001, 10) == false);  // well inside the 5 s default interval
}

int main() {
    test_first_allow_is_true();
    test_second_inside_interval_is_false();
    test_exactly_at_interval_is_true();
    test_false_does_not_move_the_clock();
    test_cameras_are_independent();
    test_codes_are_independent();
    test_frame_rate_calls_sound_only_every_interval();
    test_repeat_seconds_default_and_setter();
    test_allow_now_uses_the_shared_gate_and_configured_interval();
    std::printf("test_buzzer_repeat: all tests passed\n");
    return 0;
}
