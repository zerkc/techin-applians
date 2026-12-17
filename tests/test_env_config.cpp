// Host-side tests for src/env_config.hpp. No DeepStream or GStreamer dependencies.
//
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -o /tmp/test_env_config tests/test_env_config.cpp && /tmp/test_env_config
//
// Do not compile with -DNDEBUG: the asserts below would be compiled out.

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <set>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include "../src/env_config.hpp"

using envcfg::Config;

// Returns true when fn throws std::runtime_error whose message contains `needle`.
template <typename Fn>
static bool throws_with(Fn fn, const std::string& needle) {
    try {
        fn();
    } catch (const std::runtime_error& e) {
        return std::string(e.what()).find(needle) != std::string::npos;
    }
    return false;
}

static void test_parse_basic_pairs() {
    auto m = envcfg::parse_env_text("A=1\nB=two\n");
    assert(m.size() == 2);
    assert(m["A"] == "1");
    assert(m["B"] == "two");
}

static void test_parse_skips_comments_and_blank_lines() {
    auto m = envcfg::parse_env_text("# full line comment\n\n   \n# another\nC=3 # trailing comment\n");
    assert(m.size() == 1);
    assert(m["C"] == "3");
}

static void test_parse_quotes_are_stripped_and_protect_content() {
    auto m = envcfg::parse_env_text("D=\"hello world\"\nE='x # y'\nF=\"a=b\"\n");
    assert(m["D"] == "hello world");
    assert(m["E"] == "x # y");
    assert(m["F"] == "a=b");
}

static void test_parse_trims_whitespace_and_crlf() {
    auto m = envcfg::parse_env_text("  G  =  val  \r\n");
    assert(m.size() == 1);
    assert(m["G"] == "val");
}

static void test_parse_hash_without_space_is_not_a_comment() {
    auto m = envcfg::parse_env_text("H=abc#def\n");
    assert(m["H"] == "abc#def");
}

static void test_parse_last_definition_wins() {
    auto m = envcfg::parse_env_text("I=1\nI=2\n");
    assert(m["I"] == "2");
}

static void test_parse_ignores_lines_without_equals_and_keeps_empty_values() {
    auto m = envcfg::parse_env_text("this line has no equals\nJ=\n");
    assert(m.size() == 1);
    assert(m.count("J") == 1 && m["J"].empty());
}

static void test_real_environment_overrides_env_file() {
    setenv("TECHINT_TEST_OVERRIDE", "from_env", 1);
    Config cfg = Config::from_text("TECHINT_TEST_OVERRIDE=from_file\n");
    assert(cfg.get_string("TECHINT_TEST_OVERRIDE", "dflt") == "from_env");
    unsetenv("TECHINT_TEST_OVERRIDE");
    assert(cfg.get_string("TECHINT_TEST_OVERRIDE", "dflt") == "from_file");
}

static void test_empty_real_environment_value_counts_as_unset() {
    setenv("TECHINT_TEST_EMPTY", "", 1);
    Config cfg = Config::from_text("TECHINT_TEST_EMPTY=from_file\n");
    assert(cfg.get_string("TECHINT_TEST_EMPTY", "dflt") == "from_file");
    unsetenv("TECHINT_TEST_EMPTY");
}

static void test_defaults_when_key_missing() {
    Config cfg = Config::from_text("");
    assert(cfg.get_string("TECHINT_TEST_NOPE", "dflt") == "dflt");
    assert(cfg.get_int("TECHINT_TEST_NOPE", 7) == 7);
    assert(cfg.get_bool("TECHINT_TEST_NOPE", true) == true);
    assert(cfg.has("TECHINT_TEST_NOPE") == false);
}

