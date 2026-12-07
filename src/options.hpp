// options.hpp -- C++17 port of yt_dlp/options.py (create_parser,
// _YoutubeDLOptionParser, _YoutubeDLHelpFormatter, parseOpts) and the
// Config class from yt_dlp/utils/_utils.py (re-implemented here; _utils.py
// itself is core and untouched).
//
// The option table itself is generated: see scripts/gen_options_table.py
// and src/options_table.hpp. Do not edit the generated table by hand.
//
// Fidelity notes (verified against CPython 3.12 optparse + live yt-dlp):
//  - long-option abbreviation with same-option-object disambiguation
//    (_match_long_opt override), '--opt=value' / '--opt value', short
//    clusters, '--' terminator, interspersed args.
//  - yt-dlp's parse_known_args DROPS everything from '--' on (it returns
//    only largs); the final parse_args (base optparse) keeps largs+rargs.
//  - non-strict parse_known_args silently swallows OptionValueError.
//  - int conversion follows optparse._parse_num (0x/0b/leading-0 octal).
//  - help is a port of IndentedHelpFormatter + _YoutubeDLHelpFormatter
//    (width = terminal width or 80, max_help_position = 45% of width).
//  - Config load order: Portable -> Home -> User -> System, with
//    --ignore-config early exit and User-config removal when ignoreconfig
//    is found in the system file.
#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

namespace ytdlp {

// Version / channel (yt_dlp/version.py).
inline constexpr const char* kYtdlpVersion = "2026.12.06";
inline constexpr const char* kYtdlpChannel = "stable";

// Small constant tables copied from the originals (step 5 of the port:
// values only, no code is pulled in from downloader/ postprocessor/
// utils/_utils.py).
// utils._utils.POSTPROCESS_WHEN
inline const std::vector<std::string> kPostprocessWhen = {
    "pre_process", "after_filter", "video", "before_dl",
    "post_process", "after_move", "after_video", "playlist"};
// utils._utils.OUTTMPL_TYPES keys
inline const std::vector<std::string> kOuttmplTypes = {
    "chapter", "subtitle", "thumbnail", "description", "annotation",
    "infojson", "link", "pl_video", "pl_thumbnail", "pl_description",
    "pl_infojson"};
// downloader/external.py list_external_downloaders()
inline const std::vector<std::string> kExternalDownloaders = {
    "aria2c", "axel", "curl", "ffmpeg", "httpie", "wget"};
// cookies.py SUPPORTED_BROWSERS (cookies.hpp has no such constant)
inline const std::vector<std::string> kSupportedBrowsers = {
    "brave", "chrome", "chromium", "edge", "opera", "vivaldi", "whale",
    "firefox", "safari"};
// postprocessor/sponsorblock.py SponsorBlockPP.CATEGORIES keys
inline const std::vector<std::string> kSponsorBlockCategories = {
    "sponsor", "intro", "outro", "selfpromo", "preview", "filler",
    "interaction", "music_offtopic", "hook", "poi_highlight", "chapter"};
inline const std::vector<std::string> kSponsorBlockNonSkippable = {
    "poi_highlight", "chapter"};
// postprocessor/modify_chapters.py
inline const std::string kDefaultSponsorBlockChapterTitle =
    "[SponsorBlock]: %(category_names)l";
// update.py UPDATE_SOURCES keys
inline const std::vector<std::string> kUpdateSources = {
    "stable", "nightly", "master"};

// ---------------------------------------------------------------------------
// OptValue: one option value. Mirrors the Python runtime types used by the
// options: None / bool / int / float / str / list[str] / set[str] /
// dict[str, OptValue]. Dict values may themselves be str, list[str] or
// dict[str, list[str]] (see --extractor-args).
// ---------------------------------------------------------------------------
struct OptValue {
    using List = std::vector<OptValue>;
    using Set = std::set<std::string>;
    using Dict = std::map<std::string, std::shared_ptr<OptValue>>;
    using Variant = std::variant<std::monostate, bool, long long, double,
                                 std::string, List, Set, Dict>;

    Variant data;

