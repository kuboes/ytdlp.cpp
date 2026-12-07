// Port of yt_dlp/test/test_config.py (HEAD 2dac3f3, 2026.12.06) plus
// table/parse/callback/help coverage for the options.py port.
// NOTE: the task brief says 312 options; the real parser has 323
// (create_parser()._get_all_options() == 323, verified against Python).
#include "options.hpp"
#include "test_common.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <sstream>

using namespace ytdlp;

static OptionParser make_parser() {
    OptionParser p;
    p.set_prog("yt-dlp");
    p.set_terminal_width(80);
    return p;
}
static Values parse_ok(OptionParser& p, std::vector<std::string> args) {
    return p.parse_args(args).first;
}
static std::string dict_str(const OptValue& d, const std::string& key) {
    auto m = d.as_dict_plain();
    auto it = m.find(key);
    if (it == m.end()) return "<missing>";
    if (it->second.is_string()) return it->second.as_string();
    return it->second.python_str();
}
static std::vector<std::string> set_vec(const OptValue& v) {
    return std::vector<std::string>(v.as_set().begin(), v.as_set().end());
}
static bool contains(const std::string& hay, const std::string& needle) {
    return hay.find(needle) != std::string::npos;
}

// --- table completeness ------------------------------------------------------
static void test_table() {
    OptionParser p = make_parser();
    CHECK_EQ(p.all_options().size(), (size_t)323);
    // 17 groups: 16 static + Aliases (added lazily for --help display)
    CHECK_EQ(p.group_order().size(), (size_t)17);
    CHECK_EQ(p.group_order()[0], "General Options");
    CHECK_EQ(p.group_order()[15], "Extractor Options");
    CHECK_EQ(p.group_order()[16], "Aliases");

    const OptionDef* fmt = p.find_option("--format");
    CHECK(fmt != nullptr);
    CHECK_EQ(fmt->dest, "format");
    CHECK_EQ(fmt->action, "store");
    CHECK_EQ(fmt->type, "string");
    CHECK_EQ(fmt->metavar, "FORMAT");
    CHECK_EQ(fmt->nargs, 1);

    const OptionDef* retries = p.find_option("--retries");
    CHECK(retries != nullptr);
    // default is the int 10; a parsed value is the string '10' (type string)
    CHECK(retries->has_default);
    CHECK(retries->default_value.is_int());
    CHECK_EQ(retries->default_value.as_int(), 10);

    const OptionDef* conc = p.find_option("--concurrent-fragments");
    CHECK(conc != nullptr);
    CHECK(conc->default_value.is_int());
    CHECK_EQ(conc->default_value.as_int(), 1);

    const OptionDef* concat = p.find_option("--concat-playlist");
    CHECK(concat != nullptr);
    CHECK(concat->has_choices);
    CHECK_EQ(concat->choices,
             (std::vector<std::string>{"never", "always", "multi_video"}));

    const OptionDef* fixup = p.find_option("--fixup");
    CHECK(fixup != nullptr);
    CHECK_EQ(fixup->choices,
             (std::vector<std::string>{"never", "ignore", "warn", "detect_or_warn",
                                        "force"}));

    // defaults: dict / list / set / string / bool
    Values d = p.get_default_values();
    CHECK(d.get("outtmpl").is_dict());
    CHECK(d.get("add_postprocessors").is_list());
    CHECK_EQ(d.get("add_postprocessors").as_list().size(), (size_t)0);
    CHECK(d.get("sponsorblock_mark").is_set());
    CHECK(d.get("compat_opts").is_set());
    CHECK_EQ(d.get_string("audioformat"), "best");
    CHECK(!d.get_bool("verbose"));
    CHECK_EQ(d.get_string("format"), "");
    // --sponsorblock-chapter-title default
    CHECK_EQ(d.get_string("sponsorblock_chapter_title"),
             "[SponsorBlock]: %(category_names)l");
    // --plugin-dirs default is ["default"], --js-runtimes ["deno"]
    CHECK_EQ(d.get("plugin_dirs").as_str_list(), (std::vector<std::string>{"default"}));
    CHECK_EQ(d.get("js_runtimes").as_str_list(), (std::vector<std::string>{"deno"}));
    // no explicit default in Python is optparse's NO_DEFAULT sentinel,
    // which get_default_values() turns into None
    CHECK(d.get("sleep_interval").is_none());
    CHECK(d.get("ffmpeg_location").is_none());

    // suppressed help options exist but are hidden from --help
    int suppressed = 0;
    for (const auto& o : p.all_options())
        if (o.suppressed) ++suppressed;
    CHECK_EQ(suppressed, 73);
    int deprecated = 0;
    for (const auto& o : p.all_options())
        if (o.callback == "_deprecated_option_callback") ++deprecated;
    CHECK_EQ(deprecated, 31);
}

