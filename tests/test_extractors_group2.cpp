// Tests for src/extractors_group2.cpp (19 site extractors).
// The fetcher serves canned pages, so no real site is contacted.
// Fixtures are minimal pages containing exactly what each Python
// _real_extract reads (see yt-dlp-src/yt_dlp/extractor/*.py); expected
// values are from cpp/scripts/oracle_group2.py.
#include "extractor_base.hpp"

#include "test_common.hpp"

using namespace ytdlp;

static const char* kM3u8Media = R"M3U8(#EXTM3U
#EXT-X-VERSION:3
#EXT-X-TARGETDURATION:10
#EXT-X-MEDIA-SEQUENCE:0
#EXTINF:10.0,
seg1.ts
#EXTINF:10.0,
seg2.ts
)M3U8";

static const char* kM3u8Master = R"M3U8(#EXTM3U
#EXT-X-VERSION:3
#EXT-X-STREAM-INF:BANDWIDTH=800000,RESOLUTION=640x360,CODECS="avc1.4d401e,mp4a.40.2"
gs-low.m3u8
#EXT-X-STREAM-INF:BANDWIDTH=2500000,RESOLUTION=1280x720,CODECS="avc1.64001f,mp4a.40.2"
gs-high.m3u8
)M3U8";

static const char* kMpdTemplate = R"MPD(<?xml version="1.0" encoding="UTF-8"?>
<MPD xmlns="urn:mpeg:dash:schema:mpd:2011" mediaPresentationDuration="PT60S" type="static">
  <Period id="p0" duration="PT60S">
    <AdaptationSet mimeType="video/mp4" contentType="video">
      <SegmentTemplate timescale="1" duration="6" media="seg-$Number$.m4s" initialization="init-$Bandwidth$.m4s"/>
      <Representation id="v720" bandwidth="2500000" width="1280" height="720" codecs="avc1.64001f" frameRate="30"/>
      <Representation id="v360" bandwidth="800000" width="640" height="360" codecs="avc1.4d401e"/>
    </AdaptationSet>
    <AdaptationSet mimeType="audio/mp4" contentType="audio" lang="en">
      <SegmentTemplate timescale="1" duration="6" media="a-seg-$Number$.m4s" initialization="a-init-$Bandwidth$.m4s"/>
      <Representation id="a128" bandwidth="128000" codecs="mp4a.40.2" audioSamplingRate="48000"/>
    </AdaptationSet>
    <AdaptationSet mimeType="text/vtt" contentType="text" lang="en">
      <Representation id="sub-en" bandwidth="1000">
        <BaseURL>https://cdn.example.com/subs/en.vtt</BaseURL>
      </Representation>
    </AdaptationSet>
  </Period>
</MPD>)MPD";

static const char* kF4mV1 = R"F4M(<?xml version="1.0" encoding="UTF-8"?>
<manifest xmlns="http://ns.adobe.com/f4m/1.0">
  <baseURL>https://cdn.example.com/vod/</baseURL>
  <mimeType>video/mp4</mimeType>
  <media bitrate="800" width="640" height="360" url="low.mp4"/>
  <media bitrate="2500" width="1280" height="720" url="https://other.example.com/high.mp4"/>
</manifest>)F4M";

static const char* kSmilBasic = R"SMIL(<?xml version="1.0" encoding="UTF-8"?>
<smil>
  <head>
    <meta name="title" content="Test Video"/>
    <meta name="description" content="A test description"/>
    <meta name="date" content="2024-03-05"/>
    <meta base="https://cdn.example.com/smil/"/>
  </head>
  <body>
    <video src="rtmp://example.com/vod/mp4:movie.mp4" system-bitrate="1500000" width="1280" height="720"/>
    <video src="movie.mp4" system-bitrate="800000" width="640" height="360"/>
    <video src="movie.m3u8" system-bitrate="2000000"/>
    <audio src="audio.mp3" system-bitrate="128000"/>
    <textstream src="subs-en.vtt" systemLanguage="en" type="text/vtt"/>
    <imagestream src="thumb.jpg" type="image/jpeg" width="160" height="90"/>
  </body>
