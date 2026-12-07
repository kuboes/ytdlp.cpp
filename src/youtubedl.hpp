// YoutubeDL core, part 1: port of the beginning of yt_dlp/YoutubeDL.py
// (reporting/output core + outtmpl pure helpers).  The download /
// extraction pipeline (extract_info, process_ie_result, format
// selection, prepare_outtmpl's template engine, ...) is NOT here yet.
//
// Notes vs Python:
//  - Output goes through injectable sinks (YdlSinks) instead of
//    sys.stdout/sys.stderr: tests capture strings, nothing is printed
//    to the real console unless the default sinks are used.
//  - Python's `logger` param (a Logger object with .debug/.warning/
//    .error) is modelled as three optional std::functions in YdlSinks.
//  - `trouble` has no access to sys.exception(): the caller passes the
//    traceback text explicitly (tb), if any.
//  - `deprecation_warning` dedupes per instance (Python dedupes
//    globally in CLI mode and uses the warnings module otherwise).
//  - `validate_outtmpl` returns the error message string instead of a
//    ValueError object (None in Python == nullopt here).
//  - `escape_outtmpl` / `validate_outtmpl` use a hand-written scanner:
//    std::regex has no lookbehind, which STR_FORMAT_RE_TMPL needs.
#pragma once

#include <functional>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "infodict.hpp"
#include "utils_errors.hpp"
#include "utils_misc.hpp"  // UnsafeExtensionError

namespace ytdlp {

// Output sinks for YoutubeDL (replaces sys.stdout/sys.stderr + the
// optional `logger` param).  Defaults write to std::cout/std::cerr.
struct YdlSinks {
    std::function<void(const std::string&)> out;
    std::function<void(const std::string&)> error;
    std::function<void(const std::string&)> screen;
    std::function<void(const std::string&)> logger_debug;
    std::function<void(const std::string&)> logger_warning;
    std::function<void(const std::string&)> logger_error;
    // bidi workaround: transforms a message before printing (default:
    // identity).  Python spawns a helper process; here it is injected.
    std::function<std::string(const std::string&)> bidi;
    // Called by save_cookies() when params['cookiefile'] is set.
    std::function<void()> save_cookies;
};

std::string bug_reports_message(const std::string& before = ";");

// Python TypeError raised by %-formatting (and by unicodedata.normalize
// on a non-str).  Deliberately NOT an std::invalid_argument so that
// _prepare_filename (which catches only ValueError) lets it propagate,
// like Python does.
struct PercentTypeError : std::runtime_error {
    explicit PercentTypeError(const std::string& msg) : std::runtime_error(msg) {}
};

// Options for YoutubeDL::prepare_outtmpl / evaluate_outtmpl.
// sanitize_fn is the deprecated callable-sanitize path (warns once, then
// is used as sanitize(key, value)); sanitize=true picks the slash-replace
// or filename sanitizer like Python does.
using YdlSanitizeFn = std::function<std::string(const std::string& key, const Value& value)>;
struct OuttmplOptions {
    bool sanitize = false;
    bool exec = false;
    YdlSanitizeFn sanitize_fn = nullptr;
};

class YoutubeDL {
public:
    Value params;

    explicit YoutubeDL(Value params = Value::object({}), YdlSinks sinks = YdlSinks());

    // ---- params ----
    Value get_param(const std::string& key, const Value& default_value = Value()) const;
    bool param_bool(const std::string& key, bool default_value = false) const;

    // ---- output ----
    void to_screen(const std::string& message, bool skip_eol = false,
                   std::optional<bool> quiet = std::nullopt, bool only_once = false);
    void to_stdout(const std::string& message);
    void to_stderr(const std::string& message, bool only_once = false);
    void write_debug(const std::string& message, bool only_once = false);
    void report_warning(const std::string& message, bool only_once = false);
    void report_error(const std::string& message, bool is_error = true);
    void deprecation_warning(const std::string& message);
    void deprecated_feature(const std::string& message);
    void report_file_already_downloaded(const std::string& file_name);
    void report_file_delete(const std::string& file_name);
    void trouble(const std::optional<std::string>& message = std::nullopt,
                 const std::optional<std::string>& tb = std::nullopt,
                 bool is_error = true);

    void raise_no_formats(const Value& info, bool forced = false,
                          const std::optional<std::string>& msg = std::nullopt);

    // ---- hooks ----
    using ProgressHook = std::function<void(const Value&)>;
    using VoidHook = std::function<void()>;
    void add_progress_hook(ProgressHook ph);
    void add_post_hook(VoidHook ph);
    void add_close_hook(VoidHook ch);
    void add_postprocessor_hook(VoidHook ph);
    const std::vector<ProgressHook>& progress_hooks() const { return progress_hooks_; }