// --- parsing -----------------------------------------------------------------
static void test_parse_basic() {
    OptionParser p = make_parser();
    Values v = parse_ok(p, {"-f", "mp4"});
    CHECK_EQ(v.get_string("format"), "mp4");
    v = parse_ok(p, {"--format=mp4"});
    CHECK_EQ(v.get_string("format"), "mp4");
    v = parse_ok(p, {"-fmp4"});
    CHECK_EQ(v.get_string("format"), "mp4");
    // long-option abbreviation (unambiguous prefix only)
    v = parse_ok(p, {"--output-na-place", "NA"});
    CHECK_EQ(v.get_string("outtmpl_na_placeholder"), "NA");
    // value that looks like an option is still consumed as the value
    v = parse_ok(p, {"--format", "--verbose"});
    CHECK_EQ(v.get_string("format"), "--verbose");
    CHECK(!v.get_bool("verbose"));
    v = parse_ok(p, {"-f", "--verbose"});
    CHECK_EQ(v.get_string("format"), "--verbose");
    // --no-xxx (store_false negation)
    v = parse_ok(p, {"--no-check-certificate"});
    CHECK(v.get_bool("no_check_certificate"));
    // store: later wins
    v = parse_ok(p, {"--retries", "3", "--retries", "5"});
    CHECK_EQ(v.get_string("retries"), "5");
    // int type with hex/octal (optparse._parse_num)
    v = parse_ok(p, {"--concurrent-fragments", "0x10"});
    CHECK_EQ(v.get("concurrent_fragment_downloads").as_int(), 16);
    v = parse_ok(p, {"--concurrent-fragments", "010"});
    CHECK_EQ(v.get("concurrent_fragment_downloads").as_int(), 8);
    // float type
    v = parse_ok(p, {"--sleep-interval", "1.5"});
    CHECK_NEAR(v.get("sleep_interval").as_real(), 1.5, 1e-9);
    // choice validation
    CHECK_THROWS(p.parse_args({"--concat-playlist", "bogus"}));
    v = parse_ok(p, {"--concat-playlist", "always"});
    CHECK_EQ(v.get_string("concat_playlist"), "always");
    // append action
    v = parse_ok(p, {"--config-locations", "a.conf", "--config-locations", "b.conf"});
    CHECK_EQ(v.get("config_locations").as_str_list(),
             (std::vector<std::string>{"a.conf", "b.conf"}));
    // interspersed args
    auto [vals, largs] = p.parse_args({"https://example.com", "-f", "mp4", "x2"});
    CHECK_EQ(vals.get_string("format"), "mp4");
    CHECK_EQ(largs, (std::vector<std::string>{"https://example.com", "x2"}));
    // '--' terminator in parse_args keeps the rest as positionals
    auto [vals2, largs2] = p.parse_args({"-f", "mp4", "--", "--notanopt"});
    CHECK_EQ(largs2, (std::vector<std::string>{"--notanopt"}));
    // parse_known_args: unknown goes to largs, '--' drops the rest
    auto [vals3, largs3] =
        p.parse_known_args({"--bogus", "x", "-f", "mp4", "--", "--notanopt"});
    CHECK_EQ(vals3.get_string("format"), "mp4");
    CHECK_EQ(largs3, (std::vector<std::string>{"--bogus", "x"}));
    // parse_known_args strict: bad choice errors
    CHECK_THROWS(p.parse_known_args({"--concat-playlist", "bogus"}));
    // parse_known_args non-strict: bad choice is swallowed
    auto [vals4, largs4] =
        p.parse_known_args({"--concat-playlist", "bogus", "-f", "mp4"}, false);
    CHECK_EQ(vals4.get_string("format"), "mp4");
    // unknown option in strict parse_known_args also lands in largs
    auto [vals5, largs5] = p.parse_known_args({"--no-such-option"});
    CHECK_EQ(largs5, (std::vector<std::string>{"--no-such-option"}));
    // ambiguous abbreviation errors
    CHECK_THROWS(p.parse_args({"--no-c", "x"}));
    // --version
    bool version_thrown = false;
    try {
        (void)p.parse_args({"--version"});
    } catch (const VersionExit& e) {
        version_thrown = true;
        CHECK_EQ(e.version, "2026.12.06");
    }
    CHECK(version_thrown);
    // --help is store_true print_help (not the optparse help action)
    v = parse_ok(p, {"--help"});
    CHECK(v.get_bool("print_help"));
}

