// Tests for src/extractor_base.{hpp,cpp} and src/extractors_group1.cpp.
// The fetcher serves canned pages, so no real site is contacted. Fixtures
// are minimal pages containing exactly what each Python _real_extract
// reads (see the matching .py files in yt-dlp-src/yt_dlp/extractor/).
#include "extractor_base.hpp"

#include "test_common.hpp"

using namespace ytdlp;

static const char* kM3u8Master = R"M3U8(#EXTM3U
#EXT-X-VERSION:3
#EXT-X-MEDIA:TYPE=AUDIO,GROUP-ID="aac",NAME="English",DEFAULT=YES,AUTOSELECT=YES,LANGUAGE="en",URI="audio-en.m3u8"
#EXT-X-STREAM-INF:BANDWIDTH=800000,RESOLUTION=640x360,CODECS="avc1.4d401e,mp4a.40.2",AUDIO="aac"
low.m3u8
#EXT-X-STREAM-INF:BANDWIDTH=2800000,RESOLUTION=1280x720,CODECS="avc1.4d401f,mp4a.40.2",AUDIO="aac"
mid.m3u8
)M3U8";

static WebpageFetcher fake_fetch(const std::map<std::string, std::string>& pages) {
    return [pages](const FetchRequest& req) -> std::optional<FetchResult> {
        auto it = pages.find(req.url);
        if (it == pages.end()) return std::nullopt;
        return FetchResult{it->second, req.url};
    };
}

static ExtractContext ctx_for(const std::map<std::string, std::string>& pages) {
    return make_context(fake_fetch(pages));
}

// Run one extractor by URL and return the info dict.
static Value run(const std::string& url, ExtractContext& ctx) {
    return extract_url(url, ctx);
}