    OptValue() : data(std::monostate{}) {}
    explicit OptValue(Variant v) : data(std::move(v)) {}

    static OptValue none() { return OptValue(); }
    static OptValue boolean(bool b) { return OptValue(Variant(b)); }
    static OptValue integer(long long i) { return OptValue(Variant(i)); }
    static OptValue real(double d) { return OptValue(Variant(d)); }
    static OptValue string(std::string s) { return OptValue(Variant(std::move(s))); }
    static OptValue list(List v) { return OptValue(Variant(std::move(v))); }
    // list of plain strings (each boxed as OptValue::string)
    static OptValue str_list(const std::vector<std::string>& v);
    static OptValue set(Set v) { return OptValue(Variant(std::move(v))); }
    // dict from plain map<string, OptValue> (each value boxed)
    static OptValue dict(std::map<std::string, OptValue> m);
    static OptValue dict_raw(Dict d) { return OptValue(Variant(std::move(d))); }

    bool is_none() const { return std::holds_alternative<std::monostate>(data); }
    bool is_bool() const { return std::holds_alternative<bool>(data); }
    bool is_int() const { return std::holds_alternative<long long>(data); }
    bool is_real() const { return std::holds_alternative<double>(data); }
    bool is_string() const { return std::holds_alternative<std::string>(data); }
    bool is_list() const { return std::holds_alternative<List>(data); }
    bool is_set() const { return std::holds_alternative<Set>(data); }
    bool is_dict() const { return std::holds_alternative<Dict>(data); }

    bool as_bool() const { return std::get<bool>(data); }
    long long as_int() const { return std::get<long long>(data); }
    double as_real() const { return std::get<double>(data); }
    const std::string& as_string() const { return std::get<std::string>(data); }
    const List& as_list() const { return std::get<List>(data); }
    const Set& as_set() const { return std::get<Set>(data); }
    const Dict& as_dict() const { return std::get<Dict>(data); }
    // list elements as plain strings (throws if an element is not a string)
    std::vector<std::string> as_str_list() const;
    // dict unwrapped to plain map<string, OptValue>
    std::map<std::string, OptValue> as_dict_plain() const;

    // Deep copy (dicts are shared_ptr; defaults must not alias).
    OptValue deep_copy() const;
    bool operator==(const OptValue& other) const;
    bool operator!=(const OptValue& other) const { return !(*this == other); }
    // Python str(value): None/True/1/0.75/'[]'/'{}'/'set()' etc.
    std::string python_str() const;
    // Python repr(value) for a plain string: 'abc' (single quotes).
    static std::string python_repr_str(const std::string& s);
};

// ---------------------------------------------------------------------------
// Option table (generated). Field order is load-bearing: the generator
// emits positional aggregate initializers.
// ---------------------------------------------------------------------------
struct CallbackSpec {
    // _list_from_options_callback: append 1 / replace 0 / prepend -1
    int append = 1;
    // delim: nullopt = None (no split, whole value); has_delim = kwarg given
    std::optional<std::string> delim;
    bool has_delim = false;
    // process kind: "strip" (default), "none", "shlex", "lower_strip",
    // "postprocessor_opts", "extractor_args", "__lambda__"
    // (per-callback Python defaults are baked in by the generator:
    // list -> strip, set -> lower_strip, dict -> none)
    std::string process = "strip";
    std::string process_lambda;  // source text when process == "__lambda__"
    // _set_from_options_callback
    std::vector<std::string> allowed_values;
    std::map<std::string, std::vector<std::string>> aliases;
    // _dict_from_options_callback
    std::string allowed_keys;
    std::string delimiter = ":";
    std::vector<std::string> default_key;
    bool has_default_key = false;
    bool multiple_keys = true;
    // "lower" (default) or "none"
    std::string process_key = "lower";
    bool append_dict = false;
    // _alias_callback: the OPTIONS format string of the alias
    std::string alias_opts;
};

struct OptionDef {
    std::vector<std::string> short_opts;
    std::vector<std::string> long_opts;
    std::string group;  // "" = ungrouped (parser.option_list)
    std::string dest;   // "" = None
    std::string action; // store/store_const/store_true/store_false/append/
                        // count/callback/version
    std::string type;   // "" = None, else "string"/"int"/"float"/"choice"
    bool has_default = false;
    OptValue default_value;
    bool default_dynamic = false;  // default was a Python expression
    bool has_const = false;
    OptValue const_value;
    std::vector<std::string> choices;
    bool has_choices = false;
    std::string metavar;
    int nargs = 0;
    std::string help;
    bool suppressed = false;  // optparse.SUPPRESS_HELP
    std::string callback;     // "" = none, "__lambda__" = inline lambda
    std::string callback_lambda;
    CallbackSpec cb;