</smil>)SMIL";

static const std::map<std::string, std::string> kPages = {
    {"https://www.breitbart.com/videos/v/5cOz1yup/",
     R"PAGE(<html><head><title>Watch - Clyburn Test</title>
<meta property="og:title" content="Watch - Clyburn Test Title"/>
<meta property="og:description" content="Breitbart description"/>
<meta property="og:image" content="https://cdn.jwplayer.com/thumbs/5cOz1yup-1920.jpg"/>
</head><body></body></html>)PAGE"},
    {"https://www.europeantour.com/dpworld-tour/news/video/the-best-shots-of-the-2021-seasons/",
     R"PAGE(<html><body>
<brightcove-player video-id="6123456789001"></brightcove-player>
<script>var cfg={"ACCOUNT_ID":"5136026580001"};</script>
</body></html>)PAGE"},
    {"https://video.matchtv.ru/iframe/channel/106",
     R"PAGE(<html><body>
<div data-config="config=https://matchtv.example.com/feed/stream?token=abc"></div>
</body></html>)PAGE"},
    {"https://www.worldstarhiphop.com/videos/video.php?v=abc1234",
     R"PAGE(<html><head><title>Test Video - WorldStarHipHop</title></head><body>
<div class="content-heading">
<h1>Test Video Title</h1></div>
<video poster="https://example.com/poster.jpg">
  <source src="https://cdn.example.com/v-720.mp4" label="720p" type="video/mp4"/>
  <source src="https://cdn.example.com/v-360.mp4" label="360p" type="video/mp4"/>
  <track kind="subtitles" srclang="en" src="https://cdn.example.com/subs.vtt"/>
</video>
</body></html>)PAGE"},
    {"https://www.restudy.dk/video/play/id/1637",
     R"PAGE(<html><head>
<meta property="og:title" content="Restudy Test Video"/>
<meta property="og:description" content="Restudy desc"/>
</head><body></body></html>)PAGE"},
    {"https://cdn.portal.restudy.dk/dynamic/themes/front/awsmedia/SmilDirectory/video_1637.xml",
     kSmilBasic},
    {"https://www.oneplace.com/ministries/a-daily-walk/listen/living-in-the-last-days-part-2-958461.html",
     R"PAGE(<html><body>
<div class="details" id="x">
<h2 class="t">Episode Title</h2></div>
<div class="foo epDesc">  Episode description  </div>
<a mp3-url="https://cdn.example.com/ep.mp3">listen</a>
</body></html>)PAGE"},
    {"http://www.oktoberfest-tv.de/de/kameras/video/hb-zelt",
     R"PAGE(<html><body>
<h1><strong>Oktoberfest TV</strong>Fest Highlights</h1>
<script>var cfg={clip: {url: 'movie.mp4'}, netConnectionUrl: 'rtmp://example.com/vod/', canvas: {backgroundImage: 'url(https://example.com/thumb.jpg)'}};</script>
</body></html>)PAGE"},
    {"https://www.kankanews.com/a/2022-11-08/00310276054.shtml?appid=1088227",
     R"PAGE(<html><head><script>var omsid = "98765"; g.title = "Kanka Test Video";</script></head></html>)PAGE"},
    {"https://api-app.kankanews.com/kankan/pc/getvideo",
     R"JSON({"result": {"video": {
    "videourl": "https://cdn.example.com/kanka.mp4",
    "titlepic": "https://cdn.example.com/kanka.jpg"
}}})JSON"},
    {"http://www.slutload.com/embed_player/TD73btpBqSxc",
     R"PAGE(<html><head><title>Slutload Test Video</title></head><body>
<div data-video-url="https://cdn.example.com/slut.mp4" data-video-preview="https://cdn.example.com/slut.jpg"></div>
</body></html>)PAGE"},
    {"http://www.slutload.com/video/_/ZzZ999yYxWw/",
     R"PAGE(<html><body>
<h1><strong>Slutload Fallback</strong></h1>
<video src="https://cdn.example.com/slut2.mp4"></video>
</body></html>)PAGE"},
    {"https://musescore.com/user/123/scores/4567890",
     R"PAGE(<html><head>
<meta property="og:url" content="https://musescore.com/user/123/scores/4567890"/>
<link rel="canonical" href="https://musescore.com/user/123/scores/4567890/test-score"/>
<meta property="og:title" content="Test Score"/>
<meta name="description" content="A test score"/>
<meta property="og:image" content="https://cdn.example.com/score.jpg"/>
<meta name="musescore:author" content="Test Author"/>
<meta name="musescore:composer" content="Test Composer"/>
</head></html>)PAGE"},
    {"https://musescore.com/api/jmuse",
     R"JSON({"info": {"url": "https://cdn.example.com/score.mp3"}})JSON"},
    {"http://bx1.be/news/que-risque-lauteur-dune-fausse-alerte-a-la-bombe/",
     R"PAGE(<html><body>
<article id="post-4242" class="post"><h1>TeleBruxelles Test</h1></article>
<script>jwplayer("p").setup({file: "rtmp://example.com/vod/mp4:" + "movie" + ".mp4"});</script>
</body></html>)PAGE"},
    {"http://www.gamespot.com/videos/arma-3-community-guide-sitrep-i/2300-6410818/",
     R"PAGE(<html><head>
<meta name="description" content="GameSpot desc"/>
<meta property="og:image" content="https://cdn.example.com/gs.jpg"/>
</head><body>
<div data-video='{"title":"Test%20Game","guid":"gs-123","videoStreams":{"adaptive_stream":"https://cdn.example.com/gs-master.m3u8","adaptive_dash":"https://cdn.example.com/manifest.mpd"}}'></div>
</body></html>)PAGE"},
    {"https://www.bloomberg.com/news/videos/2021-09-14/apple-unveils-the-new-iphone-13-stock-doesn-t-move-much-video",
     R"PAGE(<html><head>
<meta property="og:title" content="Bloomberg Test: Video"/>
<meta property="og:description" content="Bloomberg desc"/>
<meta property="og:image" content="https://cdn.example.com/bb.jpg"/>
</head><body>
<script>var cfg={"bmmrId":"bb-123"};</script>
</body></html>)PAGE"},
    {"http://www.bloomberg.com/multimedia/api/embed?id=bb-123",
     R"JSON({"streams": [
    {"url": "https://cdn.example.com/master.m3u8", "muxing_format": "TS"},
    {"url": "https://cdn.example.com/manifest.f4m", "muxing_format": "F4M"}
]})JSON"},
    {"http://videos.toypics.net/view/514/chancebulged,-2-1/",
     R"PAGE(<html><head><title>Chance-Bulge'd, 2 - Toypics</title></head><body>
<h1 class="view-video-title">Chance-Bulge'd, 2</h1>
<p>More videos from <strong>kidsune</strong></p>
<video src="https://cdn.example.com/toy.mp4"></video>
</body></html>)PAGE"},
    {"http://videos.toypics.net/Mikey",
     R"PAGE(<html><body><ul>
<li><a href="/Mikey/public/">Public Videos (10)</a></li>
</ul></body></html>)PAGE"},
    {"http://videos.toypics.net/Mikey/public/1",
     R"PAGE(<html><body>
<div class="preview"><a href="https://videos.toypics.net/view/123">v1</a></div>
<div class="preview"><a href="https://videos.toypics.net/view/456">v2</a></div>
</body></html>)PAGE"},
    {"http://videos.toypics.net/Mikey/public/2",
     R"PAGE(<html><body>
<div class="preview"><a href="https://videos.toypics.net/view/789">v3</a></div>
</body></html>)PAGE"},
    {"https://www.mediaite.com/sports/bill-burr-test/",
     R"PAGE(<html><body><div data-video-id="abc123XYZ"></div></body></html>)PAGE"},
    {"https://cdn.jwplayer.com/v2/media/abc123XYZ",
     R"JSON({"playlist": [{"mediaid": "abc123XYZ", "title": "JW Test Clip", "description": "JW desc",
    "image": "https://example.com/thumb.jpg",
    "sources": [{"file": "https://cdn.example.com/master.m3u8", "type": "hls"},
                {"file": "https://cdn.example.com/video.mp4", "type": "mp4"}],
    "tracks": [{"file": "https://cdn.example.com/subs.vtt", "kind": "captions",
                "label": "English"}]}]})JSON"},
    {"https://www.mlssoccer.com/video/test-video",
     R"PAGE(<html><body>
<div data-options="{&quot;videoList&quot;:[{&quot;accountId&quot;:123456,&quot;videoId&quot;:789012}]}"></div>
</body></html>)PAGE"},
};

