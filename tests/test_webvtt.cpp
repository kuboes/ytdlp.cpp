// Tests for webvtt, against oracle vectors generated from Python yt_dlp.webvtt.
#include "test_common.hpp"
#include "../src/webvtt.hpp"
#include "../vectors/webvtt_vectors.hpp"
using namespace ytdlp;
static std::string from_hex_str(const std::string& h){ auto v = from_hex(h); return std::string(v.begin(), v.end()); }

int main() {
    for (auto& vec : kWebvttVectors) {
        std::string input = from_hex_str(vec.input_hex);
        auto blocks = parse_fragment(input);
        // write_into round-trip must equal Python's write_into output
        std::string out;
        std::vector<Block> cues;
        for (auto& b : blocks) { b.write_into(out); if (b.kind == BlockKind::Cue) cues.push_back(b); }
        CHECK_EQ(hex_str(std::vector<uint8_t>(out.begin(), out.end())), vec.output_hex);
        CHECK_EQ(cues.size(), vec.cues.size());
        for (size_t i = 0; i < cues.size() && i < vec.cues.size(); ++i) {
            CHECK(cues[i].id == vec.cues[i].id);
            CHECK_EQ(cues[i].start, vec.cues[i].start);
            CHECK_EQ(cues[i].end, vec.cues[i].end);
            CHECK(cues[i].settings == vec.cues[i].settings);
            CHECK_EQ(cues[i].text, vec.cues[i].text);
            // as_json / from_json round-trip (hls.py dedup path)
            auto back = Block::from_json(cues[i].as_json());
            CHECK(back == cues[i]);
            CHECK_EQ(back.as_json(), cues[i].as_json());
        }
        // parse(write_into) again == same cues (Python round-trip check)
        auto blocks2 = parse_fragment(out);
        std::vector<Block> cues2;
        for (auto& b : blocks2) if (b.kind == BlockKind::Cue) cues2.push_back(b);
        CHECK_EQ(cues2.size(), cues.size());
        for (size_t i = 0; i < cues2.size() && i < cues.size(); ++i) CHECK(cues2[i] == cues[i]);
    }
    // format_ts / parse_ts spot checks (90kHz ticks)
    CHECK_EQ(format_ts(0), "00:00:00.000");
    CHECK_EQ(format_ts(90000), "00:00:01.000");
    CHECK_EQ(format_ts(135000), "00:00:01.500");
    CHECK_EQ(format_ts(parse_ts_to_ticks(1, 2, 3, 456)), "01:02:03.456");
    // hinges (hls.py dedup): end == other.start, same text/settings
    {
        auto bs = parse_fragment("WEBVTT\n\n00:00.000 --> 00:01.000\nSame\n");
        auto c1 = bs[1];
        Block c2 = c1; c2.start = c1.end; c2.end = c1.end + 90000;
        CHECK(c1.hinges(c2));
        Block c3 = c1; c3.text = "Different\n";
        CHECK(!c1.hinges(c3));
    }
    // Magic fields: timestamp map
    {
        auto bs = parse_fragment("WEBVTT\nX-TIMESTAMP-MAP=LOCAL:00:00:00.000,MPEGTS:900000\n\n00:00.000 --> 00:01.000\nX\n");
        CHECK(bs[0].kind == BlockKind::Magic);
        CHECK(bs[0].mpegts.has_value() && *bs[0].mpegts == 900000);
        CHECK(bs[0].local.has_value() && *bs[0].local == 0);
    }
    // BOM: Python strips it in Magic, write_into has no BOM
    {
        std::string bom = "\xEF\xBB\xBFWEBVTT\n\n00:00.000 --> 00:01.000\nBOM cue\n";
        auto bs = parse_fragment(bom);
        CHECK_EQ(bs.size(), 2u);
        std::string out; for (auto& b : bs) b.write_into(out);
        CHECK(out.rfind("WEBVTT\n", 0) == 0);
    }
    // Parse errors (Python raises ParseError)
    CHECK_THROWS(parse_fragment("NOTWEBVTT\n\n00:00.000 --> 00:01.000\nX\n"));
    CHECK_THROWS(parse_fragment("WEBVTT\n\nnot a cue at all\n"));
    CHECK_THROWS(parse_fragment("WEBVTT\n\n00:00.000 --> bad\nX\n"));
    return test_finish("webvtt");
}
