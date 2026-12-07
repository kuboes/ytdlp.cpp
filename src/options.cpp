// options.cpp -- see options.hpp.
#include "options.hpp"
#include "options_table.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <regex>
#include <sstream>
#include <utility>

#if defined(__linux__)
#include <pwd.h>
#include <sys/ioctl.h>
#include <unistd.h>
#endif

// NOTE: must be at global scope; inside namespace ytdlp it would declare
// ytdlp::environ and fail to link into a PIE.
#if defined(__linux__)
extern char** environ;
#endif

namespace ytdlp {
namespace {

// --- small string helpers -------------------------------------------------
std::string trim_ascii(const std::string& s) {
    size_t b = 0;
    while (b < s.size() && std::isspace((unsigned char)s[b])) ++b;
    size_t e = s.size();
    while (e > b && std::isspace((unsigned char)s[e - 1])) --e;
    return s.substr(b, e - b);
}
std::string to_lower_ascii(std::string s) {
    for (auto& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}
std::string join_str(const std::vector<std::string>& parts, const std::string& delim) {
    std::string out;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i) out += delim;
        out += parts[i];
    }
    return out;
}
std::vector<std::string> split_keep_empty(const std::string& s, char delim) {
    std::vector<std::string> out;
    size_t start = 0;
    while (true) {
        size_t pos = s.find(delim, start);
        if (pos == std::string::npos) {
            out.push_back(s.substr(start));
            break;
        }
        out.push_back(s.substr(start, pos - start));
        start = pos + 1;
    }
    return out;
}
// os.path.join semantics: absolute rhs wins; empty lhs is dropped.
std::string join_path(const std::string& a, const std::string& b) {
    if (b.empty()) return a;
    if (!b.empty() && b[0] == '/') return b;
    if (a.empty()) return b;
    std::string r = a;
    while (!r.empty() && r.back() == '/') r.pop_back();
    return r + "/" + b;
}
std::pair<std::string, std::string> split_path(const std::string& p) {
    size_t pos = p.rfind('/');
    if (pos == std::string::npos) return {"", p};
    return {p.substr(0, pos), p.substr(pos + 1)};
}
std::string replace_all(std::string s, const std::string& from, const std::string& to) {
    if (from.empty()) return s;
    size_t pos = 0;
    while ((pos = s.find(from, pos)) != std::string::npos) {
        s.replace(pos, from.size(), to);
        pos += to.size();
    }
    return s;
}
bool starts_with(const std::string& s, const std::string& prefix) {
    return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
}
bool python_truthy(const OptValue& v) {
    if (v.is_none()) return false;
    if (v.is_bool()) return v.as_bool();
    if (v.is_int()) return v.as_int() != 0;
    if (v.is_real()) return v.as_real() != 0.0;
    if (v.is_string()) return !v.as_string().empty();
    if (v.is_list()) return !v.as_list().empty();
    if (v.is_set()) return !v.as_set().empty();
    if (v.is_dict()) return !v.as_dict().empty();
    return false;
}

}  // namespace

// --- OptValue ------------------------------------------------------------------
OptValue OptValue::dict(std::map<std::string, OptValue> m) {
    Dict d;
    for (auto& [k, v] : m) d[k] = std::make_shared<OptValue>(std::move(v));
    return OptValue(Variant(std::move(d)));
}
OptValue OptValue::str_list(const std::vector<std::string>& v) {
    List out;
    for (const auto& s : v) out.push_back(OptValue::string(s));
    return OptValue(Variant(std::move(out)));
}
std::vector<std::string> OptValue::as_str_list() const {
    std::vector<std::string> out;
    for (const auto& v : as_list()) out.push_back(v.as_string());
    return out;
}
std::map<std::string, OptValue> OptValue::as_dict_plain() const {
    std::map<std::string, OptValue> out;
    for (const auto& [k, v] : as_dict()) out[k] = *v;
    return out;
}
OptValue OptValue::deep_copy() const {
    if (is_dict()) {
        Dict d;
        for (const auto& [k, v] : as_dict()) d[k] = std::make_shared<OptValue>(v->deep_copy());
        return OptValue(Variant(std::move(d)));
    }
    return *this;  // monostate/bool/int/double/string/list/set are values
}
bool OptValue::operator==(const OptValue& other) const {
    if (data.index() != other.data.index()) return false;
    if (is_none()) return true;
    if (is_bool()) return as_bool() == other.as_bool();
    if (is_int()) return as_int() == other.as_int();
    if (is_real()) return as_real() == other.as_real();
    if (is_string()) return as_string() == other.as_string();
    if (is_list()) {
        const auto& a = as_list();
        const auto& b = other.as_list();
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i)
            if (a[i] != b[i]) return false;
        return true;
    }
    if (is_set()) return as_set() == other.as_set();
    if (is_dict()) {
        const auto& a = as_dict();
        const auto& b = other.as_dict();
        if (a.size() != b.size()) return false;
        for (const auto& [k, v] : a) {
            auto it = b.find(k);
            if (it == b.end() || *v != *it->second) return false;
        }
        return true;
    }
    return false;
}
std::string OptValue::python_repr_str(const std::string& s) {
    std::string out = "'";
    for (char c : s) {
        if (c == '\'') out += "\\'";
        else if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else out += c;
    }
    out += "'";
    return out;
}
namespace {
std::string repr_value(const OptValue& v);
std::string repr_value(const OptValue& v) {
    if (v.is_string()) return OptValue::python_repr_str(v.as_string());
    return v.python_str();
}
std::string double_repr(double d) {
    if (std::isnan(d)) return "nan";
    if (std::isinf(d)) return d > 0 ? "inf" : "-inf";
    char buf[64];
    auto res = std::to_chars(buf, buf + sizeof(buf), d);
    std::string s(buf, res.ptr);
    if (s.find_first_of(".eE") == std::string::npos) s += ".0";
    return s;
}
}  // namespace
std::string OptValue::python_str() const {
    if (is_none()) return "None";
    if (is_bool()) return as_bool() ? "True" : "False";
    if (is_int()) return std::to_string(as_int());
    if (is_real()) return double_repr(as_real());
    if (is_string()) return as_string();
    if (is_list()) {
        std::vector<std::string> parts;
        for (const auto& v : as_list()) parts.push_back(repr_value(v));
        return "[" + join_str(parts, ", ") + "]";
    }
    if (is_set()) {
        if (as_set().empty()) return "set()";
        std::vector<std::string> parts;
        for (const auto& s : as_set()) parts.push_back(python_repr_str(s));
        return "{" + join_str(parts, ", ") + "}";
    }
    if (is_dict()) {
        std::vector<std::string> parts;
        for (const auto& [k, v] : as_dict())
            parts.push_back(python_repr_str(k) + ": " + repr_value(*v));
        return "{" + join_str(parts, ", ") + "}";
    }
    return "";
}

std::string OptionDef::opt_string() const {
    if (!long_opts.empty()) return long_opts[0];
    if (!short_opts.empty()) return short_opts[0];
    return "";
}

// --- exceptions ---------------------------------------------------------------
BadOptionError::BadOptionError(const std::string& opt)
    : OptParseError("no such option: " + opt), opt_str(opt) {}
AmbiguousOptionError::AmbiguousOptionError(const std::string& opt,
                                           std::vector<std::string> poss)
    : BadOptionError(opt, "ambiguous option: " + opt + " (" +
                               join_str(poss, ", ") + "?)"),
      possibilities(std::move(poss)) {}

// --- Values -------------------------------------------------------------------
const OptValue& Values::get(const std::string& dest) const {
    auto it = values.find(dest);
    static const OptValue kNone = OptValue::none();
    return it == values.end() ? kNone : it->second;
}
bool Values::get_bool(const std::string& dest, bool dflt) const {
    const OptValue& v = get(dest);
    if (v.is_none()) return dflt;
    if (v.is_bool()) return v.as_bool();
    return python_truthy(v);
}
std::string Values::get_string(const std::string& dest, const std::string& dflt) const {
    const OptValue& v = get(dest);
    if (v.is_string()) return v.as_string();
    if (v.is_none()) return dflt;
    return v.python_str();
}

// --- shlex ----------------------------------------------------------------------
// CPython shlex.read_token port (posix=True, whitespace_split=True).
namespace {
struct ShlexLexer {
    const std::string& s;
    bool comments = true;
    size_t pos = 0;
    std::string token;
    char state = ' ';  // ' ', 'a', quote char, or '\\'
    char escaped_state = ' ';
    bool quoted = false;
    bool eof = false;

    static bool is_ws(char c) {
        return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
    }
    static bool is_wordchar(char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
               (c >= '0' && c <= '9') || c == '_';
    }
    // Read one char; '\0' at end of input (nuls cannot appear in practice).
    char next_char() {
        if (pos >= s.size()) return '\0';
        return s[pos++];
    }
    void skip_line() {
        while (pos < s.size() && s[pos] != '\n') ++pos;
        if (pos < s.size()) ++pos;  // consume the newline too
    }
    // Returns false at EOF (no more tokens).
    bool read_token(std::string& out) {
        quoted = false;
        escaped_state = ' ';
        token.clear();
        while (true) {
            char nextchar = next_char();
            bool at_eof = (pos > s.size()) || (nextchar == '\0' && pos >= s.size());
            if (state == '\0') {  // past end of file
                break;
            } else if (state == ' ') {
                if (at_eof) {
                    state = '\0';
                    break;
                } else if (is_ws(nextchar)) {
                    if (!token.empty() || quoted) break;
                    continue;
                } else if (comments && nextchar == '#') {
                    skip_line();
                } else if (nextchar == '\\') {
                    escaped_state = 'a';
                    state = '\\';
                } else if (is_wordchar(nextchar)) {
                    token = nextchar;
                    state = 'a';
                } else if (nextchar == '\'' || nextchar == '"') {
                    state = nextchar;
                } else {
                    // whitespace_split: any other char starts a word
                    token = nextchar;
                    state = 'a';
                }
            } else if (state == '\'' || state == '"') {
                quoted = true;
                if (at_eof) {
                    throw std::invalid_argument("No closing quotation");
                }
                if (nextchar == state) {
                    state = 'a';
                } else if (nextchar == '\\' && state == '"') {
                    escaped_state = state;
                    state = '\\';
                } else {
                    token += nextchar;
                }
            } else if (state == '\\') {
                if (at_eof) {
                    throw std::invalid_argument("No escaped character");
                }
                if ((escaped_state == '\'' || escaped_state == '"') &&
                    nextchar != '\\' && nextchar != escaped_state) {
                    token += '\\';
                }
                token += nextchar;
                state = escaped_state;
            } else if (state == 'a') {
                if (at_eof) {
                    state = '\0';
                    break;
                } else if (is_ws(nextchar)) {
                    state = ' ';
                    if (!token.empty() || quoted) break;
                    continue;
                } else if (comments && nextchar == '#') {
                    skip_line();
                    state = ' ';
                    if (!token.empty() || quoted) break;
                    continue;
                } else if (nextchar == '\'' || nextchar == '"') {
                    state = nextchar;
                } else if (nextchar == '\\') {
                    escaped_state = 'a';
                    state = '\\';
                } else {
                    token += nextchar;
                }
            }
        }
        out = token;
        token.clear();
        if (!quoted && out.empty()) return false;
        return true;
    }
};
}  // namespace

