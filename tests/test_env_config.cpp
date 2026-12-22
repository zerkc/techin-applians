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
#include <map>
#include <set>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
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

static void test_rtsp_stall_seconds_parsing() {
    unsetenv("RTSP_STALL_SECONDS");
    // Unset and empty fall back to the caller's default (15).
    assert(envcfg::rtsp_stall_seconds(Config::from_text(""), 15) == 15);
    assert(envcfg::rtsp_stall_seconds(Config::from_text("RTSP_STALL_SECONDS=\n"), 15) == 15);
    // Valid integers from 1 up.
    assert(envcfg::rtsp_stall_seconds(Config::from_text("RTSP_STALL_SECONDS=1\n"), 15) == 1);
    assert(envcfg::rtsp_stall_seconds(Config::from_text("RTSP_STALL_SECONDS=30\n"), 15) == 30);
    // Zero, negative, non-integer and garbage values are startup errors that name the key.
    assert(throws_with([&] { envcfg::rtsp_stall_seconds(Config::from_text("RTSP_STALL_SECONDS=0\n"), 15); }, "RTSP_STALL_SECONDS"));
    assert(throws_with([&] { envcfg::rtsp_stall_seconds(Config::from_text("RTSP_STALL_SECONDS=-5\n"), 15); }, "RTSP_STALL_SECONDS"));
    assert(throws_with([&] { envcfg::rtsp_stall_seconds(Config::from_text("RTSP_STALL_SECONDS=abc\n"), 15); }, "RTSP_STALL_SECONDS"));
    assert(throws_with([&] { envcfg::rtsp_stall_seconds(Config::from_text("RTSP_STALL_SECONDS=1.5\n"), 15); }, "RTSP_STALL_SECONDS"));
}

static void test_rtsp_giveup_seconds_parsing() {
    unsetenv("RTSP_GIVEUP_SECONDS");
    // Unset and empty fall back to the caller's default (300).
    assert(envcfg::rtsp_giveup_seconds(Config::from_text(""), 300) == 300);
    assert(envcfg::rtsp_giveup_seconds(Config::from_text("RTSP_GIVEUP_SECONDS=\n"), 300) == 300);
    // 0 is valid and disables give-up; positive integers are accepted.
    assert(envcfg::rtsp_giveup_seconds(Config::from_text("RTSP_GIVEUP_SECONDS=0\n"), 300) == 0);
    assert(envcfg::rtsp_giveup_seconds(Config::from_text("RTSP_GIVEUP_SECONDS=600\n"), 300) == 600);
    // Negative, non-integer and garbage values are startup errors that name the key.
    assert(throws_with([&] { envcfg::rtsp_giveup_seconds(Config::from_text("RTSP_GIVEUP_SECONDS=-1\n"), 300); }, "RTSP_GIVEUP_SECONDS"));
    assert(throws_with([&] { envcfg::rtsp_giveup_seconds(Config::from_text("RTSP_GIVEUP_SECONDS=abc\n"), 300); }, "RTSP_GIVEUP_SECONDS"));
    assert(throws_with([&] { envcfg::rtsp_giveup_seconds(Config::from_text("RTSP_GIVEUP_SECONDS=1.5\n"), 300); }, "RTSP_GIVEUP_SECONDS"));
}

