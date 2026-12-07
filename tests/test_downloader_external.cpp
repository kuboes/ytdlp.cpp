// Tests for downloader/external.py.
// Python oracle: test/test_downloader_external.py (command builders)
// + the module's own behaviour.  All external processes go through a
// fake ProcessRunner; no real binary is ever invoked.
#include "test_common.hpp"

#include <filesystem>
#include <fstream>

#include "downloader_external.hpp"

namespace fs = std::filesystem;
using namespace ytdlp;

namespace {

std::string tmpdir(const std::string& name) {
    fs::path d = fs::temp_directory_path() / ("ytdlp_external_test_" + name);
    std::error_code ec;
    fs::remove_all(d, ec);
    fs::create_directories(d);
    return d.string();
}

void write_file(const std::string& path, const std::string& content) {
    std::ofstream out(path, std::ios::binary);
    out << content;
}

std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

bool has_arg(const std::vector<std::string>& argv, const std::string& want) {
    return std::find(argv.begin(), argv.end(), want) != argv.end();
}

bool has_pair(const std::vector<std::string>& argv, const std::string& a, const std::string& b) {
    for (size_t i = 0; i + 1 < argv.size(); ++i) {
        if (argv[i] == a && argv[i + 1] == b) return true;
    }
    return false;
}

std::string strip_file_prefix(std::string s) {
    if (s.rfind("file:", 0) == 0) return s.substr(5);
    return s;
}

struct FakeRunner {
    std::vector<std::vector<std::string>> calls;
    std::string curl_version_out = "curl 8.5.0 (x86_64-pc-linux-gnu) libcurl/8.5.0\n";
    std::string ffmpeg_bsfs =
        "ffmpeg version 6.1.1\n  libavformat    60. 16.100 / 60. 16.100\n"
        "Bitstream filters:\n aac_adtstoasc\n setts\n";
    bool make_fragments = false;
    int returncode = 0;

    ProcessResult operator()(const std::vector<std::string>& argv, const ProcessOptions& opts) {
        calls.push_back(argv);
        ProcessResult r;
        if (argv.empty()) {
            r.returncode = -1;
            return r;
        }
        const std::string& exe = argv[0];
        if (exe == "curl" && has_arg(argv, "-V")) {
            r.stdout_text = curl_version_out;
            return r;
        }
        if (exe == "ffmpeg" && has_arg(argv, "-bsfs")) {
            r.stdout_text = ffmpeg_bsfs;
            return r;
        }
        if (exe == "ffprobe" && has_arg(argv, "-bsfs")) {
            r.stdout_text = "ffprobe version 6.1.1\n";
            return r;
        }
        if (exe == "missing-ffmpeg" || exe == "missing-ffprobe") {
            r.returncode = -1;
            return r;
        }
        // Conversion run: create the output file.
        r.returncode = returncode;
        std::string out_file;
        for (size_t i = 0; i + 1 < argv.size(); ++i) {
            if (argv[i] == "-o" || argv[i] == "-O" || argv[i] == "--output") {
                out_file = argv[i + 1];
            }
        }
        if (out_file.empty()) {
            // aria2c: --dir + --out
            std::string dir, out;
            for (size_t i = 0; i + 1 < argv.size(); ++i) {
                if (argv[i] == "--dir") dir = argv[i + 1];
                if (argv[i] == "--out") out = argv[i + 1];
            }
            if (!out.empty()) out_file = dir + out;
        }
        if (out_file.empty() && !argv.empty()) {
            // ffmpeg: last arg is the output (file: prefixed).
            out_file = strip_file_prefix(argv.back());
            if (!out_file.empty() && out_file[0] == '-') out_file.clear();
        }
        if (!out_file.empty() && returncode == 0) {
            write_file(out_file, "fake-output");
        }
        if (make_fragments && !out_file.empty()) {
            write_file(out_file + "-Frag0", "frag0;");
            write_file(out_file + "-Frag1", "frag1;");
        }
        (void)opts;
        return r;
    }