std::vector<std::string> shlex_split(const std::string& s, bool comments) {
    ShlexLexer lex{s, comments};
    std::vector<std::string> out;
    std::string tok;
    while (lex.read_token(tok)) out.push_back(tok);
    return out;
}

std::string shlex_quote(const std::string& s) {
    if (s.empty()) return "''";
    bool safe = true;
    for (char c : s) {
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '_' || c == '@' || c == '%' ||
                  c == '+' || c == '=' || c == ':' || c == ',' || c == '.' ||
                  c == '/' || c == '-';
        if (!ok) {
            safe = false;
            break;
        }
    }
    if (safe) return s;
    return "'" + replace_all(s, "'", "'\"'\"'") + "'";
}
std::string shlex_join(const std::vector<std::string>& args) {
    std::vector<std::string> parts;
    for (const auto& a : args) parts.push_back(shlex_quote(a));
    return join_str(parts, " ");
}

// --- Env ------------------------------------------------------------------------
Env Env::from_real_environ() {
    Env e;
#if defined(__linux__)
    for (char** p = environ; p && *p; ++p) {
        std::string kv(*p);
        size_t eq = kv.find('=');
        if (eq != std::string::npos) e.vars[kv.substr(0, eq)] = kv.substr(eq + 1);
    }
#endif
    return e;
}
std::optional<std::string> Env::get(const std::string& name) const {
    auto it = vars.find(name);
    if (it == vars.end()) return std::nullopt;
    return it->second;
}
std::string Env::get_or(const std::string& name, const std::string& dflt) const {
    auto v = get(name);
    if (!v || v->empty()) return dflt;
    return *v;
}
std::string Env::home_dir() const {
    // os.path.expanduser: a set HOME wins even when empty; only an unset
    // HOME falls back to the passwd entry.
    auto h = get("HOME");
    if (h) return *h;
#if defined(__linux__)
    struct passwd* pw = getpwuid(getuid());
    if (pw && pw->pw_dir) return pw->pw_dir;
#endif
    return "";
}
std::string Env::expanduser(const std::string& path) const {
    if (path == "~") return home_dir();
    if (starts_with(path, "~/")) return home_dir() + path.substr(1);
    return path;
}
std::string Env::expandvars(const std::string& s) const {
    std::string out;
    size_t i = 0;
    while (i < s.size()) {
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
            auto v = get(name);
            if (v) out += *v;
            else out += s.substr(i, close - i + 1);
            i = close + 1;
            continue;
        }
        size_t j = i + 1;
        while (j < s.size() &&
               ((s[j] >= 'a' && s[j] <= 'z') || (s[j] >= 'A' && s[j] <= 'Z') ||
                (s[j] >= '0' && s[j] <= '9') || s[j] == '_'))
            ++j;
        if (j == i + 1) {
            out += s[i++];
            continue;
        }
        std::string name = s.substr(i + 1, j - (i + 1));
        auto v = get(name);
        if (v) out += *v;
        else out += s.substr(i, j - i);
        i = j;
    }
    return out;
}
std::string Env::expand_path(const std::string& s) const {
    return expandvars(expanduser(s));
}

std::string get_executable_path(const Env& env, const std::string& override_path) {
    (void)env;
    std::string exe = override_path;
    if (exe.empty()) {
#if defined(__linux__)
        char buf[4096];
        ssize_t n = ::readlink("/proc/self/exe", buf, sizeof(buf) - 1);
        if (n > 0) {
            buf[n] = '\0';
            exe = buf;
        }
#endif
    }
    if (exe.empty()) return "";
    // os.path.dirname(os.path.abspath(exe))
    std::string abs = exe;
    if (abs.empty() || abs[0] != '/') {
        char cwd[4096];
        if (::getcwd(cwd, sizeof(cwd))) abs = std::string(cwd) + "/" + abs;
    }
    // lexically normalize '.' and '..'
    std::vector<std::string> parts;
    for (const auto& p : split_keep_empty(abs, '/')) {
        if (p.empty() || p == ".") continue;
        if (p == "..") {
            if (!parts.empty()) parts.pop_back();
            continue;
        }
        parts.push_back(p);
    }
    std::string norm = "/" + join_str(parts, "/");
    size_t slash = norm.rfind('/');
    if (slash == std::string::npos) return "";
    if (slash == 0) return "/";
    return norm.substr(0, slash);
}
std::vector<std::string> get_user_config_dirs(const std::string& package, const Env& env) {
    std::vector<std::string> out;
    std::string xdg = env.get_or("XDG_CONFIG_HOME", env.expanduser("~/.config"));
    out.push_back(join_path(xdg, package));
    auto appdata = env.get("appdata");  // lowercase, like Python os.getenv('appdata')
    if (appdata && !appdata->empty()) out.push_back(join_path(*appdata, package));
    out.push_back(join_path(env.expanduser("~"), "." + package));
    return out;
}
std::vector<std::string> get_system_config_dirs(const std::string& package) {
    return {join_path("/etc", package)};
}

