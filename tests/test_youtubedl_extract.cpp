// Tests for YoutubeDL extraction pipeline: extract_info / process_ie_result /
// process_video_result / format selection / _check_formats / subtitles /
// archive / writers (port of YoutubeDL.py extraction core).
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>

#include "cookies.hpp"
#include "downloader_common.hpp"
#include "test_common.hpp"
#include "youtubedl.hpp"

namespace fs = std::filesystem;
using namespace ytdlp;

static Value S(const char* s) { return Value(std::string(s)); }

static Value make_format(const std::string& id, const std::string& ext, int height,
                         const std::string& vcodec, const std::string& acodec, double tbr) {
    Value f = Value::object({
        {"format_id", S(id.c_str())},
        {"ext", S(ext.c_str())},
        {"vcodec", S(vcodec.c_str())},
        {"acodec", S(acodec.c_str())},
        {"tbr", Value(tbr)},
        {"url", S(("http://example.com/" + id + "." + ext).c_str())},
        {"protocol", S("http")},
    });
    if (height > 0) {
        f.set("height", Value(height));
        f.set("width", Value(height * 16 / 9));
    }
    return f;
}

static Value video_formats() {
    // DASH-style: video-only formats + one audio-only format, like real
    // YouTube.  (Python's 'bv' matches only video-only formats, 'best'
    // matches only merged formats, so merged fixtures made bv/best empty.)
    return Value::array({
        make_format("f360", "webm", 360, "vp9", "none", 500),
        make_format("f720", "mp4", 720, "avc1", "none", 1500),
        make_format("faudio", "m4a", 0, "none", "mp4a", 128),
        make_format("f1080", "mp4", 1080, "avc1", "none", 3000),
    });
}

static Value make_video(const std::string& id) {
    Value thumbs = Value::array({
        Value::object({{"id", S("0")}, {"url", S("http://example.com/thumb.jpg")},
                       {"width", Value(640)}, {"height", Value(360)}}),
        Value::object({{"id", S("1")}, {"url", S("http://example.com/thumb2.jpg")},
                       {"width", Value(1280)}, {"height", Value(720)}}),
    });
    Value subs = Value::object({
        {"en", Value::array({
                     Value::object({{"ext", S("vtt")}, {"url", S("http://example.com/en.vtt")}}),
                     Value::object({{"ext", S("srt")}, {"url", S("http://example.com/en.srt")}}),
                 })},
        {"fr", Value::array({
                     Value::object({{"ext", S("vtt")}, {"url", S("http://example.com/fr.vtt")}}),
                 })},
    });
    Value auto_caps = Value::object({
        {"de", Value::array({
                     Value::object({{"ext", S("vtt")}, {"url", S("http://example.com/de.vtt")}}),
                 })},
    });
    return Value::object({
        {"id", S(id.c_str())},
        {"title", S("Hello World")},
        {"duration", Value(125.0)},
        {"upload_date", S("20210101")},
        {"timestamp", Value(1609459200.0)},
        {"view_count", Value(1000)},
        {"formats", video_formats()},
        {"thumbnails", thumbs},
        {"subtitles", subs},
        {"automatic_captions", auto_caps},
        {"extractor", S("Fake")},
        {"extractor_key", S("Fake")},
        {"webpage_url", S("test://video")},
    });
}

struct FakeIE : InfoExtractor {
    mutable std::vector<std::string> calls;
    std::string ie_key() const override { return "Fake"; }
    bool suitable(const std::string& url) const override { return url.rfind("test://", 0) == 0; }
    std::optional<std::string> get_temp_id(const std::string& url) const override {
        if (url == "test://archived") return std::string("temp123");
        return std::nullopt;
    }
    Value extract(const std::string& url) override {
        calls.push_back(url);
        if (url == "test://video") return make_video("vid1");
        if (url == "test://live") {
            Value v = make_video("live1");
            v.set("is_live", Value(true));
            return v;
        }
        if (url == "test://noformats") {
            Value v = make_video("nf1");
            v.erase("formats");
            v.erase("url");
            return v;
        }
        if (url == "test://playlist") {
            Value entries = Value::array({});
            for (int i = 1; i <= 3; ++i) {
                Value e = make_video("e" + std::to_string(i));
                e.set("title", S(("Entry " + std::to_string(i)).c_str()));
                entries.as_array().push_back(e);
            }
            return Value::object({{"_type", S("playlist")}, {"id", S("pl1")},
                                  {"title", S("My Playlist")}, {"entries", entries},
                                  {"extractor", S("Fake")}, {"extractor_key", S("Fake")},
                                  {"webpage_url", S("test://playlist")}});
        }
        if (url == "test://url")
            return Value::object({{"_type", S("url")}, {"id", S("u1")},
                                  {"url", S("test://video")},
                                  {"extractor", S("Fake")}, {"extractor_key", S("Fake")}});
        if (url == "test://transparent")
            return Value::object({{"_type", S("url_transparent")}, {"id", S("t1")},
                                  {"url", S("test://video")}, {"title", S("Outer Title")},
                                  {"extractor", S("Fake")}, {"extractor_key", S("Fake")}});
        if (url == "test://archived") return make_video("temp123");
        return Value();
    }
};

struct FakeState {
    std::vector<std::string> files;
    bool ok = true;
};

struct FakeFD : FileDownloader {
    std::shared_ptr<FakeState> st;
    FakeFD(YdlHooks hooks, Value params, std::shared_ptr<FakeState> s)
        : FileDownloader(hooks, params), st(std::move(s)) {}
    std::string fd_name() const override { return "fake"; }
    bool real_download(const std::string& filename, const Value& info_dict) override {
        (void)info_dict;
        st->files.push_back(filename);
        if (!st->ok) return false;
        std::ofstream out(filename, std::ios::binary);
        out << "data";
        return true;
    }
};

struct Cap {
    std::string screen, err, out;
};

