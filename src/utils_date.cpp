#include "utils_date.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <ctime>
#include <map>
#include <regex>
#include <sstream>

namespace ytdlp {
namespace {

long long days_from_civil(int y, unsigned m, unsigned d) {
    y -= m <= 2;
    long long era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = static_cast<unsigned>(y - era * 400);
    unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<long long>(doe) - 719468;
}
void civil_from_days(long long z, int& y, unsigned& m, unsigned& d) {
    z += 719468;
    long long era = (z >= 0 ? z : z - 146096) / 146097;
    unsigned doe = static_cast<unsigned>(z - era * 146097);
    unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    y = static_cast<int>(yoe) + era * 400;
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    unsigned mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp + (mp < 10 ? 3 : -9);
    y += (m <= 2);
}
std::string lower_str(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower((unsigned char)c));
    return s;
}
std::string trim_str(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
std::string collapse_ws(const std::string& s) {
    std::string o; bool last_ws = false;
    for (char c : s) { if (c == ' ' || c == '\t') { if (!last_ws) o += ' '; last_ws = true; } else { o += c; last_ws = false; } }
    return trim_str(o);
}
const std::map<std::string, int>& month_map() {
    static std::map<std::string, int> m;
    if (m.empty()) {
        auto add = [&](const std::vector<std::string>& names) {
            for (size_t i = 0; i < names.size(); ++i) {
                m[lower_str(names[i])] = (int)i + 1;
                if (names[i].size() >= 3) m[lower_str(names[i].substr(0, 3))] = (int)i + 1;
            }
        };
        add({"January","February","March","April","May","June","July","August","September","October","November","December"});
        add({"janvier","février","mars","avril","mai","juin","juillet","août","septembre","octobre","novembre","décembre"});
        add({"janúar","febrúar","mars","apríl","maí","júní","júlí","ágúst","september","október","nóvember","desember"});
        add({"stycznia","lutego","marca","kwietnia","maja","czerwca","lipca","sierpnia","września","października","listopada","grudnia"});
        // English abbreviations that substr(0,3) misses for Sept
        m["sept"] = 9; m["sep"] = 9;
    }
    return m;
}
bool is_leap(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }
int days_in_month(int y, int mo) {
    static const int d[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    return mo == 2 && is_leap(y) ? 29 : d[mo - 1];
}

// Convert a strftime-style format to a regex (with groups in order) and
// parse s. Returns false on mismatch / invalid date.
bool try_strptime(const std::string& s, const std::string& fmt, DateTime& out) {
    // Build regex pattern and a list of what each group means.
    std::string pat = "^";
    std::vector<char> kinds;  // Y y m d H M S I f B b
    for (size_t i = 0; i < fmt.size(); ++i) {
        if (fmt[i] != '%') {
            // Python strptime treats a space in the format as \s+ (so
            // "December 31, 1969" with the comma replaced by a space still parses).
            if (fmt[i] == ' ') { pat += "\\s+"; continue; }
            const std::string specials = ".^$|()[]{}*+?\\";
            if (specials.find(fmt[i]) != std::string::npos) pat += '\\';
            pat += fmt[i];
            continue;
        }
        if (++i >= fmt.size()) return false;
        char c = fmt[i];
        switch (c) {
            case 'Y': pat += "([0-9]{4})"; kinds.push_back('Y'); break;
            case 'y': pat += "([0-9]{2})"; kinds.push_back('y'); break;
            case 'm': pat += "([0-9]{1,2})"; kinds.push_back('m'); break;
            case 'd': pat += "([0-9]{1,2})"; kinds.push_back('d'); break;
            case 'H': pat += "([0-9]{1,2})"; kinds.push_back('H'); break;
            case 'M': pat += "([0-9]{1,2})"; kinds.push_back('M'); break;
            case 'S': pat += "([0-9]{1,2})"; kinds.push_back('S'); break;
            case 'I': pat += "([0-9]{1,2})"; kinds.push_back('I'); break;
            case 'f': pat += "([0-9]{1,6})"; kinds.push_back('f'); break;
            case 'B': case 'b': pat += "([A-Za-z\\x80-\\xff]+)"; kinds.push_back(c); break;
            case '%': pat += "%"; break;
            default: return false;
        }
    }
    pat += "$";
    std::smatch m;
    try {
        if (!std::regex_match(s, m, std::regex(pat))) return false;
    } catch (...) { return false; }
    DateTime dt;
    bool pm = false;
    for (size_t g = 0; g < kinds.size(); ++g) {
        std::string v = m[g + 1].str();
        switch (kinds[g]) {
            case 'Y': dt.year = std::stoi(v); break;
            case 'y': { int yy = std::stoi(v); dt.year = yy < 69 ? 2000 + yy : 1900 + yy; break; }
            case 'm': dt.month = std::stoi(v); break;
            case 'd': dt.day = std::stoi(v); break;
            case 'H': dt.hour = std::stoi(v); break;
            case 'M': dt.minute = std::stoi(v); break;
            case 'S': dt.second = std::stoi(v); break;
            case 'I': dt.hour = std::stoi(v); break;
            case 'f': { while (v.size() < 6) v += '0'; dt.microsecond = std::stoi(v); break; }
            case 'B': case 'b': {
                auto it = month_map().find(lower_str(v));
                if (it == month_map().end()) return false;
                dt.month = it->second; break;
            }
        }
    }
    (void)pm;
    if (dt.month < 1 || dt.month > 12 || dt.day < 1 || dt.day > days_in_month(dt.year, dt.month) ||
        dt.hour > 23 || dt.minute > 59 || dt.second > 60) return false;
    out = dt;
    return true;
}

std::optional<DateTime> parse_rfc2822(const std::string& s) {
    // e.g. "Wednesday 31 December 1969 18:01:26 MDT" (weekday already stripped
    // by unified_timestamp) or "31 Dec 1969 18:01:26 +0000".
    // Python's unified_timestamp falls back to email.utils.parsedate_tz,
    // which also accepts month-first ("May 19 2021 00:00:00 GMT").
    static const std::regex re_day(R"(^\s*(?:\w+,?\s+)?(\d{1,2})\s+([A-Za-z]+)\s+(\d{2,4})\s+(\d{1,2}):(\d{2})(?::(\d{2}))?\s*([A-Za-z+-][A-Za-z0-9:+-]*)?\s*$)");
    static const std::regex re_month(R"(^\s*(?:\w+,?\s+)?([A-Za-z]+)\s+(\d{1,2})\s+(\d{2,4})\s+(\d{1,2}):(\d{2})(?::(\d{2}))?\s*([A-Za-z+-][A-Za-z0-9:+-]*)?\s*$)");
    std::smatch m;
    bool month_first = false;
    if (std::regex_match(s, m, re_day)) {
        month_first = false;
    } else if (std::regex_match(s, m, re_month)) {
        month_first = true;
    } else {
        return std::nullopt;
    }
    auto it = month_map().find(lower_str(m[month_first ? 1 : 2].str()));
    if (it == month_map().end()) return std::nullopt;
    DateTime dt;
    dt.day = std::stoi(m[month_first ? 2 : 1].str());
    dt.month = it->second;
    dt.year = std::stoi(m[3].str());
    if (dt.year < 100) dt.year += dt.year < 69 ? 2000 : 1900;
    dt.hour = std::stoi(m[4].str());
    dt.minute = std::stoi(m[5].str());
    dt.second = m[6].matched ? std::stoi(m[6].str()) : 0;
    if (dt.day < 1 || dt.day > days_in_month(dt.year, dt.month) || dt.hour > 23) return std::nullopt;
    return dt;
}
// Offset in seconds for a tz token at end of string, or nullopt.
std::optional<long long> tz_token_offset(const std::string& tok) {
    static const std::map<std::string, int> names = {
        {"UT",0},{"UTC",0},{"GMT",0},{"Z",0},{"AST",-4},{"ADT",-3},{"EST",-5},{"EDT",-4},
        {"CST",-6},{"CDT",-5},{"MST",-7},{"MDT",-6},{"PST",-8},{"PDT",-7}};
    std::string up = tok;
    for (auto& c : up) c = static_cast<char>(std::toupper((unsigned char)c));
    auto it = names.find(up);
    if (it != names.end()) return (long long)it->second * 3600;
    if (tok.size() == 5 && (tok[0] == '+' || tok[0] == '-')) {
        int hh = std::stoi(tok.substr(1, 2)), mm = std::stoi(tok.substr(3, 2));
        long long off = hh * 3600 + mm * 60;
        return tok[0] == '-' ? -off : off;
    }
    return std::nullopt;
}

}  // namespace

long long DateTime::to_unix() const {
    return days_from_civil(year, (unsigned)month, (unsigned)day) * 86400LL +
           hour * 3600LL + minute * 60LL + second;
}
DateTime DateTime::from_unix(long long t) {
    long long days = t / 86400, rem = t % 86400;
    if (rem < 0) { rem += 86400; --days; }
    int y; unsigned mo, d;
    civil_from_days(days, y, mo, d);
    DateTime dt; dt.year = y; dt.month = (int)mo; dt.day = (int)d;
    dt.hour = (int)(rem / 3600); dt.minute = (int)((rem % 3600) / 60); dt.second = (int)(rem % 60);
    return dt;
}

TimezoneResult extract_timezone(const std::string& date_str, bool has_default, long long default_offset_seconds) {
    // Numeric +HHMM / +HH:MM at end, preceded by >=8 chars (approx of the
    // Python lookbehind rules; the common cases are what matter here).
    static const std::regex num_re(R"((.{8,}?)\s*([+-])([0-9]{2}):?([0-9]{2})\s*$)");
    std::smatch m;
    if (std::regex_match(date_str, m, num_re)) {
        int sign = m[2].str() == "+" ? 1 : -1;
        long long off = sign * (std::stoi(m[3].str()) * 3600 + std::stoi(m[4].str()) * 60);
        return {off, trim_str(m[1].str()), true};
    }
    // Named tz at end: preceded by digit/space, or ".Z"
    static const std::regex name_re(R"(^(.*[\d\s])([A-Za-z]+)\s*$)");
    if (std::regex_match(date_str, m, name_re)) {
        if (auto off = tz_token_offset(m[2].str())) {
            return {*off, trim_str(m[1].str()), true};
        }
    }
    if (has_default) return {default_offset_seconds, date_str, false};
    return {0, date_str, false};
}

std::vector<std::string> date_formats(bool day_first) {
    std::vector<std::string> base = {
        "%d %B %Y","%d %b %Y","%B %d %Y","%B %dst %Y","%B %dnd %Y","%B %drd %Y","%B %dth %Y",
        "%b %d %Y","%b %dst %Y","%b %dnd %Y","%b %drd %Y","%b %dth %Y","%b %dst %Y %I:%M",
        "%b %dnd %Y %I:%M","%b %drd %Y %I:%M","%b %dth %Y %I:%M","%Y %m %d","%Y-%m-%d",
        "%Y.%m.%d.","%Y/%m/%d","%Y/%m/%d %H:%M","%Y/%m/%d %H:%M:%S","%Y%m%d%H%M","%Y%m%d%H%M%S",
        "%Y%m%d","%Y-%m-%d %H:%M","%Y-%m-%d %H:%M:%S","%Y-%m-%d %H:%M:%S.%f","%Y-%m-%d %H:%M:%S:%f",
        "%d.%m.%Y %H:%M","%d.%m.%Y %H.%M","%Y-%m-%dT%H:%M:%SZ","%Y-%m-%dT%H:%M:%S.%fZ",
        "%Y-%m-%dT%H:%M:%S.%f0Z","%Y-%m-%dT%H:%M:%S","%Y-%m-%dT%H:%M:%S.%f","%Y-%m-%dT%H:%M",
        "%b %d %Y at %H:%M","%b %d %Y at %H:%M:%S","%B %d %Y at %H:%M","%B %d %Y at %H:%M:%S",
        "%H:%M %d-%b-%Y"};
    if (day_first) {
        for (auto& f : {"%d-%m-%Y","%d.%m.%Y","%d.%m.%y","%d/%m/%Y","%d/%m/%y","%d/%m/%Y %H:%M:%S","%d-%m-%Y %H:%M","%H:%M %d/%m/%Y"})
            base.push_back(f);
    } else {
        for (auto& f : {"%m-%d-%Y","%m.%d.%Y","%m/%d/%Y","%m/%d/%y","%m/%d/%Y %H:%M:%S"})
            base.push_back(f);
    }
    return base;
}

std::optional<long long> parse_iso8601(const std::string& date_str, char delimiter,
                                       std::optional<long long> timezone_seconds) {
    std::string s = std::regex_replace(date_str, std::regex(R"(\.[0-9]+)"), "");
    auto tz = extract_timezone(s, timezone_seconds.has_value(), timezone_seconds.value_or(0));
    std::string fmt = std::string("%Y-%m-%d") + delimiter + "%H:%M:%S";
    DateTime dt;
    if (!try_strptime(tz.rest, fmt, dt)) return std::nullopt;
    return dt.to_unix() - tz.offset_seconds;
}

std::optional<std::string> unified_strdate(const std::string& date_str, bool day_first) {
    std::string s = date_str;
    std::replace(s.begin(), s.end(), ',', ' ');
    s = std::regex_replace(s, std::regex(R"(\s*(?:AM|PM)(?:\s+[A-Z]+)?)", std::regex_constants::icase), "");
    auto tz = extract_timezone(s);
    s = tz.rest;
    for (auto& fmt : date_formats(day_first)) {
        DateTime dt;
        if (try_strptime(trim_str(s), fmt, dt)) {
            char buf[16];
            std::snprintf(buf, sizeof buf, "%04d%02d%02d", dt.year, dt.month, dt.day);
            return std::string(buf);
        }
    }
    if (auto dt = parse_rfc2822(s)) {
        char buf[16];
        std::snprintf(buf, sizeof buf, "%04d%02d%02d", dt->year, dt->month, dt->day);
        return std::string(buf);
    }
    return std::nullopt;
}

std::optional<long long> unified_timestamp(const std::string& date_str, bool day_first, long long tz_offset_hours) {
    std::string s = std::regex_replace(date_str, std::regex(R"(\s+)"), " ");
    s = std::regex_replace(s, std::regex(R"([,|]|(mon|tues?|wed(nes)?|thu(rs)?|fri|sat(ur)?|sun)(day)?)", std::regex_constants::icase), "");
    s = trim_str(s);
    std::string am_pm;
    {
        // Python: re.search(r'(?i)(?<=\d)\s*(AM|PM)\b', date_str) — lookbehind
        // is not supported by std::regex ECMAScript, so scan manually.
        std::string low = lower_str(s);
        for (size_t i = 0; i + 1 < low.size(); ++i) {
            if ((low.compare(i, 2, "am") != 0 && low.compare(i, 2, "pm") != 0)) continue;
            bool word_end = i + 2 >= low.size() || !(std::isalnum((unsigned char)low[i + 2]) || low[i + 2] == '_');
            if (!word_end) continue;
            size_t j = i;
            while (j > 0 && (s[j - 1] == ' ' || s[j - 1] == '\t')) --j;
            if (j == 0 || !std::isdigit((unsigned char)s[j - 1])) continue;
            am_pm = low.substr(i, 2);
            s = trim_str(s.substr(0, i) + s.substr(i + 2));
            break;
        }
    }
    auto am_pm_delta = [&](int hour) {
        if (am_pm == "pm" && hour != 12) return 12;
        if (am_pm == "am" && hour == 12) return -12;
        return 0;
    };
    auto tz = extract_timezone(s, true, tz_offset_hours * 3600);
    s = tz.rest;
    // Strip unrecognized tz names at end (Python: _TIMEZONE_NAME_RE.sub('', ...))
    {
        static const std::regex tzname(R"(([\d\s])[A-Za-z]+$)");
        std::smatch m;
        if (std::regex_search(s, m, tzname) && !tz_token_offset(s.substr((size_t)m.position() + 1))) {
            s = trim_str(s.substr(0, (size_t)m.position() + 1));
        }
    }
    {
        static const std::regex nano(R"(^([0-9]{4,}-[0-9]{1,2}-[0-9]{1,2}T[0-9]{1,2}:[0-9]{1,2}:[0-9]{1,2}\.[0-9]{6})[0-9]+$)");
        std::smatch m;
        if (std::regex_match(s, m, nano)) s = m[1].str();
    }
    for (auto& fmt : date_formats(day_first)) {
        DateTime dt;
        if (try_strptime(trim_str(s), fmt, dt)) {
            dt.hour += am_pm_delta(dt.hour);
            return (dt.to_unix() - tz.offset_seconds);
        }
    }
    if (auto dt = parse_rfc2822(s)) {
        // Python: timegm(timetuple) + am_pm_delta*3600 - timezone (the
        // tz already extracted above; parsedate_tz sees the stripped string).
        return dt->to_unix() + am_pm_delta(dt->hour) * 3600 - tz.offset_seconds;
    }
    return std::nullopt;
}

std::optional<long long> timeconvert(const std::string& timestr) {
    // Python: email.utils.parsedate_tz + mktime_tz, i.e. RFC 2822.
    // Try ISO 8601 first (previous behaviour), then RFC 2822.
    if (auto iso = parse_iso8601(timestr)) return iso;
    // RFC 2822: [Www, ] DD Mon YYYY HH:MM[:SS] [zone]
    std::string s = trim_str(timestr);
    size_t comma = s.find(',');
    if (comma != std::string::npos) s = trim_str(s.substr(comma + 1));
    static const char* kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                    "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    int day = 0, year = 0, hour = 0, minute = 0, second = 0;
    char mon[4] = {0};
    int n = 0;
    if (std::sscanf(s.c_str(), "%d %3s %d %d:%d:%d %n", &day, mon, &year, &hour, &minute,
                    &second, &n) < 6 &&
        std::sscanf(s.c_str(), "%d %3s %d %d:%d %n", &day, mon, &year, &hour, &minute, &n) < 5)
        return std::nullopt;
    int month = 0;
    for (int i = 0; i < 12; ++i) {
        if (std::strncmp(mon, kMonths[i], 3) == 0) {
            month = i + 1;
            break;
        }
    }
    if (month == 0) return std::nullopt;
    if (year < 100) year += (year < 50 ? 2000 : 1900);  // obsolete 2-digit year
    std::string zone = n < (int)s.size() ? trim_str(s.substr((size_t)n)) : "";
    long long offset = 0;  // seconds east of UTC
    if (!zone.empty() && zone != "GMT" && zone != "UT" && zone != "UTC" && zone != "Z") {
        static const std::map<std::string, int> kNamed = {
            {"EST", -5}, {"EDT", -4}, {"CST", -6}, {"CDT", -5},
            {"MST", -7}, {"MDT", -6}, {"PST", -8}, {"PDT", -7},
        };
        auto it = kNamed.find(zone);
        if (it != kNamed.end()) {
            offset = (long long)it->second * 3600;
        } else if ((zone[0] == '+' || zone[0] == '-') && zone.size() == 5) {
            int zh = 0, zm = 0;
            if (std::sscanf(zone.c_str() + 1, "%2d%2d", &zh, &zm) != 2) return std::nullopt;
            offset = (long long)(zh * 60 + zm) * 60 * (zone[0] == '+' ? 1 : -1);
        } else {
            return std::nullopt;
        }
    }
    // days_from_civil is local to this file (Howard Hinnant's algorithm).
    long long days = days_from_civil(year, (unsigned)month, (unsigned)day);
    long long epoch = days * 86400LL + hour * 3600LL + minute * 60LL + second - offset;
    if (day < 1 || day > 31 || hour > 23 || minute > 59 || second > 60) return std::nullopt;
    return epoch;
}

std::string strftime_dt(const DateTime& dt_, const std::string& fmt) {
    std::string out;
    for (size_t i = 0; i < fmt.size(); ++i) {
        if (fmt[i] != '%' || i + 1 >= fmt.size()) { out += fmt[i]; continue; }
        char c = fmt[++i];
        char buf[32];
        switch (c) {
            case 'Y': std::snprintf(buf, sizeof buf, "%04d", dt_.year); out += buf; break;
            case 'y': std::snprintf(buf, sizeof buf, "%02d", dt_.year % 100); out += buf; break;
            case 'm': std::snprintf(buf, sizeof buf, "%02d", dt_.month); out += buf; break;
            case 'd': std::snprintf(buf, sizeof buf, "%02d", dt_.day); out += buf; break;
            case 'H': std::snprintf(buf, sizeof buf, "%02d", dt_.hour); out += buf; break;
            case 'M': std::snprintf(buf, sizeof buf, "%02d", dt_.minute); out += buf; break;
            case 'S': std::snprintf(buf, sizeof buf, "%02d", dt_.second); out += buf; break;
            case 'f': std::snprintf(buf, sizeof buf, "%06d", dt_.microsecond); out += buf; break;
            case 'B': { static const char* n[] = {"January","February","March","April","May","June","July","August","September","October","November","December"}; out += n[dt_.month - 1]; break; }
            case 'b': { static const char* n[] = {"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"}; out += n[dt_.month - 1]; break; }
            case '%': out += '%'; break;
            default: out += '%'; out += c; break;
        }
    }
    return out;
}

DateTime datetime_from_str(const std::string& date_str, const std::string& precision,
                           const std::string& format, std::optional<DateTime> now) {
    DateTime base = now.value_or(DateTime::from_unix((long long)std::time(nullptr)));
    static const std::regex rel(R"(^(now|today|yesterday)([+-]\d+(?:microsecond|second|minute|hour|day|week|month|year)s?)?$)", std::regex_constants::icase);
    std::smatch m;
    DateTime dt = base;
    std::string prec = precision;
    if (std::regex_match(date_str, m, rel)) {
        std::string kind = lower_str(m[1].str());
        if (kind == "today") { dt.hour = dt.minute = dt.second = dt.microsecond = 0; }
        else if (kind == "yesterday") { dt = DateTime::from_unix(dt.to_unix() - 86400); dt.hour = dt.minute = dt.second = dt.microsecond = 0; }
        if (m[2].matched) {
            std::string off = m[2].str();
            static const std::regex off_re(R"(([+-])(\d+)(microsecond|second|minute|hour|day|week|month|year)s?)");
            std::smatch om;
            if (std::regex_match(off, om, off_re)) {
                int sign = om[1].str() == "-" ? -1 : 1;
                long long n = std::stoll(om[2].str());
                std::string unit = om[3].str();
                if (unit == "month") dt = datetime_add_months(dt, (int)(sign * n));
                else if (unit == "year") dt = datetime_add_months(dt, (int)(sign * n * 12));
                else {
                    long long secs = unit == "microsecond" ? 0 : unit == "second" ? n : unit == "minute" ? n * 60
                        : unit == "hour" ? n * 3600 : unit == "day" ? n * 86400 : n * 7 * 86400;
                    dt = DateTime::from_unix(dt.to_unix() + sign * secs);
                    if (unit == "microsecond") dt.microsecond += (int)(sign * n);
                }
                if (prec == "auto") prec = unit;
            }
        }
    } else {
        DateTime parsed;
        if (try_strptime(date_str, format, parsed)) dt = parsed;
        else return base;  // Python raises ValueError; callers in this port treat as now
    }
    return datetime_round(dt, prec == "auto" ? "day" : prec);
}

std::optional<DateTime> date_from_str(const std::string& date_str, const std::string& format, bool strict) {
    DateTime dt;
    if (try_strptime(date_str, format, dt)) return dt;
    if (strict) return std::nullopt;
    // lenient: try unified formats
    for (auto& fmt : date_formats(true)) {
        if (try_strptime(date_str, fmt, dt)) return dt;
    }
    return std::nullopt;
}

DateTime datetime_add_months(const DateTime& dt_, int months) {
    int total = (dt_.year * 12 + (dt_.month - 1)) + months;
    int y = total / 12, mo = total % 12;
    if (mo < 0) { mo += 12; --y; }
    DateTime out = dt_;
    out.year = y; out.month = mo + 1;
    out.day = std::min(out.day, days_in_month(y, mo + 1));
    return out;
}

DateTime datetime_round(const DateTime& dt_, const std::string& precision) {
    DateTime out = dt_;
    if (precision == "microsecond") return out;
    out.microsecond = 0;
    if (precision == "second") return out;
    out.second = 0;
    if (precision == "minute") return out;
    out.minute = 0;
    if (precision == "hour") return out;
    out.hour = 0;
    return out;  // day and anything else round to day
}

DurationTuple timetuple_from_msec(long long msec) {
    long long secs, ms;
    secs = msec / 1000; ms = msec % 1000;
    if (ms < 0) { ms += 1000; --secs; }
    long long mins = secs / 60; secs %= 60;
    long long hrs = mins / 60; mins %= 60;
    return DurationTuple{hrs, mins, secs, ms};
}

std::string format_seconds(double secs, const std::string& delim, bool msec) {
    DurationTuple t = timetuple_from_msec((long long)std::llround(secs * 1000));
    char buf[64];
    std::string ret;
    if (t.hours) std::snprintf(buf, sizeof buf, "%lld%s%02lld%s%02lld", t.hours, delim.c_str(), t.minutes, delim.c_str(), t.seconds);
    else if (t.minutes) std::snprintf(buf, sizeof buf, "%lld%s%02lld", t.minutes, delim.c_str(), t.seconds);
    else std::snprintf(buf, sizeof buf, "%lld", t.seconds);
    ret = buf;
    if (msec) { char mb[16]; std::snprintf(mb, sizeof mb, ".%03lld", t.milliseconds); ret += mb; }
    return ret;
}

std::optional<std::string> strftime_or_none(long long timestamp, const std::string& date_format, const std::string& def) {
    return strftime_dt(DateTime::from_unix(timestamp), date_format);
    (void)def;
}

DateRange::DateRange(const std::string& start, const std::string& end) {
    if (!start.empty()) start_ = start;
    if (!end.empty()) end_ = end;
}
DateRange DateRange::day(const std::string& day) { return DateRange(day, day); }
bool DateRange::contains(const std::string& date) const { return date >= start_ && date <= end_; }
std::string DateRange::str() const { return start_ + "-" + end_; }

int month_by_name(const std::string& name, const std::string& lang) {
    (void)lang;
    auto it = month_map().find(lower_str(name));
    return it == month_map().end() ? 0 : it->second;
}
std::optional<int> month_by_abbreviation(const std::string& abbrev) {
    auto it = month_map().find(lower_str(abbrev));
    if (it == month_map().end()) return std::nullopt;
    return it->second;
}

}  // namespace ytdlp