static void test_get_int_parses_and_rejects_garbage() {
    Config cfg = Config::from_text("TECHINT_TEST_N=4\nTECHINT_TEST_BAD=3x\nTECHINT_TEST_WORD=abc\n");
    assert(cfg.get_int("TECHINT_TEST_N", 2) == 4);
    assert(throws_with([&] { cfg.get_int("TECHINT_TEST_BAD", 2); }, "TECHINT_TEST_BAD"));
    assert(throws_with([&] { cfg.get_int("TECHINT_TEST_WORD", 2); }, "TECHINT_TEST_WORD"));
}

static void test_get_bool_accepts_common_spellings_and_rejects_garbage() {
    Config cfg = Config::from_text("TECHINT_TEST_T=yes\nTECHINT_TEST_F=OFF\nTECHINT_TEST_X=maybe\n");
    assert(cfg.get_bool("TECHINT_TEST_T", false) == true);
    assert(cfg.get_bool("TECHINT_TEST_F", true) == false);
    assert(throws_with([&] { cfg.get_bool("TECHINT_TEST_X", false); }, "TECHINT_TEST_X"));
}

static void test_require_string_throws_naming_the_key() {
    Config cfg = Config::from_text("CAMERA_2_URL=rtsp://user:secret@host/x\n");
    assert(cfg.require_string("CAMERA_2_URL") == "rtsp://user:secret@host/x");
    assert(throws_with([&] { cfg.require_string("CAMERA_3_URL"); }, "CAMERA_3_URL"));
}

static void test_from_file_loads_and_missing_file_is_not_an_error() {
    namespace fs = std::filesystem;
    fs::path tmp = fs::temp_directory_path() / "envcfg_test_sample.env";
    {
        std::ofstream out(tmp.string());
        out << "# sample\nFILE_KEY=\"file value\"\n";
    }
    Config loaded = Config::from_file(tmp.string());
    assert(loaded.file_loaded() == true);
    assert(loaded.get_string("FILE_KEY", "dflt") == "file value");
    fs::remove(tmp);

    Config missing = Config::from_file(tmp.string());
    assert(missing.file_loaded() == false);
    assert(missing.get_string("FILE_KEY", "dflt") == "dflt");
}

static void test_env_file_path_honors_env_file_variable() {
    unsetenv("ENV_FILE");
    assert(envcfg::env_file_path() == ".env");
    setenv("ENV_FILE", "/etc/techint/site.env", 1);
    assert(envcfg::env_file_path() == "/etc/techint/site.env");
    unsetenv("ENV_FILE");
}

static void test_alert_cooldown_seconds_parsing() {
    unsetenv("ALERT_COOLDOWN_SECONDS");
    // Unset and empty fall back to the caller's default (180).
    assert(envcfg::alert_cooldown_seconds(Config::from_text(""), 180) == 180);
    assert(envcfg::alert_cooldown_seconds(Config::from_text("ALERT_COOLDOWN_SECONDS=\n"), 180) == 180);
    // Valid non-negative integers, including 0 (disabled).
    assert(envcfg::alert_cooldown_seconds(Config::from_text("ALERT_COOLDOWN_SECONDS=0\n"), 180) == 0);
    assert(envcfg::alert_cooldown_seconds(Config::from_text("ALERT_COOLDOWN_SECONDS=20\n"), 180) == 20);
    // Negative, non-integer and garbage values are startup errors that name the key.
    assert(throws_with([&] { envcfg::alert_cooldown_seconds(Config::from_text("ALERT_COOLDOWN_SECONDS=-1\n"), 180); }, "ALERT_COOLDOWN_SECONDS"));
    assert(throws_with([&] { envcfg::alert_cooldown_seconds(Config::from_text("ALERT_COOLDOWN_SECONDS=abc\n"), 180); }, "ALERT_COOLDOWN_SECONDS"));
    assert(throws_with([&] { envcfg::alert_cooldown_seconds(Config::from_text("ALERT_COOLDOWN_SECONDS=1.5\n"), 180); }, "ALERT_COOLDOWN_SECONDS"));
}