static void test_buzzer_repeat_seconds_parsing() {
    unsetenv("BUZZER_REPEAT_SECONDS");
    // Unset and empty fall back to the caller's default (5).
    assert(envcfg::buzzer_repeat_seconds(Config::from_text(""), 5) == 5);
    assert(envcfg::buzzer_repeat_seconds(Config::from_text("BUZZER_REPEAT_SECONDS=\n"), 5) == 5);
    // Valid integers from 2 up; 2 is the minimum and is accepted.
    assert(envcfg::buzzer_repeat_seconds(Config::from_text("BUZZER_REPEAT_SECONDS=2\n"), 5) == 2);
    assert(envcfg::buzzer_repeat_seconds(Config::from_text("BUZZER_REPEAT_SECONDS=5\n"), 5) == 5);
    assert(envcfg::buzzer_repeat_seconds(Config::from_text("BUZZER_REPEAT_SECONDS=30\n"), 5) == 30);
    // 1, 0, negative, non-integer and garbage values are startup errors that name the key.
    assert(throws_with([&] { envcfg::buzzer_repeat_seconds(Config::from_text("BUZZER_REPEAT_SECONDS=1\n"), 5); }, "BUZZER_REPEAT_SECONDS"));
    assert(throws_with([&] { envcfg::buzzer_repeat_seconds(Config::from_text("BUZZER_REPEAT_SECONDS=0\n"), 5); }, "BUZZER_REPEAT_SECONDS"));
    assert(throws_with([&] { envcfg::buzzer_repeat_seconds(Config::from_text("BUZZER_REPEAT_SECONDS=-3\n"), 5); }, "BUZZER_REPEAT_SECONDS"));
    assert(throws_with([&] { envcfg::buzzer_repeat_seconds(Config::from_text("BUZZER_REPEAT_SECONDS=abc\n"), 5); }, "BUZZER_REPEAT_SECONDS"));
    assert(throws_with([&] { envcfg::buzzer_repeat_seconds(Config::from_text("BUZZER_REPEAT_SECONDS=1.5\n"), 5); }, "BUZZER_REPEAT_SECONDS"));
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

typedef std::map<int, std::vector<std::pair<int, int>>> RoiMap;

// Copy of analytics/v2/config_nvdsanalytics.txt (active stream 0 and 1 polygons, plus commented history).
static const char* const kConfigV2 = R"CFG([property]
enable=1
config-width=1920
config-height=1080
osd-mode=2
display-roi-config=1

[roi-filtering-stream-0]
enable=1
# ROI Histórico Oficial Cámara 555 (Planchado y cerrado en herradura exacta sobre la tapa gris)
#roi-columna=405;380;330;470;460;535;260;660
#roi-columna=150;580;330;270;715;335;515;460
#roi-columna=399;521;539;424;736;497;598;581
roi-columna=405;520;585;410;715;475;515;600
inverse=0
class-id=0

[roi-filtering-stream-1]
enable=1
# ROI Histórico Oficial Cámara 556 (Espejo alineado plano)
#roi-columna=1300;200;1550;150;1650;240;1400;310
#roi-columna=1450;250;1550;185;1750;245;1660;335
#roi-columna=1190;309;1315;243;1503;324;1399;396
roi-columna=1200;300;1300;235;1500;295;1410;385
inverse=0
class-id=0
)CFG";

// Copy of analytics/v1/config_nvdsanalytics.txt: stream 2 is all zeros (no column ROI).
static const char* const kConfigV1 = R"CFG([property]
enable=1
config-width=1920
config-height=1080
osd-mode=2
display-roi-config=1
display-analytics-text=1

[roi-filtering-stream-0]
enable=1
# ROI Histórico Oficial Cámara 555 (Grúa Sudoeste)
roi-columna=1247;381;1123;465;1349;577;1449;471
class-id=0;24;26;28

[roi-filtering-stream-1]
enable=1
# ROI Histórico Oficial Cámara 556 (Grúa Sudeste)
roi-columna=474;461;673;392;792;483;566;579
class-id=0;24;26;28

[roi-filtering-stream-2]
enable=1
# Cámara 554 (Grúa Complementaria) - Libre de columnas y anulada en ceros
roi-columna=0;0;0;0;0;0;0;0
class-id=0
)CFG";

static void test_roi_columna_v2_real_config() {
    RoiMap m = envcfg::roi_columna_polygons(kConfigV2);
    assert(m.size() == 2);
    assert(m.count(0) == 1 && m.count(1) == 1);
    std::vector<std::pair<int, int>> s0 = {{405, 520}, {585, 410}, {715, 475}, {515, 600}};
    std::vector<std::pair<int, int>> s1 = {{1200, 300}, {1300, 235}, {1500, 295}, {1410, 385}};
    assert(m[0] == s0);  // commented history lines are not read
    assert(m[1] == s1);
}

static void test_roi_columna_v1_zero_stream_yields_nothing() {
    RoiMap m = envcfg::roi_columna_polygons(kConfigV1);
    assert(m.size() == 2);
    assert(m.count(2) == 0);  // all-zero polygon is degenerate
    std::vector<std::pair<int, int>> s0 = {{1247, 381}, {1123, 465}, {1349, 577}, {1449, 471}};
    assert(m[0] == s0);
    assert(m.count(1) == 1);
}

