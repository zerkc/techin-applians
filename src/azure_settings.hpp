#ifndef AZURE_SETTINGS_HPP
#define AZURE_SETTINGS_HPP

// Azure IoT Hub settings, read from the environment / .env through envcfg::Config.
//
// Variables: AZURE_IOTHUB_HOSTNAME, AZURE_DEVICE_ID, AZURE_DEVICE_KEY.
// Azure telemetry is enabled only when all three are non-empty. Missing or empty values
// disable it; they never stop the application.
//
// Header-only and free of DeepStream, GStreamer, curl and OpenSSL dependencies so it can be
// compiled and tested on a development host (see tests/test_azure_settings.cpp).

#include <string>
#include "env_config.hpp"

struct AzureSettings {
    std::string hostname;    // IoT Hub host name (the hub's DNS name)
    std::string device_id;   // IoT Hub device identity
    std::string device_key;  // base64 device primary/secondary key. Never print it.

    // True only when every value is present. Empty strings count as unset.
    bool enabled() const {
        return !hostname.empty() && !device_id.empty() && !device_key.empty();
    }

    // Reads the three variables. Missing or empty variables produce empty fields.
    static AzureSettings from_config(const envcfg::Config& cfg) {
        AzureSettings s;
        s.hostname = cfg.get_string("AZURE_IOTHUB_HOSTNAME", "");
        s.device_id = cfg.get_string("AZURE_DEVICE_ID", "");
        s.device_key = cfg.get_string("AZURE_DEVICE_KEY", "");
        return s;
    }
};

#endif  // AZURE_SETTINGS_HPP