static YoutubeDL make_ydl(Value params, Cap& cap, std::shared_ptr<FakeIE> ie,
                          std::shared_ptr<FakeState> fd_state = nullptr) {
    YdlSinks sinks;
    sinks.screen = [&cap](const std::string& s) { cap.screen += s; };
    sinks.error = [&cap](const std::string& s) { cap.err += s; };
    sinks.out = [&cap](const std::string& s) { cap.out += s; };
    YoutubeDL ydl(params, std::move(sinks));
    ydl.add_info_extractor(ie);
    // Default opener: 404 for everything (thumbnails stay unprobed).
    // Tests that need real bytes override it with set_urlopener.
    ydl.set_urlopener([](const std::string&, const std::string&, const HTTPHeaderDict&) {
        return std::optional<UrlOpenResult>(UrlOpenResult{404, "", {}});
    });
    if (fd_state) {
        ydl.set_downloader_factory(
            [fd_state](const std::string&, const Value& p, const YdlHooks& h) {
                return std::make_unique<FakeFD>(h, p, fd_state);
            });
    }
    return ydl;
}


// extract_info returns optional<Value>; unwrap to a null Value on failure.
static Value extract(YoutubeDL& ydl, const std::string& url, bool download = true,
                     bool process = true,
                     const std::optional<std::string>& ie_key = std::nullopt) {
    auto r = ydl.extract_info(url, download, ie_key, Value::object({}), process);
    return r.has_value() ? *r : Value();
}

static std::string get_s(const Value& v, const char* key) {
    const Value* f = v.find(key);
    return (f && f->is_string()) ? f->as_string() : std::string();
}

static void test_extract_info() {
    auto ie = std::make_shared<FakeIE>();
    Cap cap;
    YoutubeDL ydl = make_ydl(Value::object({}), cap, ie);

    // process=False: returns the raw ie_result, no download.
    Value r = extract(ydl, "test://video", true, false);
    CHECK(!r.is_null());
    CHECK_EQ(get_s(r, "id"), "vid1");
    CHECK_EQ(get_s(r, "title"), "Hello World");
    CHECK(ie->calls.size() == 1);

    // process=True, download=False: full pipeline, format selection happens.
    Value r2 = extract(ydl, "test://video", false);
    CHECK_EQ(get_s(r2, "id"), "vid1");
    // Default spec is bestvideo*+bestaudio/best -> merged f1080+faudio.
    CHECK_EQ(get_s(r2, "format_id"), "f1080+faudio");
    CHECK_EQ(get_s(r2, "ext"), "mp4");
    const Value* fmts = r2.find("formats");
    CHECK(fmts && fmts->is_array() && fmts->as_array().size() == 4);
    CHECK(fmts && get_s(fmts->as_array().back(), "format_id") == "f1080");  // sorted, best last
    CHECK_EQ(get_s(r2, "duration_string"), "2:05");
    CHECK(r2.find("_has_drm") == nullptr || !r2.find("_has_drm")->truthy());

    // url -> recursion into the target video.
    Value r3 = extract(ydl, "test://url", false);
    CHECK_EQ(get_s(r3, "id"), "vid1");

    // url_transparent: outer title wins, inner id kept.
    Value r4 = extract(ydl, "test://transparent", false);
    CHECK_EQ(get_s(r4, "id"), "vid1");
    CHECK_EQ(get_s(r4, "title"), "Outer Title");

    // No suitable extractor -> DownloadError propagates (download() turns
    // it into retcode 1; see test_download_and_writers).
    CHECK_THROWS(extract(ydl, "https://example.com/nothing", false));

    // ie_key filter: only the named extractor.
    Value r6 = extract(ydl, "test://video", false, true, "Fake");
    CHECK_EQ(get_s(r6, "id"), "vid1");

    // Video with no formats -> ExtractorError.
    CHECK_THROWS(extract(ydl, "test://noformats", false));
}

static void test_playlist() {
    auto ie = std::make_shared<FakeIE>();
    Cap cap;
    YoutubeDL ydl = make_ydl(Value::object({}), cap, ie);
    Value r = extract(ydl, "test://playlist", false);
    CHECK_EQ(get_s(r, "_type"), "playlist");
    CHECK_EQ(get_s(r, "title"), "My Playlist");
    const Value* entries = r.find("entries");
    CHECK(entries && entries->is_array() && entries->as_array().size() == 3);
    if (entries && entries->as_array().size() == 3) {
        const Value& e1 = entries->as_array()[0];
        const Value& e2 = entries->as_array()[1];
        CHECK(e1.find("playlist_index") && e1.find("playlist_index")->as_number() == 1);
        CHECK(e2.find("playlist_index") && e2.find("playlist_index")->as_number() == 2);
        CHECK_EQ(get_s(e1, "playlist"), "My Playlist");
        CHECK_EQ(get_s(e1, "format_id"), "f1080+faudio");
    }
    CHECK(cap.screen.find("My Playlist") != std::string::npos);

    // playlist_items: single index.
    Cap cap2;
    YoutubeDL ydl2 = make_ydl(Value::object({{"playlist_items", S("2")}}), cap2, ie);
    Value r2 = extract(ydl2, "test://playlist", false);
    const Value* e2 = r2.find("entries");
    CHECK(e2 && e2->is_array() && e2->as_array().size() == 1);
    if (e2 && e2->as_array().size() == 1)
        CHECK_EQ(get_s(e2->as_array()[0], "id"), "e2");

    // playlist_items: range.
    Cap cap3;
    YoutubeDL ydl3 = make_ydl(Value::object({{"playlist_items", S("1:2")}}), cap3, ie);
    Value r3 = extract(ydl3, "test://playlist", false);
    const Value* e3 = r3.find("entries");
    CHECK(e3 && e3->is_array() && e3->as_array().size() == 2);

    // playlist_items: reverse range.
    Cap cap4;
    YoutubeDL ydl4 = make_ydl(Value::object({{"playlist_items", S("3:1:-1")}}), cap4, ie);
    Value r4 = extract(ydl4, "test://playlist", false);
    const Value* e4 = r4.find("entries");
    CHECK(e4 && e4->is_array() && e4->as_array().size() == 3);
    if (e4 && e4->as_array().size() == 3)
        CHECK_EQ(get_s(e4->as_array()[0], "id"), "e3");

    // extract_flat: url result is returned as-is, not resolved.
    Cap cap5;
    YoutubeDL ydl5 = make_ydl(Value::object({{"extract_flat", Value(true)}}), cap5, ie);
    Value r5 = extract(ydl5, "test://url", false);
    CHECK_EQ(get_s(r5, "_type"), "url");
    CHECK_EQ(get_s(r5, "url"), "test://video");

    // playlist_items: comma list with a range.
    Cap cap6;
    YoutubeDL ydl6 = make_ydl(Value::object({{"playlist_items", S("1,3")}}), cap6, ie);
    Value r6 = extract(ydl6, "test://playlist", false);
    const Value* e6 = r6.find("entries");
    CHECK(e6 && e6->is_array() && e6->as_array().size() == 2);
    if (e6 && e6->as_array().size() == 2) {
        CHECK_EQ(get_s(e6->as_array()[0], "id"), "e1");
        CHECK_EQ(get_s(e6->as_array()[1], "id"), "e3");
    }
}

