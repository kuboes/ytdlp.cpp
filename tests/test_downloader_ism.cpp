// Tests for downloader_ism (IsmFD + write_piff_header +
// extract_box_data).  Network is a fake UrlOpener -- nothing real is
// executed.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <unistd.h>

#include "downloader_ism.hpp"
#include "networking.hpp"
#include "test_common.hpp"
#include "utils_errors.hpp"
#include "utils_misc.hpp"  // LockedFile

using namespace ytdlp;

namespace {

std::string tmpdir(const std::string& name) {
    std::string dir = "/tmp/ism_" + name + "_" + std::to_string((long long)getpid());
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

void put_u32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back((uint8_t)(v >> 24));
    out.push_back((uint8_t)(v >> 16));
    out.push_back((uint8_t)(v >> 8));
    out.push_back((uint8_t)v);
}

std::vector<uint8_t> box(const std::string& type, const std::vector<uint8_t>& payload) {
    std::vector<uint8_t> out;
    put_u32(out, (uint32_t)(8 + payload.size()));
    out.insert(out.end(), type.begin(), type.end());
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}

// Walk top-level boxes; return the payload of the first box of type t.
std::vector<uint8_t> find_box(const std::vector<uint8_t>& data, const std::string& t) {
    size_t pos = 0;
    while (pos + 8 <= data.size()) {
        uint32_t size = ((uint32_t)data[pos] << 24) | ((uint32_t)data[pos + 1] << 16) |
                        ((uint32_t)data[pos + 2] << 8) | data[pos + 3];
        std::string type(data.begin() + (long)pos + 4, data.begin() + (long)pos + 8);
        if (type == t) {
            return {data.begin() + (long)pos + 8, data.begin() + (long)pos + size};
        }
        if (size < 8) break;
        pos += size;
    }
    return {};
}

uint32_t be32_at(const std::vector<uint8_t>& d, size_t off) {
    return ((uint32_t)d[off] << 24) | ((uint32_t)d[off + 1] << 16) |
           ((uint32_t)d[off + 2] << 8) | d[off + 3];
}

// A fragment: moof > traf > tfhd(track_id) + payload bytes.
std::vector<uint8_t> make_fragment(uint32_t track_id, const std::string& payload) {
    std::vector<uint8_t> tfhd_payload = {0, 0, 0, 0};  // version + flags
    put_u32(tfhd_payload, track_id);
    auto tfhd = box("tfhd", tfhd_payload);
    auto traf = box("traf", tfhd);
    auto moof = box("moof", traf);
    moof.insert(moof.end(), payload.begin(), payload.end());
    return moof;
}

struct FakeOpener {
    std::map<std::string, std::vector<uint8_t>> bodies;
    UrlOpener as_opener() {
        return [this](const Request& req) {
            auto it = bodies.find(req.url());
            if (it == bodies.end()) {
                auto resp = std::make_shared<Response>(
                    std::vector<uint8_t>{}, req.url(),
                    std::vector<std::pair<std::string, std::string>>{}, 404, "Not Found");
                throw HTTPError(resp);
            }
            return std::make_shared<Response>(
                it->second, req.url(),
                std::vector<std::pair<std::string, std::string>>{}, 200);
        };
    }
};

Value audio_params() {
    return Value::object({{"track_id", Value(1.0)},
                          {"fourcc", Value("AACL")},
                          {"duration", Value(1000.0)},
                          {"timescale", Value(1000.0)},
                          {"language", Value("und")},
                          {"stream_type", Value("audio")},
                          {"sampling_rate", Value(44100.0)}});
}

std::vector<uint8_t> write_header_to_bytes(const Value& params) {
    std::string dir = tmpdir("hdr");
    std::string path = dir + "/hdr.bin";
    OutputSink sink;
    sink.file = LockedFile(path, "wb");
    write_piff_header(sink, params);
    sink.close();
    std::string content = read_file(path);
    return to_bytes(content);
}

Value ism_info(const std::vector<std::string>& seg_urls) {
    Value::Array frags;
    for (const auto& u : seg_urls) frags.push_back(Value::object({{"url", Value(u)}}));
    Value info = Value::object({{"url", Value("https://x/v.ism")},
                                {"id", Value("test")},
                                {"ext", Value("mp4")},
                                {"title", Value("test")}});
    info.set("fragments", Value(frags));
    info.set("_download_params", audio_params());
    return info;
}

}  // namespace

