// Tests for postprocessor/common.py helpers, exec.py,
// movefilesafterdownload.py and xattrpp.py.
// Python oracle: test/test_postprocessors.py::TestExec (parse_cmd) and
// the modules' own behaviour (no dedicated Python tests for the other two).
#include "test_common.hpp"

#include <filesystem>
#include <fstream>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>

#include "infodict.hpp"
#include "pp_exec.hpp"
#include "pp_movefiles.hpp"
#include "pp_xattr.hpp"

namespace fs = std::filesystem;
using namespace ytdlp;

namespace {

// Fake PpYdl whose prepare_outtmpl mimics YoutubeDL for the parse_cmd cases:
// '%(filepath)q' expands to the shell-quoted filepath, anything else has
// no replacements.
PpYdl make_fake_ydl() {
    PpYdl ydl;
    ydl.prepare_outtmpl = [](const std::string& cmd, const Value& info, bool) {
        std::map<std::string, std::string> dict;
        if (cmd.find("%(filepath)q") != std::string::npos) {
            dict["filepath"] = shell_quote({info.get_string("filepath")});
        }
        return std::make_pair(cmd, dict);
    };
    ydl.escape_outtmpl = [](const std::string& t) { return t; };
    return ydl;
}

std::string tmpdir(const std::string& name) {
    fs::path d = fs::temp_directory_path() / ("ytdlp_pp_test_" + name);
    std::error_code ec;
    fs::remove_all(d, ec);
    fs::create_directories(d);
    return d.string();
}

void write_file(const std::string& path, const std::string& content) {
    std::ofstream out(path, std::ios::binary);
    out << content;
}

std::string read_xattr(const std::string& path, const std::string& key) {
    char buf[8192];
    ssize_t n = ::getxattr(path.c_str(), key.c_str(), buf, sizeof buf);
    if (n < 0) return std::string("\x01<missing>");
    return std::string(buf, static_cast<size_t>(n));
}

}  // namespace

