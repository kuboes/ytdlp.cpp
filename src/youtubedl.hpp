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
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "cookies.hpp"
#include "downloader_common.hpp"
#include "infodict.hpp"
#include "postprocessor.hpp"
#include "utils_errors.hpp"
#include "utils_misc.hpp"  // UnsafeExtensionError
#include "utils_networking.hpp"  // HTTPHeaderDict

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

// ---- extraction pipeline (YoutubeDL.py part 2: extract_info /
// process_ie_result / format selection / process_info / download) ----
//
// The pipeline is driven by injected collaborators, like the rest of
// this port: extractors are registered InfoExtractor objects (site
// extractors are NOT ported yet, so tests register fakes), downloads
// go through an injectable downloader factory (default: the real
// make_downloader factory), and HTTP goes through an injectable
// urlopener (default: none -- the networking handlers are stubs that
// throw UnsupportedRequest, so real downloads need a wired opener).

class InfoExtractor {
public:
    virtual ~InfoExtractor() = default;
    virtual std::string ie_key() const = 0;
    virtual std::string ie_name() const { return ie_key(); }
    virtual bool suitable(const std::string& url) const = 0;
    virtual bool working() const { return true; }
    virtual std::optional<std::string> get_temp_id(const std::string& url) const {
        (void)url;
        return std::nullopt;
    }
    virtual bool is_single_video(const std::string& url) const {
        (void)url;
        return false;
    }
    // Returns the ie_result (Value::null() == Python None).
    virtual Value extract(const std::string& url) = 0;
};

// Result of YoutubeDL::urlopen: HTTP status + body bytes as a string.
struct UrlOpenResult {
    int status = 200;
    std::string body;
    std::vector<std::pair<std::string, std::string>> headers;
};

// (url, method, headers) -> result on success, nullopt on a transport
// error.  An HTTP error status is returned, not thrown (callers decide).
using UrlOpenerFn = std::function<std::optional<UrlOpenResult>(
    const std::string& url, const std::string& method, const HTTPHeaderDict& headers)>;

// (downloader name, params, hooks) -> downloader instance.
using DownloaderFactory = std::function<std::unique_ptr<FileDownloader>(
    const std::string& name, const Value& params, const YdlHooks& hooks)>;

// match_filter callable: (info_dict, incomplete) -> reason to skip, or
// nullopt to download.  Params may also carry "match_filter" as a
// filter-expression string (evaluated with match_filter_func).
using MatchFilterFn = std::function<std::optional<std::string>(const Value& info_dict, bool incomplete)>;

// download_ranges callable: (info_dict) -> list of range dicts.
using DownloadRangesFn = std::function<std::vector<Value>(const Value& info_dict)>;

// Factory for params['postprocessors'] entries: (key, ydl, pp_def).
using PostProcessorFactory = std::function<std::shared_ptr<PostProcessor>(
    const std::string& key, PpYdl* ydl, const Value& pp_def)>;

// Context for a format selector function (YoutubeDL._select_formats).
struct SelectorCtx {
    std::vector<Value> formats;
    bool has_merged_format = false;
    bool incomplete_formats = false;
};
using FormatSelectorFn = std::function<std::vector<Value>(const SelectorCtx& ctx)>;