// --- OptionParser -------------------------------------------------------------
namespace {

// optparse._parse_num: 0x/0b/leading-0 octal, else decimal. Python int()
// also strips whitespace and allows '_' between digits.
long long parse_optparse_int(const std::string& raw, const std::string& opt) {
    std::string s = trim_ascii(raw);
    auto fail = [&]() -> long long {
        throw OptionValueError("option " + opt + ": invalid integer value: " +
                               OptValue::python_repr_str(raw));
    };
    if (s.empty()) return fail();
    size_t i = 0;
    bool neg = false;
    if (s[i] == '+' || s[i] == '-') {
        neg = (s[i] == '-');
        ++i;
    }
    std::string digits = s.substr(i);
    // strip single underscores between digits (Python literal rule, approx)
    std::string clean;
    for (size_t k = 0; k < digits.size(); ++k) {
        if (digits[k] == '_') {
            if (k == 0 || k + 1 >= digits.size() ||
                !std::isdigit((unsigned char)digits[k - 1]) ||
                !std::isdigit((unsigned char)digits[k + 1]))
                return fail();
            continue;
        }
        clean += digits[k];
    }
    digits = clean;
    if (digits.empty()) return fail();
    long long value = 0;
    auto parse_digits = [&](const std::string& d, int base) -> bool {
        if (d.empty()) return false;
        long long v = 0;
        for (char c : d) {
            int digit = -1;
            if (c >= '0' && c <= '9') digit = c - '0';
            else if (c >= 'a' && c <= 'f') digit = c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') digit = c - 'A' + 10;
            else return false;
            if (digit >= base) return false;
            v = v * base + digit;
        }
        value = v;
        return true;
    };
    std::string low = to_lower_ascii(digits);
    bool ok = false;
    if (low.size() >= 2 && low.compare(0, 2, "0x") == 0) {
        ok = parse_digits(digits.substr(2), 16);
    } else if (low.size() >= 2 && low.compare(0, 2, "0b") == 0) {
        std::string rest = digits.substr(2);
        ok = parse_digits(rest.empty() ? "0" : rest, 2);
    } else if (digits.size() > 1 && digits[0] == '0') {
        ok = parse_digits(digits, 8);
    } else {
        ok = parse_digits(digits, 10);
    }
    if (!ok) return fail();
    return neg ? -value : value;
}

double parse_optparse_float(const std::string& raw, const std::string& opt) {
    std::string s = trim_ascii(raw);
    auto fail = [&]() -> double {
        throw OptionValueError("option " + opt +
                               ": invalid floating-point value: " +
                               OptValue::python_repr_str(raw));
    };
    if (s.empty()) return fail();
    std::string low = to_lower_ascii(s);
    if (low == "nan" || low == "+nan" || low == "-nan") return std::nan("");
    if (low == "inf" || low == "+inf" || low == "infinity" || low == "+infinity")
        return HUGE_VAL;
    if (low == "-inf" || low == "-infinity") return -HUGE_VAL;
    // strip '_' between digits (Python float literal rule, approx)
    std::string clean;
    for (size_t k = 0; k < s.size(); ++k) {
        if (s[k] == '_') {
            if (k == 0 || k + 1 >= s.size() ||
                !std::isdigit((unsigned char)s[k - 1]) ||
                !std::isdigit((unsigned char)s[k + 1]))
                return fail();
            continue;
        }
        clean += s[k];
    }
    const char* begin = clean.c_str();
    char* end = nullptr;
    double v = std::strtod(begin, &end);
    if (end != begin + clean.size()) return fail();
    return v;
}

// Python str.format mini-implementation for --alias validation/expansion.
// Supports {n}, {} (auto-numbered), {name} (error: no kwargs), !s/!r/!a
// conversions and a simple [[fill]align][width] spec for strings.
struct FormatField {
    std::string name;        // "" = auto
    std::string conversion;  // "", "s", "r", "a"
    std::string spec;        // "" or e.g. ">10", "<8"
    bool auto_number = false;
};

std::vector<FormatField> parse_format_fields(const std::string& fmt) {
    std::vector<FormatField> fields;
    size_t i = 0;
    while (i < fmt.size()) {
        char c = fmt[i];
        if (c == '{') {
            if (i + 1 < fmt.size() && fmt[i + 1] == '{') {
                i += 2;
                continue;
            }
            size_t close = fmt.find('}', i + 1);
            if (close == std::string::npos)
                throw std::invalid_argument("Single '{' encountered in format string");
            std::string inner = fmt.substr(i + 1, close - (i + 1));
            FormatField f;
            size_t bang = inner.find('!');
            size_t colon = inner.find(':');
            size_t name_end = std::min(bang, colon);
            f.name = inner.substr(0, name_end);
            if (bang != std::string::npos) {
                size_t conv_end = (colon == std::string::npos) ? inner.size() : colon;
                f.conversion = inner.substr(bang + 1, conv_end - (bang + 1));
                if (f.conversion != "s" && f.conversion != "r" && f.conversion != "a")
                    throw std::invalid_argument("unknown conversion");
            }
            if (colon != std::string::npos) f.spec = inner.substr(colon + 1);
            if (f.name.empty()) f.auto_number = true;
            fields.push_back(f);
            i = close + 1;
        } else if (c == '}') {
            if (i + 1 < fmt.size() && fmt[i + 1] == '}') {
                i += 2;
                continue;
            }
            throw std::invalid_argument("Single '}' encountered in format string");
        } else {
            ++i;
        }
    }
    return fields;
}

std::string apply_format_spec(const std::string& val, const std::string& spec) {
    if (spec.empty()) return val;
    // [[fill]align][width] -- only the string subset
    char fill = ' ';
    char align = '<';
    size_t i = 0;
    if (spec.size() >= 2 &&
        (spec[1] == '<' || spec[1] == '>' || spec[1] == '^' || spec[1] == '=')) {
        fill = spec[0];
        align = spec[1];
        i = 2;
    } else if (!spec.empty() &&
               (spec[0] == '<' || spec[0] == '>' || spec[0] == '^' ||
                spec[0] == '=')) {
        align = spec[0];
        i = 1;
    }
    size_t width = 0;
    while (i < spec.size() && std::isdigit((unsigned char)spec[i])) {
        width = width * 10 + (size_t)(spec[i] - '0');
        ++i;
    }
    if (i != spec.size())
        throw std::invalid_argument("unsupported format spec " + spec);
    if (val.size() >= width) return val;
    size_t pad = width - val.size();
    if (align == '<') return val + std::string(pad, fill);
    if (align == '>') return std::string(pad, fill) + val;
    size_t left = pad / 2;
    return std::string(pad - left, fill) + val + std::string(left, fill);
}

std::string format_python(const std::string& fmt, const std::vector<std::string>& args) {
    std::string out;
    size_t i = 0;
    size_t auto_idx = 0;
    while (i < fmt.size()) {
        char c = fmt[i];
        if (c == '{') {
            if (i + 1 < fmt.size() && fmt[i + 1] == '{') {
                out += '{';
                i += 2;
                continue;
            }
            size_t close = fmt.find('}', i + 1);
            if (close == std::string::npos)
                throw std::invalid_argument("Single '{' encountered in format string");
            std::string inner = fmt.substr(i + 1, close - (i + 1));
            FormatField f;
            size_t bang = inner.find('!');
            size_t colon = inner.find(':');
            size_t name_end = std::min(bang, colon);
            f.name = inner.substr(0, name_end);
            if (bang != std::string::npos) {
                size_t conv_end = (colon == std::string::npos) ? inner.size() : colon;
                f.conversion = inner.substr(bang + 1, conv_end - (bang + 1));
            }
            if (colon != std::string::npos) f.spec = inner.substr(colon + 1);
            std::string val;
            if (f.name.empty()) {
                if (auto_idx >= args.size())
                    throw std::invalid_argument("tuple index out of range");
                val = args[auto_idx++];
            } else if (!f.name.empty() &&
                       std::all_of(f.name.begin(), f.name.end(),
                                   [](char ch) { return std::isdigit((unsigned char)ch); })) {
                size_t idx = (size_t)std::stoul(f.name);
                if (idx >= args.size())
                    throw std::invalid_argument("tuple index out of range");
                val = args[idx];
            } else {
                throw std::invalid_argument("'" + f.name + "'");
            }
            if (f.conversion == "r") val = OptValue::python_repr_str(val);
            else if (f.conversion == "a") val = OptValue::python_repr_str(val);
            val = apply_format_spec(val, f.spec);
            out += val;
            i = close + 1;
        } else if (c == '}') {
            if (i + 1 < fmt.size() && fmt[i + 1] == '}') {
                out += '}';
                i += 2;
                continue;
            }
            throw std::invalid_argument("Single '}' encountered in format string");
        } else {
            out += c;
            ++i;
        }
    }
    return out;
}

// orderedSet_from_options (utils._utils), no regex variant.
std::vector<std::string> ordered_set_from_options(
    const std::vector<std::string>& options,
    const std::map<std::string, std::vector<std::string>>& aliases,
    const std::vector<std::string>& all_values, std::vector<std::string> requested) {
    auto resolve = [&](const std::string& v) -> std::optional<std::vector<std::string>> {
        auto it = aliases.find(v);
        if (it != aliases.end()) return it->second;
        if (v == "all") return all_values;
        return std::nullopt;
    };
    for (const std::string& raw : options) {
        bool discard = !raw.empty() && raw[0] == '-';
        std::string val = discard ? raw.substr(1) : raw;
        if (auto exp = resolve(val)) {
            std::vector<std::string> items = *exp;
            if (discard) {
                for (auto& item : items) {
                    if (!item.empty() && item[0] == '-') item = item.substr(1);
                    else item = "-" + item;
                }
            }
            requested = ordered_set_from_options(items, aliases, all_values, requested);
            continue;
        }
        if (std::find(all_values.begin(), all_values.end(), val) == all_values.end())
            throw std::invalid_argument(val);
        if (discard) {
            requested.erase(std::remove(requested.begin(), requested.end(), val),
                            requested.end());
        } else {
            requested.push_back(val);
        }
    }
    // orderedSet: dedup preserving order
    std::vector<std::string> out;
    for (const auto& x : requested)
        if (std::find(out.begin(), out.end(), x) == out.end()) out.push_back(x);
    return out;
}

std::string regex_escape(const std::string& s) {
    static const std::string kSpecial = "\\^$.|?*+()[]{}";
    std::string out;
    for (char c : s) {
        if (kSpecial.find(c) != std::string::npos) out += '\\';
        out += c;
    }
    return out;
}

// re.split(r'(?<!\\),', s): split on ',' not preceded by a backslash.
std::vector<std::string> split_unescaped_comma(const std::string& s) {
    std::vector<std::string> out;
    std::string cur;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == ',' && (i == 0 || s[i - 1] != '\\')) {
            out.push_back(cur);
            cur.clear();
        } else {
            cur += s[i];
        }
    }
    out.push_back(cur);
    return out;
}

}  // namespace

// --- OptionParser::Run ----------------------------------------------------------
struct OptionParser::Run {
    std::deque<std::string> rargs;
    std::vector<std::string> largs;
    Values values;
    OptionParser* parser = nullptr;
};

OptionParser::OptionParser() : options_(kOptionDefs), group_order_(kOptionGroupOrder) {
    group_order_.push_back("Aliases");
    for (const auto& def : options_) {
        if (!def.dest.empty()) {
            if (def.has_default) defaults_[def.dest] = def.default_value;
            else if (!defaults_.count(def.dest)) defaults_[def.dest] = OptValue::none();
        }
    }
    rebuild_maps();
}

void OptionParser::rebuild_maps() {
    long_map_.clear();
    short_map_.clear();
    for (size_t i = 0; i < options_.size(); ++i) {
        for (const auto& s : options_[i].short_opts) short_map_[s] = i;
        for (const auto& s : options_[i].long_opts) long_map_[s] = i;
    }
}

const OptionDef* OptionParser::find_option(const std::string& opt_str) const {
    if (starts_with(opt_str, "--")) {
        auto it = long_map_.find(opt_str);
        return it == long_map_.end() ? nullptr : &options_[it->second];
    }
    auto it = short_map_.find(opt_str);
    return it == short_map_.end() ? nullptr : &options_[it->second];
}

void OptionParser::remove_opt_string(const std::string& opt_str) {
    const OptionDef* def = find_option(opt_str);
    if (!def) return;
    size_t idx = starts_with(opt_str, "--") ? long_map_[opt_str] : short_map_[opt_str];
    OptionDef& d = options_[idx];
    auto& vec = starts_with(opt_str, "--") ? d.long_opts : d.short_opts;
    vec.erase(std::remove(vec.begin(), vec.end(), opt_str), vec.end());
    if (d.short_opts.empty() && d.long_opts.empty()) {
        options_.erase(options_.begin() + (ptrdiff_t)idx);
    }
    rebuild_maps();
}

void OptionParser::add_option_internal(OptionDef def) {
    // conflict_handler='resolve'
    for (const auto& s : def.short_opts)
        if (short_map_.count(s)) remove_opt_string(s);
    for (const auto& s : def.long_opts)
        if (long_map_.count(s)) remove_opt_string(s);
    if (!def.group.empty() && def.group == "Aliases") alias_options_.push_back(def);
    options_.push_back(std::move(def));
    rebuild_maps();
}

std::string OptionParser::prog_name(const std::string& argv0) const {
    if (!prog_.empty()) return prog_;
    if (!argv0.empty()) {
        size_t slash = argv0.rfind('/');
        return slash == std::string::npos ? argv0 : argv0.substr(slash + 1);
    }
    return "yt-dlp";
}
std::string OptionParser::usage_text() const {
    return "Usage: " + prog_name() + " [OPTIONS] URL [URL...]\n";
}

void OptionParser::error(const std::string& msg) const {
    std::string m = usage_text() + "\n" + prog_name() + ": error: " +
                    trim_ascii(msg) + "\n";
    throw OptParseError(m);
}

