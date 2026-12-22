#ifndef ENV_CONFIG_HPP
#define ENV_CONFIG_HPP

// Header-only configuration loader for the EPP application.
//
// Lookup order for every key (first match wins):
//   1. Real process environment variable (non-empty value).
//   2. Entry in the .env file (non-empty value).
//   3. Default passed by the caller.
//
// .env location: the ENV_FILE variable if set and non-empty, otherwise ./.env
// A missing .env file is not an error; Config::file_loaded() reports it.
//
// Parsing rules (see README.md, "Configuration"):
//   - One KEY=VALUE pair per line. Surrounding whitespace and CR/LF are trimmed.
//   - Blank lines and lines starting with '#' are ignored.
//   - Lines without '=' or with an empty key are ignored.
//   - A value wrapped in matching ' or " quotes is taken literally between the quotes.
//   - Unquoted values end at an inline comment: a '#' at the start of the value or
//     preceded by a space or tab. A '#' inside a word (abc#def) is kept.
//   - Duplicate keys: the last definition wins.
//
// Written for C++11 so it compiles with the Jetson DeepStream toolchain defaults.

#include <cctype>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace envcfg {

inline std::string trim(const std::string& s) {
    const char* ws = " \t\r\n";
    std::string::size_type begin = s.find_first_not_of(ws);
    if (begin == std::string::npos) return std::string();
    std::string::size_type end = s.find_last_not_of(ws);
    return s.substr(begin, end - begin + 1);
}

inline std::string strip_value(const std::string& raw) {
    if (raw.empty()) return raw;

    char first = raw[0];
    if (first == '"' || first == '\'') {
        std::string::size_type close = raw.find(first, 1);
        if (close == std::string::npos) return raw.substr(1);  // unterminated: keep the rest
        return raw.substr(1, close - 1);
    }

    // Unquoted: cut at an inline comment.
    for (std::string::size_type i = 0; i < raw.size(); ++i) {
        if (raw[i] == '#' && (i == 0 || raw[i - 1] == ' ' || raw[i - 1] == '\t')) {
            return trim(raw.substr(0, i));
        }
    }
    return raw;
}

inline std::map<std::string, std::string> parse_env_text(const std::string& text) {
    std::map<std::string, std::string> values;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        std::string t = trim(line);
        if (t.empty() || t[0] == '#') continue;

        std::string::size_type eq = t.find('=');
        if (eq == std::string::npos) continue;

        std::string key = trim(t.substr(0, eq));
        if (key.empty()) continue;

        values[key] = strip_value(trim(t.substr(eq + 1)));
    }
    return values;
}

// Replaces every occurrence of `from` in `text` with `to`. Empty `from` is a no-op.
inline std::string replace_all(const std::string& text, const std::string& from, const std::string& to) {
    if (from.empty()) return text;
    std::string out;
    std::string::size_type pos = 0;
    while (true) {
        std::string::size_type hit = text.find(from, pos);
        if (hit == std::string::npos) break;
        out.append(text, pos, hit - pos);
        out.append(to);
        pos = hit + from.size();
    }
    out.append(text, pos, std::string::npos);
    return out;
}

// Stream id from a trimmed [roi-filtering-stream-N] header line. False for any other line.
inline bool roi_stream_header_id(const std::string& trimmed_line, int& id) {
    const std::string prefix = "[roi-filtering-stream-";
    if (trimmed_line.compare(0, prefix.size(), prefix) != 0) return false;
    std::string::size_type close = trimmed_line.find(']', prefix.size());
    if (close == std::string::npos) return false;
    std::string digits = trimmed_line.substr(prefix.size(), close - prefix.size());
    if (digits.empty()) return false;
    for (std::string::size_type i = 0; i < digits.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(digits[i]))) return false;
    }
    id = std::atoi(digits.c_str());
    return true;
}

// Stream ids declared by active [roi-filtering-stream-N] group headers in an nvdsanalytics config.
inline std::set<int> roi_stream_ids(const std::string& config_text) {
    std::set<int> ids;
    std::istringstream in(config_text);
    std::string line;
    while (std::getline(in, line)) {
        int id = 0;
        if (roi_stream_header_id(trim(line), id)) ids.insert(id);
    }
    return ids;
}

// Strict integer token: optional sign, digits only, within int range.
inline bool parse_int_token(const std::string& token, int& out) {
    std::string::size_type i = (!token.empty() && (token[0] == '-' || token[0] == '+')) ? 1 : 0;
    if (i >= token.size()) return false;
    for (std::string::size_type k = i; k < token.size(); ++k) {
        if (!std::isdigit(static_cast<unsigned char>(token[k]))) return false;
    }
    errno = 0;
    long parsed = std::strtol(token.c_str(), NULL, 10);
    if (errno == ERANGE || parsed < INT_MIN || parsed > INT_MAX) return false;
    out = static_cast<int>(parsed);
    return true;
}