    bool takes_value() const { return !type.empty(); }
    std::string opt_string() const;  // first long opt, else first short opt
};

// ---------------------------------------------------------------------------
// Exceptions. OptParseError is what parser.error() raises (full message:
// usage + "prog: error: msg"). BadOptionError / OptionValueError are the
// internal ones parse_known_args catches.
// ---------------------------------------------------------------------------
struct OptParseError : std::runtime_error {
    using std::runtime_error::runtime_error;
};
struct BadOptionError : OptParseError {
    std::string opt_str;
    explicit BadOptionError(const std::string& opt);
    BadOptionError(const std::string& opt, const std::string& message)
        : OptParseError(message), opt_str(opt) {}
};
struct AmbiguousOptionError : BadOptionError {
    std::vector<std::string> possibilities;
    AmbiguousOptionError(const std::string& opt,
                         std::vector<std::string> poss);
};
struct OptionValueError : OptParseError {
    using OptParseError::OptParseError;
};
// --version: printed version then SystemExit(0) in Python.
struct VersionExit : std::exception {
    std::string version;
    explicit VersionExit(std::string v) : version(std::move(v)) {}
    const char* what() const noexcept override { return "version exit"; }
};
// --help via parse_opts(): help printed, then SystemExit(0) in Python.
struct HelpExit : std::exception {
    int code = 0;
    explicit HelpExit(int c = 0) : code(c) {}
    const char* what() const noexcept override { return "help exit"; }
};

// ---------------------------------------------------------------------------
// Values: the parsed option values, plus the two parser-managed extras
// (_triggered_aliases, _deprecated_options).
// ---------------------------------------------------------------------------
struct Values {
    std::map<std::string, OptValue> values;
    std::map<std::string, long long> triggered_aliases;
    std::vector<std::string> deprecated_options;

    const OptValue& get(const std::string& dest) const;
    void set(const std::string& dest, OptValue v) { values[dest] = std::move(v); }
    bool has(const std::string& dest) const { return values.count(dest) != 0; }
    bool get_bool(const std::string& dest, bool dflt = false) const;
    std::string get_string(const std::string& dest,
                           const std::string& dflt = "") const;
};

// ---------------------------------------------------------------------------
// shlex (CPython shlex.split/quote, posix mode, whitespace_split=True).
// split throws std::invalid_argument("No closing quotation") /
// ("No escaped character") like Python's ValueError.
// ---------------------------------------------------------------------------
std::vector<std::string> shlex_split(const std::string& s, bool comments = false);
std::string shlex_quote(const std::string& s);
std::string shlex_join(const std::vector<std::string>& args);

// ---------------------------------------------------------------------------
// Env: injectable environment (os.environ + HOME + executable path seams).
// ---------------------------------------------------------------------------
struct Env {
    std::map<std::string, std::string> vars;
    static Env from_real_environ();
    static Env from_map(std::map<std::string, std::string> vars) {
        Env e;
        e.vars = std::move(vars);
        return e;
    }
    std::optional<std::string> get(const std::string& name) const;
    // os.getenv(name) or fallback (empty string counts as unset, like `or`)
    std::string get_or(const std::string& name, const std::string& dflt) const;
    std::string home_dir() const;  // $HOME, else passwd entry
    std::string expanduser(const std::string& path) const;  // '~' only
    std::string expandvars(const std::string& s) const;     // $VAR / ${VAR}
    std::string expand_path(const std::string& s) const;    // expandvars+user
};

std::string get_executable_path(const Env& env,
                                const std::string& override_path = "");
std::vector<std::string> get_user_config_dirs(const std::string& package,
                                              const Env& env);
std::vector<std::string> get_system_config_dirs(const std::string& package);

// ---------------------------------------------------------------------------
// OptionParser: _YoutubeDLOptionParser + create_parser().
// ---------------------------------------------------------------------------
class OptionParser {
public:
    OptionParser();