Values OptionParser::get_default_values() const {
    Values v;
    for (const auto& [dest, dflt] : defaults_) v.values[dest] = dflt.deep_copy();
    // optparse converts string defaults through check_value
    for (const auto& def : options_) {
        if (def.dest.empty()) continue;
        auto it = v.values.find(def.dest);
        if (it == v.values.end() || !it->second.is_string()) continue;
        if (def.type == "int" || def.type == "float" || def.type == "choice") {
            it->second = check_value(def, def.opt_string(), it->second.as_string());
        }
    }
    return v;
}

std::string OptionParser::match_long_opt(const std::string& opt) const {
    auto exact = long_map_.find(opt);
    if (exact != long_map_.end()) return opt;
    std::vector<std::string> poss;
    for (const auto& [k, _] : long_map_)
        if (starts_with(k, opt)) poss.push_back(k);
    if (poss.size() == 1) return poss[0];
    if (poss.empty()) throw BadOptionError(opt);
    std::sort(poss.begin(), poss.end());
    // yt-dlp override: same option object for all possibilities is fine
    std::set<size_t> idxs;
    for (const auto& p : poss) idxs.insert(long_map_.at(p));
    if (idxs.size() == 1) return poss[0];
    throw AmbiguousOptionError(opt, poss);
}

OptValue OptionParser::check_value(const OptionDef& def, const std::string& opt_str,
                                const std::string& value) const {
    if (def.type == "int") return OptValue::integer(parse_optparse_int(value, opt_str));
    if (def.type == "float") return OptValue::real(parse_optparse_float(value, opt_str));
    if (def.type == "choice") {
        if (std::find(def.choices.begin(), def.choices.end(), value) != def.choices.end())
            return OptValue::string(value);
        std::vector<std::string> reps;
        for (const auto& c : def.choices) reps.push_back(OptValue::python_repr_str(c));
        throw OptionValueError("option " + opt_str + ": invalid choice: " +
                               OptValue::python_repr_str(value) + " (choose from " +
                               join_str(reps, ", ") + ")");
    }
    return OptValue::string(value);
}

void OptionParser::process_long_opt(Run& run) {
    std::string arg = run.rargs.front();
    run.rargs.pop_front();
    bool had_explicit_value = false;
    size_t eq = arg.find('=');
    std::string opt = arg;
    if (eq != std::string::npos) {
        opt = arg.substr(0, eq);
        run.rargs.push_front(arg.substr(eq + 1));
        had_explicit_value = true;
    }
    std::string matched = match_long_opt(opt);
    const OptionDef& def = options_[long_map_.at(matched)];
    if (def.takes_value()) {
        int nargs = def.nargs;
        if ((int)run.rargs.size() < nargs) {
            error(matched + " option requires " + std::to_string(nargs) +
                  (nargs == 1 ? " argument" : " arguments"));
        }
        std::vector<OptValue> vals;
        if (nargs == 1) {
            vals.push_back(check_value(def, matched, run.rargs.front()));
            run.rargs.pop_front();
        } else {
            for (int i = 0; i < nargs; ++i) {
                vals.push_back(check_value(def, matched, run.rargs.front()));
                run.rargs.pop_front();
            }
        }
        take_action(def, matched, vals, run);
    } else if (had_explicit_value) {
        error(matched + " option does not take a value");
    } else {
        take_action(def, matched, {}, run);
    }
}

void OptionParser::process_short_opts(Run& run) {
    std::string arg = run.rargs.front();
    run.rargs.pop_front();
    bool stop = false;
    for (size_t pos = 1; pos < arg.size(); ++pos) {
        std::string opt = "-";
        opt += arg[pos];
        auto it = short_map_.find(opt);
        if (it == short_map_.end()) throw BadOptionError(opt);
        const OptionDef& def = options_[it->second];
        if (def.takes_value()) {
            if (pos + 1 < arg.size()) {
                run.rargs.push_front(arg.substr(pos + 1));
                stop = true;
            }
            int nargs = def.nargs;
            if ((int)run.rargs.size() < nargs) {
                error(opt + " option requires " + std::to_string(nargs) +
                      (nargs == 1 ? " argument" : " arguments"));
            }
            std::vector<OptValue> vals;
            if (nargs == 1) {
                vals.push_back(check_value(def, opt, run.rargs.front()));
                run.rargs.pop_front();
            } else {
                for (int i = 0; i < nargs; ++i) {
                    vals.push_back(check_value(def, opt, run.rargs.front()));
                    run.rargs.pop_front();
                }
            }
            take_action(def, opt, vals, run);
        } else {
            take_action(def, opt, {}, run);
        }
        if (stop) break;
    }
}

void OptionParser::take_action(const OptionDef& def, const std::string& opt_str,
                               const std::vector<OptValue>& values, Run& run) {
    const std::string& action = def.action;
    const std::string& dest = def.dest;
    if (action == "store") {
        run.values.set(dest, values.at(0));
    } else if (action == "store_const") {
        run.values.set(dest, def.const_value.deep_copy());
    } else if (action == "store_true") {
        run.values.set(dest, OptValue::boolean(true));
    } else if (action == "store_false") {
        run.values.set(dest, OptValue::boolean(false));
    } else if (action == "append") {
        OptValue cur = run.values.get(dest);
        OptValue::List lst;
        if (cur.is_list()) lst = cur.as_list();
        lst.push_back(values.at(0));
        run.values.set(dest, OptValue::list(std::move(lst)));
    } else if (action == "count") {
        OptValue cur = run.values.get(dest);
        long long n = cur.is_int() ? cur.as_int() : 0;
        run.values.set(dest, OptValue::integer(n + 1));
    } else if (action == "callback") {
        run_callback(def, opt_str, values, run);
    } else if (action == "version") {
        // optparse version action: print_version() (just the version
        // string; yt-dlp sets version=__version__) then exit(0).
        std::cout << kYtdlpVersion << "\n";
        throw VersionExit(kYtdlpVersion);
    } else {
        throw std::runtime_error("unknown action " + action);
    }
}

std::pair<Values, std::vector<std::string>> OptionParser::parse_known_args(
    const std::vector<std::string>& args, bool strict) {
    Run run;
    run.parser = this;
    run.rargs = std::deque<std::string>(args.begin(), args.end());
    run.values = get_default_values();
    while (!run.rargs.empty()) {
        std::string arg = run.rargs.front();
        try {
            if (arg == "--") {
                run.rargs.pop_front();
                break;  // NOTE: rest of rargs is dropped (yt-dlp quirk)
            } else if (starts_with(arg, "--")) {
                process_long_opt(run);
            } else if (arg.size() > 1 && arg[0] == '-') {
                process_short_opts(run);
            } else {
                run.largs.push_back(arg);
                run.rargs.pop_front();
            }
        } catch (const OptParseError& err) {
            if (const auto* bad = dynamic_cast<const BadOptionError*>(&err)) {
                run.largs.push_back(bad->opt_str);
            } else if (strict) {
                if (dynamic_cast<const OptionValueError*>(&err)) error(err.what());
                throw;
            }
            // non-strict: OptionValueError / error() results are swallowed
        }
    }
    return {run.values, run.largs};
}

std::pair<Values, std::vector<std::string>> OptionParser::parse_args(
    const std::vector<std::string>& args) {
    Run run;
    run.parser = this;
    run.rargs = std::deque<std::string>(args.begin(), args.end());
    run.values = get_default_values();
    try {
        while (!run.rargs.empty()) {
            std::string arg = run.rargs.front();
            if (arg == "--") {
                run.rargs.pop_front();
                break;
            } else if (starts_with(arg, "--")) {
                process_long_opt(run);
            } else if (arg.size() > 1 && arg[0] == '-') {
                process_short_opts(run);
            } else {
                run.largs.push_back(arg);
                run.rargs.pop_front();
            }
        }
    } catch (const BadOptionError& err) {
        error(err.what());
    } catch (const OptionValueError& err) {
        error(err.what());
    }
    std::vector<std::string> leftover = run.largs;
    leftover.insert(leftover.end(), run.rargs.begin(), run.rargs.end());
    return {run.values, leftover};
}

// --- callbacks ----------------------------------------------------------------
namespace {

std::string remove_end_str(const std::string& s, const std::string& suffix) {
    if (s.size() >= suffix.size() &&
        s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0)
        return s.substr(0, s.size() - suffix.size());
    return s;
}

// _postprocessor_opts_parser: dict(_postprocessor_opts_parser(*val.split(':', 1)))
OptValue process_postprocessor_opts(const std::string& val) {
    std::string key, rest;
    size_t colon = val.find(':');
    if (colon == std::string::npos) {
        key = val;
    } else {
        key = val.substr(0, colon);
        rest = val.substr(colon + 1);
    }
    std::map<std::string, OptValue> out;
    if (!rest.empty()) {
        for (const auto& item : split_keep_empty(rest, ';')) {
            size_t eq = item.find('=');
            if (eq == std::string::npos) {
                throw std::invalid_argument(
                    "dictionary update sequence element #0 has length 1; 2 is required");
            }
            out[item.substr(0, eq)] = OptValue::string(item.substr(eq + 1));
        }
    }
    out["key"] = OptValue::string(remove_end_str(key, "PP"));
    return OptValue::dict(std::move(out));
}

// _extractor_arg_parser lambda for --extractor-args
OptValue process_extractor_args(const std::string& val) {
    std::map<std::string, OptValue> out;
    for (const auto& arg : split_keep_empty(val, ';')) {
        size_t eq = arg.find('=');
        std::string key = eq == std::string::npos ? arg : arg.substr(0, eq);
        std::string vals = eq == std::string::npos ? "" : arg.substr(eq + 1);
        key = to_lower_ascii(trim_ascii(key));
        std::string k2;
        for (char c : key) k2 += (c == '-' ? '_' : c);
        key = k2;
        std::vector<std::string> parts;
        for (auto p : split_unescaped_comma(vals)) {
            p = replace_all(p, "\\,", ",");
            parts.push_back(trim_ascii(p));
        }
        out[key] = OptValue::str_list(parts);
    }
    return OptValue::dict(std::move(out));
}

std::string apply_list_process(const std::string& process, const std::string& value,
                               const std::string& dest) {
    (void)dest;
    if (process == "strip") return trim_ascii(value);
    return value;  // "__lambda__" handled by the caller (dict-valued)
}

}  // namespace