static void test_replace_all_replaces_every_occurrence() {
    assert(envcfg::replace_all("@APP_ROOT@/a @APP_ROOT@/b", "@APP_ROOT@", "/workspace") == "/workspace/a /workspace/b");
    assert(envcfg::replace_all("no token here", "@APP_ROOT@", "/x") == "no token here");
    assert(envcfg::replace_all("aaa", "", "x") == "aaa");  // empty needle is a no-op
}

static void test_roi_stream_ids_reads_group_headers_only() {
    std::string text =
        "[property]\nenable=1\n"
        "[roi-filtering-stream-0]\nenable=1\n"
        "[roi-filtering-stream-1]  \n"
        "#[roi-filtering-stream-9]\n"
        "[roi-filtering-stream-3]\n"
        "[class-attrs-all]\n";
    std::set<int> ids = envcfg::roi_stream_ids(text);
    assert(ids.size() == 3);
    assert(ids.count(0) == 1 && ids.count(1) == 1 && ids.count(3) == 1);
    assert(ids.count(9) == 0);
}

static void test_tiler_grid_keeps_1x2_for_two_cameras() {
    int rows = 0, cols = 0;
    envcfg::tiler_grid(1, rows, cols); assert(rows == 1 && cols == 1);
    envcfg::tiler_grid(2, rows, cols); assert(rows == 1 && cols == 2);
    envcfg::tiler_grid(3, rows, cols); assert(rows == 2 && cols == 2);
    envcfg::tiler_grid(4, rows, cols); assert(rows == 2 && cols == 2);
    envcfg::tiler_grid(5, rows, cols); assert(rows == 2 && cols == 3);
    envcfg::tiler_grid(9, rows, cols); assert(rows == 3 && cols == 3);
    envcfg::tiler_grid(10, rows, cols); assert(rows == 3 && cols == 4);
    envcfg::tiler_grid(0, rows, cols); assert(rows == 1 && cols == 1);  // clamped
}

static void test_default_roi_groups_fill_only_missing_cameras() {
    std::string base = "[roi-filtering-stream-0]\nenable=1\nroi-columna=1;2;3;4;5;6;7;8\nclass-id=0";
    std::string out = envcfg::with_default_roi_groups(base, 3);
    std::set<int> ids = envcfg::roi_stream_ids(out);
    assert(ids.size() == 3 && ids.count(0) == 1 && ids.count(1) == 1 && ids.count(2) == 1);
    assert(out.find("roi-columna=1;2;3;4;5;6;7;8") != std::string::npos);  // original group kept
    assert(out.find("[roi-filtering-stream-0]") == out.rfind("[roi-filtering-stream-0]"));  // no duplicate
    assert(out.find("roi-columna=0;0;0;0;0;0;0;0") != std::string::npos);  // no-ROI groups
    assert(envcfg::with_default_roi_groups(base, 1) == base);  // nothing missing: unchanged
}

int main() {
    test_alert_cooldown_seconds_parsing();
    test_replace_all_replaces_every_occurrence();
    test_roi_stream_ids_reads_group_headers_only();
    test_tiler_grid_keeps_1x2_for_two_cameras();
    test_default_roi_groups_fill_only_missing_cameras();
    test_parse_basic_pairs();
    test_parse_skips_comments_and_blank_lines();
    test_parse_quotes_are_stripped_and_protect_content();
    test_parse_trims_whitespace_and_crlf();
    test_parse_hash_without_space_is_not_a_comment();
    test_parse_last_definition_wins();
    test_parse_ignores_lines_without_equals_and_keeps_empty_values();
    test_real_environment_overrides_env_file();
    test_empty_real_environment_value_counts_as_unset();
    test_defaults_when_key_missing();
    test_get_int_parses_and_rejects_garbage();
    test_get_bool_accepts_common_spellings_and_rejects_garbage();
    test_require_string_throws_naming_the_key();
    test_from_file_loads_and_missing_file_is_not_an_error();
    test_env_file_path_honors_env_file_variable();
    std::printf("test_env_config: all tests passed\n");
    return 0;
}
