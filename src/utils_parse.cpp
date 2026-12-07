#include "utils_parse.hpp"
#include <memory>
#include "utils_date.hpp"
#include "utils_str.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <charconv>
#include <cstdio>
#include <cstring>
#include <random>
#include <regex>
#include <sstream>
#include <openssl/bn.h>
#include <openssl/hmac.h>
#include <openssl/evp.h>

namespace ytdlp {
namespace {

std::string lower_str(std::string s) {
    for (auto& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}
std::string trim_str(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
std::string upper_str(std::string s) {
    for (auto& c : s) c = (char)std::toupper((unsigned char)c);
    return s;
}
// Python int(v): Value number -> trunc; string -> base-10 (or given base)
// with surrounding whitespace stripped; bool -> 0/1.
bool py_int(const Value& v, int base, long long& out) {
    if (v.is_bool()) { out = v.as_bool() ? 1 : 0; return true; }
    if (v.is_number()) {
        double d = v.as_number();
        if (!std::isfinite(d)) return false;
        out = (long long)d;
        return true;
    }
    if (v.is_string()) {
        std::string s = trim_str(v.as_string());
        if (s.empty()) return false;
        try {
            size_t used = 0;
            long long n = std::stoll(s, &used, base == 0 ? 10 : base);
            if (used != s.size()) return false;
            out = n;
            return true;
        } catch (...) { return false; }
    }
    return false;
}
bool py_float(const Value& v, double& out) {
    if (v.is_bool()) { out = v.as_bool() ? 1 : 0; return true; }
    if (v.is_number()) { out = v.as_number(); return true; }
    if (v.is_string()) {
        try {
            size_t used = 0;
            out = std::stod(trim_str(v.as_string()), &used);
            return used == trim_str(v.as_string()).size();
        } catch (...) { return false; }
    }
    return false;
}
std::string b64url_encode(const std::vector<uint8_t>& data) {
    static const char* tbl = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string out;
    for (size_t i = 0; i < data.size(); i += 3) {
        int rem = (int)(data.size() - i);
        uint32_t v = data[i] << 16 | (rem > 1 ? data[i + 1] << 8 : 0) | (rem > 2 ? data[i + 2] : 0);
        out += tbl[(v >> 18) & 63];
        out += tbl[(v >> 12) & 63];
        if (rem > 1) out += tbl[(v >> 6) & 63];
        if (rem > 2) out += tbl[v & 63];
    }
    return out;
}
std::vector<uint8_t> b64url_decode(const std::string& s) {
    std::string t = s;
    while (t.size() % 4) t += '=';
    std::vector<uint8_t> out;
    auto val = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '-' || c == '+') return 62;
        if (c == '_' || c == '/') return 63;
        return -1;
    };
    for (size_t i = 0; i + 3 < t.size() + 1 && i + 1 < t.size(); i += 4) {
        int a = val(t[i]), b = val(t[i + 1]), c2 = t[i + 2] == '=' ? 0 : val(t[i + 2]), d = t[i + 3] == '=' ? 0 : val(t[i + 3]);
        if (a < 0 || b < 0 || c2 < 0 || d < 0) break;
        uint32_t v = (a << 18) | (b << 12) | (c2 << 6) | d;
        out.push_back((uint8_t)(v >> 16));
        if (t[i + 2] != '=') out.push_back((uint8_t)(v >> 8));
        if (t[i + 3] != '=') out.push_back((uint8_t)v);
    }
    return out;
}

}  // namespace

std::optional<long long> int_or_none(const Value& v, double scale, std::optional<long long> def, int base) {
    double invscale = 1;
    if (invscale == 1 && scale < 1) { invscale = (long long)(1 / scale); scale = 1; }
    long long n;
    if (!py_int(v, base, n)) return def;
    // Python: int(v) * invscale // scale (floor division on ints)
    long long scaled = n * (long long)invscale;
    long long sc = (long long)scale;
    if (sc == 0) return def;
    long long q = scaled / sc;
    if ((scaled % sc != 0) && ((scaled < 0) != (sc < 0))) --q;
    return q;
}
std::optional<double> float_or_none(const Value& v, double scale, double invscale, std::optional<double> def) {
    if (v.is_null()) return def;
    if (invscale == 1 && scale < 1) { invscale = (long long)(1 / scale); scale = 1; }
    double d;
    if (!py_float(v, d)) return def;
    return d * invscale / scale;
}
std::optional<std::string> str_or_none(const Value& v, const std::optional<std::string>& def) {
    if (v.is_null()) return def;
    if (v.is_bool()) return v.as_bool() ? "True" : "False";
    if (v.is_number()) {
        double d = v.as_number();
        if (d == std::trunc(d) && std::fabs(d) < 9e15) return std::to_string((long long)d);
        // Python str(float) is the shortest round-trip repr, not %.17g.
        char buf[64];
        auto r = std::to_chars(buf, buf + sizeof buf, d);
        if (r.ec == std::errc()) return std::string(buf, r.ptr);
        std::snprintf(buf, sizeof buf, "%.17g", d);
        return buf;
    }
    if (v.is_string()) return v.as_string();
    return def;
}
std::optional<bool> bool_or_none(const Value& v) {
    if (v.is_bool()) return v.as_bool();
    return std::nullopt;
}
std::optional<std::string> strip_or_none(const Value& v) {
    if (v.is_string()) return trim_str(v.as_string());
    return std::nullopt;
}
std::optional<std::string> url_or_none(const std::string& url) {
    if (url.empty()) return std::nullopt;
    std::string u = trim_str(url);
    static const std::regex re(R"(^(?:(?:https?|rtm(?:pt?[es]?|fp)|ftps?|wss?):)?//)");
    if (!std::regex_search(u, re)) return std::nullopt;
    return u;
}
std::optional<long long> str_to_int(const std::string& s) {
    std::string t = std::regex_replace(s, std::regex(R"([,\.\+])"), "");
    Value v(t);
    long long n;
    if (!py_int(v, 0, n)) return std::nullopt;
    return n;
}
std::optional<long long> str_to_int(const Value& v) {
    if (v.is_number()) return (long long)v.as_number();
    if (v.is_string()) return str_to_int(v.as_string());
    return std::nullopt;
}

std::optional<double> parse_duration(const std::string& s_in) {
    if (s_in.empty()) return std::nullopt;
    std::string s = trim_str(s_in);
    if (s.empty()) return std::nullopt;
    std::optional<double> days, hours, mins, secs, ms;
    // --- Colon form, replicating Python's regex backtracking ---
    // Split on ':'. The last part may carry a '.fraction'. If the last core
    // part has >2 digits while a before-secs part exists, the last part is
    // instead the ms fraction attached with ':' (e.g. '103:050' -> 103.05).
    bool colon_ok = false;
    {
        std::string tmp = s;
        if (!tmp.empty() && (tmp.back() == 'Z' || tmp.back() == 'z')) tmp.pop_back();
        std::vector<std::string> parts;
        size_t pos = 0;
        while (true) {
            size_t f = tmp.find(':', pos);
            if (f == std::string::npos) { parts.push_back(tmp.substr(pos)); break; }
            parts.push_back(tmp.substr(pos, f - pos));
            pos = f + 1;
        }
        auto all_digits = [](const std::string& x) {
            return !x.empty() && std::all_of(x.begin(), x.end(), ::isdigit);
        };
        if (parts.size() >= 1 && parts.size() <= 4) {
            std::string last = parts.back();
            std::string frac;
            size_t dot = last.find('.');
            if (dot != std::string::npos) {
                std::string after = last.substr(dot + 1);
                if (!after.empty() && std::all_of(after.begin(), after.end(), ::isdigit)) {
                    frac = last.substr(dot);
                    last = last.substr(0, dot);
                }
            }
            if (all_digits(last)) {
                std::vector<std::string> core(parts.begin(), parts.end() - 1);
                core.push_back(last);
                std::string ms_str;
                if (!frac.empty()) ms_str = frac;
                else if (core.size() >= 2 && core.back().size() > 2) {
                    // Last part is the ms fraction (':' separator).
                    ms_str = "." + core.back();
                    core.pop_back();
                }
                bool core_ok = true;
                for (auto& c : core) if (!all_digits(c)) core_ok = false;
                if (core_ok && core.size() <= 4) {
                    // secs must be 1-2 digits when a before-secs part exists.
                    if (core.size() > 1 && core.back().size() > 2) core_ok = false;
                    if (core_ok) {
                        colon_ok = true;
                        secs = std::stod(core.back());
                        if (!ms_str.empty()) ms = std::stod("0" + ms_str);
                        std::vector<std::string> before(core.begin(), core.end() - 1);
                        if (before.size() == 3) { days = std::stod(before[0]); hours = std::stod(before[1]); mins = std::stod(before[2]); }
                        else if (before.size() == 2) { hours = std::stod(before[0]); mins = std::stod(before[1]); }
                        else if (before.size() == 1) { mins = std::stod(before[0]); }
                    }
                }
            }
        }
    }
    if (!colon_ok) {
        // ISO 8601 / word form
        static const std::regex iso_re(
            R"(^(?:P?(?:[0-9]+\s*y(?:ears?)?,?\s*)?(?:[0-9]+\s*m(?:onths?)?,?\s*)?(?:[0-9]+\s*w(?:eeks?)?,?\s*)?(?:([0-9]+)\s*d(?:ays?)?,?\s*)?T)?(?:([0-9]+)\s*h(?:(?:ou)?rs?)?,?\s*)?(?:([0-9]+)\s*m(?:in(?:ute)?s?)?,?\s*)?(?:([0-9]+)(\.[0-9]+)?\s*s(?:ec(?:ond)?s?)?\s*)?Z?$)",
            std::regex_constants::icase);
        std::smatch im;
        if (std::regex_match(s, im, iso_re) &&
            (im[1].matched || im[2].matched || im[3].matched || im[4].matched)) {
            if (im[1].matched) days = std::stod(im[1].str());
            if (im[2].matched) hours = std::stod(im[2].str());
            if (im[3].matched) mins = std::stod(im[3].str());
            if (im[4].matched) { secs = std::stod(im[4].str()); if (im[5].matched) ms = std::stod("0" + im[5].str()); }
        } else {
            static const std::regex hm_re(R"(^([0-9.]+)\s*(?:hours?|mins?\.?|minutes?)\s*Z?$)", std::regex_constants::icase);
            std::smatch hm;
            if (std::regex_match(s, hm, hm_re)) {
                std::string low = lower_str(s);
                if (low.find("hour") != std::string::npos) hours = std::stod(hm[1].str());
                else mins = std::stod(hm[1].str());
            } else return std::nullopt;
        }
    }
    double total = (days.value_or(0) * 86400) + (hours.value_or(0) * 3600) + (mins.value_or(0) * 60) +
                   secs.value_or(0) + ms.value_or(0);
    return total;
}
std::optional<double> parse_duration(const Value& v) {
    if (!v.is_string()) return std::nullopt;
    return parse_duration(v.as_string());
}

std::optional<long long> lookup_unit_table(const std::map<std::string, double>& unit_table,
                                           const std::string& s, bool strict) {
    std::string num_re = strict ? R"(\d+(?:\.\d+)?)" : R"(\d+(?:[,.]\d+)?)";
    std::string units_re;
    for (auto& kv : unit_table) {
        if (!units_re.empty()) units_re += "|";
        for (char c : kv.first) {
            if (std::string(".^$|()[]{}*+?\\").find(c) != std::string::npos) units_re += '\\';
            units_re += c;
        }
    }
    std::string pat = strict ? "^(" + num_re + ")\\s*(" + units_re + ")\\b$" : "^(" + num_re + ")\\s*(" + units_re + ")\\b";
    std::regex re(pat);
    std::smatch m;
    if (!std::regex_search(s, m, re)) return std::nullopt;
    std::string num_s = m[1].str();
    std::replace(num_s.begin(), num_s.end(), ',', '.');
    double mult = unit_table.at(m[2].str());
    return (long long)std::llround(std::stod(num_s) * mult);
}
std::optional<long long> parse_bytes(const std::string& s) {
    std::map<std::string, double> table;
    const char* units = "KMGTPEZY";
    table[""] = 1;
    for (int i = 0; units[i]; ++i) table[std::string(1, units[i])] = std::pow(1024.0, i + 1);
    return lookup_unit_table(table, upper_str(s), true);
}
std::optional<long long> parse_filesize(const std::string& s) {
    static const std::map<std::string, double> table = {
        {"B", 1}, {"b", 1}, {"bytes", 1},
        {"KiB", 1024}, {"KB", 1000}, {"kB", 1024}, {"Kb", 1000}, {"kb", 1000},
        {"kilobytes", 1000}, {"kibibytes", 1024},
        {"MiB", 1048576}, {"MB", 1000000}, {"mB", 1048576}, {"Mb", 1000000}, {"mb", 1000000},
        {"megabytes", 1000000}, {"mebibytes", 1048576},
        {"GiB", 1073741824}, {"GB", 1000000000}, {"gB", 1073741824}, {"Gb", 1000000000}, {"gb", 1000000000},
        {"gigabytes", 1000000000}, {"gibibytes", 1073741824},
        {"TiB", 1099511627776.0}, {"TB", 1000000000000.0}, {"tB", 1099511627776.0}, {"Tb", 1000000000000.0}, {"tb", 1000000000000.0},
        {"terabytes", 1000000000000.0}, {"tebibytes", 1099511627776.0},
        {"PiB", 1125899906842624.0}, {"PB", 1e15}, {"pB", 1125899906842624.0}, {"Pb", 1e15}, {"pb", 1e15},
        {"petabytes", 1e15}, {"pebibytes", 1125899906842624.0},
        {"EiB", 1152921504606846976.0}, {"EB", 1e18}, {"eB", 1152921504606846976.0}, {"Eb", 1e18}, {"eb", 1e18},
        {"exabytes", 1e18}, {"exbibytes", 1152921504606846976.0},
        {"ZiB", 1.1805916207174113e21}, {"ZB", 1e21}, {"zB", 1.1805916207174113e21}, {"Zb", 1e21}, {"zb", 1e21},
        {"zettabytes", 1e21}, {"zebibytes", 1.1805916207174113e21},
        {"YiB", 1.2089258196146292e24}, {"YB", 1e24}, {"yB", 1.2089258196146292e24}, {"Yb", 1e24}, {"yb", 1e24},
        {"yottabytes", 1e24}, {"yobibytes", 1.2089258196146292e24},
    };
    return lookup_unit_table(table, s);
}
std::optional<long long> parse_count(const std::string& s) {
    if (s.empty()) return std::nullopt;
    std::string t = std::regex_replace(s, std::regex(R"(^[^\d]+\s)"), "");
    t = trim_str(t);
    if (std::regex_match(t, std::regex(R"(^[\d,.]+$)"))) return str_to_int(t);
    static const std::map<std::string, double> table = {
        {"k", 1000}, {"K", 1000}, {"m", 1000000}, {"M", 1000000},
        {"kk", 1000000}, {"KK", 1000000}, {"b", 1000000000}, {"B", 1000000000},
    };
    if (auto r = lookup_unit_table(table, t)) return r;
    std::smatch m;
    if (std::regex_search(t, m, std::regex(R"(^([\d,.]+)(?:$|\s))"))) return str_to_int(m[1].str());
    return std::nullopt;
}

std::map<std::string, long long> parse_resolution(const std::string& s, bool lenient, bool parse_fps) {
    std::map<std::string, long long> out;
    if (s.empty()) return out;
    std::smatch m;
    if (lenient) {
        static const std::regex re(R"((\d+)\s*(?:[xX,]|\xC3\x97)\s*(\d+))");
        if (std::regex_search(s, m, re)) {
            out["width"] = std::stoll(m[1].str());
            out["height"] = std::stoll(m[2].str());
            return out;
        }
    } else {
        // (?<![a-zA-Z0-9]) and (?![a-zA-Z0-9]) lookbehinds are unsupported;
        // emulate by checking the surrounding characters of the match.
        static const std::regex re(R"((\d+)\s*(?:[xX,]|\xC3\x97)\s*(\d+))");
        for (auto it = std::sregex_iterator(s.begin(), s.end(), re); it != std::sregex_iterator(); ++it) {
            auto mm = *it;
            size_t start = (size_t)mm.position(), end = start + mm.length();
            if (start > 0 && (std::isalnum((unsigned char)s[start - 1]))) continue;
            if (end < s.size() && (std::isalnum((unsigned char)s[end]))) continue;
            out["width"] = std::stoll(mm[1].str());
            out["height"] = std::stoll(mm[2].str());
            return out;
        }
    }
    // 1080p / 720p60 / 4k / 8k
    {
        static const std::regex re(R"((\d+)[pPiI](\d{2,3})?)");
        for (auto it = std::sregex_iterator(s.begin(), s.end(), re); it != std::sregex_iterator(); ++it) {
            auto mm = *it;
            size_t start = (size_t)mm.position(), end = start + mm.length();
            if (start > 0 && std::isalnum((unsigned char)s[start - 1])) continue;
            if (end < s.size() && std::isalnum((unsigned char)s[end])) continue;
            out["height"] = std::stoll(mm[1].str());
            if (parse_fps && mm[2].matched) out["fps"] = std::stoll(mm[2].str());
            return out;
        }
        static const std::regex kre(R"(\b([48])[kK](\d{2,3})?\b)");
        if (std::regex_search(s, m, kre)) {
            out["height"] = std::stoll(m[1].str()) * 540;
            if (parse_fps && m[2].matched) out["fps"] = std::stoll(m[2].str());
            return out;
        }
    }
    if (lenient) {
        static const std::regex re(R"((\d{2,5})w(?![a-zA-Z0-9]))");
        if (std::regex_search(s, m, re)) {
            // (?<!\d) emulated: preceding char must not be a digit
            size_t start = (size_t)m.position();
            if (start == 0 || !std::isdigit((unsigned char)s[start - 1])) {
                out["width"] = std::stoll(m[1].str());
                return out;
            }
        }
    }
    return out;
}

std::optional<long long> parse_bitrate(const std::string& s) {
    std::smatch m;
    if (std::regex_search(s, m, std::regex(R"(\b(\d+)\s*kbps)"))) return std::stoll(m[1].str());
    return std::nullopt;
}

std::optional<int> parse_age_limit(const Value& v) {
    if (v.is_number() && v.is_number()) {
        double d = v.as_number();
        if (d == std::trunc(d)) {
            long long n = (long long)d;
            if (n >= 0 && n <= 21) return (int)n;
        }
        return std::nullopt;
    }
    if (!v.is_string()) return std::nullopt;
    std::string s = v.as_string();
    std::smatch m;
    if (std::regex_match(s, m, std::regex(R"(^(\d{1,2})\+?$)"))) return std::stoi(m[1].str());
    static const std::map<std::string, int> US_RATINGS = {
        {"G", 0}, {"PG", 10}, {"PG-13", 13}, {"R", 17}, {"NC-17", 18}, {"TV-G", 0},
        {"TV-Y", 0}, {"TV-Y7", 7}, {"TV-PG", 10}, {"TV-14", 14}, {"TV-MA", 17},
    };
    std::string up = upper_str(s);
    auto it = US_RATINGS.find(up);
    if (it != US_RATINGS.end()) return it->second;
    static const std::map<std::string, int> TV = {
        {"TV-Y", 0}, {"TV-Y7", 7}, {"TV-G", 0}, {"TV-PG", 10}, {"TV-14", 14}, {"TV-MA", 17},
    };
    // TV[_-]?<suffix> where suffix in Y, Y7, G, PG, 14, MA
    static const std::regex tv_re(R"(^TV[_-]?(Y7|Y|G|PG|14|MA)$)");
    if (std::regex_match(up, m, tv_re)) {
        auto it2 = TV.find("TV-" + m[1].str());
        if (it2 != TV.end()) return it2->second;
    }
    return std::nullopt;
}

std::optional<std::string> format_decimal_suffix(double num, const std::string& fmt, double factor) {
    if (std::isnan(num) || num < 0) return std::nullopt;
    static const std::string suffixes = "kMGTPEZY";
    int exponent = 0;
    if (num != 0) exponent = std::min((int)(std::log(num) / std::log(factor)), (int)suffixes.size());
    if (exponent < 0) exponent = 0;
    std::string suffix = exponent == 0 ? "" : std::string(1, suffixes[(size_t)exponent - 1]);
    if (factor == 1024) {
        if (suffix == "k") suffix = "Ki";
        else if (!suffix.empty()) suffix += "i";
    }
    double converted = num / std::pow(factor, exponent);
    char buf[64];
    if (fmt.find("%.") != std::string::npos) {
        int prec = 2;
        size_t dot = fmt.find('.');
        if (dot != std::string::npos) prec = std::stoi(fmt.substr(dot + 1));
        std::snprintf(buf, sizeof buf, "%.*f%s", prec, converted, suffix.c_str());
        // Python % formatting appends the suffix after the number; the fmt
        // already contains %s for the suffix, so rebuild properly below.
        std::string out;
        // Rebuild from fmt: replace %.<n>f with the number and %s with suffix.
        out = fmt;
        char numbuf[64];
        std::snprintf(numbuf, sizeof numbuf, "%.*f", prec, converted);
        size_t p = out.find('%');
        if (p != std::string::npos) {
            size_t e = out.find('f', p);
            out.replace(p, e - p + 1, numbuf);
        }
        p = out.find("%s");
        if (p != std::string::npos) out.replace(p, 2, suffix);
        else if (fmt.find("%s") == std::string::npos) { /* suffix already in fmt text (e.g. B) */ }
        return out;
    }
    std::snprintf(buf, sizeof buf, "%lld%s", (long long)converted, suffix.c_str());
    return std::string(buf);
}
std::string format_bytes(double bytes) {
    auto r = format_decimal_suffix(bytes, "%.2f%sB", 1024);
    return r.value_or("N/A");
}

std::optional<double> parse_dfxp_time_expr(const std::string& time_expr) {
    if (time_expr.empty()) return std::nullopt;
    std::smatch m;
    if (std::regex_match(time_expr, m, std::regex(R"(^(\d+(?:\.\d+)?)s?$)"))) return std::stod(m[1].str());
    if (std::regex_match(time_expr, m, std::regex(R"(^(\d+):(\d\d):(\d\d(?:(?:\.|:)\d+)?)$)"))) {
        std::string sec = m[3].str();
        std::replace(sec.begin(), sec.end(), ':', '.');
        return 3600 * std::stod(m[1].str()) + 60 * std::stod(m[2].str()) + std::stod(sec);
    }
    return std::nullopt;
}
std::string srt_subtitles_timecode(double seconds) {
    DurationTuple t = timetuple_from_msec((long long)std::llround(seconds * 1000));
    char buf[32];
    std::snprintf(buf, sizeof buf, "%02lld:%02lld:%02lld,%03lld", t.hours, t.minutes, t.seconds, t.milliseconds);
    return buf;
}
std::string ass_subtitles_timecode(double seconds) {
    DurationTuple t = timetuple_from_msec((long long)std::llround(seconds * 1000));
    char buf[32];
    std::snprintf(buf, sizeof buf, "%01lld:%02lld:%02lld.%02lld", t.hours, t.minutes, t.seconds, t.milliseconds / 10);
    return buf;
}

std::vector<double> frange(double start, std::optional<double> stop, double step) {
    std::vector<double> out;
    if (!stop) { stop = start; start = 0; }
    for (double v = start; v < *stop; v += step) out.push_back(v);
    return out;
}

std::string ohdave_rsa_encrypt(const std::vector<uint8_t>& data, const std::string& exponent_dec,
                               const std::string& modulus_dec) {
    std::vector<uint8_t> rev(data.rbegin(), data.rend());
    BIGNUM* payload = nullptr;
    BN_hex2bn(&payload, "");
    // payload = int(hexlify(reversed), 16)
    BN_free(payload);
    payload = BN_new();
    std::string hex;
    static const char* h = "0123456789abcdef";
    for (auto b : rev) { hex += h[b >> 4]; hex += h[b & 15]; }
    BN_hex2bn(&payload, hex.c_str());
    BIGNUM* e = nullptr;
    BN_dec2bn(&e, exponent_dec.c_str());
    BIGNUM* n = nullptr;
    BN_dec2bn(&n, modulus_dec.c_str());
    BN_CTX* ctx = BN_CTX_new();
    BIGNUM* enc = BN_new();
    BN_mod_exp(enc, payload, e, n, ctx);
    char* out = BN_bn2hex(enc);
    std::string result = out ? out : "";
    // Python f'{encrypted:x}' is lowercase without leading zeros.
    for (auto& c : result) c = (char)std::tolower((unsigned char)c);
    size_t nz = result.find_first_not_of('0');
    if (nz != std::string::npos) result = result.substr(nz);
    else result = "0";
    OPENSSL_free(out);
    BN_free(payload); BN_free(e); BN_free(n); BN_free(enc); BN_CTX_free(ctx);
    return result;
}

std::vector<int> pkcs1pad(const std::vector<int>& data, int length) {
    if ((int)data.size() > length - 11) throw std::invalid_argument("Input data too long for EME-PKCS1-v1_5 encoding");
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<int> dist(1, 255);
    std::vector<int> out = {0, 2};
    for (int i = 0; i < length - (int)data.size() - 3; ++i) out.push_back(dist(gen));
    out.push_back(0);
    for (int b : data) out.push_back(b);
    return out;
}

std::string jwt_encode(const Value& payload, const std::string& key, const std::string& alg, const Value& headers) {
    if (alg != "HS256") throw std::invalid_argument("Unsupported algorithm \"" + alg + "\"");
    Value header = Value::object({{"alg", Value(alg)}, {"typ", Value("JWT")}});
    if (headers.is_object() && !headers.as_object().empty()) {
        bool has_alg = headers.find("alg") != nullptr, has_typ = headers.find("typ") != nullptr;
        if (has_alg && has_typ) header = headers;
        else {
            for (auto& kv : headers.as_object()) header.set(kv.first, kv.second);
        }
    }
    auto b64 = [](const std::string& s) {
        return b64url_encode(std::vector<uint8_t>(s.begin(), s.end()));
    };
    std::string header_b64 = b64(header.dump());
    std::string payload_b64 = b64(payload.dump());
    std::string msg = header_b64 + "." + payload_b64;
    unsigned char sig[32];
    unsigned int sig_len = 0;
    HMAC(EVP_sha256(), key.data(), (int)key.size(), (const unsigned char*)msg.data(), msg.size(), sig, &sig_len);
    std::string sig_b64 = b64url_encode(std::vector<uint8_t>(sig, sig + sig_len));
    return msg + "." + sig_b64;
}
Value jwt_decode_hs256(const std::string& jwt) {
    size_t p1 = jwt.find('.'), p2 = jwt.find('.', p1 + 1);
    if (p1 == std::string::npos || p2 == std::string::npos) throw std::invalid_argument("Invalid JWT");
    std::string payload_b64 = jwt.substr(p1 + 1, p2 - p1 - 1);
    auto bytes = b64url_decode(payload_b64);
    return parse_json(std::string(bytes.begin(), bytes.end()));
}


// ---------------- minimal XML parser for dfxp2srt ----------------
namespace {
struct XmlNode {
    std::string tag;
    std::map<std::string, std::string> attrib;
    struct Item { bool is_text; std::string text; std::shared_ptr<XmlNode> node; };
    std::vector<Item> items;
    const std::string* get(const std::string& k) const {
        auto it = attrib.find(k);
        return it == attrib.end() ? nullptr : &it->second;
    }
};

std::string xml_decode_entities(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size();) {
        if (s[i] != '&') { out += s[i++]; continue; }
        size_t semi = s.find(';', i);
        if (semi == std::string::npos) { out += s[i++]; continue; }
        std::string ent = s.substr(i + 1, semi - i - 1);
        if (ent == "amp") out += '&';
        else if (ent == "lt") out += '<';
        else if (ent == "gt") out += '>';
        else if (ent == "quot") out += '"';
        else if (ent == "apos") out += '\'';
        else if (ent.size() > 1 && ent[0] == '#') {
            try {
                int cp = ent[1] == 'x' || ent[1] == 'X' ? std::stoi(ent.substr(2), nullptr, 16)
                                                         : std::stoi(ent.substr(1));
                if (cp < 0x80) out += (char)cp;
                else if (cp < 0x800) { out += (char)(0xC0 | (cp >> 6)); out += (char)(0x80 | (cp & 63)); }
                else if (cp < 0x10000) { out += (char)(0xE0 | (cp >> 12)); out += (char)(0x80 | ((cp >> 6) & 63)); out += (char)(0x80 | (cp & 63)); }
                else { out += (char)(0xF0 | (cp >> 18)); out += (char)(0x80 | ((cp >> 12) & 63)); out += (char)(0x80 | ((cp >> 6) & 63)); out += (char)(0x80 | (cp & 63)); }
            } catch (...) {}
        } else { out += '&'; out += ent; out += ';'; }
        i = semi + 1;
    }
    return out;
}

struct XmlParser {
    std::string s;
    size_t pos = 0;
    // namespace scope stack: prefix -> uri ("" = default)
    std::vector<std::map<std::string, std::string>> ns_stack;
    std::string lookup_ns(const std::string& prefix) const {
        for (auto it = ns_stack.rbegin(); it != ns_stack.rend(); ++it) {
            auto f = it->find(prefix);
            if (f != it->end()) return f->second;
        }
        return "";
    }
    std::string expand(const std::string& qname, bool is_attr) const {
        size_t colon = qname.find(':');
        if (colon == std::string::npos) {
            if (is_attr) return qname;
            std::string d = lookup_ns("");
            return d.empty() ? qname : "{" + d + "}" + qname;
        }
        std::string prefix = qname.substr(0, colon), local = qname.substr(colon + 1);
        std::string uri = lookup_ns(prefix);
        if (uri.empty()) return qname;
        return "{" + uri + "}" + local;
    }
    void skip_misc() {
        while (true) {
            while (pos < s.size() && std::isspace((unsigned char)s[pos])) ++pos;
            if (s.compare(pos, 2, "<?") == 0) { size_t e = s.find("?>", pos + 2); pos = e == std::string::npos ? s.size() : e + 2; continue; }
            if (s.compare(pos, 4, "<!--") == 0) { size_t e = s.find("-->", pos + 4); pos = e == std::string::npos ? s.size() : e + 3; continue; }
            if (s.compare(pos, 9, "<!DOCTYPE") == 0) { size_t e = s.find('>', pos + 9); pos = e == std::string::npos ? s.size() : e + 1; continue; }
            break;
        }
    }
    std::string parse_name() {
        size_t start = pos;
        while (pos < s.size() && (std::isalnum((unsigned char)s[pos]) || s[pos] == '_' || s[pos] == '-' || s[pos] == '.' || s[pos] == ':')) ++pos;
        return s.substr(start, pos - start);
    }
    XmlNode parse_element() {
        // pos at '<'
        ++pos;
        std::string qname = parse_name();
        std::vector<std::pair<std::string, std::string>> raw_attrib;
        bool self_close = false;
        while (true) {
            while (pos < s.size() && std::isspace((unsigned char)s[pos])) ++pos;
            if (pos >= s.size()) break;
            if (s.compare(pos, 2, "/>") == 0) { pos += 2; self_close = true; break; }
            if (s[pos] == '>') { ++pos; break; }
            std::string aname = parse_name();
            while (pos < s.size() && std::isspace((unsigned char)s[pos])) ++pos;
            std::string aval;
            if (pos < s.size() && s[pos] == '=') {
                ++pos;
                while (pos < s.size() && std::isspace((unsigned char)s[pos])) ++pos;
                if (pos < s.size() && (s[pos] == '"' || s[pos] == '\'')) {
                    char q = s[pos++];
                    size_t e = s.find(q, pos);
                    aval = e == std::string::npos ? s.substr(pos) : s.substr(pos, e - pos);
                    pos = e == std::string::npos ? s.size() : e + 1;
                }
            }
            raw_attrib.emplace_back(aname, xml_decode_entities(aval));
        }
        // namespace scope for this element
        std::map<std::string, std::string> decls;
        for (auto& kv : raw_attrib) {
            if (kv.first == "xmlns") decls[""] = kv.second;
            else if (kv.first.rfind("xmlns:", 0) == 0) decls[kv.first.substr(6)] = kv.second;
        }
        ns_stack.push_back(decls);
        XmlNode node;
        node.tag = expand(qname, false);
        for (auto& kv : raw_attrib) {
            if (kv.first == "xmlns" || kv.first.rfind("xmlns:", 0) == 0) continue;
            node.attrib[expand(kv.first, true)] = kv.second;
        }
        if (!self_close) {
            while (true) {
                if (pos >= s.size()) break;
                if (s.compare(pos, 2, "</") == 0) {
                    size_t e = s.find('>', pos + 2);
                    pos = e == std::string::npos ? s.size() : e + 1;
                    break;
                }
                if (s.compare(pos, 9, "<![CDATA[") == 0) {
                    size_t e = s.find("]]>", pos + 9);
                    std::string t = e == std::string::npos ? s.substr(pos + 9) : s.substr(pos + 9, e - pos - 9);
                    pos = e == std::string::npos ? s.size() : e + 3;
                    node.items.push_back(XmlNode::Item{true, t, nullptr});
                    continue;
                }
                if (s.compare(pos, 4, "<!--") == 0) { size_t e = s.find("-->", pos + 4); pos = e == std::string::npos ? s.size() : e + 3; continue; }
                if (s.compare(pos, 2, "<?") == 0) { size_t e = s.find("?>", pos + 2); pos = e == std::string::npos ? s.size() : e + 2; continue; }
                if (s[pos] == '<') {
                    XmlNode child = parse_element();
                    node.items.push_back(XmlNode::Item{false, "", std::make_shared<XmlNode>(std::move(child))});
                    continue;
                }
                size_t lt = s.find('<', pos);
                std::string t = s.substr(pos, lt == std::string::npos ? std::string::npos : lt - pos);
                pos = lt == std::string::npos ? s.size() : lt;
                node.items.push_back(XmlNode::Item{true, xml_decode_entities(t), nullptr});
            }
        }
        ns_stack.pop_back();
        return node;
    }
    XmlNode parse_document() {
        skip_misc();
        XmlNode root = parse_element();
        return root;
    }
};

void find_all(const XmlNode& node, const std::string& tag, std::vector<const XmlNode*>& out) {
    for (auto& it : node.items) {
        if (it.is_text) continue;
        if (it.node->tag == tag) out.push_back(it.node.get());
        find_all(*it.node, tag, out);
    }
}
const XmlNode* find_first_desc(const XmlNode& node, const std::string& tag) {
    std::vector<const XmlNode*> all;
    find_all(node, tag, all);
    return all.empty() ? nullptr : all[0];
}

struct TtmlParser {
    std::string out;
    std::vector<std::vector<std::string>> unclosed_stack;
    // Shared across all <p> parses in one dfxp2srt call: Python keeps
    // _applied_styles as a class attribute, so pushes that are not popped
    // (elements whose style produced no tags) leak into the next paragraph.
    std::vector<std::map<std::string, std::string>>* applied_shared = nullptr;
    std::vector<std::map<std::string, std::string>>& applied() { return *applied_shared; }
    const std::map<std::string, std::map<std::string, std::string>>* styles;
    const std::map<std::string, std::string>* default_style;
    void start(const std::string& tag, const std::map<std::string, std::string>& attrib) {
        static const std::string TTML = "{http://www.w3.org/ns/ttml}";
        if (tag == TTML + "br" || tag == "br") { out += '\n'; return; }
        std::vector<std::string> unclosed;
        std::map<std::string, std::string> style;
        auto it = attrib.find("style");
        std::string style_id = it == attrib.end() ? "" : it->second;
        if (default_style) style = *default_style;
        if (!style_id.empty()) {
            auto sit = styles->find(style_id);
            if (sit != styles->end()) for (auto& kv : sit->second) style[kv.first] = kv.second;
        }
        static const char* PROPS[] = {"color", "fontFamily", "fontSize", "fontStyle", "fontWeight", "textDecoration"};
        for (auto prop : PROPS) {
            auto pit = attrib.find("{http://www.w3.org/ns/ttml#styling}" + std::string(prop));
            if (pit != attrib.end() && !pit->second.empty()) style[prop] = pit->second;
        }
        if (!style.empty()) {
            std::string font;
            for (auto& kv : style) {  // std::map iterates in sorted key order
                if (!applied().empty()) {
                    auto ait = applied().back().find(kv.first);
                    if (ait != applied().back().end() && ait->second == kv.second) continue;
                }
                if (kv.first == "color") font += " color=\"" + kv.second + "\"";
                else if (kv.first == "fontSize") font += " size=\"" + kv.second + "\"";
                else if (kv.first == "fontFamily") font += " face=\"" + kv.second + "\"";
                else if (kv.first == "fontWeight" && kv.second == "bold") { out += "<b>"; unclosed.push_back("b"); }
                else if (kv.first == "fontStyle" && kv.second == "italic") { out += "<i>"; unclosed.push_back("i"); }
                else if (kv.first == "textDecoration" && kv.second == "underline") { out += "<u>"; unclosed.push_back("u"); }
            }
            if (!font.empty()) { out += "<font" + font + ">"; unclosed.push_back("font"); }
            std::map<std::string, std::string> applied_style;
            if (!applied().empty()) applied_style = applied().back();
            for (auto& kv : style) applied_style[kv.first] = kv.second;
            applied().push_back(applied_style);
        }
        unclosed_stack.push_back(unclosed);
    }
    void end(const std::string& tag) {
        static const std::string TTML = "{http://www.w3.org/ns/ttml}";
        if (tag == TTML + "br" || tag == "br") return;
        if (unclosed_stack.empty()) return;
        auto unclosed = unclosed_stack.back();
        unclosed_stack.pop_back();
        for (auto it = unclosed.rbegin(); it != unclosed.rend(); ++it) out += "</" + *it + ">";
        if (!unclosed.empty() && !applied().empty()) applied().pop_back();
    }
    void walk(const XmlNode& node) {
        start(node.tag, node.attrib);
        for (auto& it : node.items) {
            if (it.is_text) out += it.text;
            else walk(*it.node);
        }
        end(node.tag);
    }
};

std::string replace_all(std::string s, const std::string& from, const std::string& to) {
    if (from.empty()) return s;
    size_t p = 0;
    while ((p = s.find(from, p)) != std::string::npos) { s.replace(p, from.size(), to); p += to.size(); }
    return s;
}
}  // namespace

