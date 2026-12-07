#include "youtubedl.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <random>

#include "format_sorter.hpp"
#include "minicurses.hpp"
#include "postprocessor.hpp"  // shell_quote (shlex.join)
#include "traversal.hpp"
#include "utils_date.hpp"
#include "utils_html.hpp"
#include "utils_misc.hpp"
#include "utils_parse.hpp"

namespace ytdlp {
namespace {

std::string default_out(const std::string& s) {
    std::fputs(s.c_str(), stdout);
    return s;
}
std::string default_err(const std::string& s) {
    std::fputs(s.c_str(), stderr);
    return s;
}

std::string replace_all(std::string s, const std::string& from, const std::string& to) {
    size_t pos = 0;
    while ((pos = s.find(from, pos)) != std::string::npos) {
        s.replace(pos, from.size(), to);
        pos += to.size();
    }
    return s;
}

std::string strip_str(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace((unsigned char)s[a])) ++a;
    size_t b = s.size();
    while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
    return s.substr(a, b - a);
}

bool ends_with_punct(const std::string& s) {
    if (s.empty()) return false;
    char c = s.back();
    return c == '.' || c == '!' || c == '?';
}

// ---- %-format scanner (STR_FORMAT_RE_TMPL) ----
// A match: '%' not preceded by '%', then (%%)* pairs (greedy,
// backtracking), then '%', then optional '(key)', then a format
// (conversion flags, min width, precision, length modifier, then the
// conversion spec).  key_pred decides which keys match; conv is either
// a set of allowed conversion chars, or the escape lookahead (next
// char must not be '%', '(' or NUL; end of string is fine).
struct SpecMatch {
    size_t start = 0;  // start of the whole match (incl. prefix pairs)
    size_t end = 0;    // end of the whole match
    bool has_key = false;
    size_t key_start = 0, key_end = 0;  // inside the parens
    size_t conv_pos = 0;                // position of the conversion char (if any)
    bool has_conv = false;
};

bool key_matches_escape(const std::string& key) { return key.empty(); }
bool key_matches_validate(const std::string& /*key*/) { return true; }

// Try to match a spec starting at pos (s[pos] == '%', not preceded by
// '%').  Returns nullopt when nothing matches here.
std::optional<SpecMatch> match_spec(const std::string& s, size_t pos, bool escape_mode) {
    // Count consecutive '%' pairs for the prefix.
    size_t max_pairs = 0;
    while (pos + 2 * (max_pairs + 1) <= s.size() && s[pos + 2 * max_pairs] == '%' &&
           s[pos + 2 * max_pairs + 1] == '%') {
        ++max_pairs;
    }
    for (size_t pairs = max_pairs;; --pairs) {
        size_t pct = pos + 2 * pairs;  // position of the '%' that starts the spec
        if (pct >= s.size() || s[pct] != '%') {
            if (pairs == 0) break;
            continue;
        }
        size_t cur = pct + 1;
        SpecMatch m;
        m.start = pos;
        // Optional (key).
        if (cur < s.size() && s[cur] == '(') {
            size_t close = s.find(')', cur + 1);
            if (close != std::string::npos) {
                std::string key = s.substr(cur + 1, close - (cur + 1));
                bool key_ok = escape_mode ? key_matches_escape(key) : key_matches_validate(key);
                if (key_ok) {
                    // In escape mode the key must be empty, i.e. "()".
                    // In validate mode any [^)]* key is fine.
                    if (escape_mode && !key.empty()) {
                        // fall through: no key
                    } else {
                        m.has_key = true;
                        m.key_start = cur + 1;
                        m.key_end = close;
                        cur = close + 1;
                    }
                }
            }
        }
        // Format: [#0\-+ ]* \d* (?:\.\d+)? [hlL]? <conversion>
        size_t f = cur;
        while (f < s.size() && (s[f] == '#' || s[f] == '0' || s[f] == '-' || s[f] == '+' ||
                                s[f] == ' ')) {
            ++f;
        }
        while (f < s.size() && std::isdigit((unsigned char)s[f])) ++f;
        if (f < s.size() && s[f] == '.') {
            size_t g = f + 1;
            while (g < s.size() && std::isdigit((unsigned char)s[g])) ++g;
            if (g > f + 1) f = g;
        }
        // Length modifier [hlL] is optional; backtrack it when the next
        // char is itself a conversion (e.g. %(x)l: 'l' is the conversion,
        // not a length modifier).  Escape mode has no conversion char, so
        // only the validate branch needs the retry.
        bool had_len = false;
        if (f < s.size() && (s[f] == 'h' || s[f] == 'l' || s[f] == 'L')) {
            ++f;
            had_len = true;
        }
        if (escape_mode) {
            // Conversion "type" is the negative lookahead (?![%(\0]):
            // the next char must not be '%', '(' or NUL (end is fine).
            if (f >= s.size() || (s[f] != '%' && s[f] != '(' && s[f] != '\0')) {
                m.end = f;
                m.has_conv = false;
                return m;
            }
        } else {
            if (!(f < s.size() && std::string("ljhqBUDS").find(s[f]) != std::string::npos) &&
                had_len) {
                --f;
            }
            if (f < s.size() && std::string("ljhqBUDS").find(s[f]) != std::string::npos) {
                m.end = f + 1;
                m.conv_pos = f;
                m.has_conv = true;
                return m;
            }
        }
        if (pairs == 0) break;
    }
    return std::nullopt;
}

// Python's `%` operator with a defaultdict(int) mapping, used by
// validate_outtmpl.  Returns an error message on failure.
std::optional<std::string> percent_format_check(const std::string& s) {
    size_t i = 0;
    while (i < s.size()) {
        if (s[i] != '%') {
            ++i;
            continue;
        }
        if (i + 1 < s.size() && s[i + 1] == '%') {
            i += 2;
            continue;
        }
        // '%' spec.
        size_t cur = i + 1;
        std::optional<std::string> key;
        if (cur < s.size() && s[cur] == '(') {
            size_t close = s.find(')', cur + 1);
            if (close == std::string::npos) return "incomplete format";
            key = s.substr(cur + 1, close - (cur + 1));
            cur = close + 1;
        }
        if (cur >= s.size()) return "incomplete format";
        // flags / width / precision / length
        while (cur < s.size() &&
               (s[cur] == '#' || s[cur] == '0' || s[cur] == '-' || s[cur] == '+' ||
                s[cur] == ' ' || s[cur] == '*')) {
            if (s[cur] == '*') return "not all arguments converted during string formatting";
            ++cur;
        }
        while (cur < s.size() && std::isdigit((unsigned char)s[cur])) ++cur;
        if (cur < s.size() && s[cur] == '.') {
            ++cur;
            if (cur < s.size() && s[cur] == '*')
                return "not all arguments converted during string formatting";
            while (cur < s.size() && std::isdigit((unsigned char)s[cur])) ++cur;
        }
        if (cur < s.size() && (s[cur] == 'h' || s[cur] == 'l' || s[cur] == 'L')) ++cur;
        if (cur >= s.size()) return "incomplete format";
        char conv = s[cur];
        if (std::string("diouxXeEfFgGcrsa").find(conv) == std::string::npos) {
            return std::string("unsupported format character '") + conv + "'";
        }
        if (!key.has_value()) {
            // A bare (non-mapping) spec with a mapping argument:
            // Python raises TypeError, not ValueError, so validate
            // (which only catches ValueError) lets it through.  But
            // escape_outtmpl has already doubled every bare spec that
            // is not a mapping key, so this is unreachable for
            // validate_outtmpl input; treat it as valid.
        }
        i = cur + 1;
    }
    return std::nullopt;
}

}  // namespace

std::string bug_reports_message(const std::string& before) {
    std::string msg =
        "please report this issue on  https://github.com/yt-dlp/yt-dlp/issues?q= , "
        "filling out the appropriate issue template. Confirm you are on the latest version "
        "using  yt-dlp -U";
    std::string b = before;
    while (!b.empty() && std::isspace((unsigned char)b.back())) b.pop_back();
    if (b.empty() || ends_with_punct(b)) {
        if (!msg.empty()) msg[0] = (char)std::toupper((unsigned char)msg[0]);
    }
    return (b.empty() ? std::string("") : b + " ") + msg;
}

YoutubeDL::YoutubeDL(Value params_in, YdlSinks sinks) : params(std::move(params_in)) {
    sinks_ = std::move(sinks);
    if (!sinks_.out) sinks_.out = [](const std::string& s) { (void)default_out(s); };
    if (!sinks_.error) sinks_.error = [](const std::string& s) { (void)default_err(s); };
    if (!sinks_.screen) sinks_.screen = sinks_.error;
    if (!sinks_.bidi) sinks_.bidi = [](const std::string& s) { return s; };
    init_from_params();
}

Value YoutubeDL::get_param(const std::string& key, const Value& default_value) const {
    if (const Value* v = params.find(key)) return *v;
    return default_value;
}

bool YoutubeDL::param_bool(const std::string& key, bool default_value) const {
    if (const Value* v = params.find(key)) {
        if (v->is_bool()) return v->as_bool();
        if (v->is_number()) return v->as_number() != 0;
        return v->truthy();
    }
    return default_value;
}

std::string YoutubeDL::bidi_workaround(const std::string& message) const {
    return sinks_.bidi ? sinks_.bidi(message) : message;
}

void YoutubeDL::write_string(const std::string& message,
                             const std::function<void(const std::string&)>& sink,
                             bool only_once) {
    if (only_once) {
        if (printed_messages_.count(message)) return;
        printed_messages_.insert(message);
    }
    if (sink) sink(message);
}

void YoutubeDL::to_stdout(const std::string& message) {
    write_string(bidi_workaround(message) + "\n", sinks_.out);
}

void YoutubeDL::to_screen(const std::string& message, bool skip_eol,
                          std::optional<bool> quiet, bool only_once) {
    if (sinks_.logger_debug) {
        sinks_.logger_debug(message);
        return;
    }
    bool q = quiet.has_value() ? *quiet : param_bool("quiet", false);
    if (q && !param_bool("verbose", false)) return;
    write_string(bidi_workaround(message) + (skip_eol ? "" : "\n"), sinks_.screen, only_once);
}

