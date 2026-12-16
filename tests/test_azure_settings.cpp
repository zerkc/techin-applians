// Host-side tests for src/azure_settings.hpp. No DeepStream, GStreamer, curl or OpenSSL dependency.
//
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -o /tmp/test_azure_settings tests/test_azure_settings.cpp && /tmp/test_azure_settings
//
// Do not compile with -DNDEBUG: the asserts below would be compiled out.

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <string>
#include "../src/azure_settings.hpp"

using envcfg::Config;

static const char* kHost = "AZURE_IOTHUB_HOSTNAME";
static const char* kDevice = "AZURE_DEVICE_ID";
static const char* kKey = "AZURE_DEVICE_KEY";

// Keeps the tests hermetic: a developer's real environment must not leak into the file layer.
static void clear_azure_environment() {
    unsetenv(kHost);
    unsetenv(kDevice);
    unsetenv(kKey);
}

static void test_all_three_set_enables_azure() {
    clear_azure_environment();
    Config cfg = Config::from_text(
        "AZURE_IOTHUB_HOSTNAME=hub.example.net\n"
        "AZURE_DEVICE_ID=jetsonTEST\n"
        "AZURE_DEVICE_KEY=dGVzdC1rZXk=\n");
    AzureSettings s = AzureSettings::from_config(cfg);
    assert(s.enabled());
    assert(s.hostname == "hub.example.net");
    assert(s.device_id == "jetsonTEST");
    assert(s.device_key == "dGVzdC1rZXk=");
}

static void test_any_missing_value_disables_azure() {
    clear_azure_environment();
    // Each case leaves exactly one of the three variables out.
    assert(!AzureSettings::from_config(Config::from_text(
        "AZURE_DEVICE_ID=d\nAZURE_DEVICE_KEY=k\n")).enabled());
    assert(!AzureSettings::from_config(Config::from_text(
        "AZURE_IOTHUB_HOSTNAME=h\nAZURE_DEVICE_KEY=k\n")).enabled());
    assert(!AzureSettings::from_config(Config::from_text(
        "AZURE_IOTHUB_HOSTNAME=h\nAZURE_DEVICE_ID=d\n")).enabled());
    assert(!AzureSettings::from_config(Config::from_text("")).enabled());
}

static void test_empty_values_count_as_unset() {
    clear_azure_environment();
    // Empty in .env: the key is present in the text but must still disable Azure.
    AzureSettings s = AzureSettings::from_config(Config::from_text(
        "AZURE_IOTHUB_HOSTNAME=h\nAZURE_DEVICE_ID=d\nAZURE_DEVICE_KEY=\n"));
    assert(!s.enabled());
    assert(s.device_key.empty());

    // Empty real environment variable: falls through to the file layer, which is also empty.
    setenv(kHost, "", 1);
    AzureSettings t = AzureSettings::from_config(Config::from_text(
        "AZURE_DEVICE_ID=d\nAZURE_DEVICE_KEY=k\n"));
    assert(!t.enabled());
    clear_azure_environment();
}

static void test_real_environment_overrides_env_file() {
    clear_azure_environment();
    setenv(kDevice, "from_env", 1);
    Config cfg = Config::from_text(
        "AZURE_IOTHUB_HOSTNAME=h\nAZURE_DEVICE_ID=from_file\nAZURE_DEVICE_KEY=k\n");
    AzureSettings s = AzureSettings::from_config(cfg);
    assert(s.enabled());
    assert(s.device_id == "from_env");
    clear_azure_environment();
}

static void test_missing_everywhere_is_disabled_without_throwing() {
    clear_azure_environment();
    AzureSettings s = AzureSettings::from_config(Config::from_text(""));
    assert(!s.enabled());
    assert(s.hostname.empty() && s.device_id.empty() && s.device_key.empty());
}

int main() {
    test_all_three_set_enables_azure();
    test_any_missing_value_disables_azure();
    test_empty_values_count_as_unset();
    test_real_environment_overrides_env_file();
    test_missing_everywhere_is_disabled_without_throwing();
    std::printf("test_azure_settings: all tests passed\n");
    return 0;
}
