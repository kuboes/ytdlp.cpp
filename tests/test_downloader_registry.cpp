// Tests for downloader_registry (port of downloader/__init__.py) and
// determine_protocol.  All availability probes go through a fake
// ProcessRunner -- no real binaries are executed.
#include <string>
#include <vector>

#include "downloader_external.hpp"
#include "downloader_registry.hpp"
#include "test_common.hpp"
#include "utils_url.hpp"

using namespace ytdlp;

namespace {

const char* kFfmpegBanner =
    "ffmpeg version 6.0 Copyright (c) 2000-2023 the FFmpeg developers\n"
    "  configuration: --enable-gpl\n"
    "  libavutil      58.  2.100 / 58.  2.100\n"
    "  libavcodec     60.  3.100 / 60.  3.100\n"
    "  libavformat    60.  3.100 / 60.  3.100\n";

// Fake runner: curl -V -> version banner; ffmpeg -bsfs -> ffmpeg
// banner; everything else -> rc 0.  curl_missing makes curl -V fail.
struct FakeRunner {
    bool curl_missing = false;
    bool wget_missing = false;
    bool aria2c_missing = false;
    std::string curl_version_out = "curl 8.5.0 (x86_64-pc-linux-gnu) libcurl/8.5.0\n";

    ProcessRunner as_runner() {
        return [this](const std::vector<std::string>& cmd, const ProcessOptions&) {
            ProcessResult r;
            r.returncode = 0;
            if (!cmd.empty() && cmd[0] == "curl" && cmd.size() > 1 && cmd[1] == "-V") {
                if (curl_missing) {
                    r.returncode = -1;
                } else {
                    r.stdout_text = curl_version_out;
                }
                return r;
            }
            if (!cmd.empty() && cmd[0] == "ffmpeg" && cmd.size() > 1 && cmd[1] == "-bsfs") {
                r.stdout_text = kFfmpegBanner;
                return r;
            }
            if (!cmd.empty() && cmd[0] == "wget" && wget_missing) r.returncode = -1;
            if (!cmd.empty() && cmd[0] == "aria2c" && aria2c_missing) r.returncode = -1;
            return r;
        };
    }
};

Value info(const std::string& url) {
    return Value::object({{"url", Value(url)}});
}

Value info_proto(const std::string& url, const std::string& proto) {
    return Value::object({{"url", Value(url)}, {"protocol", Value(proto)}});
}

}  // namespace

