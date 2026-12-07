// Tests for youtubedl part 1 (reporting/output core + outtmpl pure
// helpers).  Oracle: yt_dlp/YoutubeDL.py + test/test_YoutubeDL.py
// (test_prepare_outtmpl_and_filename's validate cases).  Output is
// captured through injected sinks; nothing is printed for real.
#include <string>
#include <vector>

#include "test_common.hpp"
#include "utils_errors.hpp"
#include "youtubedl.hpp"

using namespace ytdlp;

namespace {

struct Captured {
    std::string out, err, screen;
    std::vector<std::string> log_debug, log_warning, log_error;
    YoutubeDL make(Value params = Value::object({})) {
        YdlSinks sinks;
        sinks.out = [this](const std::string& s) { out += s; };
        sinks.error = [this](const std::string& s) { err += s; };
        sinks.screen = [this](const std::string& s) { screen += s; };
        return YoutubeDL(std::move(params), std::move(sinks));
    }
};

Value params_with(std::initializer_list<std::pair<std::string, Value>> kv) {
    return Value::object(kv);
}

}  // namespace

int main() {
    // ---- to_screen / quiet / verbose ----
    {
        Captured c;
        auto ydl = c.make();
        ydl.to_screen("hello");
        CHECK_EQ(c.screen, "hello\n");
        ydl.to_screen("noeol", true);
        CHECK_EQ(c.screen, "hello\nnoeol");
    }
    {
        Captured c;
        auto ydl = c.make(params_with({{"quiet", Value(true)}}));
        ydl.to_screen("hidden");
        CHECK_EQ(c.screen, "");
        ydl.to_screen("shown", false, false);
        CHECK_EQ(c.screen, "shown\n");
    }
    {
        Captured c;
        auto ydl = c.make(params_with({{"quiet", Value(true)}, {"verbose", Value(true)}}));
        ydl.to_screen("verbose shows");
        CHECK_EQ(c.screen, "verbose shows\n");
    }
    {
        // only_once dedupes.
        Captured c;
        auto ydl = c.make();
        ydl.to_screen("once", false, std::nullopt, true);
        ydl.to_screen("once", false, std::nullopt, true);
        CHECK_EQ(c.screen, "once\n");
    }
    {
        // logger_debug sink takes over to_screen.
        Captured c;
        YdlSinks sinks;
        sinks.logger_debug = [&c](const std::string& s) { c.log_debug.push_back(s); };
        sinks.screen = [&c](const std::string& s) { c.screen += s; };
        YoutubeDL ydl(Value::object({}), std::move(sinks));
        ydl.to_screen("via logger");
        CHECK_EQ(c.screen, "");
        CHECK_EQ(c.log_debug.size(), (size_t)1);
        CHECK_EQ(c.log_debug[0], "via logger");
    }
    {
        Captured c;
        auto ydl = c.make();
        ydl.to_stdout("out line");
        CHECK_EQ(c.out, "out line\n");
        ydl.to_stderr("err line");
        CHECK_EQ(c.err, "err line\n");
    }

    // ---- write_debug ----
    {
        Captured c;
        auto ydl = c.make();
        ydl.write_debug("not verbose");
        CHECK_EQ(c.err, "");
        Captured c2;
        auto ydl2 = c2.make(params_with({{"verbose", Value(true)}}));
        ydl2.write_debug("debugged");
        CHECK_EQ(c2.err, "[debug] debugged\n");
    }

    // ---- report_warning ----
    {
        Captured c;
        auto ydl = c.make();
        ydl.report_warning("careful");
        CHECK_EQ(c.err, "WARNING: careful\n");
    }
    {
        Captured c;
        auto ydl = c.make(params_with({{"no_warnings", Value(true)}}));
        ydl.report_warning("silent");
        CHECK_EQ(c.err, "");
        Captured c2;
        auto ydl2 = c2.make(params_with({{"no_warnings", Value(true)}, {"verbose", Value(true)}}));
        ydl2.report_warning("loud");
        CHECK_EQ(c2.err, "[debug] WARNING: loud\n");
    }

    // ---- trouble / report_error / ignoreerrors ----
    {
        Captured c;
        auto ydl = c.make();
        CHECK_THROWS(ydl.report_error("boom"));
        CHECK_EQ(c.err, "ERROR: boom\n");
        CHECK_EQ(ydl.download_retcode(), 0);
    }
    {
        Captured c;
        auto ydl = c.make(params_with({{"ignoreerrors", Value(true)}}));
        ydl.report_error("ignored");
        CHECK_EQ(c.err, "ERROR: ignored\n");
        CHECK_EQ(ydl.download_retcode(), 1);
    }
    {
        Captured c;
        auto ydl = c.make();
        ydl.trouble(std::string("note"), std::nullopt, false);
        CHECK_EQ(c.err, "note\n");
        CHECK_EQ(ydl.download_retcode(), 0);
    }

    // ---- deprecation_warning (deduped, routed via report_error) ----
    {
        Captured c;
        auto ydl = c.make();
        ydl.deprecation_warning("old thing");
        ydl.deprecation_warning("old thing");
        CHECK(c.err.find("ERROR: old thing") != std::string::npos);
        CHECK(c.err.find("please report this issue") != std::string::npos);
        // Only one copy despite two calls.
        CHECK_EQ(c.err.find("old thing", c.err.find("old thing") + 1), std::string::npos);
    }
    {
        Captured c;
        auto ydl = c.make();
        ydl.deprecated_feature("ancient");
        CHECK(c.err.find("Deprecated Feature: ancient") != std::string::npos);
    }

    // ---- report_file_* ----
    {
        Captured c;
        auto ydl = c.make();
        ydl.report_file_already_downloaded("x.mp4");
        CHECK_EQ(c.screen, "[download] x.mp4 has already been downloaded\n");
        ydl.report_file_delete("y.mp4");
        CHECK_EQ(c.screen, "[download] x.mp4 has already been downloaded\nDeleting existing file y.mp4\n");
    }

    // ---- raise_no_formats ----
    {
        Captured c;
        auto ydl = c.make();
        Value info = Value::object({{"id", Value("abc")}, {"extractor", Value("test")}});
        bool threw = false;
        try {
            ydl.raise_no_formats(info);
        } catch (const ExtractorError& e) {
            threw = true;
            CHECK_EQ(std::string(e.what()), "No video formats found!");
            CHECK(!e.expected);
            CHECK_EQ(e.video_id.value_or(""), "abc");
        }
        CHECK(threw);
        // ignore_no_formats_error -> warning instead.
        Captured c2;
        auto ydl2 = c2.make(params_with({{"ignore_no_formats_error", Value(true)}}));
        ydl2.raise_no_formats(info);
        CHECK(c2.err.find("WARNING: No video formats found!") != std::string::npos);
        // DRM message.
        Value drm = Value::object({{"id", Value("abc")},
                                   {"extractor", Value("test")},
                                   {"_has_drm", Value(true)}});
        bool threw_drm = false;
        try {
            ydl.raise_no_formats(drm);
        } catch (const ExtractorError& e) {
            threw_drm = true;
            CHECK_EQ(std::string(e.what()), "This video is DRM protected");
            CHECK(e.expected);
        }
        CHECK(threw_drm);
    }

    // ---- hooks / close ----
    {
        Captured c;
        int closed = 0;
        bool saved = false;
        YdlSinks sinks;
        sinks.screen = [&c](const std::string& s) { c.screen += s; };
        sinks.error = [&c](const std::string& s) { c.err += s; };
        sinks.save_cookies = [&saved]() { saved = true; };
        YoutubeDL ydl(params_with({{"cookiefile", Value("/tmp/x.txt")}}), std::move(sinks));
        ydl.add_close_hook([&closed]() { ++closed; });
        ydl.add_progress_hook([](const Value&) {});
        CHECK_EQ(ydl.progress_hooks().size(), (size_t)1);
        ydl.close();
        CHECK_EQ(closed, 1);
        CHECK(saved);
    }

    // ---- catch_unsafe_extension_error ----
    {
        Captured c;
        auto ydl = c.make();
        auto r = catch_unsafe_extension_error(ydl, []() -> int { return 42; });
        CHECK(r.has_value());
        CHECK_EQ(*r, 42);
        // Python: report_error -> trouble raises DownloadError unless
        // ignoreerrors, so the decorator converts the unsafe-extension
        // error into a DownloadError.
        bool threw_dl = false;
        try {
            (void)catch_unsafe_extension_error(ydl, []() -> int {
                throw UnsafeExtensionError("xyz");
                return 0;
            });
        } catch (const DownloadError&) {
            threw_dl = true;
        }
        CHECK(threw_dl);
        CHECK(c.err.find("ERROR: The extracted extension ('xyz') is unusual") != std::string::npos);
    }
    {
        // With ignoreerrors the decorator swallows it and returns nullopt.
        Captured c;
        auto ydl = c.make(params_with({{"ignoreerrors", Value(true)}}));
        auto r2 = catch_unsafe_extension_error(ydl, []() -> int {
            throw UnsafeExtensionError("xyz");
            return 0;
        });
        CHECK(!r2.has_value());
        CHECK(c.err.find("ERROR: The extracted extension ('xyz') is unusual") != std::string::npos);
    }

    // ---- bug_reports_message ----
    {
        CHECK_EQ(bug_reports_message(";"),
                 "; please report this issue on  https://github.com/yt-dlp/yt-dlp/issues?q= , "
                 "filling out the appropriate issue template. Confirm you are on the latest "
                 "version using  yt-dlp -U");
        CHECK(bug_reports_message("").rfind("Please report", 0) == 0);
        CHECK_EQ(bug_reports_message(","),
                 ", please report this issue on  https://github.com/yt-dlp/yt-dlp/issues?q= , "
                 "filling out the appropriate issue template. Confirm you are on the latest "
                 "version using  yt-dlp -U");
    }

    // ---- escape_outtmpl (oracle: YoutubeDL.escape_outtmpl) ----
    {
        CHECK_EQ(YoutubeDL::escape_outtmpl("%"), "%%");
        CHECK_EQ(YoutubeDL::escape_outtmpl("%%"), "%%");
        CHECK_EQ(YoutubeDL::escape_outtmpl("%%%%"), "%%%%");
        CHECK_EQ(YoutubeDL::escape_outtmpl("%s"), "%%s");
        CHECK_EQ(YoutubeDL::escape_outtmpl("%%%s"), "%%%%s");
        CHECK_EQ(YoutubeDL::escape_outtmpl("%d"), "%%d");
        CHECK_EQ(YoutubeDL::escape_outtmpl("%abc%"), "%%abc%%");
        CHECK_EQ(YoutubeDL::escape_outtmpl("%%(width)06d.%(ext)s"), "%%(width)06d.%(ext)s");
        CHECK_EQ(YoutubeDL::escape_outtmpl("%%%(height)s"), "%%%(height)s");
        CHECK_EQ(YoutubeDL::escape_outtmpl("%(width)06d.%(ext)s"), "%(width)06d.%(ext)s");
        CHECK_EQ(YoutubeDL::escape_outtmpl("%(width)06d.%%(ext)s"), "%(width)06d.%%(ext)s");
        CHECK_EQ(YoutubeDL::escape_outtmpl("%(title)s [%(id)s].%(ext)s"),
                 "%(title)s [%(id)s].%(ext)s");
        CHECK_EQ(YoutubeDL::escape_outtmpl("no percents"), "no percents");
    }

    // ---- validate_outtmpl (oracle: YoutubeDL.validate_outtmpl) ----
    {
        CHECK(!YoutubeDL::validate_outtmpl("%").has_value());
        CHECK(!YoutubeDL::validate_outtmpl("%%").has_value());
        CHECK(!YoutubeDL::validate_outtmpl("%s").has_value());
        CHECK(!YoutubeDL::validate_outtmpl("%(title)s [%(id)s].%(ext)s").has_value());
        CHECK(!YoutubeDL::validate_outtmpl("%(invalid@tmpl|def)s").has_value());
        CHECK(!YoutubeDL::validate_outtmpl("%(..)s").has_value());
        CHECK(!YoutubeDL::validate_outtmpl("%(formats.{id)s").has_value());
        CHECK(!YoutubeDL::validate_outtmpl("%(playlist_index|)s").has_value());
        CHECK(!YoutubeDL::validate_outtmpl("%(autonumber+2)03d").has_value());
        CHECK(!YoutubeDL::validate_outtmpl("%%(width)06d.%(ext)s").has_value());
        auto err = YoutubeDL::validate_outtmpl("%(title)");
        CHECK(err.has_value());
        CHECK_EQ(*err, "incomplete format");
    }

    // ---- _parse_outtmpl / get_output_path ----
    {
        Captured c;
        auto ydl = c.make();
        ydl.parse_outtmpl_impl();
        const Value* ot = ydl.params.find("outtmpl");
        CHECK(ot && ot->is_object());
        const Value* d = ot->find("default");
        CHECK(d && d->is_string());
        CHECK_EQ(d->as_string(), "%(title)s [%(id)s].%(ext)s");
        // Existing values are kept.
        Captured c2;
        auto ydl2 = c2.make(params_with(
            {{"outtmpl", Value::object({{"default", Value("custom %(id)s")}})}}));
        ydl2.parse_outtmpl_impl();
        CHECK_EQ(ydl2.params.find("outtmpl")->find("default")->as_string(), "custom %(id)s");
        CHECK(ydl2.params.find("outtmpl")->find("chapter") != nullptr);
        // Non-dict outtmpl becomes {'default': ...}.
        Captured c3;
        auto ydl3 = c3.make(params_with({{"outtmpl", Value("plain")}}));
        ydl3.parse_outtmpl_impl();
        CHECK_EQ(ydl3.params.find("outtmpl")->find("default")->as_string(), "plain");
        // restrictfilenames sanitizes the default template.
        Captured c4;
        auto ydl4 = c4.make(params_with({{"restrictfilenames", Value(true)}}));
        ydl4.parse_outtmpl_impl();
        CHECK_EQ(ydl4.params.find("outtmpl")->find("default")->as_string(),
                 "%(title)s-[%(id)s].%(ext)s");
    }
    {
        Captured c;
        auto ydl = c.make(params_with(
            {{"paths", Value::object({{"home", Value("/tmp/home")}, {"temp", Value("tmp")}}) }}));
        CHECK_EQ(ydl.get_output_path(), "/tmp/home");
        CHECK_EQ(ydl.get_output_path("temp", "f.mp4"), "/tmp/home/tmp/f.mp4");
        CHECK_EQ(ydl.get_output_path("", "f.mp4"), "/tmp/home/f.mp4");
    }
    {
        // default_outtmpl / outtmpl_types tables.
        CHECK_EQ(YoutubeDL::default_outtmpl().at("default"), "%(title)s [%(id)s].%(ext)s");
        CHECK_EQ(YoutubeDL::outtmpl_types().at("infojson"), "info.json");
        CHECK_EQ(YoutubeDL::outtmpl_types().at("description"), "description");
    }

    // ---- outtmpl template engine (part 2) ----
    // Oracle: yt_dlp/YoutubeDL.py prepare_outtmpl / evaluate_outtmpl /
    // prepare_filename, checked against live Python (see README).
    {
        auto info = []() {
            return Value::object({
                {"id", Value("abc123")},
                {"title", Value("Hello World")},
                {"ext", Value("mp4")},
                {"duration", Value(3723)},
                {"height", Value(720)},
                {"width", Value(1280)},
                {"uploader", Value("Some One")},
                {"upload_date", Value("20240102")},
                {"view_count", Value(1234567)},
                {"formats",
                 Value::array({Value::object({{"format_id", Value("18")}, {"ext", Value("mp4")}}),
                               Value::object({{"format_id", Value("22")}, {"ext", Value("mp4")}})})},
            });
        };
        auto ev = [&](const std::string& tmpl, Value i, OuttmplOptions opts = OuttmplOptions()) {
            Captured c;
            auto ydl = c.make();
            return ydl.evaluate_outtmpl(tmpl, std::move(i), opts);
        };
        CHECK_EQ(ev("%(title)s [%(id)s].%(ext)s", info()), "Hello World [abc123].mp4");
        CHECK_EQ(ev("%(title)s-%(duration>%H-%M-%S)s.%(ext)s", info()), "Hello World-01-02-03.mp4");
        CHECK_EQ(ev("%(title)s-%(duration)s.%(ext)s", info()), "Hello World-3723.mp4");
        CHECK_EQ(ev("%(title|NA)s", info()), "Hello World");
        CHECK_EQ(ev("%(missing|fallback)s", info()), "fallback");
        CHECK_EQ(ev("%(missing,ext)s", info()), "mp4");
        CHECK_EQ(ev("%(title,missing)s", info()), "Hello World");
        CHECK_EQ(ev("%(view_count)D", info()), "1M");
        CHECK_EQ(ev("%(view_count)d", info()), "1234567");
        CHECK_EQ(ev("%(height)05d", info()), "00720");
        CHECK_EQ(ev("%(autonumber)03d", info()), "000");
        CHECK_EQ(ev("%(playlist_index)03d", info()), "NA");
        CHECK_EQ(ev("%(title).10s", info()), "Hello Worl");
        CHECK_EQ(ev("%(title)c", info()), "H");
        CHECK_EQ(ev("%(title)j", info()), "\"Hello World\"");
        CHECK_EQ(ev("%(title)q", info()), "'Hello World'");
        CHECK_EQ(ev("%(title)h", info()), "Hello World");
        CHECK_EQ(ev("%(formats.0.format_id)s", info()), "18");
        CHECK_EQ(ev("%(formats.1.format_id)s", info()), "22");
        CHECK_EQ(ev("%(duration+60)d", info()), "3783");
        CHECK_EQ(ev("%(duration-60)d", info()), "3663");
        CHECK_EQ(ev("%(-duration)d", info()), "-3723");
        CHECK_EQ(ev("%(duration+1.5)d", info()), "3724");
        CHECK_EQ(ev("%(duration*2)d", info()), "7446");
        CHECK_EQ(ev("%(duration/2)d", info()), "NA");
        CHECK_EQ(ev("%(1+duration)d", info()), "NA");
        CHECK_EQ(ev("%(duration+formats.0)s", info()), "NA");
        CHECK_EQ(ev("%(upload_date>%Y-%m-%d)s", info()), "2024-01-02");
        CHECK_EQ(ev("%(upload_date>%Y)s", info()), "2024");
        CHECK_EQ(ev("%(upload_date>%s)s", info()), "1704153600");
        CHECK_EQ(ev("%(upload_date>%%Y)s", info()), "%Y");
        CHECK_EQ(ev("%(title>foo)s", info()), "NA");
        CHECK_EQ(ev("%(title>%%Y)s", info()), "NA");
        CHECK_EQ(ev("%(title)S", info()), "Hello World");
        CHECK_EQ(ev("%(title)l", info()), "Hello World");
        CHECK_EQ(ev("%(formats)l", info()),
                 "{'format_id': '18', 'ext': 'mp4'}, {'format_id': '22', 'ext': 'mp4'}");
        CHECK_EQ(ev("%(formats)#l", info()),
                 "{'format_id': '18', 'ext': 'mp4'}\n{'format_id': '22', 'ext': 'mp4'}");
        CHECK_EQ(ev("%(title)U", info()), "Hello World");
        CHECK_EQ(ev("%(title)B", info()), "Hello World");
        CHECK_EQ(ev("%(duration_string)s", info()), "1:02:03");
        CHECK_EQ(ev("%(duration_string)s", info(), OuttmplOptions{true}), "1-02-03");
        CHECK_EQ(ev("%(title)s%(title)s", info()), "Hello WorldHello World");
        CHECK_EQ(ev("100%%%(title)s", info()), "100%Hello World");
        CHECK_EQ(ev("%(title)s%%(id)s", info()), "Hello World%(id)s");
        CHECK_EQ(ev("%(duration)08.3f", info()), "3723.000");
        CHECK_EQ(ev("%(duration)e", info()), "3.723000e+03");
        CHECK_EQ(ev("%(duration)g", info()), "3723");
        CHECK_EQ(ev("%(view_count)08.2f", info()), "1234567.00");
        CHECK_EQ(ev("%(title)#j", info()), "\"Hello World\"");
        CHECK_EQ(ev("%(formats)#j", info()),
                 "[\n    {\n        \"format_id\": \"18\",\n        \"ext\": \"mp4\"\n    },\n    {\n        \"format_id\": \"22\",\n        \"ext\": \"mp4\"\n    }\n]");
        CHECK_EQ(ev("%(title)+q", info()), "'Hello World'");
        CHECK_EQ(ev("%(title)#l", info()), "Hello World");
        CHECK_EQ(ev("%(duration)#D", info()), "3Ki");
        CHECK_EQ(ev("%(duration)D", info()), "3k");
        CHECK_EQ(ev("%(title|def with space)s", info()), "Hello World");
        CHECK_EQ(ev("%(missing&replaced: {0})s", info()), "NA");
        CHECK_EQ(ev("%(missing&{0!r})s", info()), "NA");
        CHECK_EQ(ev("%(title>{0})s", info()), "NA");
        CHECK_EQ(ev("%(formats.{format_id})s", info()), "{}");
        CHECK_EQ(ev("%(missing|a&b)s", info()), "a&b");
        CHECK_EQ(ev("%(missing|a,b)s", info()), "a,b");
        CHECK_EQ(ev("%(missing,a|b)s", info()), "b");
        CHECK_EQ(ev("%(missing|a|b)s", info()), "a|b");
        CHECK_EQ(ev("%(title,missing|fb)s", info()), "Hello World");
        CHECK_EQ(ev("%(title)D", info()), "None");
        CHECK_EQ(ev("%(missing)D", info()), "NA");
        CHECK_EQ(ev("%(duration)c", info()), "3");
        CHECK_EQ(ev("%(title).3s", info()), "Hel");
        CHECK_EQ(ev("%(title)10s", info()), "Hello World");
        // '0' is ignored for %s (space padding, like Python).
        CHECK_EQ(ev("%(title)020s", info()), "         Hello World");
        // '{}' auto-numbers to {0} in string.Formatter.
        CHECK_EQ(ev("%(title&{})s", info()), "Hello World");
        // Dict key on a list gives {}, then .0 on None gives nothing.
        CHECK_EQ(ev("%(formats.{format_id}.0)s", info()), "NA");
        CHECK_THROWS(ev("%(view_count),d", info()));  // KeyError beats ValueError
        CHECK_THROWS(ev("%(missing)", info()));
        // shlex quoting of embedded single quotes (Python '"'"' style).
        CHECK_EQ(ev("%(formats)#q", info()),
                 "'{'\"'\"'format_id'\"'\"': '\"'\"'18'\"'\"', '\"'\"'ext'\"'\"': "
                 "'\"'\"'mp4'\"'\"'}' '{'\"'\"'format_id'\"'\"': '\"'\"'22'\"'\"', "
                 "'\"'\"'ext'\"'\"': '\"'\"'mp4'\"'\"'}'");
        CHECK_EQ(ev("%(duration)05.1f", info()), "3723.0");
        CHECK_EQ(ev("%(title)05s", info()), "Hello World");
        CHECK_EQ(ev("%(missing&{0:>5})s", info()), "NA");
        CHECK_EQ(ev("%(title&{0:>5})s", info()), "Hello World");
        CHECK_EQ(ev("%(duration&{0:05d})s", info()), "03723");
        CHECK_EQ(ev("%(duration&{0})s", info()), "3723");
        CHECK_EQ(ev("%(title&{0!r})s", info()), "'Hello World'");
        CHECK_EQ(ev("%(title&{foo})s", info()), "NA");
        CHECK_EQ(ev("%(title&{{0}})s", info()), "{0}");
        CHECK_EQ(ev("%(formats.0:1)s", info()), "[{'format_id': '18', 'ext': 'mp4'}]");
        CHECK_EQ(ev("%(title.0:2)s", info()), "He");
        CHECK_EQ(ev("%(title.:2)s", info()), "He");
        CHECK_EQ(ev("%(title.1:)s", info()), "ello World");
        CHECK_EQ(ev("%(title.::2)s", info()), "HloWrd");
        CHECK_EQ(ev("%(title.-1)s", info()), "d");
        CHECK_EQ(ev("%(formats.0:2.format_id)s", info()), "['18', '22']");
        CHECK_EQ(ev("%(title,formats.0.format_id)s", info()), "Hello World");
        CHECK_EQ(ev("%(title\\,x)s", info()), "NA");
        CHECK_EQ(ev("%(missing|a\\,b)s", info()), "a\\,b");
        CHECK_EQ(ev("%(missing|NA)s", info()), "NA");
        // Fullwidth NFKC via +U; NFD (#U, no K) leaves text alone.
        CHECK_EQ(ev("%(title)+U", Value::object({{"title", Value("Ｈｅｌｌｏ　Ｗｏｒｌｄ")}})),
                 "Hello World");
        CHECK_EQ(ev("%(title)#U", Value::object({{"title", Value("Ｈｅｌｌｏ")}})), "Ｈｅｌｌｏ");
        // Slash sanitizer (sanitize=true, windowsfilenames unset -> the
        // filename branch is NOT taken; windowsfilenames must be False).
        CHECK_EQ(ev("%(title)s", Value::object({{"title", Value("a/b")}, {"ext", Value("mp4")}}),
                    OuttmplOptions{true}),
                 "a⧸b");
        CHECK_EQ(ev("%(title)r", info(), OuttmplOptions{true}), "'Hello World'");
        // %x on a float is a TypeError in Python (numbers are float()ed);
        // %-5 maths item is an IndexError; %U on a non-str is a TypeError.
        CHECK_THROWS(ev("%(duration)x", info()));
        CHECK_THROWS(ev("%(duration+-5)d", info()));
        CHECK_THROWS(ev("%(duration)U", info()));
        // %()s expands the whole info dict (epoch varies; spot-check).
        {
            std::string whole = ev("%()s", info());
            CHECK(whole.find("'id': 'abc123'") != std::string::npos);
            CHECK(whole.find("'duration_string': '1:02:03'") != std::string::npos);
            CHECK(whole.find("'resolution': '1280x720'") != std::string::npos);
        }
        // epoch setdefault: first call sets it, second call keeps it.
        {
            Captured c;
            auto ydl = c.make();
            Value i = info();
            (void)ydl.evaluate_outtmpl("%(title)s", i);
            const Value* e1 = i.find("epoch");
            CHECK(e1 && e1->is_number());
            (void)ydl.evaluate_outtmpl("%(title)s", i);
            CHECK_EQ(*i.find("epoch"), *e1);
        }
        // TMPL_DICT carries duration_string / autonumber.
        {
            Captured c;
            auto ydl = c.make();
            auto [tmpl, dict] = ydl.prepare_outtmpl("%(duration_string)s %(autonumber)s", info());
            std::string k1 = std::string("duration_string") + '\0' + "s";
            std::string k2 = std::string("autonumber") + '\0' + "s";
            CHECK(dict.find(k1) && dict.find(k1)->is_string());
            CHECK_EQ(dict.find(k1)->as_string(), "1:02:03");
            CHECK(dict.find(k2) && dict.find(k2)->is_number());
            CHECK_EQ((long long)dict.find(k2)->as_number(), 0LL);
            // NULs in the template: build the expected string explicitly
            // (a const char* literal would stop at the first NUL).
            std::string expected_tmpl =
                std::string("%(duration_string") + '\0' + "s)s %(autonumber" + '\0' + "s)05d";
            CHECK_EQ(tmpl, expected_tmpl);
        }
        // Field-size compat: %(autonumber)s -> 0Nd, size from params.
        {
            Captured c;
            auto ydl = c.make(params_with({{"autonumber_size", Value(3)}}));
            CHECK_EQ(ydl.evaluate_outtmpl("%(autonumber)s", info()), "000");
            Captured c2;
            auto ydl2 = c2.make();
            CHECK_EQ(ydl2.evaluate_outtmpl("%(autonumber)s", info()), "00000");
            Value pi = info();
            pi.set("playlist_index", Value(7));
            pi.set("__last_playlist_index", Value(42));
            CHECK_EQ(ydl2.evaluate_outtmpl("%(playlist_index)s", pi), "07");
            Value pa = info();
            pa.set("playlist_autonumber", Value(7));
            pa.set("n_entries", Value(123));
            CHECK_EQ(ydl2.evaluate_outtmpl("%(playlist_autonumber)s", pa), "007");
        }
        // _exec safety.
        {
            Captured c;
            auto ydl = c.make();
            auto [t, d] = ydl.prepare_outtmpl("%(title)q", info(), OuttmplOptions{false, true});
            CHECK_EQ(t, std::string("%(title") + '\0' + "q)s");
            CHECK_THROWS(ydl.prepare_outtmpl("%(title)s", info(), OuttmplOptions{false, true}));
            CHECK_THROWS(
                ydl.prepare_outtmpl("%(missing|a b)s", info(), OuttmplOptions{false, true}));
            bool msg_ok = false;
            try {
                ydl.prepare_outtmpl("%(title)s", info(), OuttmplOptions{false, true});
            } catch (const UnsafeExecExpansionError& e) {
                msg_ok = std::string(e.what()).find("Unsafe conversion(s) in exec command") !=
                         std::string::npos;
            }
            CHECK(msg_ok);
        }
    }
    // ---- percent_format (direct) ----
    {
        Value m = Value::object({{"a", Value(3)}, {"b", Value(3.14159)}, {"c", Value("Hello")}});
        CHECK_EQ(YoutubeDL::percent_format("%(a)05d", m), "00003");
        CHECK_EQ(YoutubeDL::percent_format("%(b).2f", m), "3.14");
        CHECK_EQ(YoutubeDL::percent_format("%(c).3s", m), "Hel");
        CHECK_EQ(YoutubeDL::percent_format("%(a)c", Value::object({{"a", Value(65)}})), "A");
        CHECK_EQ(YoutubeDL::percent_format("%(c)r", m), "'Hello'");
        CHECK_EQ(YoutubeDL::percent_format("%%", m), "%");
        CHECK_EQ(YoutubeDL::percent_format("%s", m), "{'a': 3, 'b': 3.14159, 'c': 'Hello'}");
        CHECK_THROWS(YoutubeDL::percent_format("%(zzz)s", m));
        CHECK_THROWS(YoutubeDL::percent_format("%(a)", m));
        CHECK_THROWS(YoutubeDL::percent_format("%(", m));
        CHECK_THROWS(YoutubeDL::percent_format("%(a)x", m));
        CHECK_THROWS(YoutubeDL::percent_format("%(a)z", m));
    }
    // ---- format_resolution / copy_infodict ----
    {
        CHECK_EQ(YoutubeDL::format_resolution(
                     Value::object({{"vcodec", Value("none")}, {"acodec", Value("mp3")}}))
                     .value_or(""),
                 "audio only");
        CHECK_EQ(YoutubeDL::format_resolution(
                     Value::object({{"width", Value(1280)}, {"height", Value(720)}}))
                     .value_or(""),
                 "1280x720");
        CHECK_EQ(YoutubeDL::format_resolution(Value::object({{"height", Value(720)}})).value_or(""),
                 "720p");
        CHECK_EQ(YoutubeDL::format_resolution(Value::object({{"width", Value(1280)}})).value_or(""),
                 "1280x?");
        CHECK_EQ(YoutubeDL::format_resolution(Value::object({{"resolution", Value("1080p")}}))
                     .value_or(""),
                 "1080p");
        CHECK_EQ(YoutubeDL::format_resolution(Value::object({})).value_or(""), "unknown");
        CHECK(!YoutubeDL::format_resolution(Value::object({}), std::nullopt).has_value());
        Value i = Value::object({{"id", Value("x")},
                                 {"__postprocessors", Value(1)},
                                 {"__pending_error", Value("e")}});
        Value copy = YoutubeDL::copy_infodict(i);
        CHECK(copy.find("id") != nullptr);
        CHECK(copy.find("__postprocessors") == nullptr);
        CHECK(copy.find("__pending_error") == nullptr);
        CHECK(i.find("__postprocessors") != nullptr);  // original untouched
    }
    // ---- prepare_filename ----
    {
        auto info = Value::object({{"id", Value("abc123")},
                                   {"title", Value("Hello World")},
                                   {"ext", Value("mp4")},
                                   {"duration", Value(3723)}});
        Captured c;
        auto ydl = c.make(params_with(
            {{"outtmpl", Value::object({{"default", Value("%(title)s [%(id)s].%(ext)s")}})}}));
        CHECK_EQ(ydl.prepare_filename(info), "Hello World [abc123].mp4");
        CHECK_EQ(ydl.prepare_filename(info, "infojson"), "Hello World [abc123].info.json");
        CHECK_EQ(ydl.prepare_filename(info, "temp"), "Hello World [abc123].mp4");
        CHECK_EQ(ydl.prepare_filename(info, "", std::optional<std::string>("%(id)s.%(ext)s")),
                 "abc123.mp4");
        // paths home is prepended.
        Captured c2;
        auto ydl2 = c2.make(params_with(
            {{"outtmpl", Value::object({{"default", Value("%(title)s [%(id)s].%(ext)s")}})},
             {"paths", Value::object({{"home", Value("/tmp/home")}})}}));
        CHECK_EQ(ydl2.prepare_filename(info), "/tmp/home/Hello World [abc123].mp4");
        // '-' passes through (stdout).
        Captured c3;
        auto ydl3 = c3.make(params_with(
            {{"outtmpl", Value::object({{"default", Value("-")}})}}));
        CHECK_EQ(ydl3.prepare_filename(info), "-");
        // final_ext swap on temp templates.
        Captured c4;
        auto ydl4 = c4.make(params_with(
            {{"outtmpl", Value::object({{"default", Value("%(title)s.%(ext)s")}})},
             {"final_ext", Value("webm")}}));
        CHECK_EQ(ydl4.prepare_filename(info, "temp"), "Hello World.mp4");
        Captured c5;
        auto ydl5 = c5.make(params_with(
            {{"outtmpl", Value::object({{"default", Value("%(title)s.webm")}})},
             {"final_ext", Value("webm")}}));
        CHECK_EQ(ydl5.prepare_filename(info, "temp"), "Hello World.mp4");
        // trim_file_name.
        Captured c6;
        auto ydl6 = c6.make(params_with(
            {{"outtmpl", Value::object({{"default", Value("%(title)s.%(ext)s")}})},
             {"trim_file_name", Value(5)}}));
        CHECK_EQ(ydl6.prepare_filename(info), "Hello.mp4");
        // Bad template: ValueError -> reported, empty filename.
        // (report_error raises unless ignoreerrors, like Python's trouble.)
        Captured c7;
        auto ydl7 = c7.make(params_with(
            {{"ignoreerrors", Value(true)},
             {"outtmpl", Value::object({{"default", Value("%(formats.{format_id}j")}})}}));
        CHECK_EQ(ydl7.prepare_filename(info), "");
        CHECK(c7.err.find("Error in output template") != std::string::npos);
        // Empty template -> '' for a named type, '' for default too.
        Captured c8;
        auto ydl8 = c8.make(
            params_with({{"outtmpl", Value::object({{"default", Value("")}})}}));
        CHECK_EQ(ydl8.prepare_filename(info), "");
        // warn: absolute path + paths.
        Captured c9;
        auto ydl9 = c9.make(params_with(
            {{"outtmpl", Value::object({{"default", Value("/abs/%(id)s.%(ext)s")}})},
             {"paths", Value::object({{"home", Value("/tmp/home")}})}}));
        (void)ydl9.prepare_filename(info, "", std::nullopt, true);
        CHECK(c9.err.find("--paths is ignored since an absolute path") != std::string::npos);
    }


    return test_finish("youtubedl");
}
