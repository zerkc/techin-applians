#ifndef SEND_COOLDOWN_HPP
#define SEND_COOLDOWN_HPP

// Pure, header-only anti-saturation helpers for the Azure telemetry send path.
// No curl, OpenSSL or GStreamer dependencies, so they can be tested on any host.
//
// Behavior matches master's AzureIoTManager::verificar_cooldown:
//   - key = camara_id + "_" + object_id + "_" + frame_num
//   - a send is blocked when the same key was ALLOWED less than window_seconds ago
//   - blocked attempts do not update the recorded time
//   - window_seconds <= 0 disables the cooldown: every attempt is allowed
//
// Process-wide alert cooldown (ALERT_COOLDOWN_SECONDS, default 180 s):
//   - alert_cooldown() is the one shared, mutex-protected instance for every alert path
//   - set_alert_cooldown_seconds() / alert_cooldown_seconds() set and read its window
//   - callers pass alert_cooldown_seconds() as the window, so the setter is the single source

#include <cstddef>
#include <cstdint>
#include <ctime>
#include <map>
#include <mutex>
#include <stdexcept>
#include <string>

// Default alert window in seconds, used when ALERT_COOLDOWN_SECONDS is unset or empty.
const int kAlertCooldownDefaultSeconds = 180;

class SendCooldown {
public:
    explicit SendCooldown(int default_window_seconds = 10) : default_window_(default_window_seconds) {}

    // Returns true and records now_seconds when the key may be sent; false when it is still in its window.
    // The clock is injected so tests do not need to sleep.
    bool allow(int camara_id, uint64_t object_id, int frame_num, long long now_seconds, int window_seconds = 10) {
        if (window_seconds <= 0) return true;  // disabled: nothing is recorded

        const std::string clave = std::to_string(camara_id) + "_" + std::to_string(object_id) + "_" + std::to_string(frame_num);

        std::lock_guard<std::mutex> lock(mtx_);
        std::map<std::string, long long>::iterator it = last_sent_.find(clave);
        if (it != last_sent_.end() && (now_seconds - it->second) < window_seconds) {
            return false;
        }
        last_sent_[clave] = now_seconds;
        return true;
    }

    // Same as allow(), using the wall clock.
    bool allow_now(int camara_id, uint64_t object_id, int frame_num, int window_seconds = 10) {
        return allow(camara_id, object_id, frame_num, static_cast<long long>(time(NULL)), window_seconds);
    }

    // Window used by the shared alert instance. Thread-safe.
    void set_default_window(int window_seconds) {
        if (window_seconds < 0) throw std::invalid_argument("alert cooldown window must be 0 or more");
        std::lock_guard<std::mutex> lock(mtx_);
        default_window_ = window_seconds;
    }

    int default_window() const {
        std::lock_guard<std::mutex> lock(mtx_);
        return default_window_;
    }

private:
    mutable std::mutex mtx_;
    std::map<std::string, long long> last_sent_;
    int default_window_;
};

// The one alert cooldown shared by PPE and column paths (and any future alert path).
inline SendCooldown& alert_cooldown() {
    static SendCooldown instance(kAlertCooldownDefaultSeconds);
    return instance;
}

// Sets the shared window. Throws std::invalid_argument when window_seconds is negative.
inline void set_alert_cooldown_seconds(int window_seconds) {
    alert_cooldown().set_default_window(window_seconds);
}

// Current shared window in seconds (180 unless changed by set_alert_cooldown_seconds).
inline int alert_cooldown_seconds() {
    return alert_cooldown().default_window();
}

// True when the base64 payload exceeds the 240000-byte warning threshold used for Azure's 256 KB limit.
inline bool payload_too_large(std::size_t base64_size) {
    return base64_size > 240000;
}

#endif // SEND_COOLDOWN_HPP