static ExtractContext ctx_for() {
    WebpageFetcher fetch = [](const FetchRequest& req) -> std::optional<FetchResult> {
        auto it = kPages.find(req.url);
        if (it != kPages.end()) return FetchResult{it->second, req.url};
        if (req.url.size() >= 14 &&
            req.url.compare(req.url.size() - 14, 14, "gs-master.m3u8") == 0)
            return FetchResult{kM3u8Master, req.url};
        if (req.url.size() >= 5 && req.url.compare(req.url.size() - 5, 5, ".m3u8") == 0)
            return FetchResult{kM3u8Media, req.url};
        if (req.url.size() >= 4 && req.url.compare(req.url.size() - 4, 4, ".mpd") == 0)
            return FetchResult{kMpdTemplate, req.url};
        if (req.url.size() >= 4 && req.url.compare(req.url.size() - 4, 4, ".f4m") == 0)
            return FetchResult{kF4mV1, req.url};
        if (req.url.size() >= 5 && req.url.compare(req.url.size() - 5, 5, ".smil") == 0)
            return FetchResult{kSmilBasic, req.url};
        return std::nullopt;
    };
    return make_context(fetch);
}

static const Value& fmt(const Value& info, size_t i) {
    const Value* formats = info.find("formats");
    CHECK(formats != nullptr);
    return formats->as_array().at(i);
}

