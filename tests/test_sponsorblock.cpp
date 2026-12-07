// Tests for postprocessor/sponsorblock.py.
// Python oracle: test/test_postprocessors.py has no SponsorBlock unit
// tests, so these cases are built from the module's documented behaviour
// plus a canned SponsorBlock API reply (the URL is checked exactly,
// including the sha256 prefix and the JSON-encoded query params).
#include "test_common.hpp"

#include "pp_sponsorblock.hpp"

using namespace ytdlp;

namespace {

PpYdl make_ydl_with_api(const std::string& body, std::string* seen_url) {
    PpYdl ydl;
    ydl.urlopen = [body, seen_url](const std::string& url,
                                   const std::map<std::string, std::string>&) {
        if (seen_url) *seen_url = url;
        return std::vector<uint8_t>(body.begin(), body.end());
    };
    return ydl;
}

SponsorBlockPP::Segment seg(double s, double e, const std::string& cat,
                            const std::string& desc = "", const std::string& action = "skip",
                            std::optional<double> vd = std::nullopt) {
    SponsorBlockPP::Segment out;
    out.start = s;
    out.end = e;
    out.category = cat;
    out.description = desc;
    out.action_type = action;
    out.video_duration = vd;
    return out;
}

}  // namespace

int main() {
    // ---- tables ----
    CHECK(SponsorBlockPP::categories().size() == 11);
    CHECK(SponsorBlockPP::non_skippable_categories().size() == 2);
    CHECK(SponsorBlockPP::poi_categories().size() == 1);

    // ---- segments_url: hash prefix + urlencoded JSON params ----
    {
        PpYdl ydl;
        SponsorBlockPP pp(&ydl, {"sponsor", "intro"});
        std::string url = pp.segments_url("dQw4w9WgXcQ", "YouTube");
        // sha256("dQw4w9WgXcQ") starts with 5f6b...
        CHECK(url.rfind("https://sponsor.ajay.app/api/skipSegments/", 0) == 0);
        CHECK(url.find("service=YouTube") != std::string::npos);
        CHECK(url.find("categories=%5B%22sponsor%22%2C%22intro%22%5D") != std::string::npos);
        CHECK(url.find("actionTypes=%5B%22skip%22%2C%22poi%22%2C%22chapter%22%5D") !=
              std::string::npos);
        CHECK_EQ(sha256_hex("dQw4w9WgXcQ").substr(0, 4), url.substr(42, 4));
        CHECK_EQ(url.substr(42, 4), "5f6b");
    }
    {
        // Non-URL api gets https:// prepended (Python __init__).
        PpYdl ydl;
        SponsorBlockPP pp(&ydl, {}, "sponsor.example.com");
        CHECK_EQ(pp.api_url(), "https://sponsor.example.com");
        SponsorBlockPP pp2(&ydl, {}, "http://localhost:8080");
        CHECK_EQ(pp2.api_url(), "http://localhost:8080");
    }

    // ---- sponsor_chapters_from_segments: filtering rules ----
    {
        PpYdl ydl;
        SponsorBlockPP pp(&ydl);
        auto ch = pp.sponsor_chapters_from_segments(
            {seg(10, 20, "sponsor", "", "skip", 100), seg(30, 40, "intro", "", "skip", 100)}, 100);
        CHECK_EQ(ch.size(), 2u);
        CHECK_EQ(ch[0].get_string("title"), "Sponsor");
        CHECK_EQ(ch[0].get_string("type"), "skip");
        CHECK_EQ(ch[0].get_number("start_time"), 10);
        CHECK_EQ(ch[1].get_string("title"), "Intermission/Intro Animation");
        // _categories entry: (cat, start, end, title)
        const Value* cats = ch[0].find("_categories");
        CHECK(cats && cats->as_array().size() == 1);
        CHECK_EQ(cats->as_array()[0].as_array()[0].as_string(), "sponsor");
    }
    {
        // (0,0) whole-video segment is dropped; start<=1 snaps to 0;
        // end within 1s of duration snaps to duration; POI +1s.
        PpYdl ydl;
        SponsorBlockPP pp(&ydl);
        auto ch = pp.sponsor_chapters_from_segments(
            {seg(0, 0, "sponsor", "", "skip", 100), seg(0.5, 20, "sponsor", "", "skip", 100),
             seg(90, 99.5, "outro", "", "skip", 100),
             seg(50, 60, "poi_highlight", "", "poi", 100)},
            100);
        CHECK_EQ(ch.size(), 3u);
        CHECK_EQ(ch[0].get_number("start_time"), 0);
        CHECK_EQ(ch[1].get_number("end_time"), 100);
        CHECK_EQ(ch[2].get_number("end_time"), 61);  // POI +1s
        CHECK_EQ(ch[2].get_string("title"), "Highlight");
    }
    {
        // Duration mismatch: diff>=5 and ratio>=0.05 drops the segment.
        PpYdl ydl;
        std::vector<std::string> warns;
        ydl.report_warning = [&](const std::string& m) { warns.push_back(m); };
        SponsorBlockPP pp(&ydl);
        auto ch = pp.sponsor_chapters_from_segments(
            {seg(10, 20, "sponsor", "", "skip", 90)}, 100);
        CHECK(ch.empty());
        CHECK_EQ(warns.size(), 1u);
        // diff 10, but short segment ratio 10/10=1 -> dropped; long
        // segment with diff<5 and ratio<0.05 survives (3/80=0.0375).
        auto ch2 = pp.sponsor_chapters_from_segments(
            {seg(10, 90, "sponsor", "", "skip", 97)}, 100);
        CHECK_EQ(ch2.size(), 1u);
    }
    {
        // 'chapter' category uses the segment description as title.
        PpYdl ydl;
        SponsorBlockPP pp(&ydl);
        auto ch = pp.sponsor_chapters_from_segments(
            {seg(5, 15, "chapter", "My Chapter", "chapter", 60)}, 60);
        CHECK_EQ(ch.size(), 1u);
        CHECK_EQ(ch[0].get_string("title"), "My Chapter");
        CHECK_EQ(ch[0].get_string("type"), "chapter");
    }

    // ---- run_impl with a canned API reply ----
    {
        std::string seen;
        std::string body = R"([{"videoID": "abc123", "segments": [
            {"category": "sponsor", "actionType": "skip", "segment": [10, 20], "videoDuration": 120, "description": ""},
            {"category": "intro", "actionType": "skip", "segment": [0, 5], "videoDuration": 120, "description": ""}
        ]}, {"videoID": "other", "segments": [
            {"category": "sponsor", "actionType": "skip", "segment": [1, 2], "videoDuration": 120}
        ]}])";
        PpYdl ydl = make_ydl_with_api(body, &seen);
        SponsorBlockPP pp(&ydl);
        Value info = Value::object({
            {"id", Value("abc123")},
            {"extractor_key", Value("Youtube")},
            {"duration", Value(120)},
        });
        auto [files, out] = pp.run_wrapped(std::move(info));
        CHECK(files.empty());
        const Value* chs = out.find("sponsorblock_chapters");
        CHECK(chs && chs->as_array().size() == 2);
        CHECK_EQ(chs->as_array()[0].get_string("category"), "sponsor");
        CHECK_EQ(chs->as_array()[1].get_string("title"), "Intermission/Intro Animation");
        CHECK(seen.find("/api/skipSegments/") != std::string::npos);
        CHECK_EQ(pp.pp_key(), "SponsorBlock");
    }
    {
        // Unsupported extractor: no fetch, no chapters key.
        std::string seen;
        PpYdl ydl = make_ydl_with_api("[]", &seen);
        SponsorBlockPP pp(&ydl);
        Value info = Value::object({
            {"id", Value("x")}, {"extractor_key", Value("Vimeo")}, {"duration", Value(10)},
        });
        auto [files, out] = pp.run_wrapped(std::move(info));
        CHECK(out.find("sponsorblock_chapters") == nullptr);
        CHECK(seen.empty());
    }
    {
        // 404 from the API -> empty chapters (download_json nullopt).
        PpYdl ydl;
        ydl.urlopen = [](const std::string&, const std::map<std::string, std::string>&)
            -> std::vector<uint8_t> {
            throw HttpError(404, "not found");
        };
        SponsorBlockPP pp(&ydl);
        Value info = Value::object({
            {"id", Value("x")}, {"extractor_key", Value("Youtube")}, {"duration", Value(10)},
        });
        auto [files, out] = pp.run_wrapped(std::move(info));
        const Value* chs = out.find("sponsorblock_chapters");
        CHECK(chs && chs->as_array().empty());
    }

    return test_finish("sponsorblock");
}