int main() {
    // ---- extract_box_data ----
    {
        auto frag = make_fragment(7, "SEGDATA");
        auto tfhd = extract_box_data(frag, {"moof", "traf", "tfhd"});
        CHECK_EQ(tfhd.size(), (size_t)8);
        CHECK_EQ(be32_at(tfhd, 4), 7u);
        CHECK_THROWS(extract_box_data(frag, {"moof", "traf", "nope"}));
        CHECK_THROWS(extract_box_data(to_bytes("short"), {"moof"}));
    }
    {
        // Skips unrelated boxes before the match.
        std::vector<uint8_t> data;
        auto junk = box("free", to_bytes("XXXX"));
        data.insert(data.end(), junk.begin(), junk.end());
        auto want = box("tgtt", to_bytes("PAYLOAD"));
        data.insert(data.end(), want.begin(), want.end());
        CHECK_EQ(extract_box_data(data, {"tgtt"}), to_bytes("PAYLOAD"));
    }

    // ---- write_piff_header ----
    {
        auto bytes = write_header_to_bytes(audio_params());
        CHECK(bytes.size() > 100);
        // ftyp box first, major brand 'isml'.
        CHECK_EQ(std::string(bytes.begin() + 4, bytes.begin() + 8), "ftyp");
        CHECK_EQ(std::string(bytes.begin() + 8, bytes.begin() + 12), "isml");
        CHECK(std::string(bytes.begin(), bytes.end()).find("piff") != std::string::npos);
        // moov contains mvhd/tkhd/mdia/mvex; sample entry mp4a.
        auto moov = find_box(bytes, "moov");
        CHECK(!moov.empty());
        CHECK(find_box(moov, "mvhd").size() > 0);
        CHECK(find_box(moov, "trak").size() > 0);
        CHECK(find_box(moov, "mvex").size() > 0);
        CHECK(std::string(bytes.begin(), bytes.end()).find("mp4a") != std::string::npos);
        CHECK(std::string(bytes.begin(), bytes.end()).find("SoundHandler") != std::string::npos);
        // tkhd track_id == 1 at payload offset 20 (after version/flags
        // + creation + modification).
        auto trak = find_box(moov, "trak");
        auto tkhd = find_box(trak, "tkhd");
        CHECK_EQ(be32_at(tkhd, 4 + 8 + 8), 1u);
    }
    {
        // Video H264 with codec_private_data (00000001 + sps + 00000001 + pps).
        Value p = Value::object({{"track_id", Value(2.0)},
                                 {"fourcc", Value("H264")},
                                 {"duration", Value(2000.0)},
                                 {"stream_type", Value("video")},
                                 {"width", Value(640.0)},
                                 {"height", Value(360.0)},
                                 {"codec_private_data",
                                  Value("000000016764001facd940780a7e0000000168ebecb22c")}});
        auto bytes = write_header_to_bytes(p);
        CHECK(std::string(bytes.begin(), bytes.end()).find("avc1") != std::string::npos);
        CHECK(std::string(bytes.begin(), bytes.end()).find("avcC") != std::string::npos);
        CHECK(std::string(bytes.begin(), bytes.end()).find("VideoHandler") != std::string::npos);
        auto moov = find_box(bytes, "moov");
        auto trak = find_box(moov, "trak");
        auto tkhd = find_box(trak, "tkhd");
        CHECK_EQ(be32_at(tkhd, 4 + 8 + 8), 2u);
    }
    {
        // Text TTML.
        Value p = Value::object({{"track_id", Value(3.0)},
                                 {"fourcc", Value("TTML")},
                                 {"duration", Value(500.0)},
                                 {"stream_type", Value("text")}});
        auto bytes = write_header_to_bytes(p);
        CHECK(std::string(bytes.begin(), bytes.end()).find("stpp") != std::string::npos);
    }
    {
        // Unknown stream type / fourcc -> error.
        Value p = audio_params();
        p.set("stream_type", Value("bogus"));
        CHECK_THROWS(write_header_to_bytes(p));
        Value p2 = audio_params();
        p2.set("fourcc", Value("XXXX"));
        CHECK_THROWS(write_header_to_bytes(p2));
    }

    // ---- real_download ----
    {
        std::string dir = tmpdir("native");
        FakeOpener opener;
        opener.bodies["https://x/seg1.m4s"] = make_fragment(7, "SEG1");
        opener.bodies["https://x/seg2.m4s"] = make_fragment(7, "SEG2");
        IsmFD fd(YdlHooks(), Value::object({}), opener.as_opener());
        Value info = ism_info({"https://x/seg1.m4s", "https://x/seg2.m4s"});
        std::string out = dir + "/out.mp4";
        CHECK(fd.real_download(out, info));
        std::string content = read_file(out);
        CHECK(content.find("isml") != std::string::npos);
        CHECK(content.find("moov") != std::string::npos);
        CHECK(content.find("SEG1") != std::string::npos);
        CHECK(content.find("SEG2") != std::string::npos);
        // Track id 7 (from tfhd) landed in tkhd.
        auto bytes = to_bytes(content);
        auto moov = find_box(bytes, "moov");
        auto trak = find_box(moov, "trak");
        auto tkhd = find_box(trak, "tkhd");
        CHECK_EQ(be32_at(tkhd, 4 + 8 + 8), 7u);
        // PIFF header written once (one moov box at the top level).
        size_t moov_count = 0, pos = 0;
        while (pos + 8 <= bytes.size()) {
            uint32_t size = be32_at(bytes, pos);
            std::string type(bytes.begin() + (long)pos + 4, bytes.begin() + (long)pos + 8);
            if (type == "moov") ++moov_count;
            if (size < 8) break;
            pos += size;
        }
        CHECK_EQ(moov_count, (size_t)1);
    }
    {
        // Test mode: first fragment only.
        std::string dir = tmpdir("testmode");
        FakeOpener opener;
        opener.bodies["https://x/seg1.m4s"] = make_fragment(7, "SEG1");
        opener.bodies["https://x/seg2.m4s"] = make_fragment(7, "SEG2");
        IsmFD fd(YdlHooks(), Value::object({{"test", Value(true)}}), opener.as_opener());
        Value info = ism_info({"https://x/seg1.m4s", "https://x/seg2.m4s"});
        std::string out = dir + "/out.mp4";
        CHECK(fd.real_download(out, info));
        std::string content = read_file(out);
        CHECK(content.find("SEG1") != std::string::npos);
        CHECK(content.find("SEG2") == std::string::npos);
    }
    {
        // Missing fragment (404) -> retried, then skipped by default
        // (skip_unavailable_fragments=true); the download still succeeds.
        std::string dir = tmpdir("missing");
        FakeOpener opener;
        opener.bodies["https://x/seg1.m4s"] = make_fragment(7, "SEG1");
        IsmFD fd(YdlHooks(), Value::object({}), opener.as_opener());
        Value info = ism_info({"https://x/seg1.m4s", "https://x/nope.m4s"});
        CHECK(fd.real_download(dir + "/out.mp4", info));
        CHECK(read_file(dir + "/out.mp4").find("SEG1") != std::string::npos);
    }
    {
        // Missing fragment with skip_unavailable_fragments=false -> false.
        std::string dir = tmpdir("missingfatal");
        FakeOpener opener;
        opener.bodies["https://x/seg1.m4s"] = make_fragment(7, "SEG1");
        IsmFD fd(YdlHooks(), Value::object({{"skip_unavailable_fragments", Value(false)}}),
                 opener.as_opener());
        Value info = ism_info({"https://x/seg1.m4s", "https://x/nope.m4s"});
        CHECK(!fd.real_download(dir + "/out.mp4", info));
    }

    return test_finish("downloader_ism");
}