static size_t fmt_count(const Value& info) {
    const Value* formats = info.find("formats");
    return formats ? formats->as_array().size() : 0;
}

static double fmt_num(const Value& f, const char* key) {
    const Value* v = f.find(key);
    return v && v->is_number() ? v->as_number() : -1;
}

int main() {
    auto ctx = ctx_for();

    // ---- URL matching: every group2 extractor matches its own URL ----
    {
        const std::vector<std::pair<std::string, std::string>> cases = {
            {"gvsearch:test query", "GoogleSearch"},
            {"https://www.breitbart.com/videos/v/5cOz1yup/", "BreitBart"},
            {"https://www.europeantour.com/dpworld-tour/news/video/the-best-shots-of-the-2021-seasons/", "EuropeanTour"},
            {"https://matchtv.ru/on-air", "MatchTV"},
            {"https://video.matchtv.ru/iframe/channel/106", "MatchTV"},
            {"https://www.worldstarhiphop.com/videos/video.php?v=abc1234", "WorldStarHipHop"},
            {"http://m.worldstarhiphop.com/android/video.php?v=abc1234", "WorldStarHipHop"},
            {"https://www.restudy.dk/video/play/id/1637", "Restudy"},
            {"https://portal.restudy.dk/video/leiden-frosteffekt/id/1637", "Restudy"},
            {"https://www.oneplace.com/ministries/a-daily-walk/listen/living-in-the-last-days-part-2-958461.html", "OnePlacePodcast"},
            {"http://www.oktoberfest-tv.de/de/kameras/video/hb-zelt", "OktoberfestTV"},
            {"https://www.kankanews.com/a/2022-11-08/00310276054.shtml?appid=1088227", "KankaNews"},
            {"http://www.slutload.com/video/virginie-baisee-en-cam/TD73btpBqSxc/", "Slutload"},
            {"http://www.slutload.com/embed_player/TD73btpBqSxc/", "Slutload"},
            {"http://www.slutload.com/watch/TD73btpBqSxc/Virginie-Baisee-En-Cam.html", "Slutload"},
            {"https://musescore.com/user/123/scores/4567890", "MuseScore"},
            {"https://musescore.com/classicman/fur-elise", "MuseScore"},
            {"http://bx1.be/news/que-risque-lauteur-dune-fausse-alerte-a-la-bombe/", "TeleBruxelles"},
            {"https://www.telebruxelles.be/news/test", "TeleBruxelles"},
            {"http://www.gamespot.com/videos/arma-3-community-guide-sitrep-i/2300-6410818/", "GameSpot"},
            {"https://www.gamespot.com/videos/embed/6439218/", "GameSpot"},
            {"https://www.bloomberg.com/news/videos/2021-09-14/apple-unveils-the-new-iphone-13-stock-doesn-t-move-much-video", "Bloomberg"},
            {"http://videos.toypics.net/view/514/chancebulged,-2-1/", "Toypics"},
            {"http://videos.toypics.net/Mikey", "ToypicsUser"},
            {"https://cloudflarestream.com/0123456789abcdef0123456789abcdef", "CloudflareStream"},
            {"https://embed.cloudflarestream.com/embed/we4g.fla9.latest.js?video=31c9291ab41fac05471db4e73aa11717", "CloudflareStream"},
            {"https://www.mediaite.com/sports/bill-burr-test/", "Mediaite"},
            {"https://www.mlssoccer.com/video/test-video", "MLSSoccer"},
            {"https://www.whitecapsfc.com/video/highlights-test", "MLSSoccer"},
        };
        for (const auto& [url, key] : cases) {
            InfoExtractor* ie = find_extractor(url);
            CHECK(ie != nullptr);
            if (ie) CHECK_EQ(ie->ie_key(), key);
        }
        // _WORKING=False extractors stay registered but report not working.
        auto check_not_working = [](const std::string& url) {
            InfoExtractor* ie = find_extractor(url);
            CHECK(ie != nullptr);
            if (ie) CHECK(!ie->working());
        };
        check_not_working("https://www.restudy.dk/video/play/id/1637");
        check_not_working("http://www.oktoberfest-tv.de/de/kameras/video/hb-zelt");
        check_not_working("http://videos.toypics.net/view/514/");
        check_not_working("http://videos.toypics.net/Mikey");
        check_not_working("https://www.kankanews.com/a/2022-11-08/00310276054.shtml");
    }

    // ---- BreitBart ----
    {
        Value info = extract_url("https://www.breitbart.com/videos/v/5cOz1yup/", ctx);
        CHECK_EQ(info.get_string("id"), "5cOz1yup");
        CHECK_EQ(info.get_string("title"), "Watch - Clyburn Test Title");
        CHECK_EQ(info.get_string("description"), "Breitbart description");
        CHECK_EQ(info.get_string("thumbnail"),
                 "https://cdn.jwplayer.com/thumbs/5cOz1yup-1920.jpg");
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"),
                 "https://cdn.jwplayer.com/manifests/5cOz1yup.m3u8");
        CHECK_EQ(fmt(info, 0).get_string("ext"), "mp4");
    }

    // ---- EuropeanTour ----
    {
        Value info = extract_url(
            "https://www.europeantour.com/dpworld-tour/news/video/the-best-shots-of-the-2021-seasons/",
            ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("ie_key"), "BrightcoveNew");
        CHECK_EQ(info.get_string("url"),
                 "http://players.brightcove.net/5136026580001/default_default/index.html?videoId=6123456789001");
        CHECK(info.find("id") == nullptr);
    }

    // ---- MatchTV ----
    {
        Value info = extract_url("https://matchtv.ru/on-air", ctx);
        CHECK_EQ(info.get_string("id"), "matchtv-live");
        CHECK_EQ(info.get_string("title"), "Матч ТВ - Прямой эфир");
        CHECK(info.find("is_live") && info.find("is_live")->as_bool());
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"),
                 "https://matchtv.example.com/media/stream.m3u8");
    }

    // ---- WorldStarHipHop ----
    {
        Value info = extract_url("https://www.worldstarhiphop.com/videos/video.php?v=abc1234",
                                 ctx);
        CHECK_EQ(info.get_string("id"), "abc1234");
        CHECK_EQ(info.get_string("title"), "Test Video Title");
        CHECK_EQ(info.get_string("thumbnail"), "https://example.com/poster.jpg");
        CHECK_EQ(fmt_count(info), size_t(2));
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "720p");
        CHECK_NEAR(fmt_num(fmt(info, 0), "height"), 720, 0.1);
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "360p");
        const Value* subs = info.find("subtitles");
        CHECK(subs != nullptr);
        if (subs) {
            const Value* en = subs->find("en");
            CHECK(en != nullptr && en->is_array() && en->as_array().size() == 1);
        }
    }

    // ---- Restudy ----
    {
        Value info = extract_url("https://www.restudy.dk/video/play/id/1637", ctx);
        CHECK_EQ(info.get_string("id"), "1637");
        CHECK_EQ(info.get_string("title"), "Restudy Test Video");
        CHECK_EQ(info.get_string("description"), "Restudy desc");
        CHECK_EQ(fmt_count(info), size_t(4));
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "http-800");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/smil/movie.mp4");
        CHECK_NEAR(fmt_num(fmt(info, 0), "tbr"), 800, 0.1);
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "hls-2000");
        CHECK_EQ(fmt(info, 3).get_string("format_id"), "imagestream-1");
    }

    // ---- OnePlace ----
    {
        Value info = extract_url(
            "https://www.oneplace.com/ministries/a-daily-walk/listen/living-in-the-last-days-part-2-958461.html",
            ctx);
        CHECK_EQ(info.get_string("id"), "958461");
        // Python returns the uncleaned 'Episode Title</h2' here too.
        CHECK_EQ(info.get_string("title"), "Episode Title</h2");
        CHECK_EQ(info.get_string("description"), "Episode description");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/ep.mp3");
        CHECK_EQ(info.get_string("ext"), "mp3");
        CHECK_EQ(info.get_string("vcodec"), "none");
    }

    // ---- OktoberfestTV ----
    {
        Value info = extract_url("http://www.oktoberfest-tv.de/de/kameras/video/hb-zelt", ctx);
        CHECK_EQ(info.get_string("id"), "hb-zelt");
        CHECK_EQ(info.get_string("title"), "Fest Highlights");
        CHECK_EQ(info.get_string("url"), "rtmp://example.com/vod/movie.mp4");
        CHECK_EQ(info.get_string("ext"), "mp4");
        CHECK(info.find("is_live") && info.find("is_live")->as_bool());
        CHECK_EQ(info.get_string("thumbnail"), "https://example.com/thumb.jpg");
    }

    // ---- KankaNews ----
    {
        Value info = extract_url(
            "https://www.kankanews.com/a/2022-11-08/00310276054.shtml?appid=1088227", ctx);
        CHECK_EQ(info.get_string("id"), "98765");
        CHECK_EQ(info.get_string("title"), "Kanka Test Video");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/kanka.mp4");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/kanka.jpg");
    }

    // ---- Slutload (embed page) ----
    {
        Value info = extract_url("http://www.slutload.com/embed_player/TD73btpBqSxc/", ctx);
        CHECK_EQ(info.get_string("id"), "TD73btpBqSxc");
        CHECK_EQ(info.get_string("title"), "Slutload Test Video");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/slut.mp4");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/slut.jpg");
        CHECK_NEAR(fmt_num(info, "age_limit"), 18, 0.1);
    }

    // ---- Slutload (fallback: embed fetch misses, html5 entry) ----
    {
        Value info = extract_url(
            "http://www.slutload.com/video/virginie-baisee-en-cam/ZzZ999yYxWw/", ctx);
        CHECK_EQ(info.get_string("id"), "ZzZ999yYxWw");
        CHECK_EQ(info.get_string("title"), "Slutload Fallback");
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/slut2.mp4");
        CHECK_NEAR(fmt_num(info, "age_limit"), 18, 0.1);
    }

    // ---- MuseScore ----
    {
        Value info = extract_url("https://musescore.com/user/123/scores/4567890", ctx);
        CHECK_EQ(info.get_string("id"), "4567890");
        CHECK_EQ(info.get_string("title"), "Test Score");
        CHECK_EQ(info.get_string("description"), "A test score");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/score.jpg");
        CHECK_EQ(info.get_string("uploader"), "Test Author");
        CHECK_EQ(info.get_string("creator"), "Test Composer");
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/score.mp3");
        CHECK_EQ(fmt(info, 0).get_string("ext"), "mp3");
        CHECK_EQ(fmt(info, 0).get_string("vcodec"), "none");
    }

    // ---- TeleBruxelles ----
    {
        Value info = extract_url(
            "http://bx1.be/news/que-risque-lauteur-dune-fausse-alerte-a-la-bombe/", ctx);
        CHECK_EQ(info.get_string("id"), "4242");
        CHECK_EQ(info.get_string("display_id"),
                 "que-risque-lauteur-dune-fausse-alerte-a-la-bombe");
        CHECK_EQ(info.get_string("title"), "TeleBruxelles Test");
        CHECK(info.find("is_live") && !info.find("is_live")->as_bool());
        CHECK_EQ(fmt_count(info), size_t(7));
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hls");
        CHECK_EQ(fmt(info, 0).get_string("url"),
                 "http://example.com/vod/mp4:movie.mp4/playlist.m3u8");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "hds-800");
        CHECK_EQ(fmt(info, 3).get_string("format_id"), "dash-v720");
        CHECK_EQ(fmt(info, 6).get_string("format_id"), "rtmp");
        CHECK_EQ(fmt(info, 6).get_string("url"), "rtmp://example.com/vod/mp4:movie.mp4");
    }

    // ---- GameSpot ----
    {
        Value info = extract_url(
            "http://www.gamespot.com/videos/arma-3-community-guide-sitrep-i/2300-6410818/",
            ctx);
        CHECK_EQ(info.get_string("id"), "gs-123");
        CHECK_EQ(info.get_string("display_id"), "6410818");
        CHECK_EQ(info.get_string("title"), "Test Game");
        CHECK_EQ(info.get_string("description"), "GameSpot desc");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/gs.jpg");
        CHECK_EQ(fmt_count(info), size_t(7));
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hls-800");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/gs-low.m3u8");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "http-800");
        CHECK_EQ(fmt(info, 1).get_string("protocol"), "http");
        CHECK_EQ(fmt(info, 1).get_string("url"), "https://cdn.example.com/gs-low.mp4");
        CHECK_EQ(fmt(info, 2).get_string("format_id"), "hls-2500");
        CHECK_EQ(fmt(info, 4).get_string("format_id"), "dash-v720");
        CHECK_EQ(fmt(info, 6).get_string("format_id"), "dash-a128");
    }

    // ---- Bloomberg ----
    {
        Value info = extract_url(
            "https://www.bloomberg.com/news/videos/2021-09-14/apple-unveils-the-new-iphone-13-stock-doesn-t-move-much-video",
            ctx);
        CHECK_EQ(info.get_string("id"), "bb-123");
        CHECK_EQ(info.get_string("title"), "Bloomberg Test");
        CHECK_EQ(info.get_string("description"), "Bloomberg desc");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/bb.jpg");
        CHECK_EQ(fmt_count(info), size_t(3));
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hls");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/master.m3u8");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "hds-800");
        CHECK_EQ(fmt(info, 1).get_string("url"), "https://cdn.example.com/vod//low.mp4");
        CHECK_EQ(fmt(info, 2).get_string("format_id"), "hds-2500");
    }

    // ---- Toypics ----
    {
        Value info = extract_url("http://videos.toypics.net/view/514/chancebulged,-2-1/", ctx);
        CHECK_EQ(info.get_string("id"), "514");
        CHECK_EQ(info.get_string("title"), "Chance-Bulge'd, 2");
        CHECK_EQ(info.get_string("uploader"), "kidsune");
        CHECK_NEAR(fmt_num(info, "age_limit"), 18, 0.1);
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/toy.mp4");
        CHECK_EQ(fmt(info, 0).get_string("ext"), "mp4");
    }

    // ---- ToypicsUser ----
    {
        Value info = extract_url("http://videos.toypics.net/Mikey", ctx);
        CHECK_EQ(info.get_string("_type"), "playlist");
        CHECK_EQ(info.get_string("id"), "Mikey");
        const Value* entries = info.find("entries");
        CHECK(entries != nullptr);
        if (entries) {
            CHECK_EQ(entries->as_array().size(), size_t(3));
            CHECK_EQ(entries->as_array()[0].get_string("url"),
                     "https://videos.toypics.net/view/123");
            CHECK_EQ(entries->as_array()[0].get_string("ie_key"), "Toypics");
            CHECK_EQ(entries->as_array()[2].get_string("url"),
                     "https://videos.toypics.net/view/789");
        }
    }

    // ---- CloudflareStream (plain id) ----
    {
        Value info = extract_url(
            "https://cloudflarestream.com/0123456789abcdef0123456789abcdef", ctx);
        CHECK_EQ(info.get_string("id"), "0123456789abcdef0123456789abcdef");
        CHECK_EQ(info.get_string("title"), "0123456789abcdef0123456789abcdef");
        CHECK_EQ(info.get_string("thumbnail"),
                 "https://cloudflarestream.com/0123456789abcdef0123456789abcdef/thumbnails/thumbnail.jpg");
        CHECK_EQ(fmt_count(info), size_t(4));
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hls");
        CHECK_EQ(fmt(info, 0).get_string("url"),
                 "https://cloudflarestream.com/0123456789abcdef0123456789abcdef/manifest/video.m3u8");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "dash-v720");
        CHECK_EQ(fmt(info, 3).get_string("format_id"), "dash-a128");
        const Value* subs = info.find("subtitles");
        CHECK(subs != nullptr);
        if (subs) {
            const Value* en = subs->find("en");
            CHECK(en != nullptr && en->is_array() && en->as_array().size() == 1);
            if (en && en->is_array() && !en->as_array().empty())
                CHECK_EQ(en->as_array()[0].get_string("url"),
                         "https://cdn.example.com/subs/en.vtt");
        }
    }

    // ---- CloudflareStream (signed JWT URL) ----
    {
        const std::string jwt =
            "eyJhbGciOiJIUzI1NiJ9.eyJzdWIiOiIwMTIzNDU2Nzg5YWJjZGVmMDEyMzQ1Njc4OWFiY2RlZiJ9.sig";
        Value info = extract_url("https://cloudflarestream.com/" + jwt, ctx);
        CHECK_EQ(info.get_string("id"), "0123456789abcdef0123456789abcdef");
        // base_url still uses the raw JWT (Python computes it first).
        CHECK_EQ(fmt(info, 0).get_string("url"),
                 "https://cloudflarestream.com/" + jwt + "/manifest/video.m3u8");
        CHECK_EQ(info.get_string("thumbnail"),
                 "https://cloudflarestream.com/" + jwt + "/thumbnails/thumbnail.jpg");
        CHECK_EQ(fmt_count(info), size_t(4));
    }

    // ---- Mediaite (JWPlayer) ----
    {
        Value info = extract_url("https://www.mediaite.com/sports/bill-burr-test/", ctx);
        CHECK_EQ(info.get_string("id"), "abc123XYZ");
        CHECK_EQ(info.get_string("title"), "JW Test Clip");
        CHECK_EQ(info.get_string("description"), "JW desc");
        CHECK_EQ(info.get_string("thumbnail"), "https://example.com/thumb.jpg");
        CHECK_EQ(fmt_count(info), size_t(2));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/master.m3u8");
        CHECK_EQ(fmt(info, 1).get_string("url"), "https://cdn.example.com/video.mp4");
        const Value* subs = info.find("subtitles");
        CHECK(subs != nullptr);
        if (subs) {
            const Value* en = subs->find("English");
            CHECK(en != nullptr && en->is_array() && en->as_array().size() == 1);
        }
    }

    // ---- MLSSoccer ----
    {
        Value info = extract_url("https://www.mlssoccer.com/video/test-video", ctx);
        CHECK_EQ(info.get_string("id"), "test-video");
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("ie_key"), "BrightcoveNew");
        CHECK_EQ(info.get_string("url"),
                 "https://players.brightcove.net/123456/default_default/index.html?videoId=789012");
    }

    return test_finish("extractors_group2");
}
