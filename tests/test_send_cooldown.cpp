// Host-side tests for src/send_cooldown.hpp. No DeepStream, GStreamer, curl or OpenSSL dependencies.
//
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -o /tmp/test_send_cooldown tests/test_send_cooldown.cpp && /tmp/test_send_cooldown
//
// Do not compile with -DNDEBUG: the asserts below would be compiled out.

#include <cassert>
#include <cstddef>
#include <cstdio>
#include <stdexcept>
#include "../src/send_cooldown.hpp"

int main() {
    // First call for a key is always allowed.
    {
        SendCooldown cd;
        assert(cd.allow(1, 2, 3, 1000) == true);
    }

    // A repeat inside the 10 s window is blocked.
    {
        SendCooldown cd;
        assert(cd.allow(1, 2, 3, 1000) == true);
        assert(cd.allow(1, 2, 3, 1000) == false);
        assert(cd.allow(1, 2, 3, 1005) == false);
        assert(cd.allow(1, 2, 3, 1009) == false);
    }

    // Exactly at the window boundary (10 s elapsed) the send is allowed again.
    {
        SendCooldown cd;
        assert(cd.allow(1, 2, 3, 1000) == true);
        assert(cd.allow(1, 2, 3, 1010) == true);
    }

    // Well after the window the send is allowed.
    {
        SendCooldown cd;
        assert(cd.allow(1, 2, 3, 1000) == true);
        assert(cd.allow(1, 2, 3, 2000) == true);
    }

    // A blocked attempt does not extend the window: the window is measured
    // from the last ALLOWED send (1000), not from the blocked attempt (1005).
    {
        SendCooldown cd;
        assert(cd.allow(1, 2, 3, 1000) == true);
        assert(cd.allow(1, 2, 3, 1005) == false);
        assert(cd.allow(1, 2, 3, 1010) == true);
    }

    // Different camera, object or frame_num are independent keys.
    {
        SendCooldown cd;
        assert(cd.allow(1, 2, 3, 1000) == true);
        assert(cd.allow(9, 2, 3, 1000) == true);  // other camera
        assert(cd.allow(1, 8, 3, 1000) == true);  // other object
        assert(cd.allow(1, 2, 7, 1000) == true);  // other frame_num
        assert(cd.allow(1, 2, 3, 1000) == false); // original key still blocked
    }

    // Keys that would collide with naive concatenation stay distinct
    // ("1_23_4" vs "12_3_4" are different keys).
    {
        SendCooldown cd;
        assert(cd.allow(1, 23, 4, 1000) == true);
        assert(cd.allow(12, 3, 4, 1000) == true);
    }

    // Custom window length is honored.
    {
        SendCooldown cd;
        assert(cd.allow(1, 2, 3, 1000, 3) == true);
        assert(cd.allow(1, 2, 3, 1002, 3) == false);
        assert(cd.allow(1, 2, 3, 1003, 3) == true);
    }

    // Convenience overload using the wall clock: first call allowed, immediate repeat blocked.
    {
        SendCooldown cd;
        assert(cd.allow_now(1, 2, 3) == true);
        assert(cd.allow_now(1, 2, 3) == false);
    }

    // payload_too_large: size boundary at 240000 bytes of base64.
    assert(payload_too_large(0) == false);
    assert(payload_too_large(1) == false);
    assert(payload_too_large(240000) == false);
    assert(payload_too_large(240001) == true);

    // ---- Shared alert cooldown (ALERT_COOLDOWN_SECONDS) ----
    // The shared instance keeps state across blocks, so every block uses its own camera ids.

    // Default window is 180 s (checked before any setter call in this process).
    assert(alert_cooldown_seconds() == 180);

    // Default window boundary: blocked at 179 s, allowed at exactly 180 s.
    {
        SendCooldown& shared = alert_cooldown();
        assert(shared.allow(9001, 7, 20, 1000, alert_cooldown_seconds()) == true);
        assert(shared.allow(9001, 7, 20, 1179, alert_cooldown_seconds()) == false);
        assert(shared.allow(9001, 7, 20, 1180, alert_cooldown_seconds()) == true);
    }

    // A blocked attempt does not reset the timer: window runs from the allowed send at 1000.
    {
        SendCooldown& shared = alert_cooldown();
        assert(shared.allow(9002, 7, 20, 1000, alert_cooldown_seconds()) == true);
        assert(shared.allow(9002, 7, 20, 1100, alert_cooldown_seconds()) == false);
        assert(shared.allow(9002, 7, 20, 1180, alert_cooldown_seconds()) == true);
    }

    // Different camera, object or event code are independent under the shared window.
    {
        SendCooldown& shared = alert_cooldown();
        assert(shared.allow(9003, 7, 20, 1000, alert_cooldown_seconds()) == true);
        assert(shared.allow(9004, 7, 20, 1000, alert_cooldown_seconds()) == true);  // other camera
        assert(shared.allow(9003, 8, 20, 1000, alert_cooldown_seconds()) == true);  // other object
        assert(shared.allow(9003, 7, 10, 1000, alert_cooldown_seconds()) == true);  // other code
        assert(shared.allow(9003, 7, 20, 1001, alert_cooldown_seconds()) == false); // original still blocked
    }

    // Setter changes the window of the shared instance (20 s here).
    set_alert_cooldown_seconds(20);
    assert(alert_cooldown_seconds() == 20);
    {
        SendCooldown& shared = alert_cooldown();
        assert(shared.allow(9005, 7, 20, 1000, alert_cooldown_seconds()) == true);
        assert(shared.allow(9005, 7, 20, 1019, alert_cooldown_seconds()) == false);
        assert(shared.allow(9005, 7, 20, 1020, alert_cooldown_seconds()) == true);
    }

    // Window 0 disables the cooldown: every attempt is allowed.
    set_alert_cooldown_seconds(0);
    assert(alert_cooldown_seconds() == 0);
    {
        SendCooldown& shared = alert_cooldown();
        assert(shared.allow(9006, 7, 20, 1000, alert_cooldown_seconds()) == true);
        assert(shared.allow(9006, 7, 20, 1000, alert_cooldown_seconds()) == true);
        assert(shared.allow(9006, 7, 20, 1001, alert_cooldown_seconds()) == true);
    }

    // Negative window is rejected and leaves the previous value unchanged.
    bool rejected = false;
    try {
        set_alert_cooldown_seconds(-1);
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    assert(rejected == true);
    assert(alert_cooldown_seconds() == 0);

    set_alert_cooldown_seconds(180);
    assert(alert_cooldown_seconds() == 180);

    std::printf("test_send_cooldown: all tests passed\n");
    return 0;
}
