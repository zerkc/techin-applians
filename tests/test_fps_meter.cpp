// Host-side tests for src/fps_meter.hpp. No DeepStream, GStreamer or GLib dependencies.
//
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -o /tmp/test_fps_meter tests/test_fps_meter.cpp && /tmp/test_fps_meter
//
// Do not compile with -DNDEBUG: the asserts below would be compiled out.

#include <cassert>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>
#include "../src/fps_meter.hpp"

using fpsmeter::FpsMeter;

static void test_rate_from_count_and_elapsed() {
    assert(fpsmeter::rate_fps(25, 1.0) == 25.0);
    assert(fpsmeter::rate_fps(50, 2.0) == 25.0);
    assert(fpsmeter::rate_fps(3, 2.0) == 1.5);
}

static void test_rate_zero_input_and_zero_elapsed() {
    assert(fpsmeter::rate_fps(0, 1.0) == 0.0);
    assert(fpsmeter::rate_fps(10, 0.0) == 0.0);   // no division by zero
    assert(fpsmeter::rate_fps(10, -1.0) == 0.0);  // negative elapsed is treated as no window
}

static void test_warn_boundary_is_below_90_percent() {
    assert(fpsmeter::is_warn(10, 8));    // 80% -> WARN
    assert(!fpsmeter::is_warn(10, 9));   // exactly 90% -> no WARN
    assert(fpsmeter::is_warn(25, 22));   // 88% -> WARN
    assert(!fpsmeter::is_warn(25, 23));  // 92% -> no WARN
    assert(!fpsmeter::is_warn(10, 10));  // out above in -> no WARN
}

static void test_warn_requires_input() {
    assert(!fpsmeter::is_warn(0, 0));    // zero input: no WARN
    assert(!fpsmeter::is_warn(0, 5));    // zero input with output: no WARN
    assert(fpsmeter::is_warn(5, 0));     // input but no output: WARN
}

static void test_average_ms_zero_samples() {
    assert(fpsmeter::average_ms(0, 0) == 0.0);
    assert(fpsmeter::average_ms(5000000, 0) == 0.0);  // total without samples: no division by zero
    assert(fpsmeter::average_ms(22000000, 2) == 11.0);
}

static void test_report_per_camera_and_warn() {
    FpsMeter meter(2);
    for (int i = 0; i < 25; ++i) { meter.tick_in(0); meter.tick_in(1); }
    for (int i = 0; i < 24; ++i) meter.tick_out(0);
    for (int i = 0; i < 14; ++i) meter.tick_out(1);
    meter.add_probe_ns(11200000);  // 11.2 ms

    std::string line = meter.report(1.0);
    assert(line == "[BENCH] cam1 in=25.0 out=24.0 | cam2 in=25.0 out=14.0 WARN | probe_ms=11.2");
}

static void test_report_resets_between_windows() {
    FpsMeter meter(1);
    for (int i = 0; i < 30; ++i) { meter.tick_in(0); meter.tick_out(0); }
    meter.add_probe_ns(4000000);
    std::string first = meter.report(1.0);
    assert(first == "[BENCH] cam1 in=30.0 out=30.0 | probe_ms=4.0");

    std::string second = meter.report(1.0);
    assert(second == "[BENCH] cam1 in=0.0 out=0.0 | probe_ms=0.0");
}

static void test_report_uses_given_elapsed_window() {
    FpsMeter meter(1);
    for (int i = 0; i < 50; ++i) { meter.tick_in(0); meter.tick_out(0); }
    assert(meter.report(2.0) == "[BENCH] cam1 in=25.0 out=25.0 | probe_ms=0.0");
}

static void test_zero_input_camera_has_no_warn_and_no_nan() {
    FpsMeter meter(2);
    for (int i = 0; i < 10; ++i) { meter.tick_in(0); meter.tick_out(0); }
    // cam2 receives nothing at all: must not WARN and must not print nan/inf.
    std::string line = meter.report(1.0);
    assert(line == "[BENCH] cam1 in=10.0 out=10.0 | cam2 in=0.0 out=0.0 | probe_ms=0.0");
    assert(line.find("nan") == std::string::npos);
    assert(line.find("inf") == std::string::npos);
}

static void test_zero_elapsed_report_is_safe() {
    FpsMeter meter(1);
    meter.tick_in(0);
    meter.tick_out(0);
    assert(meter.report(0.0) == "[BENCH] cam1 in=0.0 out=0.0 | probe_ms=0.0");
}

static void test_out_of_range_indices_are_ignored() {
    FpsMeter meter(2);
    meter.tick_in(-1);
    meter.tick_in(2);
    meter.tick_in(99);
    meter.tick_out(-5);
    meter.tick_out(2);
    meter.tick_out(1000);
    assert(meter.report(1.0) == "[BENCH] cam1 in=0.0 out=0.0 | cam2 in=0.0 out=0.0 | probe_ms=0.0");
}

static void test_probe_average_across_samples() {
    FpsMeter meter(1);
    meter.add_probe_ns(10000000);
    meter.add_probe_ns(12000000);
    assert(meter.report(1.0) == "[BENCH] cam1 in=0.0 out=0.0 | probe_ms=11.0");
    assert(meter.report(1.0) == "[BENCH] cam1 in=0.0 out=0.0 | probe_ms=0.0");
}

// Several streaming threads tick the same meter; no count may be lost.
static void test_concurrent_ticks_are_not_lost() {
    FpsMeter meter(2);
    const int threads = 4;
    const int per_thread = 1000;
    std::vector<std::thread> workers;
    for (int t = 0; t < threads; ++t) {
        workers.push_back(std::thread([&meter]() {
            for (int i = 0; i < per_thread; ++i) {
                meter.tick_in(0);
                meter.tick_out(0);
            }
        }));
    }
    for (size_t t = 0; t < workers.size(); ++t) workers[t].join();
    assert(meter.report(1.0) == "[BENCH] cam1 in=4000.0 out=4000.0 | cam2 in=0.0 out=0.0 | probe_ms=0.0");
}

int main() {
    test_rate_from_count_and_elapsed();
    test_rate_zero_input_and_zero_elapsed();
    test_warn_boundary_is_below_90_percent();
    test_warn_requires_input();
    test_average_ms_zero_samples();
    test_report_per_camera_and_warn();
    test_report_resets_between_windows();
    test_report_uses_given_elapsed_window();
    test_zero_input_camera_has_no_warn_and_no_nan();
    test_zero_elapsed_report_is_safe();
    test_out_of_range_indices_are_ignored();
    test_probe_average_across_samples();
    test_concurrent_ticks_are_not_lost();
    std::printf("test_fps_meter: all tests passed\n");
    return 0;
}