void OptionParser::run_callback(OptionDef def, const std::string& opt_str,
                                const std::vector<OptValue>& values, Run& run) {
    const std::string& cb = def.callback;
    if (cb == "_list_from_options_callback") {
        std::string v = values.empty() ? "" : values[0].as_string();
        cb_list_from_options(def, opt_str, v, run);
    } else if (cb == "_set_from_options_callback") {
        std::string v = values.empty() ? "" : values[0].as_string();
        cb_set_from_options(def, opt_str, v, run);
    } else if (cb == "_dict_from_options_callback") {
        std::vector<std::string> v;
        for (const auto& x : values) v.push_back(x.as_string());
        cb_dict_from_options(def, opt_str, v, run);
    } else if (cb == "_create_alias") {
        std::vector<std::string> v;
        for (const auto& x : values) v.push_back(x.as_string());
        cb_create_alias(def, opt_str, v, run);
    } else if (cb == "_alias_callback") {
        std::vector<std::string> v;
        for (const auto& x : values) v.push_back(x.as_string());
        cb_alias(def, opt_str, v, run);
    } else if (cb == "_preset_alias_callback") {
        std::string v = values.empty() ? "" : values[0].as_string();
        cb_preset_alias(def, opt_str, v, run);
    } else if (cb == "_deprecated_option_callback") {
        cb_deprecated(def, opt_str, run);
    } else if (cb == "__lambda__") {
        cb_write_thumbnail(def, run);
    } else {
        throw std::runtime_error("unknown callback " + cb);
    }
}

void OptionParser::cb_list_from_options(const OptionDef& def, const std::string& opt_str,
                                        const std::string& value, Run& run) {
    (void)opt_str;
    const CallbackSpec& cb = def.cb;
    std::vector<OptValue> parts;
    auto process_one = [&](const std::string& raw) {
        if (cb.process == "__lambda__") {
            // only --use-postprocessor: dict(_postprocessor_opts_parser(...))
            if (def.dest == "add_postprocessors") {
                OptValue d = process_postprocessor_opts(raw);
                if (python_truthy(d)) parts.push_back(d);
            }
            return;
        }
        std::string v = apply_list_process(cb.process, raw, def.dest);
        if (!v.empty()) parts.push_back(OptValue::string(v));
    };
    if (cb.has_delim && !cb.delim.has_value()) {
        // delim=None: whole value
        process_one(value);
    } else {
        std::string delim = cb.has_delim ? *cb.delim : ",";
        for (const auto& p : split_keep_empty(value, delim.empty() ? ',' : delim[0]))
            process_one(p);
    }
    OptValue cur = run.values.get(def.dest);
    OptValue::List current;
    if (cur.is_list()) current = cur.as_list();
    OptValue::List result;
    if (cb.append == 1) {
        result = current;
        result.insert(result.end(), parts.begin(), parts.end());
    } else if (cb.append == -1) {
        result = parts;
        result.insert(result.end(), current.begin(), current.end());
    } else {
        result = parts;
    }
    run.values.set(def.dest, OptValue::list(std::move(result)));
}

void OptionParser::cb_set_from_options(const OptionDef& def, const std::string& opt_str,
                                       const std::string& value, Run& run) {
    const CallbackSpec& cb = def.cb;
    std::vector<std::string> vals;
    auto process_one = [&](const std::string& raw) {
        std::string v = raw;
        if (cb.process == "lower_strip") v = to_lower_ascii(trim_ascii(v));
        else if (cb.process == "strip") v = trim_ascii(v);
        vals.push_back(v);
    };
    if (cb.has_delim && !cb.delim.has_value()) {
        process_one(value);
    } else {
        std::string delim = cb.has_delim ? *cb.delim : ",";
        for (const auto& p : split_keep_empty(value, delim.empty() ? ',' : delim[0]))
            process_one(p);
    }
    OptValue cur = run.values.get(def.dest);
    std::vector<std::string> start;
    if (cur.is_set()) start.assign(cur.as_set().begin(), cur.as_set().end());
    // NOTE: start order for a Python set is hash order; C++ uses sorted
    // order. Membership semantics are identical; only str() order differs.
    std::vector<std::string> requested;
    try {
        requested = ordered_set_from_options(vals, cb.aliases, cb.allowed_values, start);
    } catch (const std::invalid_argument& err) {
        throw OptionValueError("wrong " + def.metavar + " for " + opt_str + ": " +
                               err.what());
    }
    run.values.set(def.dest, OptValue::set(std::set<std::string>(requested.begin(), requested.end())));
}

void OptionParser::cb_dict_from_options(const OptionDef& def, const std::string& opt_str,
                                        const std::vector<std::string>& values, Run& run) {
    const CallbackSpec& cb = def.cb;
    OptValue cur = run.values.get(def.dest);
    std::map<std::string, OptValue> out =
        cur.is_dict() ? cur.as_dict_plain() : std::map<std::string, OptValue>{};
    bool multiple_args = values.size() > 1;
    std::string first = values.empty() ? "" : values[0];
    std::string keys_pat = cb.multiple_keys
        ? "(?:" + cb.allowed_keys + ")(?:,(?:" + cb.allowed_keys + "))*"
        : cb.allowed_keys;
    std::string pattern = "^(" + keys_pat + ")" + regex_escape(cb.delimiter) + "([\\s\\S]*)$";
    std::regex re(pattern, std::regex::ECMAScript | std::regex::icase);
    std::smatch m;
    std::vector<std::string> keys;
    OptValue val;
    if (std::regex_match(first, m, re)) {
        keys = split_keep_empty(m[1].str(), ',');
        std::string val_str = m[m.size() - 1].str();
        if (multiple_args) {
            std::vector<std::string> v = {val_str};
            for (size_t i = 1; i < values.size(); ++i) v.push_back(values[i]);
            val = OptValue::str_list(v);
        } else {
            val = OptValue::string(val_str);
        }
    } else if (cb.has_default_key) {
        keys = cb.default_key;
        if (multiple_args) val = OptValue::str_list(values);
        else val = OptValue::string(values.empty() ? "" : values[0]);
    } else {
        std::string shown;
        if (multiple_args) {
            std::vector<std::string> reps;
            for (const auto& v : values) reps.push_back(OptValue::python_repr_str(v));
            shown = "(" + join_str(reps, ", ") + ")";
        } else {
            shown = first;
        }
        throw OptionValueError("wrong " + opt_str + " formatting; it should be " +
                               def.metavar + ", not \"" + shown + "\"");
    }
    try {
        if (cb.process_key == "lower") {
            for (auto& k : keys) k = to_lower_ascii(k);
        }
        if (cb.process == "strip") {
            if (val.is_string()) val = OptValue::string(trim_ascii(val.as_string()));
        } else if (cb.process == "shlex") {
            if (val.is_string()) val = OptValue::str_list(shlex_split(val.as_string(), false));
        } else if (cb.process == "__lambda__") {
            if (def.dest == "extractor_args") {
                if (val.is_string()) val = process_extractor_args(val.as_string());
            } else {
                throw std::invalid_argument("unsupported dict process lambda for " + def.dest);
            }
        } else if (cb.process == "none" || cb.process.empty()) {
            // unchanged
        } else {
            throw std::invalid_argument("unknown dict process " + cb.process);
        }
    } catch (const OptionValueError&) {
        throw;
    } catch (const std::exception& err) {
        throw OptionValueError("wrong " + opt_str + " formatting; " + err.what());
    }
    for (const auto& key : keys) {
        if (cb.append_dict) {
            OptValue existing = out.count(key) ? out[key] : OptValue::list({});
            OptValue::List lst = existing.is_list() ? existing.as_list() : OptValue::List{};
            lst.push_back(val);
            out[key] = OptValue::list(std::move(lst));
        } else {
            out[key] = val;
        }
    }
    run.values.set(def.dest, OptValue::dict(std::move(out)));
}

void OptionParser::cb_create_alias(const OptionDef& def, const std::string& opt_str,
                                   const std::vector<std::string>& values, Run& run) {
    (void)def;
    (void)run;
    std::string aliases_str = values.at(0);
    std::string opts_str = values.at(1);
    std::vector<FormatField> fields;
    try {
        fields = parse_format_fields(opts_str);
    } catch (const std::invalid_argument& err) {
        throw OptionValueError("wrong " + opt_str + " OPTIONS formatting; " + err.what());
    }
    std::set<std::string> ids;
    for (size_t i = 0; i < fields.size(); ++i)
        ids.insert(fields[i].auto_number ? std::to_string(i) : fields[i].name);
    size_t nargs = ids.size();
    std::vector<std::string> probe;
    for (size_t i = 0; i < nargs; ++i) probe.push_back(std::to_string(i));
    try {
        (void)format_python(opts_str, probe);
    } catch (const std::invalid_argument& err) {
        throw OptionValueError("wrong " + opt_str + " OPTIONS formatting; " + err.what());
    }
    if (!alias_group_added_) alias_group_added_ = true;
    std::vector<std::string> alias_strs;
    for (const auto& part : split_keep_empty(aliases_str, ',')) {
        std::string p = trim_ascii(part);
        if (p.empty()) continue;
        alias_strs.push_back(starts_with(p, "-") ? p : "--" + p);
    }
    std::vector<std::string> argnames;
    for (size_t i = 0; i < nargs; ++i) argnames.push_back("ARG" + std::to_string(i));
    OptionDef alias_def;
    for (const auto& s : alias_strs) {
        if (starts_with(s, "--")) alias_def.long_opts.push_back(s);
        else alias_def.short_opts.push_back(s);
    }
    alias_def.group = "Aliases";
    alias_def.dest = "_triggered_aliases";
    alias_def.action = "callback";
    alias_def.type = nargs ? "string" : "";
    alias_def.nargs = (int)nargs;
    alias_def.metavar = join_str(argnames, " ");
    try {
        alias_def.help = format_python(opts_str, argnames);
    } catch (const std::invalid_argument& err) {
        throw OptionValueError("wrong " + opt_str + " formatting; " + err.what());
    }
    alias_def.callback = "_alias_callback";
    alias_def.cb.alias_opts = opts_str;
    try {
        add_option_internal(alias_def);
    } catch (const std::exception& err) {
        throw OptionValueError("wrong " + opt_str + " formatting; " + err.what());
    }
}

