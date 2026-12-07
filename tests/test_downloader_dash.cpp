// Tests for downloader_dash (DashSegmentsFD).  Network is a fake
// UrlOpener -- nothing real is executed.
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include <unistd.h>

#include "downloader_dash.hpp"
#include "networking.hpp"
#include "test_common.hpp"
#include "utils_errors.hpp"

using namespace ytdlp;

namespace {

std::string tmpdir(const std::string& name) {
    std::string dir = "/tmp/dash_" + name + "_" + std::to_string((long long)getpid());
    (void)std::system(("mkdir -p " + dir).c_str());
    return dir;
}

std::string read_file(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return "";
    std::string out;
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
    std::fclose(f);
    return out;
}

std::vector<uint8_t> to_bytes(const std::string& s) { return {s.begin(), s.end()}; }

struct FakeOpener {
    std::map<std::string, std::vector<uint8_t>> bodies;
    UrlOpener as_opener() {
        return [this](const Request& req) {
            auto it = bodies.find(req.url());
            if (it == bodies.end()) throw DownloadError("unexpected url: " + req.url());
            return std::make_shared<Response>(
                it->second, req.url(),
                std::vector<std::pair<std::string, std::string>>{}, 200);
        };
    }
};

Value frag(const std::string& url) {
    return Value::object({{"url", Value(url)}});
}

Value fmt_with_frags(const std::vector<Value>& frags) {
    return Value::object({{"fragments", Value(frags)}});
}

Value base_info() {
    return Value::object({{"url", Value("https://x/v.mpd")},
                          {"id", Value("test")},
                          {"ext", Value("mp4")},
                          {"title", Value("test")},
                          {"protocol", Value("http_dash_segments")}});
}

}  // namespace