    // prog name: "" = derive from argv[0] (variant != source);
    // set to "yt-dlp" for the source variant (detect_variant() == 'source').
    void set_prog(const std::string& prog) { prog_ = prog; }
    const std::string& prog() const { return prog_; }
    std::string prog_name(const std::string& argv0 = "") const;
    std::string usage_text() const;  // "Usage: <prog> [OPTIONS] URL [URL...]\n"

    // Terminal width for help formatting (0 = auto: ioctl or 80).
    void set_terminal_width(int w) { term_width_ = w; }

    [[noreturn]] void error(const std::string& msg) const;

    Values get_default_values() const;

    // parse_known_args: unknown options go to largs; OptionValueError is
    // swallowed when strict=false; '--' drops the rest of rargs.
    std::pair<Values, std::vector<std::string>> parse_known_args(
        const std::vector<std::string>& args, bool strict = true);
    // parse_args: base optparse semantics (errors via error(), leftover
    // args are largs + remaining rargs).
    std::pair<Values, std::vector<std::string>> parse_args(
        const std::vector<std::string>& args);

    std::string format_help() const;
    std::string format_option_help() const;
    std::string format_usage() const { return usage_text(); }

    const std::vector<OptionDef>& all_options() const { return options_; }
    const std::vector<std::string>& group_order() const { return group_order_; }
    const OptionDef* find_option(const std::string& opt_str) const;
    bool has_alias_group() const { return alias_group_added_; }
    size_t alias_option_count() const { return alias_options_.size(); }

    // --version output text.
    std::string version_text() const { return kYtdlpVersion; }

private:
    std::vector<OptionDef> options_;       // table order + dynamic aliases
    std::vector<OptionDef> alias_options_; // dynamic --alias options only
    std::vector<std::string> group_order_; // kOptionGroupOrder (+ Aliases)
    std::map<std::string, size_t> long_map_;
    std::map<std::string, size_t> short_map_;
    std::map<std::string, OptValue> defaults_;
    std::string prog_;       // "" = derive
    int term_width_ = 0;
    bool alias_group_added_ = false;

    void rebuild_maps();
    void add_option_internal(OptionDef def);  // conflict_handler='resolve'
    void remove_opt_string(const std::string& opt_str);

    struct Run;
    void process_long_opt(Run& run);
    void process_short_opts(Run& run);
    std::string match_long_opt(const std::string& opt) const;
    OptValue check_value(const OptionDef& def, const std::string& opt_str,
                      const std::string& value) const;
    void take_action(const OptionDef& def, const std::string& opt_str,
                     const std::vector<OptValue>& values, Run& run);
    void run_callback(OptionDef def, const std::string& opt_str,
                      const std::vector<OptValue>& values, Run& run);

    // callbacks (named after the Python originals; def is passed by value:
    // --alias registration may reallocate the option vector)
    void cb_list_from_options(const OptionDef& def, const std::string& opt_str,
                              const std::string& value, Run& run);
    void cb_set_from_options(const OptionDef& def, const std::string& opt_str,
                             const std::string& value, Run& run);
    void cb_dict_from_options(const OptionDef& def, const std::string& opt_str,
                              const std::vector<std::string>& value, Run& run);
    void cb_create_alias(const OptionDef& def, const std::string& opt_str,
                         const std::vector<std::string>& value, Run& run);
    void cb_alias(const OptionDef& def, const std::string& opt_str,
                  const std::vector<std::string>& value, Run& run);
    void cb_preset_alias(const OptionDef& def, const std::string& opt_str,
                         const std::string& value, Run& run);
    void cb_deprecated(const OptionDef& def, const std::string& opt_str, Run& run);
    void cb_write_thumbnail(const OptionDef& def, Run& run);

