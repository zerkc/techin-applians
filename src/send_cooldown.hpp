#ifndef SEND_COOLDOWN_HPP
#define SEND_COOLDOWN_HPP

// Pure, header-only anti-saturation helpers for the Azure telemetry send path.
// No curl, OpenSSL or GStreamer dependencies, so they can be tested on any host.
//
// Behavior matches master's AzureIoTManager::verificar_cooldown:
//   - key = camara_id + "_" + object_id + "_" + frame_num
//   - a send is blocked when the same key was ALLOWED less than window_seconds ago
//   - blocked attempts do not update the recorded time

#include <cstddef>
#include <cstdint>
#include <ctime>
#include <map>
#include <mutex>
#include <string>

class SendCooldown {
public:
    // Returns true and records now_seconds when the key may be sent; false when it is still in its window.
    // The clock is injected so tests do not need to sleep.
    bool allow(int camara_id, uint64_t object_id, int frame_num, long long now_seconds, int window_seconds = 10) {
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

private:
    std::mutex mtx_;
    std::map<std::string, long long> last_sent_;
};

// True when the base64 payload exceeds the 240000-byte warning threshold used for Azure's 256 KB limit.
inline bool payload_too_large(std::size_t base64_size) {
    return base64_size > 240000;
}

#endif // SEND_COOLDOWN_HPP