    ProcessRunner as_runner() {
        return [this](const std::vector<std::string>& a, const ProcessOptions& o) {
            return (*this)(a, o);
        };
    }
};

Value base_info(const std::string& url, const std::string& protocol = "http") {
    return Value::object({
        {"url", Value(url)},
        {"protocol", Value(protocol)},
        {"ext", Value("mp4")},
    });
}

std::shared_ptr<YoutubeDLCookieJar> jar_with_cookie() {
    auto jar = std::make_shared<YoutubeDLCookieJar>();
    Cookie c;
    c.name = "session";
    c.value = "abc";
    c.domain = "example.com";
    c.domain_specified = true;
    c.path = "/";
    jar->set_cookie(c);
    return jar;
}

}  // namespace

int main() {
    {
        // Registry helpers.
        auto names = list_external_downloaders();
        CHECK_EQ(names.size(), 5u);
        CHECK_EQ(names[0], "aria2c");
        CHECK_EQ(names[4], "httpie");
        CHECK_EQ(get_external_downloader_name("curl").value_or(""), "curl");
        CHECK_EQ(get_external_downloader_name("/usr/bin/wget").value_or(""), "wget");
        CHECK_EQ(get_external_downloader_name("http").value_or(""), "httpie");
        CHECK_EQ(get_external_downloader_name("aria2c").value_or(""), "aria2c");
        CHECK_EQ(get_external_downloader_name("ffmpeg").value_or(""), "ffmpeg");
        CHECK_EQ(get_external_downloader_name("my-curl-thing").value_or(""), "curl");
        CHECK(!get_external_downloader_name("unknown-tool"));
    }
    {
        // CurlFD version probe.
        FakeRunner fake;
        CurlFD fd(YdlHooks(), Value::object({}), nullptr, fake.as_runner());
        std::string path = fd.available_with_runner(fake.as_runner());
        CHECK_EQ(path, "curl");
        CHECK(fd.curl_version() == std::make_tuple(8, 5));
        fake.curl_version_out = "curl 7.58.0 (x86_64-pc-linux-gnu) libcurl/7.58.0\n";
        CurlFD fd2(YdlHooks(), Value::object({}), nullptr, fake.as_runner());
        fd2.available_with_runner(fake.as_runner());
        CHECK(fd2.curl_version() == std::make_tuple(7, 58));
    }
    {
        // CurlFD make_cmd (new curl: stdin cookies).
        FakeRunner fake;
        CurlFD fd(YdlHooks(), Value::object({}), nullptr, fake.as_runner());
        fd.available_with_runner(fake.as_runner());
        Value params = Value::object({
            {"retries", Value(3.0)},
            {"continuedl", Value(true)},
            {"ratelimit", Value(1000.0)},
        });
        CurlFD fd2(YdlHooks(), params, nullptr, fake.as_runner());
        fd2.available_with_runner(fake.as_runner());
        Value info = base_info("https://example.com/v.mp4");
        info.set("http_headers",
                 Value::object({{"User-Agent", Value("test-agent")}}));
        auto cmd = fd2.make_cmd("/tmp/out.mp4", info);
        CHECK_EQ(cmd[0], "curl");
        CHECK(has_arg(cmd, "--location"));
        CHECK(has_pair(cmd, "-o", "/tmp/out.mp4"));
        CHECK(has_arg(cmd, "--compressed"));
        CHECK(has_pair(cmd, "--cookie", "-"));
        CHECK(has_pair(cmd, "--header", "User-Agent: test-agent"));
        CHECK(has_pair(cmd, "--continue-at", "-"));
        CHECK(has_pair(cmd, "--retry", "3"));
        CHECK(has_pair(cmd, "--limit-rate", "1000"));
        CHECK_EQ(cmd.back(), "https://example.com/v.mp4");
    }
    {
        // CurlFD make_cmd (old curl: cookies file).
        std::string dir = tmpdir("curl_old");
        FakeRunner fake;
        fake.curl_version_out = "curl 7.58.0 (x86_64-pc-linux-gnu) libcurl/7.58.0\n";
        auto jar = jar_with_cookie();
        CurlFD fd(YdlHooks(), Value::object({}), nullptr, fake.as_runner(), jar);
        fd.available_with_runner(fake.as_runner());
        auto cmd = fd.make_cmd(dir + "/out.mp4", base_info("https://example.com/v.mp4"));
        CHECK(has_arg(cmd, "--cookie"));
        CHECK(!has_pair(cmd, "--cookie", "-"));
        // The cookies file was written to a temp file.
        std::string cookie_file;
        for (size_t i = 0; i + 1 < cmd.size(); ++i) {
            if (cmd[i] == "--cookie") cookie_file = cmd[i + 1];
        }
        CHECK(!cookie_file.empty());
        // /dev/fd/0 is a symlink on Linux (stdin is a pipe here), so the
        // fd branch is taken -- never read it, it blocks on stdin.
        if (cookie_file != "/dev/fd/0") {
            CHECK(fs::exists(cookie_file));
            CHECK(read_file(cookie_file).find("session") != std::string::npos);
        }
    }
    {
        // CurlFD call_process (new curl): cookies via stdin.
        FakeRunner fake;
        auto jar = jar_with_cookie();
        CurlFD fd(YdlHooks(), Value::object({}), nullptr, fake.as_runner(), jar);
        fd.available_with_runner(fake.as_runner());
        Value info = base_info("https://example.com/v.mp4");
        auto cmd = fd.make_cmd("/tmp/out.mp4", info);
        ProcessOptions used_opts;
        FakeRunner spy;
        // Re-run with a capturing runner.
        ProcessRunner capturing = [&](const std::vector<std::string>& a, const ProcessOptions& o) {
            used_opts = o;
            return spy(a, o);
        };
        CurlFD fd2(YdlHooks(), Value::object({}), nullptr, capturing, jar);
        fd2.available_with_runner(capturing);
        fd2.call_process(cmd, info);
        CHECK(used_opts.stdin_data && used_opts.stdin_data->find("session") != std::string::npos);
    }
    {
        // AxelFD make_cmd: headers + Cookie header.
        FakeRunner fake;
        auto jar = jar_with_cookie();
        AxelFD fd(YdlHooks(), Value::object({}), nullptr, fake.as_runner(), jar);
        Value info = base_info("https://example.com/v.mp4");
        info.set("http_headers", Value::object({{"X-A", Value("1")}}));
        auto cmd = fd.make_cmd("/tmp/out.mp4", info);
        CHECK_EQ(cmd[0], "axel");
        CHECK(has_pair(cmd, "-o", "/tmp/out.mp4"));
        CHECK(has_pair(cmd, "-H", "X-A: 1"));
        CHECK(has_pair(cmd, "-H", "Cookie: session=abc"));
        CHECK(has_arg(cmd, "--max-redirect=0"));
    }
    {
        // WgetFD make_cmd.
        FakeRunner fake;
        auto jar = jar_with_cookie();
        jar->set_filename("/tmp/ytdlp_wget_cookies.txt");
        Value params = Value::object({
            {"retries", Value("inf")},
            {"proxy", Value("http://proxy:8080")},
            {"nocheckcertificate", Value(true)},
        });
        WgetFD fd(YdlHooks(), params, nullptr, fake.as_runner(), jar);
        Value info = base_info("https://example.com/v.mp4");
        auto cmd = fd.make_cmd("/tmp/out.mp4", info);
        CHECK_EQ(cmd[0], "wget");
        CHECK(has_pair(cmd, "-O", "/tmp/out.mp4"));
        CHECK(has_arg(cmd, "-nv"));
        CHECK(has_pair(cmd, "--load-cookies", "/tmp/ytdlp_wget_cookies.txt"));
        CHECK(has_pair(cmd, "--tries", "0"));
        CHECK(has_pair(cmd, "--execute", "http_proxy=http://proxy:8080"));
        CHECK(has_pair(cmd, "--execute", "https_proxy=http://proxy:8080"));
        CHECK(has_arg(cmd, "--no-check-certificate"));
    }
    {
        // Aria2cFD make_cmd + filename helper.
        CHECK_EQ(Aria2cFD::aria2c_filename("rel.mp4"), "./rel.mp4");
        CHECK_EQ(Aria2cFD::aria2c_filename("/abs/x.mp4"), "/abs/x.mp4");
        FakeRunner fake;
        auto jar = jar_with_cookie();
        jar->set_filename("/tmp/ytdlp_aria_cookies.txt");
        Aria2cFD fd(YdlHooks(), Value::object({}), nullptr, fake.as_runner(), jar);
        auto cmd = fd.make_cmd("/tmp/dl/out.mp4", base_info("https://example.com/v.mp4"));
        CHECK_EQ(cmd[0], "aria2c");
        CHECK(has_arg(cmd, "--no-conf"));
        CHECK(has_arg(cmd, "--load-cookies=/tmp/ytdlp_aria_cookies.txt"));
        CHECK(has_arg(cmd, "--allow-overwrite=true"));
        CHECK(has_pair(cmd, "--dir", "/tmp/dl/"));
        CHECK(has_pair(cmd, "--out", "./out.mp4"));
        CHECK_EQ(cmd.back(), "https://example.com/v.mp4");
    }
    {
        // HttpieFD make_cmd.
        FakeRunner fake;
        auto jar = jar_with_cookie();
        HttpieFD fd(YdlHooks(), Value::object({}), nullptr, fake.as_runner(), jar);
        Value info = base_info("https://example.com/v.mp4");
        info.set("http_headers", Value::object({{"X-A", Value("1")}}));
        auto cmd = fd.make_cmd("/tmp/out.mp4", info);
        CHECK_EQ(cmd[0], "http");
        CHECK(has_arg(cmd, "--download"));
        CHECK(has_pair(cmd, "--output", "/tmp/out.mp4"));
        CHECK(has_arg(cmd, "X-A:1"));
        CHECK(has_arg(cmd, "Cookie:session=abc"));
    }
    {
        // supports().
        FakeRunner fake;
        CurlFD fd(YdlHooks(), Value::object({}), nullptr, fake.as_runner());
        Value info = base_info("https://example.com/v.mp4");
        CHECK(fd.supports(info));
        info.set("to_stdout", Value(true));
        CHECK(!fd.supports(info));
        info.set("to_stdout", Value(false));
        info.set("protocol", Value("http+https"));
        CHECK(!fd.supports(info));
        info.set("protocol", Value("http"));
        info.set("hls_aes", Value::object({{"key", Value("x")}}));
        CHECK(!fd.supports(info));
        info.set("hls_aes", Value());
        info.set("protocol", Value("rtmp"));
        CHECK(!fd.supports(info));
    }
    {
        // real_download via curl: file lands, progress hook fires.
        std::string dir = tmpdir("real_curl");
        std::string file = dir + "/v.mp4";
        FakeRunner fake;
        CurlFD fd(YdlHooks(), Value::object({}), nullptr, fake.as_runner());
        fd.available_with_runner(fake.as_runner());
        std::vector<Value> statuses;
        fd.add_progress_hook([&](Value& s) { statuses.push_back(s); });
        bool ok = fd.real_download(file, base_info("https://example.com/v.mp4"));
        CHECK(ok);
        CHECK(fs::exists(file));
        CHECK_EQ(read_file(file), "fake-output");
        CHECK_EQ(statuses.size(), 1u);
        CHECK(statuses[0].get_string("status") == "finished");
        CHECK(statuses[0].get_number("downloaded_bytes", 0) == 11);
    }
    {
        // Fragments path: fake creates Frag files, they are reassembled.
        std::string dir = tmpdir("frags");
        std::string file = dir + "/v.mp4";
        FakeRunner fake;
        fake.make_fragments = true;
        CurlFD fd(YdlHooks(), Value::object({}), nullptr, fake.as_runner());
        fd.available_with_runner(fake.as_runner());
        Value info = base_info("https://example.com/v.mp4");
        info.set("fragments",
                 Value::array({
                     Value::object({{"url", Value("https://example.com/f0")}}),
                     Value::object({{"url", Value("https://example.com/f1")}}),
                 }));
        bool ok = fd.real_download(file, info);
        CHECK(ok);
        CHECK_EQ(read_file(file), "frag0;frag1;");
        CHECK(!fs::exists(file + ".part-Frag0"));
        CHECK(!fs::exists(file + ".part-Frag1"));
    }
    {
        // FFmpegFD ffmpeg_args: m3u8 -> mp4, maps, test size.
        FakeRunner fake;
        FFmpegFD fd(YdlHooks(), Value::object({}), nullptr, fake.as_runner());
        PpYdl ydl;
        FFmpegPostProcessor ffpp(&ydl, fake.as_runner());
        Value info = base_info("https://example.com/v.m3u8", "m3u8");
        info.set("requested_formats",
                 Value::array({
                     Value::object({{"url", Value("https://example.com/v.mp4")},
                                    {"protocol", Value("http")}}),
                     Value::object({{"url", Value("https://example.com/a.m4a")},
                                    {"protocol", Value("http")}}),
                 }));
        auto args = fd.ffmpeg_args("/tmp/out.mp4", info, ffpp);
        CHECK_EQ(args[0], "ffmpeg");
        CHECK(has_arg(args, "-y"));
        CHECK(has_arg(args, "-hide_banner"));
        CHECK(has_arg(args, "-c"));
        CHECK(has_arg(args, "copy"));
        CHECK(has_pair(args, "-map", "0:0"));
        CHECK(has_pair(args, "-map", "1:0"));
        CHECK(has_pair(args, "-f", "mp4"));
        CHECK_EQ(args.back(), "file:/tmp/out.mp4");
    }
    {
        // FFmpegFD ffmpeg_args: hls_use_mpegts -> mpegts; rtmp -> flv.
        FakeRunner fake;
        Value params = Value::object({{"hls_use_mpegts", Value(true)}});
        FFmpegFD fd(YdlHooks(), params, nullptr, fake.as_runner());
        PpYdl ydl;
        FFmpegPostProcessor ffpp(&ydl, fake.as_runner());
        Value info = base_info("https://example.com/v.m3u8", "m3u8");
        auto args = fd.ffmpeg_args("/tmp/out.mp4", info, ffpp);
        CHECK(has_pair(args, "-f", "mpegts"));

        FFmpegFD fd2(YdlHooks(), Value::object({}), nullptr, fake.as_runner());
        Value rtmp = base_info("rtmp://example.com/live", "rtmp");
        rtmp.set("url", Value("rtmp://example.com/live"));
        auto args2 = fd2.ffmpeg_args("/tmp/out.flv", rtmp, ffpp);
        CHECK(has_pair(args2, "-f", "flv"));
    }
    {
        // FFmpegFD can_merge_formats.
        FakeRunner fake;
        Value info = base_info("https://example.com/v.m3u8", "m3u8");
        info.set("requested_formats",
                 Value::array({Value::object({{"url", Value("https://example.com/v.mp4")}})}));
        CHECK(FFmpegFD::can_merge_formats(info, Value::object({}), fake.as_runner()));
        Value params = Value::object({{"allow_unplayable_formats", Value(true)}});
        CHECK(!FFmpegFD::can_merge_formats(info, params, fake.as_runner()));
        Value params2 = Value::object(
            {{"compat_opts", Value::array({Value("no-direct-merge")})}});
        CHECK(!FFmpegFD::can_merge_formats(info, params2, fake.as_runner()));
    }
    {
        // FFmpegFD call_downloader with no ffmpeg: error, -1.
        FakeRunner fake;
        fake.ffmpeg_bsfs = "";
        FFmpegFD fd(YdlHooks(), Value::object({}), nullptr, fake.as_runner());
        // Force the probe to fail: point ffmpeg_location at a missing dir.
        Value params = Value::object({{"ffmpeg_location", Value("/tmp/ytdlp_missing_ffmpeg_xyz")}});
        FFmpegFD fd2(YdlHooks(), params, nullptr, fake.as_runner());
        Value info = base_info("https://example.com/v.m3u8", "m3u8");
        int rc = fd2.call_downloader("/tmp/out.mp4", info);
        CHECK_EQ(rc, -1);
        (void)fd;
    }

    return test_finish("downloader_external");
}
