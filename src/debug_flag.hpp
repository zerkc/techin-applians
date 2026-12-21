#ifndef DEBUG_FLAG_HPP
#define DEBUG_FLAG_HPP

// Process-wide DEBUG flag (DEBUG in the environment or .env, default false). Header-only, no GStreamer dependencies.
//
//   - set_debug_enabled() is called once at startup from main, before the pipeline starts
//   - debug_enabled() is read by the event loop; it is atomic, so reads from the streaming thread are safe
//   - when on, debug-only events (cloud codes 20 and 21) log their [REGLA COMPILADA] line
//   - it never changes what is sent to Azure or the buzzer

#include <atomic>

inline std::atomic<bool>& debug_flag_storage() {
    static std::atomic<bool> enabled(false);
    return enabled;
}

inline void set_debug_enabled(bool enabled) {
    debug_flag_storage().store(enabled);
}

inline bool debug_enabled() {
    return debug_flag_storage().load();
}

#endif // DEBUG_FLAG_HPP