void YoutubeDL::to_stderr(const std::string& message, bool only_once) {
    if (sinks_.logger_error) {
        sinks_.logger_error(message);
        return;
    }
    write_string(bidi_workaround(message) + "\n", sinks_.error, only_once);
}

void YoutubeDL::write_debug(const std::string& message, bool only_once) {
    if (!param_bool("verbose", false)) return;
    std::string msg = "[debug] " + message;
    if (sinks_.logger_debug) {
        sinks_.logger_debug(msg);
        return;
    }
    to_stderr(msg, only_once);
}

void YoutubeDL::report_warning(const std::string& message, bool only_once) {
    if (sinks_.logger_warning) {
        sinks_.logger_warning(message);
        return;
    }
    if (param_bool("no_warnings", false)) {
        if (param_bool("verbose", false)) to_stderr("[debug] WARNING: " + message, only_once);
        return;
    }
    std::string head = allow_colors_error_ ? format_text("WARNING:", "yellow") : "WARNING:";
    to_stderr(head + " " + message, only_once);
}

void YoutubeDL::report_error(const std::string& message, bool is_error) {
    trouble(std::string((allow_colors_error_ ? format_text("ERROR:", "red") : "ERROR:") + " " +
                        message),
            std::nullopt, is_error);
}

void YoutubeDL::deprecation_warning(const std::string& message) {
    if (printed_messages_.count("deprecation:" + message)) return;
    printed_messages_.insert("deprecation:" + message);
    report_error(message + bug_reports_message(), false);
}

void YoutubeDL::deprecated_feature(const std::string& message) {
    if (sinks_.logger_warning) sinks_.logger_warning("Deprecated Feature: " + message);
    std::string head = allow_colors_error_ ? format_text("Deprecated Feature:", "red")
                                           : "Deprecated Feature:";
    to_stderr(head + " " + message, true);
}

void YoutubeDL::trouble(const std::optional<std::string>& message,
                        const std::optional<std::string>& tb, bool is_error) {
    if (message) to_stderr(*message);
    if (param_bool("verbose", false) && tb && !tb->empty()) to_stderr(*tb);
    if (!is_error) return;
    if (!param_bool("ignoreerrors", false)) {
        throw DownloadError(message.value_or(""));
    }
    download_retcode_ = 1;
}

void YoutubeDL::report_file_already_downloaded(const std::string& file_name) {
    to_screen("[download] " + file_name + " has already been downloaded");
}

void YoutubeDL::report_file_delete(const std::string& file_name) {
    to_screen("Deleting existing file " + file_name);
}

void YoutubeDL::raise_no_formats(const Value& info, bool forced,
                                 const std::optional<std::string>& msg) {
    bool has_drm = false;
    if (const Value* v = info.find("_has_drm")) has_drm = v->truthy();
    bool ignored = param_bool("ignore_no_formats_error", false);
    bool expected = msg.has_value();
    std::string m = msg.value_or(has_drm ? "This video is DRM protected"
                                         : "No video formats found!");
    if (forced || !ignored) {
        std::optional<std::string> video_id;
        if (const Value* v = info.find("id"); v && v->is_string()) video_id = v->as_string();
        std::string ie;
        if (const Value* v = info.find("extractor"); v && v->is_string()) ie = v->as_string();
        throw ExtractorError(m, has_drm || ignored || expected, "", video_id, ie);
    }
    report_warning(m);
}

void YoutubeDL::add_progress_hook(ProgressHook ph) { progress_hooks_.push_back(std::move(ph)); }
void YoutubeDL::add_post_hook(VoidHook ph) { post_hooks_.push_back(std::move(ph)); }
void YoutubeDL::add_close_hook(VoidHook ch) { close_hooks_.push_back(std::move(ch)); }
void YoutubeDL::add_postprocessor_hook(VoidHook ph) { postprocessor_hooks_.push_back(std::move(ph)); }

void YoutubeDL::save_cookies() {
    if (params.find("cookiefile") && sinks_.save_cookies) sinks_.save_cookies();
}

void YoutubeDL::close() {
    save_cookies();
    for (auto& ch : close_hooks_) ch();
}

// ---- outtmpl ----

std::unordered_map<std::string, std::string> YoutubeDL::default_outtmpl() {
    return {{"default", "%(title)s [%(id)s].%(ext)s"},
            {"chapter", "%(title)s - %(section_number)03d %(section_title)s [%(id)s].%(ext)s"}};
}

std::unordered_map<std::string, std::string> YoutubeDL::outtmpl_types() {
    return {{"chapter", ""},
            {"subtitle", ""},
            {"thumbnail", ""},
            {"description", "description"},
            {"annotation", "annotations.xml"},
            {"infojson", "info.json"},
            {"link", ""},
            {"pl_video", ""},
            {"pl_thumbnail", ""},
            {"pl_description", "description"},
            {"pl_infojson", "info.json"}};
}

std::string YoutubeDL::escape_outtmpl(const std::string& outtmpl) {
    std::string result;
    size_t i = 0;
    while (i < outtmpl.size()) {
        if (outtmpl[i] != '%' || (i > 0 && outtmpl[i - 1] == '%')) {
            result += outtmpl[i];
            ++i;
            continue;
        }
        auto m = match_spec(outtmpl, i, true);
        if (!m) {
            result += outtmpl[i];
            ++i;
            continue;
        }
        std::string whole = outtmpl.substr(m->start, m->end - m->start);
        result += (m->has_key ? "" : "%") + whole;
        i = m->end;
    }
    return result;
}