int main() {
    // ---- Value / JSON ----
    Value v = parse_json(R"({"a": [1, 2.5, "x", true, null], "b": {"c": "d"}})");
    CHECK(v.find("a")->as_array().size() == 5);
    CHECK(v.find("a")->as_array()[1].as_number() == 2.5);
    CHECK(v.find("b")->find("c")->as_string() == "d");
    CHECK(parse_json("\"a\\u00e9\"").as_string() == "a\xc3\xa9");
    CHECK(parse_json("[1,2]").dump() == "[1,2]");
    CHECK(Value::object({{"x", Value(1)}}).dump() == "{\"x\":1}");
    CHECK_THROWS(parse_json("{bad"));
    CHECK(Value("").truthy() == false);
    CHECK(Value(0).truthy() == false);
    CHECK(Value("x").truthy() == true);

    // ---- helpers ----
    CHECK_EQ(hyphenate_date("20261207"), "2026-12-07");
    CHECK_EQ(hyphenate_date("2026-12-07"), "2026-12-07");
    CHECK_EQ(hyphenate_date("notadate"), "notadate");
    CHECK_EQ(shell_quote({"echo", "file name"}), "echo 'file name'");
    CHECK_EQ(shell_quote({"echo"}), "echo");
    CHECK_EQ(shell_quote({""}), "''");
    // Python shlex.quote style for embedded quotes.
    CHECK_EQ(shell_quote({"it's"}), "'it'\"'\"'s'");
    CHECK_EQ(prepend_extension("dir/file.mp4", "temp"), "dir/file.temp.mp4");
    CHECK_EQ(prepend_extension("file", "temp"), "file.temp");
    CHECK(ordered_set({"a", "b", "a", "c", "b"}) == std::vector<std::string>({"a", "b", "c"}));
    CHECK_EQ(sha256_hex("abc"),
             "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    // cli_configuration_args: dict form, key lookup is case-insensitive,
    // list form returns as-is when use_compat.
    CHECK(cli_configuration_args(Value::object({{"ffmpeg", Value::array({Value("-x")})}}),
                                 {{"ffmpeg"}}, {}) == std::vector<std::string>({"-x"}));
    CHECK(cli_configuration_args(Value::array({Value("-y")}), {{"ffmpeg"}}, {}) ==
          std::vector<std::string>({"-y"}));
    CHECK(cli_configuration_args(Value(), {{"ffmpeg"}}, {"-d"}) ==
          std::vector<std::string>({"-d"}));

    // ---- ExecPP::parse_cmd (Python TestExec.test_parse_cmd) ----
    {
        PpYdl ydl = make_fake_ydl();
        ExecPP pp(&ydl, {});
        Value info = Value::object({{"filepath", Value("file name")}});
        std::string cmd = "echo " + shell_quote({"file name"});
        CHECK_EQ(pp.parse_cmd("echo", info), cmd);
        CHECK_EQ(pp.parse_cmd("echo {}", info), cmd);
        CHECK_EQ(pp.parse_cmd("echo %(filepath)q", info), cmd);
        CHECK_EQ(pp.pp_key(), "Exec");
    }

    // ---- ExecPP::run with injected runner ----
    {
        PpYdl ydl = make_fake_ydl();
        std::vector<std::string> seen;
        ExecPP pp(&ydl, {"echo", "echo {}"}, [&](const std::string& c) {
            seen.push_back(c);
            return 0;
        });
        Value info = Value::object({{"filepath", Value("file name")}});
        auto [files, out] = pp.run_wrapped(std::move(info));
        CHECK(files.empty());
        CHECK_EQ(seen.size(), 2u);
        CHECK_EQ(seen[0], "echo 'file name'");
        CHECK_EQ(seen[1], "echo 'file name'");
        CHECK_EQ(out.get_string("filepath"), "file name");
    }
    {
        PpYdl ydl = make_fake_ydl();
        ExecPP pp(&ydl, {"false"}, [](const std::string&) { return 3; });
        Value info = Value::object({{"filepath", Value("f")}});
        CHECK_THROWS(pp.run_wrapped(std::move(info)));
    }

    // ---- run_wrapped hooks: started / finished ----
    {
        PpYdl ydl;
        std::vector<std::string> statuses;
        ExecPP pp(&ydl, {});
        pp.add_progress_hook([&](const Value& s) {
            statuses.push_back(s.get_string("status"));
            CHECK_EQ(s.get_string("postprocessor"), "Exec");
        });
        pp.run_wrapped(Value::object({{"filepath", Value("f")}}));
        CHECK(statuses == std::vector<std::string>({"started", "finished"}));
    }

    // ---- MoveFilesAfterDownloadPP ----
    {
        std::string dir = tmpdir("move");
        std::string tmpd = dir + "/tmp";
        std::string find = dir + "/final";
        fs::create_directories(tmpd);
        write_file(tmpd + "/a.mp4", "data");
        write_file(tmpd + "/a.info.json", "{}");
        PpYdl ydl;
        MoveFilesAfterDownloadPP pp(&ydl, true);
        CHECK_EQ(pp.pp_key(), "MoveFiles");
        Value info = Value::object({
            {"filepath", Value(tmpd + "/a.mp4")},
            {"__finaldir", Value(find)},
            {"__files_to_move", Value::object({{tmpd + "/a.info.json", Value("")}})},
        });
        auto [files, out] = pp.run_wrapped(std::move(info));
        CHECK(files.empty());
        CHECK(fs::exists(find + "/a.mp4"));
        CHECK(fs::exists(find + "/a.info.json"));
        CHECK(!fs::exists(tmpd + "/a.mp4"));
        CHECK_EQ(out.get_string("filepath"), find + "/a.mp4");
        fs::remove_all(dir);
    }
    {
        // overwrites=false: existing destination is kept, warning emitted.
        std::string dir = tmpdir("move2");
        std::string tmpd = dir + "/tmp";
        std::string find = dir + "/final";
        fs::create_directories(tmpd);
        fs::create_directories(find);
        write_file(tmpd + "/a.mp4", "new");
        write_file(find + "/a.mp4", "old");
        PpYdl ydl;
        ydl.params = Value::object({{"overwrites", Value(false)}});
        std::vector<std::string> warns;
        ydl.report_warning = [&](const std::string& m) { warns.push_back(m); };
        MoveFilesAfterDownloadPP pp(&ydl, false);
        Value info = Value::object({
            {"filepath", Value(tmpd + "/a.mp4")},
            {"__finaldir", Value(find)},
            {"__files_to_move",
             Value::object({{tmpd + "/a.mp4", Value(find + "/a.mp4")}})},
        });
        pp.run_wrapped(std::move(info));
        CHECK_EQ(read_xattr(find + "/a.mp4", "user.x"), "\x01<missing>");  // untouched file
        std::ifstream in(find + "/a.mp4");
        std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        CHECK_EQ(content, "old");
        CHECK(!warns.empty());
        CHECK(fs::exists(tmpd + "/a.mp4"));
        fs::remove_all(dir);
    }

    // ---- XAttrMetadataPP ----
    {
        std::string dir = tmpdir("xattr");
        std::string file = dir + "/v.mp4";
        write_file(file, "data");
        PpYdl ydl;
        XAttrMetadataPP pp(&ydl);
        CHECK_EQ(pp.pp_key(), "XAttrMetadata");
        Value info = Value::object({
            {"filepath", Value(file)},
            {"webpage_url", Value("https://example.com/watch?v=1")},
            {"title", Value("My Title")},
            {"upload_date", Value("20261207")},
            {"uploader", Value("SomeOne")},
            {"format", Value("mp4")},
            {"description", Value("desc here")},
        });
        pp.run_wrapped(std::move(info));
        CHECK_EQ(read_xattr(file, "user.xdg.referrer.url"), "https://example.com/watch?v=1");
        CHECK_EQ(read_xattr(file, "user.dublincore.title"), "My Title");
        CHECK_EQ(read_xattr(file, "user.dublincore.date"), "2026-12-07");
        CHECK_EQ(read_xattr(file, "user.dublincore.contributor"), "SomeOne");
        CHECK_EQ(read_xattr(file, "user.dublincore.format"), "mp4");
        CHECK_EQ(read_xattr(file, "user.dublincore.description"), "desc here");
        // Apple key is darwin-only: must not be written on Linux.
        CHECK_EQ(read_xattr(file, "com.apple.metadata:kMDItemWhereFroms"), "\x01<missing>");
        fs::remove_all(dir);
    }

    return test_finish("postprocessor");
}