static Value base_info() {
    return Value::object({{"id", S("vid1")}, {"title", S("Hello World")},
                          {"view_count", Value(1000)}, {"upload_date", S("20210101")},
                          {"age_limit", Value(18)}, {"extractor", S("Fake")},
                          {"extractor_key", S("Fake")}});
}

static void test_match_entry() {
    // No params: nothing to reject.
    {
        Cap cap;
        YoutubeDL ydl = make_ydl(Value::object({}), cap, std::make_shared<FakeIE>());
        CHECK(!ydl.match_entry(base_info(), false).has_value());
    }
    // matchtitle mismatch / match.
    {
        Cap cap;
        YoutubeDL ydl = make_ydl(Value::object({{"matchtitle", S("zzz")}}), cap,
                                 std::make_shared<FakeIE>());
        auto reason = ydl.match_entry(base_info(), false);
        CHECK(reason.has_value());
        CHECK(reason->find("did not match") != std::string::npos);
    }
    {
        Cap cap;
        YoutubeDL ydl = make_ydl(Value::object({{"matchtitle", S("Hello")}}), cap,
                                 std::make_shared<FakeIE>());
        CHECK(!ydl.match_entry(base_info(), false).has_value());
    }
    // rejecttitle.
    {
        Cap cap;
        YoutubeDL ydl = make_ydl(Value::object({{"rejecttitle", S("World")}}), cap,
                                 std::make_shared<FakeIE>());
        auto reason = ydl.match_entry(base_info(), false);
        CHECK(reason.has_value());
        CHECK(reason->find("matched reject") != std::string::npos);
    }
    // min/max views.
    {
        Cap cap;
        YoutubeDL ydl = make_ydl(Value::object({{"min_views", Value(2000)}}), cap,
                                 std::make_shared<FakeIE>());
        auto reason = ydl.match_entry(base_info(), false);
        CHECK(reason.has_value());
        CHECK(reason->find("minimum view count") != std::string::npos);
    }
    {
        Cap cap;
        YoutubeDL ydl = make_ydl(Value::object({{"max_views", Value(10)}}), cap,
                                 std::make_shared<FakeIE>());
        auto reason = ydl.match_entry(base_info(), false);
        CHECK(reason.has_value());
        CHECK(reason->find("maximum view count") != std::string::npos);
    }
    // age_limit.
    {
        Cap cap;
        YoutubeDL ydl = make_ydl(Value::object({{"age_limit", Value(13)}}), cap,
                                 std::make_shared<FakeIE>());
        auto reason = ydl.match_entry(base_info(), false);
        CHECK(reason.has_value());
        CHECK(reason->find("age restricted") != std::string::npos);
    }
    {
        Cap cap;
        YoutubeDL ydl = make_ydl(Value::object({{"age_limit", Value(21)}}), cap,
                                 std::make_shared<FakeIE>());
        CHECK(!ydl.match_entry(base_info(), false).has_value());
    }
    // daterange.
    {
        Cap cap;
        YoutubeDL ydl = make_ydl(Value::object({{"daterange", S("20210101-20211231")}}), cap,
                                 std::make_shared<FakeIE>());
        CHECK(!ydl.match_entry(base_info(), false).has_value());
        YoutubeDL ydl2 = make_ydl(Value::object({{"daterange", S("20210102-20211231")}}), cap,
                                  std::make_shared<FakeIE>());
        auto reason = ydl2.match_entry(base_info(), false);
        CHECK(reason.has_value());
        CHECK(reason->find("not in range") != std::string::npos);
    }
    // break_on_reject raises.
    {
        Cap cap;
        YoutubeDL ydl = make_ydl(
            Value::object({{"matchtitle", S("zzz")}, {"break_on_reject", Value(true)}}), cap,
            std::make_shared<FakeIE>());
        CHECK_THROWS(ydl.match_entry(base_info(), false));
    }
    // Injected match_filter fn wins over the string form.
    {
        Cap cap;
        YoutubeDL ydl = make_ydl(Value::object({}), cap, std::make_shared<FakeIE>());
        ydl.set_match_filter_fn(
            [](const Value&, bool) { return std::optional<std::string>("filtered out"); });
        auto reason = ydl.match_entry(base_info(), false);
        CHECK(reason.has_value());
        CHECK_EQ(*reason, "filtered out");
    }
    // match_filter string expression.
    {
        Cap cap;
        YoutubeDL ydl = make_ydl(Value::object({{"match_filter", S("view_count > 500")}}), cap,
                                 std::make_shared<FakeIE>());
        CHECK(!ydl.match_entry(base_info(), false).has_value());
        YoutubeDL ydl2 = make_ydl(Value::object({{"match_filter", S("view_count > 5000")}}), cap,
                                  std::make_shared<FakeIE>());
        auto reason = ydl2.match_entry(base_info(), false);
        CHECK(reason.has_value());
    }
    // Download archive: recorded id is skipped.
    {
        const std::string arch = (fs::temp_directory_path() / "ydl_test_archive.txt").string();
        {
            std::ofstream out(arch);
            out << "fake vid1\n";
        }
        Cap cap;
        YoutubeDL ydl = make_ydl(Value::object({{"download_archive", S(arch.c_str())}}), cap,
                                 std::make_shared<FakeIE>());
        auto reason = ydl.match_entry(base_info(), false);
        CHECK(reason.has_value());
        CHECK(reason->find("already been recorded") != std::string::npos);
        fs::remove(arch);
    }
    // Archived temp id: extract_info skips extraction entirely.
    {
        const std::string arch = (fs::temp_directory_path() / "ydl_test_archive2.txt").string();
        {
            std::ofstream out(arch);
            out << "fake temp123\n";
        }
        auto ie = std::make_shared<FakeIE>();
        Cap cap;
        YoutubeDL ydl = make_ydl(Value::object({{"download_archive", S(arch.c_str())}}), cap, ie);
        Value r = extract(ydl, "test://archived", false);
        CHECK(r.is_null());
        CHECK(ie->calls.empty());
        CHECK(cap.screen.find("has already been recorded") != std::string::npos);
        fs::remove(arch);
    }
}