// Built format selector: nullopt fn == default spec, interactive == the
// user is asked (params['format'] == '-').
struct BuiltFormatSelector {
    std::optional<FormatSelectorFn> fn;
    bool interactive = false;
};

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

    // ---- extraction pipeline (part 2) ----
    // Registry / hooks.
    void add_info_extractor(std::shared_ptr<InfoExtractor> ie);
    std::shared_ptr<InfoExtractor> get_info_extractor(const std::string& ie_key) const;
    // No-op: site extractors are not ported yet (only registered fakes
    // exist).  Kept so API users can call it like Python's __init__ does.
    void add_default_info_extractors() {}
    const std::vector<std::shared_ptr<InfoExtractor>>& info_extractors() const { return ies_list_; }
    void add_post_processor(std::shared_ptr<PostProcessor> pp, const std::string& when = "post_process");
    const std::vector<std::shared_ptr<PostProcessor>>& post_processors(const std::string& when) const;
    // PpYdl wired to this instance (for postprocessors / merger probes).
    PpYdl* pp_ydl();

    // Injection points (all optional; defaults noted in the .cpp).
    void set_urlopener(UrlOpenerFn fn) { urlopener_fn_ = std::move(fn); }
    void set_downloader_factory(DownloaderFactory fn) { downloader_factory_ = std::move(fn); }
    void set_input_fn(std::function<std::string()> fn) { input_fn_ = std::move(fn); }
    void set_match_filter_fn(MatchFilterFn fn) { match_filter_fn_ = std::move(fn); }
    void set_download_ranges_fn(DownloadRangesFn fn) { download_ranges_fn_ = std::move(fn); }
    void set_sleep_fn(std::function<void(double)> fn) { sleep_fn_ = std::move(fn); }
    void set_now_fn(std::function<double()> fn) { now_fn_ = std::move(fn); }
    void set_postprocessor_factory(PostProcessorFactory fn) { pp_factory_ = std::move(fn); }
    void set_cookiejar(std::shared_ptr<YoutubeDLCookieJar> jar) { cookiejar_ = std::move(jar); }

    YoutubeDLCookieJar& cookiejar();
    // Throws DownloadError when no urlopener is injected.
    std::optional<UrlOpenResult> urlopen(const std::string& url, const std::string& method = "GET",
                                         const HTTPHeaderDict& headers = HTTPHeaderDict());
    // _load_cookies: autoscope_flag=true is Python's autoscope=True;
    // false + a URL scopes to that URL; false + "" is autoscope=False.
    void load_cookies(const std::string& data, bool autoscope_flag = true,
                      const std::string& autoscope_url = "");
    void apply_header_cookies(const std::string& url);

    static void add_extra_info(Value& info_dict, const Value& extra_info);
    void add_default_extra_info(Value& ie_result, const InfoExtractor* ie,
                                const std::optional<std::string>& url);
    void wait_for_video(const Value& ie_result = Value::object({}));

    // nullopt == Python None (extraction failed / skipped).
    std::optional<Value> extract_info(
        const std::string& url, bool download = true,
        const std::optional<std::string>& ie_key = std::nullopt,
        const Value& extra_info = Value::object({}), bool process = true,
        bool force_generic_extractor = false);
    std::optional<Value> process_ie_result(Value ie_result, bool download = true,
                                           const Value& extra_info = Value::object({}));
    Value process_video_result(Value info_dict, bool download = true);

    // nullopt == download it; otherwise the skip reason.
    std::optional<std::string> match_entry(const Value& info_dict, bool incomplete = false,
                                           bool silent = false);
    void fill_common_fields(Value& info_dict, bool final = true);
    void sort_thumbnails(Value& thumbnails);
    void sanitize_thumbnails(Value& info_dict);
    void raise_pending_errors(Value& info);

    // Format selection.  build_format_filter throws std::invalid_argument
    // (Python SyntaxError) on a bad spec; build_format_selector throws
    // std::invalid_argument too.
    std::function<bool(const Value&)> build_format_filter(const std::string& filter_spec);
    // _check_formats (eager: Python's is a generator; see README).
    std::vector<Value> check_formats(std::vector<Value> formats, bool warning = true);
    std::vector<Value> select_formats(const std::vector<Value>& formats,
                                      const FormatSelectorFn& selector);
    std::string default_format_spec(const Value& info_dict);
    FormatSelectorFn build_format_selector(const std::string& format_spec);
    BuiltFormatSelector get_format_selector();

    HTTPHeaderDict calc_headers(Value& info_dict, bool load_cookies = false);
    std::string calc_cookies(const std::string& url);  // deprecated in Python
    // null == Python None (no subtitles requested).
    Value process_subtitles(const std::string& video_id, const Value& normal_subtitles,
                            const Value& automatic_captions);

    // {success, real_download} (FileDownloader.download).
    std::pair<bool, bool> dl(const std::string& name, Value info, bool subtitle = false,
                             bool test = false);
    std::optional<std::string> existing_file(const std::vector<std::string>& filepaths,
                                             bool default_overwrite = true);
    void process_info(Value& info_dict);

    int download(const std::vector<std::string>& url_list);
    int download_with_info_file(const std::string& info_filename);

    static Value sanitize_info(const Value& info_dict, bool remove_private_keys = false);
    static Value filter_requested_info(const Value& info_dict, bool actually_filter = true);
    static void post_extract(Value& info_dict);
    Value run_pp(std::shared_ptr<PostProcessor> pp, Value infodict);
    Value run_all_pps(const std::string& key, Value info,
                      const std::vector<std::shared_ptr<PostProcessor>>& additional_pps = {});
    std::pair<Value, Value> pre_process(Value ie_info, const std::string& key = "pre_process",
                                        Value files_to_move = Value());
    Value post_process(const std::string& filename, Value info, Value files_to_move = Value(),
                       const std::vector<std::shared_ptr<PostProcessor>>& additional_pps = {});

    std::optional<std::string> make_archive_id(const Value& info_dict);
    bool in_download_archive(const Value& info_dict);
    void record_download_archive(const Value& info_dict);

    // _get_formats: the formats array (shared storage), or [info_dict]
    // when the info dict itself is the only format.
    Value get_formats(const Value& info_dict);
    std::string format_note(const Value& fdict);
    std::optional<std::string> render_formats_table(const Value& info_dict);
    std::optional<std::string> render_thumbnails_table(const Value& info_dict);
    std::optional<std::string> render_subtitles_table(const std::string& video_id,
                                                      const Value& subtitles);
    void list_formats(const Value& info_dict);
    void list_thumbnails(const Value& info_dict);
    void list_subtitles(const std::string& video_id, const Value& subtitles,
                        const std::string& name = "subtitles");

    Value forceprint(const std::string& key, Value& info_dict);
    void forced_printings(Value& info_dict, const std::optional<std::string>& filename = std::nullopt,
                          bool incomplete = true);

    bool ensure_dir_exists(const std::string& path);
    // write_info_json: true / "exists" / false / null (== None: error).
    Value write_info_json(const std::string& label, const Value& ie_result,
                          const std::string& infofn, std::optional<bool> overwrite = std::nullopt);
    std::optional<bool> write_description(const std::string& label, const Value& ie_result,
                                          const std::string& descfn);
    std::optional<std::vector<std::pair<std::string, std::string>>> write_subtitles(
        Value& info_dict, const std::string& filename);
    std::optional<std::vector<std::pair<std::string, std::string>>> write_thumbnails(
        const std::string& label, Value& info_dict, const std::string& filename,
        const std::optional<std::string>& thumb_filename_base = std::nullopt);

    void print_debug_header();
    std::map<std::string, std::optional<std::string>> proxies();

    static Value playlist_infodict(const Value& ie_result, bool strict = false,
                                   const Value& kwargs = Value::object({}));

    // Called at the end of the constructor (archive preload + format
    // selection exts) and again after set_postprocessor_factory() to
    // build params['postprocessors'] (params hold no callables, so a
    // factory must be injected first).  Safe to call repeatedly: the
    // PP build runs once.
    void init_from_params();