int main() {
    // ---- URL matching: every registered extractor matches its own URL ----
    {
        const std::vector<std::pair<std::string, std::string>> cases = {
            {"https://href.li/?https://example.com/v", "href.li"},
            {"https://www.formula1.com/en/latest/video.race-highlights-spain-2016.6060988138001.html", "Formula1"},
            {"http://www.outsidetv.com/category/snow/play/ZjQYboH6/1/10/Hdg0jukV/4", "OutsideTV"},
            {"https://www.fox9.com/video/314473", "FOX9"},
            {"https://www.fox9.com/news/black-bear-in-tree", "FOX9News"},
            {"https://www.dagbladet.no/video/embed/abcdefghijk", "DBTV"},
            {"rtmp://cp44293.edgefcs.net/ondemand", "Rtmp"},
            {"RTMP://edge.live.hitbox.tv/live/dimak", "Rtmp"},
            {"view-source:https://www.youtube.com/watch?v=YE7VzlLtp-4", "ViewSource"},
            {"https://www.teachingchannel.org/videos/teacher-teaming-evolution", "TeachingChannel"},
            {"http://www.thestar.com/life/2016/02/01/mankind-why-this-woman-started-a-men-s-skincare-line.html", "TheStar"},
            {"https://www.maoritelevision.com/shows/korero-mai/S01E054/korero-mai-series-1-episode-54", "MaoriTV"},
            {"https://www.canal1.com.co/deportes/futbol/12345-abc", "Canal1"},
            {"https://www.lenta.ru/news/2024/01/02/slug-name", "Lenta"},
            {"https://www.lemonde.fr/sport/article-123.html", "Lemonde"},
            {"http://www.myvidster.com/video/32059805/title", "MyVidster"},
            {"https://www.nrl.com/tv/news/match-highlights-862805/", "NRLTV"},
            {"http://v.ku6.com/show/JG-8yS14xzBr4bCn1pu0xw.html", "Ku6"},
            {"http://www.ebaumsworld.com/videos/a-giant-python-opens-the-door/83367677/", "EbaumsWorld"},
            {"https://mycompany.adobeconnect.com/my-room", "AdobeConnect"},
            {"http://www.nzz.ch/video/nzz-standpunkte/cvp-ld.1368112", "NZZ"},
            {"https://www.cam4.com/foxynesss", "CAM4"},
            {"https://www.atscaleconference.com/events/abc123", "AtScaleConfEvent"},
            {"https://quickmap.dot.ca.gov/vm/loc/abc/xyz_1.htm", "Caltrans"},
            {"https://www.hgtv.com/shows/house-hunters/episode-1", "HGTVComShow"},
            {"https://www.filmweb.no/trailere/article123456.ece", "Filmweb"},
            {"https://share.glide.me/AbC-123_x", "Glide"},
            {"https://www.sztv.hu/hirek/video-123", "SztvHu"},
            {"https://www.thisamericanlife.org/radio-archives/episode/770", "ThisAmericanLife"},
            {"https://www.academicearth.org/playlists/abc", "AcademicEarthCourse"},
            {"https://www.skylinewebcams.com/en/webcam/italia/lazio/roma/abc.html", "SkylineWebcams"},
            {"https://www.gazeta.ru/video/main/2024/01/02/abc-123.html", "Gazeta"},
            {"https://www.weiqitv.com/index/video_play?videoId=abc123", "WeiqiTV"},
            {"https://www.motorsport.com/f1/video/spanish-gp/abc-def/", "Motorsport"},
            {"https://www.jeuxvideo.com/videos/abc/test-video.htm", "JeuxVideo"},
            {"http://sexu.com/961791/", "Sexu"},
            {"https://www.eltrecetv.com.ar/series/capitulos/temporada-1/episode-one", "ElTreceTV"},
            {"https://www.karaoketv.co.il/songs/12345", "Karaoketv"},
            {"https://www.groupon.com/deals/abc-deal", "Groupon"},
            {"https://rtrfm.com.au/shows/my-show", "RTRFM"},
            {"https://www.closertotruth.com/series/episode-one", "CloserToTruth"},
            {"https://soundgasm.net/u/user1/myaudio", "Soundgasm"},
            {"http://soundgasm.net/u/ytdl", "soundgasm:profile"},
            {"http://www.lcp.fr/emissions/277792-les-volontaires", "Lcp"},
            {"https://photobucket.com/user/x/library/my_video.mp4", "Photobucket"},
            {"https://mystation.radio.de", "RadioDe"},
            {"https://abc123.webcamera.pl", "Webcamerapl"},
        };
        CHECK_EQ(all_extractors().size(), 933u);  // 46 group1 + 19 group2 + 30 group3 + 32 group4 + 30 group5 + 31 group6 + 30 group7 + 34 group8 + 19 group9 + 35 group10 + 31 group11 + 38 group12 + 38 group13 + 34 group14 + 34 group15 + 43 group16 + 64 group17 + 31 group18 + 47 group19 + 25 group20 + 31 group21 + 52 group22 + 23 group23 + 22 group24 + 30 group25 + 42 group26 + 43 group27
        for (const auto& [url, key] : cases) {
            const InfoExtractor* ie = find_extractor(url);
            CHECK(ie != nullptr);
            if (ie) CHECK_EQ(ie->ie_key(), key);
        }
        CHECK(find_extractor("https://example.com/not-a-video") == nullptr);
        auto ctx_nomatch = ctx_for({});
        CHECK_THROWS(extract_url("https://example.com/not-a-video", ctx_nomatch));
    }
    // ---- pure redirects (no fetch) ----
    {
        auto ctx = ctx_for({});
        Value r = run("https://href.li/?https://www.example.com/v/1", ctx);
        CHECK_EQ(r.get_string("url"), "https://www.example.com/v/1");
        CHECK_EQ(r.get_string("_type"), "url");
        Value f = run("https://www.formula1.com/en/latest/video.race-highlights-spain-2016.6060988138001.html", ctx);
        CHECK_EQ(f.get_string("ie_key"), "BrightcoveNew");
        CHECK(f.get_string("url").find("6060988138001") != std::string::npos);
        CHECK_EQ(f.get_string("id"), "6060988138001");
        Value o = run("http://www.outsidetv.com/category/snow/play/ZjQYboH6/1/10/Hdg0jukV/4", ctx);
        CHECK_EQ(o.get_string("url"), "jwplatform:Hdg0jukV");
        CHECK_EQ(o.get_string("ie_key"), "JWPlatform");
        Value fx = run("https://www.fox9.com/video/314473", ctx);
        CHECK(fx.get_string("url").find("anvato:") == 0);
        CHECK_EQ(fx.get_string("ie_key"), "Anvato");
        Value rt = run("rtmp://cp44293.edgefcs.net/ondemand/x.mp4", ctx);
        CHECK_EQ(rt.get_string("id"), "x");
        CHECK_EQ(rt.find("formats")->as_array()[0].get_string("format_id"), "rtmp");
        Value vs = run("view-source:https://www.youtube.com/watch?v=YE7VzlLtp-4", ctx);
        CHECK_EQ(vs.get_string("url"), "https://www.youtube.com/watch?v=YE7VzlLtp-4");
        Value db1 = run("https://www.dagbladet.no/video/embed/abcdefghijk", ctx);
        CHECK_EQ(db1.get_string("ie_key"), "Youtube");
        CHECK_EQ(db1.get_string("url"), "abcdefghijk");
        Value db2 = run("https://www.dagbladet.no/video/myshow/abcdefgh", ctx);
        CHECK_EQ(db2.get_string("ie_key"), "JWPlatform");
        CHECK_EQ(db2.get_string("url"), "jwplatform:abcdefgh");
    }
    // ---- webpage + regex -> url_result ----
    {
        auto ctx = ctx_for({
            {"https://www.teachingchannel.org/videos/teacher-teaming-evolution",
             R"(<div data-mid="3swwlzkT"></div>)"},
            {"http://www.thestar.com/life/2016/02/01/x.html",
             R"(mainartBrightcoveVideoId: "4732393888001")"},
            {"https://www.maoritelevision.com/shows/korero-mai/S01E054/korero-mai-series-1-episode-54",
             R"(<div data-main-video-id="4774724855001">)"},
            {"https://www.canal1.com.co/deportes/futbol/12345-abc",
             R"({"embedUrl": "https://example.com/embed/1"})"},
            {"https://www.lenta.ru/news/2024/01/02/slug-name",
             R"(vid: "12345")"},
            {"https://www.lenta.ru/news/2024/01/02/no-video",
             R"(<html>no video here</html>)"},
            {"https://www.lemonde.fr/sport/article-123.html",
             R"(url: "//www.digiteka.net/deliver/abc123")"},
            {"https://www.lemonde.fr/sport/article-456.html",
             R"(<html>plain article</html>)"},
            {"http://www.myvidster.com/video/32059805/title",
             R"(<a rel="videolink" href="https://example.com/real.mp4">)"},
            {"https://www.nrl.com/tv/news/match-highlights-862805/",
             R"(q-data="{"videoId":"abc123","title":"NRL Highlights"}")"},
            {"https://www.fox9.com/news/black-bear-in-tree",
             R"(anvatoId: '314473')"},
        });
        Value t = run("https://www.teachingchannel.org/videos/teacher-teaming-evolution", ctx);
        CHECK_EQ(t.get_string("url"), "jwplatform:3swwlzkT");
        Value s = run("http://www.thestar.com/life/2016/02/01/x.html", ctx);
        CHECK(s.get_string("url").find("4732393888001") != std::string::npos);
        CHECK_EQ(s.get_string("ie_key"), "BrightcoveNew");
        Value m = run("https://www.maoritelevision.com/shows/korero-mai/S01E054/korero-mai-series-1-episode-54", ctx);
        CHECK(m.get_string("url").find("4774724855001") != std::string::npos);
        Value c = run("https://www.canal1.com.co/deportes/futbol/12345-abc", ctx);
        CHECK_EQ(c.get_string("url"), "https://example.com/embed/1");
        CHECK_EQ(c.get_string("_type"), "url_transparent");
        CHECK_EQ(c.get_string("id"), "12345-abc");
        Value l = run("https://www.lenta.ru/news/2024/01/02/slug-name", ctx);
        CHECK_EQ(l.get_string("url"), "eagleplatform:lentaru.media.eagleplatform.com:12345");
        CHECK_EQ(l.get_string("ie_key"), "EaglePlatform");
        Value l2 = run("https://www.lenta.ru/news/2024/01/02/no-video", ctx);
        CHECK_EQ(l2.get_string("ie_key"), "Generic");
        Value le = run("https://www.lemonde.fr/sport/article-123.html", ctx);
        CHECK_EQ(le.get_string("url"), "https://www.digiteka.net/deliver/abc123");
        CHECK_EQ(le.get_string("ie_key"), "Digiteka");
        Value le2 = run("https://www.lemonde.fr/sport/article-456.html", ctx);
        CHECK_EQ(le2.get_string("ie_key"), "Generic");
        Value mv = run("http://www.myvidster.com/video/32059805/title", ctx);
        CHECK_EQ(mv.get_string("url"), "https://example.com/real.mp4");
        Value n = run("https://www.nrl.com/tv/news/match-highlights-862805/", ctx);
        CHECK_EQ(n.get_string("url"), "ooyala:abc123");
        CHECK_EQ(n.get_string("title"), "NRL Highlights");
        Value fx = run("https://www.fox9.com/news/black-bear-in-tree", ctx);
        CHECK_EQ(fx.get_string("url"), "https://www.fox9.com/video/314473");
        CHECK_EQ(fx.get_string("ie_key"), "FOX9");
    }
    // ---- ku6 / ebaumsworld / adobeconnect ----
    {
        auto ctx = ctx_for({
            {"http://v.ku6.com/show/JG-8yS14xzBr4bCn1pu0xw.html", R"(<h1 title="x">Ku6 Title</h1>)"},
            {"http://v.ku6.com/fetchVideo4Player/JG-8yS14xzBr4bCn1pu0xw.html", R"({"data":{"f":"https://cdn.example.com/v.mp4"}})"},
            {"http://www.ebaumsworld.com/video/player/83367677",
             R"(<config><file>https://cdn.example.com/v.mp4</file><title>Python Opens Door</title><description>Desc</description><image>https://example.com/i.jpg</image><username>jihadpizza</username></config>)"},
            {"https://mycompany.adobeconnect.com/my-room",
             R"(<html><head><title>AC Title</title></head><body><script>swfUrl = 'https://example.com/player.swf?isLive=true&conStrings=rtmp://srv/app?x=1,rtmp://srv2/app?y=2&appInstance=inst1&streamName=stream1&ticket=T1'</script></body></html>)"},
        });
        Value k = run("http://v.ku6.com/show/JG-8yS14xzBr4bCn1pu0xw.html", ctx);
        CHECK_EQ(k.get_string("id"), "JG-8yS14xzBr4bCn1pu0xw");
        CHECK_EQ(k.get_string("title"), "Ku6 Title");
        CHECK_EQ(k.get_string("url"), "https://cdn.example.com/v.mp4");
        Value e = run("http://www.ebaumsworld.com/videos/a-giant-python-opens-the-door/83367677/", ctx);
        CHECK_EQ(e.get_string("title"), "Python Opens Door");
        CHECK_EQ(e.get_string("uploader"), "jihadpizza");
        CHECK_EQ(e.get_string("url"), "https://cdn.example.com/v.mp4");
        Value a = run("https://mycompany.adobeconnect.com/my-room", ctx);
        CHECK_EQ(a.get_string("title"), "AC Title");
        CHECK(a.get_bool("is_live"));
        CHECK_EQ(a.find("formats")->as_array().size(), 2u);
        CHECK_EQ(a.find("formats")->as_array()[0].get_string("play_path"), "mp4:stream1");
        CHECK_EQ(a.find("formats")->as_array()[0].get_string("rtmp_conn"), "S:T1");
    }
    // ---- nzz / cam4 / caltrans / webcamerapl (m3u8 via fixtures) ----
    {
        auto ctx = ctx_for({
            {"http://www.nzz.ch/video/nzz-standpunkte/cvp-ld.1368112",
             R"(<script data-hid="jw-video-jw1">var settings = {"playlist":[{"title":"NZZ Vid","sources":[{"file":"https://cdn.example.com/nzz.mp4","label":"720p"}]}]};</script>)"},
            {"https://www.cam4.com/rest/v1.0/profile/foxynesss/streamInfo",
             R"({"cdnURL": "https://example.com/cam4.m3u8"})"},
            {"https://example.com/cam4.m3u8", kM3u8Master},
            {"https://quickmap.dot.ca.gov/vm/loc/abc/xyz_1.htm",
             R"(<script>var x = "https://example.com/stream.m3u8"; routePlace = "R1"; locationName = "L1"; posterURL = "https://example.com/p.jpg"; videoStreamURL = "https://example.com/stream.m3u8";</script>)"},
            {"https://example.com/stream.m3u8", kM3u8Master},
            {"https://abc123.webcamera.pl",
             R"(<div data-src="uggc://rknzcyr.pbz/fgernz.z3h8"></div><h1>Cam Title</h1>)"},
            {"http://example.com/stream.m3u8", kM3u8Master},
        });
        Value nz = run("http://www.nzz.ch/video/nzz-standpunkte/cvp-ld.1368112", ctx);
        CHECK_EQ(nz.get_string("_type"), "playlist");
        CHECK_EQ(nz.find("entries")->as_array().size(), 1u);
        CHECK_EQ(nz.find("entries")->as_array()[0].get_string("title"), "NZZ Vid");
        Value c4 = run("https://www.cam4.com/foxynesss", ctx);
        CHECK(c4.get_bool("is_live"));
        CHECK_NEAR(c4.get_number("age_limit"), 18, 0);
        CHECK_EQ(c4.find("formats")->as_array().size(), 3u);
        Value ct = run("https://quickmap.dot.ca.gov/vm/loc/abc/xyz_1.htm", ctx);
        CHECK_EQ(ct.get_string("title"), "R1 : L1");
        CHECK(ct.get_bool("is_live"));
        CHECK_EQ(ct.find("formats")->as_array().size(), 3u);
        Value wc = run("https://abc123.webcamera.pl", ctx);
        CHECK_EQ(wc.get_string("title"), "Cam Title");
        CHECK_EQ(wc.find("formats")->as_array().size(), 3u);
    }
    // ---- atscaleconf / hgtv / academicearth / groupon / soundgasm ----
    {
        auto ctx = ctx_for({
            {"https://www.atscaleconference.com/events/abc123",
             R"(<html><head><meta property="og:title" content="AtScale Event"><meta property="og:description" content="Event desc"></head><body><a data-url="https://www.atscaleconference.com/videos/v1">x</a><a data-url="https://atscaleconference.com/videos/v2">y</a></body></html>)"},
            {"https://www.hgtv.com/shows/house-hunters/episode-1",
             R"(data-module="video"><script type="text/x-config">{"channels":[{"title":"Show","description":"Desc","videos":[{"releaseUrl":"https://example.com/v1"},{"releaseUrl":"https://example.com/v2"}]}]}</script>)"},
            {"https://www.academicearth.org/playlists/abc",
             R"(<h1 class="playlist-name">Course</h1><p class="excerpt">About</p><li class="lecture-preview"><a target="_blank" href="https://example.com/lec1">L1</a></li>)"},
            {"https://www.groupon.com/deals/abc-deal",
             "<html><head><meta property=\"og:title\" content=\"Groupon Deal\"></head><body><script>var payload = {\"carousel\":{\"dealVideos\":[{\"provider\":\"youtube\",\"media\":\"dQw4w9WgXcQ\"},{\"provider\":\"vimeo\",\"media\":\"123\"}]}};\n</script></body></html>"},
            {"https://soundgasm.net/u/user1/myaudio",
             R"(<div class="jp-title">My Audio</div><div class="jp-description">Audio desc</div><script>var p = {m4a: "https://cdn.example.com/a.m4a"};</script>)"},
            {"http://soundgasm.net/u/ytdl",
             R"(<a href="https://soundgasm.net/u/ytdl/audio1">A1</a><a href="https://soundgasm.net/u/ytdl/audio2">A2</a>)"},
        });
        Value at = run("https://www.atscaleconference.com/events/abc123", ctx);
        CHECK_EQ(at.get_string("_type"), "playlist");
        CHECK_EQ(at.find("entries")->as_array().size(), 2u);
        CHECK_EQ(at.get_string("title"), "AtScale Event");
        Value h = run("https://www.hgtv.com/shows/house-hunters/episode-1", ctx);
        CHECK_EQ(h.find("entries")->as_array().size(), 2u);
        CHECK_EQ(h.get_string("title"), "Show");
        Value ae = run("https://www.academicearth.org/playlists/abc", ctx);
        CHECK_EQ(ae.get_string("_type"), "playlist");
        CHECK_EQ(ae.get_string("title"), "Course");
        CHECK_EQ(ae.find("entries")->as_array().size(), 1u);
        Value g = run("https://www.groupon.com/deals/abc-deal", ctx);
        CHECK_EQ(g.find("entries")->as_array().size(), 1u);  // vimeo skipped
        CHECK_EQ(g.find("entries")->as_array()[0].get_string("url"), "dQw4w9WgXcQ");
        CHECK_EQ(g.find("entries")->as_array()[0].get_string("ie_key"), "Youtube");
        Value sg = run("https://soundgasm.net/u/user1/myaudio", ctx);
        CHECK_EQ(sg.get_string("id"), "a");
        CHECK_EQ(sg.get_string("title"), "My Audio");
        CHECK_EQ(sg.get_string("uploader"), "user1");
        CHECK_EQ(sg.get_string("url"), "https://cdn.example.com/a.m4a");
        Value sp = run("http://soundgasm.net/u/ytdl", ctx);
        CHECK_EQ(sp.find("entries")->as_array().size(), 2u);
    }
    // ---- lcp ----
    {
        auto ctx = ctx_for({
            {"http://www.lcp.fr/emissions/277792-les-volontaires",
             R"(<html><head><meta property="og:title" content="Les Volontaires"><meta name="description" content="LCP desc"></head><body><iframe src="http://play.lcp.fr/embed/327336/131064/darkmatter/0"></iframe></body></html>)"},
            {"http://www.lcp.fr/le-direct",
             R"(<html><head><title>Le Direct</title></head><body><p>no iframe here</p></body></html>)"},
        });
        Value lc = run("http://www.lcp.fr/emissions/277792-les-volontaires", ctx);
        CHECK_EQ(lc.get_string("_type"), "url_transparent");
        CHECK_EQ(lc.get_string("ie_key"), "LcpPlay");
        CHECK_EQ(lc.get_string("url"), "http://play.lcp.fr/embed/327336/131064/darkmatter/0");
        CHECK_EQ(lc.get_string("title"), "Les Volontaires");
        CHECK_EQ(lc.get_string("description"), "LCP desc");
        Value lg = run("http://www.lcp.fr/le-direct", ctx);
        CHECK_EQ(lg.get_string("ie_key"), "Generic");
        // url_result("Generic") smuggles to_generic into the URL, as in Python.
        CHECK(lg.get_string("url").rfind("http://www.lcp.fr/le-direct", 0) == 0);
    }
    // ---- filmweb / glide / sztvhu / thisamericanlife / skylinewebcams ----
    {
        auto ctx = ctx_for({
            {"https://www.filmweb.no/template_v2/ajax/json_trailerEmbed.jsp",
             R"({"embedCode": "<iframe src=\"https://example.com/embed/9\"></iframe>"})"},
            {"https://share.glide.me/AbC-123_x",
             R"(<html><head><title>Glide Vid</title></head><body><video><source src="https://cdn.example.com/g.mp4"></video><img id="video-thumbnail" src="https://example.com/t.jpg"></body></html>)"},
            {"https://www.sztv.hu/hirek/video-123",
             R"(<meta name="title" content="SZ Title - Cat - Site"><meta name="description" content="SZ desc"/><script>file: "mp4:video123.mp4",</script>)"},
            {"http://www.thisamericanlife.org/radio-archives/episode/770",
             R"(<html><head><meta name="twitter:title" content="TAL Title"><meta property="og:image" content="https://example.com/t.jpg"></head></html>)"},
            {"https://www.skylinewebcams.com/en/webcam/italia/lazio/roma/abc.html",
             R"(<html><head><meta property="og:title" content="Rome Cam"><meta property="og:description" content="Live"></head><body><script>source: "https://example.com/live.m3u8?x=1"</script></body></html>)"},
        });
        Value fw = run("https://www.filmweb.no/trailere/article123456.ece", ctx);
        CHECK_EQ(fw.get_string("_type"), "url_transparent");
        CHECK_EQ(fw.get_string("ie_key"), "TwentyThreeVideo");
        CHECK_EQ(fw.get_string("url"), "https://example.com/embed/9");
        Value gl = run("https://share.glide.me/AbC-123_x", ctx);
        CHECK_EQ(gl.get_string("url"), "https://cdn.example.com/g.mp4");
        CHECK_EQ(gl.get_string("thumbnail"), "https://example.com/t.jpg");
        CHECK_EQ(gl.get_string("title"), "Glide Vid");
        Value sz = run("https://www.sztv.hu/hirek/video-123", ctx);
        CHECK_EQ(sz.get_string("url"), "http://media.sztv.hu/vod/video123.mp4");
        CHECK_EQ(sz.get_string("title"), "SZ Title");
        Value tal = run("https://www.thisamericanlife.org/radio-archives/episode/770", ctx);
        CHECK_EQ(tal.get_string("title"), "TAL Title");
        CHECK_EQ(tal.get_string("url"), "http://stream.thisamericanlife.org/770/stream/770_64k.m3u8");
        CHECK_EQ(tal.get_string("ext"), "m4a");
        Value sw = run("https://www.skylinewebcams.com/en/webcam/italia/lazio/roma/abc.html", ctx);
        CHECK_EQ(sw.get_string("url"), "https://example.com/live.m3u8?x=1");
        CHECK(sw.get_bool("is_live"));
    }
    // ---- gazeta / weiqitv / motorsport / jeuxvideo / sexu ----
    {
        auto ctx = ctx_for({
            {"https://www.gazeta.ru/video/main/2024/01/02/abc-123.html?p=embed",
             R"(<div class="eagleplayer" data-id="999">)"},
            {"https://www.weiqitv.com/index/video_play?videoId=abc123",
             R"(var video = {"name":"WQ Video"}; var letvurl = "https://example.com/letv";)"},
            {"https://www.motorsport.com/f1/video/spanish-gp/abc-def/",
             R"(<iframe id="player_iframe" src="/embed/xyz"></iframe>)"},
            {"https://www.motorsport.com/embed/xyz",
             R"(www.youtube.com/embed/ABCDEFGHIJK)"},
            {"https://www.motorsport.com/f1/video/spanish-gp/abc-def/?x=1",
             R"(<iframe src="https://motorsport.tv/embed/abc123"></iframe>)"},
            {"https://www.jeuxvideo.com/videos/abc/test-video.htm",
             R"(<html><head><meta name="name" content="JV Title"></head><body><div data-src="/contenu/medias/video.php?id=123&x=1"></div></body></html>)"},
            {"http://www.jeuxvideo.com/contenu/medias/video.php?id=123&x=1",
             R"({"sources":[{"file":"https://cdn.example.com/low.mp4","label":"360p"},{"file":"https://cdn.example.com/high.mp4","label":"720p"}],"image":"https://example.com/i.jpg"})"},
            {"http://sexu.com/961791/",
             R"(<html><head><title>My Title - Sexu.Com</title><meta name="description" content="D"><meta name="keywords" content="a,b,c"></head><body><script>jwplayer("p").setup({"sources":[{"file":"https://cdn.example.com/v.mp4","label":"720p"}],"image":"https://example.com/i.jpg"});</script></body></html>)"},
        });
        Value gz = run("https://www.gazeta.ru/video/main/2024/01/02/abc-123.html", ctx);
        CHECK_EQ(gz.get_string("url"), "eagleplatform:gazeta.media.eagleplatform.com:999");
        Value wq = run("https://www.weiqitv.com/index/video_play?videoId=abc123", ctx);
        CHECK_EQ(wq.get_string("url"), "https://example.com/letv");
        CHECK_EQ(wq.get_string("ie_key"), "LetvCloud");
        CHECK_EQ(wq.get_string("title"), "WQ Video");
        Value ms = run("https://www.motorsport.com/f1/video/spanish-gp/abc-def/", ctx);
        CHECK_EQ(ms.get_string("url"), "https://youtube.com/watch?v=ABCDEFGHIJK");
        Value ms2 = run("https://www.motorsport.com/f1/video/spanish-gp/abc-def/?x=1", ctx);
        CHECK_EQ(ms2.get_string("url"), "https://motorsport.tv/embed/abc123");
        Value jv = run("https://www.jeuxvideo.com/videos/abc/test-video.htm", ctx);
        CHECK_EQ(jv.get_string("id"), "123");
        CHECK_EQ(jv.get_string("title"), "JV Title");
        CHECK_EQ(jv.find("formats")->as_array()[0].get_string("format_id"), "720p");  // reversed
        Value sx = run("http://sexu.com/961791/", ctx);
        CHECK_EQ(sx.get_string("title"), "My Title");
        CHECK_NEAR(sx.find("formats")->as_array()[0].get_number("height"), 720, 0);
        CHECK_EQ(sx.find("categories")->as_array().size(), 3u);
    }
    // ---- eltrecetv / karaoketv / rtrfm / closertotruth / photobucket / radiode ----
    {
        auto ctx = ctx_for({
            {"https://www.eltrecetv.com.ar/series/capitulos/temporada-1/episode-one",
             R"(Fusion.globalContent = {"promo_items":{"basic":{"embed":{"config":{"m3u8":"https://example.com/v.m3u8","title":"Trece","thumbnail":"https://example.com/t.jpg"}}}}};)"},
            {"https://example.com/v.m3u8", kM3u8Master},
            {"https://www.karaoketv.co.il/songs/12345",
             R"(<iframe src="https://www.karaoke.co.il/api_play.php?x=1"></iframe>)"},
            {"https://www.karaoke.co.il/api_play.php?x=1",
             R"(<iframe src="https://www.video-cdn.com/embed/iframe/abc"></iframe>)"},
            {"https://www.video-cdn.com/embed/iframe/abc",
             R"(var options = {"clip":{"url":"mp4:play123"}}; var settings = {"servers":["rtmp://srv1/vod"]};)"},
            {"https://rtrfm.com.au/shows/my-show",
             R"(<html><head><meta property="og:description" content="Show desc"></head><body><script>.playShow('Show Name','2024-01-02','Episode Title')</script></body></html>)"},
            {"https://restreams.rtrfm.com.au/rzz",
             R"({"u": "https://example.com/ep.mp3"})"},
            {"https://www.closertotruth.com/series/episode-one",
             R"(<html><head><title>CTT Title</title></head><body><script src="https://cdn.example.com/kaltura/p/12345/sp/1"></script><select id="select-version"><option value="abc_1">Version One</option><option value="abc_1">Version One</option><option value="def_2">Version Two</option></select></body></html>)"},
            {"https://www.closertotruth.com/series/episode-two",
             R"(<html><head><title>CTT Two</title></head><body><script src="https://cdn.example.com/kaltura/p/12345/sp/1"></script><a id="embed-kaltura" data-kaltura="zz_9">x</a></body></html>)"},
            {"https://photobucket.com/user/x/library/my_video.mp4",
             R"(Pb.Data.Shared.put(Pb.Data.Shared.MEDIA, {"username":"u1","creationDate":1500000000,"title":"PB Title","thumbUrl":"https://example.com/t.jpg","linkcodes":{"html":"<a href=x file=https://cdn.example.com/v.mp4>"}});)"},
            {"https://mystation.radio.de",
             "'components/station/stationService': {'station': {\"name\":\"R\",\"description\":\"D\",\"picture4Url\":\"https://example.com/p.png\",\"streamUrls\":[{\"streamUrl\":\"https://example.com/s.mp3\",\"streamContentFormat\":\"MP3\",\"bitRate\":128,\"sampleRate\":44100}]},\n"},
        });
        Value et = run("https://www.eltrecetv.com.ar/series/capitulos/temporada-1/episode-one", ctx);
        CHECK_EQ(et.get_string("id"), "v");
        CHECK_EQ(et.get_string("title"), "Trece");
        CHECK_EQ(et.find("formats")->as_array().size(), 3u);
        Value kk = run("https://www.karaoketv.co.il/songs/12345", ctx);
        CHECK_EQ(kk.find("formats")->as_array()[0].get_string("play_path"), "mp4:play123");
        CHECK_EQ(kk.find("formats")->as_array()[0].get_string("url"), "rtmp://srv1/vod");
        Value rr = run("https://rtrfm.com.au/shows/my-show", ctx);
        CHECK_EQ(rr.get_string("id"), "Show Name-2024-01-02");
        CHECK_EQ(rr.get_string("title"), "Episode Title 2024-01-02");
        CHECK_EQ(rr.get_string("url"), "https://example.com/ep.mp3");
        Value c1 = run("https://www.closertotruth.com/series/episode-one", ctx);
        CHECK_EQ(c1.get_string("_type"), "playlist");
        CHECK_EQ(c1.find("entries")->as_array().size(), 2u);
        CHECK_EQ(c1.find("entries")->as_array()[0].get_string("url"), "kaltura:12345:abc_1");
        Value c2 = run("https://www.closertotruth.com/series/episode-two", ctx);
        CHECK_EQ(c2.get_string("url"), "kaltura:12345:zz_9");
        Value pb = run("https://photobucket.com/user/x/library/my_video.mp4", ctx);
        CHECK_EQ(pb.get_string("title"), "PB Title");
        CHECK_EQ(pb.get_string("url"), "https://cdn.example.com/v.mp4");
        CHECK_NEAR(pb.get_number("timestamp"), 1500000000, 0);
        Value rd = run("https://mystation.radio.de", ctx);
        CHECK_EQ(rd.get_string("title"), "R");
        CHECK(rd.get_bool("is_live"));
        CHECK_EQ(rd.find("formats")->as_array()[0].get_string("ext"), "mp3");
        CHECK_NEAR(rd.find("formats")->as_array()[0].get_number("abr"), 128, 0);
    }
    return test_finish("extractors_group1");
}
