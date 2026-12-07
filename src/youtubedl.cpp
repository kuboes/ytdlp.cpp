#include "youtubedl.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <random>

#include "minicurses.hpp"
#include "utils_misc.hpp"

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
        if (f < s.size() && (s[f] == 'h' || s[f] == 'l' || s[f] == 'L')) ++f;
        if (escape_mode) {
            // Conversion "type" is the negative lookahead (?![%(\0]):
            // the next char must not be '%', '(' or NUL (end is fine).
            if (f >= s.size() || (s[f] != '%' && s[f] != '(' && s[f] != '\0')) {
                m.end = f;
                m.has_conv = false;
                return m;
            }
        } else {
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

}  // namespace ytdlp