// --- callbacks ---------------------------------------------------------------
static void test_callbacks() {
    OptionParser p = make_parser();
    // preset alias -t mp3
    Values v = parse_ok(p, {"-t", "mp3"});
    CHECK_EQ(v.get_string("format"), "ba[acodec^=mp3]/ba/b");
    CHECK(v.get_bool("extractaudio"));
    CHECK_EQ(v.get_string("audioformat"), "mp3");
    // preset alias sleep
    v = parse_ok(p, {"-t", "sleep"});
    CHECK_NEAR(v.get("sleep_interval_subtitles").as_real(), 5.0, 1e-9);
    CHECK_NEAR(v.get("sleep_interval_requests").as_real(), 0.75, 1e-9);
    CHECK_NEAR(v.get("sleep_interval").as_real(), 10.0, 1e-9);
    CHECK_NEAR(v.get("max_sleep_interval").as_real(), 20.0, 1e-9);
    // unknown preset errors
    CHECK_THROWS(p.parse_args({"-t", "nope"}));
    // --alias with positional formatting, then trigger it
    v = parse_ok(p, {"--alias", "get-audio,-X", "-S aext:{0},abr -x --audio-format {0}",
                     "--get-audio", "mp3"});
    CHECK(v.get_bool("extractaudio"));
    CHECK_EQ(v.get_string("audioformat"), "mp3");
    CHECK(p.has_alias_group());
    CHECK_EQ(p.alias_option_count(), (size_t)1);
    // dict callback: --paths (default_key none, multiple_keys False)
    v = parse_ok(p, {"--paths", "home:/tmp/x"});
    CHECK_EQ(dict_str(v.get("paths"), "home"), "/tmp/x");
    // dict callback: --extractor-args (lambda process)
    v = parse_ok(p, {"--extractor-args", "youtube:player_client=web;skip=dash"});
    CHECK_EQ(v.get("extractor_args").as_dict_plain().count("youtube"), (size_t)1);
    // dict callback with default_key: --color green -> both stdout/stderr
    v = parse_ok(p, {"--color", "green"});
    CHECK_EQ(dict_str(v.get("color"), "stdout"), "green");
    CHECK_EQ(dict_str(v.get("color"), "stderr"), "green");
    // --no-colors store_const
    v = parse_ok(p, {"--no-colors"});
    CHECK_EQ(dict_str(v.get("color"), "stdout"), "no_color");
    CHECK_EQ(dict_str(v.get("color"), "stderr"), "no_color");
    // dict callback with nargs=2 consumes an option-looking second arg
    v = parse_ok(p, {"--print-to-file", "video:info.json", "--color", "stdout:green"});
    CHECK(v.get("print_to_file").is_dict());
    // list callback: --use-postprocessor (lambda -> dict elements)
    v = parse_ok(p, {"--use-postprocessor", "MetadataParser:foo=bar;baz=qux"});
    CHECK_EQ(v.get("add_postprocessors").as_list().size(), (size_t)1);
    CHECK_EQ(dict_str(v.get("add_postprocessors").as_list()[0], "key"),
             "MetadataParser");
    CHECK_EQ(dict_str(v.get("add_postprocessors").as_list()[0], "foo"), "bar");
    // list callback with delim=None: --ies replaces the default list
    v = parse_ok(p, {"--ies", "youtube,-generic"});
    CHECK_EQ(v.get("allowed_extractors").as_str_list(),
             (std::vector<std::string>{"youtube", "-generic"}));
    // set callback: --sponsorblock-mark default -> all 11 categories
    v = parse_ok(p, {"--sponsorblock-mark", "default"});
    CHECK_EQ(set_vec(v.get("sponsorblock_mark")),
             (std::vector<std::string>{"chapter", "filler", "hook", "interaction",
                                        "intro", "music_offtopic", "outro",
                                        "poi_highlight", "preview", "selfpromo",
                                        "sponsor"}));
    // set callback: --compat-options youtube-dl (alias expansion + negation)
    v = parse_ok(p, {"--compat-options", "youtube-dl"});
    auto compat = set_vec(v.get("compat_opts"));
    CHECK_EQ(compat,
             (std::vector<std::string>{
                 "abort-on-error", "embed-metadata",
                 "embed-thumbnail-atomicparsley", "filename",
                 "filename-sanitization", "format-sort", "format-spec",
                 "list-formats", "mtime-by-default", "no-attach-info-json",
                 "no-certifi", "no-clean-infojson", "no-direct-merge",
                 "no-external-downloader-progress", "no-keep-subs",
                 "no-live-chat", "no-playlist-metafiles",
                 "no-youtube-channel-redirect",
                 "no-youtube-prefer-utc-upload-date",
                 "no-youtube-unavailable-videos", "playlist-index",
                 "prefer-legacy-http-handler", "seperate-video-versions"}));
    CHECK(std::find(compat.begin(), compat.end(), "filename") != compat.end());
    CHECK(std::find(compat.begin(), compat.end(), "multistreams") == compat.end());
    // set callback: unknown value errors
    CHECK_THROWS(p.parse_args({"--sponsorblock-mark", "notacategory"}));
    // --write-thumbnail lambda: falsy -> True
    v = parse_ok(p, {"--write-thumbnail"});
    CHECK(v.get("writethumbnail").is_bool());
    CHECK(v.get_bool("writethumbnail"));
    v = parse_ok(p, {"--write-thumbnail", "all"});
    CHECK(v.get_bool("writethumbnail"));
    // deprecated option callback records the option string
    v = parse_ok(p, {"--sponskrub-location", "x"});
    CHECK_EQ(v.deprecated_options, (std::vector<std::string>{"--sponskrub-location"}));
    // downloader-args: shlex process
    v = parse_ok(p, {"--downloader-args", "aria2c:-x 16 --color=always"});
    CHECK_EQ(v.get("external_downloader_args")
                 .as_dict_plain()
                 .at("aria2c")
                 .as_str_list(),
             (std::vector<std::string>{"-x", "16", "--color=always"}));
}