std::string YoutubeDL::outtmpl_expandpath(const std::string& outtmpl) {
    static const char letters[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<size_t> dist(0, sizeof(letters) - 2);
    std::string sep;
    for (int k = 0; k < 32; ++k) sep += letters[dist(gen)];
    std::string s = replace_all(outtmpl, "%%", "%" + sep + "%");
    s = replace_all(s, "$$", "$" + sep + "$");
    s = expand_path(s);
    return replace_all(s, sep, "");
}

std::optional<std::string> YoutubeDL::validate_outtmpl(const std::string& outtmpl) {
    // Rewrite [ljhqBUDS] conversions to 's' (Python's re.sub step).
    std::string rewritten;
    size_t i = 0;
    std::string expanded = outtmpl_expandpath(outtmpl);
    while (i < expanded.size()) {
        if (expanded[i] != '%' || (i > 0 && expanded[i - 1] == '%')) {
            rewritten += expanded[i];
            ++i;
            continue;
        }
        auto m = match_spec(expanded, i, false);
        if (!m || !m->has_conv) {
            rewritten += expanded[i];
            ++i;
            continue;
        }
        rewritten += expanded.substr(m->start, m->conv_pos - m->start) + "s";
        i = m->end;
    }
    std::string escaped = escape_outtmpl(rewritten);
    return percent_format_check(escaped);
}

void YoutubeDL::parse_outtmpl_impl() {
    auto sanitize = [this](const std::string& x) {
        if (!param_bool("restrictfilenames", false)) return x;
        return replace_all(replace_all(x, " - ", " "), " ", "-");
    };
    Value* outtmpl = params.find("outtmpl");
    if (!outtmpl) {
        params.set("outtmpl", Value::object({}));
        outtmpl = params.find("outtmpl");
    }
    if (!outtmpl->is_object()) {
        Value wrapped = Value::object({{"default", *outtmpl}});
        params.set("outtmpl", wrapped);
        outtmpl = params.find("outtmpl");
    }
    for (const auto& [k, v] : default_outtmpl()) {
        if (!outtmpl->find(k)) outtmpl->set(k, Value(sanitize(v)));
    }
}

void YoutubeDL::parse_outtmpl() {
    deprecation_warning(
        "\"YoutubeDL.parse_outtmpl\" is deprecated and may be removed in a future version");
    parse_outtmpl_impl();
}

std::string YoutubeDL::get_output_path(const std::string& dir_type,
                                       const std::string& filename) const {
    std::string home, sub;
    if (const Value* paths = params.find("paths"); paths && paths->is_object()) {
        if (const Value* h = paths->find("home"); h && h->is_string()) home = strip_str(h->as_string());
        if (!dir_type.empty()) {
            if (const Value* d = paths->find(dir_type); d && d->is_string())
                sub = strip_str(d->as_string());
        }
    }
    std::string path = expand_path(home);
    if (!sub.empty()) path = path.empty() ? expand_path(sub) : path + "/" + expand_path(sub);
    if (!filename.empty()) path = path.empty() ? filename : path + "/" + filename;
    bool force = param_bool("windowsfilenames", false);
    return sanitize_path(path, force);
}

// ---- part 2: outtmpl template engine ----

namespace {

// Python \w on str: [A-Za-z0-9_] plus non-ASCII letters; UTF-8 continuation
// bytes are treated as word chars (close enough for template keys).
bool is_word_byte(unsigned char c) { return std::isalnum(c) || c == '_' || c >= 0x80; }

uint32_t utf8_decode(const std::string& s, size_t i, size_t& len) {
    unsigned char c = (unsigned char)s[i];
    if (c < 0x80) { len = 1; return c; }
    if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) {
        len = 2;
        return ((c & 0x1F) << 6) | ((unsigned char)s[i + 1] & 0x3F);
    }
    if ((c & 0xF0) == 0xE0 && i + 2 < s.size()) {
        len = 3;
        return ((c & 0x0F) << 12) | (((unsigned char)s[i + 1] & 0x3F) << 6) |
               ((unsigned char)s[i + 2] & 0x3F);
    }
    if ((c & 0xF8) == 0xF0 && i + 3 < s.size()) {
        len = 4;
        return ((c & 0x07) << 18) | (((unsigned char)s[i + 1] & 0x3F) << 12) |
               (((unsigned char)s[i + 2] & 0x3F) << 6) | ((unsigned char)s[i + 3] & 0x3F);
    }
    len = 1;
    return c;
}

std::string utf8_encode(uint32_t cp) {
    std::string out;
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
    return out;
}

size_t utf8_len(const std::string& s) {
    size_t n = 0, i = 0;
    while (i < s.size()) {
        size_t len = 0;
        (void)utf8_decode(s, i, len);
        i += len;
        ++n;
    }
    return n;
}

std::string utf8_first_char(const std::string& s) {
    if (s.empty()) return s;
    size_t len = 0;
    (void)utf8_decode(s, 0, len);
    return s.substr(0, len);
}

// Truncate to at most n code points.
std::string utf8_truncate(const std::string& s, size_t n) {
    size_t i = 0, count = 0;
    while (i < s.size() && count < n) {
        size_t len = 0;
        (void)utf8_decode(s, i, len);
        i += len;
        ++count;
    }
    return s.substr(0, i);
}

// Python repr(float): shortest round-trip, integral floats print with
// '.0', exponent form from 1e16 (repr(1e15) == '1000000000000000.0').
std::string py_repr_double(double d) {
    if (std::isnan(d)) return "nan";
    if (std::isinf(d)) return d > 0 ? "inf" : "-inf";
    if (d == std::trunc(d) && std::fabs(d) < 1e16) {
        char buf[32];
        std::snprintf(buf, sizeof buf, "%lld.0", (long long)d);
        return buf;
    }
    char buf[64];
    auto res = std::to_chars(buf, buf + sizeof buf, d);
    return std::string(buf, res.ptr);
}

std::string py_int_str(double d) {
    if (d == std::trunc(d) && std::fabs(d) < 9e15) {
        char buf[32];
        std::snprintf(buf, sizeof buf, "%lld", (long long)d);
        return buf;
    }
    return py_repr_double(d);
}

// Python str() of a number: int form when integral, repr(float) otherwise.
std::string py_num_str(const Value& v) {
    double d = v.as_number();
    if (d == std::trunc(d) && std::fabs(d) < 9e15) return py_int_str(d);
    return py_repr_double(d);
}

std::string py_repr_str(const std::string& s, bool ascii_only = false);

std::string py_repr(const Value& v);
std::string py_ascii_repr(const Value& v);

std::string py_str(const Value& v) {
    switch (v.type()) {
        case Value::Type::String: return v.as_string();
        case Value::Type::Number: return py_num_str(v);
        case Value::Type::Bool: return v.as_bool() ? "True" : "False";
        case Value::Type::Null: return "None";
        default: return py_repr(v);  // str(list/dict) == repr(list/dict)
    }
}

std::string py_repr_str(const std::string& s, bool ascii_only) {
    bool use_double = s.find('\'') != std::string::npos && s.find('"') == std::string::npos;
    char quote = use_double ? '"' : '\'';
    std::string out;
    out += quote;
    size_t i = 0;
    while (i < s.size()) {
        size_t len = 0;
        uint32_t cp = utf8_decode(s, i, len);
        if (cp == '\\') out += "\\\\";
        else if (cp == (uint32_t)quote) { out += '\\'; out += quote; }
        else if (cp == '\n') out += "\\n";
        else if (cp == '\r') out += "\\r";
        else if (cp == '\t') out += "\\t";
        else if (ascii_only && cp >= 0x80) {
            char buf[16];
            if (cp < 0x100) std::snprintf(buf, sizeof buf, "\\x%02x", cp);
            else if (cp < 0x10000) std::snprintf(buf, sizeof buf, "\\u%04x", cp);
            else std::snprintf(buf, sizeof buf, "\\U%08x", cp);
            out += buf;
        } else if (cp < 0x20 || cp == 0x7F) {
            char buf[8];
            std::snprintf(buf, sizeof buf, "\\x%02x", cp);
            out += buf;
        } else {
            out += s.substr(i, len);
        }
        i += len;
    }
    out += quote;
    return out;
}

std::string py_repr(const Value& v) {
    switch (v.type()) {
        case Value::Type::String: return py_repr_str(v.as_string());
        case Value::Type::Number: return py_num_str(v);
        case Value::Type::Bool: return v.as_bool() ? "True" : "False";
        case Value::Type::Null: return "None";
        case Value::Type::Array: {
            std::string out = "[";
            bool first = true;
            for (const auto& el : v.as_array()) {
                if (!first) out += ", ";
                first = false;
                out += py_repr(el);
            }
            return out + "]";
        }
        case Value::Type::Object: {
            std::string out = "{";
            bool first = true;
            for (const auto& [k, val] : v.as_object()) {
                if (!first) out += ", ";
                first = false;
                out += py_repr_str(k) + ": " + py_repr(val);
            }
            return out + "}";
        }
    }
    return "None";
}

std::string py_ascii_repr(const Value& v) {
    if (v.is_string()) return py_repr_str(v.as_string(), true);
    if (v.is_array()) {
        std::string out = "[";
        bool first = true;
        for (const auto& el : v.as_array()) {
            if (!first) out += ", ";
            first = false;
            out += py_ascii_repr(el);
        }
        return out + "]";
    }
    if (v.is_object()) {
        std::string out = "{";
        bool first = true;
        for (const auto& [k, val] : v.as_object()) {
            if (!first) out += ", ";
            first = false;
            out += py_repr_str(k, true) + ": " + py_ascii_repr(val);
        }
        return out + "}";
    }
    return py_repr(v);
}

std::string py_type_name(const Value& v) {
    switch (v.type()) {
        case Value::Type::String: return "str";
        case Value::Type::Number: return v.as_number() == std::trunc(v.as_number()) ? "int" : "float";
        case Value::Type::Bool: return "bool";
        case Value::Type::Array: return "list";
        case Value::Type::Object: return "dict";
        case Value::Type::Null: return "NoneType";
    }
    return "NoneType";
}

// Python json.dumps: compact separators are (', ', ': '); indent mode
// uses ',\n' + spaces and ': '.  ensure_ascii escapes non-ASCII.
std::string json_escape_py(const std::string& s, bool ensure_ascii) {
    std::string out = "\"";
    size_t i = 0;
    while (i < s.size()) {
        size_t len = 0;
        uint32_t cp = utf8_decode(s, i, len);
        char buf[16];
        switch (cp) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            default:
                if (cp < 0x20) {
                    std::snprintf(buf, sizeof buf, "\\u%04x", cp);
                    out += buf;
                } else if (ensure_ascii && cp >= 0x80) {
                    if (cp < 0x10000) {
                        std::snprintf(buf, sizeof buf, "\\u%04x", cp);
                        out += buf;
                    } else {
                        uint32_t v = cp - 0x10000;
                        std::snprintf(buf, sizeof buf, "\\u%04x\\u%04x", 0xD800 + (v >> 10),
                                      0xDC00 + (v & 0x3FF));
                        out += buf;
                    }
                } else {
                    out += s.substr(i, len);
                }
        }
        i += len;
    }
    return out + "\"";
}

std::string json_dumps_py(const Value& v, int indent, bool ensure_ascii, int level = 0) {
    switch (v.type()) {
        case Value::Type::String: return json_escape_py(v.as_string(), ensure_ascii);
        case Value::Type::Number: {
            double d = v.as_number();
            if (std::isnan(d)) return "NaN";
            if (std::isinf(d)) return d > 0 ? "Infinity" : "-Infinity";
            return py_num_str(v);
        }
        case Value::Type::Bool: return v.as_bool() ? "true" : "false";
        case Value::Type::Null: return "null";
        case Value::Type::Array: {
            if (v.as_array().empty()) return "[]";
            std::string pad((size_t)(indent * (level + 1)), ' ');
            std::string close_pad((size_t)(indent * level), ' ');
            std::string out = indent ? "[\n" : "[";
            bool first = true;
            for (const auto& el : v.as_array()) {
                if (!first) out += indent ? ",\n" : ", ";
                first = false;
                if (indent) out += pad;
                out += json_dumps_py(el, indent, ensure_ascii, level + 1);
            }
            if (indent) out += "\n" + close_pad;
            return out + "]";
        }
        case Value::Type::Object: {
            if (v.as_object().empty()) return "{}";
            std::string pad((size_t)(indent * (level + 1)), ' ');
            std::string close_pad((size_t)(indent * level), ' ');
            std::string out = indent ? "{\n" : "{";
            bool first = true;
            for (const auto& [k, val] : v.as_object()) {
                if (!first) out += indent ? ",\n" : ", ";
                first = false;
                if (indent) out += pad;
                out += json_escape_py(k, ensure_ascii);
                out += ": ";
                out += json_dumps_py(val, indent, ensure_ascii, level + 1);
            }
            if (indent) out += "\n" + close_pad;
            return out + "}";
        }
    }
    return "null";
}

// unicodedata.normalize, approximated: no decomposition/recomposition,
// only the NFKC compatibility mapping for fullwidth ASCII and U+3000
// (the part sanitize_filename's minimal NFKC also covers).  NFC/NFD
// without K are the identity here.
std::string normalize_unicode_approx(const std::string& s, const std::string& form) {
    if (form.find('K') == std::string::npos) return s;
    std::string out;
    size_t i = 0;
    while (i < s.size()) {
        size_t len = 0;
        uint32_t cp = utf8_decode(s, i, len);
        if (cp >= 0xFF01 && cp <= 0xFF5E) out += (char)(cp - 0xFEE0);
        else if (cp == 0x3000) out += ' ';
        else out += s.substr(i, len);
        i += len;
    }
    return out;
}

// strftime_or_none(value, fmt): numbers are unix timestamps, strings are
// YYYYMMDD.  Handles %s (epoch seconds) like Python's re.sub does.
std::optional<std::string> strftime_value(const Value& v, const std::string& fmt_in) {
    long long epoch = 0;
    if (v.is_number()) {
        epoch = (long long)v.as_number();
    } else if (v.is_string()) {
        const std::string& s = v.as_string();
        if (s.size() != 8) return std::nullopt;
        for (char c : s)
            if (c < '0' || c > '9') return std::nullopt;
        try {
            epoch = datetime_from_str(s, "auto", "%Y%m%d").to_unix();
        } catch (...) {
            return std::nullopt;
        }
    } else {
        return std::nullopt;
    }
    std::string fmt;
    for (size_t i = 0; i < fmt_in.size();) {
        if (fmt_in[i] != '%') {
            fmt += fmt_in[i++];
            continue;
        }
        size_t j = i;
        while (j < fmt_in.size() && fmt_in[j] == '%') ++j;
        size_t run = j - i;
        if (j < fmt_in.size() && fmt_in[j] == 's' && (run % 2 == 1)) {
            for (size_t k = 0; k < (run - 1) / 2; ++k) fmt += "%%";
            fmt += std::to_string(epoch);
            i = j + 1;
        } else {
            fmt += fmt_in.substr(i, run);
            i = j;
        }
    }
    return strftime_dt(DateTime::from_unix(epoch), fmt);
}

