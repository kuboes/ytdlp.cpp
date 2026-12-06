// Port of yt_dlp/cache.py (91 lines). See the header for the
// deliberate differences from Python.
#include "cache.hpp"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <pwd.h>
#include <vector>

namespace ytdlp {
namespace {

// ---------- expand_path ----------

std::string expanduser_posix(const std::string& path) {
    if (path.empty() || path[0] != '~') return path;
    size_t slash = path.find('/');
    std::string user = slash == std::string::npos ? path.substr(1) : path.substr(1, slash - 1);
    std::string rest = slash == std::string::npos ? "" : path.substr(slash);
    std::string home;
    if (user.empty()) {
        const char* h = std::getenv("HOME");
        if (h && *h) {
            home = h;
        } else {
            struct passwd* pw = getpwuid(getuid());
            if (pw) home = pw->pw_dir;
        }
    } else {
        struct passwd* pw = getpwnam(user.c_str());
        if (pw) home = pw->pw_dir;
    }
    if (home.empty()) return path;  // unknown user: unchanged (like Python)
    return home + rest;
}

bool is_var_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

std::string expandvars_posix(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size();) {
        if (s[i] != '$') {
            out += s[i++];
            continue;
        }
        if (i + 1 < s.size() && s[i + 1] == '{') {
            size_t close = s.find('}', i + 2);
            if (close == std::string::npos) {
                out += s[i++];
                continue;
            }
            std::string name = s.substr(i + 2, close - (i + 2));
            const char* val = name.empty() ? nullptr : std::getenv(name.c_str());
            if (val) {
                out += val;
            } else {
                out += s.substr(i, close - i + 1);
            }
            i = close + 1;
            continue;
        }
        if (i + 1 < s.size() && is_var_char(s[i + 1])) {
            size_t j = i + 1;
            while (j < s.size() && is_var_char(s[j])) ++j;
            std::string name = s.substr(i + 1, j - (i + 1));
            const char* val = std::getenv(name.c_str());
            if (val) {
                out += val;
            } else {
                out += s.substr(i, j - i);
            }
            i = j;
            continue;
        }
        out += s[i++];
    }
    return out;
}

// ---------- version_tuple (strict, non-lenient) ----------

std::vector<long long> version_tuple_strict(const std::string& v) {
    std::vector<long long> out;
    size_t start = 0;
    while (true) {
        size_t end = v.find_first_of("-.", start);
        std::string part = v.substr(start, end == std::string::npos ? std::string::npos : end - start);
        // Python int(): strip surrounding whitespace, optional sign, digits.
        size_t b = part.find_first_not_of(" \t\n\r\f\v");
        size_t e = part.find_last_not_of(" \t\n\r\f\v");
        std::string t = b == std::string::npos ? "" : part.substr(b, e - b + 1);
        size_t i = 0;
        if (i < t.size() && (t[i] == '+' || t[i] == '-')) ++i;
        if (i >= t.size()) throw std::invalid_argument("invalid version part: '" + part + "'");
        for (size_t k = i; k < t.size(); ++k) {
            if (!std::isdigit(static_cast<unsigned char>(t[k]))) {
                throw std::invalid_argument("invalid version part: '" + part + "'");
            }
        }
        out.push_back(std::stoll(t));
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return out;
}

// Lexicographic compare; shorter is smaller when it is a prefix.
int version_compare(const std::vector<long long>& a, const std::vector<long long>& b) {
    size_t n = std::min(a.size(), b.size());
    for (size_t i = 0; i < n; ++i) {
        if (a[i] != b[i]) return a[i] < b[i] ? -1 : 1;
    }
    if (a.size() == b.size()) return 0;
    return a.size() < b.size() ? -1 : 1;
}

// ---------- minimal JSON ----------

void skip_ws(const std::string& s, size_t& i) {
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) ++i;
}

std::string parse_json_string(const std::string& s, size_t& i) {
    // Assumes s[i] == '"'. Returns the unescaped string.
    if (i >= s.size() || s[i] != '"') throw std::invalid_argument("expected JSON string");
    ++i;
    std::string out;
    while (i < s.size()) {
        char c = s[i];
        if (c == '"') {
            ++i;
            return out;
        }
        if (c == '\\') {
            ++i;
            if (i >= s.size()) break;
            char e = s[i];
            switch (e) {
                case '"': out += '"'; ++i; break;
                case '\\': out += '\\'; ++i; break;
                case '/': out += '/'; ++i; break;
                case 'b': out += '\b'; ++i; break;
                case 'f': out += '\f'; ++i; break;
                case 'n': out += '\n'; ++i; break;
                case 'r': out += '\r'; ++i; break;
                case 't': out += '\t'; ++i; break;
                case 'u': {
                    if (i + 4 >= s.size()) throw std::invalid_argument("bad \\u escape");
                    auto hex = [&](size_t pos) -> uint32_t {
                        uint32_t v = 0;
                        for (size_t k = 0; k < 4; ++k) {
                            char h = s[pos + k];
                            v <<= 4;
                            if (h >= '0' && h <= '9') v |= static_cast<uint32_t>(h - '0');
                            else if (h >= 'a' && h <= 'f') v |= static_cast<uint32_t>(h - 'a' + 10);
                            else if (h >= 'A' && h <= 'F') v |= static_cast<uint32_t>(h - 'A' + 10);
                            else throw std::invalid_argument("bad \\u escape");
                        }
                        return v;
                    };
                    uint32_t cp = hex(i + 1);
                    i += 5;
                    if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < s.size() && s[i] == '\\' &&
                        s[i + 1] == 'u') {
                        uint32_t lo = hex(i + 2);
                        if (lo >= 0xDC00 && lo <= 0xDFFF) {
                            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                            i += 6;
                        }
                    }
                    if (cp < 0x80) {
                        out += static_cast<char>(cp);
                    } else if (cp < 0x800) {
                        out += static_cast<char>(0xC0 | (cp >> 6));
                        out += static_cast<char>(0x80 | (cp & 0x3F));
                    } else if (cp < 0x10000) {
                        out += static_cast<char>(0xE0 | (cp >> 12));
                        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                        out += static_cast<char>(0x80 | (cp & 0x3F));
                    } else {
                        out += static_cast<char>(0xF0 | (cp >> 18));
                        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
                        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                        out += static_cast<char>(0x80 | (cp & 0x3F));
                    }
                    break;
                }
                default: throw std::invalid_argument("bad JSON escape");
            }
            continue;
        }
        if (static_cast<unsigned char>(c) < 0x20) throw std::invalid_argument("control char in string");
        out += c;
        ++i;
    }
    throw std::invalid_argument("unterminated JSON string");
}

