#ifndef CAMERA_WATCHDOG_HPP
#define CAMERA_WATCHDOG_HPP

// Pure, header-only stall watchdog for the per-camera RTSP streams.
//
// It decides when one camera must be restarted and when the whole application must give up.
// It never reads a clock: every time is a long long millisecond value passed in by the caller,
// so the logic can be tested on the host without GStreamer or DeepStream.
//
// Rules:
//   - RESTART camera i when it has had no frame (and no restart) for >= stall_ms.
//     Between restarts of the same camera the required silence grows exponentially:
//     stall_ms * 2^restarts, capped at 8 * stall_ms. A frame resets the restart count to 0.
//   - GIVE_UP when giveup_ms > 0 and NO camera has produced a frame for >= giveup_ms.
//     The newest frame time across all cameras counts. giveup_ms == 0 disables give-up.
//     GIVE_UP wins over RESTART.
//   - check() returns at most one decision per call.
//   - Camera indexes outside [0, camera_count) are ignored by on_frame() and on_restart().
//
// on_frame() may be called from streaming threads; all methods are guarded by a mutex.
//
// Written for C++11 so it compiles with the Jetson DeepStream toolchain defaults.

#include <cstddef>
#include <mutex>
#include <vector>

namespace watchdog {

class CameraWatchdog {
public:
    struct Decision {
        enum Action { kNone, kRestart, kGiveUp } action;
        int camera;  // camera index for kRestart; -1 for kNone and kGiveUp
    };

    // start_ms is the pipeline start time: the initial "last frame" and stall clock of every camera.
    CameraWatchdog(int camera_count, long long stall_ms, long long giveup_ms, long long start_ms)
        : stall_ms_(stall_ms),
          giveup_ms_(giveup_ms),
          last_frame_ms_(camera_count > 0 ? static_cast<std::size_t>(camera_count) : 0, start_ms),
          stall_clock_ms_(last_frame_ms_),
          restarts_(last_frame_ms_.size(), 0) {}

    // A frame arrived from `camera`: it is alive, so its stall clock and restart count reset.
    void on_frame(int camera, long long now_ms) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!valid(camera)) return;
        last_frame_ms_[camera] = now_ms;
        stall_clock_ms_[camera] = now_ms;
        restarts_[camera] = 0;
    }

    // The application restarted `camera`: its stall clock restarts now and the backoff grows.
    // A restart is not a frame, so it does not affect the give-up clock.
    void on_restart(int camera, long long now_ms) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!valid(camera)) return;
        stall_clock_ms_[camera] = now_ms;
        ++restarts_[camera];
    }

    // Main-thread tick. Returns kGiveUp if due, otherwise the first camera due for a restart, otherwise kNone.
    Decision check(long long now_ms) {
        std::lock_guard<std::mutex> lock(mutex_);
        Decision decision;
        decision.action = Decision::kNone;
        decision.camera = -1;

        if (giveup_ms_ > 0 && !last_frame_ms_.empty()) {
            long long newest = last_frame_ms_[0];
            for (std::size_t i = 1; i < last_frame_ms_.size(); ++i) {
                if (last_frame_ms_[i] > newest) newest = last_frame_ms_[i];
            }
            if (now_ms - newest >= giveup_ms_) {
                decision.action = Decision::kGiveUp;
                return decision;
            }
        }

        for (std::size_t i = 0; i < stall_clock_ms_.size(); ++i) {
            if (now_ms - stall_clock_ms_[i] >= backoff_ms(restarts_[i])) {
                decision.action = Decision::kRestart;
                decision.camera = static_cast<int>(i);
                return decision;
            }
        }
        return decision;
    }

private:
    // Silence required before the next restart: stall_ms * 2^restarts, capped at 8 * stall_ms.
    long long backoff_ms(int restarts) const {
        int multiplier = restarts >= 3 ? 8 : (1 << restarts);
        return stall_ms_ * multiplier;
    }

    bool valid(int camera) const {
        return camera >= 0 && static_cast<std::size_t>(camera) < last_frame_ms_.size();
    }

    long long stall_ms_;
    long long giveup_ms_;
    std::vector<long long> last_frame_ms_;   // newest frame per camera (give-up clock)
    std::vector<long long> stall_clock_ms_;  // newest frame or restart per camera (restart clock)
    std::vector<int> restarts_;              // restarts since the last frame, per camera
    std::mutex mutex_;
};

}  // namespace watchdog

#endif  // CAMERA_WATCHDOG_HPP