// Parses a "x;y;x;y;..." polygon value. Valid only with >= 3 points, an even number of
// integer coordinates and non-zero area (shoelace formula). Zero polygons are degenerate.
inline bool parse_roi_polygon(const std::string& value, std::vector<std::pair<int, int>>& points) {
    std::vector<int> coords;
    std::string::size_type start = 0;
    while (true) {
        std::string::size_type semi = value.find(';', start);
        std::string token = trim(value.substr(start, semi == std::string::npos ? std::string::npos : semi - start));
        int v = 0;
        if (!parse_int_token(token, v)) return false;
        coords.push_back(v);
        if (semi == std::string::npos) break;
        start = semi + 1;
    }
    if (coords.size() % 2 != 0 || coords.size() < 6) return false;

    const std::vector<int>::size_type n = coords.size() / 2;
    long long twice_area = 0;
    for (std::vector<int>::size_type i = 0; i < n; ++i) {
        std::vector<int>::size_type j = (i + 1) % n;
        long long xi = coords[2 * i], yi = coords[2 * i + 1];
        long long xj = coords[2 * j], yj = coords[2 * j + 1];
        twice_area += xi * yj - xj * yi;
    }
    if (twice_area == 0) return false;

    points.clear();
    for (std::vector<int>::size_type i = 0; i < n; ++i) {
        points.push_back(std::make_pair(coords[2 * i], coords[2 * i + 1]));
    }
    return true;
}

// Column polygons per stream id, read from active `roi-columna=` lines inside [roi-filtering-stream-N]
// sections. Commented lines, other sections and invalid polygons (see parse_roi_polygon) are ignored.
// If a section has several valid lines, the last one wins, as a repeated key does in the config.
// Streams without a valid polygon are absent from the result.
inline std::map<int, std::vector<std::pair<int, int>>> roi_columna_polygons(const std::string& config_text) {
    std::map<int, std::vector<std::pair<int, int>>> polygons;
    std::istringstream in(config_text);
    std::string line;
    bool in_roi_stream = false;
    int current = -1;
    while (std::getline(in, line)) {
        std::string t = trim(line);
        if (t.empty() || t[0] == '#') continue;
        if (t[0] == '[') {
            in_roi_stream = roi_stream_header_id(t, current);  // any other header leaves the group
            continue;
        }
        std::string::size_type eq = t.find('=');
        if (!in_roi_stream || eq == std::string::npos) continue;
        if (trim(t.substr(0, eq)) != "roi-columna") continue;

        std::vector<std::pair<int, int>> points;
        if (parse_roi_polygon(strip_value(trim(t.substr(eq + 1))), points)) polygons[current] = points;
    }
    return polygons;
}

// Grid for nvmultistreamtiler: cols = ceil(sqrt(n)), rows = ceil(n / cols).
// n = 2 gives 1x2, the layout the application has always used. n < 1 is clamped to 1.
inline void tiler_grid(int camera_count, int& rows, int& cols) {
    int n = camera_count < 1 ? 1 : camera_count;
    cols = 1;
    while (cols * cols < n) ++cols;
    rows = (n + cols - 1) / cols;
}

// Appends a no-ROI group for every stream id in [0, camera_count) that has no group yet.
// A zero polygon matches nothing, so the camera keeps PPE detection and gets no ROI events.
inline std::string with_default_roi_groups(const std::string& config_text, int camera_count) {
    std::set<int> present = roi_stream_ids(config_text);
    std::string out = config_text;
    for (int id = 0; id < camera_count; ++id) {
        if (present.count(id)) continue;
        if (!out.empty() && out[out.size() - 1] != '\n') out += '\n';
        std::ostringstream group;
        group << "\n[roi-filtering-stream-" << id << "]\n"
              << "enable=1\n"
              << "# Added by env_config: no ROI for this camera (PPE only)\n"
              << "roi-columna=0;0;0;0;0;0;0;0\n"
              << "class-id=0\n";
        out += group.str();
    }
    return out;
}

// Returns ENV_FILE when set and non-empty, otherwise ".env" in the working directory.
inline std::string env_file_path() {
    const char* override_path = std::getenv("ENV_FILE");
    if (override_path && *override_path) return override_path;
    return ".env";
}

class Config {
public:
    // Loads a .env file. A missing or unreadable file yields an empty file layer.
    static Config from_file(const std::string& path) {
        Config cfg;
        std::ifstream in(path.c_str());
        if (!in) return cfg;
        std::ostringstream buf;
        buf << in.rdbuf();
        cfg.values_ = parse_env_text(buf.str());
        cfg.file_loaded_ = true;
        return cfg;
    }

    // Builds the file layer from already-read .env text (used by tests).
    static Config from_text(const std::string& text) {
        Config cfg;
        cfg.values_ = parse_env_text(text);
        cfg.file_loaded_ = true;
        return cfg;
    }