static std::string fmt_id(const Value& v) { return get_s(v, "format_id"); }

static void test_format_filter() {
    Cap cap;
    YoutubeDL ydl = make_ydl(Value::object({}), cap, std::make_shared<FakeIE>());
    Value f720 = make_format("f720", "mp4", 720, "avc1", "mp4a", 1500);
    Value f1080 = make_format("f1080", "mp4", 1080, "avc1", "mp4a", 3000);
    Value noheight = make_format("faudio", "m4a", 0, "none", "mp4a", 128);

    auto filt = ydl.build_format_filter("height<=720");
    CHECK(filt(f720));
    CHECK(!filt(f1080));
    CHECK(!filt(noheight));  // missing field fails without '?'
    auto filt_q = ydl.build_format_filter("height<=?720");
    CHECK(filt_q(noheight));  // none-inclusive
    CHECK(filt_q(f720));

    CHECK(ydl.build_format_filter("height>1080")(f1080) == false);
    CHECK(ydl.build_format_filter("height>=1080")(f1080));
    CHECK(ydl.build_format_filter("height<720")(f720) == false);
    CHECK(ydl.build_format_filter("tbr>1000")(f720));
    CHECK(ydl.build_format_filter("tbr<1000")(f720) == false);
    // Filesize suffixes: 1500 > 1K.
    Value sized = f720;
    sized.set("filesize", Value(1500));
    CHECK(ydl.build_format_filter("filesize>1K")(sized));
    CHECK(!ydl.build_format_filter("filesize>2K")(sized));

    CHECK(ydl.build_format_filter("ext=mp4")(f720));
    CHECK(!ydl.build_format_filter("ext=webm")(f720));
    CHECK(ydl.build_format_filter("ext^=mp")(f720));
    CHECK(ydl.build_format_filter("ext$=4")(f720));
    CHECK(ydl.build_format_filter("ext*=p")(f720));
    CHECK(ydl.build_format_filter("ext~=\"^mp.$\"")(f720));
    CHECK(!ydl.build_format_filter("ext~=\"^web\"")(f720));
    CHECK(ydl.build_format_filter("ext!=mp4")(f720) == false);  // '!' negation
    CHECK(ydl.build_format_filter("ext!=webm")(f720));
    CHECK(ydl.build_format_filter("vcodec=avc1")(f720));
    CHECK(ydl.build_format_filter("acodec=mp4a")(f720));
    // A space-joined pair is NOT one filter in Python either (SyntaxError);
    // multiple conditions go in separate brackets (see selector test below).
    CHECK_THROWS(ydl.build_format_filter("height<=720 ext=mp4"));
    // Bad spec throws.
    CHECK_THROWS(ydl.build_format_filter("bogus"));
    CHECK_THROWS(ydl.build_format_filter("height~~720"));
}

