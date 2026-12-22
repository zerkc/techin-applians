#ifndef BUZZER_REPEAT_HPP
#define BUZZER_REPEAT_HPP

// Pure, header-only repeat gate for the buzzer on helmet (10) and short-sleeves (11) infractions.
// No serial, curl, OpenSSL or GStreamer dependencies, so it can be tested on any host.
//
// BuzzerRepeatGate:
//   - key = (camera id, cloud code). Each key has its own last-allowed time.
//   - the first call for a key is allowed and records now_ms
//   - later calls are allowed only when now_ms - last_allowed_ms >= repeat_ms; an allowed call records now_ms
//   - a blocked call never moves last_allowed_ms
//   - the clock is injected in milliseconds: this class never reads a clock
//
// Process-wide interval (BUZZER_REPEAT_SECONDS, default 5 s):
//   - buzzer_repeat_gate() is the one shared instance for the PPE buzzer path
//   - set_buzzer_repeat_seconds() / buzzer_repeat_seconds() set and read the interval; the setter rejects values below 2
//   - buzzer_repeat_allow_now() is the only function here that reads steady_clock, and it is kept out of the gate

#include <chrono>
#include <map>
#include <mutex>
#include <stdexcept>
#include <utility>

// Default repeat interval in seconds, used when BUZZER_REPEAT_SECONDS is unset or empty.
const int kBuzzerRepeatDefaultSeconds = 5;
// Smallest accepted repeat interval in seconds.
const int kBuzzerRepeatMinSeconds = 2;

class BuzzerRepeatGate {
public:
    // Returns true and records now_ms when the (camera, code) key may sound; false while it is inside repeat_ms.
    bool allow(int camera, int cloud_code, long long now_ms, long long repeat_ms) {
        const Key key(camera, cloud_code);
        std::lock_guard<std::mutex> lock(mtx_);
        std::map<Key, long long>::iterator it = last_allowed_.find(key);
        if (it != last_allowed_.end() && (now_ms - it->second) < repeat_ms) {
            return false;
        }
        last_allowed_[key] = now_ms;
        return true;
    }

private:
    typedef std::pair<int, int> Key;

    std::mutex mtx_;
    std::map<Key, long long> last_allowed_;
};

// The one repeat gate shared by the PPE buzzer path.
inline BuzzerRepeatGate& buzzer_repeat_gate() {
    static BuzzerRepeatGate instance;
    return instance;
}

inline std::mutex& buzzer_repeat_seconds_mutex() {
    static std::mutex instance;
    return instance;
}

inline int& buzzer_repeat_seconds_value() {
    static int seconds = kBuzzerRepeatDefaultSeconds;
    return seconds;
}

// Sets the shared interval. Throws std::invalid_argument when seconds is below 2; the stored value is then unchanged.
inline void set_buzzer_repeat_seconds(int seconds) {
    if (seconds < kBuzzerRepeatMinSeconds) {
        throw std::invalid_argument("buzzer repeat interval must be 2 seconds or more");
    }
    std::lock_guard<std::mutex> lock(buzzer_repeat_seconds_mutex());
    buzzer_repeat_seconds_value() = seconds;
}

// Current shared interval in seconds (5 unless changed by set_buzzer_repeat_seconds).
inline int buzzer_repeat_seconds() {
    std::lock_guard<std::mutex> lock(buzzer_repeat_seconds_mutex());
    return buzzer_repeat_seconds_value();
}

// Same as BuzzerRepeatGate::allow() on the shared gate, with the configured interval and the steady clock.
inline bool buzzer_repeat_allow_now(int camera, int cloud_code) {
    long long now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::steady_clock::now().time_since_epoch())
                           .count();
    long long repeat_ms = static_cast<long long>(buzzer_repeat_seconds()) * 1000;
    return buzzer_repeat_gate().allow(camera, cloud_code, now_ms, repeat_ms);
}

#endif  // BUZZER_REPEAT_HPP