protected:
    bool has_compat_opt(const std::string& name) const;
    std::optional<Value> extract_info_impl(const std::string& url,
                                           const std::shared_ptr<InfoExtractor>& ie,
                                           bool download, const Value& extra_info, bool process);
    std::optional<Value> process_playlist(Value ie_result, bool download);
    std::optional<Value> process_iterable_entry(Value entry, bool download, const Value& extra_info);
    std::optional<std::string> check_filter_body(const Value& info_dict,
                                                 const std::string& video_title, bool incomplete);
    void process_info_inner(Value& info_dict);
    void download_wrapper(const std::function<std::optional<Value>()>& fn);
    void handle_info_file_failure(const Value& info, const std::exception& e);
    // The _handle_extraction_exceptions loop around fn (fn returns
    // nullopt on a handled error, like Python's implicit None return).
    std::optional<Value> with_extraction_exceptions(const std::function<std::optional<Value>()>& fn);
    std::vector<Value> check_formats_for_selection(const std::vector<Value>& formats);
    void load_archive();

    std::vector<std::shared_ptr<InfoExtractor>> ies_list_;
    std::map<std::string, std::shared_ptr<InfoExtractor>> ies_map_;
    std::map<std::string, std::vector<std::shared_ptr<PostProcessor>>> pps_;
    int playlist_level_ = 0;
    std::set<std::string> playlist_urls_;
    std::set<std::string> archive_;
    bool archive_loaded_ = false;
    std::vector<Cookie> header_cookies_;
    std::shared_ptr<YoutubeDLCookieJar> cookiejar_;
    UrlOpenerFn urlopener_fn_;
    DownloaderFactory downloader_factory_;
    std::function<std::string()> input_fn_;
    MatchFilterFn match_filter_fn_;
    DownloadRangesFn download_ranges_fn_;
    std::function<void(double)> sleep_fn_;
    std::function<double()> now_fn_;
    PostProcessorFactory pp_factory_;
    std::optional<FormatSelectorFn> format_selector_;
    bool format_selector_built_ = false;
    bool format_selector_interactive_ = false;
    std::unique_ptr<PpYdl> pp_ydl_;
    bool pp_from_params_built_ = false;
    std::vector<std::string> format_selection_audio_exts_;
    std::vector<std::string> format_selection_video_exts_;
    std::vector<std::string> format_selection_storyboard_exts_;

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