// ---- %-formatting (Python's % operator with a mapping) ----

struct FmtSpec {
    std::string flags;
    bool has_width = false;
    long long width = 0;
    bool has_prec = false;
    long long prec = 0;
    char conv = 0;
};

// Parse flags / width / .precision / length modifier / conversion at pos.
// nullopt: string ends mid-spec ("incomplete format").  Throws
// invalid_argument on an unsupported conversion character.
std::optional<FmtSpec> parse_fmt_spec(const std::string& s, size_t pos, size_t& end) {
    FmtSpec sp;
    size_t i = pos;
    while (i < s.size() && (s[i] == '#' || s[i] == '0' || s[i] == '-' || s[i] == '+' || s[i] == ' '))
        sp.flags += s[i++];
    if (i < s.size() && s[i] == '*')
        throw std::invalid_argument("unsupported format character '*'");
    while (i < s.size() && std::isdigit((unsigned char)s[i])) {
        sp.has_width = true;
        sp.width = sp.width * 10 + (s[i] - '0');
        ++i;
    }
    if (i < s.size() && s[i] == '.') {
        ++i;
        if (i < s.size() && s[i] == '*')
            throw std::invalid_argument("unsupported format character '*'");
        sp.has_prec = true;
        sp.prec = 0;
        while (i < s.size() && std::isdigit((unsigned char)s[i])) {
            sp.prec = sp.prec * 10 + (s[i] - '0');
            ++i;
        }
    }
    if (i < s.size() && (s[i] == 'h' || s[i] == 'l' || s[i] == 'L')) ++i;
    if (i >= s.size()) return std::nullopt;
    char c = s[i];
    if (std::string("diouxXeEfFgGcrsa%").find(c) == std::string::npos) {
        char buf[64];
        std::snprintf(buf, sizeof buf, "unsupported format character '%c' (0x%02x) at index %zu", c,
                      (unsigned char)c, i);
        throw std::invalid_argument(buf);
    }
    sp.conv = c;
    end = i + 1;
    return sp;
}

std::string pad_string_value(std::string s, const FmtSpec& sp) {
    if (sp.has_prec) s = utf8_truncate(s, (size_t)sp.prec);
    long long len = (long long)utf8_len(s);
    if (sp.has_width && len < sp.width) {
        // Python ignores the '0' flag for %s/%r/%a/%c (space padding).
        bool left = sp.flags.find('-') != std::string::npos;
        if (left) return s + std::string((size_t)(sp.width - len), ' ');
        return std::string((size_t)(sp.width - len), ' ') + s;
    }
    return s;
}

