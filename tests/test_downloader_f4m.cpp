// Tests for downloader_f4m (F4mFD + FlvReader).  Network is a fake
// UrlOpener -- nothing real is executed.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <unistd.h>

#include "cookies.hpp"  // base64_encode_bytes
#include "downloader_f4m.hpp"
#include "networking.hpp"
#include "test_common.hpp"
#include "utils_errors.hpp"
#include "utils_misc.hpp"  // LockedFile

using namespace ytdlp;

namespace {

std::string tmpdir(const std::string& name) {
    std::string dir = "/tmp/f4m_" + name + "_" + std::to_string((long long)getpid());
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

// ---- abst fixture builders (big-endian) ----
void put_u32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back((uint8_t)(v >> 24));
    out.push_back((uint8_t)(v >> 16));
    out.push_back((uint8_t)(v >> 8));
    out.push_back((uint8_t)v);
}
void put_u64(std::vector<uint8_t>& out, uint64_t v) {
    for (int i = 7; i >= 0; --i) out.push_back((uint8_t)(v >> (i * 8)));
}
void put_str(std::vector<uint8_t>& out, const std::string& s) {
    out.insert(out.end(), s.begin(), s.end());
    out.push_back(0);
}
std::vector<uint8_t> box(const std::string& type, const std::vector<uint8_t>& payload) {
    std::vector<uint8_t> out;
    put_u32(out, (uint32_t)(8 + payload.size()));
    out.insert(out.end(), type.begin(), type.end());
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}

std::vector<uint8_t> make_asrt(const std::vector<std::pair<uint32_t, uint32_t>>& runs) {
    std::vector<uint8_t> p;
    p.push_back(0);  // version
    p.insert(p.end(), {0, 0, 0});  // flags
    p.push_back(0);  // quality_entry_count
    put_u32(p, (uint32_t)runs.size());
    for (const auto& [first, count] : runs) {
        put_u32(p, first);
        put_u32(p, count);
    }
    return box("asrt", p);
}

std::vector<uint8_t> make_afrt(const std::vector<std::tuple<uint32_t, uint64_t, uint32_t>>& frags) {
    std::vector<uint8_t> p;
    p.push_back(0);
    p.insert(p.end(), {0, 0, 0});
    put_u32(p, 1000);  // timescale
    p.push_back(0);    // quality_entry_count
    put_u32(p, (uint32_t)frags.size());
    for (const auto& [first, ts, dur] : frags) {
        put_u32(p, first);
        put_u64(p, ts);
        put_u32(p, dur);
    }
    return box("afrt", p);
}

std::vector<uint8_t> make_abst(bool live, const std::vector<uint8_t>& asrt,
                               const std::vector<uint8_t>& afrt) {
    std::vector<uint8_t> p;
    p.push_back(0);
    p.insert(p.end(), {0, 0, 0});
    put_u32(p, 1);  // BootstrapinfoVersion
    p.push_back(live ? 0x20 : 0x00);  // Profile/Live/Update/Reserved
    put_u32(p, 1000);  // timescale
    put_u64(p, 0);     // CurrentMediaTime
    put_u64(p, 0);     // SmpteTimeCodeOffset
    put_str(p, "");    // MovieIdentifier
    p.push_back(0);    // server_count
    p.push_back(0);    // quality_count
    put_str(p, "");    // DrmData
    put_str(p, "");    // MetaData
    p.push_back(1);    // segments_count
    p.insert(p.end(), asrt.begin(), asrt.end());
    p.push_back(1);  // fragments_run_count
    p.insert(p.end(), afrt.begin(), afrt.end());
    return box("abst", p);
}

std::vector<uint8_t> make_mdat(const std::string& payload) {
    std::vector<uint8_t> p(payload.begin(), payload.end());
    return box("mdat", p);
}

struct FakeOpener {
    std::map<std::string, std::vector<uint8_t>> bodies;
    std::vector<std::string> requested;
    UrlOpener as_opener() {
        return [this](const Request& req) {
            requested.push_back(req.url());
            auto it = bodies.find(req.url());
            if (it == bodies.end()) throw DownloadError("unexpected url: " + req.url());
            return std::make_shared<Response>(
                it->second, req.url(),
                std::vector<std::pair<std::string, std::string>>{}, 200);
        };
    }
};

std::string manifest_xml(const std::string& bootstrap_b64, const std::string& media_url,
                         const std::string& extra = "") {
    return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
           "<manifest xmlns=\"http://ns.adobe.com/f4m/1.0\">\n"
           "  <baseURL>https://x/base/</baseURL>\n" +
           extra +
           "  <media bitrate=\"1000\" url=\"" + media_url + "\">\n"
           "    <metadata>" + base64_encode_bytes(to_bytes("META")) + "</metadata>\n"
           "  </media>\n"
           "  <bootstrapInfo>" + bootstrap_b64 + "</bootstrapInfo>\n"
           "</manifest>\n";
}

Value base_info(const std::string& url) {
    return Value::object({{"url", Value(url)},
                          {"id", Value("test")},
                          {"ext", Value("flv")},
                          {"title", Value("test")}});
}

}  // namespace