void OptionParser::cb_alias(const OptionDef& def, const std::string& opt_str,
                            const std::vector<std::string>& values, Run& run) {
    long long& counter = run.values.triggered_aliases[opt_str];
    counter += 1;
    if (counter > 100)
        throw OptionValueError("Alias " + opt_str + " exceeded invocation limit");
    std::vector<std::string> vals;
    if (def.nargs == 1 && !values.empty()) vals = {values[0]};
    else if (def.nargs > 1) vals = values;
    std::string expanded;
    if (vals.empty()) {
        expanded = def.cb.alias_opts;
    } else {
        std::vector<std::string> quoted;
        for (const auto& v : vals) quoted.push_back(shlex_quote(v));
        expanded = format_python(def.cb.alias_opts, quoted);
    }
    std::vector<std::string> tokens = shlex_split(expanded, false);
    run.rargs.insert(run.rargs.begin(), tokens.begin(), tokens.end());
}

void OptionParser::cb_preset_alias(const OptionDef& def, const std::string& opt_str,
                                   const std::string& value, Run& run) {
    (void)def;
    (void)opt_str;
    if (value.empty()) return;
    const std::vector<std::string>* args = nullptr;
    for (const auto& [name, a] : kPresetAliases)
        if (name == value) args = &a;
    if (!args)
        throw OptionValueError("Unknown preset alias: " + value);
    run.rargs.insert(run.rargs.begin(), args->begin(), args->end());
}

void OptionParser::cb_deprecated(const OptionDef& def, const std::string& opt_str, Run& run) {
    (void)def;
    run.values.deprecated_options.push_back(opt_str);
}

void OptionParser::cb_write_thumbnail(const OptionDef& def, Run& run) {
    OptValue cur = run.values.get(def.dest);
    if (!python_truthy(cur)) run.values.set(def.dest, OptValue::boolean(true));
}

// --- help formatting ------------------------------------------------------------
// Port of CPython optparse.HelpFormatter / IndentedHelpFormatter /
// _YoutubeDLHelpFormatter + textwrap.wrap (defaults: break_long_words,
// break_on_hyphens, drop_whitespace, replace_whitespace, expand_tabs).
namespace {

std::string expand_tabs_py(const std::string& text, size_t tabsize = 8) {
    std::string out;
    size_t col = 0;
    for (char c : text) {
        if (c == '\t') {
            size_t n = tabsize - (col % tabsize);
            out += std::string(n, ' ');
            col += n;
        } else if (c == '\n' || c == '\r') {
            out += c;
            col = 0;
        } else {
            out += c;
            ++col;
        }
    }
    return out;
}
std::string munge_whitespace(const std::string& text) {
    std::string t = expand_tabs_py(text);
    for (auto& c : t)
        if (c == '\t' || c == '\n' || c == '\v' || c == '\f' || c == '\r') c = ' ';
    return t;
}
bool is_space_only(const std::string& s) {
    return !s.empty() && std::all_of(s.begin(), s.end(), [](char c) {
               return c == ' ' || c == '\t' || c == '\n' || c == '\r' ||
                      c == '\v' || c == '\f';
           });
}
bool is_ws_char(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
}
std::vector<std::string> split_chunks(const std::string& text) {
    std::string munged = munge_whitespace(text);
    std::vector<std::string> chunks;
    size_t i = 0;
    while (i < munged.size()) {
        if (is_ws_char(munged[i])) {
            size_t j = i;
            while (j < munged.size() && is_ws_char(munged[j])) ++j;
            chunks.push_back(munged.substr(i, j - i));
            i = j;
        } else {
            size_t j = i;
            while (j < munged.size() && !is_ws_char(munged[j])) ++j;
            std::string word = munged.substr(i, j - i);
            // wordsep_re approximation: split after a hyphen between letters
            size_t start = 0;
            for (size_t k = 0; k < word.size(); ++k) {
                if (word[k] == '-' && k > 0 && k + 1 < word.size() &&
                    std::isalpha((unsigned char)word[k - 1]) &&
                    std::isalpha((unsigned char)word[k + 1])) {
                    chunks.push_back(word.substr(start, k + 1 - start));
                    start = k + 1;
                }
            }
            chunks.push_back(word.substr(start));
            i = j;
        }
    }
    chunks.erase(std::remove_if(chunks.begin(), chunks.end(),
                                [](const std::string& s) { return s.empty(); }),
                 chunks.end());
    return chunks;
}
void handle_long_word(std::vector<std::string>& rev_chunks,
                      std::vector<std::string>& cur_line, size_t cur_len, int width) {
    int space_left = width < 1 ? 1 : width - (int)cur_len;
    std::string chunk = rev_chunks.back();
    size_t end = (size_t)space_left;
    if ((int)chunk.size() > space_left) {
        size_t hyphen = std::string::npos;
        if (space_left > 0) hyphen = chunk.rfind('-', (size_t)space_left - 1);
        if (hyphen != std::string::npos && hyphen > 0) {
            bool any_non_hyphen = false;
            for (size_t k = 0; k < hyphen; ++k)
                if (chunk[k] != '-') any_non_hyphen = true;
            if (any_non_hyphen) end = hyphen + 1;
        }
    }
    cur_line.push_back(chunk.substr(0, end));
    rev_chunks.back() = chunk.substr(end);
}
std::vector<std::string> wrap_chunks(std::vector<std::string> chunks, int width,
                                     const std::string& initial_indent,
                                     const std::string& subsequent_indent) {
    std::vector<std::string> lines;
    if (width <= 0) throw std::invalid_argument("invalid width");
    std::reverse(chunks.begin(), chunks.end());
    while (!chunks.empty()) {
        std::vector<std::string> cur_line;
        size_t cur_len = 0;
        std::string indent = lines.empty() ? initial_indent : subsequent_indent;
        int w = width - (int)indent.size();
        if (!chunks.empty() && is_space_only(chunks.back()) && !lines.empty())
            chunks.pop_back();
        while (!chunks.empty()) {
            size_t l = chunks.back().size();
            if (cur_len + l <= (size_t)std::max(w, 0)) {
                cur_line.push_back(chunks.back());
                chunks.pop_back();
                cur_len += l;
            } else {
                break;
            }
        }
        if (!chunks.empty() && (int)chunks.back().size() > w) {
            handle_long_word(chunks, cur_line, cur_len, w);
            cur_len = 0;
            for (const auto& c : cur_line) cur_len += c.size();
        }
        if (!cur_line.empty() && is_space_only(cur_line.back())) {
            cur_len -= cur_line.back().size();
            cur_line.pop_back();
        }
        if (!cur_line.empty()) lines.push_back(indent + join_str(cur_line, ""));
    }
    return lines;
}
std::vector<std::string> textwrap_wrap(const std::string& text, int width,
                                       const std::string& initial_indent,
                                       const std::string& subsequent_indent) {
    return wrap_chunks(split_chunks(text), width, initial_indent, subsequent_indent);
}
std::string textwrap_fill(const std::string& text, int width, const std::string& indent) {
    auto lines = textwrap_wrap(text, width, indent, indent);
    return join_str(lines, "\n");
}

struct HelpFormatter {
    int width = 80;
    int max_help_position = 24;
    int help_position = 24;
    int help_width = 11;
    int current_indent = 0;
    int level = 0;
    int indent_increment = 2;
    std::map<std::string, std::string> option_strings;  // keyed by opt key

    void indent() {
        level += 1;
        current_indent += indent_increment;
    }
    void dedent() {
        level -= 1;
        current_indent -= indent_increment;
    }
    std::string format_heading(const std::string& heading) const {
        return std::string(current_indent, ' ') + heading + ":\n";
    }
    std::string format_usage(const std::string& usage) const {
        return "Usage: " + usage + "\n";
    }
    std::string format_text(const std::string& text) const {
        int text_width = std::max(width - current_indent, 11);
        std::string indent(current_indent, ' ');
        return textwrap_fill(text, text_width, indent);
    }
    std::string format_description(const std::string& description) const {
        if (description.empty()) return "";
        return format_text(description) + "\n";
    }
    std::string format_epilog(const std::string& epilog) const {
        if (epilog.empty()) return "";
        return "\n" + format_text(epilog) + "\n";
    }
};

}  // namespace

int OptionParser::terminal_width() const {
    if (term_width_ > 0) return term_width_;
    const char* cols = std::getenv("COLUMNS");
    if (cols) {
        try {
            int w = std::stoi(cols);
            if (w > 0) return w;
        } catch (...) {
        }
    }
#if defined(__linux__)
    struct winsize ws;
    if (::ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0) return ws.ws_col;
#endif
    return 80;
}

std::string OptionParser::format_option_strings(const OptionDef& def) const {
    std::vector<std::string> parts;
    if (!def.short_opts.empty()) parts.push_back(def.short_opts[0]);
    if (!def.long_opts.empty()) parts.push_back(def.long_opts[0]);
    std::string opts = join_str(parts, ", ");
    if (def.takes_value()) opts += " " + def.metavar;
    return opts;
}

std::string OptionParser::expand_default(const OptionDef& def) const {
    auto it = defaults_.find(def.dest);
    std::string dflt = "none";
    if (it != defaults_.end() && !it->second.is_none()) dflt = it->second.python_str();
    return replace_all(def.help, "%default", dflt);
}

