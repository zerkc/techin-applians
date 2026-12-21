// Host-side tests for src/camera_watchdog.hpp. Pure logic: the clock is injected as
// long long milliseconds, so no GStreamer, DeepStream or real time is involved.
//
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -pthread -o /tmp/test_camera_watchdog tests/test_camera_watchdog.cpp && /tmp/test_camera_watchdog
//
// Do not compile with -DNDEBUG: the asserts below would be compiled out.

#include <cassert>
#include <cstdio>
#include <thread>
#include <vector>
#include "../src/camera_watchdog.hpp"

using CameraWatchdog = watchdog::CameraWatchdog;
typedef CameraWatchdog::Decision Decision;

static bool is_none(const Decision& d) { return d.action == Decision::kNone; }
static bool is_restart(const Decision& d, int camera) {
    return d.action == Decision::kRestart && d.camera == camera;
}
static bool is_giveup(const Decision& d) { return d.action == Decision::kGiveUp; }

static void test_no_decision_while_frames_keep_arriving() {
    CameraWatchdog wd(2, 15000, 300000, 0);
    for (long long t = 1000; t <= 120000; t += 1000) {
        wd.on_frame(0, t);
        wd.on_frame(1, t);
        assert(is_none(wd.check(t)));
    }
}

static void test_restart_after_stall() {
    CameraWatchdog wd(2, 15000, 300000, 0);
    for (long long t = 1000; t < 15000; t += 1000) {
        wd.on_frame(1, t);
        assert(is_none(wd.check(t)));
    }
    wd.on_frame(1, 15000);
    assert(is_restart(wd.check(15000), 0));  // camera 0 never produced a frame
}

static void test_only_the_stalled_camera_restarts() {
    CameraWatchdog wd(2, 1000, 0, 0);
    for (long long t = 500; t <= 10000; t += 500) {
        wd.on_frame(1, t);  // camera 1 stays healthy
        Decision d = wd.check(t);
        if (d.action == Decision::kRestart) {
            assert(d.camera == 0);
            wd.on_restart(0, t);
        } else {
            assert(is_none(d));
        }
    }
}

static void test_backoff_grows_and_is_capped_at_8x() {
    // stall = 1000: restarts of camera 0 are due 1000, 2000, 4000, 8000, 8000... ms after the previous one.
    CameraWatchdog wd(2, 1000, 0, 0);
    const long long restart_times[] = {1000, 3000, 7000, 15000, 23000, 31000};
    const int n = sizeof(restart_times) / sizeof(restart_times[0]);
    long long prev = 0;
    for (int i = 0; i < n; ++i) {
        long long t = restart_times[i];
        for (long long s = prev + 1; s < t; s += 250) {
            wd.on_frame(1, s);
            assert(is_none(wd.check(s)));  // no restart before the backoff expires
        }
        wd.on_frame(1, t);
        assert(is_restart(wd.check(t), 0));
        wd.on_restart(0, t);
        prev = t;
    }
}

static void test_frame_resets_backoff() {
    CameraWatchdog wd(1, 1000, 0, 0);
    assert(is_restart(wd.check(1000), 0));
    wd.on_restart(0, 1000);
    assert(is_restart(wd.check(3000), 0));  // second restart waits 2000 ms
    wd.on_restart(0, 3000);

    wd.on_frame(0, 3500);  // the camera recovers: restart count goes back to 0
    assert(is_none(wd.check(4499)));
    assert(is_restart(wd.check(4500), 0));  // next stall is 1000 ms again, not 4000 ms
}

static void test_giveup_after_giveup_ms_with_no_frames_anywhere() {
    // Stall is long enough that no restart is due before give-up.
    CameraWatchdog wd(2, 100000, 5000, 0);
    assert(is_none(wd.check(4999)));
    assert(is_giveup(wd.check(5000)));
}

static void test_giveup_disabled_when_zero() {
    CameraWatchdog wd(2, 1000, 0, 0);
    Decision d = wd.check(10000000);
    assert(d.action != Decision::kGiveUp);
    assert(d.action == Decision::kRestart);  // stalled cameras are still restarted
}

static void test_giveup_wins_over_restart() {
    CameraWatchdog wd(2, 1000, 5000, 0);  // restart is already due at 1000 ms
    assert(is_giveup(wd.check(5000)));
}

static void test_giveup_uses_most_recent_frame_across_cameras() {
    CameraWatchdog wd(2, 100000, 5000, 0);
    wd.on_frame(0, 4000);  // camera 0 is alive, camera 1 is silent
    assert(is_none(wd.check(8999)));
    assert(is_giveup(wd.check(9000)));
}

static void test_restart_does_not_count_as_a_frame_for_giveup() {
    CameraWatchdog wd(1, 1000, 5000, 0);
    wd.on_restart(0, 1000);
    wd.on_restart(0, 2000);
    assert(is_giveup(wd.check(5000)));  // restarts are not frames: give-up still counts from start
}

static void test_out_of_range_cameras_are_ignored() {
    CameraWatchdog wd(2, 1000, 0, 0);
    wd.on_frame(-1, 500);
    wd.on_frame(2, 500);
    wd.on_frame(7, 500);
    wd.on_restart(-1, 500);
    wd.on_restart(2, 500);
    Decision d = wd.check(1000);
    assert(is_restart(d, 0));  // as if nothing was reported: camera 0 is due, camera 1 too
}

static void test_initial_clock_starts_at_start_ms() {
    CameraWatchdog wd(1, 1000, 0, 5000);
    assert(is_none(wd.check(5999)));
    assert(is_restart(wd.check(6000), 0));

    CameraWatchdog gw(1, 100000, 3000, 5000);
    assert(is_none(gw.check(7999)));
    assert(is_giveup(gw.check(8000)));
}

static void test_on_frame_is_thread_safe_with_check() {
    CameraWatchdog wd(4, 1000000, 0, 0);
    std::vector<std::thread> workers;
    for (int c = 0; c < 4; ++c) {
        workers.push_back(std::thread([&wd, c] {
            for (long long t = 1; t <= 20000; ++t) wd.on_frame(c, t);
        }));
    }
    for (long long t = 1; t <= 20000; ++t) wd.check(t);  // main-thread tick while frames arrive
    for (std::thread& w : workers) w.join();
    assert(is_none(wd.check(20000)));
}

int main() {
    test_no_decision_while_frames_keep_arriving();
    test_restart_after_stall();
    test_only_the_stalled_camera_restarts();
    test_backoff_grows_and_is_capped_at_8x();
    test_frame_resets_backoff();
    test_giveup_after_giveup_ms_with_no_frames_anywhere();
    test_giveup_disabled_when_zero();
    test_giveup_wins_over_restart();
    test_giveup_uses_most_recent_frame_across_cameras();
    test_restart_does_not_count_as_a_frame_for_giveup();
    test_out_of_range_cameras_are_ignored();
    test_initial_clock_starts_at_start_ms();
    test_on_frame_is_thread_safe_with_check();
    std::printf("test_camera_watchdog: all tests passed\n");
    return 0;
}
