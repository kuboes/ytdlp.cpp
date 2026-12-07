// Tests for src/extractor_net.{hpp,cpp} (network-dependent parts of
// yt_dlp/extractor/common.py). Expected values come from the Python oracle
// (/tmp/oracle_net.py, /tmp/oracle_nuxt.py); the fetcher is a fake that
// serves canned manifests, so no real site is contacted.
#include "extractor_net.hpp"

#include "test_common.hpp"

using namespace ytdlp;

static const char* kM3u8Master = R"M3U8(#EXTM3U
#EXT-X-VERSION:3
#EXT-X-MEDIA:TYPE=AUDIO,GROUP-ID="aac",NAME="English",DEFAULT=YES,AUTOSELECT=YES,LANGUAGE="en",URI="audio-en.m3u8"
#EXT-X-MEDIA:TYPE=AUDIO,GROUP-ID="aac",NAME="Deutsch",DEFAULT=NO,AUTOSELECT=NO,LANGUAGE="de",URI="audio-de.m3u8"
#EXT-X-MEDIA:TYPE=SUBTITLES,GROUP-ID="subs",NAME="English",DEFAULT=YES,AUTOSELECT=YES,FORCED=NO,LANGUAGE="en",URI="subs-en.m3u8"
#EXT-X-STREAM-INF:BANDWIDTH=800000,RESOLUTION=640x360,CODECS="avc1.4d401e,mp4a.40.2",AUDIO="aac"
low.m3u8
#EXT-X-STREAM-INF:BANDWIDTH=2800000,AVERAGE-BANDWIDTH=2500000,RESOLUTION=1280x720,FRAME-RATE=30,CODECS="avc1.4d401f,mp4a.40.2",AUDIO="aac"
mid.m3u8
#EXT-X-STREAM-INF:BANDWIDTH=5000000,RESOLUTION=1920x1080,CODECS="avc1.640028,mp4a.40.2"
https://cdn.example.com/high.m3u8
)M3U8";

static const char* kM3u8Media = R"M3U8(#EXTM3U
#EXT-X-VERSION:3
#EXT-X-TARGETDURATION:10
#EXT-X-MEDIA-SEQUENCE:0
#EXTINF:10.0,
seg0.ts
#EXTINF:10.0,
seg1.ts
#EXT-X-ENDLIST
)M3U8";

static const char* kNextjs = R"HTML(<html><head></head><body>
<script>self.__next_f.push([1,"a:[\"$\",\"$Labc\",0,{\"title\":\"Hello\",\"children\":[\"$\",\"div\",null,{\"children\":\"kid\"}]}]\n"])</script>
<script>self.__next_f.push([1,"b:{\"plain\":42}\n"])</script>
<script>self.__next_f.push([0,"ignored"])</script>
</body></html>)HTML";

static const char* kNuxt = R"HTML(<html><body>
<script>window.__NUXT__=(function(a,b){return {data:[{title:"T",count:3}],first:a,second:b};}("x",42))</script>
</body></html>)HTML";

static const char* kNuxtJson = R"HTML(<html><body>
<script id="__NUXT_DATA__" data-ssr="true" type="application/json">[["Reactive",1],{"title":2,"n":3},"Hello",42]</script>
</body></html>)HTML";

static const char* kJwplayer = R"HTML(<html><body>
<script>jwplayer("player").setup({playlist:[{title:"Vid Title",description:"<p>Desc</p>",image:"https://example.com/t.jpg",mediaid:"abc123",duration:61.5,sources:[{file:"https://cdn.example.com/v.mp4",label:"720p",height:720,bitrate:1500000},{file:"https://cdn.example.com/a.mp3",type:"audio/mp3"}],tracks:[{file:"https://cdn.example.com/en.vtt",kind:"captions",label:"English"}]}]});</script>
</body></html>)HTML";

static const char* kJwplayerFlat = R"HTML(<html><body><script>
jwplayer("p").setup({title:"Solo",file:"https://cdn.example.com/solo.mp4",image:"https://example.com/i.png"});
</script></body></html>)HTML";

static WebpageFetcher fake_fetch(const std::map<std::string, std::string>& pages) {
    return [pages](const FetchRequest& req) -> std::optional<FetchResult> {
        auto it = pages.find(req.url);
        if (it == pages.end()) return std::nullopt;
        return FetchResult{it->second, req.url};
    };
}