static void test_format_selector() {
    Cap cap;
    YoutubeDL ydl = make_ydl(Value::object({}), cap, std::make_shared<FakeIE>());
    std::vector<Value> fmts = video_formats().as_array();

    auto sel = [&](const std::string& spec) {
        return ydl.select_formats(fmts, ydl.build_format_selector(spec));
    };
    auto ids = [](const std::vector<Value>& v) {
        std::vector<std::string> out;
        for (const auto& f : v) out.push_back(fmt_id(f));
        return out;
    };

    // 'best'/'worst' match only merged formats (none here) -> empty.
    // Verified against Python: bv/ba/b* pick video-/audio-only best.
    CHECK(sel("best").empty());
    CHECK(sel("worst").empty());
    CHECK(sel("b.2").empty());
    CHECK(ids(sel("bv")) == std::vector<std::string>({"f1080"}));
    CHECK(ids(sel("ba")) == std::vector<std::string>({"faudio"}));
    CHECK(ids(sel("b*")) == std::vector<std::string>({"f1080"}));
    CHECK(ids(sel("bv.2")) == std::vector<std::string>({"f720"}));
    CHECK(ids(sel("mp4")) == std::vector<std::string>({"f1080"}));  // separate fallback
    CHECK(ids(sel("m4a")) == std::vector<std::string>({"faudio"}));
    CHECK(ids(sel("f720")) == std::vector<std::string>({"f720"}));
    CHECK(ids(sel("bv[height<=720]")) == std::vector<std::string>({"f720"}));
    CHECK(ids(sel("bv[height<=720][ext=mp4]")) == std::vector<std::string>({"f720"}));
    CHECK(ids(sel("bv[height<=720][ext=webm]")) == std::vector<std::string>({"f360"}));
    CHECK(sel("bv[height>2000]").empty());
    CHECK(sel("best[height<=720]").empty());
    CHECK(ids(sel("bv/ba")) == std::vector<std::string>({"f1080"}));
    CHECK(ids(sel("bv,ba")) == std::vector<std::string>({"f1080", "faudio"}));

    // Merge: one entry with requested_formats.
    auto merged = sel("bv+ba");
    CHECK(merged.size() == 1);
    if (merged.size() == 1) {
        CHECK_EQ(fmt_id(merged[0]), "f1080+faudio");
        CHECK_EQ(get_s(merged[0], "ext"), "mp4");
        const Value* rf = merged[0].find("requested_formats");
        CHECK(rf && rf->is_array() && rf->as_array().size() == 2);
    }
    auto merged2 = sel("(bv+ba)/b");
    CHECK(merged2.size() == 1);
    const Value* rf2 = merged2.size() == 1 ? merged2[0].find("requested_formats") : nullptr;
    CHECK(rf2 && rf2->is_array() && rf2->as_array().size() == 2);

    // all: every format, in reversed extractor order.
    CHECK(ids(sel("all")) ==
          std::vector<std::string>({"f1080", "faudio", "f720", "f360"}));
    // mergeall: dedups streams, keeps one video + one audio.
    auto mall = sel("mergeall");
    CHECK(mall.size() == 1);
    const Value* rfm = mall.size() == 1 ? mall[0].find("requested_formats") : nullptr;
    CHECK(rfm && rfm->is_array() && rfm->as_array().size() == 2);

    // Syntax errors.
    CHECK_THROWS(ydl.build_format_selector("bv+"));
    CHECK_THROWS(ydl.build_format_selector("bv[height<720"));
    CHECK_THROWS(ydl.build_format_selector("bv[height"));
    CHECK_THROWS(ydl.build_format_selector("bv//ba"));

    // get_format_selector: no format param -> nullopt fn (default spec).
    {
        Cap c2;
        YoutubeDL y2 = make_ydl(Value::object({}), c2, std::make_shared<FakeIE>());
        auto built = y2.get_format_selector();
        CHECK(!built.fn.has_value());
        CHECK(!built.interactive);
    }
    // format '-' -> interactive.
    {
        Cap c2;
        YoutubeDL y2 = make_ydl(Value::object({{"format", S("-")}}), c2,
                                std::make_shared<FakeIE>());
        auto built = y2.get_format_selector();
        CHECK(built.interactive);
    }
    // format 'best' -> a real fn.
    {
        Cap c2;
        YoutubeDL y2 = make_ydl(Value::object({{"format", S("best")}}), c2,
                                std::make_shared<FakeIE>());
        auto built = y2.get_format_selector();
        CHECK(built.fn.has_value());
        CHECK(!built.interactive);
    }
}

static void test_default_format_spec() {
    // prefer_best when outtmpl is '-' (stdout).
    {
        Cap cap;
        YoutubeDL ydl = make_ydl(Value::object({{"outtmpl", Value::object({{"default", S("-")}})}}), cap,
                                 std::make_shared<FakeIE>());
        Value info = make_video("vid1");
        CHECK_EQ(ydl.default_format_spec(info), "best/bestvideo+bestaudio");
    }
    // Normal case: ffmpeg is available here, so can_merge.
    {
        Cap cap;
        YoutubeDL ydl = make_ydl(Value::object({}), cap, std::make_shared<FakeIE>());
        Value info = make_video("vid1");
        CHECK_EQ(ydl.default_format_spec(info), "bestvideo*+bestaudio/best");
    }
    // Live without live_from_start: prefer best.
    {
        Cap cap;
        YoutubeDL ydl = make_ydl(Value::object({}), cap, std::make_shared<FakeIE>());
        Value info = make_video("live1");
        info.set("is_live", Value(true));
        CHECK_EQ(ydl.default_format_spec(info), "best/bestvideo+bestaudio");
    }
    // Live with live_from_start: merge spec.
    {
        Cap cap;
        YoutubeDL ydl = make_ydl(Value::object({{"live_from_start", Value(true)}}), cap,
                                 std::make_shared<FakeIE>());
        Value info = make_video("live1");
        info.set("is_live", Value(true));
        CHECK_EQ(ydl.default_format_spec(info), "bestvideo*+bestaudio/best");
    }
}

static void test_check_formats() {
    auto fd_state = std::make_shared<FakeState>();
    Cap cap;
    YoutubeDL ydl = make_ydl(Value::object({}), cap, std::make_shared<FakeIE>(), fd_state);

    Value f_ok = make_format("f720", "mp4", 720, "avc1", "mp4a", 1500);
    f_ok.set("__working", Value(true));
    Value f_bad = make_format("f360", "webm", 360, "vp9", "opus", 500);
    f_bad.set("__working", Value(false));
    Value f_new = make_format("f1080", "mp4", 1080, "avc1", "mp4a", 3000);

    // Preset __working is respected, no download attempted for those.
    auto out = ydl.check_formats({f_ok, f_bad, f_new});
    CHECK(out.size() == 2);
    CHECK(fmt_id(out[0]) == "f720");
    CHECK(fmt_id(out[1]) == "f1080");
    CHECK(out[1].find("__working") && out[1].find("__working")->truthy());
    CHECK(fd_state->files.size() == 1);  // only f1080 was tested

    // Failing download drops the format.
    fd_state->ok = false;
    Value f_new2 = make_format("f720", "mp4", 720, "avc1", "mp4a", 1500);
    auto out2 = ydl.check_formats({f_new2});
    CHECK(out2.empty());
    fd_state->ok = true;

    // check_formats='selected' tests every candidate via the selector path.
    Cap cap2;
    YoutubeDL ydl2 = make_ydl(Value::object({{"check_formats", S("selected")}}), cap2,
                              std::make_shared<FakeIE>(), fd_state);
    auto fd_state2 = fd_state;
    size_t before = fd_state2->files.size();
    Value info = make_video("vid1");
    Value r = extract(ydl2, "test://video", false);
    CHECK_EQ(get_s(r, "format_id"), "f1080+faudio");
    CHECK(fd_state2->files.size() > before);  // formats were tested
}