void skip_json_value(const std::string& s, size_t& i);

void skip_json_number(const std::string& s, size_t& i) {
    size_t start = i;
    if (i < s.size() && s[i] == '-') ++i;
    if (i >= s.size() || !std::isdigit(static_cast<unsigned char>(s[i]))) {
        throw std::invalid_argument("bad JSON number");
    }
    if (s[i] == '0') {
        ++i;
    } else {
        while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) ++i;
    }
    if (i < s.size() && s[i] == '.') {
        ++i;
        if (i >= s.size() || !std::isdigit(static_cast<unsigned char>(s[i]))) {
            throw std::invalid_argument("bad JSON number");
        }
        while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) ++i;
    }
    if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
        ++i;
        if (i < s.size() && (s[i] == '+' || s[i] == '-')) ++i;
        if (i >= s.size() || !std::isdigit(static_cast<unsigned char>(s[i]))) {
            throw std::invalid_argument("bad JSON number");
        }
        while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) ++i;
    }
    (void)start;
}

void skip_json_value(const std::string& s, size_t& i) {
    skip_ws(s, i);
    if (i >= s.size()) throw std::invalid_argument("unexpected end of JSON");
    char c = s[i];
    if (c == '"') {
        (void)parse_json_string(s, i);
    } else if (c == '{') {
        ++i;
        skip_ws(s, i);
        if (i < s.size() && s[i] == '}') {
            ++i;
            return;
        }
        while (true) {
            skip_ws(s, i);
            (void)parse_json_string(s, i);
            skip_ws(s, i);
            if (i >= s.size() || s[i] != ':') throw std::invalid_argument("expected ':' in object");
            ++i;
            skip_json_value(s, i);
            skip_ws(s, i);
            if (i < s.size() && s[i] == ',') {
                ++i;
                continue;
            }
            if (i < s.size() && s[i] == '}') {
                ++i;
                return;
            }
            throw std::invalid_argument("expected ',' or '}' in object");
        }
    } else if (c == '[') {
        ++i;
        skip_ws(s, i);
        if (i < s.size() && s[i] == ']') {
            ++i;
            return;
        }
        while (true) {
            skip_json_value(s, i);
            skip_ws(s, i);
            if (i < s.size() && s[i] == ',') {
                ++i;
                continue;
            }
            if (i < s.size() && s[i] == ']') {
                ++i;
                return;
            }
            throw std::invalid_argument("expected ',' or ']' in array");
        }
    } else if (s.compare(i, 4, "true") == 0) {
        i += 4;
    } else if (s.compare(i, 5, "false") == 0) {
        i += 5;
    } else if (s.compare(i, 4, "null") == 0) {
        i += 4;
    } else {
        skip_json_number(s, i);
    }
}

