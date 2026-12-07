// Tests for src/extractors_group9.cpp (site extractors, group 9).
// The fetcher serves canned pages, so no real site is contacted.
// Fixtures are minimal pages containing exactly what each Python
// _real_extract reads (see yt-dlp-src/yt_dlp/extractor/*.py); expected
// values are from cpp/scripts/oracle_group9.py.
#include "extractor_base.hpp"

#include <functional>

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
static const char* kMpd = R"MPD(<?xml version="1.0" encoding="UTF-8"?>
<MPD xmlns="urn:mpeg:dash:schema:mpd:2011" mediaPresentationDuration="PT60S" type="static">
  <Period id="p0" duration="PT60S">
    <AdaptationSet mimeType="video/mp4" contentType="video">
      <SegmentTemplate timescale="1" duration="6" media="seg-$Number$.m4s" initialization="init-$Bandwidth$.m4s"/>
      <Representation id="v720" bandwidth="2500000" width="1280" height="720" codecs="avc1.64001f" frameRate="30"/>
      <Representation id="v360" bandwidth="800000" width="640" height="360" codecs="avc1.4d401e"/>
    </AdaptationSet>
  </Period>
</MPD>)MPD";
static const std::map<std::string, std::string> kPages = {
    {"http://www.democracynow.org/shows/2015/7/3",
     R"PAGE(<html><head><meta property="og:description" content="Democracy Now! description here"/></head><body>
<script type="text/json">{"title": "Daily Show for July 03, 2015", "file": "https://cdn.example.com/dn2015-0703-001.mp4", "audio": "https://cdn.example.com/dn2015-0703-001.mp3", "video": "", "high_res_video": "https://cdn.example.com/dn2015-0703-001-hi.mp4", "image": "https://cdn.example.com/dn.jpg", "caption_file": "https://cdn.example.com/dn.srt", "captions": [{"language": "es", "url": "https://cdn.example.com/dn-es.srt"}]}</script>
</body></html>)PAGE"},
    {"https://truthsocial.com/api/v1/statuses/108779000807761862",
     R"PAGE({"id": "108779000807761862", "content": "<p>Truth post text here</p>", "created_at": "2022-08-07T01:30:27.000Z", "account": {"username": "realDonaldTrump", "display_name": "Donald J. Trump"}, "media_attachments": [{"url": "https://cdn.example.com/truth.mov", "type": "video"}], "reblogs_count": 5, "favourites_count": 10, "replies_count": 3})PAGE"},
    {"https://content.tmgvideo.nl/playlist/item=gaMItuoSeUg2/playlist.json",
     R"PAGE({"items": [{"title": "Historisch scheepswrak slaat na 100 jaar los", "description": "Telegraaf description here", "duration": 55, "poster": "https://cdn.example.com/tel.jpg", "datecreated": "2019-11-03 10:00:00", "locations": {"adaptive": [{"src": "https://cdn.example.com/tel.m3u8"}, {"src": "https://cdn.example.com/tel.mpd"}], "progressive": [{"sources": [{"src": "https://cdn.example.com/tel-720.mp4"}], "label": "720p", "width": 1280, "height": 720}]}}]})PAGE"},
    {"http://www.jove.com/video/2744/electrode-positioning-montage-transcranial-direct-current",
     R"PAGE(<html><head>
<meta name="citation_title" content="Electrode Positioning and Montage in Transcranial Direct Current Stimulation"/>
<meta name="citation_publication_date" content="2011/05/23"/>
<meta property="og:image" content="https://cdn.example.com/jove.png"/>
<meta name="num_comments" content="42 Comments"/>
</head><body>
<a href="/video-chapters?videoid=2744">chapters</a>
<div id="section_body_summary"><p class="jove_content">Jove description here</p></div>
</body></html>)PAGE"},
    {"http://www.jove.com/video-chapters?videoid=2744",
     R"PAGE(<chapters video="https://cdn.example.com/jove.mp4"/>)PAGE"},
    {"https://screenrec.com/share/lkmH0Zu5gM",
     R"PAGE(<html><head><meta property="og:image" content="https://cdn.example.com/sr-og.jpg"/></head><body>
<script>var vars = {clip_id: "clip123", foo: 1};</script>
</body></html>)PAGE"},
    {"https://screenrec.com/share/deMq9rFaZz",
     R"PAGE(<html><head><meta property="og:image" content="https://cdn.example.com/sr-og.jpg"/></head><body>
<script>var params = {live_id: "live456", foo: 1};</script>
</body></html>)PAGE"},
    {"https://services.iol.pt/matrix?userId=",
     R"PAGE(wmsauthtoken123)PAGE"},
    {"https://tviplayer.iol.pt/programa/jornal-das-8/53c6b3903004dc006243d0cf/video/61c8e8b90cf2c7ea0f0f71a9",
     R"PAGE(<html><head>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "TVEpisode", "seasonNumber": 8, "name": "Jornal das 8"}</script>
<meta property="og:title" content="OG Jornal title"/>
</head><body>
<script>
var x = 1;
 opts = { video: [{"videoUrl": "https://cdn.example.com/tvi.m3u8", "title": "Jornal das 8 - 26 de dezembro de 2021", "cover": "https://img.iol.pt/image/id/61c8ee630cf2cc58e7d98d9f/", "duration": 4167, "episodeNum": 8}] };
</script></body></html>)PAGE"},
    {"https://tviplayer.iol.pt/video/62c4131c0cf2f9a86eac06bb",
     R"PAGE(<html><head></head><body>
<script>
 opts = { video: [{"videoUrl": "https://cdn.example.com/tvi2.m3u8", "title": "David e Mickael Carreira respondem", "cover": "https://img.iol.pt/image/id/62c416490cf2ea367d4433fd/", "duration": 148}] };
</script></body></html>)PAGE"},
    {"https://tviplayer.iol.pt/programa/para-sempre/61716c360cf2365a5ed894c4/episodio/t1e187",
     R"PAGE(<html><head>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "TVEpisode", "seasonNumber": 1, "name": "Para Sempre"}</script>
</head><body>
<script>
 opts = { video: [{"videoUrl": "https://cdn.example.com/tvi3.m3u8", "title": "Quem denunciou Pedro?", "cover": "https://img.iol.pt/image/id/62eda30b0cf2ea367d48973b/", "duration": 1250, "episodeNum": 187}] };
</script></body></html>)PAGE"},
    {"https://adult.noodlemagazine.com/watch/-67421364_456239604",
     R"PAGE(<html><head>
<meta property="og:title" content="Aria alexander manojob"/>
<meta property="og:image" content="https://cdn.example.com/noodle.jpg"/>
<meta property="og:description" content="Aria alexander manojob watch online hight quality video"/>
<meta name="video:duration" content="15:03"/>
<meta name="video:tag" content="aria, alexander, manojob"/>
<meta name="ya:ovs:views_total" content="12345"/>
<meta name="ya:ovs:likes" content="42"/>
<meta name="ya:ovs:upload_date" content="2019-02-18"/>
</head><body>
<script>window.playlist = {"image": "https://cdn.example.com/noodle-pl.jpg", "sources": [{"file": "/videos/noodle-720.mp4", "label": "720", "type": "mp4"}, {"file": "/videos/noodle.m3u8", "label": "hls", "type": "hls"}]};</script>
</body></html>)PAGE"},
    {"http://www.youjizz.com/videos/zeichentrick-1-2189178.html",
     R"PAGE(<html><head><title>Zeichentrick 1</title>
<meta name="rating" content="RTA-5042-1996-1400-1577-RTA"/>
</head><body>
<script>
Encodings = [{"filename": "https://cdn.example.com/yj-720.mp4", "name": "720p"}, {"filename": "https://cdn.example.com/yj.m3u8", "name": "hls"}];
</script>
<p><strong>Runtime:</strong>47:54</p>
<p><strong>Uploaded By: <a href="/user/x">uploadername</a></strong></p>
</body></html>)PAGE"},
    {"https://play.nova.bg/video/ochakvaite/season-0/ochakvaite-2022-07-22-sybudi-se-sat/606627",
     R"PAGE(<html><head>
<meta property="og:image" content="https://nbg-img.fite.tv/img/606627_460x260.jpg"/>
<meta property="og:description" content="29 сек"/>
</head><body>
<script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"video": {"title": "Събуди се - събота по NOVA (23.07.2022)", "slug": "ochakvaite/season-0/ochakvaite-2022-07-22-sybudi-se-sat", "duration": "29", "published_at": "2022-07-22T12:05:47Z", "view_count": 123}}}}</script>
</body></html>)PAGE"},
    {"https://play.nova.bg/api/client",
     R"PAGE({"accessToken": "novatoken123"})PAGE"},
    {"https://nbg-api.fite.tv/api/v2/videos/606627/streams",
     R"PAGE([{"links": {"play": {"href": "https://cdn.example.com/nova.m3u8"}}}] )PAGE"},
    {"http://api.20min.ch/video/469148/show",
     R"PAGE({"content": {"title": "85 000 Franken für 15 perfekte Minuten", "lead": "20min description here", "thumbnail": "https://cdn.example.com/20min.jpg", "communityobject": {"thumbs_up": 10, "thumbs_down": 2}}})PAGE"},
    {"http://5-tv.ru/news/96814/",
     R"PAGE(<html><head>
<meta property="og:title" content="Россияне выбрали имя для общенациональной платежной системы"/>
<meta property="og:description" content="FiveTV description here"/>
<meta property="og:image" content="https://cdn.example.com/five.jpg"/>
<meta property="og:video:duration" content="180"/>
</head><body>
<div class="player" data-href="https://cdn.example.com/five.mp4">play</div>
</body></html>)PAGE"},
    {"http://www.rottentomatoes.com/m/toy_story_3/trailers/VycaVoBKhGuk",
     R"PAGE(<html><head></head><body>
<div class="scoreboard__title">Toy Story 3</div>
<script id="videos" type="application/json">[{"publicId": "VycaVoBKhGuk", "file": "https://cdn.example.com/rt.m3u8", "type": "hls", "title": "Toy Story 3: Trailer 2", "description": "Trailer description", "durationInSeconds": 149.941, "image": "https://cdn.example.com/rt.jpg"}, {"publicId": "other1", "file": "https://cdn.example.com/rt2.m3u8", "type": "hls", "title": "Toy Story 3: Trailer 1", "description": "Other trailer", "durationInSeconds": 100.5, "image": "https://cdn.example.com/rt2.jpg"}]</script>
</body></html>)PAGE"},
    {"http://www.rottentomatoes.com/m/toy_story_3",
     R"PAGE(<html><head></head><body>
<div class="scoreboard__title">Toy Story 3</div>
<script id="videos" type="application/json">[{"publicId": "VycaVoBKhGuk", "file": "https://cdn.example.com/rt.m3u8", "type": "hls", "title": "Toy Story 3: Trailer 2", "description": "Trailer description", "durationInSeconds": 149.941, "image": "https://cdn.example.com/rt.jpg"}, {"publicId": "other1", "file": "https://cdn.example.com/rt2.m3u8", "type": "hls", "title": "Toy Story 3: Trailer 1", "description": "Other trailer", "durationInSeconds": 100.5, "image": "https://cdn.example.com/rt2.jpg"}]</script>
</body></html>)PAGE"},
    {"https://of.tv/video/627d7d95b353db0001dadd1a",
     R"PAGE(<html><head></head><body>
<script src="https://player.zype.com/embed/627d7d95b353db0001dadd1a.js?api_key=TESTKEY123"></script>
<a class="creator-name" href="/creators/x">This is Fire</a>
</body></html>)PAGE"},
    {"https://of.tv/creators/this-is-fire/",
     R"PAGE(<html><head></head><body>
<script>var remaining_videos = [{"discovery_url": "https://of.tv/video/aaa111"}, {"discovery_url": "https://of.tv/video/bbb222"}];</script>
</body></html>)PAGE"},
    {"http://video.varzesh3.com/video/112785/%D8%AF%D9%84%D9%87-%D8%B9%D9%84%DB%8C%D8%9B-%D8%B3%D8%AA%D8%A7%D8%B1%D9%87-%D9%86%D9%88%D8%B8%D9%87%D9%88%D8%B1-%D9%84%DB%8C%DA%AF-%D8%A8%D8%B1%D8%AA%D8%B1-%D8%AC%D8%B2%DB%8C%D8%B1%D9%87",
     R"PAGE(<html><head>
<title>ویدیو ورزش 3 | دله علی؛ ستاره نوظهور لیگ برتر جزیره</title>
<meta property="og:image" content="https://cdn.example.com/varz.jpg"/>
</head><body>
<source src="https://cdn.example.com/varz.mp4" type="video/mp4"/>
<div class="matn">فوتبال 120</div>
<link rel='canonical' href='/?p=112785'/>
</body></html>)PAGE"},
    {"https://www.netzkino.de/details/snow-beast",
     R"PAGE(<html><head></head><body>
<script id="__NEXT_DATA__" type="application/json">{"props": {"__dehydratedState": {"queries": [{"state": {"data": {"data": [{"__typename": "CmsMovie", "originalTitle": "Snow Beast", "fskRating": 12, "cast": {"nodes": [{"person": {"name": "Actor One"}}, {"person": {"name": "Actor Two"}}, {"person": {"name": "Actor Three"}}]}, "categories": {"nodes": [{"category": {"title": "Horror"}}, {"category": {"title": "Thriller"}}, {"category": {"title": "Action"}}, {"category": {"title": "Adventure"}}, {"category": {"title": "Drama"}}, {"category": {"title": "Sci-Fi"}}, {"category": {"title": "Fantasy"}}]}, "directors": {"nodes": [{"person": {"name": "Director One"}}]}, "writers": {"nodes": [{"person": {"name": "Writer One"}}]}, "longSynopsis": "Netzkino description here", "runtimeInSeconds": 5400, "productionCountry": "US", "productionYear": 2011, "coverImage": {"masterUrl": "https://cdn.example.com/netz.jpg"}, "videoSource": {"pmdUrl": "snow-beast/master.m3u8"}, "licenses": {"nodes": []}}]}}}]}}}</script>
</body></html>)PAGE"},
};

static const char* kToonEpisodeApi = R"JSON({"objects": [{"episode_name": "Football", "episode_id": "217147", "entry_id": "0_abc123", "thumbnail_url": "https://cdn.example.com/tg.jpg", "description": "Bernard decides to play football in order to be better than Lloyd and tries to beat him no matter how, he even cheats.", "hms": "10:00", "show_name": "Bernard", "season_num": "2", "episode_num": "1", "categories": ["Animation"]}]})JSON";
static const char* kToonShowApi = R"JSON({"show_name": "Om Nom Stories Around The World", "objects": [{"episode_name": "Episode One", "episode_id": "227760", "entry_id": "0_ep1", "thumbnail_url": "https://cdn.example.com/tg1.jpg", "description": "First episode", "hms": "5:00", "show_name": "Om Nom Stories Around The World", "season_num": "1", "episode_num": "1", "categories": ["Animation"]}, {"episode_name": "Episode Two", "episode_id": "227761", "entry_id": "0_ep2", "thumbnail_url": "https://cdn.example.com/tg2.jpg", "description": "Second episode", "hms": "6:30", "show_name": "Om Nom Stories Around The World", "season_num": "1", "episode_num": "2", "categories": ["Animation"]}]})JSON";
static const char* kTelegraafGraphql = R"JSON({"data": {"article": {"videos": [{"videoId": "gaMItuoSeUg2"}]}}})JSON";
static const char* kDliveVodApi = R"JSON({"data": {"pastBroadcast": {"content": "DLive VOD description", "createdAt": 1562011015000, "length": 3600, "playbackUrl": "https://cdn.example.com/dlive.m3u8", "title": "Minecraft with james charles epic", "thumbnailUrl": "https://cdn.example.com/dlive.jpg", "viewCount": 42}}})JSON";
static const char* kDliveStreamApi = R"JSON({"data": {"userByDisplayName": {"livestream": {"content": "Stream description", "createdAt": 1562011015000, "title": "Live stream title", "thumbnailUrl": "https://cdn.example.com/dlive-live.jpg", "watchingCount": 7}, "username": "pdp"}}})JSON";
static const char* kScreenrecXml1 = R"XML(<response><info><url>https://cdn.example.com/sr.m3u8</url><meta><clip_image>https://cdn.example.com/sr.jpg</clip_image><clip_date_created>2026-11-19</clip_date_created><clip_long_descr>ScreenRec long description</clip_long_descr><clip_title>Settings Panel Overview Tour</clip_title></meta></info></response>)XML";
static const char* kScreenrecXml2 = R"XML(<response><info><url>https://cdn.example.com/sr2.m3u8</url><meta><clip_image>https://cdn.example.com/sr2.jpg</clip_image><clip_date_created>2026-11-17</clip_date_created><clip_descr>ScreenRec short description</clip_descr><clip_title>Quick Tour of Analytics Panel</clip_title></meta></info></response>)XML";

static bool starts_with(const std::string& s, const std::string& p) {
    return s.size() >= p.size() && s.compare(0, p.size(), p) == 0;
}

static ExtractContext ctx_for(const Value& params = Value::object({})) {
    WebpageFetcher fetch = [](const FetchRequest& req) -> std::optional<FetchResult> {
        // Prefix / POST-body / query dispatch (mirrors oracle_group9.py).
        if (starts_with(req.url, "http://api.toongoggles.com/search"))
            return FetchResult{kToonEpisodeApi, req.url};
        if (starts_with(req.url, "http://api.toongoggles.com/getepisodesbyshow"))
            return FetchResult{kToonShowApi, req.url};
        if (starts_with(req.url, "https://app.telegraaf.nl/graphql"))
            return FetchResult{kTelegraafGraphql, req.url};
        if (starts_with(req.url, "https://graphigo.prd.dlive.tv/")) {
            if (req.data && req.data->find("pastBroadcast") != std::string::npos)
                return FetchResult{kDliveVodApi, req.url};
            return FetchResult{kDliveStreamApi, req.url};
        }
        if (starts_with(req.url, "https://service.webvideocore.net/")) {
            auto it = req.query.find("clip_id");
            if (it != req.query.end() && it->second == "live456")
                return FetchResult{kScreenrecXml2, req.url};
            return FetchResult{kScreenrecXml1, req.url};
        }
        std::string url = req.url;
        if (!req.query.empty()) {
            url += (url.find('?') == std::string::npos) ? "?" : "&";
            bool first = true;
            for (const auto& [k, v] : req.query) {
                if (!first) url += "&";
                first = false;
                url += k + "=" + v;
            }
        }
        auto it = kPages.find(url);
        if (it != kPages.end()) return FetchResult{it->second, url};
        if (url.find(".m3u8") != std::string::npos)
            return FetchResult{kM3u8Media, url};
        if (url.find(".mpd") != std::string::npos) return FetchResult{kMpd, url};
        return std::nullopt;
    };
    return make_context(fetch, params);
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

static const Value* fmt_by_url(const Value& info, const std::string& sub) {
    const Value* formats = info.find("formats");
    if (!formats) return nullptr;
    for (const Value& f : formats->as_array()) {
        const Value* u = f.find("url");
        if (u && u->is_string() && u->as_string().find(sub) != std::string::npos) return &f;
    }
    return nullptr;
}

static double info_num(const Value& info, const char* key) {
    const Value* v = info.find(key);
    return v && v->is_number() ? v->as_number() : -999999;
}

static std::string arr_str(const Value& info, const char* key, size_t i) {
    const Value* v = info.find(key);
    if (!v || !v->is_array() || v->as_array().size() <= i) return "";
    const Value& e = v->as_array()[i];
    return e.is_string() ? e.as_string() : "";
}

static size_t entry_count(const Value& info) {
    const Value* entries = info.find("entries");
    return entries ? entries->as_array().size() : 0;
}

static const Value& entry(const Value& info, size_t i) {
    const Value* entries = info.find("entries");
    CHECK(entries != nullptr);
    return entries->as_array().at(i);
}

static bool info_is_null(const Value& info, const char* key) {
    const Value* v = info.find(key);
    return v == nullptr || v->is_null();
}

int main() {
    auto ctx = ctx_for();
    // ToonGoggles episode (url_transparent to Kaltura).
    {
        auto info = extract_url("http://www.toongoggles.com/shows/217143/bernard-season-2/episodes/217147/football", ctx);
        CHECK_EQ(info.get_string("_type"), "url_transparent");
        CHECK_EQ(info.get_string("ie_key"), "Kaltura");
        CHECK_EQ(info.get_string("id"), "217147");
        CHECK_EQ(info.get_string("url"), "kaltura:513551:0_abc123");
        CHECK_EQ(info.get_string("title"), "Football");
        CHECK_EQ(info.get_string("description"), "Bernard decides to play football in order to be better than Lloyd and tries to beat him no matter how, he even cheats.");
        CHECK_EQ(info_num(info, "duration"), 600);
        CHECK_EQ(info_num(info, "season_number"), 2);
        CHECK_EQ(info_num(info, "episode_number"), 1);
        CHECK_EQ(info.get_string("series"), "Bernard");
        CHECK_EQ(arr_str(info, "categories", 0), "Animation");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/tg.jpg");
    }
    // ToonGoggles show playlist.
    {
        auto info = extract_url("http://www.toongoggles.com/shows/227759/om-nom-stories-around-the-world", ctx);
        CHECK_EQ(info.get_string("_type"), "playlist");
        CHECK_EQ(info.get_string("id"), "227759");
        CHECK_EQ(info.get_string("title"), "Om Nom Stories Around The World");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry(info, 0).get_string("id"), "227760");
        CHECK_EQ(entry(info, 0).get_string("title"), "Episode One");
        CHECK_EQ(info_num(entry(info, 0), "duration"), 300);
        CHECK_EQ(entry(info, 1).get_string("id"), "227761");
        CHECK_EQ(info_num(entry(info, 1), "duration"), 390);
    }
    // Democracynow.
    {
        auto info = extract_url("http://www.democracynow.org/shows/2015/7/3", ctx);
        CHECK_EQ(info.get_string("id"), "2015-0703-001");
        CHECK_EQ(info.get_string("title"), "Daily Show for July 03, 2015");
        CHECK_EQ(info.get_string("description"), "Democracy Now! description here");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/dn.jpg");
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/dn2015-0703-001.mp4");
        CHECK(info_is_null(fmt(info, 0), "vcodec"));
        CHECK_EQ(fmt(info, 1).get_string("url"), "https://cdn.example.com/dn2015-0703-001.mp3");
        CHECK_EQ(fmt(info, 1).get_string("vcodec"), "none");
        CHECK_EQ(fmt(info, 2).get_string("url"), "https://cdn.example.com/dn2015-0703-001-hi.mp4");
        const Value* subs = info.find("subtitles");
        CHECK(subs != nullptr);
        const Value* en = subs ? subs->find("en") : nullptr;
        CHECK(en != nullptr && en->is_array() && en->as_array().size() == 1u);
        if (en && en->is_array() && !en->as_array().empty())
            CHECK_EQ(en->as_array()[0].get_string("url"), "https://cdn.example.com/dn.srt");
        const Value* es = subs ? subs->find("es") : nullptr;
        CHECK(es != nullptr && es->is_array() && es->as_array().size() == 1u);
        if (es && es->is_array() && !es->as_array().empty())
            CHECK_EQ(es->as_array()[0].get_string("url"), "https://cdn.example.com/dn-es.srt");
    }
    // Truth.
    {
        auto info = extract_url("https://truthsocial.com/@realDonaldTrump/posts/108779000807761862", ctx);
        CHECK_EQ(info.get_string("id"), "108779000807761862");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/truth.mov");
        CHECK_EQ(info.get_string("title"), "");
        CHECK_EQ(info.get_string("description"), "Truth post text here");
        CHECK_EQ(info_num(info, "timestamp"), 1659835827);
        CHECK_EQ(info.get_string("uploader"), "Donald J. Trump");
        CHECK_EQ(info.get_string("uploader_id"), "realDonaldTrump");
        CHECK_EQ(info.get_string("uploader_url"), "https://truthsocial.com/@realDonaldTrump");
        CHECK_EQ(info_num(info, "repost_count"), 5);
        CHECK_EQ(info_num(info, "like_count"), 10);
        CHECK_EQ(info_num(info, "comment_count"), 3);
    }
    // Telegraaf.
    {
        auto info = extract_url("https://www.telegraaf.nl/video/734366489/historisch-scheepswrak-slaat-na-100-jaar-los", ctx);
        CHECK_EQ(info.get_string("id"), "gaMItuoSeUg2");
        CHECK_EQ(info.get_string("title"), "Historisch scheepswrak slaat na 100 jaar los");
        CHECK_EQ(info.get_string("description"), "Telegraaf description here");
        CHECK_EQ(info_num(info, "duration"), 55);
        CHECK_EQ(info_num(info, "timestamp"), 1572775200);
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/tel.jpg");
        CHECK_EQ(fmt_count(info), 4u);
        const Value* hls = fmt_by_url(info, "tel.m3u8");
        CHECK(hls != nullptr);
        if (hls) {
            CHECK_EQ(hls->get_string("format_id"), "hls");
            CHECK_EQ(hls->get_string("ext"), "mp4");
        }
        const Value* dash = fmt_by_url(info, "tel.mpd");
        CHECK(dash != nullptr);
        if (dash) CHECK_EQ(dash->get_string("format_id"), "dash-v720");
        const Value* prog = fmt_by_url(info, "tel-720.mp4");
        CHECK(prog != nullptr);
        if (prog) {
            CHECK_EQ(prog->get_string("format_id"), "http-720p");
            CHECK_EQ(info_num(*prog, "width"), 1280);
            CHECK_EQ(info_num(*prog, "height"), 720);
        }
    }
    // TVIPlayer (token folded into _real_extract).
    {
        auto info = extract_url("https://tviplayer.iol.pt/programa/jornal-das-8/53c6b3903004dc006243d0cf/video/61c8e8b90cf2c7ea0f0f71a9", ctx);
        CHECK_EQ(info.get_string("id"), "61c8e8b90cf2c7ea0f0f71a9");
        CHECK_EQ(info.get_string("title"), "Jornal das 8 - 26 de dezembro de 2021");
        CHECK_EQ(info.get_string("thumbnail"), "https://img.iol.pt/image/id/61c8ee630cf2cc58e7d98d9f/");
        CHECK_EQ(info_num(info, "duration"), 4167);
        CHECK_EQ(info_num(info, "season_number"), 8);
        CHECK_EQ(info_num(info, "episode_number"), 8);
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/tvi.m3u8?wmsAuthSign=wmsauthtoken123");
    }
    // TVIPlayer, no /programa/ (no JSON-LD, no episodeNum).
    {
        auto info = extract_url("https://tviplayer.iol.pt/video/62c4131c0cf2f9a86eac06bb", ctx);
        CHECK_EQ(info.get_string("id"), "62c4131c0cf2f9a86eac06bb");
        CHECK_EQ(info.get_string("title"), "David e Mickael Carreira respondem");
        CHECK_EQ(info_num(info, "duration"), 148);
        CHECK(info_is_null(info, "season_number"));
        CHECK(info_is_null(info, "episode_number"));
    }
    // TVIPlayer episodio.
    {
        auto info = extract_url("https://tviplayer.iol.pt/programa/para-sempre/61716c360cf2365a5ed894c4/episodio/t1e187", ctx);
        CHECK_EQ(info.get_string("id"), "t1e187");
        CHECK_EQ(info.get_string("title"), "Quem denunciou Pedro?");
        CHECK_EQ(info_num(info, "duration"), 1250);
        CHECK_EQ(info_num(info, "season_number"), 1);
        CHECK_EQ(info_num(info, "episode_number"), 187);
    }
    // DLiveVOD.
    {
        auto info = extract_url("https://dlive.tv/p/pdp+3mTzOl4WR", ctx);
        CHECK_EQ(info.get_string("id"), "3mTzOl4WR");
        CHECK_EQ(info.get_string("title"), "Minecraft with james charles epic");
        CHECK_EQ(info.get_string("uploader_id"), "pdp");
        CHECK_EQ(info.get_string("description"), "DLive VOD description");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/dlive.jpg");
        CHECK_EQ(info_num(info, "timestamp"), 1562011015);
        CHECK_EQ(info_num(info, "view_count"), 42);
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/dlive.m3u8");
    }
    // DLiveStream.
    {
        auto info = extract_url("https://dlive.tv/pdp", ctx);
        CHECK_EQ(info.get_string("id"), "pdp");
        CHECK_EQ(info.get_string("title"), "Live stream title");
        CHECK_EQ(info.get_string("uploader"), "pdp");
        CHECK_EQ(info.get_string("uploader_id"), "pdp");
        CHECK(info.find("is_live") != nullptr && info.find("is_live")->is_bool() && info.find("is_live")->as_bool());
        CHECK_EQ(info_num(info, "timestamp"), 1562011015);
        CHECK_EQ(info_num(info, "view_count"), 7);
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://live.prd.dlive.tv/hls/live/pdp.m3u8");
    }
    // Jove.
    {
        auto info = extract_url("http://www.jove.com/video/2744/electrode-positioning-montage-transcranial-direct-current", ctx);
        CHECK_EQ(info.get_string("id"), "2744");
        CHECK_EQ(info.get_string("title"), "Electrode Positioning and Montage in Transcranial Direct Current Stimulation");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/jove.mp4");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/jove.png");
        CHECK_EQ(info.get_string("description"), "Jove description here");
        CHECK_EQ(info.get_string("upload_date"), "20110523");
        CHECK_EQ(info_num(info, "comment_count"), 42);
    }
    // ScreenRec (vars -> clip_id).
    {
        auto info = extract_url("https://screenrec.com/share/lkmH0Zu5gM", ctx);
        CHECK_EQ(info.get_string("id"), "lkmH0Zu5gM");
        CHECK_EQ(info.get_string("title"), "Settings Panel Overview Tour");
        CHECK_EQ(info.get_string("description"), "ScreenRec long description");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/sr.jpg");
        CHECK_EQ(info.get_string("upload_date"), "20261119");
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/sr.m3u8");
    }
    // ScreenRec (params -> live_id fallback, short description).
    {
        auto info = extract_url("https://screenrec.com/share/deMq9rFaZz", ctx);
        CHECK_EQ(info.get_string("id"), "deMq9rFaZz");
        CHECK_EQ(info.get_string("title"), "Quick Tour of Analytics Panel");
        CHECK_EQ(info.get_string("description"), "ScreenRec short description");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/sr2.jpg");
        CHECK_EQ(info.get_string("upload_date"), "20261117");
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/sr2.m3u8");
    }
    // NoodleMagazine.
    {
        auto info = extract_url("https://adult.noodlemagazine.com/watch/-67421364_456239604", ctx);
        CHECK_EQ(info.get_string("id"), "-67421364_456239604");
        CHECK_EQ(info.get_string("title"), "Aria alexander manojob");
        CHECK_EQ(info.get_string("description"), "Aria alexander manojob");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/noodle.jpg");
        CHECK_EQ(info_num(info, "duration"), 903);
        CHECK_EQ(info_num(info, "view_count"), 12345);
        CHECK_EQ(info_num(info, "like_count"), 42);
        CHECK_EQ(info.get_string("upload_date"), "20190218");
        CHECK_EQ(info_num(info, "age_limit"), 18);
        CHECK_EQ(arr_str(info, "tags", 0), "aria");
        CHECK_EQ(arr_str(info, "tags", 1), "alexander");
        CHECK_EQ(arr_str(info, "tags", 2), "manojob");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "720");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://adult.noodlemagazine.com/videos/noodle-720.mp4");
        CHECK_EQ(info_num(fmt(info, 0), "height"), 720);
        CHECK_EQ(fmt(info, 0).get_string("ext"), "mp4");
        const Value* hls = fmt_by_url(info, "noodle.m3u8");
        CHECK(hls != nullptr);
        if (hls) {
            CHECK_EQ(hls->get_string("format_id"), "hls");
            CHECK_EQ(hls->get_string("url"), "https://adult.noodlemagazine.com/videos/noodle.m3u8");
        }
    }
    // YouJizz.
    {
        auto info = extract_url("http://www.youjizz.com/videos/zeichentrick-1-2189178.html", ctx);
        CHECK_EQ(info.get_string("id"), "2189178");
        CHECK_EQ(info.get_string("title"), "Zeichentrick 1");
        CHECK_EQ(info_num(info, "age_limit"), 18);
        CHECK_EQ(info_num(info, "duration"), 2874);
        CHECK_EQ(info.get_string("uploader"), "uploadername");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "720p");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/yj-720.mp4");
        CHECK_EQ(info_num(fmt(info, 0), "height"), 720);
        const Value* hls = fmt_by_url(info, "yj.m3u8");
        CHECK(hls != nullptr);
        if (hls) CHECK_EQ(hls->get_string("format_id"), "hls");
    }
    // NovaPlay.
    {
        auto info = extract_url("https://play.nova.bg/video/ochakvaite/season-0/ochakvaite-2022-07-22-sybudi-se-sat/606627", ctx);
        CHECK_EQ(info.get_string("id"), "606627");
        CHECK_EQ(info.get_string("title"), "Събуди се - събота по NOVA (23.07.2022)");
        CHECK_EQ(info.get_string("alt_title"), "ochakvaite/season-0/ochakvaite-2022-07-22-sybudi-se-sat");
        CHECK_EQ(info_num(info, "duration"), 29);
        CHECK_EQ(info_num(info, "timestamp"), 1658491547);
        CHECK_EQ(info.get_string("thumbnail"), "https://nbg-img.fite.tv/img/606627_460x260.jpg");
        CHECK_EQ(info.get_string("description"), "29 сек");
        CHECK_EQ(info_num(info, "view_count"), 123);
        CHECK_EQ(fmt_count(info), 1u);
        const Value* hls = fmt_by_url(info, "nova.m3u8");
        CHECK(hls != nullptr);
        if (hls) CHECK_EQ(hls->get_string("format_id"), "hls");
    }
    // TwentyMinuten (_WORKING=False).
    {
        auto info = extract_url("http://www.20min.ch/videotv/?vid=469148&cid=2", ctx);
        CHECK_EQ(info.get_string("id"), "469148");
        CHECK_EQ(info.get_string("title"), "85 000 Franken für 15 perfekte Minuten");
        CHECK_EQ(info.get_string("description"), "20min description here");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/20min.jpg");
        CHECK_EQ(info_num(info, "like_count"), 10);
        CHECK_EQ(info_num(info, "dislike_count"), 2);
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "sd");
        CHECK_EQ(fmt(info, 0).get_string("url"), "http://podcast.20min-tv.ch/podcast/20min/469148.mp4");
        CHECK_EQ(info_num(fmt(info, 0), "quality"), 0);
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "hd");
        CHECK_EQ(fmt(info, 1).get_string("url"), "http://podcast.20min-tv.ch/podcast/20min/469148h.mp4");
        CHECK_EQ(info_num(fmt(info, 1), "quality"), 1);
    }
    // FiveTV.
    {
        auto info = extract_url("http://5-tv.ru/news/96814/", ctx);
        CHECK_EQ(info.get_string("id"), "96814");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/five.mp4");
        CHECK_EQ(info.get_string("title"), "Россияне выбрали имя для общенациональной платежной системы");
        CHECK_EQ(info.get_string("description"), "FiveTV description here");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/five.jpg");
        CHECK_EQ(info_num(info, "duration"), 180);
    }
    // RottenTomatoes single video.
    {
        auto info = extract_url("http://www.rottentomatoes.com/m/toy_story_3/trailers/VycaVoBKhGuk", ctx);
        CHECK_EQ(info.get_string("id"), "VycaVoBKhGuk");
        CHECK_EQ(info.get_string("title"), "Toy Story 3: Trailer 2");
        CHECK_EQ(info.get_string("description"), "Trailer description");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/rt.jpg");
        CHECK_NEAR(info_num(info, "duration"), 149.941, 0.001);
        CHECK_EQ(fmt_count(info), 1u);
        const Value* hls = fmt_by_url(info, "rt.m3u8");
        CHECK(hls != nullptr);
        if (hls) CHECK_EQ(hls->get_string("format_id"), "hls");
    }
    // RottenTomatoes playlist.
    {
        auto info = extract_url("http://www.rottentomatoes.com/m/toy_story_3", ctx);
        CHECK_EQ(info.get_string("_type"), "playlist");
        CHECK_EQ(info.get_string("id"), "toy_story_3");
        CHECK_EQ(info.get_string("title"), "Toy Story 3");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry(info, 0).get_string("id"), "VycaVoBKhGuk");
        CHECK_EQ(entry(info, 0).get_string("title"), "Toy Story 3: Trailer 2");
        CHECK_NEAR(info_num(entry(info, 0), "duration"), 149.941, 0.001);
        CHECK_EQ(entry(info, 1).get_string("id"), "other1");
        CHECK_NEAR(info_num(entry(info, 1), "duration"), 100.5, 0.001);
    }
    // OfTV: url_transparent redirect to the Zype embed URL (Python's
    // ZypeIE.extract_from_webpage yields the same redirect).
    {
        auto info = extract_url("https://of.tv/video/627d7d95b353db0001dadd1a", ctx);
        CHECK_EQ(info.get_string("_type"), "url_transparent");
        CHECK_EQ(info.get_string("ie_key"), "Zype");
        CHECK_EQ(info.get_string("url"), "https://player.zype.com/embed/627d7d95b353db0001dadd1a.js?api_key=TESTKEY123");
        CHECK_EQ(info.get_string("creator"), "This is Fire");
    }
    // OfTVPlaylist.
    {
        auto info = extract_url("https://of.tv/creators/this-is-fire/", ctx);
        CHECK_EQ(info.get_string("_type"), "playlist");
        CHECK_EQ(info.get_string("id"), "this-is-fire");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry(info, 0).get_string("url"), "https://of.tv/video/aaa111");
        CHECK_EQ(entry(info, 1).get_string("url"), "https://of.tv/video/bbb222");
    }
    // Varzesh3 (_WORKING=False).
    {
        auto info = extract_url("http://video.varzesh3.com/video/112785/%D8%AF%D9%84%D9%87-%D8%B9%D9%84%DB%8C%D8%9B-%D8%B3%D8%AA%D8%A7%D8%B1%D9%87-%D9%86%D9%88%D8%B8%D9%87%D9%88%D8%B1-%D9%84%DB%8C%DA%AF-%D8%A8%D8%B1%D8%AA%D8%B1-%D8%AC%D8%B2%DB%8C%D8%B1%D9%87", ctx);
        CHECK_EQ(info.get_string("id"), "112785");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/varz.mp4");
        CHECK_EQ(info.get_string("title"), "دله علی؛ ستاره نوظهور لیگ برتر جزیره");
        CHECK_EQ(info.get_string("description"), "فوتبال 120");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/varz.jpg");
    }
    // Netzkino.
    {
        auto info = extract_url("https://www.netzkino.de/details/snow-beast", ctx);
        CHECK_EQ(info.get_string("id"), "snow-beast");
        CHECK_EQ(info.get_string("title"), "Snow Beast");
        CHECK_EQ(info.get_string("alt_title"), "Snow Beast");
        CHECK_EQ(info_num(info, "age_limit"), 12);
        CHECK_EQ(info.get_string("description"), "Netzkino description here");
        CHECK_EQ(info_num(info, "duration"), 5400);
        CHECK_EQ(info.get_string("location"), "US");
        CHECK_EQ(info_num(info, "release_year"), 2011);
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/netz.jpg");
        CHECK_EQ(info.get_string("url"), "https://pmd.netzkino-seite.netzkino.de/snow-beast/master.m3u8");
        const Value* cast = info.find("cast");
        CHECK(cast != nullptr && cast->is_array() && cast->as_array().size() == 3u);
        const Value* cats = info.find("categories");
        CHECK(cats != nullptr && cats->is_array() && cats->as_array().size() == 7u);
        const Value* creators = info.find("creators");
        CHECK(creators != nullptr && creators->is_array() && creators->as_array().size() == 2u);
        if (creators && creators->is_array() && creators->as_array().size() == 2u) {
            CHECK_EQ(creators->as_array()[0].as_string(), "Director One");
            CHECK_EQ(creators->as_array()[1].as_string(), "Writer One");
        }
    }
    return test_finish("extractors_group9");
}