// --- hide_login_info ---------------------------------------------------------
static void test_hide_login_info() {
    CHECK_EQ(Config::hide_login_info({"-u", "bob", "-p", "secret", "url"}),
             (std::vector<std::string>{"-u", "PRIVATE", "-p", "PRIVATE", "url"}));
    CHECK_EQ(Config::hide_login_info({"--username=bob", "--password=hunter2"}),
             (std::vector<std::string>{"--username=PRIVATE", "--password=PRIVATE"}));
    // '--password=' (empty value) does not match the =.+ regex
    CHECK_EQ(Config::hide_login_info({"--password="}),
             (std::vector<std::string>{"--password="}));
    // trailing private option with no following arg is left alone
    CHECK_EQ(Config::hide_login_info({"-p"}), (std::vector<std::string>{"-p"}));
    // non-private options are untouched
    CHECK_EQ(Config::hide_login_info({"-f", "mp4"}),
             (std::vector<std::string>{"-f", "mp4"}));
}

// --- help --------------------------------------------------------------------
static void test_help() {
    OptionParser p = make_parser();
    std::string help = p.format_help();
    CHECK(contains(help, "Usage: yt-dlp [OPTIONS] URL [URL...]"));
    CHECK(contains(help, "--format FORMAT"));
    CHECK(contains(help, "Preset Aliases:"));
    CHECK(contains(help, "-t mp3"));
    CHECK(contains(help, "See full documentation at  "
                         "https://github.com/yt-dlp/yt-dlp#readme"));
    // suppressed options are hidden
    CHECK(!contains(help, "--sponskrub-location"));
    // --help via parse_opts prints help and raises HelpExit
    ParseOptsParams params;
    params.override_args = std::vector<std::string>{"--help"};
    params.ignore_config_files = true;
    std::ostringstream sink;
    params.out = &sink;
    bool help_exit = false;
    try {
        (void)parse_opts(params);
    } catch (const HelpExit&) {
        help_exit = true;
    }
    CHECK(help_exit);
    CHECK(contains(sink.str(), "Preset Aliases:"));
}