static void test_process_video_result() {
    // listformats prints the table and does not download.
    {
        Cap cap;
        YoutubeDL ydl = make_ydl(Value::object({{"listformats", Value(true)}}), cap,
                                 std::make_shared<FakeIE>());
        Value r = extract(ydl, "test://video", false);
        CHECK(cap.screen.find("Available formats") != std::string::npos);
        CHECK(cap.out.find("f720") != std::string::npos);
        CHECK(cap.out.find("f1080") != std::string::npos);
        CHECK(cap.out.find("1280x720") != std::string::npos);
        CHECK_EQ(get_s(r, "id"), "vid1");
    }
    // format param selects exactly what was asked (download=False, so no
    // requested_downloads is recorded yet).
    {
        Cap cap;
        YoutubeDL ydl = make_ydl(Value::object({{"format", S("f720")}}), cap,
                                 std::make_shared<FakeIE>());
        Value r = extract(ydl, "test://video", false);
        CHECK_EQ(get_s(r, "format_id"), "f720");
        CHECK(r.find("requested_downloads") == nullptr);
    }
    // Merged selection records both formats.
    {
        Cap cap;
        YoutubeDL ydl = make_ydl(Value::object({{"format", S("bv+ba")}}), cap,
                                 std::make_shared<FakeIE>());
        Value r = extract(ydl, "test://video", false);
        const Value* rf = r.find("requested_formats");
        CHECK(rf && rf->is_array() && rf->as_array().size() == 2);
        CHECK_EQ(get_s(r, "format_id"), "f1080+faudio");
    }
    // No formats at all (and no url) raises.
    {
        Cap cap;
        YoutubeDL ydl = make_ydl(Value::object({}), cap, std::make_shared<FakeIE>());
        CHECK_THROWS(extract(ydl, "test://noformats", false));
    }
    // ignore_no_formats_error: warning only, no throw.
    {
        Cap cap;
        YoutubeDL ydl = make_ydl(Value::object({{"ignore_no_formats_error", Value(true)}}), cap,
                                 std::make_shared<FakeIE>());
        Value r = extract(ydl, "test://noformats", false);
        CHECK(r.is_null() || get_s(r, "id") == "nf1");
    }
    // sanitize_info: keys + private-key stripping.
    {
        Cap cap;
        YoutubeDL ydl = make_ydl(Value::object({}), cap, std::make_shared<FakeIE>());
        Value info = make_video("vid1");
        info.set("__private", S("secret"));
        info.set("formats", Value::array({}));
        Value s = ydl.sanitize_info(info, true);
        CHECK_EQ(get_s(s, "_type"), "video");
        CHECK(s.find("_version") != nullptr);
        CHECK(s.find("__private") == nullptr);
        CHECK(s.find("epoch") != nullptr);
    }
}

static void test_subtitles() {
    Cap cap;
    YoutubeDL ydl = make_ydl(Value::object({}), cap, std::make_shared<FakeIE>());
    Value subs = make_video("vid1").find("subtitles")->deep_copy();
    Value auto_caps = make_video("vid1").find("automatic_captions")->deep_copy();

    // Default: writesubtitles picks 'en', last (best) format.
    {
        Cap c2;
        YoutubeDL y2 = make_ydl(Value::object({{"writesubtitles", Value(true)}}), c2,
                                std::make_shared<FakeIE>());
        Value r = y2.process_subtitles("vid1", subs, auto_caps);
        CHECK(!r.is_null());
        CHECK(r.find("en") != nullptr);
        CHECK(r.find("fr") == nullptr);
        CHECK_EQ(get_s(*r.find("en"), "ext"), "srt");
    }
    // subtitleslangs picks the requested language.
    {
        Cap c2;
        YoutubeDL y2 = make_ydl(
            Value::object({{"writesubtitles", Value(true)},
                           {"subtitleslangs", Value::array({S("fr")})}}),
            c2, std::make_shared<FakeIE>());
        Value r = y2.process_subtitles("vid1", subs, auto_caps);
        CHECK(r.find("fr") != nullptr);
        CHECK(r.find("en") == nullptr);
    }
    // allsubtitles: every language.
    {
        Cap c2;
        YoutubeDL y2 = make_ydl(
            Value::object({{"writesubtitles", Value(true)}, {"allsubtitles", Value(true)}}), c2,
            std::make_shared<FakeIE>());
        Value r = y2.process_subtitles("vid1", subs, auto_caps);
        CHECK(r.find("en") != nullptr);
        CHECK(r.find("fr") != nullptr);
    }
    // subtitlesformat forces the format.
    {
        Cap c2;
        YoutubeDL y2 = make_ydl(
            Value::object({{"writesubtitles", Value(true)}, {"subtitlesformat", S("vtt")}}), c2,
            std::make_shared<FakeIE>());
        Value r = y2.process_subtitles("vid1", subs, auto_caps);
        CHECK_EQ(get_s(*r.find("en"), "ext"), "vtt");
    }
    // Automatic captions when writeautomaticsub is set.
    {
        Cap c2;
        YoutubeDL y2 = make_ydl(
            Value::object({{"writeautomaticsub", Value(true)}}), c2,
            std::make_shared<FakeIE>());
        Value r = y2.process_subtitles("vid1", Value::object({}), auto_caps);
        CHECK(r.find("de") != nullptr);
    }
    // Nothing requested -> null.
    {
        Value r = ydl.process_subtitles("vid1", subs, auto_caps);
        CHECK(r.is_null());
    }
    // subtitleslangs 'all' with a bad regex is rejected by the parser.
    {
        Cap c2;
        YoutubeDL y2 = make_ydl(
            Value::object({{"writesubtitles", Value(true)},
                           {"subtitleslangs", Value::array({S("en"), S("-fr")})}}),
            c2, std::make_shared<FakeIE>());
        Value r = y2.process_subtitles("vid1", subs, auto_caps);
        CHECK(r.find("en") != nullptr);
        CHECK(r.find("fr") == nullptr);
    }
}