std::string OptionParser::format_option_help() const {
    int width = terminal_width();
    int max_help_position = (int)(0.45 * width);
    HelpFormatter fmt;
    fmt.width = width;
    fmt.max_help_position =
        std::min(max_help_position, std::max(width - 20, fmt.indent_increment * 2));
    fmt.help_position = fmt.max_help_position;

    // store_option_strings
    auto key_of = [](const OptionDef& d) { return d.opt_string(); };
    auto visible = [&](const OptionDef& d) { return !d.suppressed; };
    fmt.indent();
    int max_len = 0;
    for (const auto& def : options_) {
        if (def.group.empty() && visible(def)) {
            std::string s = format_option_strings(def);
            fmt.option_strings[key_of(def)] = s;
            max_len = std::max(max_len, (int)s.size() + fmt.current_indent);
        }
    }
    fmt.indent();
    for (const auto& group : group_order_) {
        if (group == "Aliases" && alias_options_.empty()) continue;
        for (const auto& def : options_) {
            if (def.group == group && visible(def)) {
                std::string s = format_option_strings(def);
                fmt.option_strings[key_of(def)] = s;
                max_len = std::max(max_len, (int)s.size() + fmt.current_indent);
            }
        }
    }
    fmt.dedent();
    fmt.dedent();
    fmt.help_position = std::min(max_len + 2, fmt.max_help_position);
    fmt.help_width = std::max(width - fmt.help_position, 11);

    auto format_option = [&](const OptionDef& def, const std::string& key) {
        std::string opts = fmt.option_strings.count(key) ? fmt.option_strings.at(key)
                                                         : format_option_strings(def);
        int opt_width = fmt.help_position - fmt.current_indent - 2;
        int indent_first = 0;
        std::string result;
        if ((int)opts.size() > opt_width) {
            opts = std::string(fmt.current_indent, ' ') + opts + "\n";
            indent_first = fmt.help_position;
        } else {
            opts = std::string(fmt.current_indent, ' ') + opts +
                   std::string(std::max(opt_width - (int)opts.size(), 0), ' ') + "  ";
        }
        result += opts;
        if (!def.help.empty()) {
            std::string help_text = expand_default(def);
            auto help_lines = textwrap_wrap(help_text, fmt.help_width, "", "");
            if (!help_lines.empty()) {
                result += std::string(indent_first, ' ') + help_lines[0] + "\n";
                for (size_t i = 1; i < help_lines.size(); ++i)
                    result += std::string(fmt.help_position, ' ') + help_lines[i] + "\n";
            }
        } else if (!opts.empty() && opts.back() != '\n') {
            result += "\n";
        }
        return result;
    };
    auto format_container = [&](const std::vector<const OptionDef*>& opts) {
        std::string out;
        for (const OptionDef* d : opts)
            if (visible(*d)) out += format_option(*d, key_of(*d));
        return out;
    };

    std::string result;
    result += fmt.format_heading("Options");
    fmt.indent();
    std::vector<const OptionDef*> ungrouped;
    for (const auto& def : options_)
        if (def.group.empty()) ungrouped.push_back(&def);
    if (!ungrouped.empty()) {
        result += format_container(ungrouped);
        result += "\n";
    }
    for (const auto& group : group_order_) {
        if (group == "Aliases" && alias_options_.empty()) continue;
        std::vector<const OptionDef*> gopts;
        for (const auto& def : options_)
            if (def.group == group) gopts.push_back(&def);
        result += fmt.format_heading(group);
        fmt.indent();
        std::string body;
        auto dit = kOptionGroupDescriptions.find(group);
        if (dit != kOptionGroupDescriptions.end())
            body += fmt.format_description(dit->second);
        if (!gopts.empty()) {
            if (!body.empty()) body += "\n";
            body += format_container(gopts);
        }
        result += body;
        fmt.dedent();
        result += "\n";
    }
    fmt.dedent();
    // "".join(result[:-1]): drop the trailing "\n" separator
    if (!result.empty() && result.back() == '\n') result.pop_back();

    // _YoutubeDLOptionParser.format_option_help: Preset Aliases section
    fmt.indent();
    std::string heading = fmt.format_heading("Preset Aliases");
    fmt.indent();
    std::string description = fmt.format_description(
        "Predefined aliases for convenience and ease of use. Note that future "
        "versions of yt-dlp may add or adjust presets, but the existing preset "
        "names will not be changed or removed");
    std::vector<std::string> preset_entries;
    for (const auto& [name, args] : kPresetAliases) {
        OptionDef preset;
        preset.short_opts = {"-t"};
        preset.help = shlex_join(args);
        std::string key = "-t " + name;
        fmt.option_strings[key] = key;
        preset_entries.push_back(format_option(preset, key));
    }
    fmt.dedent();
    fmt.dedent();
    // Python: help_lines = '\n'.join(result) where each entry ends with
    // '\n' -- hence the blank line between presets and the trailing '\n'
    // (which, with format_epilog's leading '\n', leaves a blank line
    // before the epilog).
    std::string help_lines = join_str(preset_entries, "\n");
    return result + "\n" + heading + description + "\n" + help_lines;
}

std::string OptionParser::format_help() const {
    std::string result = usage_text() + "\n";
    result += format_option_help();
    HelpFormatter fmt;
    fmt.width = terminal_width();
    result += fmt.format_epilog(
        "See full documentation at  https://github.com/yt-dlp/yt-dlp#readme");
    return result;
}

// --- Config -----------------------------------------------------------------
namespace {

std::string python_list_repr(const std::vector<std::string>& items) {
    std::vector<std::string> reps;
    for (const auto& s : items) reps.push_back(OptValue::python_repr_str(s));
    return "[" + join_str(reps, ", ") + "]";
}

// _load_from_config_dirs candidate paths for one config dir (in order).
std::vector<std::string> config_dir_candidates(const std::string& dir) {
    auto [head, tail] = split_path(dir);
    std::vector<std::string> out;
    out.push_back(join_path(head, "yt-dlp.conf"));
    if (!tail.empty() && tail[0] == '.')
        out.push_back(join_path(head, "yt-dlp.conf.txt"));
    out.push_back(join_path(dir, "config"));
    out.push_back(join_path(dir, "config.txt"));
    return out;
}
bool fs_exists(const std::string& p) {
    std::error_code ec;
    return std::filesystem::exists(p, ec);
}
bool fs_is_dir(const std::string& p) {
    std::error_code ec;
    return std::filesystem::is_directory(p, ec);
}
std::string fs_realpath(const std::string& p) {
    std::error_code ec;
    auto c = std::filesystem::canonical(p, ec);
    if (!ec) return c.string();
    return std::filesystem::absolute(p, ec).lexically_normal().string();
}
void append_utf8(std::string& out, uint32_t cp) {
    if (cp < 0x80) {
        out += (char)cp;
    } else if (cp < 0x800) {
        out += (char)(0xC0 | (cp >> 6));
        out += (char)(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += (char)(0xE0 | (cp >> 12));
        out += (char)(0x80 | ((cp >> 6) & 0x3F));
        out += (char)(0x80 | (cp & 0x3F));
    } else {
        out += (char)(0xF0 | (cp >> 18));
        out += (char)(0x80 | ((cp >> 12) & 0x3F));
        out += (char)(0x80 | ((cp >> 6) & 0x3F));
        out += (char)(0x80 | (cp & 0x3F));
    }
}
std::string decode_utf16(const std::string& bytes, bool big_endian) {
    std::string out;
    auto unit = [&](size_t i) -> uint16_t {
        uint8_t a = (uint8_t)bytes[i], b = (uint8_t)bytes[i + 1];
        return big_endian ? (uint16_t)((a << 8) | b) : (uint16_t)((b << 8) | a);
    };
    for (size_t i = 0; i + 1 < bytes.size(); i += 2) {
        uint16_t u = unit(i);
        if (u >= 0xD800 && u <= 0xDBFF && i + 3 < bytes.size()) {
            uint16_t lo = unit(i + 2);
            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                append_utf8(out, 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00));
                i += 2;
                continue;
            }
        }
        append_utf8(out, u);
    }
    return out;
}
std::string decode_utf32(const std::string& bytes, bool big_endian) {
    std::string out;
    for (size_t i = 0; i + 3 < bytes.size(); i += 4) {
        uint32_t cp;
        if (big_endian) {
            cp = ((uint32_t)(uint8_t)bytes[i] << 24) |
                 ((uint32_t)(uint8_t)bytes[i + 1] << 16) |
                 ((uint32_t)(uint8_t)bytes[i + 2] << 8) | (uint8_t)bytes[i + 3];
        } else {
            cp = ((uint32_t)(uint8_t)bytes[i + 3] << 24) |
                 ((uint32_t)(uint8_t)bytes[i + 2] << 16) |
                 ((uint32_t)(uint8_t)bytes[i + 1] << 8) | (uint8_t)bytes[i];
        }
        append_utf8(out, cp);
    }
    return out;
}
// utils.determine_file_encoding + decode (UTF-8 is passed through).
std::string decode_config_bytes(const std::string& bytes) {
    if (bytes.size() >= 3 && bytes.compare(0, 3, "\xEF\xBB\xBF") == 0)
        return bytes.substr(3);
    if (bytes.size() >= 4 && bytes.compare(0, 4, "\x00\x00\xFE\xFF") == 0)
        return decode_utf32(bytes.substr(4), true);
    if (bytes.size() >= 4 && bytes.compare(0, 4, "\xFF\xFE\x00\x00") == 0)
        return decode_utf32(bytes.substr(4), false);
    if (bytes.size() >= 2 && bytes.compare(0, 2, "\xFF\xFE") == 0)
        return decode_utf16(bytes.substr(2), false);
    if (bytes.size() >= 2 && bytes.compare(0, 2, "\xFE\xFF") == 0)
        return decode_utf16(bytes.substr(2), true);
    // '# coding: <enc>' declaration, searched in the first 512 bytes
    // with NUL bytes stripped (Python: re (?m)^#\s*coding\s*:\s*(\S+)\s*$).
    std::string head = bytes.substr(0, 512);
    head.erase(std::remove(head.begin(), head.end(), '\0'), head.end());
    static const std::regex coding_re(R"(^#\s*coding\s*:\s*(\S+)\s*$)");
    for (const auto& line : split_keep_empty(head, '\n')) {
        std::smatch m;
        if (std::regex_match(line, m, coding_re)) {
            std::string enc = to_lower_ascii(m[1].str());
            if (enc == "utf-16" || enc == "utf-16-le") return decode_utf16(bytes, false);
            if (enc == "utf-16-be") return decode_utf16(bytes, true);
            // ASCII-compatible encodings (utf-8, latin-1, ...): passthrough
            return bytes;
        }
    }
    return bytes;
}

}  // namespace