// --- Config (test_config.py port) -------------------------------------------
// ENVIRON_DEFAULTS from test_config.py (Linux: lowercase 'appdata' unset).
static Env test_env_with(const std::map<std::string, std::string>& overrides) {
    std::map<std::string, std::string> vars = {
        {"HOME", "/home/test"},
        {"XDG_CONFIG_HOME", "/_xdg_config_home/"},
        {"USERPROFILE", "C:/Users/testing/"},
        {"APPDATA", "C:/Users/testing/AppData/Roaming/"},
        {"HOMEDRIVE", "C:/"},
        {"HOMEPATH", "Users/testing/"},
    };
    for (const auto& [k, v] : overrides) {
        if (v == "\x01<unset>") vars.erase(k);
        else vars[k] = v;
    }
    return Env::from_map(vars);
}
static std::string join_path_test(const std::string& a, const std::string& b) {
    if (b.empty()) return a;
    if (!b.empty() && b[0] == '/') return b;
    if (a.empty()) return b;
    std::string r = a;
    while (!r.empty() && r.back() == '/') r.pop_back();
    return r + "/" + b;
}
static std::vector<std::string> dir_candidates(const std::string& dir) {
    size_t pos = dir.rfind('/');
    std::string head = pos == std::string::npos ? "" : dir.substr(0, pos);
    std::string tail = pos == std::string::npos ? dir : dir.substr(pos + 1);
    std::vector<std::string> out;
    out.push_back(join_path_test(head, "yt-dlp.conf"));
    if (!tail.empty() && tail[0] == '.')
        out.push_back(join_path_test(head, "yt-dlp.conf.txt"));
    out.push_back(join_path_test(dir, "config"));
    out.push_back(join_path_test(dir, "config.txt"));
    return out;
}
// _generate_expected_groups, computed from the same Env helpers.
static std::vector<std::vector<std::string>> expected_groups(const Env& env,
                                                             const std::string& exe_dir) {
    std::vector<std::vector<std::string>> g;
    g.push_back({join_path_test(exe_dir, "yt-dlp.conf")});  // Portable
    g.push_back({"yt-dlp.conf"});                          // Home
    std::vector<std::string> user;
    for (const auto& dir : get_user_config_dirs("yt-dlp", env))
        for (const auto& c : dir_candidates(dir)) user.push_back(c);
    g.push_back(user);
    std::vector<std::string> sys;
    for (const auto& dir : get_system_config_dirs("yt-dlp"))
        for (const auto& c : dir_candidates(dir)) sys.push_back(c);
    g.push_back(sys);
    return g;
}
static std::vector<std::string> flat_groups(
    const std::vector<std::vector<std::string>>& g) {
    std::vector<std::string> out;
    for (const auto& grp : g)
        out.insert(out.end(), grp.begin(), grp.end());
    return out;
}
static std::string outtmpl_default(const Values& opts) {
    OptValue t = opts.get("outtmpl");
    if (!t.is_dict()) return "<not-a-dict>";
    return dict_str(t, "default");
}
struct ConfigProbe {
    std::vector<std::string> paths;
    ParseOptsResult result;
};
static ConfigProbe run_parse_opts(
    const std::vector<std::string>& override_args,
    const std::function<std::optional<std::vector<std::string>>(const std::string&)>& read_file,
    const Env& env = test_env_with({})) {
    ParseOptsParams params;
    params.override_args = override_args;
    params.ignore_config_files = false;
    params.env = env;
    params.read_file = read_file;
    params.executable_path = "/some/bin/yt-dlp";
    std::ostringstream sink;
    params.out = &sink;
    ConfigProbe probe;
    // the fake read_file records every probed path
    auto wrapped = [&](const std::string& path)
        -> std::optional<std::vector<std::string>> {
        probe.paths.push_back(path);
        return read_file(path);
    };
    params.read_file = wrapped;
    probe.result = parse_opts(params);
    return probe;
}