void validate_json(const std::string& s) {
    size_t i = 0;
    skip_json_value(s, i);
    skip_ws(s, i);
    if (i != s.size()) throw std::invalid_argument("trailing data after JSON value");
}

// Find a top-level object member. Returns false when the top level is
// not an object. When found, raw_begin/raw_end span the raw value and
// is_string / string_value describe it when it is a string.
bool find_object_member(const std::string& s, const std::string& key, size_t& raw_begin,
                        size_t& raw_end, bool& is_string, std::string& string_value) {
    size_t i = 0;
    skip_ws(s, i);
    if (i >= s.size() || s[i] != '{') return false;
    ++i;
    skip_ws(s, i);
    if (i < s.size() && s[i] == '}') return false;
    while (true) {
        skip_ws(s, i);
        std::string name = parse_json_string(s, i);
        skip_ws(s, i);
        if (i >= s.size() || s[i] != ':') throw std::invalid_argument("expected ':' in object");
        ++i;
        skip_ws(s, i);
        size_t vb = i;
        if (name == key) {
            is_string = (i < s.size() && s[i] == '"');
            if (is_string) string_value = parse_json_string(s, i);
            else skip_json_value(s, i);
            raw_begin = vb;
            raw_end = i;
            return true;
        }
        skip_json_value(s, i);
        skip_ws(s, i);
        if (i < s.size() && s[i] == ',') {
            ++i;
            continue;
        }
        return false;
    }
}

// url-quote with safe='' (urllib.parse.quote(key, safe='')), then
// replace '%' with ','.
std::string quote_key(const std::string& key) {
    static const char* kHex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : key) {
        bool safe = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                    (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-' || c == '~';
        if (safe) {
            out += static_cast<char>(c);
        } else {
            out += '%';
            out += kHex[c >> 4];
            out += kHex[c & 0xF];
        }
    }
    for (char& c : out) {
        if (c == '%') c = ',';
    }
    return out;
}

bool valid_section(const std::string& section) {
    if (section.empty()) return false;
    for (unsigned char c : section) {
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-' || c >= 0x80;
        if (!ok) return false;
    }
    return true;
}

std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open file: " + path);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

// Atomic JSON write: temp file in the same dir + rename, mode 0666 & ~umask.
void write_json_file_atomic(const std::string& content, const std::string& fn) {
    std::filesystem::path p(fn);
    std::string dir = p.parent_path().string();
    std::string tmp = (std::filesystem::path(dir) /
                       (p.filename().string() + "." + std::to_string(::getpid()) + ".tmp"))
                          .string();
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) throw std::runtime_error("cannot create temp file: " + tmp);
        out << content;
        out.flush();
        if (!out) {
            std::remove(tmp.c_str());
            throw std::runtime_error("cannot write temp file: " + tmp);
        }
    }
    mode_t mask = ::umask(0);
    ::umask(mask);
    ::chmod(tmp.c_str(), 0666 & ~mask);
    if (::rename(tmp.c_str(), fn.c_str()) != 0) {
        std::remove(tmp.c_str());
        throw std::runtime_error(std::string("cannot rename temp file to ") + fn + ": " +
                                 std::strerror(errno));
    }
}

}  // namespace

std::string expand_path(const std::string& s) {
    return expandvars_posix(expanduser_posix(s));
}

Cache::Cache(CacheConfig config, CacheCallbacks callbacks)
    : config_(std::move(config)), cb_(std::move(callbacks)) {}

std::string Cache::root_dir() const {
    std::string res;
    if (config_.cache_dir.has_value()) {
        res = *config_.cache_dir;
    } else {
        const char* xdg = std::getenv("XDG_CACHE_HOME");
        std::string cache_root = xdg ? xdg : "~/.cache";
        if (cache_root.empty()) {
            res = "yt-dlp";
        } else if (cache_root.back() == '/') {
            res = cache_root + "yt-dlp";
        } else {
            res = cache_root + "/yt-dlp";
        }
    }
    return expand_path(res);
}

std::string Cache::cache_filename(const std::string& section, const std::string& key,
                                  const std::string& dtype) const {
    if (!valid_section(section)) {
        throw std::invalid_argument("invalid section '" + section + "'");
    }
    std::string qkey = quote_key(key);
    return (std::filesystem::path(root_dir()) / section / (qkey + "." + dtype)).string();
}