static std::string utf16_to_utf8(const std::string& data, bool big_endian) {
    std::string out;
    auto unit = [&](size_t i) -> uint32_t {
        uint8_t a = (uint8_t)data[i], b = (uint8_t)data[i + 1];
        return big_endian ? (a << 8 | b) : (b << 8 | a);
    };
    for (size_t i = 0; i + 1 < data.size(); i += 2) {
        uint32_t cp = unit(i);
        if (cp >= 0xD800 && cp <= 0xDBFF && i + 3 < data.size()) {
            uint32_t lo = unit(i + 2);
            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                i += 2;
            }
        }
        if (cp < 0x80) out += (char)cp;
        else if (cp < 0x800) { out += (char)(0xC0 | (cp >> 6)); out += (char)(0x80 | (cp & 63)); }
        else if (cp < 0x10000) { out += (char)(0xE0 | (cp >> 12)); out += (char)(0x80 | ((cp >> 6) & 63)); out += (char)(0x80 | (cp & 63)); }
        else { out += (char)(0xF0 | (cp >> 18)); out += (char)(0x80 | ((cp >> 12) & 63)); out += (char)(0x80 | ((cp >> 6) & 63)); out += (char)(0x80 | (cp & 63)); }
    }
    return out;
}

std::string dfxp2srt(const std::string& dfxp_data) {
    std::string data = dfxp_data;
    // Python relies on ElementTree's BOM sniffing for real UTF-16 input.
    if (data.size() >= 2 && (uint8_t)data[0] == 0xFF && (uint8_t)data[1] == 0xFE)
        data = utf16_to_utf8(data.substr(2), false);
    else if (data.size() >= 2 && (uint8_t)data[0] == 0xFE && (uint8_t)data[1] == 0xFF)
        data = utf16_to_utf8(data.substr(2), true);
    data = replace_all(data, "encoding='UTF-16'", "encoding='UTF-8'");
    static const std::pair<const char*, const char*> LEGACY[] = {
        {"http://www.w3.org/2004/11/ttaf1", "http://www.w3.org/ns/ttml"},
        {"http://www.w3.org/2006/04/ttaf1", "http://www.w3.org/ns/ttml"},
        {"http://www.w3.org/2006/10/ttaf1", "http://www.w3.org/ns/ttml"},
        {"http://www.w3.org/ns/ttml#style", "http://www.w3.org/ns/ttml#styling"},
    };
    for (auto& kv : LEGACY) data = replace_all(data, kv.first, kv.second);

    XmlParser parser;
    parser.s = data;
    XmlNode dfxp = parser.parse_document();

    auto x = [](const std::string& q) {
        // xpath_with_ns for ttml:/tts:/xml: prefixes
        if (q.rfind("ttml:", 0) == 0) return "{http://www.w3.org/ns/ttml}" + q.substr(5);
        if (q.rfind("tts:", 0) == 0) return "{http://www.w3.org/ns/ttml#styling}" + q.substr(4);
        if (q.rfind("xml:", 0) == 0) return "{http://www.w3.org/XML/1998/namespace}" + q.substr(4);
        return q;
    };

    std::vector<const XmlNode*> paras;
    find_all(dfxp, x("ttml:p"), paras);
    if (paras.empty()) find_all(dfxp, "p", paras);
    if (paras.empty()) throw std::invalid_argument("Invalid dfxp/TTML subtitle");

    std::map<std::string, std::map<std::string, std::string>> styles;
    static const char* PROPS[] = {"color", "fontFamily", "fontSize", "fontStyle", "fontWeight", "textDecoration"};
    bool repeat = false;
    while (true) {
        std::vector<const XmlNode*> style_eles;
        find_all(dfxp, x("ttml:style"), style_eles);
        for (auto* style : style_eles) {
            const std::string* sid = style->get("id");
            if (!sid) sid = style->get(x("xml:id"));
            if (!sid || sid->empty()) continue;
            const std::string* parent = style->get("style");
            if (parent && !parent->empty()) {
                auto pit = styles.find(*parent);
                if (pit == styles.end()) { repeat = true; continue; }
                styles[*sid] = pit->second;
            }
            for (auto prop : PROPS) {
                const std::string* pv = style->get(x(std::string("tts:") + prop));
                if (pv && !pv->empty()) styles[*sid][prop] = *pv;
            }
        }
        if (repeat) repeat = false;
        else break;
    }

    std::map<std::string, std::string> default_style;
    for (const char* p : {"body", "div"}) {
        const XmlNode* ele = find_first_desc(dfxp, x(std::string("ttml:") + p));
        if (!ele) ele = find_first_desc(dfxp, p);
        if (!ele) continue;
        const std::string* sid = ele->get("style");
        if (!sid) continue;
        auto it = styles.find(*sid);
        if (it == styles.end()) continue;
        for (auto& kv : it->second) default_style[kv.first] = kv.second;
    }

    std::string out;
    std::vector<std::map<std::string, std::string>> applied_shared;
    int index = 1;
    for (auto* para : paras) {
        auto begin = parse_dfxp_time_expr(para->get("begin") ? *para->get("begin") : "");
        if (!begin) continue;
        auto end_t = parse_dfxp_time_expr(para->get("end") ? *para->get("end") : "");
        auto dur = parse_dfxp_time_expr(para->get("dur") ? *para->get("dur") : "");
        if (!end_t || *end_t == 0) {
            if (!dur || *dur == 0) continue;
            end_t = *begin + *dur;
        }
        TtmlParser tp;
        tp.styles = &styles;
        tp.default_style = &default_style;
        tp.applied_shared = &applied_shared;
        tp.walk(*para);
        std::string text = tp.out;
        // Python close(): strip()
        size_t a = text.find_first_not_of(" \t\r\n"), b = text.find_last_not_of(" \t\r\n");
        text = a == std::string::npos ? "" : text.substr(a, b - a + 1);
        out += std::to_string(index) + "\n" + srt_subtitles_timecode(*begin) + " --> " +
               srt_subtitles_timecode(*end_t) + "\n" + text + "\n\n";
        ++index;
    }
    return out;
}
}  // namespace ytdlp