static void test_config_grouping() {
    Env env = test_env_with({});
    auto groups = expected_groups(env, "/some/bin");
    // hardcoded flat expectation mirrors test_config.py ENVIRON_DEFAULTS
    CHECK_EQ(flat_groups(groups),
             (std::vector<std::string>{
                 "/some/bin/yt-dlp.conf", "yt-dlp.conf",
                 "/_xdg_config_home/yt-dlp.conf", "/_xdg_config_home/yt-dlp/config",
                 "/_xdg_config_home/yt-dlp/config.txt", "/home/test/yt-dlp.conf",
                 "/home/test/yt-dlp.conf.txt", "/home/test/.yt-dlp/config",
                 "/home/test/.yt-dlp/config.txt", "/etc/yt-dlp.conf",
                 "/etc/yt-dlp/config", "/etc/yt-dlp/config.txt"}));
    auto flat = flat_groups(groups);
    for (size_t stop_idx = 0; stop_idx < flat.size(); ++stop_idx) {
        std::string stop = flat[stop_idx];
        // expected: each group probed up to (and including) the stop path
        // if it is in that group, else fully probed
        std::vector<std::string> expected;
        for (const auto& grp : groups) {
            bool in_group = std::find(grp.begin(), grp.end(), stop) != grp.end();
            for (const auto& p : grp) {
                expected.push_back(p);
                if (in_group && p == stop) break;
            }
        }
        auto probe = run_parse_opts(
            {}, [&](const std::string& path) -> std::optional<std::vector<std::string>> {
                if (path == stop) return std::vector<std::string>{"-o", "1"};
                return std::nullopt;
            },
            env);
        CHECK_EQ(probe.paths, expected);
        CHECK_EQ(outtmpl_default(probe.result.opts), "1");
    }
}

static void test_config_early_exit() {
    Env env = test_env_with({});
    // 0: --ignore-config on the command line -> no reads at all
    {
        int reads = 0;
        auto probe = run_parse_opts(
            {"--ignore-config"},
            [&](const std::string&) -> std::optional<std::vector<std::string>> {
                ++reads;
                return std::nullopt;
            },
            env);
        CHECK_EQ(reads, 0);
        CHECK(probe.result.opts.get_bool("ignoreconfig"));
    }
    for (int allowed = 1; allowed <= 12; ++allowed) {
        int reads = 0;
        bool over_read = false;
        auto probe = run_parse_opts(
            {}, [&](const std::string&) -> std::optional<std::vector<std::string>> {
                ++reads;
                if (reads > allowed) over_read = true;
                if (reads == allowed)
                    return std::vector<std::string>{"--ignore-config"};
                return std::nullopt;
            },
            env);
        CHECK(!over_read);
        CHECK_EQ(reads, allowed);
        CHECK(probe.result.opts.get_bool("ignoreconfig"));
    }
}