int main() {
    // ---- FlvReader primitives ----
    {
        std::vector<uint8_t> data = {0, 0, 0, 5, 0, 0, 0, 0, 0, 0, 0, 42,
                                     'h', 'e', 'l', 'l', 'o', 0};
        FlvReader r(data);
        CHECK_EQ(r.read_unsigned_int(), 5u);
        CHECK_EQ(r.read_unsigned_long_long(), 42u);
        CHECK_EQ(r.read_string(), to_bytes("hello"));
        CHECK_THROWS(r.read_bytes(1));
        bool truncated = false;
        try {
            r.read_bytes(1);
        } catch (const DataTruncatedError& e) {
            truncated = std::string(e.what()).find("need 1 bytes") != std::string::npos;
        }
        CHECK(truncated);
    }
    {
        // read_box_info, normal and largesize (size == 1).
        std::vector<uint8_t> data;
        put_u32(data, 12);
        data.insert(data.end(), {'m', 'd', 'a', 't'});
        data.insert(data.end(), {'A', 'B', 'C', 'D'});
        put_u32(data, 1);
        data.insert(data.end(), {'f', 'r', 'e', 'e'});
        put_u64(data, 20);
        data.insert(data.end(), {'x', 'y', 'z', 'w'});
        FlvReader r(data);
        auto [sz1, t1, d1] = r.read_box_info();
        CHECK_EQ(sz1, 12u);
        CHECK_EQ(t1, "mdat");
        CHECK_EQ(d1, to_bytes("ABCD"));
        auto [sz2, t2, d2] = r.read_box_info();
        CHECK_EQ(sz2, 20u);
        CHECK_EQ(t2, "free");
        CHECK_EQ(d2, to_bytes("xyzw"));
    }
    {
        // read_bootstrap_info + build_fragments_list.
        auto abst = make_abst(false, make_asrt({{1, 3}, {2, 2}}),
                              make_afrt({{1, 0, 1000}, {2, 1000, 1000}}));
        auto boot = read_bootstrap_info(abst);
        CHECK(!boot.live);
        CHECK_EQ(boot.segments.size(), (size_t)1);
        CHECK_EQ(boot.segments[0].segment_run.size(), (size_t)2);
        CHECK_EQ(boot.fragments[0].fragments.size(), (size_t)2);
        CHECK_EQ(boot.fragments[0].fragments[0].first, 1u);
        CHECK_EQ(boot.fragments[0].fragments[1].ts, 1000u);
        auto list = build_fragments_list(boot);
        CHECK_EQ(list.size(), (size_t)5);
        CHECK(list[0] == std::make_pair(1LL, 1LL));
        CHECK(list[2] == std::make_pair(1LL, 3LL));
        CHECK(list[3] == std::make_pair(2LL, 4LL));
        CHECK(list[4] == std::make_pair(2LL, 5LL));
    }
    {
        // Live: fragments_count 0xFFFFFFFF capped to 2, last 2 kept.
        auto abst = make_abst(true, make_asrt({{1, 0xFFFFFFFF}}),
                              make_afrt({{7, 0, 1000}}));
        auto boot = read_bootstrap_info(abst);
        CHECK(boot.live);
        auto list = build_fragments_list(boot);
        CHECK_EQ(list.size(), (size_t)2);
        CHECK(list[0] == std::make_pair(1LL, 7LL));
        CHECK(list[1] == std::make_pair(1LL, 8LL));
    }
    {
        // write_flv_header / write_metadata_tag bytes.
        std::string dir = tmpdir("hdr");
        std::string path = dir + "/hdr.bin";
        OutputSink sink;
        sink.file = LockedFile(path, "wb");
        write_flv_header(sink);
        write_metadata_tag(sink, to_bytes("META"));
        sink.close();
        std::string content = read_file(path);
        CHECK_EQ(content.size(), (size_t)(13 + 1 + 3 + 7 + 4 + 4));
        CHECK(content.rfind("FLV\x01\x05", 0) == 0);
        CHECK(content.find("META") != std::string::npos);
        CHECK_EQ((unsigned char)content[13], 0x12);
    }

    // ---- real_download ----
    auto abst = make_abst(false, make_asrt({{1, 2}}), make_afrt({{1, 0, 1000}}));
    std::string abst_b64 = base64_encode_bytes(abst);
    {
        std::string dir = tmpdir("native");
        FakeOpener opener;
        opener.bodies["https://x/v.f4m"] = to_bytes(manifest_xml(abst_b64, "video/"));
        opener.bodies["https://x/base/video/Seg1-Frag1"] = make_mdat("PAYLOAD1");
        opener.bodies["https://x/base/video/Seg1-Frag2"] = make_mdat("PAYLOAD2");
        F4mFD fd(YdlHooks(), Value::object({}), opener.as_opener());
        std::string out = dir + "/out.flv";
        CHECK(fd.real_download(out, base_info("https://x/v.f4m")));
        std::string content = read_file(out);
        CHECK(content.rfind("FLV\x01\x05", 0) == 0);
        CHECK(content.find("PAYLOAD1") != std::string::npos);
        CHECK(content.find("PAYLOAD2") != std::string::npos);
        CHECK(content.find("META") != std::string::npos);
    }
    {
        // Test mode: first fragment only.
        std::string dir = tmpdir("testmode");
        FakeOpener opener;
        opener.bodies["https://x/v.f4m"] = to_bytes(manifest_xml(abst_b64, "video/"));
        opener.bodies["https://x/base/video/Seg1-Frag1"] = make_mdat("PAYLOAD1");
        opener.bodies["https://x/base/video/Seg1-Frag2"] = make_mdat("PAYLOAD2");
        F4mFD fd(YdlHooks(), Value::object({{"test", Value(true)}}), opener.as_opener());
        std::string out = dir + "/out.flv";
        CHECK(fd.real_download(out, base_info("https://x/v.f4m")));
        std::string content = read_file(out);
        CHECK(content.find("PAYLOAD1") != std::string::npos);
        CHECK(content.find("PAYLOAD2") == std::string::npos);
    }
    {
        // bootstrapInfo via URL + akamai pv-2.0 + extra_param query.
        std::string dir = tmpdir("booturl");
        std::string man =
            "<?xml version=\"1.0\"?>\n"
            "<manifest xmlns=\"http://ns.adobe.com/f4m/1.0\">\n"
            "  <baseURL>https://x/base/</baseURL>\n"
            "  <pv-2.0>pvvalue;</pv-2.0>\n"
            "  <media bitrate=\"1000\" url=\"video/\"/>\n"
            "  <bootstrapInfo url=\"boot.bin\"/>\n"
            "</manifest>\n";
        FakeOpener opener;
        opener.bodies["https://x/v.f4m"] = to_bytes(man);
        opener.bodies["https://x/base/boot.bin"] = abst;
        opener.bodies["https://x/base/video/Seg1-Frag1?pvvalue&token=abc"] =
            make_mdat("PAYLOAD1");
        opener.bodies["https://x/base/video/Seg1-Frag2?pvvalue&token=abc"] =
            make_mdat("PAYLOAD2");
        F4mFD fd(YdlHooks(), Value::object({}), opener.as_opener());
        Value info = base_info("https://x/v.f4m");
        info.set("extra_param_to_segment_url", Value("token=abc"));
        std::string out = dir + "/out.flv";
        CHECK(fd.real_download(out, info));
        CHECK(read_file(out).find("PAYLOAD2") != std::string::npos);
    }
    {
        // tbr selects the matching media.
        std::string dir = tmpdir("tbr");
        std::string man =
            "<?xml version=\"1.0\"?>\n"
            "<manifest xmlns=\"http://ns.adobe.com/f4m/1.0\">\n"
            "  <baseURL>https://x/base/</baseURL>\n"
            "  <media bitrate=\"500\" url=\"low/\"/>\n"
            "  <media bitrate=\"1000\" url=\"high/\"/>\n"
            "  <bootstrapInfo>" + abst_b64 + "</bootstrapInfo>\n"
            "</manifest>\n";
        FakeOpener opener;
        opener.bodies["https://x/v.f4m"] = to_bytes(man);
        opener.bodies["https://x/base/low/Seg1-Frag1"] = make_mdat("LOW1");
        opener.bodies["https://x/base/low/Seg1-Frag2"] = make_mdat("LOW2");
        F4mFD fd(YdlHooks(), Value::object({}), opener.as_opener());
        Value info = base_info("https://x/v.f4m");
        info.set("tbr", Value(500.0));
        std::string out = dir + "/out.flv";
        CHECK(fd.real_download(out, info));
        CHECK(read_file(out).find("LOW2") != std::string::npos);
    }
    {
        // Encrypted media filtered out; all encrypted -> false.
        std::string dir = tmpdir("drm");
        std::string man =
            "<?xml version=\"1.0\"?>\n"
            "<manifest xmlns=\"http://ns.adobe.com/f4m/1.0\">\n"
            "  <media bitrate=\"1000\" url=\"video/\" drmAdditionalHeaderId=\"h1\"/>\n"
            "  <bootstrapInfo>" + abst_b64 + "</bootstrapInfo>\n"
            "</manifest>\n";
        FakeOpener opener;
        opener.bodies["https://x/v.f4m"] = to_bytes(man);
        bool error_reported = false;
        YdlHooks hooks;
        hooks.report_error = [&](const std::string&) { error_reported = true; };
        F4mFD fd(hooks, Value::object({}), opener.as_opener());
        CHECK(!fd.real_download(dir + "/out.flv", base_info("https://x/v.f4m")));
        CHECK(error_reported);
    }
    {
        // No media -> false.
        std::string dir = tmpdir("nomedia");
        std::string man =
            "<?xml version=\"1.0\"?>\n"
            "<manifest xmlns=\"http://ns.adobe.com/f4m/1.0\">\n"
            "  <bootstrapInfo>" + abst_b64 + "</bootstrapInfo>\n"
            "</manifest>\n";
        FakeOpener opener;
        opener.bodies["https://x/v.f4m"] = to_bytes(man);
        F4mFD fd(YdlHooks(), Value::object({}), opener.as_opener());
        CHECK(!fd.real_download(dir + "/out.flv", base_info("https://x/v.f4m")));
    }
    {
        // Truncated segment in test mode is written as-is.
        std::string dir = tmpdir("trunc");
        FakeOpener opener;
        opener.bodies["https://x/v.f4m"] = to_bytes(manifest_xml(abst_b64, "video/"));
        // A box header claiming more data than present.
        std::vector<uint8_t> trunc;
        put_u32(trunc, 100);
        trunc.insert(trunc.end(), {'m', 'd', 'a', 't'});
        trunc.insert(trunc.end(), {'X', 'Y'});
        opener.bodies["https://x/base/video/Seg1-Frag1"] = trunc;
        F4mFD fd(YdlHooks(), Value::object({{"test", Value(true)}}), opener.as_opener());
        std::string out = dir + "/out.flv";
        CHECK(fd.real_download(out, base_info("https://x/v.f4m")));
        std::string content = read_file(out);
        CHECK(content.find("XY") != std::string::npos);
    }

    return test_finish("downloader_f4m");
}