Config::Config(OptionParser& parser, const Env& env, ReadFileFn read_file,
               ReadStdinFn read_stdin, std::string executable_path)
    : parser_(parser),
      env_(env),
      read_file_(read_file ? std::move(read_file) : &Config::read_file_default),
      read_stdin_(read_stdin ? std::move(read_stdin)
                             : [] {
                                   std::string all(
                                       (std::istreambuf_iterator<char>(std::cin)),
                                       std::istreambuf_iterator<char>());
                                   return shlex_split(all, true);
                               }),
      executable_path_(std::move(executable_path)),
      loaded_paths_(std::make_shared<std::set<std::string>>()) {}

bool Config::init(std::vector<std::string> args,
                  std::optional<std::string> filename) {
    own_args_ = std::move(args);
    has_own_args_ = true;
    filename_ = std::move(filename);
    return load_configs();
}

bool Config::load_configs() {
    std::string directory;
    if (filename_) {
        std::string location = fs_realpath(*filename_);
        directory = split_path(location).first;
        if (loaded_paths_->count(location)) return false;
        loaded_paths_->insert(location);
    }
    initialized_ = true;
    auto [opts, ignored] = parser_.parse_known_args(own_args_);
    parsed_args_ = own_args_;
    OptValue locs = opts.get("config_locations");
    std::vector<std::string> locations;
    if (locs.is_list()) locations = locs.as_str_list();
    for (const auto& location : locations) {
        if (location == "-") {
            if (loaded_paths_->count("-")) continue;
            loaded_paths_->insert("-");
            append_config(read_stdin_(), std::nullopt, "stdin");
            continue;
        }
        std::string loc = join_path(directory, env_.expand_path(location));
        if (fs_is_dir(loc)) loc = join_path(loc, "yt-dlp.conf");
        if (!fs_exists(loc))
            parser_.error("config location " + loc + " does not exist");
        auto conf = read_file_(loc);
        append_config(conf ? *conf : std::vector<std::string>{}, loc, "");
    }
    return true;
}

void Config::append_config(std::vector<std::string> args,
                           std::optional<std::string> filename,
                           const std::string& label) {
    auto config = std::make_shared<Config>(parser_, env_, read_file_, read_stdin_,
                                           executable_path_);
    config->loaded_paths_ = loaded_paths_;  // shared with the parent
    config->label_ = label;
    if (config->init(std::move(args), std::move(filename)))
        configs_.push_back(std::move(config));
}

std::vector<std::string> Config::all_args() const {
    std::vector<std::string> out;
    for (auto it = configs_.rbegin(); it != configs_.rend(); ++it) {
        auto sub = (*it)->all_args();
        out.insert(out.end(), sub.begin(), sub.end());
    }
    if (parsed_args_) out.insert(out.end(), parsed_args_->begin(), parsed_args_->end());
    return out;
}

std::pair<Values, std::vector<std::string>> Config::parse_known_args(bool strict) {
    return parser_.parse_known_args(all_args(), strict);
}

std::pair<Values, std::vector<std::string>> Config::parse_args() {
    return parser_.parse_args(all_args());
}

std::string Config::to_string() const {
    std::vector<std::string> parts;
    if (has_own_args_) {
        std::vector<std::string> label_parts;
        if (!label_.empty()) label_parts.push_back(label_);
        label_parts.push_back("config");
        if (filename_) label_parts.push_back("\"" + *filename_ + "\"");
        std::string label = join_str(label_parts, " ");
        if (!label.empty()) label[0] = (char)std::toupper((unsigned char)label[0]);
        parts.push_back(label + ": " + python_list_repr(hide_login_info(own_args_)));
    }
    for (const auto& c : configs_) {
        std::string s = "\n" + c->to_string();
        s = replace_all(s, "\n", "\n| ");
        parts.push_back(s.substr(1));
    }
    return join_str(parts, "\n");
}

std::vector<std::string> Config::hide_login_info(std::vector<std::string> opts) {
    static const std::set<std::string> kPrivate = {
        "-p", "--password", "-u", "--username", "--video-password",
        "--ap-password", "--ap-username"};
    // ^(key)=.+$ with the private option names escaped
    static const std::regex eq_re(
        R"(^(\-\-ap\-password|\-\-ap\-username|\-\-video\-password|\-\-password|\-\-username|\-p|\-u)=.+$)");
    for (auto& o : opts) {
        std::smatch m;
        if (std::regex_match(o, m, eq_re)) o = m[1].str() + "=PRIVATE";
    }
    for (size_t i = 0; i < opts.size(); ++i) {
        if (kPrivate.count(opts[i]) && i + 1 < opts.size()) opts[i + 1] = "PRIVATE";
    }
    return opts;
}

std::optional<std::vector<std::string>> Config::read_file_default(
    const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    std::string bytes((std::istreambuf_iterator<char>(in)),
                      std::istreambuf_iterator<char>());
    std::string text;
    try {
        text = decode_config_bytes(bytes);
        return shlex_split(text, true);
    } catch (const std::exception& err) {
        throw std::invalid_argument("Unable to parse \"" + path + "\": " + err.what());
    }
}

// --- parseOpts ---------------------------------------------------------------
ParseOptsResult parse_opts(const ParseOptsParams& params) {
    OptionParser parser;
    if (!params.prog.empty()) parser.set_prog(params.prog);
    const Env& env = params.env;
    std::ostream& out = params.out ? *params.out : std::cout;
    Config root(parser, env, params.read_file, params.read_stdin,
                params.executable_path);
    bool ignore = params.ignore_config_files.value_or(params.override_args.has_value());

    // optparse.Values({'verbose': True, 'print_help': False})
    Values opts;
    opts.set("verbose", OptValue::boolean(true));
    opts.set("print_help", OptValue::boolean(false));
    std::vector<std::string> args;
    bool loaded_all = false;

    auto add_config_file = [&](const std::string& label,
                               const std::string& path) -> bool {
        if (root.parse_known_args().first.get_bool("ignoreconfig")) return false;
        auto conf = root.read_file(path);
        if (conf) root.append_config(*conf, path, label);
        return true;
    };
    auto add_config_dirs = [&](const std::string& label,
                               const std::vector<std::string>& dirs) -> bool {
        if (root.parse_known_args().first.get_bool("ignoreconfig")) return false;
        for (const auto& dir : dirs) {
            for (const auto& candidate : config_dir_candidates(dir)) {
                auto conf = root.read_file(candidate);
                if (conf) {
                    root.append_config(*conf, candidate, label);
                    return true;
                }
            }
        }
        return true;
    };

    // load_configs() generator steps, evaluated lazily in order (all()
    // short-circuits on the first False).
    std::vector<std::function<bool()>> steps;
    steps.push_back([&] { return !ignore; });
    steps.push_back([&] {
        return add_config_file(
            "Portable",
            join_path(get_executable_path(env, params.executable_path), "yt-dlp.conf"));
    });
    steps.push_back([&] {
        auto [v, ignored] = root.parse_known_args();
        std::string home;
        OptValue paths = v.get("paths");
        if (paths.is_dict()) {
            auto d = paths.as_dict_plain();
            auto it = d.find("home");
            if (it != d.end() && it->second.is_string()) home = it->second.as_string();
        }
        return add_config_file(
            "Home", join_path(trim_ascii(env.expand_path(home)), "yt-dlp.conf"));
    });
    steps.push_back(
        [&] { return add_config_dirs("User", get_user_config_dirs("yt-dlp", env)); });
    steps.push_back(
        [&] { return add_config_dirs("System", get_system_config_dirs("yt-dlp")); });

    auto finally_block = [&]() {
        if (opts.get_bool("verbose")) {
            std::string v = "\n" + root.to_string();
            v = replace_all(v, "\n| ", "\n[debug] ");
            if (!v.empty()) v = v.substr(1);
            out << v << "\n";
        }
        if (opts.get_bool("print_help")) {
            if (opts.get_bool("verbose")) out << "\n";
            out << parser.format_help();
        }
    };

    try {
        try {
            if (params.override_args)
                root.append_config(*params.override_args, std::nullopt, "Override");
            else
                root.append_config(params.argv, std::nullopt, "Command-line");
            loaded_all = true;
            for (auto& step : steps) {
                if (!step()) {
                    loaded_all = false;
                    break;
                }
            }
        } catch (const std::invalid_argument& err) {
            parser.error(err.what());
        }
        if (loaded_all && root.parse_known_args().first.get_bool("ignoreconfig")) {
            auto& cfgs = root.configs_mut();
            for (size_t i = 0; i < cfgs.size(); ++i) {
                if (cfgs[i]->label() == "User") {
                    cfgs.erase(cfgs.begin() + (ptrdiff_t)i);
                    break;
                }
            }
        }
        try {
            if (!root.configs().empty()) root.configs_mut()[0]->load_configs();
        } catch (const std::invalid_argument& err) {
            parser.error(err.what());
        }
        auto [o, a] = root.parse_args();
        opts = o;
        args = a;
    } catch (const OptParseError&) {
        try {
            (void)root.parse_known_args(false);
        } catch (...) {
        }
        finally_block();
        throw;
    } catch (const HelpExit&) {
        opts.set("verbose", OptValue::boolean(false));
        finally_block();
        throw;
    } catch (const VersionExit&) {
        opts.set("verbose", OptValue::boolean(false));
        finally_block();
        throw;
    }
    finally_block();
    ParseOptsResult result;
    result.opts = opts;
    result.args = args;
    result.print_help = opts.get_bool("print_help");
    if (result.print_help) throw HelpExit{};
    return result;
}

}  // namespace ytdlp