static void test_fill_common_fields() {
    Cap cap;
    YoutubeDL ydl = make_ydl(Value::object({}), cap, std::make_shared<FakeIE>());

    Value info = Value::object({
        {"id", S("vid1")}, {"title", S("Hello")}, {"duration", Value(125.0)},
        {"timestamp", Value(1609459200.0)}, {"release_date", S("20210101")},
        {"is_live", Value(false)}, {"was_live", Value(false)},
        {"chapter", S("Ch1")}, {"season_number", Value(2)}, {"episode_number", Value(3)},
        {"artist", S("Solo")},
    });
    ydl.fill_common_fields(info, true);
    CHECK_EQ(get_s(info, "duration_string"), "2:05");
    CHECK_EQ(get_s(info, "upload_date"), "20210101");
    CHECK(info.find("release_year") && info.find("release_year")->as_number() == 2021);
    CHECK_EQ(get_s(info, "live_status"), "not_live");
    CHECK_EQ(get_s(info, "fulltitle"), "Hello");
    CHECK_EQ(get_s(info, "chapter"), "Ch1");
    // Deprecated multivalue key: artist -> artists.
    const Value* artists = info.find("artists");
    CHECK(artists && artists->is_array() && artists->as_array().size() == 1 &&
          artists->as_array()[0].is_string() &&
          artists->as_array()[0].as_string() == "Solo");
    // Season/episode auto titles.
    CHECK_EQ(get_s(info, "season"), "Season 2");
    CHECK_EQ(get_s(info, "episode"), "Episode 3");

    // Timestamp-derived upload_date + live status from is_live.
    Value live = Value::object({{"id", S("l1")}, {"title", S("L")},
                                {"timestamp", Value(1609459200.0)}, {"is_live", Value(true)}});
    ydl.fill_common_fields(live, true);
    CHECK_EQ(get_s(live, "upload_date"), "20210101");
    CHECK_EQ(get_s(live, "live_status"), "is_live");
}

static void test_thumbnails() {
    Cap cap;
    YoutubeDL ydl = make_ydl(Value::object({}), cap, std::make_shared<FakeIE>());
    ydl.set_urlopener([](const std::string& url, const std::string&, const HTTPHeaderDict&) {
        if (url == "http://example.com/thumb.jpg")
            return std::optional<UrlOpenResult>(UrlOpenResult{200, "bytes", {}});
        return std::optional<UrlOpenResult>(UrlOpenResult{404, "", {}});
    });

    Value thumbs = Value::array({
        Value::object({{"id", S("1")}, {"url", S("http://example.com/thumb2.jpg")},
                       {"width", Value(1280)}, {"height", Value(720)}}),
        Value::object({{"id", S("0")}, {"url", S("http://example.com/thumb.jpg")},
                       {"width", Value(640)}, {"height", Value(360)}}),
    });
    ydl.sort_thumbnails(thumbs);
    CHECK_EQ(get_s(thumbs.as_array()[0], "id"), "0");  // smaller first
    CHECK_EQ(get_s(thumbs.as_array()[1], "id"), "1");

    Value info = Value::object({{"id", S("vid1")}, {"thumbnails", thumbs}});
    ydl.sanitize_thumbnails(info);
    const Value* t = info.find("thumbnails");
    CHECK(t && t->is_array() && t->as_array().size() == 2);
    if (t && t->as_array().size() == 2) {
        // Resolution is derived from width/height; no network probe happens
        // here (filesize is only probed when check_formats is set).
        CHECK(t->as_array()[0].find("resolution") != nullptr);
        CHECK_EQ(get_s(t->as_array()[0], "resolution"), "640x360");
        CHECK_EQ(get_s(t->as_array()[1], "resolution"), "1280x720");
        CHECK(t->as_array()[0].find("filesize") == nullptr);
    }
}

static void test_headers_and_render() {
    Cap cap;
    YoutubeDL ydl = make_ydl(
        Value::object({{"http_headers", Value::object({{"User-Agent", S("UA1")}})}}), cap,
        std::make_shared<FakeIE>());
    Value info = make_video("vid1");
    info.set("http_headers", Value::object({{"X-Test", S("1")}}));
    info.set("__x_forwarded_for_ip", S("1.2.3.4"));
    HTTPHeaderDict h = ydl.calc_headers(info);
    CHECK_EQ(h.get("User-Agent").value_or(""), "UA1");
    CHECK_EQ(h.get("X-Test").value_or(""), "1");
    CHECK_EQ(h.get("X-Forwarded-For").value_or(""), "1.2.3.4");

    // Cookie from the jar is added as a header.
    auto jar = std::make_shared<YoutubeDLCookieJar>();
    Cookie ck;
    ck.name = "sid";
    ck.value = "abc";
    ck.domain = "example.com";
    ck.domain_specified = true;
    ck.path = "/";
    ck.path_specified = true;
    jar->set_cookie(ck);
    ydl.set_cookiejar(jar);
    Value info2 = make_video("vid1");
    info2.set("url", S("http://example.com/v.mp4"));
    HTTPHeaderDict h2 = ydl.calc_headers(info2, true);
    // Python pops the Cookie header to prevent leaks; the jar's cookies
    // land in info['cookies'] instead, with Domain/Path attributes.
    CHECK(!h2.get("Cookie").has_value());
    CHECK_EQ(get_s(info2, "cookies"), "sid=abc; Domain=example.com; Path=/");

    // Render tables smoke tests.
    std::string ft = ydl.render_formats_table(make_video("vid1")).value_or("");
    CHECK(ft.find("f720") != std::string::npos);
    CHECK(ft.find("1280x720") != std::string::npos);
    CHECK(ft.find("f1080") != std::string::npos);
    std::string tt = ydl.render_thumbnails_table(make_video("vid1")).value_or("");
    CHECK(tt.find("thumb.jpg") != std::string::npos);
    std::string st =
        ydl.render_subtitles_table("vid1", *make_video("vid1").find("subtitles")).value_or("");
    CHECK(st.find("en") != std::string::npos);
    CHECK(st.find("vtt") != std::string::npos);
}

