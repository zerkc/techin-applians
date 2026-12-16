#ifndef FPS_METER_HPP
#define FPS_METER_HPP

// Per-camera FPS counters for the bench mode (make bench). Header-only, C++11, no GStreamer/GLib/DeepStream
// dependency, so it can be unit-tested on the host (see tests/test_fps_meter.cpp).
//
// Counters are touched from several streaming threads, so every public method takes the same mutex.
// The clock is never read here: the caller passes the elapsed time of the window to report().

#include <cstdio>
#include <mutex>
#include <string>
#include <vector>

namespace fpsmeter {

// Frames per second for `count` events over `elapsed_s` seconds. Returns 0 when there is no window.
inline double rate_fps(long long count, double elapsed_s) {
    if (count <= 0 || elapsed_s <= 0.0) return 0.0;
    return static_cast<double>(count) / elapsed_s;
}

// WARN when the processed output is below 90% of the input. Integer maths keeps the boundary exact.
// Zero input never warns.
inline bool is_warn(long long in_count, long long out_count) {
    return in_count > 0 && out_count * 10 < in_count * 9;
}

// Average in milliseconds from a total in nanoseconds. Returns 0 when there are no samples.
inline double average_ms(long long total_ns, long long samples) {
    if (samples <= 0) return 0.0;
    return static_cast<double>(total_ns) / static_cast<double>(samples) / 1e6;
}

class FpsMeter {
public:
    explicit FpsMeter(int cameras)
        : in_(cameras > 0 ? cameras : 0, 0), out_(cameras > 0 ? cameras : 0, 0),
          probe_total_ns_(0), probe_samples_(0) {}

    // Buffer entering the streammux from decoder `cam` (0-based). Out-of-range indices are ignored.
    void tick_in(int cam) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (valid(cam)) ++in_[cam];
    }

    // Frame of camera `cam` (0-based) leaving the analytics stage. Out-of-range indices are ignored.
    void tick_out(int cam) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (valid(cam)) ++out_[cam];
    }

    // One timed run of the final probe, in nanoseconds.
    void add_probe_ns(long long ns) {
        std::lock_guard<std::mutex> lock(mutex_);
        probe_total_ns_ += ns;
        ++probe_samples_;
    }

    // Formats the window as one line and resets every counter, so the next call starts a new window.
    // Example: "[BENCH] cam1 in=25.0 out=24.8 | cam2 in=25.0 out=14.2 WARN | probe_ms=11.2"
    std::string report(double elapsed_s) {
        std::lock_guard<std::mutex> lock(mutex_);
        std::string line = "[BENCH]";
        char buf[96];
        for (size_t i = 0; i < in_.size(); ++i) {
            std::snprintf(buf, sizeof(buf), " cam%d in=%.1f out=%.1f", static_cast<int>(i) + 1,
                          rate_fps(in_[i], elapsed_s), rate_fps(out_[i], elapsed_s));
            line += buf;
            if (is_warn(in_[i], out_[i])) line += " WARN";
            if (i + 1 < in_.size()) line += " |";
        }
        if (!in_.empty()) line += " |";
        std::snprintf(buf, sizeof(buf), " probe_ms=%.1f", average_ms(probe_total_ns_, probe_samples_));
        line += buf;

        for (size_t i = 0; i < in_.size(); ++i) { in_[i] = 0; out_[i] = 0; }
        probe_total_ns_ = 0;
        probe_samples_ = 0;
        return line;
    }

private:
    bool valid(int cam) const { return cam >= 0 && static_cast<size_t>(cam) < in_.size(); }

    std::mutex mutex_;
    std::vector<long long> in_;
    std::vector<long long> out_;
    long long probe_total_ns_;
    long long probe_samples_;
};

}  // namespace fpsmeter

#endif // FPS_METER_HPP