    bool file_loaded() const { return file_loaded_; }

    bool has(const std::string& key) const {
        bool found = false;
        lookup(key, found);
        return found;
    }

    std::string get_string(const std::string& key, const std::string& fallback) const {
        bool found = false;
        std::string value = lookup(key, found);
        return found ? value : fallback;
    }

    // Throws std::runtime_error naming the key when it is not set anywhere.
    std::string require_string(const std::string& key) const {
        bool found = false;
        std::string value = lookup(key, found);
        if (!found) {
            throw std::runtime_error("required setting " + key +
                                     " is not set (define it in the environment or in .env)");
        }
        return value;
    }

    // Throws std::runtime_error when the value is present but not a valid int.
    int get_int(const std::string& key, int fallback) const {
        bool found = false;
        std::string value = lookup(key, found);
        if (!found) return fallback;

        errno = 0;
        char* end = NULL;
        long parsed = std::strtol(value.c_str(), &end, 10);
        if (end == value.c_str() || *end != '\0' || errno == ERANGE ||
            parsed < INT_MIN || parsed > INT_MAX) {
            throw std::runtime_error(key + " must be an integer, got '" + value + "'");
        }
        return static_cast<int>(parsed);
    }

    // Accepts true/false, yes/no, on/off, 1/0 (case-insensitive).
    bool get_bool(const std::string& key, bool fallback) const {
        bool found = false;
        std::string value = lookup(key, found);
        if (!found) return fallback;

        std::string lower;
        for (std::string::size_type i = 0; i < value.size(); ++i) {
            lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(value[i]))));
        }
        if (lower == "1" || lower == "true" || lower == "yes" || lower == "on") return true;
        if (lower == "0" || lower == "false" || lower == "no" || lower == "off") return false;
        throw std::runtime_error(key + " must be a boolean (true/false, yes/no, on/off, 1/0), got '" +
                                 value + "'");
    }

private:
    Config() : file_loaded_(false) {}

    // Real environment wins over the file layer. Empty values count as unset.
    std::string lookup(const std::string& key, bool& found) const {
        found = false;
        const char* env_value = std::getenv(key.c_str());
        if (env_value && *env_value) {
            found = true;
            return std::string(env_value);
        }
        std::map<std::string, std::string>::const_iterator it = values_.find(key);
        if (it != values_.end() && !it->second.empty()) {
            found = true;
            return it->second;
        }
        return std::string();
    }

    std::map<std::string, std::string> values_;
    bool file_loaded_;
};

// ALERT_COOLDOWN_SECONDS: integer >= 0 (0 disables the cooldown). Unset or empty gives `fallback`.
// Throws std::runtime_error naming the key for a non-integer ("abc", "1.5") or a negative value.
inline int alert_cooldown_seconds(const Config& cfg, int fallback) {
    int seconds = cfg.get_int("ALERT_COOLDOWN_SECONDS", fallback);
    if (seconds < 0) {
        throw std::runtime_error("ALERT_COOLDOWN_SECONDS must be 0 or more, got " + std::to_string(seconds));
    }
    return seconds;
}

// RTSP_STALL_SECONDS: integer >= 1. A camera with no frame for this long is restarted. Unset or empty gives `fallback`.
// Throws std::runtime_error naming the key for a non-integer, zero or negative value.
inline int rtsp_stall_seconds(const Config& cfg, int fallback) {
    int seconds = cfg.get_int("RTSP_STALL_SECONDS", fallback);
    if (seconds < 1) {
        throw std::runtime_error("RTSP_STALL_SECONDS must be 1 or more, got " + std::to_string(seconds));
    }
    return seconds;
}

// RTSP_GIVEUP_SECONDS: integer >= 0 (0 disables give-up). Unset or empty gives `fallback`.
// Throws std::runtime_error naming the key for a non-integer or a negative value.
inline int rtsp_giveup_seconds(const Config& cfg, int fallback) {
    int seconds = cfg.get_int("RTSP_GIVEUP_SECONDS", fallback);
    if (seconds < 0) {
        throw std::runtime_error("RTSP_GIVEUP_SECONDS must be 0 or more, got " + std::to_string(seconds));
    }
    return seconds;
}

// BUZZER_REPEAT_SECONDS: integer >= 2. While a helmet or short-sleeves infraction keeps being detected, the buzzer
// repeats at this interval. Unset or empty gives `fallback`.
// Throws std::runtime_error naming the key for a non-integer, or for a value below 2.
inline int buzzer_repeat_seconds(const Config& cfg, int fallback) {
    int seconds = cfg.get_int("BUZZER_REPEAT_SECONDS", fallback);
    if (seconds < 2) {
        throw std::runtime_error("BUZZER_REPEAT_SECONDS must be 2 or more, got " + std::to_string(seconds));
    }
    return seconds;
}

}  // namespace envcfg

#endif  // ENV_CONFIG_HPP
