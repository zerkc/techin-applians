// Jetson check for the Arduino Nano buzzer, driven through the real BuzzerNotifier.
// Run it with `make test-buzzer` (it also runs the host unit tests first).
//
// Settings come from the same place as the app: environment > .env (ENV_FILE overrides the path).
//   BUZZER_ENABLED=1            required: the check refuses to run when the buzzer is off
//   BUZZER_DEVICE=/dev/ttyUSB0  serial port of the Nano
//
// Steps:
//   1. The port can be opened for writing (permissions, device mapped into the container).
//   2. Dead-letter check: a notification sent to a port that does not exist must be given up
//      after the 5 s retention window (max 3 attempts) and never retried again. No hardware needed.
//   3. Silent codes (20, 21, 6, 0) must queue nothing.
//   4. Sound check: code 10 -> '1' (no helmet), 11 -> '2' (short sleeves), 5 -> '3' (column obstructed).
//      A human must listen: the three patterns are different and play once each.
//
// Exit codes: 0 all automatic checks passed, 1 an automatic check failed, 2 setup problem (config, port, platform).

#include "../src/buzzer.hpp"
#include "../src/env_config.hpp"

#include <fcntl.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstring>
#include <iostream>
#include <string>
#include <thread>

namespace {

int g_failures = 0;

void check(bool ok, const std::string& what) {
    std::cout << (ok ? "[PASS] " : "[FAIL] ") << what << std::endl;
    if (!ok) ++g_failures;
}

void sleep_ms(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

// Opens the device for writing the same way the notifier does, then closes it again.
bool can_open_for_write(const std::string& device, std::string& why) {
    int fd = ::open(device.c_str(), O_WRONLY | O_NOCTTY | O_NONBLOCK);
    if (fd < 0) {
        why = std::string("open failed: ") + std::strerror(errno);
        return false;
    }
    ::close(fd);
    return true;
}

}  // namespace

int main() {
    const std::string env_file = envcfg::env_file_path();
    bool enabled = false;
    std::string device;
    try {
        envcfg::Config cfg = envcfg::Config::from_file(env_file);
        enabled = cfg.get_bool("BUZZER_ENABLED", false);
        device = cfg.get_string("BUZZER_DEVICE", "/dev/ttyUSB0");
    } catch (const std::exception& e) {
        std::cerr << "[FATAL] bad buzzer config: " << e.what() << std::endl;
        return 2;
    }

    std::cout << "[CONFIG] env file=" << env_file << " BUZZER_ENABLED=" << (enabled ? "1" : "0")
              << " BUZZER_DEVICE=" << device << std::endl;

    if (!enabled) {
        std::cerr << "[ABORT] BUZZER_ENABLED is off. Set BUZZER_ENABLED=1 in " << env_file
                  << " (or the environment) and run again." << std::endl;
        return 2;
    }

    // 1. Port access.
    std::string why;
    if (!can_open_for_write(device, why)) {
        std::cerr << "[ABORT] cannot use " << device << " (" << why << ").\n"
                  << "        Check the Nano is plugged in, the container maps the device (--device " << device
                  << ") and the user may write to it (dialout group)." << std::endl;
        return 2;
    }
    check(true, "port " + device + " can be opened for writing");

    // 2. Dead-letter check on a port that cannot exist. Local notifier, so it does not touch the real one.
    {
        BuzzerNotifier dead;
        dead.start("/dev/buzzer_test_missing_port");
        if (!dead.enabled()) {
            std::cerr << "[ABORT] the notifier did not start on this platform (serial output needs Linux)." << std::endl;
            return 2;
        }
        std::cout << "[STEP] dead-letter: sending code 10 to a missing port, waiting 8 s "
                     "(expect '[BUZZER] ... dropped' below)" << std::endl;
        dead.notify(10);
        check(dead.pending() <= 1, "notification accepted without blocking");
        sleep_ms(8000);
        check(dead.pending() == 0, "notification given up after the 5 s retention window, not retried forever");
        dead.stop();
    }

    // 3 and 4. Real port.
    BuzzerNotifier real;
    real.start(device);
    check(real.enabled(), "notifier started on " + device);
    if (!real.enabled()) return 1;

    std::cout << "[STEP] waiting 2.5 s for the Nano to reboot after the port was opened" << std::endl;
    sleep_ms(2500);

    const int silent[] = {20, 21, 6, 0};
    for (size_t i = 0; i < sizeof(silent) / sizeof(silent[0]); ++i) real.notify(silent[i]);
    check(real.pending() == 0, "silent codes 20, 21, 6, 0 queued nothing");

    struct Case { int code; const char* label; };
    const Case cases[] = {
        {10, "1: no helmet      (cloud code 10)"},
        {11, "2: short sleeves  (cloud code 11)"},
        {5,  "3: column blocked (code 5)"},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        std::cout << "[SOUND] " << cases[i].label << " -> listen now" << std::endl;
        real.notify(cases[i].code);
        sleep_ms(1500);
        check(real.pending() == 0, std::string("code ") + std::to_string(cases[i].code) + " left the queue");
        sleep_ms(3000);  // let the longest pattern finish before the next one
    }

    real.stop();

    std::cout << "\nAutomatic checks: " << (g_failures == 0 ? "all passed" : "FAILED") << "." << std::endl;
    std::cout << "Sound check is manual: you should have heard three different patterns "
                 "(2x3 short, 2x2 medium, 1 long + 2 short)." << std::endl;
    return g_failures == 0 ? 0 : 1;
}