std::string apply_fmt_spec(const FmtSpec& sp, const Value& v) {
    char conv = sp.conv;
    if (conv == 's' || conv == 'r' || conv == 'a') {
        std::string s = conv == 's' ? py_str(v) : conv == 'r' ? py_repr(v) : py_ascii_repr(v);
        return pad_string_value(std::move(s), sp);
    }
    if (conv == 'c') {
        std::string s;
        if (v.is_number() || v.is_bool()) {
            long long cp = v.is_bool() ? (v.as_bool() ? 1 : 0) : (long long)v.as_number();
            if (cp < 0 || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
                throw std::invalid_argument("%c arg not in range(0x110000)");
            s = utf8_encode((uint32_t)cp);
        } else if (v.is_string()) {
            if (utf8_len(v.as_string()) != 1)
                throw PercentTypeError("%c requires int or char");
            s = v.as_string();
        } else {
            throw PercentTypeError("%c requires int or char");
        }
        return pad_string_value(std::move(s), sp);
    }
    if (conv == 'd' || conv == 'i') {
        if (!v.is_number() && !v.is_bool())
            throw PercentTypeError(std::string("%") + conv + " format: a number is required, not " +
                                   py_type_name(v));
        double d = v.is_bool() ? (v.as_bool() ? 1.0 : 0.0) : v.as_number();
        if (!std::isfinite(d)) throw PercentTypeError("integer argument expected, got float");
        long long n = (long long)d;
        std::string fmt = "%" + sp.flags;
        if (sp.has_width) fmt += std::to_string(sp.width);
        if (sp.has_prec) fmt += "." + std::to_string(sp.prec);
        fmt += "lld";
        char buf[128];
        std::snprintf(buf, sizeof buf, fmt.c_str(), n);
        return buf;
    }
    if (conv == 'o' || conv == 'x' || conv == 'X' || conv == 'u') {
        // In the prepare_outtmpl pipeline every number reaching here was
        // float()ed, so Python raises TypeError too; Value cannot tell
        // int from float, so numbers always raise here (bools are ints).
        if (v.is_bool()) {
            unsigned long long n = v.as_bool() ? 1 : 0;
            std::string fmt = "%" + sp.flags;
            if (sp.has_width) fmt += std::to_string(sp.width);
            if (sp.has_prec) fmt += "." + std::to_string(sp.prec);
            fmt += conv == 'o' ? "llo" : conv == 'u' ? "llu" : conv == 'x' ? "llx" : "llX";
            char buf[128];
            std::snprintf(buf, sizeof buf, fmt.c_str(), n);
            return buf;
        }
        throw PercentTypeError(std::string("%") + conv +
                               " format: an integer is required, not " +
                               (v.is_number() ? std::string("float") : py_type_name(v)));
    }
    if (conv == 'e' || conv == 'E' || conv == 'f' || conv == 'F' || conv == 'g' || conv == 'G') {
        if (!v.is_number() && !v.is_bool())
            throw PercentTypeError("must be real number, not " + py_type_name(v));
        double d = v.is_bool() ? (v.as_bool() ? 1.0 : 0.0) : v.as_number();
        std::string fmt = "%" + sp.flags;
        if (sp.has_width) fmt += std::to_string(sp.width);
        if (sp.has_prec) fmt += "." + std::to_string(sp.prec);
        fmt += conv;
        char buf[128];
        std::snprintf(buf, sizeof buf, fmt.c_str(), d);
        return buf;
    }
    throw std::invalid_argument(std::string("unsupported format character '") + conv + "'");
}

// string.Formatter subset for the &replacement in outtmpl: {0}, {0:spec},
// {0!r}/{0!s}/{0!a}, {{/}}.  Field names must be all digits (any digit
// field means args[0], like _ReplacementFormatter.get_field).
std::string format_spec_mini(const std::string& spec, const Value& v);

std::string format_spec_mini(const std::string& spec, const Value& v) {
    if (spec.empty()) return py_str(v);
    size_t i = 0;
    std::string fill = " ";
    char align = 0;  // '<' '>' '=' '^'
    if (i + 1 < spec.size() &&
        (spec[i + 1] == '<' || spec[i + 1] == '>' || spec[i + 1] == '=' || spec[i + 1] == '^')) {
        fill = spec.substr(i, 1);
        align = spec[i + 1];
        i += 2;
    } else if (i < spec.size() &&
               (spec[i] == '<' || spec[i] == '>' || spec[i] == '=' || spec[i] == '^')) {
        align = spec[i++];
    }
    char sign = 0;
    if (i < spec.size() && (spec[i] == '+' || spec[i] == '-' || spec[i] == ' ')) sign = spec[i++];
    bool alt = false;
    if (i < spec.size() && spec[i] == '#') {
        alt = true;
        ++i;
    }
    bool zero = false;
    if (i < spec.size() && spec[i] == '0') {
        zero = true;
        ++i;
    }
    long long width = -1;
    if (i < spec.size() && std::isdigit((unsigned char)spec[i])) {
        width = 0;
        while (i < spec.size() && std::isdigit((unsigned char)spec[i])) width = width * 10 + (spec[i++] - '0');
    }
    bool comma = false;
    if (i < spec.size() && spec[i] == ',') {
        comma = true;
        ++i;
    }
    bool has_prec = false;
    long long prec = 0;
    if (i < spec.size() && spec[i] == '.') {
        ++i;
        has_prec = true;
        while (i < spec.size() && std::isdigit((unsigned char)spec[i])) prec = prec * 10 + (spec[i++] - '0');
    }
    char type = 0;
    if (i < spec.size()) type = spec[i++];
    if (i != spec.size())
        throw std::invalid_argument("Invalid format specifier '" + spec + "'");

    bool is_num = v.is_number() || v.is_bool();
    bool is_str = v.is_string();
    if (zero && !align) {
        fill = "0";
        align = is_num ? '=' : '>';
    }
    if (align == '=' && !is_num)
        throw std::invalid_argument("'=' alignment not allowed in string format specifier");

    auto pad = [&](std::string body, const std::string& sign_str) {
        long long len = (long long)utf8_len(body) + (long long)utf8_len(sign_str);
        if (width < 0 || len >= width) return sign_str + body;
        long long pad_n = width - len;
        if (align == '<') return sign_str + body + std::string((size_t)pad_n, fill[0]);
        if (align == '^') {
            long long left = pad_n / 2, right = pad_n - left;
            return std::string((size_t)left, fill[0]) + sign_str + body +
                   std::string((size_t)right, fill[0]);
        }
        if (align == '=') return sign_str + std::string((size_t)pad_n, fill[0]) + body;
        return std::string((size_t)pad_n, fill[0]) + sign_str + body;  // '>' default
    };

    if (is_str) {
        if (type != 0 && type != 's')
            throw std::invalid_argument(std::string("Unknown format code '") + type +
                                        "' for object of type 'str'");
        std::string body = v.as_string();
        if (has_prec) body = utf8_truncate(body, (size_t)prec);
        return pad(body, "");
    }
    if (!is_num) {
        // Only str/number formatting is supported for other types.
        if (type != 0 && type != 's')
            throw std::invalid_argument(std::string("Unknown format code '") + type +
                                        "' for object of type '" + py_type_name(v) + "'");
        return pad(py_str(v), "");
    }
    double d = v.is_bool() ? (v.as_bool() ? 1.0 : 0.0) : v.as_number();
    if (type == 0) {
        std::string s = py_str(v);
        if (!s.empty() && s[0] == '-') return pad(s.substr(1), "-");
        std::string sg;
        if (sign == '+') sg = "+";
        else if (sign == ' ') sg = " ";
        return pad(s, sg);
    }
    if (type == 's')
        throw std::invalid_argument("Unknown format code 's' for object of type 'int'");
    if (type == 'c') {
        long long cp = (long long)d;
        if (cp < 0 || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
            throw std::invalid_argument("%c arg not in range(0x110000)");
        return pad(utf8_encode((uint32_t)cp), "");
    }
    std::string sign_str;
    bool negative = std::signbit(d) && d != 0;
    if (negative) sign_str = "-";
    else if (sign == '+') sign_str = "+";
    else if (sign == ' ') sign_str = " ";
    double ad = std::fabs(d);

    auto grouped = [&](std::string digits) {
        if (!comma) return digits;
        size_t dot = digits.find('.');
        std::string intpart = dot == std::string::npos ? digits : digits.substr(0, dot);
        std::string frac = dot == std::string::npos ? "" : digits.substr(dot);
        std::string out;
        int count = 0;
        for (size_t k = intpart.size(); k-- > 0;) {
            out.insert(out.begin(), intpart[k]);
            if (++count == 3 && k > 0) {
                out.insert(out.begin(), ',');
                count = 0;
            }
        }
        return out + frac;
    };

    std::string body;
    char buf[128];
    if (type == 'd') {
        if (!std::isfinite(d)) throw PercentTypeError("integer argument expected, got float");
        std::snprintf(buf, sizeof buf, "%lld", (long long)ad);
        body = grouped(buf);
        if (has_prec) {
            long long len = (long long)body.size();
            if (len < prec) body = std::string((size_t)(prec - len), '0') + body;
        }
    } else if (type == 'b' || type == 'o' || type == 'x' || type == 'X') {
        if (!std::isfinite(d)) throw PercentTypeError("integer argument expected, got float");
        unsigned long long n = (unsigned long long)ad;
        int base = type == 'b' ? 2 : type == 'o' ? 8 : 16;
        const char* digits = type == 'X' ? "0123456789ABCDEF" : "0123456789abcdef";
        std::string s;
        if (n == 0) s = "0";
        while (n) {
            s.insert(s.begin(), digits[n % (unsigned)base]);
            n /= (unsigned)base;
        }
        if (has_prec && (long long)s.size() < prec) s = std::string((size_t)(prec - s.size()), '0') + s;
        if (alt) s = (type == 'b' ? "0b" : type == 'o' ? "0o" : type == 'x' ? "0x" : "0X") + s;
        body = grouped(s);
    } else if (type == 'e' || type == 'E' || type == 'f' || type == 'F' || type == 'g' || type == 'G' ||
               type == '%') {
        std::string fmt = "%";
        if (alt) fmt += "#";
        fmt += ".";
        fmt += std::to_string(has_prec ? prec : (type == '%' ? 6 : 6));
        fmt += (type == '%' ? 'f' : type);
        double val = type == '%' ? ad * 100 : ad;
        std::snprintf(buf, sizeof buf, fmt.c_str(), val);
        body = grouped(buf);
        if (type == '%') body += "%";
    } else if (type == 'n') {
        body = grouped(py_num_str(v));
    } else {
        throw std::invalid_argument(std::string("Unknown format code '") + type +
                                    "' for object of type '" + py_type_name(v) + "'");
    }
    return pad(body, sign_str);
}

std::string format_replacement(const std::string& repl, const Value& value) {
    std::string out;
    size_t i = 0;
    long long auto_arg_index = 0;  // string.Formatter auto-numbers '{}'
    while (i < repl.size()) {
        char c = repl[i];
        if (c == '{') {
            if (i + 1 < repl.size() && repl[i + 1] == '{') {
                out += '{';
                i += 2;
                continue;
            }
            size_t close = repl.find('}', i + 1);
            if (close == std::string::npos)
                throw std::invalid_argument("Single '{' encountered in format string");
            std::string inside = repl.substr(i + 1, close - (i + 1));
            std::string field = inside, conv, spec;
            size_t bang = inside.find('!');
            size_t colon = inside.find(':');
            if (bang != std::string::npos && (colon == std::string::npos || bang < colon)) {
                field = inside.substr(0, bang);
                if (colon != std::string::npos) {
                    conv = inside.substr(bang + 1, colon - bang - 1);
                    spec = inside.substr(colon + 1);
                } else {
                    conv = inside.substr(bang + 1);
                }
            } else if (colon != std::string::npos) {
                field = inside.substr(0, colon);
                spec = inside.substr(colon + 1);
            }
            if (field.empty()) field = std::to_string(auto_arg_index++);
            if (!std::all_of(field.begin(), field.end(),
                             [](unsigned char ch) { return std::isdigit(ch); }))
                throw std::invalid_argument("Unsupported field");
            Value v = value;
            if (conv == "r") v = Value(py_repr(value));
            else if (conv == "s") v = Value(py_str(value));
            else if (conv == "a") v = Value(py_ascii_repr(value));
            else if (!conv.empty())
                throw std::invalid_argument("Unknown conversion specification " + conv);
            out += format_spec_mini(spec, v);
            i = close + 1;
        } else if (c == '}') {
            if (i + 1 < repl.size() && repl[i + 1] == '}') {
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

// ---- internal outtmpl format: %(fields maths >strf ,alt &repl |default)X ----

struct InternalFmt {
    bool negate = false;
    std::string fields;
    std::vector<std::pair<char, std::string>> maths;  // (operator, item)
    std::optional<std::string> strf_format;
    std::optional<std::string> alternate;
    std::optional<std::string> replacement;
    std::optional<std::string> default_val;
    std::string remaining;  // from the alternate comma to the end ("" if none)
};

std::vector<size_t> field_ends(const std::string& s, size_t pos);
std::vector<size_t> inner_ends(const std::string& s, size_t pos);
std::optional<size_t> parse_brace_group(const std::string& s, size_t pos);

// Parse `{field(,field)*}` at pos ('{' ).  Returns the position after '}'.
std::optional<size_t> parse_brace_group(const std::string& s, size_t pos) {
    if (pos >= s.size() || s[pos] != '{') return std::nullopt;
    std::function<std::optional<size_t>(size_t)> parse_fields = [&](size_t p) -> std::optional<size_t> {
        for (size_t e : field_ends(s, p)) {
            if (e < s.size() && s[e] == ',') {
                auto rest = parse_fields(e + 1);
                if (rest) return rest;
            } else if (e < s.size() && s[e] == '}') {
                return e + 1;
            }
        }
        return std::nullopt;
    };
    return parse_fields(pos + 1);
}

// Possible ends of one FIELD_INNER (after the '.'): \w+, num, slice.
// Order matches the regex alternation (\w+ | num | num?(?::num?){1,2}).
std::vector<size_t> inner_ends(const std::string& s, size_t pos) {
    std::vector<size_t> ends;
    if (pos < s.size() && s[pos] == '{') {
        auto end = parse_brace_group(s, pos);
        if (end) ends.push_back(*end);
        return ends;
    }
    auto add = [&](size_t e) {
        if (std::find(ends.begin(), ends.end(), e) == ends.end()) ends.push_back(e);
    };
    size_t p = pos;
    while (p < s.size() && is_word_byte((unsigned char)s[p])) ++p;
    if (p > pos) add(p);  // \w+
    size_t q = pos;
    if (q < s.size() && s[q] == '-') ++q;
    size_t r = q;
    while (r < s.size() && std::isdigit((unsigned char)s[r])) ++r;
    if (r > q) add(r);  // num
    // slice: num?(?::num?){1,2} — greedy 2 groups first, then 1.
    size_t n0 = pos;
    if (n0 < s.size() && s[n0] == '-') ++n0;
    while (n0 < s.size() && std::isdigit((unsigned char)s[n0])) ++n0;
    std::vector<size_t> slice_ends;
    size_t cur = n0;
    for (int groups = 0; groups < 2 && cur < s.size() && s[cur] == ':'; ++groups) {
        ++cur;
        if (cur < s.size() && s[cur] == '-') ++cur;
        while (cur < s.size() && std::isdigit((unsigned char)s[cur])) ++cur;
        slice_ends.push_back(cur);
    }
    if (slice_ends.size() == 2) add(slice_ends[1]);
    if (slice_ends.size() >= 1) add(slice_ends[0]);
    return ends;
}

// Possible ends of a FIELD_RE match starting at pos, in regex
// backtracking order (longest first; \w+ before slice within a segment).
std::vector<size_t> field_ends(const std::string& s, size_t pos) {
    std::vector<size_t> out;
    size_t p = pos;
    while (p < s.size() && is_word_byte((unsigned char)s[p])) ++p;
    std::function<void(size_t)> collect = [&](size_t cur) {
        if (cur < s.size() && s[cur] == '.') {
            for (size_t e : inner_ends(s, cur + 1)) collect(e);
        }
        out.push_back(cur);
    };
    collect(p);
    return out;
}

// Parse the remaining part (,alternate &replacement |default) at pos;
// it must consume to the end of the key.
bool parse_remaining(const std::string& key, size_t pos, InternalFmt& out) {
    size_t p = pos;
    out.alternate.reset();
    out.replacement.reset();
    out.default_val.reset();
    out.remaining.clear();
    if (p < key.size() && key[p] == ',' && (p == 0 || key[p - 1] != '\\')) {
        size_t e = p + 1;
        while (e < key.size() && key[e] != '|' && key[e] != '&' && key[e] != ')') ++e;
        if (e == p + 1) return false;  // [^|&)]+ needs 1+ chars
        out.alternate = key.substr(p + 1, e - (p + 1));
        out.remaining = key.substr(p);
        p = e;
    }
    if (p < key.size() && key[p] == '&') {
        size_t e = key.find('|', p + 1);
        if (e == std::string::npos) e = key.size();
        out.replacement = key.substr(p + 1, e - (p + 1));
        p = e;
    }
    if (p < key.size() && key[p] == '|') {
        out.default_val = key.substr(p + 1);
        p = key.size();
    }
    return p == key.size();
}

std::optional<InternalFmt> complete_internal(
    const std::string& key, size_t pos, bool negate, const std::string& fields,
    std::vector<std::pair<char, std::string>> maths = {}) {
    size_t n = key.size();
    if (pos < n && (key[pos] == '+' || key[pos] == '-' || key[pos] == '*')) {
        char op = key[pos];
        for (size_t e : field_ends(key, pos + 1)) {
            std::string item = key.substr(pos + 1, e - (pos + 1));
            auto m2 = maths;
            m2.push_back({op, item});
            auto res = complete_internal(key, e, negate, fields, m2);
            if (res) return res;
        }
        // The * repetition may also stop here; fall through.
    }
    if (pos < n && key[pos] == '>') {
        for (size_t q = pos + 2; q <= n; ++q) {  // .+? lazy: shortest first
            InternalFmt out;
            out.negate = negate;
            out.fields = fields;
            out.maths = maths;
            out.strf_format = key.substr(pos + 1, q - (pos + 1));
            if (parse_remaining(key, q, out)) return out;
        }
    }
    InternalFmt out;
    out.negate = negate;
    out.fields = fields;
    out.maths = maths;
    if (parse_remaining(key, pos, out)) return out;
    return std::nullopt;
}

std::optional<InternalFmt> parse_internal(const std::string& key) {
    size_t start = 0;
    bool negate = false;
    if (start < key.size() && key[start] == '-') {
        negate = true;
        start = 1;
    }
    for (size_t fend : field_ends(key, start)) {
        auto res = complete_internal(key, fend, negate, key.substr(start, fend - start));
        if (res) return res;
    }
    return std::nullopt;
}

// _from_user_input: ':' -> Ellipsis, 'a:b' -> slice, int -> int, else str.
TravKey from_user_input(const std::string& field) {
    if (field == ":") return TravKey::ellipsis();
    if (field.find(':') != std::string::npos) {
        std::vector<std::string> parts;
        size_t s = 0;
        while (true) {
            size_t d = field.find(':', s);
            if (d == std::string::npos) {
                parts.push_back(field.substr(s));
                break;
            }
            parts.push_back(field.substr(s, d - s));
            s = d + 1;
        }
        if (parts.size() > 3)
            throw std::runtime_error("slice expected at most 3 arguments");
        auto conv = [](const std::string& p) -> std::optional<long long> {
            if (p.empty()) return std::nullopt;
            return int_or_none(Value(p));
        };
        std::optional<long long> start = conv(parts[0]);
        std::optional<long long> stop = parts.size() > 1 ? conv(parts[1]) : std::nullopt;
        long long step = 1;
        if (parts.size() > 2) {
            auto st = conv(parts[2]);
            if (st) step = *st;
        }
        return TravKey::slice_key(start, stop, step);
    }
    auto n = int_or_none(Value(field));
    if (n) return TravKey::int_key(*n);
    return TravKey::str_key(field);
}

// _traverse_infodict: split fields on '.' except inside {…}, build a
// TravPath and traverse with traverse_string=True.
Value traverse_infodict_fields(const Value& info_dict, const std::string& fields_str) {
    std::vector<std::string> pieces;
    {
        std::string cur;
        size_t i = 0;
        while (i < fields_str.size()) {
            if (fields_str[i] == '.' && i + 1 < fields_str.size() && fields_str[i + 1] == '{') {
                size_t close = fields_str.find('}', i + 2);
                if (close == std::string::npos || close == i + 2) {
                    cur += '.';
                    ++i;
                    continue;
                }
                pieces.push_back(cur);
                cur.clear();
                pieces.push_back(fields_str.substr(i + 1, close - i));
                i = close + 1;
                if (i < fields_str.size() && fields_str[i] == '.') ++i;
            } else if (fields_str[i] == '.') {
                pieces.push_back(cur);
                cur.clear();
                ++i;
            } else {
                cur += fields_str[i++];
            }
        }
        pieces.push_back(cur);
    }
    std::vector<std::string> flat;
    for (const auto& x : pieces) {
        if (!x.empty() && x[0] == '{') {
            flat.push_back(x);
        } else {
            size_t s = 0;
            while (true) {
                size_t d = x.find('.', s);
                if (d == std::string::npos) {
                    flat.push_back(x.substr(s));
                    break;
                }
                flat.push_back(x.substr(s, d - s));
                s = d + 1;
            }
        }
    }
    if (!flat.empty() && flat.front().empty()) flat.erase(flat.begin());
    if (!flat.empty() && flat.back().empty()) flat.pop_back();

    std::vector<TravKey> path;
    for (const auto& f : flat) {
        if (f.empty() || f[0] != '{') {
            path.push_back(from_user_input(f));
            continue;
        }
        if (f.back() != '}')
            throw std::logic_error("No closing brace for " + f + " in " + fields_str);
        std::string inner = f.substr(1, f.size() - 2);
        std::vector<std::pair<Value, std::vector<TravKey>>> entries;
        size_t s = 0;
        while (true) {
            size_t d = inner.find(',', s);
            std::string k = d == std::string::npos ? inner.substr(s) : inner.substr(s, d - s);
            std::vector<TravKey> sub;
            size_t t = 0;
            while (true) {
                size_t dot = k.find('.', t);
                if (dot == std::string::npos) {
                    sub.push_back(from_user_input(k.substr(t)));
                    break;
                }
                sub.push_back(from_user_input(k.substr(t, dot - t)));
                t = dot + 1;
            }
            entries.push_back({Value(k), sub});
            if (d == std::string::npos) break;
            s = d + 1;
        }
        path.push_back(TravKey::dict_key(std::move(entries)));
    }
    TraverseOptions opts;
    opts.traverse_string = true;
    return traverse_obj(info_dict, path, opts);
}

Value get_value_internal(const Value& info, const InternalFmt& m, bool sanitize_flag) {
    Value value = traverse_infodict_fields(info, m.fields);
    if (m.negate) {
        auto f = float_or_none(value);
        value = f ? Value(-*f) : Value();
    }
    if (!m.maths.empty()) {
        auto cur = float_or_none(value);
        if (!cur) {
            value = Value();
        } else {
            double v = *cur;
            bool ok = true;
            for (const auto& [op, item] : m.maths) {
                if (item.empty())
                    throw std::out_of_range("string index out of range");
                bool neg = item[0] == '-';
                std::string it = neg ? item.substr(1) : item;
                auto off = float_or_none(Value(it));
                if (!off) off = float_or_none(traverse_infodict_fields(info, it));
                if (!off) {
                    ok = false;
                    break;
                }
                double mult = neg ? -1 : 1;
                if (op == '+') v = v + mult * *off;
                else if (op == '-') v = v - mult * *off;
                else v = v * mult * *off;
            }
            value = ok ? Value(v) : Value();
        }
    }
    if (m.strf_format) {
        std::string fmt = replace_all(*m.strf_format, "\\,", ",");
        auto s = strftime_value(value, fmt);
        value = s ? Value(*s) : Value();
    }
    if (sanitize_flag && value.is_string() && value.as_string().empty()) value = Value();
    return value;
}

// One %(key)format spec of STR_FORMAT_RE_TMPL (external form, key [^)]*,
// conversion in diouxXeEfFgGcrsa + ljhqBUDS).
struct ExtSpec {
    size_t start = 0, end = 0;
    std::string prefix;  // the (?:%%)* pairs before the '%'
    bool has_key = false;
    std::string key;
    std::string format;      // full format incl. conversion char
    std::string conversion;  // flags group
    char conv = 0;
};

std::optional<ExtSpec> match_external_spec(const std::string& s, size_t pos) {
    size_t max_pairs = 0;
    while (pos + 2 * (max_pairs + 1) <= s.size() && s[pos + 2 * max_pairs] == '%' &&
           s[pos + 2 * max_pairs + 1] == '%')
        ++max_pairs;
    for (size_t pairs = max_pairs;; --pairs) {
        size_t pct = pos + 2 * pairs;
        if (pct >= s.size() || s[pct] != '%') {
            if (pairs == 0) break;
            continue;
        }
        size_t cur = pct + 1;
        ExtSpec m;
        m.start = pos;
        m.prefix = s.substr(pos, 2 * pairs);
        if (cur < s.size() && s[cur] == '(') {
            size_t close = s.find(')', cur + 1);
            if (close != std::string::npos) {
                m.has_key = true;
                m.key = s.substr(cur + 1, close - (cur + 1));
                cur = close + 1;
            }
        }
        size_t f = cur;
        std::string flags;
        while (f < s.size() && (s[f] == '#' || s[f] == '0' || s[f] == '-' || s[f] == '+' || s[f] == ' '))
            flags += s[f++];
        while (f < s.size() && std::isdigit((unsigned char)s[f])) ++f;
        if (f < s.size() && s[f] == '.') {
            size_t g = f + 1;
            while (g < s.size() && std::isdigit((unsigned char)s[g])) ++g;
            if (g > f + 1) f = g;
        }
        // Length modifier [hlL] is optional; backtrack it when the next
        // char is itself a conversion (e.g. %(x)l: 'l' is the conversion,
        // not a length modifier).
        bool had_len = false;
        if (f < s.size() && (s[f] == 'h' || s[f] == 'l' || s[f] == 'L')) {
            ++f;
            had_len = true;
        }
        if (!(f < s.size() &&
              std::string("diouxXeEfFgGcrsa" "ljhqBUDS").find(s[f]) != std::string::npos) &&
            had_len) {
            --f;
        }
        if (f < s.size() && std::string("diouxXeEfFgGcrsa" "ljhqBUDS").find(s[f]) != std::string::npos) {
            m.end = f + 1;
            m.conv = s[f];
            m.conversion = flags;
            m.format = s.substr(cur, f + 1 - cur);
            return m;
        }
        if (pairs == 0) break;
    }
    return std::nullopt;
}

bool is_int_like(const Value& v) {
    if (v.is_bool()) return true;
    return v.is_number() && v.as_number() == std::trunc(v.as_number());
}

}  // namespace

std::string YoutubeDL::percent_format(const std::string& tmpl, const Value& mapping) {
    std::string out;
    size_t i = 0;
    while (i < tmpl.size()) {
        if (tmpl[i] != '%') {
            out += tmpl[i++];
            continue;
        }
        if (i + 1 < tmpl.size() && tmpl[i + 1] == '%') {
            out += '%';
            i += 2;
            continue;
        }
        size_t cur = i + 1;
        std::optional<std::string> key;
        if (cur < tmpl.size() && tmpl[cur] == '(') {
            size_t close = tmpl.find(')', cur + 1);
            if (close == std::string::npos) throw std::invalid_argument("incomplete format key");
            key = tmpl.substr(cur + 1, close - (cur + 1));
            cur = close + 1;
        }
        size_t spec_end = 0;
        std::optional<FmtSpec> spec;
        const Value* v = nullptr;
        if (key) {
            // Python looks the mapping key up before validating the
            // format: KeyError beats ValueError here.
            v = mapping.find(*key);
            if (!v) throw std::out_of_range("KeyError: '" + *key + "'");
        }
        spec = parse_fmt_spec(tmpl, cur, spec_end);
        if (!spec) throw std::invalid_argument("incomplete format");
        if (!key) {
            // Bare spec with a mapping argument: %s/%r/%a format the
            // mapping itself, anything else is a TypeError in Python.
            if (spec->conv == 's' || spec->conv == 'r' || spec->conv == 'a') {
                out += apply_fmt_spec(*spec, mapping);
            } else {
                throw PercentTypeError(std::string("%") + spec->conv +
                                       " format: a number is required, not dict");
            }
            i = spec_end;
            continue;
        }
        out += apply_fmt_spec(*spec, *v);
        i = spec_end;
    }
    return out;
}

Value YoutubeDL::copy_infodict(const Value& info_dict) {
    Value copy = info_dict.shallow_copy();
    copy.erase("__postprocessors");
    copy.erase("__pending_error");
    return copy;
}

void YoutubeDL::sort_formats(Value& info_dict) {
    Value* formats = info_dict.find("formats");
    if (!formats || !formats->is_array()) return;
    std::vector<std::string> fields;
    const Value* fsf = info_dict.find("_format_sort_fields");
    if (fsf && fsf->is_array()) {
        for (const auto& f : fsf->as_array()) {
            if (f.is_string()) fields.push_back(f.as_string());
        }
    }
    FormatSorter sorter(params, fields,
                        FormatSorterHooks{[this](const std::string& m) { deprecated_feature(m); },
                                          [this](const std::string& m) { write_debug(m); }});
    sorter.sort_formats(*formats);
}

std::optional<std::string> YoutubeDL::format_resolution(
    const Value& format, const std::optional<std::string>& def) {
    const Value* vcodec = format.find("vcodec");
    const Value* acodec = format.find("acodec");
    if (vcodec && vcodec->is_string() && vcodec->as_string() == "none" &&
        !(acodec && acodec->is_string() && acodec->as_string() == "none"))
        return std::string("audio only");
    const Value* res = format.find("resolution");
    if (res && !res->is_null()) return py_str(*res);
    const Value* w = format.find("width");
    const Value* h = format.find("height");
    bool has_w = w && w->truthy();
    bool has_h = h && h->truthy();
    if (has_w && has_h) {
        char buf[64];
        std::snprintf(buf, sizeof buf, "%lldx%lld", (long long)w->as_number(), (long long)h->as_number());
        return std::string(buf);
    }
    if (has_h) return std::to_string((long long)h->as_number()) + "p";
    if (has_w) return std::to_string((long long)w->as_number()) + "x?";
    return def;
}

std::pair<std::string, Value> YoutubeDL::prepare_outtmpl(const std::string& outtmpl, Value info_dict,
                                                         const OuttmplOptions& opts) {
    // info_dict.setdefault('epoch', ...) mutates the caller's dict.
    if (!info_dict.contains("epoch"))
        info_dict.set("epoch", Value((long long)std::time(nullptr)));

    Value info = copy_infodict(info_dict);
    const Value* dur = info.find("duration");
    if (dur && !dur->is_null()) {
        auto d = float_or_none(*dur);
        info.set("duration_string", d ? Value(format_seconds(*d, opts.sanitize ? "-" : ":")) : Value());
    } else {
        info.set("duration_string", Value());
    }
    long long auto_start = 1;
    if (const Value* v = params.find("autonumber_start")) {
        auto n = int_or_none(*v);
        if (n) auto_start = *n;
    }
    info.set("autonumber", Value(auto_start - 1 + num_downloads_));
    info.set("video_autonumber", Value(num_videos_));
    const Value* res = info.find("resolution");
    if (!res || res->is_null()) {
        auto r = format_resolution(info, std::nullopt);
        info.set("resolution", r ? Value(*r) : Value());
    }

    auto compat_size = [&](const std::string& field) -> long long {
        if (field == "playlist_index" || field == "playlist_autonumber") {
            const Value* v = info.find(field == "playlist_index" ? "__last_playlist_index" : "n_entries");
            if (!v || !v->truthy()) return 1;
            return (long long)py_str(*v).size();
        }
        const Value* v = params.find("autonumber_size");
        if (!v || !v->truthy()) return 5;
        auto n = int_or_none(*v);
        return n ? *n : 5;
    };

    const Value* na_v = params.find("outtmpl_na_placeholder");
    std::string na = na_v ? py_str(*na_v) : "NA";

    bool sanitize_truthy = opts.sanitize || (bool)opts.sanitize_fn;
    if (opts.sanitize_fn)
        deprecation_warning("Passing a callable \"sanitize\" to YoutubeDL.prepare_outtmpl is deprecated");

    auto has_compat_opt = [&](const std::string& name) {
        const Value* compat = params.find("compat_opts");
        if (!compat || !compat->is_array()) return false;
        for (const auto& c : compat->as_array())
            if (c.is_string() && c.as_string() == name) return true;
        return false;
    };

    // filename_sanitizer(key, value, restricted)
    auto filename_sanitizer = [&](const std::string& key, const Value& value, bool restricted) {
        std::optional<bool> is_id;
        if (has_compat_opt("filename-sanitization")) {
            bool hit = false;
            size_t i = 0;
            while (i < key.size()) {
                // re.search(r'(^|[_.])id(\.|$)', key)
                size_t at = key.find("id", i);
                if (at == std::string::npos) break;
                bool before_ok = at == 0 || key[at - 1] == '_' || key[at - 1] == '.';
                bool after_ok = at + 2 >= key.size() || key[at + 2] == '.';
                if (before_ok && after_ok) {
                    hit = true;
                    break;
                }
                i = at + 1;
            }
            is_id = hit;
        }
        return sanitize_filename(py_str(value), restricted, is_id);
    };

    YdlSanitizeFn sanitize_fn_local;
    if (opts.sanitize_fn) {
        sanitize_fn_local = opts.sanitize_fn;
    } else if (!opts.sanitize) {
        // pass: sanitize stays falsy, never called
    } else if (!param_bool("restrictfilenames", false)) {
        const Value* wf = params.find("windowsfilenames");
        bool wf_false = wf && wf->is_bool() && !wf->as_bool();
        if (wf_false) {
            sanitize_fn_local = [](const std::string&, const Value& value) {
                std::string s = py_str(value);
                s = replace_all(s, "/", "\xE2\xA7\xB8");  // U+29F8
                s.erase(std::remove(s.begin(), s.end(), '\0'), s.end());
                return s;
            };
        } else {
            sanitize_fn_local = [&](const std::string& key, const Value& value) {
                return filename_sanitizer(key, value, param_bool("restrictfilenames", false));
            };
        }
    } else {
        sanitize_fn_local = [&](const std::string& key, const Value& value) {
            return filename_sanitizer(key, value, param_bool("restrictfilenames", false));
        };
    }

    Value tmpl_dict = Value::object({});
    static const std::string kUnsafeDefaultChars = "\"' \n\t;&|^$%*<>{}()[]`#\\";
    static const std::string kExecAdvisory =
        "See  https://github.com/yt-dlp/yt-dlp/security/advisories/GHSA-69qj-pvh9-c5wg  for details";

    auto create_key = [&](const ExtSpec& outer) -> std::string {
        if (!outer.has_key) return outtmpl.substr(outer.start, outer.end - outer.start);
        std::string key = outer.key;
        auto mobj = parse_internal(key);
        Value value;
        std::optional<std::string> replacement;
        std::string default_val = na;
        std::string last_field;
        if (mobj) {
            InternalFmt cur = *mobj;
            while (true) {
                if (cur.default_val) default_val = *cur.default_val;
                value = get_value_internal(info, cur, sanitize_truthy);
                last_field = cur.fields;
                replacement = cur.replacement;
                if (value.is_null() && cur.alternate) {
                    std::string next_key =
                        cur.remaining.size() > 1 ? cur.remaining.substr(1) : "";
                    auto nm = parse_internal(next_key);
                    if (!nm) break;
                    cur = *nm;
                    continue;
                }
                break;
            }
        }

        if (!value.is_null() && replacement) {
            try {
                value = Value(format_replacement(*replacement, value));
            } catch (const std::invalid_argument&) {
                value = Value();
                default_val = na;
            }
        }

        std::string fmt = outer.format;
        if (fmt == "s" &&
            (last_field == "playlist_index" || last_field == "playlist_autonumber" ||
             last_field == "autonumber") &&
            is_int_like(value)) {
            fmt = "0" + std::to_string(compat_size(last_field)) + "d";
        }

        if (opts.exec) {
            if (std::string("difq").find(fmt.back()) == std::string::npos) {
                throw UnsafeExecExpansionError(
                    "Unsafe conversion(s) in exec command: '" + outtmpl +
                    "'\nConversions such as %()s are too dangerous to be used in "
                    "--exec command templates; use %()q instead. " +
                    kExecAdvisory);
            }
            bool unsafe = false;
            for (char c : default_val)
                if (kUnsafeDefaultChars.find(c) != std::string::npos) {
                    unsafe = true;
                    break;
                }
            if (unsafe) {
                if (default_val == na) {
                    throw UnsafeExecExpansionError(
                        "Unsafe placeholder for exec command: '" + na +
                        "'\nThe --output-na-placeholder argument also applies to "
                        "--exec command templates. " +
                        kExecAdvisory);
                }
                throw UnsafeExecExpansionError(
                    "Unsafe default(s) in exec command: '" + outtmpl +
                    "'\nConversions are not applied to --exec command template defaults, "
                    "e.g. %(...|DEFAULT;)q. " +
                    kExecAdvisory);
            }
        }

        std::string flags = outer.conversion;
        std::string str_fmt = fmt.substr(0, fmt.size() - 1) + "s";
        if (value.is_null()) {
            value = Value(default_val);
            fmt = "s";
        } else if (fmt.back() == 'l') {
            std::string delim = flags.find('#') != std::string::npos ? "\n" : ", ";
            std::string joined;
            bool first = true;
            // Bind the variadic result: ranging over
            // variadic(value).as_array() would dangle (the temporary
            // Value is the sole shared_ptr owner of the array).
            Value items = variadic(value);
            for (const auto& el : items.as_array()) {
                if (!first) joined += delim;
                first = false;
                joined += py_str(el);
            }
            value = Value(joined);
            fmt = str_fmt;
        } else if (fmt.back() == 'j') {
            bool pretty = flags.find('#') != std::string::npos;
            bool ensure_ascii = flags.find('+') == std::string::npos;
            value = Value(json_dumps_py(value, pretty ? 4 : 0, ensure_ascii));
            fmt = str_fmt;
        } else if (fmt.back() == 'h') {
            value = Value(escape_html(py_str(value)));
            fmt = str_fmt;
        } else if (fmt.back() == 'q') {
            std::vector<std::string> args;
            if (flags.find('#') != std::string::npos) {
                Value items = variadic(value);  // bind: see the 'l' branch
                for (const auto& el : items.as_array()) args.push_back(py_str(el));
            } else {
                args.push_back(py_str(value));
            }
            value = Value(shell_quote(args));
            fmt = str_fmt;
        } else if (fmt.back() == 'B') {
            size_t e = 0;
            auto parsed = parse_fmt_spec(str_fmt, 0, e);
            std::string s = parsed ? apply_fmt_spec(*parsed, Value(py_str(value))) : py_str(value);
            value = Value(s);
            fmt = "s";
        } else if (fmt.back() == 'U') {
            if (!value.is_string())
                throw PercentTypeError("normalize() argument 2 must be str, not " +
                                       py_type_name(value));
            std::string form = std::string("NF") + (flags.find('+') != std::string::npos ? "K" : "") +
                               (flags.find('#') != std::string::npos ? "D" : "C");
            value = Value(normalize_unicode_approx(value.as_string(), form));
            fmt = str_fmt;
        } else if (fmt.back() == 'D') {
            std::string num_fmt = fmt.substr(0, fmt.size() - 1);
            num_fmt.erase(std::remove(num_fmt.begin(), num_fmt.end(), '#'), num_fmt.end());
            fmt = "s";
            std::string fstr = num_fmt.empty() ? "%d%s" : "%" + num_fmt + "f%s";
            double factor = flags.find('#') != std::string::npos ? 1024 : 1000;
            auto num = float_or_none(value);
            if (!num) {
                value = Value();
            } else {
                auto r = format_decimal_suffix(*num, fstr, factor);
                value = r ? Value(*r) : Value();
            }
        } else if (fmt.back() == 'S') {
            value = Value(filename_sanitizer(last_field, value, flags.find('#') != std::string::npos));
            fmt = str_fmt;
        } else if (fmt.back() == 'c') {
            if (value.truthy()) {
                value = Value(utf8_first_char(py_str(value)));
            } else {
                fmt = str_fmt;
            }
        } else if (std::string("rsa").find(fmt.back()) == std::string::npos) {
            auto f = float_or_none(value);
            if (!f) {
                value = Value(default_val);
                fmt = "s";
            } else {
                value = Value(*f);
            }
        }

        if (sanitize_truthy) {
            if (fmt.back() == 'r') {
                value = Value(py_repr(value));
                fmt = str_fmt;
            } else if (fmt.back() == 'a') {
                value = Value(py_ascii_repr(value));
                fmt = str_fmt;
            }
            if (std::string("csra").find(fmt.back()) != std::string::npos) {
                value = Value(sanitize_fn_local(last_field, value));
            }
        }

        std::string dict_key =
            replace_all(key, "%", std::string("%") + '\0') + '\0' + outer.format;
        tmpl_dict.set(dict_key, value);
        return outer.prefix + "%(" + dict_key + ")" + fmt;
    };

    std::string out;
    size_t i = 0;
    while (i < outtmpl.size()) {
        if (outtmpl[i] == '%' && (i == 0 || outtmpl[i - 1] != '%')) {
            auto m = match_external_spec(outtmpl, i);
            if (m) {
                out += create_key(*m);
                i = m->end;
                continue;
            }
        }
        out += outtmpl[i++];
    }
    return {out, tmpl_dict};
}

std::string YoutubeDL::evaluate_outtmpl(const std::string& outtmpl, Value info_dict,
                                        const OuttmplOptions& opts) {
    auto [tmpl, dict] = prepare_outtmpl(outtmpl, std::move(info_dict), opts);
    return percent_format(escape_outtmpl(tmpl), dict);
}

std::optional<std::string> YoutubeDL::prepare_filename_impl(
    const Value& info_dict, const std::optional<std::string>& outtmpl,
    const std::optional<std::string>& tmpl_type) {
    std::string tmpl;
    if (!outtmpl) {
        std::string type = tmpl_type.value_or("default");
        const Value* ot = params.find("outtmpl");
        if (ot && ot->is_object()) {
            const Value* v = ot->find(type);
            if (v && v->is_string()) {
                tmpl = v->as_string();
            } else {
                const Value* d = ot->find("default");
                tmpl = d && d->is_string() ? d->as_string() : default_outtmpl().at("default");
            }
        } else {
            tmpl = default_outtmpl().at("default");
        }
    } else {
        tmpl = *outtmpl;
    }
    try {
        std::string expanded = outtmpl_expandpath(tmpl);
        std::string filename = evaluate_outtmpl(expanded, info_dict, OuttmplOptions{true});
        if (filename.empty()) return std::nullopt;

        if (tmpl_type && (*tmpl_type == "" || *tmpl_type == "temp")) {
            const Value* fe = params.find("final_ext");
            const Value* ext = info_dict.find("ext");
            if (fe && fe->is_string() && ext && ext->is_string() && !fe->as_string().empty() &&
                !ext->as_string().empty() && fe->as_string() != ext->as_string()) {
                std::string suffix = "." + fe->as_string();
                if (filename.size() >= suffix.size() &&
                    filename.compare(filename.size() - suffix.size(), suffix.size(), suffix) == 0)
                    filename = replace_extension(filename, ext->as_string(), fe->as_string());
            }
        } else if (tmpl_type && !tmpl_type->empty()) {
            auto types = outtmpl_types();
            auto it = types.find(*tmpl_type);
            if (it != types.end() && !it->second.empty()) {
                const Value* ext = info_dict.find("ext");
                filename = replace_extension(
                    filename, it->second,
                    ext && ext->is_string() ? std::optional<std::string>(ext->as_string())
                                            : std::nullopt);
            }
        }

        const Value* trim_v = params.find("trim_file_name");
        if (trim_v && trim_v->is_number() && trim_v->as_number() != 0) {
            long long trim = (long long)trim_v->as_number();
            // filename.rsplit('.', 2) -> [no_ext, *ext]
            std::vector<std::string> parts;
            std::string rest = filename;
            for (int k = 0; k < 2; ++k) {
                size_t dot = rest.rfind('.');
                if (dot == std::string::npos) break;
                parts.push_back(rest.substr(dot + 1));
                rest = rest.substr(0, dot);
            }
            std::reverse(parts.begin(), parts.end());
            std::vector<std::optional<std::string>> vals;
            vals.push_back(rest.substr(0, (size_t)trim));
            for (const auto& p : parts) vals.push_back(p);
            filename = join_nonempty(vals, ".");
        }
        return filename;
    } catch (const std::invalid_argument& err) {
        report_error(std::string("Error in output template: ") + err.what() +
                     " (encoding: 'UTF-8')");
        return std::nullopt;
    }
}

std::string YoutubeDL::prepare_filename(const Value& info_dict, const std::string& dir_type,
                                        const std::optional<std::string>& outtmpl, bool warn) {
    if (outtmpl && !dir_type.empty())
        throw std::invalid_argument("outtmpl and dir_type are mutually exclusive");
    std::optional<std::string> tmpl_type = outtmpl ? std::nullopt : std::optional<std::string>(dir_type);
    auto filename = prepare_filename_impl(info_dict, outtmpl, tmpl_type);
    if (!filename || filename->empty()) {
        if (!tmpl_type || (*tmpl_type != "" && *tmpl_type != "temp")) return "";
        return "";
    }
    if (warn) {
        if (params.find("paths")) {
            if (*filename == "-") {
                report_warning("--paths is ignored when an outputting to stdout", true);
            } else if (!filename->empty() && (*filename)[0] == '/') {
                report_warning("--paths is ignored since an absolute path is given in output template",
                               true);
            }
        }
    }
    if (*filename == "-") return *filename;
    return get_output_path(tmpl_type.value_or(""), *filename);
}

}  // namespace ytdlp