    // help formatting helpers (textwrap lives in an anonymous namespace
    // in options.cpp)
    int terminal_width() const;
    std::string format_option_strings(const OptionDef& def) const;
    std::string expand_default(const OptionDef& def) const;
};

// ---------------------------------------------------------------------------
// Config: utils.Config re-implemented inside options (see header comment).
// ---------------------------------------------------------------------------
class Config {
public:
    // nullopt = file missing/unreadable (Python default=None / default=[])
    using ReadFileFn =
        std::function<std::optional<std::vector<std::string>>(const std::string&)>;
    using ReadStdinFn = std::function<std::vector<std::string>()>;

    Config(OptionParser& parser, const Env& env,
           ReadFileFn read_file = nullptr, ReadStdinFn read_stdin = nullptr,
           std::string executable_path = "");
    // init(args, filename) -> load_configs(); filename nullopt = no file.
    bool init(std::vector<std::string> args,
              std::optional<std::string> filename = std::nullopt);
    // Resolve --config-location inside own_args. Returns false if this
    // file was already loaded.
    bool load_configs();
    void append_config(std::vector<std::string> args,
                       std::optional<std::string> filename = std::nullopt,
                       const std::string& label = "");
    // all_args: reversed sub-configs' all_args, then own parsed_args.
    std::vector<std::string> all_args() const;
    std::pair<Values, std::vector<std::string>> parse_known_args(bool strict = true);
    std::pair<Values, std::vector<std::string>> parse_args();

    std::string to_string() const;
    static std::vector<std::string> hide_login_info(std::vector<std::string> opts);
    // The injected read_file (for parseOpts' config-dir scan).
    std::optional<std::vector<std::string>> read_file(const std::string& path) const {
        return read_file_(path);
    }
    // Default read_file: open, strip UTF-8 BOM, shlex.split(comments=True).
    // Throws std::invalid_argument('Unable to parse "path": ...') on error.
    static std::optional<std::vector<std::string>> read_file_default(
        const std::string& path);

    OptionParser& parser() { return parser_; }
    const Env& env() const { return env_; }
    const std::string& label() const { return label_; }
    const std::optional<std::string>& filename() const { return filename_; }
    const std::vector<std::shared_ptr<Config>>& configs() const { return configs_; }
    std::vector<std::shared_ptr<Config>>& configs_mut() { return configs_; }
    bool initialized() const { return initialized_; }
    const std::string& executable_path() const { return executable_path_; }

private:
    OptionParser& parser_;
    Env env_;
    ReadFileFn read_file_;
    ReadStdinFn read_stdin_;
    std::string executable_path_;
    std::string label_;
    std::optional<std::string> filename_;
    std::vector<std::string> own_args_;
    bool has_own_args_ = false;
    std::optional<std::vector<std::string>> parsed_args_;
    bool initialized_ = false;
    std::shared_ptr<std::set<std::string>> loaded_paths_;
    std::vector<std::shared_ptr<Config>> configs_;
};

// ---------------------------------------------------------------------------
// parseOpts(overrideArguments, ignore_config_files)
// ---------------------------------------------------------------------------
struct ParseOptsResult {
    Values opts;
    std::vector<std::string> args;
    std::string verbose_text;  // "[debug] ..." dump when verbose
    bool print_help = false;
};

struct ParseOptsParams {
    // nullopt = use argv (command line)
    std::optional<std::vector<std::string>> override_args;
    std::vector<std::string> argv;
    // nullopt = 'if_override' (true iff override_args is set)
    std::optional<bool> ignore_config_files;
    Env env;
    Config::ReadFileFn read_file = nullptr;
    Config::ReadStdinFn read_stdin = nullptr;
    std::string executable_path;  // "" = auto-detect
    std::string prog;             // "" = derive from argv[0]
    std::ostream* out = nullptr;  // verbose/help sink (default: std::cout)
};

ParseOptsResult parse_opts(const ParseOptsParams& params);

}  // namespace ytdlp