static void test_config_override() {
    Env env = test_env_with({});
    // 0: -o pass on the command line beats -o fail in every file
    {
        int index = 0;
        auto probe = run_parse_opts(
            {"-o", "pass"},
            [&](const std::string&) -> std::optional<std::vector<std::string>> {
                ++index;
                return std::vector<std::string>{"-o", "fail"};
            },
            env);
        CHECK_EQ(outtmpl_default(probe.result.opts), "pass");
    }
    for (int start = 1; start <= 12; ++start) {
        int index = 0;
        auto probe = run_parse_opts(
            {}, [&](const std::string&) -> std::optional<std::vector<std::string>> {
                ++index;
                if (index > start)
                    return std::vector<std::string>{"-o", "fail"};
                if (index == start)
                    return std::vector<std::string>{"-o", "pass"};
                return std::nullopt;  // files before start do not exist
            },
            env);
        CHECK_EQ(outtmpl_default(probe.result.opts), "pass");
    }
}

static void test_config_all_environ_values() {
    // mirrors test_config_all_environ_values: each var in
    // (None, '', '.', value or '/some/dir'), grouping re-checked each time
    const std::vector<std::pair<std::string, std::string>> defaults = {
        {"HOME", "/home/test"},
        {"XDG_CONFIG_HOME", "/_xdg_config_home/"},
        {"USERPROFILE", "C:/Users/testing/"},
        {"APPDATA", "C:/Users/testing/AppData/Roaming/"},
        {"HOMEDRIVE", "C:/"},
        {"HOMEPATH", "Users/testing/"},
    };
    for (const auto& [name, value] : defaults) {
        for (const auto& new_value :
             {std::string("\x01<unset>"), std::string(""), std::string("."),
              value, std::string("/some/dir")}) {
            Env env = test_env_with({{name, new_value}});
            auto groups = expected_groups(env, "/some/bin");
            auto flat = flat_groups(groups);
            // grouping: stop at the first path of the User group
            std::string stop = groups[2][0];
            std::vector<std::string> expected;
            for (const auto& grp : groups) {
                bool in_group =
                    std::find(grp.begin(), grp.end(), stop) != grp.end();
                for (const auto& p : grp) {
                    expected.push_back(p);
                    if (in_group && p == stop) break;
                }
            }
            auto probe = run_parse_opts(
                {}, [&](const std::string& path)
                        -> std::optional<std::vector<std::string>> {
                    if (path == stop)
                        return std::vector<std::string>{"-o", "1"};
                    return std::nullopt;
                },
                env);
            CHECK_EQ(probe.paths, expected);
            CHECK_EQ(outtmpl_default(probe.result.opts), "1");
        }
    }
}

static void test_env_paths() {
    Env env = test_env_with({});
    CHECK_EQ(get_user_config_dirs("yt-dlp", env),
             (std::vector<std::string>{"/_xdg_config_home/yt-dlp",
                                        "/home/test/.yt-dlp"}));
    // empty XDG_CONFIG_HOME falls back to ~/.config
    Env env2 = test_env_with({{"XDG_CONFIG_HOME", ""}});
    CHECK_EQ(get_user_config_dirs("yt-dlp", env2),
             (std::vector<std::string>{"/home/test/.config/yt-dlp",
                                        "/home/test/.yt-dlp"}));
    // lowercase 'appdata' is honored (uppercase APPDATA is not, on Linux)
    Env env3 = test_env_with({{"appdata", "/app/data"}});
    CHECK_EQ(get_user_config_dirs("yt-dlp", env3),
             (std::vector<std::string>{"/_xdg_config_home/yt-dlp",
                                        "/app/data/yt-dlp", "/home/test/.yt-dlp"}));
    CHECK_EQ(get_system_config_dirs("yt-dlp"),
             (std::vector<std::string>{"/etc/yt-dlp"}));
    CHECK_EQ(get_executable_path(env, "/some/bin/yt-dlp"), "/some/bin");
}

int main() {
    test_table();
    test_parse_basic();
    test_callbacks();
    test_hide_login_info();
    test_help();
    test_config_grouping();
    test_config_early_exit();
    test_config_override();
    test_config_all_environ_values();
    test_env_paths();
    return test_finish("test_options");
}