static void test_archive() {
    const std::string arch = (fs::temp_directory_path() / "ydl_test_archive3.txt").string();
    fs::remove(arch);
    Cap cap;
    YoutubeDL ydl = make_ydl(Value::object({{"download_archive", S(arch.c_str())}}), cap,
                             std::make_shared<FakeIE>());
    Value info = make_video("vid1");
    CHECK_EQ(ydl.make_archive_id(info).value_or(""), "fake vid1");
    CHECK(!ydl.in_download_archive(info));
    ydl.record_download_archive(info);
    CHECK(ydl.in_download_archive(info));
    // Recorded on disk: a fresh instance sees it too.
    Cap cap2;
    YoutubeDL ydl2 = make_ydl(Value::object({{"download_archive", S(arch.c_str())}}), cap2,
                              std::make_shared<FakeIE>());
    CHECK(ydl2.in_download_archive(info));
    fs::remove(arch);
}

static void test_download_and_writers() {
    auto ie = std::make_shared<FakeIE>();
    auto fd_state = std::make_shared<FakeState>();
    Cap cap;
    YoutubeDL ydl = make_ydl(
        Value::object({{"outtmpl", Value::object({{"default", S("%(title)s-%(id)s.%(ext)s")}})}, {"format", S("bv")}}),
        cap, ie, fd_state);
    int ret = ydl.download({"test://video"});
    CHECK(ret == 0);
    CHECK(!fd_state->files.empty());
    CHECK(fs::exists("Hello World-vid1.mp4"));
    CHECK(!fs::exists("Hello World-vid1.mp4.part"));

    // No suitable extractor -> DownloadError propagates out of download()
    // (like Python; the CLI turns it into retcode 1).  With ignoreerrors
    // it is swallowed and download() returns 1.
    {
        Cap c9;
        YoutubeDL y9 = make_ydl(Value::object({}), c9, ie);
        CHECK_THROWS(y9.download({"https://example.com/nothing"}));
        Cap c10;
        YoutubeDL y10 = make_ydl(Value::object({{"ignoreerrors", Value(true)}}), c10, ie);
        CHECK(y10.download({"https://example.com/nothing"}) == 1);
    }

    // download_with_info_file: info JSON on disk, then the download runs.
    {
        Cap c2;
        auto fd2 = std::make_shared<FakeState>();
        YoutubeDL y2 = make_ydl(
            Value::object({{"outtmpl", Value::object({{"default", S("%(title)s-%(id)s-info.%(ext)s")}})}, {"format", S("bv")}}),
            c2, ie, fd2);
        Value info = make_video("vid1");
        info.set("extractor", S("Fake"));
        info.set("extractor_key", S("Fake"));
        std::string info_path = (fs::temp_directory_path() / "ydl_info.json").string();
        {
            std::ofstream out(info_path);
            out << info.dump();
        }
        int r2 = y2.download_with_info_file(info_path);
        CHECK(r2 == 0);
        CHECK(!fd2->files.empty());
        CHECK(fs::exists("Hello World-vid1-info.mp4"));
        fs::remove(info_path);
    }

    // Writers: info JSON + description to disk.
    {
        Cap c2;
        YoutubeDL y2 = make_ydl(Value::object({{"writeinfojson", Value(true)},
                                               {"writedescription", Value(true)}}),
                                c2, std::make_shared<FakeIE>());
        Value info = make_video("vid1");
        info.set("description", S("A description"));
        Value written = y2.write_info_json("test", info, "info_test.json", true);
        CHECK(written.is_bool() && written.as_bool());
        CHECK(fs::exists("info_test.json"));
        std::ifstream in("info_test.json");
        std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        CHECK(content.find("\"id\":\"vid1\"") != std::string::npos);
        // Second write without overwrite -> "exists".
        Value again = y2.write_info_json("test", info, "info_test.json", false);
        CHECK(again.is_string() && again.as_string() == "exists");
        auto desc = y2.write_description("test", info, "desc_test.txt");
        CHECK(desc.has_value() && *desc);
        CHECK(fs::exists("desc_test.txt"));
    }

    // Merged download via the no-downloader branch (http+http has no single
    // downloader): each format is downloaded separately, files are moved.
    {
        Cap c2;
        auto fd3 = std::make_shared<FakeState>();
        YoutubeDL y3 = make_ydl(
            Value::object({{"outtmpl", Value::object({{"default", S("%(title)s-%(id)s-merged.%(ext)s")}})},
                           {"format", S("bv+ba")},
                           {"allow_unplayable_formats", Value(true)}}),
            c2, ie, fd3);
        int r3 = y3.download({"test://video"});
        CHECK(r3 == 0);
        CHECK(fd3->files.size() == 2);  // one per requested format
        // Both per-format files end up in the output dir (no merge with
        // allow_unplayable_formats).
        int merged_files = 0;
        for (const auto& e : fs::directory_iterator(".")) {
            if (e.path().filename().string().find("merged") != std::string::npos) ++merged_files;
        }
        CHECK(merged_files >= 2);
    }
}

int main() {
    // Work in a scratch dir: downloads, temp files and writers land here.
    fs::path tmp = fs::temp_directory_path() / "ydl_extract_tests";
    fs::create_directories(tmp);
    fs::path old_cwd = fs::current_path();
    fs::current_path(tmp);

    test_extract_info();
    test_playlist();
    test_match_entry();
    test_format_filter();
    test_format_selector();
    test_default_format_spec();
    test_check_formats();
    test_process_video_result();
    test_subtitles();
    test_fill_common_fields();
    test_thumbnails();
    test_headers_and_render();
    test_archive();
    test_download_and_writers();

    fs::current_path(old_cwd);
    fs::remove_all(tmp);
    return test_finish("youtubedl_extract");
}