int main() {
    // ---- determine_protocol ----
    CHECK_EQ(determine_protocol(info_proto("https://x/v.mp4", "f4m")), "f4m");
    CHECK_EQ(determine_protocol(info("rtmp://x/live")), "rtmp");
    CHECK_EQ(determine_protocol(info("rtmpe://x/live")), "rtmp");
    {
        Value v = Value::object({{"url", Value("https://x/v.m3u8")}, {"is_live", Value(true)}});
        CHECK_EQ(determine_protocol(v), "m3u8");
    }
    CHECK_EQ(determine_protocol(info("https://x/v.m3u8")), "m3u8_native");
    CHECK_EQ(determine_protocol(info("https://x/v.f4m")), "f4m");
    CHECK_EQ(determine_protocol(info("https://x/v.mp4")), "https");
    CHECK_EQ(determine_protocol(info("ftp://x/v.mp4")), "ftp");

    // ---- shorten_protocol_name ----
    CHECK_EQ(shorten_protocol_name("m3u8_native"), "m3u8");
    CHECK_EQ(shorten_protocol_name("m3u8"), "m3u8F");
    CHECK_EQ(shorten_protocol_name("rtmp_ffmpeg"), "rtmpF");
    CHECK_EQ(shorten_protocol_name("http_dash_segments"), "dash");
    CHECK_EQ(shorten_protocol_name("https"), "https");
    CHECK_EQ(shorten_protocol_name("https", true), "http");
    CHECK_EQ(shorten_protocol_name("m3u8", true), "m3u8");
    CHECK_EQ(shorten_protocol_name("m3u8_frag_urls", true), "m3u8");

    // ---- get_suitable_downloader_name ----
    FakeRunner fake;
    Value no_params = Value::object({});
    CHECK_EQ(get_suitable_downloader_name(info("https://x/v.mp4"), no_params, "", false,
                                          fake.as_runner()),
             "http");
    CHECK_EQ(get_suitable_downloader_name(info("https://x/v.m3u8"), no_params, "", false,
                                          fake.as_runner()),
             "hls");
    CHECK_EQ(get_suitable_downloader_name(info_proto("https://x/v.m3u8", "m3u8"), no_params, "",
                                          false, fake.as_runner()),
             "ffmpeg");
    {
        Value v = Value::object({{"url", Value("https://x/v.m3u8")}, {"is_live", Value(true)}});
        CHECK_EQ(get_suitable_downloader_name(v, no_params, "", false, fake.as_runner()), "ffmpeg");
    }
    {
        Value p = Value::object({{"hls_prefer_native", Value(false)}});
        CHECK_EQ(get_suitable_downloader_name(info("https://x/v.m3u8"), p, "", false,
                                              fake.as_runner()),
                 "ffmpeg");
        Value p2 = Value::object({{"hls_prefer_native", Value(true)}});
        CHECK_EQ(get_suitable_downloader_name(info("https://x/v.m3u8"), p2, "", false,
                                              fake.as_runner()),
                 "hls");
    }
    CHECK_EQ(get_suitable_downloader_name(info_proto("https://x/v.mp4", "http_dash_segments"),
                                          no_params, "", false, fake.as_runner()),
             "dash");
    CHECK_EQ(get_suitable_downloader_name(
                 info_proto("https://x/v.mp4", "http_dash_segments_generator"), no_params, "",
                 false, fake.as_runner()),
             "dash");
    {
        Value v = Value::object({{"url", Value("https://x/v.mp4")},
                                 {"protocol", Value("http_dash_segments")},
                                 {"is_live", Value(true)}});
        CHECK_EQ(get_suitable_downloader_name(v, no_params, "", false, fake.as_runner()), "ffmpeg");
    }
    CHECK_EQ(get_suitable_downloader_name(info_proto("rtmp://x/live", "rtmp"), no_params, "",
                                          false, fake.as_runner()),
             "rtmp");
    CHECK_EQ(get_suitable_downloader_name(info_proto("https://x/v.mp4", "gopher"), no_params, "",
                                          false, fake.as_runner()),
             "http");
    CHECK_EQ(get_suitable_downloader_name(info("https://x/v.mp4"), no_params,
                                          "https+http_dash_segments", false, fake.as_runner()),
             "");

    // external_downloader param.
    {
        Value p = Value::object({{"external_downloader", Value("curl")}});
        CHECK_EQ(get_suitable_downloader_name(info("https://x/v.mp4"), p, "", false,
                                              fake.as_runner()),
                 "curl");
        Value p2 = Value::object({{"external_downloader", Value("native")}});
        CHECK_EQ(get_suitable_downloader_name(info("https://x/v.m3u8"), p2, "", false,
                                              fake.as_runner()),
                 "hls");
        Value p3 = Value::object(
            {{"external_downloader", Value::object({{"default", Value("wget")}})}});
        CHECK_EQ(get_suitable_downloader_name(info("https://x/v.mp4"), p3, "", false,
                                              fake.as_runner()),
                 "wget");
        // Map lookup uses shorten_protocol_name(protocol, True):
        // 'https' shortens to 'http', so the key is 'http'.  (aria2c
        // does not support m3u8_native, so that protocol would fall
        // through to hls -- matching Python's supports() check.)
        Value by_proto = Value::object({{"http", Value("aria2c")}, {"default", Value("wget")}});
        Value p4 = Value::object({{"external_downloader", by_proto}});
        CHECK_EQ(get_suitable_downloader_name(info("https://x/v.mp4"), p4, "", false,
                                              fake.as_runner()),
                 "aria2c");
    }
    {
        // curl missing: external branch skipped, falls back to http.
        FakeRunner no_curl;
        no_curl.curl_missing = true;
        Value p = Value::object({{"external_downloader", Value("curl")}});
        CHECK_EQ(get_suitable_downloader_name(info("https://x/v.mp4"), p, "", false,
                                              no_curl.as_runner()),
                 "http");
    }
    {
        // section_start + ffmpeg available -> ffmpeg.
        Value v = Value::object({{"url", Value("https://x/v.mp4")},
                                 {"section_start", Value(5.0)}});
        CHECK_EQ(get_suitable_downloader_name(v, no_params, "", false, fake.as_runner()), "ffmpeg");
    }
    {
        // to_stdout + requested_formats -> ffmpeg via can_merge_formats.
        Value fa = Value::object({{"format_id", Value("a")}});
        Value fb = Value::object({{"format_id", Value("b")}});
        Value v = Value::object({{"url", Value("https://x/v.mp4")},
                                 {"requested_formats", Value::array({fa, fb})}});
        CHECK_EQ(get_suitable_downloader_name(v, no_params, "", true, fake.as_runner()), "ffmpeg");
    }

    // ---- make_downloader ----
    CHECK(make_downloader("http", YdlHooks(), no_params, nullptr, fake.as_runner()) != nullptr);
    CHECK(make_downloader("curl", YdlHooks(), no_params, nullptr, fake.as_runner()) != nullptr);
    CHECK(make_downloader("ffmpeg", YdlHooks(), no_params, nullptr, fake.as_runner()) != nullptr);
    CHECK(make_downloader("hls", YdlHooks(), no_params, nullptr, fake.as_runner()) != nullptr);
    CHECK(make_downloader("dash", YdlHooks(), no_params, nullptr, fake.as_runner()) != nullptr);
    CHECK(make_downloader("f4m", YdlHooks(), no_params, nullptr, fake.as_runner()) != nullptr);
    CHECK(make_downloader("ism", YdlHooks(), no_params, nullptr, fake.as_runner()) != nullptr);
    CHECK(make_downloader("rtmp", YdlHooks(), no_params, nullptr, fake.as_runner()) == nullptr);
    CHECK(make_downloader("nope", YdlHooks(), no_params, nullptr, fake.as_runner()) == nullptr);

    return test_finish("downloader_registry");
}
