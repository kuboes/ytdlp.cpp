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

    return test_finish("youtubedl");
}