int main() {
    // ---- get_fragments ----
    {
        DashSegmentsFD fd;
        FragCtx ctx;
        ctx.fragment_index = 0;
        Value fmt = fmt_with_frags({frag("https://x/a.m4s"), frag("https://x/b.m4s"),
                                    frag("https://x/c.m4s")});
        auto frags = fd.get_fragments(fmt, ctx, nullptr);
        CHECK_EQ(frags.size(), (size_t)3);
        CHECK_EQ(frags[0].url, "https://x/a.m4s");
        CHECK_EQ(frags[0].frag_index, 1);
        CHECK_EQ(frags[2].frag_index, 3);
        CHECK_EQ(frags[1].index.value_or(-1), 1);
    }
    {
        // fragment_base_url + path join, fragment_count kept.
        DashSegmentsFD fd;
        FragCtx ctx;
        Value fmt = Value::object(
            {{"fragment_base_url", Value("https://x/base/")},
             {"fragments",
              Value::array({Value::object({{"path", Value("seg1.m4s")},
                                           {"fragment_count", Value(4.0)}}),
                            Value::object({{"path", Value("seg2.m4s")}})})}});
        auto frags = fd.get_fragments(fmt, ctx, nullptr);
        CHECK_EQ(frags.size(), (size_t)2);
        CHECK_EQ(frags[0].url, "https://x/base/seg1.m4s");
        CHECK(frags[0].fragment_count.has_value());
        CHECK_EQ(frags[0].fragment_count.value(), 4);
        CHECK(!frags[1].fragment_count.has_value());
    }
    {
        // Resume: skip frag_index <= fragment_index.
        DashSegmentsFD fd;
        FragCtx ctx;
        ctx.fragment_index = 2;
        Value fmt = fmt_with_frags({frag("https://x/a.m4s"), frag("https://x/b.m4s"),
                                    frag("https://x/c.m4s")});
        auto frags = fd.get_fragments(fmt, ctx, nullptr);
        CHECK_EQ(frags.size(), (size_t)1);
        CHECK_EQ(frags[0].url, "https://x/c.m4s");
        CHECK_EQ(frags[0].frag_index, 3);
    }
    {
        // extra_query appended to fragment urls.
        DashSegmentsFD fd;
        FragCtx ctx;
        Value fmt = fmt_with_frags({frag("https://x/a.m4s")});
        std::map<std::string, std::vector<std::string>> q = {{"token", {"abc"}}};
        auto frags = fd.get_fragments(fmt, ctx, &q);
        CHECK(frags[0].url.find("token=abc") != std::string::npos);
    }
    {
        // Test mode: first fragment only.
        DashSegmentsFD fd(YdlHooks(), Value::object({{"test", Value(true)}}));
        FragCtx ctx;
        Value fmt = fmt_with_frags({frag("https://x/a.m4s"), frag("https://x/b.m4s")});
        auto frags = fd.get_fragments(fmt, ctx, nullptr);
        CHECK_EQ(frags.size(), (size_t)1);
    }
    {
        // Missing fragments -> error.
        DashSegmentsFD fd;
        FragCtx ctx;
        CHECK_THROWS(fd.get_fragments(Value::object({}), ctx, nullptr));
    }

    // ---- real_download ----
    {
        std::string dir = tmpdir("single");
        FakeOpener opener;
        opener.bodies["https://x/a.m4s"] = to_bytes("AAAA");
        opener.bodies["https://x/b.m4s"] = to_bytes("BBBB");
        DashSegmentsFD fd(YdlHooks(), Value::object({}), opener.as_opener());
        Value info = base_info();
        info.set("fragments", Value::array({frag("https://x/a.m4s"), frag("https://x/b.m4s")}));
        std::string out = dir + "/out.mp4";
        CHECK(fd.real_download(out, info));
        CHECK_EQ(read_file(out), "AAAABBBB");
    }
    {
        // requested_formats: two formats downloaded in parallel to
        // their own filepaths.
        std::string dir = tmpdir("multi");
        FakeOpener opener;
        opener.bodies["https://x/v.m4s"] = to_bytes("VVVV");
        opener.bodies["https://x/a.m4s"] = to_bytes("AAAA");
        DashSegmentsFD fd(YdlHooks(), Value::object({}), opener.as_opener());
        Value fmt_v = fmt_with_frags({frag("https://x/v.m4s")});
        fmt_v.set("filepath", Value(dir + "/video.mp4"));
        Value fmt_a = fmt_with_frags({frag("https://x/a.m4s")});
        fmt_a.set("filepath", Value(dir + "/audio.m4a"));
        Value info = base_info();
        info.set("requested_formats", Value::array({fmt_v, fmt_a}));
        CHECK(fd.real_download(dir + "/out.mp4", info));
        CHECK_EQ(read_file(dir + "/video.mp4"), "VVVV");
        CHECK_EQ(read_file(dir + "/audio.m4a"), "AAAA");
    }
    {
        // Test mode: one fragment.
        std::string dir = tmpdir("testmode");
        FakeOpener opener;
        opener.bodies["https://x/a.m4s"] = to_bytes("AAAA");
        opener.bodies["https://x/b.m4s"] = to_bytes("BBBB");
        DashSegmentsFD fd(YdlHooks(), Value::object({{"test", Value(true)}}), opener.as_opener());
        Value info = base_info();
        info.set("fragments", Value::array({frag("https://x/a.m4s"), frag("https://x/b.m4s")}));
        std::string out = dir + "/out.mp4";
        CHECK(fd.real_download(out, info));
        CHECK_EQ(read_file(out), "AAAA");
    }
    {
        // fragments as a string -> ReExtractInfo.
        DashSegmentsFD fd;
        Value info = base_info();
        info.set("fragments", Value("generator"));
        CHECK_THROWS(fd.real_download("/tmp/dash_reextract.mp4", info));
        bool is_reextract = false;
        try {
            fd.real_download("/tmp/dash_reextract.mp4", info);
        } catch (const ReExtractInfo&) {
            is_reextract = true;
        }
        CHECK(is_reextract);
    }
    {
        // Live DASH: report_error is called (C++ hook does not throw,
        // so the download continues -- documented deviation).
        std::string dir = tmpdir("live");
        FakeOpener opener;
        opener.bodies["https://x/a.m4s"] = to_bytes("AAAA");
        bool error_reported = false;
        YdlHooks hooks;
        hooks.report_error = [&](const std::string&) { error_reported = true; };
        DashSegmentsFD fd(hooks, Value::object({}), opener.as_opener());
        Value info = base_info();
        info.set("is_live", Value(true));
        info.set("fragments", Value::array({frag("https://x/a.m4s")}));
        std::string out = dir + "/out.mp4";
        CHECK(fd.real_download(out, info));
        CHECK(error_reported);
        CHECK_EQ(read_file(out), "AAAA");
    }
    {
        // Generator protocol: no external delegation, native download.
        std::string dir = tmpdir("gen");
        FakeOpener opener;
        opener.bodies["https://x/a.m4s"] = to_bytes("AAAA");
        DashSegmentsFD fd(YdlHooks(), Value::object({}), opener.as_opener());
        Value info = base_info();
        info.set("protocol", Value("http_dash_segments_generator"));
        info.set("fragments", Value::array({frag("https://x/a.m4s")}));
        std::string out = dir + "/out.mp4";
        CHECK(fd.real_download(out, info));
        CHECK_EQ(read_file(out), "AAAA");
    }

    return test_finish("downloader_dash");
}