void Cache::store(const std::string& section, const std::string& key,
                  const std::string& data_json, const std::string& dtype) {
    if (dtype != "json") {
        throw std::invalid_argument("dtype must be 'json'");
    }
    if (!config_.enabled) return;
    std::string fn = cache_filename(section, key, dtype);
    std::string wrapped;
    try {
        validate_json(data_json);  // throws invalid_argument on bad data
        wrapped = "{\"yt-dlp_version\": \"" + std::string(kYtDlpVersion) +
                  "\", \"data\": " + data_json + "}";
        std::filesystem::path dir = std::filesystem::path(fn).parent_path();
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        if (ec) throw std::runtime_error("cannot create directory " + dir.string() + ": " + ec.message());
        cb_.write_debug("Saving " + section + "." + key + " to cache");
        write_json_file_atomic(wrapped, fn);
    } catch (const std::exception& e) {
        cb_.report_warning("Writing cache to '" + fn + "' failed: " + e.what());
    }
}

std::optional<std::string> Cache::load(const std::string& section, const std::string& key,
                                       const std::string& dtype,
                                       std::optional<std::string> min_ver) {
    if (dtype != "json") {
        throw std::invalid_argument("dtype must be 'json'");
    }
    if (!config_.enabled) return std::nullopt;
    std::string fn = cache_filename(section, key, dtype);
    std::string content;
    try {
        content = read_file(fn);
    } catch (const std::exception&) {
        return std::nullopt;  // OSError: suppressed, like Python
    }
    cb_.write_debug("Loading " + section + "." + key + " from cache");
    try {
        validate_json(content);  // json.load: malformed JSON -> warning path
        size_t raw_begin = 0, raw_end = 0;
        bool is_string = false;
        std::string version;
        bool has_version = find_object_member(content, "yt-dlp_version", raw_begin, raw_end,
                                              is_string, version);
        if (!has_version) {
            // Backward compatibility: the whole file is the data.
            validate_json(content);
            if (min_ver.has_value() &&
                version_compare(version_tuple_strict("2022.08.19"),
                                version_tuple_strict(*min_ver)) < 0) {
                cb_.write_debug("Discarding old cache from version 2022.08.19 (needs " + *min_ver + ")");
                return std::nullopt;
            }
            return content;
        }
        if (!is_string) {
            // Python: traverse_obj returns the value, version_tuple()
            // then raises TypeError (not caught by load()).
            throw std::runtime_error("yt-dlp_version is not a string");
        }
        if (version.empty()) {
            // Falsy version: same backward-compat path as a missing one.
            validate_json(content);
            if (min_ver.has_value() &&
                version_compare(version_tuple_strict("2022.08.19"),
                                version_tuple_strict(*min_ver)) < 0) {
                cb_.write_debug("Discarding old cache from version 2022.08.19 (needs " + *min_ver + ")");
                return std::nullopt;
            }
            return content;
        }
        if (min_ver.has_value() &&
            version_compare(version_tuple_strict(version), version_tuple_strict(*min_ver)) < 0) {
            cb_.write_debug("Discarding old cache from version " + version + " (needs " + *min_ver + ")");
            return std::nullopt;
        }
        bool data_is_string = false;
        std::string data_string;
        size_t db = 0, de = 0;
        if (!find_object_member(content, "data", db, de, data_is_string, data_string)) {
            throw std::invalid_argument("missing 'data' key");
        }
        (void)data_is_string;
        return content.substr(db, de - db);
    } catch (const std::runtime_error& e) {
        // Python only catches (ValueError, KeyError) here; a
        // std::runtime_error (non-string version) propagates.
        throw;
    } catch (const std::invalid_argument&) {
        struct stat st {};
        std::string size_str;
        if (::stat(fn.c_str(), &st) == 0) {
            size_str = std::to_string(st.st_size);
        } else {
            size_str = std::strerror(errno);
        }
        cb_.report_warning("Cache retrieval from " + fn + " failed (" + size_str + ")");
        return std::nullopt;
    }
}

void Cache::remove() {
    if (!config_.enabled) {
        cb_.to_screen("Cache is disabled (Did you combine --no-cache-dir and --rm-cache-dir?)");
        return;
    }
    std::string cachedir = root_dir();
    if (cachedir.find("cache") == std::string::npos &&
        cachedir.find("tmp") == std::string::npos) {
        throw std::runtime_error("Not removing directory " + cachedir +
                                 " - this does not look like a cache dir");
    }
    cb_.to_screen("Removing cache dir " + cachedir + " .");
    std::error_code ec;
    if (std::filesystem::exists(cachedir, ec)) {
        cb_.to_screen(".");
        std::filesystem::remove_all(cachedir, ec);
        if (ec) throw std::runtime_error("cannot remove " + cachedir + ": " + ec.message());
    }
    cb_.to_screen(".");
}

}  // namespace ytdlp