int main() {
    // ---- m3u8 master playlist ----
    {
        auto [fmts, subs] = parse_m3u8_formats_and_subtitles(
            kM3u8Master, "https://example.com/master.m3u8", M3u8Opts{std::string("mp4")});
        CHECK_EQ(fmts.size(), 5u);
        // Audio renditions.
        CHECK_EQ(fmts[0].get_string("format_id"), "aac-English");
        CHECK_EQ(fmts[0].get_string("url"), "https://example.com/audio-en.m3u8");
        CHECK_EQ(fmts[0].get_string("vcodec"), "none");
        CHECK(fmts[0].find("source_preference")->is_null());
        CHECK(!fmts[0].contains("_audio_group_id"));  // popped by Python too
        CHECK_EQ(fmts[1].get_string("format_id"), "aac-Deutsch");
        CHECK_NEAR(fmts[1].get_number("source_preference"), -2, 0);
        // Stream variants: tbr from AVERAGE-BANDWIDTH when present.
        CHECK_EQ(fmts[2].get_string("format_id"), "800");
        CHECK_NEAR(fmts[2].get_number("tbr"), 800, 0);
        CHECK_NEAR(fmts[2].get_number("width"), 640, 0);
        CHECK_EQ(fmts[2].get_string("vcodec"), "avc1.4d401e");
        CHECK_EQ(fmts[2].get_string("acodec"), "none");  // audio group has URI
        CHECK_EQ(fmts[3].get_string("format_id"), "2500");
        CHECK_NEAR(fmts[3].get_number("tbr"), 2500, 0);
        CHECK_NEAR(fmts[3].get_number("fps"), 30, 0);
        CHECK_EQ(fmts[4].get_string("format_id"), "5000");
        CHECK_EQ(fmts[4].get_string("url"), "https://cdn.example.com/high.m3u8");
        CHECK_EQ(fmts[4].get_string("acodec"), "mp4a.40.2");  // no AUDIO group
        // Subtitles: m3u8 ext becomes vtt.
        const Value* en = subs.find("en");
        CHECK(en && en->is_array() && en->as_array().size() == 1);
        CHECK_EQ(en->as_array()[0].get_string("url"), "https://example.com/subs-en.m3u8");
        CHECK_EQ(en->as_array()[0].get_string("ext"), "vtt");
        CHECK_EQ(en->as_array()[0].get_string("protocol"), "m3u8_native");
    }
    // ---- m3u8 media playlist: returned as-is, one format ----
    {
        auto [fmts, subs] = parse_m3u8_formats_and_subtitles(
            kM3u8Media, "https://example.com/media.m3u8",
            M3u8Opts{std::string("mp4"), "m3u8_native", std::nullopt, std::nullopt,
                     std::string("hls")});
        CHECK_EQ(fmts.size(), 1u);
        CHECK_EQ(fmts[0].get_string("format_id"), "hls");
        CHECK_EQ(fmts[0].get_string("url"), "https://example.com/media.m3u8");
        CHECK(subs.is_object() && subs.as_object().empty());
    }
    // ---- m3u8 VOD duration ----
    {
        auto d = parse_m3u8_vod_duration(kM3u8Media, "x");
        CHECK(d && *d == 20.0);
        CHECK(!parse_m3u8_vod_duration(kM3u8Master, "x"));
    }
    // ---- m3u8 fetch wrapper (fake fetcher) ----
    {
        auto fetch = fake_fetch({{"https://example.com/master.m3u8", kM3u8Master},
                                 {"https://example.com/media.m3u8", kM3u8Media}});
        auto fmts = extract_m3u8_formats(fetch, "https://example.com/master.m3u8", "x",
                                         M3u8Opts{std::string("mp4")});
        CHECK_EQ(fmts.size(), 5u);
        // Missing manifest: fatal throws, non-fatal returns empty.
        CHECK_THROWS(extract_m3u8_formats(fetch, "https://example.com/nope.m3u8", "x",
                                          M3u8Opts{std::string("mp4")}));
        M3u8Opts nf{std::string("mp4")};
        nf.fatal = false;
        CHECK(extract_m3u8_formats(fetch, "https://example.com/nope.m3u8", "x", nf).empty());
        // Not an m3u8 at all.
        auto fetch2 = fake_fetch({{"https://example.com/bad.m3u8", "<html>nope</html>"}});
        CHECK_THROWS(extract_m3u8_formats(fetch2, "https://example.com/bad.m3u8", "x",
                                          M3u8Opts{std::string("mp4")}));
        // Empty URL, non-fatal.
        CHECK(extract_m3u8_formats(fetch, "", "x", nf).empty());
    }
    // ---- Next.js v13 flight data ----
    {
        Value d = search_nextjs_v13_data(kNextjs, "x");
        CHECK_EQ(d.get_string("b"), "");  // "b" is an object, not a string
        const Value* b = d.find("b");
        CHECK(b && b->is_object());
        CHECK_NEAR(b->get_number("plain"), 42, 0);
        const Value* abc = d.find("abc");
        CHECK(abc && abc->is_object());
        CHECK_EQ(abc->get_string("title"), "Hello");
        // Non-fatal on a page without flight data.
        Value empty = search_nextjs_v13_data("<html></html>", "x", false);
        CHECK(empty.is_object() && empty.as_object().empty());
    }
    // ---- Nuxt ----
    {
        Value d = search_nuxt_data(kNuxt, "x");
        CHECK_EQ(d.get_string("title"), "T");
        CHECK_NEAR(d.get_number("count"), 3, 0);
        Value j = search_nuxt_json(kNuxtJson, "x");
        CHECK_EQ(j.get_string("title"), "Hello");
        CHECK_NEAR(j.get_number("n"), 42, 0);
        // Missing data, non-fatal.
        CHECK(search_nuxt_data("<html></html>", "x", "__NUXT__", false).as_object().empty());
        CHECK(search_nuxt_json("<html></html>", "x", false).as_object().empty());
        // resolve_nuxt_array errors: fatal throws, non-fatal warns + {}.
        CHECK_THROWS(resolve_nuxt_array(parse_json(R"([["Nope",1],"x"])"), "x", true));
        Value def = resolve_nuxt_array(parse_json(R"([["Nope",1],"x"])"), "x", false,
                                       Value::object({{"d", Value(1)}}));
        CHECK_NEAR(def.get_number("d"), 1, 0);
    }
    // ---- JWPlayer ----
    {
        Value e = extract_jwplayer_data(kJwplayer, "x");
        CHECK_EQ(e.get_string("id"), "x");
        CHECK_EQ(e.get_string("title"), "Vid Title");
        CHECK_EQ(e.get_string("description"), "Desc");
        CHECK_EQ(e.get_string("thumbnail"), "https://example.com/t.jpg");
        CHECK_NEAR(e.get_number("duration"), 61.5, 1e-9);
        const Value* fmts = e.find("formats");
        CHECK(fmts && fmts->as_array().size() == 2);
        CHECK_EQ(fmts->as_array()[0].get_string("url"), "https://cdn.example.com/v.mp4");
        CHECK_EQ(fmts->as_array()[0].get_string("format_id"), "720p");
        CHECK_NEAR(fmts->as_array()[0].get_number("height"), 720, 0);
        CHECK_NEAR(fmts->as_array()[0].get_number("tbr"), 1500, 0);
        CHECK_EQ(fmts->as_array()[1].get_string("vcodec"), "none");
        const Value* subs = e.find("subtitles");
        const Value* en = subs ? subs->find("English") : nullptr;
        CHECK(en && en->as_array().size() == 1);
        CHECK_EQ(en->as_array()[0].get_string("url"), "https://cdn.example.com/en.vtt");
        // Flattened (no playlist) form.
        Value f = extract_jwplayer_data(kJwplayerFlat, "vid9");
        CHECK_EQ(f.get_string("id"), "vid9");
        CHECK_EQ(f.get_string("title"), "Solo");
        CHECK(f.find("formats")->as_array().size() == 1);
        CHECK_EQ(f.find("formats")->as_array()[0].get_string("url"),
                 "https://cdn.example.com/solo.mp4");
        // No jwplayer on the page.
        Value none = extract_jwplayer_data("<html></html>", "x");
        CHECK(none.is_array() && none.as_array().empty());
    }
    // ---- download helpers over the fake fetcher ----
    {
        auto fetch = fake_fetch({{"https://example.com/p", "<html>hi</html>"},
                                 {"https://example.com/j", "{\"a\": 1}"},
                                 {"https://example.com/x", "<config><file>http://cdn/x.mp4</file><title>T &amp; U</title></config>"}});
        auto page = download_webpage(fetch, "https://example.com/p", "v");
        CHECK(page && *page == "<html>hi</html>");
        CHECK(!download_webpage(fetch, "https://example.com/missing", "v", std::nullopt, false));
        CHECK_THROWS(download_webpage(fetch, "https://example.com/missing", "v"));
        auto j = download_json(fetch, "https://example.com/j", "v");
        CHECK(j && j->get_number("a") == 1.0);
        auto xml = download_xml(fetch, "https://example.com/x", "v");
        CHECK(xml);
        CHECK_EQ(xml_find_text(*xml, "file").value_or(""), "http://cdn/x.mp4");
        CHECK_EQ(xml_find_text(*xml, "title").value_or(""), "T & U");
        CHECK(!xml_find_text(*xml, "nope"));
        // is_valid_url: non-HTTP always valid; HTTP goes through the fetcher.
        CHECK(is_valid_url(fetch, "rtmp://example.com/live"));
        CHECK(is_valid_url(fetch, "https://example.com/p", "v"));
        CHECK(!is_valid_url(fetch, "https://example.com/missing", "v"));
    }
    // ---- yes_playlist / configuration_arg ----
    {
        Value params = parse_json(R"({"noplaylist": true, "extractor_args": {"myie": {"lang": ["EN", "FR"]}}})");
        CHECK(!yes_playlist(params, "pl1", "vid1"));
        Value params2 = parse_json(R"({})");
        CHECK(yes_playlist(params2, "pl1", "vid1"));
        CHECK(!yes_playlist(params2, std::nullopt, "vid1"));  // no playlist id
        CHECK(yes_playlist(params2, "pl1", std::nullopt));    // no video id
        auto langs = configuration_arg(params, "lang", "MyIE");
        CHECK_EQ(langs.size(), 2u);
        CHECK_EQ(langs[0], "en");  // lowercased by default
        CHECK_EQ(langs[1], "fr");
        auto langs_cs = configuration_arg(params, "lang", "myie", std::nullopt, true);
        CHECK_EQ(langs_cs[0], "EN");
        CHECK(configuration_arg(params, "nope", "myie").empty());
        auto def = configuration_arg(params, "nope", "myie", std::vector<std::string>{"d"});
        CHECK_EQ(def.size(), 1u);
        CHECK_EQ(def[0], "d");
    }
    return test_finish("extractor_net");
}
