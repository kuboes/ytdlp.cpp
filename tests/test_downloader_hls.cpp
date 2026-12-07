// Tests for downloader_hls (HlsFD).  Network is a fake UrlOpener and
// ffmpeg is a fake ProcessRunner -- nothing real is executed.
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include <unistd.h>

#include "aes.hpp"
#include "downloader_hls.hpp"
#include "networking.hpp"
#include "test_common.hpp"

using namespace ytdlp;

namespace {

std::string tmpdir(const std::string& name) {
    std::string dir = "/tmp/hls_" + name + "_" + std::to_string((long long)getpid());
    std::string cmd = "mkdir -p " + dir;
    (void)std::system(cmd.c_str());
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

bool file_exists(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (f) std::fclose(f);
    return f != nullptr;
}

std::vector<uint8_t> to_bytes(const std::string& s) { return {s.begin(), s.end()}; }

// Fake UrlOpener: url -> body (and optional final url after redirect).
struct FakeOpener {
    std::map<std::string, std::vector<uint8_t>> bodies;
    std::map<std::string, std::string> redirects;
    std::vector<std::string> requested;

    UrlOpener as_opener() {
        return [this](const Request& req) {
            std::string url = req.url();
            requested.push_back(url);
            auto it = bodies.find(url);
            if (it == bodies.end()) throw DownloadError("unexpected url: " + url);
            std::string final_url = url;
            auto rit = redirects.find(url);
            if (rit != redirects.end()) final_url = rit->second;
            return std::make_shared<Response>(
                it->second, final_url,
                std::vector<std::pair<std::string, std::string>>{}, 200);
        };
    }
};

// Fake runner: ffmpeg -bsfs -> banner; any ffmpeg call creates its
// output file (last arg, 'file:' stripped); anything else -> rc 0.
struct FakeRunner {
    ProcessRunner as_runner() {
        return [](const std::vector<std::string>& cmd, const ProcessOptions&) {
            ProcessResult r;
            r.returncode = 0;
            if (cmd.empty()) return r;
            if (cmd[0] == "ffmpeg" && cmd.size() > 1 && cmd[1] == "-bsfs") {
                r.stdout_text =
                    "ffmpeg version 6.0 Copyright (c) 2000-2023 the FFmpeg developers\n"
                    "  libavutil      58.  2.100 / 58.  2.100\n";
                return r;
            }
            if (cmd[0] == "ffmpeg" || cmd[0] == "ffprobe") {
                std::string out = cmd.back();
                if (out.rfind("file:", 0) == 0) out = out.substr(5);
                if (out != "-") {
                    FILE* f = std::fopen(out.c_str(), "wb");
                    if (f) {
                        std::fputs("FFMPEG-OUT", f);
                        std::fclose(f);
                    }
                }
                return r;
            }
            return r;
        };
    }
};

const char* kManifest3 =
    "#EXTM3U\n"
    "#EXT-X-VERSION:3\n"
    "#EXT-X-TARGETDURATION:10\n"
    "#EXT-X-MEDIA-SEQUENCE:0\n"
    "#EXTINF:10.0,\n"
    "seg1.ts\n"
    "#EXTINF:10.0,\n"
    "seg2.ts\n"
    "#EXTINF:10.0,\n"
    "seg3.ts\n";

Value base_info(const std::string& url) {
    return Value::object({{"url", Value(url)},
                          {"id", Value("test")},
                          {"ext", Value("mp4")},
                          {"title", Value("test")}});
}

}  // namespace

int main() {
    // ---- has_drm / can_download ----
    CHECK(HlsFD::has_drm("#EXT-X-KEY:METHOD=AES-128,URI=\"skd://foo\""));
    CHECK(HlsFD::has_drm("#EXT-X-KEY:METHOD=SAMPLE-AES,KEYFORMAT=\"com.microsoft.playready\""));
    CHECK(HlsFD::has_drm("#EXT-X-FAXS-CM:foo"));
    CHECK(!HlsFD::has_drm("#EXT-X-KEY:METHOD=AES-128,URI=\"https://x/key\""));
    CHECK(!HlsFD::has_drm("#EXTM3U\n#EXTINF:1,\nseg.ts\n"));

    Value plain = base_info("https://x/v.m3u8");
    CHECK(HlsFD::can_download(kManifest3, plain));
    {
        Value live = base_info("https://x/v.m3u8");
        live.set("is_live", Value(true));
        CHECK(!HlsFD::can_download(kManifest3, live));
    }
    CHECK(!HlsFD::can_download("#EXT-X-KEY:METHOD=SAMPLE-AES,URI=\"https://x/k\"\n#EXTINF:1,\ns.ts\n",
                               plain));
    CHECK(HlsFD::can_download("#EXT-X-KEY:METHOD=SAMPLE-AES,URI=\"https://x/k\"\n#EXTINF:1,\ns.ts\n",
                              plain, true));
    CHECK(HlsFD::can_download("#EXT-X-KEY:METHOD=AES-128,URI=\"https://x/k\"\n#EXTINF:1,\ns.ts\n",
                              plain));
    CHECK(HlsFD::can_download("#EXT-X-KEY:METHOD=NONE\n#EXTINF:1,\ns.ts\n", plain));
    CHECK(!HlsFD::can_download("#EXT-X-KEY:METHOD=AES-128,URI=\"skd://x\"\n#EXTINF:1,\ns.ts\n",
                               plain));
    CHECK(HlsFD::can_download("#EXT-X-KEY:METHOD=AES-128,URI=\"skd://x\"\n#EXTINF:1,\ns.ts\n",
                              plain, true));

    // ---- count_fragments ----
    {
        auto [media, ad] = HlsFD::count_fragments(
            "#EXTM3U\n"
            "#ANVATO-SEGMENT-INFO type=ad\n"
            "ad1.ts\n"
            "#ANVATO-SEGMENT-INFO type=master\n"
            "seg1.ts\n"
            "seg2.ts\n"
            "#UPLYNK-SEGMENT 1,ad\n"
            "ad2.ts\n"
            "#UPLYNK-SEGMENT 2,segment\n"
            "seg3.ts\n");
        CHECK_EQ(media, 3);
        CHECK_EQ(ad, 2);
    }

    // ---- build_fragments ----
    {
        HlsFD fd;
        std::vector<Fragment> frags;
        CHECK(fd.build_fragments(kManifest3, "https://x/dir/v.m3u8", plain, 0, frags));
        CHECK_EQ(frags.size(), (size_t)3);
        CHECK_EQ(frags[0].url, "https://x/dir/seg1.ts");
        CHECK_EQ(frags[2].url, "https://x/dir/seg3.ts");
        CHECK_EQ(frags[0].media_sequence, 0);
        CHECK_EQ(frags[2].media_sequence, 2);
        CHECK_EQ(frags[0].frag_index, 1);
        CHECK_EQ(frags[0].decrypt_info.get_string("METHOD"), "NONE");
    }
    {
        // MEDIA-SEQUENCE offset + resume skip.
        HlsFD fd;
        std::vector<Fragment> frags;
        std::string man =
            "#EXTM3U\n#EXT-X-MEDIA-SEQUENCE:5\n#EXTINF:1,\na.ts\n#EXTINF:1,\nb.ts\n#EXTINF:1,\nc.ts\n";
        CHECK(fd.build_fragments(man, "https://x/v.m3u8", plain, 1, frags));
        CHECK_EQ(frags.size(), (size_t)2);
        CHECK_EQ(frags[0].url, "https://x/b.ts");
        CHECK_EQ(frags[0].media_sequence, 5);
        CHECK_EQ(frags[0].frag_index, 2);
    }
    {
        // MAP init segment + BYTERANGE.
        HlsFD fd;
        std::vector<Fragment> frags;
        std::string man =
            "#EXTM3U\n"
            "#EXT-X-MAP:URI=\"init.mp4\",BYTERANGE=\"720@0\"\n"
            "#EXT-X-BYTERANGE:1000@720\n"
            "#EXTINF:1,\nseg1.m4s\n"
            "#EXTINF:1,\nseg2.m4s\n";
        CHECK(fd.build_fragments(man, "https://x/v.m3u8", plain, 0, frags));
        CHECK_EQ(frags.size(), (size_t)3);
        CHECK_EQ(frags[0].url, "https://x/init.mp4");
        CHECK(frags[0].byte_range.has_value());
        CHECK_EQ(frags[0].byte_range->first, 0);
        CHECK_EQ(frags[0].byte_range->second, 720);
        CHECK_EQ(frags[1].byte_range->first, 720);
        CHECK_EQ(frags[1].byte_range->second, 1720);
        CHECK(!frags[2].byte_range.has_value());
    }
    {
        // MAP after media fragments -> error.
        HlsFD fd;
        std::vector<Fragment> frags;
        std::string man = "#EXTM3U\n#EXTINF:1,\nseg1.ts\n#EXT-X-MAP:URI=\"init.mp4\"\n";
        CHECK(!fd.build_fragments(man, "https://x/v.m3u8", plain, 0, frags));
    }
    {
        // AES-128 KEY with IV + key URI; external hls_aes overrides.
        HlsFD fd;
        std::vector<Fragment> frags;
        std::string man =
            "#EXTM3U\n"
            "#EXT-X-KEY:METHOD=AES-128,URI=\"key.bin\",IV=0x00000000000000000000000000000001\n"
            "#EXTINF:1,\nseg1.ts\n";
        CHECK(fd.build_fragments(man, "https://x/dir/v.m3u8", plain, 0, frags));
        CHECK_EQ(frags.size(), (size_t)1);
        CHECK_EQ(frags[0].decrypt_info.get_string("METHOD"), "AES-128");
        CHECK_EQ(frags[0].decrypt_info.get_string("URI"), "https://x/dir/key.bin");
        std::string iv = frags[0].decrypt_info.get_string("IV");
        CHECK_EQ(iv.size(), (size_t)16);
        CHECK_EQ((unsigned char)iv[15], 1);
        CHECK(frags[0].decrypt_info.find("KEY") != nullptr);
        CHECK(frags[0].decrypt_info.find("KEY")->is_null());
    }
    {
        // External hls_aes key/iv win over the manifest.
        HlsFD fd;
        std::vector<Fragment> frags;
        Value info2 = base_info("https://x/v.m3u8");
        info2.set("hls_aes", Value::object({{"key", Value("0x00112233445566778899aabbccddeeff")},
                                            {"iv", Value("0x2")}}));
        std::string man =
            "#EXTM3U\n#EXT-X-KEY:METHOD=AES-128,URI=\"key.bin\"\n#EXTINF:1,\nseg1.ts\n";
        CHECK(fd.build_fragments(man, "https://x/v.m3u8", info2, 0, frags));
        std::string key = frags[0].decrypt_info.get_string("KEY");
        CHECK_EQ(key.size(), (size_t)16);
        CHECK_EQ((unsigned char)key[0], 0x00);
        CHECK_EQ((unsigned char)key[15], 0xff);
        std::string iv = frags[0].decrypt_info.get_string("IV");
        CHECK_EQ(iv.size(), (size_t)16);
        CHECK_EQ((unsigned char)iv[15], 2);
    }
    {
        // DISCONTINUITY + format_index selects one variant.
        HlsFD fd;
        std::vector<Fragment> frags;
        Value info2 = base_info("https://x/v.m3u8");
        info2.set("format_index", Value(1.0));
        std::string man =
            "#EXTM3U\n#EXTINF:1,\na0.ts\n#EXT-X-DISCONTINUITY\n#EXTINF:1,\na1.ts\n"
            "#EXT-X-DISCONTINUITY\n#EXTINF:1,\na2.ts\n";
        CHECK(fd.build_fragments(man, "https://x/v.m3u8", info2, 0, frags));
        CHECK_EQ(frags.size(), (size_t)1);
        CHECK_EQ(frags[0].url, "https://x/a1.ts");
    }
    {
        // extra_param_to_segment_url appends a query.
        HlsFD fd;
        std::vector<Fragment> frags;
        Value info2 = base_info("https://x/v.m3u8");
        info2.set("extra_param_to_segment_url", Value("token=abc&x=1"));
        std::string man = "#EXTM3U\n#EXTINF:1,\nseg1.ts\n";
        CHECK(fd.build_fragments(man, "https://x/v.m3u8", info2, 0, frags));
        CHECK(frags[0].url.find("token=abc") != std::string::npos);
        CHECK(frags[0].url.find("x=1") != std::string::npos);
    }
    {
        // Ad segments are skipped in the fragment list.
        HlsFD fd;
        std::vector<Fragment> frags;
        std::string man =
            "#EXTM3U\n#ANVATO-SEGMENT-INFO type=ad\nad.ts\n"
            "#ANVATO-SEGMENT-INFO type=master\nseg1.ts\nseg2.ts\n";
        CHECK(fd.build_fragments(man, "https://x/v.m3u8", plain, 0, frags));
        CHECK_EQ(frags.size(), (size_t)2);
        CHECK_EQ(frags[0].url, "https://x/seg1.ts");
    }

    // ---- real_download: native, 3 plain segments ----
    {
        std::string dir = tmpdir("native");
        FakeOpener opener;
        opener.bodies["https://x/dir/v.m3u8"] = to_bytes(kManifest3);
        opener.bodies["https://x/dir/seg1.ts"] = to_bytes("AAAA");
        opener.bodies["https://x/dir/seg2.ts"] = to_bytes("BBBB");
        opener.bodies["https://x/dir/seg3.ts"] = to_bytes("CCCC");
        FakeRunner runner;
        HlsFD fd(YdlHooks(), Value::object({}), opener.as_opener(), runner.as_runner());
        std::string out = dir + "/out.mp4";
        CHECK(fd.real_download(out, base_info("https://x/dir/v.m3u8")));
        CHECK_EQ(read_file(out), "AAAABBBBCCCC");
    }
    {
        // Manifest from extracted info (no manifest fetch).
        std::string dir = tmpdir("embedded");
        FakeOpener opener;
        opener.bodies["https://x/dir/seg1.ts"] = to_bytes("AAAA");
        opener.bodies["https://x/dir/seg2.ts"] = to_bytes("BBBB");
        opener.bodies["https://x/dir/seg3.ts"] = to_bytes("CCCC");
        FakeRunner runner;
        HlsFD fd(YdlHooks(), Value::object({}), opener.as_opener(), runner.as_runner());
        Value info2 = base_info("https://x/dir/v.m3u8");
        info2.set("hls_media_playlist_data", Value(std::string(kManifest3)));
        std::string out = dir + "/out.mp4";
        CHECK(fd.real_download(out, info2));
        CHECK_EQ(read_file(out), "AAAABBBBCCCC");
        CHECK(opener.requested.size() == 3);  // segments only
    }
    {
        // Test mode: only the first fragment.
        std::string dir = tmpdir("testmode");
        FakeOpener opener;
        opener.bodies["https://x/dir/v.m3u8"] = to_bytes(kManifest3);
        opener.bodies["https://x/dir/seg1.ts"] = to_bytes("AAAA");
        opener.bodies["https://x/dir/seg2.ts"] = to_bytes("BBBB");
        opener.bodies["https://x/dir/seg3.ts"] = to_bytes("CCCC");
        FakeRunner runner;
        HlsFD fd(YdlHooks(), Value::object({{"test", Value(true)}}), opener.as_opener(),
                 runner.as_runner());
        std::string out = dir + "/out.mp4";
        CHECK(fd.real_download(out, base_info("https://x/dir/v.m3u8")));
        CHECK_EQ(read_file(out), "AAAA");
    }
    {
        // AES-128 end to end: key fetched, segments decrypted.
        std::string dir = tmpdir("aes");
        std::vector<uint8_t> key = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
        std::vector<uint8_t> iv(16, 0);
        iv[15] = 1;
        // NOTE: aes_cbc_encrypt_bytes follows Python's quirk (no extra
        // PKCS#7 block at a 16-byte multiple), so the fixture plaintext
        // is 15 bytes: pad_block adds one 0x01 byte, unpad strips it.
        std::string plain_text = "SEGMENT-DATA-01";  // 15 bytes
        auto enc1 = aes_cbc_encrypt_bytes(to_bytes(plain_text), key, iv, "pkcs7");
        std::vector<uint8_t> iv2(16, 0);
        iv2[15] = 2;
        auto enc2 = aes_cbc_encrypt_bytes(to_bytes(plain_text), key, iv2, "pkcs7");
        std::string man =
            "#EXTM3U\n"
            "#EXT-X-KEY:METHOD=AES-128,URI=\"key.bin\",IV=0x00000000000000000000000000000001\n"
            "#EXTINF:1,\nseg1.ts\n"
            "#EXT-X-KEY:METHOD=AES-128,URI=\"key.bin\",IV=0x00000000000000000000000000000002\n"
            "#EXTINF:1,\nseg2.ts\n";
        FakeOpener opener;
        opener.bodies["https://x/dir/v.m3u8"] = to_bytes(man);
        opener.bodies["https://x/dir/key.bin"] = key;
        opener.bodies["https://x/dir/seg1.ts"] = enc1;
        opener.bodies["https://x/dir/seg2.ts"] = enc2;
        FakeRunner runner;
        HlsFD fd(YdlHooks(), Value::object({}), opener.as_opener(), runner.as_runner());
        std::string out = dir + "/out.mp4";
        CHECK(fd.real_download(out, base_info("https://x/dir/v.m3u8")));
        CHECK_EQ(read_file(out), plain_text + plain_text);
    }
    {
        // DRM manifest -> false, report_error called.
        std::string dir = tmpdir("drm");
        FakeOpener opener;
        opener.bodies["https://x/dir/v.m3u8"] =
            to_bytes("#EXTM3U\n#EXT-X-KEY:METHOD=AES-128,URI=\"skd://x\"\n#EXTINF:1,\nseg1.ts\n");
        FakeRunner runner;
        bool error_reported = false;
        YdlHooks hooks;
        hooks.report_error = [&](const std::string&) { error_reported = true; };
        HlsFD fd(hooks, Value::object({}), opener.as_opener(), runner.as_runner());
        CHECK(!fd.real_download(dir + "/out.mp4", base_info("https://x/dir/v.m3u8")));
        CHECK(error_reported);
    }
    {
        // Unsupported (SAMPLE-AES) -> delegated to ffmpeg (fake).
        std::string dir = tmpdir("deleg");
        FakeOpener opener;
        opener.bodies["https://x/dir/v.m3u8"] =
            to_bytes("#EXTM3U\n#EXT-X-KEY:METHOD=SAMPLE-AES,URI=\"https://x/k\"\n#EXTINF:1,\n"
                     "seg1.ts\n");
        FakeRunner runner;
        HlsFD fd(YdlHooks(), Value::object({}), opener.as_opener(), runner.as_runner());
        std::string out = dir + "/out.mp4";
        CHECK(fd.real_download(out, base_info("https://x/dir/v.m3u8")));
        CHECK_EQ(read_file(out), "FFMPEG-OUT");
    }
    {
        // WebVTT: two fragments, cues re-timed and deduped by pack_func.
        std::string dir = tmpdir("vtt");
        std::string frag1 = "WEBVTT\n\n00:00.000 --> 00:01.000\nhello\n";
        std::string frag2 = "WEBVTT\n\n00:01.000 --> 00:02.000\nworld\n";
        std::string man =
            "#EXTM3U\n#EXTINF:1,\nseg1.vtt\n#EXTINF:1,\nseg2.vtt\n";
        FakeOpener opener;
        opener.bodies["https://x/dir/v.m3u8"] = to_bytes(man);
        opener.bodies["https://x/dir/seg1.vtt"] = to_bytes(frag1);
        opener.bodies["https://x/dir/seg2.vtt"] = to_bytes(frag2);
        FakeRunner runner;
        HlsFD fd(YdlHooks(), Value::object({}), opener.as_opener(), runner.as_runner());
        Value info2 = base_info("https://x/dir/v.m3u8");
        info2.set("ext", Value("vtt"));
        std::string out = dir + "/out.vtt";
        CHECK(fd.real_download(out, info2));
        std::string content = read_file(out);
        CHECK(content.find("hello") != std::string::npos);
        CHECK(content.find("world") != std::string::npos);
        CHECK(content.find("WEBVTT") != std::string::npos);
    }

    return test_finish("downloader_hls");
}