static void test_roi_columna_ignores_other_sections() {
    // Same key outside [roi-filtering-stream-N] must not count, and a foreign header ends the group.
    std::string text =
        "[property]\nroi-columna=10;10;50;10;50;50\n"
        "[roi-filtering-stream-0]\nroi-columna=1;1;5;1;5;5\n"
        "[class-attrs-all]\nroi-columna=10;10;50;10;50;50\n"
        "[roi-filtering-stream-3]\nenable=1\n";
    RoiMap m = envcfg::roi_columna_polygons(text);
    assert(m.size() == 1);
    assert(m.count(0) == 1);
    std::vector<std::pair<int, int>> s0 = {{1, 1}, {5, 1}, {5, 5}};
    assert(m[0] == s0);
}

static void test_roi_columna_ignores_commented_lines() {
    std::string text =
        "[roi-filtering-stream-0]\n# roi-columna=0;0;10;0;0;10\n#roi-columna=0;0;10;0;0;10\n"
        "  #roi-columna=0;0;10;0;0;10\n"
        "[roi-filtering-stream-1]\n#[roi-filtering-stream-2]\nroi-columna=0;0;10;0;0;10\n";
    RoiMap m = envcfg::roi_columna_polygons(text);
    assert(m.count(0) == 0);
    assert(m.count(2) == 0);
    assert(m.count(1) == 1);
}

static void test_roi_columna_rejects_invalid_polygons() {
    std::string text =
        "[roi-filtering-stream-0]\nroi-columna=1;1;5;5\n"          // 2 points
        "[roi-filtering-stream-1]\nroi-columna=1;1;5;1;5;5;9\n"    // odd coordinate count
        "[roi-filtering-stream-2]\nroi-columna=1;1;5;x;5;5\n"      // non-numeric
        "[roi-filtering-stream-3]\nroi-columna=1;1;5;;5;5\n"       // empty coordinate
        "[roi-filtering-stream-4]\nroi-columna=1;1;5;5;9;9\n"      // collinear, zero area
        "[roi-filtering-stream-5]\nroi-columna=0;0;0;0;0;0;0;0\n"  // all zeros
        "[roi-filtering-stream-6]\nroi-columna=0;0;10;0;0;10\n";   // valid triangle
    RoiMap m = envcfg::roi_columna_polygons(text);
    assert(m.size() == 1);
    assert(m.count(6) == 1);
    std::vector<std::pair<int, int>> tri = {{0, 0}, {10, 0}, {0, 10}};
    assert(m[6] == tri);
}

static void test_roi_columna_accepts_spacing_crlf_and_inline_comment() {
    std::string text = "[roi-filtering-stream-0]\r\nroi-columna = 0 ; 0 ; 10 ; 0 ; 0 ; 10  # note\r\n";
    RoiMap m = envcfg::roi_columna_polygons(text);
    std::vector<std::pair<int, int>> tri = {{0, 0}, {10, 0}, {0, 10}};
    assert(m.size() == 1 && m[0] == tri);
}

static void test_roi_columna_last_valid_line_wins() {
    std::string text =
        "[roi-filtering-stream-0]\nroi-columna=0;0;10;0;0;10\n"
        "roi-columna=1;1;5;1;5;5\nroi-columna=bad\n";
    RoiMap m = envcfg::roi_columna_polygons(text);
    std::vector<std::pair<int, int>> second = {{1, 1}, {5, 1}, {5, 5}};
    assert(m.size() == 1 && m[0] == second);
    assert(envcfg::roi_columna_polygons("").empty());
}

int main() {
    test_roi_columna_v2_real_config();
    test_roi_columna_v1_zero_stream_yields_nothing();
    test_roi_columna_ignores_other_sections();
    test_roi_columna_ignores_commented_lines();
    test_roi_columna_rejects_invalid_polygons();
    test_roi_columna_accepts_spacing_crlf_and_inline_comment();
    test_roi_columna_last_valid_line_wins();
    test_alert_cooldown_seconds_parsing();
    test_rtsp_stall_seconds_parsing();
    test_rtsp_giveup_seconds_parsing();
    test_buzzer_repeat_seconds_parsing();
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