    void save_cookies();
    void close();
    int download_retcode() const { return download_retcode_; }
    long long num_downloads() const { return num_downloads_; }
    long long num_videos() const { return num_videos_; }

    // Color policy (YoutubeDL._allow_colors): only the error stream is
    // used by part 1.  The full TERM/NO_COLOR/policy computation from
    // __init__ is not ported yet; default is no colors.
    void set_allow_colors_error(bool v) { allow_colors_error_ = v; }

    // ---- outtmpl ----
    static std::unordered_map<std::string, std::string> default_outtmpl();
    static std::unordered_map<std::string, std::string> outtmpl_types();
    static std::string escape_outtmpl(const std::string& outtmpl);
    static std::string outtmpl_expandpath(const std::string& outtmpl);
    // nullopt == valid (Python returns None); otherwise the error text.
    static std::optional<std::string> validate_outtmpl(const std::string& outtmpl);
    void parse_outtmpl();  // deprecated: warns, then _parse_outtmpl()
    void parse_outtmpl_impl();
    std::string get_output_path(const std::string& dir_type = "",
                                const std::string& filename = "") const;

    // ---- outtmpl template engine (part 2) ----
    // Returns {rewritten template, TMPL_DICT}.  Mutates info_dict's
    // 'epoch' (via shared storage) like Python's setdefault does.
    std::pair<std::string, Value> prepare_outtmpl(const std::string& outtmpl, Value info_dict,
                                                  const OuttmplOptions& opts = OuttmplOptions());
    std::string evaluate_outtmpl(const std::string& outtmpl, Value info_dict,
                                 const OuttmplOptions& opts = OuttmplOptions());
    // Python's `%` operator with a mapping: the final step of
    // evaluate_outtmpl.  Throws std::invalid_argument on bad format
    // strings (ValueError), PercentTypeError on type errors (TypeError),
    // std::out_of_range on a missing key (KeyError).
    static std::string percent_format(const std::string& tmpl, const Value& mapping);
    // YoutubeDL.sort_formats: sorts info_dict['formats'] in place
    // (best last) using FormatSorter with this ydl's params and the
    // info dict's _format_sort_fields.  No formats (or a single
    // implicit [info_dict] from _get_formats) is a no-op.
    void sort_formats(Value& info_dict);

    // YoutubeDL.format_resolution (static in Python).
    static std::optional<std::string> format_resolution(
        const Value& format, const std::optional<std::string>& def = std::string("unknown"));
    // _copy_infodict: shallow copy without __postprocessors/__pending_error.
    static Value copy_infodict(const Value& info_dict);
    // _prepare_filename (nullopt == None: empty template or ValueError,
    // which is reported).  tmpl_type nullopt means an explicit outtmpl
    // was given (mutually exclusive with it).
    std::optional<std::string> prepare_filename_impl(
        const Value& info_dict, const std::optional<std::string>& outtmpl,
        const std::optional<std::string>& tmpl_type);
    // prepare_filename.  dir_type "" == default template; an explicit
    // outtmpl forces dir_type "" (Python: dir_type=None).  Returns ""
    // where Python returns None or ''.
    std::string prepare_filename(const Value& info_dict, const std::string& dir_type = "",
                                 const std::optional<std::string>& outtmpl = std::nullopt,
                                 bool warn = false);

protected:
    void write_string(const std::string& message,
                      const std::function<void(const std::string&)>& sink,
                      bool only_once = false);
    std::string bidi_workaround(const std::string& message) const;

    YdlSinks sinks_;
    bool allow_colors_error_ = false;
    std::set<std::string> printed_messages_;
    std::vector<ProgressHook> progress_hooks_;
    std::vector<VoidHook> post_hooks_;
    std::vector<VoidHook> close_hooks_;
    std::vector<VoidHook> postprocessor_hooks_;
    int download_retcode_ = 0;
    long long num_downloads_ = 0;
    long long num_videos_ = 0;
};

// Module-level decorator (YoutubeDL.py::_catch_unsafe_extension_error):
// runs f; on UnsafeExtensionError reports it and returns nullopt
// (Python returns None implicitly).
template <typename F>
auto catch_unsafe_extension_error(YoutubeDL& ydl, F&& f) -> std::optional<decltype(f())> {
    try {
        return f();
    } catch (const UnsafeExtensionError& error) {
        ydl.report_error(
            "The extracted extension ('" + error.extension +
            "') is unusual and will be skipped for safety reasons. "
            "If you believe this is an error" +
            bug_reports_message(","));
        return std::nullopt;
    }
}

}  // namespace ytdlp
