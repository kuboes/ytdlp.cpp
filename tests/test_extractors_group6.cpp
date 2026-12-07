// Tests for src/extractors_group6.cpp (31 site extractors).
// The fetcher serves canned pages, so no real site is contacted.
// Fixtures are minimal pages containing exactly what each Python
// _real_extract reads (see yt-dlp-src/yt_dlp/extractor/*.py); expected
// values are from cpp/scripts/oracle_group6.py.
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
static const char* kF4m = R"F4M(<?xml version="1.0" encoding="UTF-8"?>
<manifest xmlns="http://ns.adobe.com/f4m/1.0">
  <baseURL>https://cdn.example.com/vod/</baseURL>
  <mimeType>video/mp4</mimeType>
  <media bitrate="800" width="640" height="360" url="low.mp4"/>
  <media bitrate="2500" width="1280" height="720" url="https://other.example.com/high.mp4"/>
</manifest>)F4M";
static const std::map<std::string, std::string> kPages = {
    {"https://player.daystar.tv/0MTO2ITM",
     R"PAGE(<html><head>
<meta property="og:title" content="The Dark World of COVID Pt. 1 | Aaron Siri"/>
<meta property="og:description" content="Daystar description here"/>
</head><body>
<iframe src="https://www.lightcast.com/embed/player.php?id=daystar1"></iframe>
</body></html>)PAGE"},
    {"https://www.lightcast.com/embed/config2.php?id=daystar1",
     R"PAGE(<html><body><script>
var player = {image: "https://cdn.example.com/daystar.jpg", sources: [{"file": "daystar-video.m3u8", "type": "m3u8"}, {"file": "daystar-video.mp4", "type": "mp4"}]};
</script></body></html>)PAGE"},
    {"https://www.newsy.com/stories/nft-trend-leads-to-fraudulent-art-auctions/",
     R"PAGE(<html><head>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "NFT Art Auctions Have A Piracy Problem", "description": "LD description of the NFT story", "thumbnailUrl": "https://cdn.newsy.com/images/videos/x/1620927824_xyrrP4.jpg", "uploadDate": "2021-05-18T12:00:00Z", "duration": "PT339630S"}</script>
</head><body>
<div data-video-player="{&quot;id&quot;: &quot;609d65125b086c24fb529312&quot;, &quot;stream&quot;: &quot;https://cdn.example.com/newsy.m3u8&quot;, &quot;headline&quot;: &quot;NFT Headline&quot;, &quot;duration&quot;: 339630, &quot;image&quot;: &quot;https://cdn.newsy.com/images/videos/x/1620927824_xyrrP4.jpg&quot;}"></div>
</body></html>)PAGE"},
    {"http://www.slideshare.net/Dataversity/keynote-presentation-managing-scale-and-complexity",
     R"PAGE(<html><head><title>Keynote Presentation: Managing Scale and Complexity</title></head><body>
<p id="slideshow-description-paragraph">This was a keynote presentation at the NoSQL Now! 2013 Conference.</p>
<script>$.extend({}, slideshare_object, {"slideshow": {"id": 25665706, "title": "Managing Scale and Complexity", "type": "video", "pin_image_url": "https://cdn.example.com/ss.jpg"}, "doc": "keynote-presentation-managing-scale-and-complexity", "jsplayer": {"video_bucket": "https://cdn.example.com/bucket/", "video_extension": "mp4"}});</script>
</body></html>)PAGE"},
    {"http://www.spiegel.de/video/vulkan-tungurahua-in-ecuador-ist-wieder-aktiv-video-1259285.html",
     R"PAGE(<html><head>
<meta property="og:title" content="Vulkan Tungurahua in Ecuador ist wieder aktiv - DER SPIEGEL"/>
</head><body><script>var cfg = {"mediaId": "II0BUyxY", "other": 1};</script></body></html>)PAGE"},
    {"http://tv.dfb.de/server/hd_video.php?play=11633",
     R"PAGE(<?xml version="1.0"?>
<root><video><url>https://stream.example.com/dfb/access</url><title>U 19-EM: Stimmen zum Spiel gegen Russland</title><time_date>14.07.2015</time_date></video></root>)PAGE"},
    {"https://stream.example.com/dfb/access",
     R"PAGE(<?xml version="1.0"?>
<root><token url="https://cdn.example.com/dfb.m3u8" auth="dfbtoken1"/></root>)PAGE"},
    {"https://stream.example.com/dfb/access&area=&format=iphone",
     R"PAGE(<?xml version="1.0"?>
<root><token url="https://cdn.example.com/dfb.f4m" auth="dfbtoken2"/></root>)PAGE"},
    {"https://www.peer.tv/de/841",
     R"PAGE(<html><head>
<meta property="og:description" content="PeerTV description here"/>
<meta property="og:image" content="https://cdn.example.com/peer.jpg"/>
</head><body><h1>Die Brunnenburg</h1>
<script src="https://player.peer.tv/js/abc123XYZ/"></script>
</body></html>)PAGE"},
    {"https://player.peer.tv/js/abc123XYZ/",
     R"PAGE(var cfg = {'session_id': 'sess9876'};)PAGE"},
    {"https://player.peer.tv/jsc/abc123XYZ/sess9876?jsr=aHR0cHM6Ly93d3cucGVlci50di9kZS84NDE=&cs=UTF-8&mq=2&ua=0&webm=p&mp4=p&hls=1",
     R"PAGE(var player = {'playlist_url': "https://cdn.example.com/peer.m3u8"};)PAGE"},
    {"https://www.crtvg.es/tvg/a-carta/os-caimans-do-tea-5839623",
     R"PAGE(<html><head>
<meta property="og:title" content="Os caimáns do Tea | CRTVG"/>
<meta name="description" content="CRTVG description here"/>
<meta property="og:image" content="https://cdn.example.com/crtvg.jpg"/>
</head><body><script>var url = "https://cdn.example.com/crtvg/5839623";</script></body></html>)PAGE"},
    {"https://www.universal-music.de/sido/videos/jedes-wort-ist-gold-wert-457803",
     R"PAGE(<html><head>
<meta name="umg-artist-screenname" content="Sido"/>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "Jedes Wort ist Gold wert", "description": "LD desc duplicates title", "thumbnailUrl": "https://images.universal-music.de/img/assets/umg.jpg", "uploadDate": "2017-12-18T10:00:00Z", "duration": "PT3M30S"}</script>
</head><body><div class="_3Y0Lj">UMG description text here</div></body></html>)PAGE"},
    {"https://www.theepochtimes.com/they-can-do-audio-video-physical-surveillance-on-you-24h-365d-a-year-rex-lee-on-intrusive-apps_4661688.html",
     R"PAGE(<html><head><title>Epoch Test Title - The Epoch Times</title></head><body>
<div id="videobox" data-id="a3dd732c-4750-4bc8-8156-69180668bda1"></div>
</body></html>)PAGE"},
    {"https://www.angel.com/watch/tuttle-twins/episode/2f3d0382-ea82-4cdc-958e-84fbadadc710/season-1/episode-1/when-laws-give-you-lemons",
     R"PAGE(<html><head>
<meta property="og:title" content="Tuttle Twins Season 1, Episode 1: When Laws Give You Lemons"/>
<meta property="og:description" content="Angel description here"/>
<meta property="og:image" content="https://images.angelstudios.com/image/upload/w_800,h_450/angel-app/tuttle.jpg"/>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "LD Angel Title", "description": "LD Angel desc", "thumbnailUrl": "https://images.angelstudios.com/image/upload/angel-app/tuttle-ld.jpg", "uploadDate": "2024-01-15T10:00:00Z", "duration": "PT22M39S", "contentUrl": "https://cdn.example.com/angel.m3u8"}</script>
</head><body></body></html>)PAGE"},
    {"https://www.kicker.de/pogba-dembel-co-die-top-11-der-abloesefreien-spieler-905049/video",
     R"PAGE(<html><head><title>Kicker Test Title</title></head><body>
<div data-dmprivateid="km04mrK0DrRAVxy2GcA"></div>
</body></html>)PAGE"},
    {"http://www.inc.com/tip-sheet/bill-gates-says-these-5-books-will-make-you-smarter.html",
     R"PAGE(<html><head><title>Inc Test Title</title></head><body>
<script>var _bizo_data_partner_id = "1034971";</script>
<div id="kaltura_player_1_wqig47aq"></div>
</body></html>)PAGE"},
    {"http://www.tvanouvelles.ca/2016/11/17/des-policiers-qui-ont-la-meche-un-peu-courte",
     R"PAGE(<html><head>
<meta property="og:title" content="Des policiers qui ont la mèche un peu courte?"/>
<meta property="og:description" content="TVA article description here"/>
</head><body>
<div data-video-id="5117035533001"></div>
<div data-video-id='5117035533002'></div>
</body></html>)PAGE"},
    {"https://hytale.com/media",
     R"PAGE(<html><head></head><body><script>
window.__INITIAL_COMPONENTS_STATE__ = [{"media": {"clips": [{"src": "ed51a2609d21bad6e14145c37c334999", "caption": "Avatar Personalization"}, {"src": "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "caption": "Second Clip"}]}}];
</script></body></html>)PAGE"},
    {"https://hytale.com/news/2021/07/summer-2021-development-update",
     R"PAGE(<html><head>
<meta property="og:title" content="Summer 2021 Development Update"/>
</head><body>
<stream class="ql-video cf-stream" src="ed51a2609d21bad6e14145c37c334999"></stream>
<stream class="ql-video cf-stream" src="aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"></stream>
</body></html>)PAGE"},
    {"https://clipchamp.com/watch/gRXZ4ZhdDaU",
     R"PAGE(<html><head><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"video": {"storage_location": "cf_stream", "download_url": "cfs1234abcd", "creator": {"first_name": "Alexander", "last_name": "Schwartz"}, "project": {"project_name": "Untitled video"}, "created_at": "2023-04-06T10:00:00Z", "thumbnail_url": "https://cdn.example.com/cc.jpg"}}}}</script></head><body></body></html>)PAGE"},
    {"https://iframe.cloudflarestream.com/cfs1234abcd",
     R"PAGE(<html><body><div customer-domain-prefix="customer-abc123"></div></body></html>)PAGE"},
    {"https://www.iltalehti.fi/ulkomaat/a/9fbd067f-94e4-46cd-8748-9d958eb4dae2",
     R"PAGE(<html><head></head><body><script>
window.App = {"state": {"articles": {"a1": {"items": {"canonical_title": "Iltalehti Test Title", "main_media": {"properties": {"provider": "jwplayer", "id": "gYjjaf1L"}}}}, "a2": {"items": {"canonical_title": "Second Item", "body": [{"properties": {"provider": "jwplayer", "id": "18R6zkLi"}}]}}}}};
</script></body></html>)PAGE"},
    {"https://onefootball.com/en/video/highlights-fc-zuerich-3-3-fc-basel-34012334",
     R"PAGE(<html><head>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "Highlights: FC Zürich 3-3 FC Basel", "description": "OneFootball LD desc", "thumbnailUrl": "https://cdn.jwplayer.com/v2/media/Y2VtcWAT/poster.jpg?width=720", "uploadDate": "2021-11-02T10:00:00Z", "duration": "PT6M15S", "url": "https://onefootball.com/en/video/highlights-fc-zuerich-3-3-fc-basel-34012334"}</script>
</head><body><script>var m3u8 = "https://cdn.jwplayer.com/manifests/Y2VtcWAT.m3u8";</script></body></html>)PAGE"},
    {"https://www.blogger.com/video.g?token=<redacted>",
     R"PAGE(<html><head></head><body><script>
var VIDEO_CONFIG = {"iframe_id": "BLOGGER-video-3c740e3a49197e16-796", "thumbnail": "https://i9.ytimg.com/vi_blogger/abc/hqdefault.jpg?a=1\u0026b=2", "streams": [{"play_url": "https://cdn.example.com/blogger.mp4?mime=video%2Fmp4&dur=76.068&format_id=18", "format_id": 18}, {"play_url": "https://cdn.example.com/blogger-hd.mp4?mime=video%2Fmp4&dur=76.068&format_id=22", "format_id": 22}]}
</script></body></html>)PAGE"},
    {"https://tv.telezueri.ch/sonntalk/bundesrats-vakanzen-eu-rahmenabkommen-133214569",
     R"PAGE(<html><head></head><body><script>
window.__APOLLO_STATE__ = {"KalturaData:1": {"__typename": "KalturaData", "kalturaId": "1_anruz3wy"}, "ROOT_QUERY": {"video": {"__ref": "KalturaData:1"}}};
</script></body></html>)PAGE"},
    {"http://utv.unistra.fr/video.php?id_video=154",
     R"PAGE(<html><head><title>UTV - M!ss Yella</title>
<meta name="Description" content="Unistra description here"/>
</head><body><script>
var player = {file: "/videos/154-SD.mp4", image: "https://cdn.example.com/unistra.jpg"};
var player2 = {file: "/videos/154-HD.mp4"};
</script></body></html>)PAGE"},
    {"https://video.golem.de/xml/14095.xml",
     R"PAGE(<?xml version="1.0"?>
<video><title>iPhone 6 und 6 Plus - Test</title><playtime>300.44</playtime>
<high height="720" width="1280"><url>/videos/14095-high.mp4</url><filename>iphone6-high.mp4</filename><filesize>65309548</filesize></high>
<low height="360" width="640"><url>/videos/14095-low.mp4</url><filename>iphone6-low.mp4</filename><filesize>12345678</filesize></low>
<teaser width="640" height="360"><url>/teaser/14095.jpg</url></teaser>
</video>)PAGE"},
    {"http://www.bostonglobe.com/metro/2017/02/11/tree-finally-succumbs-disease-leaving-hole-neighborhood/h1b4lviqzMTIn9sVy8F3gP/story.html",
     R"PAGE(<html><head>
<meta property="og:title" content="A tree finally succumbs to disease, leaving a hole in a neighborhood"/>
</head><body>
<video data-brightcove-video-id="5320421710001" data-account="245991542" data-player="SJWAiyYWg" data-embed="default" class="video-js"></video>
</body></html>)PAGE"},
    {"http://cjsw.com/program/freshly-squeezed/episode/20170620",
     R"PAGE(<html><head></head><body>
<h1 class="episode-header__title">Freshly Squeezed – Episode June 20, 2017</h1>
<button data-audio-src="https://cdn.example.com/audio/91d9f016-a2e7-46c5-8dcb-7cbcd7437c41.mp3" data-showname="Freshly Squeezed"></button>
<p>CJSW description here</p>
</body></html>)PAGE"},
    {"https://lecture2go.uni-hamburg.de/veranstaltungen/-/v/17473",
     R"PAGE(<html><head></head><body>
<em class="title">2 - Endliche Automaten und reguläre Sprachen</em>
<div id="description">Frank Heitmann</div>
<em>Duration:</em> <em>01:27:00</em>
<em>Views:</em> <em>1234</em>
<script>
var playerUri1 = "https://cdn.example.com/l2g.m3u8";
var playerUri2 = "https://cdn.example.com/l2g.f4m";
var playerUri3 = "https://cdn.example.com/l2g.mp4";
</script></body></html>)PAGE"},
    {"https://www.rds.ca/videos/Hockey/NationalHockeyLeague/teams/9/forum-du-5-a-7-jesperi-kotkaniemi-de-retour-de-finlande-3.1377606",
     R"PAGE(<html><head>
<meta property="og:title" content="Forum du 5 à 7 : Kotkaniemi de retour de Finlande"/>
<meta property="og:description" content="RDS description here"/>
<meta property="og:image" content="https://cdn.example.com/rds.jpg"/>
</head><body>
<span itemprop="uploadDate" content="2020-11-23T10:00:00Z"></span>
<span itemprop="duration" content="PT12M53S"></span>
<script>var itemToPush = {"id": 2083309, "title": "Forum du 5 à 7 : Kotkaniemi de retour de Finlande", "urlImageBig": "https://cdn.example.com/rds-big.jpg"};</script>
</body></html>)PAGE"},
    {"https://www.yfanefa.com/record/2717",
     R"PAGE(<html><head>
<meta property="og:title" content="THE HALLAMSHIRE RIFLES LEAVING SHEFFIELD, 1914"/>
</head><body><script>
iwPlayer.options["player1"] = {"url": "https://cdn.example.com/yfa.m3u8", "preview": "https://media.yfanefa.com/storage/v1/file/yfa.jpg", "duration": 5239};
</script></body></html>)PAGE"},
    {"http://www.canalc2.tv/video/12163",
     R"PAGE(<html><head></head><body>
<div class="col_description"><h3>Terrasses du Numérique</h3></div>
<span id="video_duree">02:02</span>
<script>var p = {file = 'https://cdn.example.com/canalc2.mp4'};</script>
</body></html>)PAGE"},
    {"https://www.kickstarter.com/projects/1404461844/intersection-the-story-of-josh-grant/description",
     R"PAGE(<html><head><title>Intersection: The Story of Josh Grant &mdash; Kickstarter</title>
<meta property="og:description" content="Kickstarter description here"/>
<meta property="og:image" content="https://cdn.example.com/ks.jpg"/>
</head><body><div data-video-url="https://cdn.example.com/ks.mp4"></div></body></html>)PAGE"},
    {"https://www.kickstarter.com/projects/597507018/pebble-e-paper-watch-for-iphone-and-android/posts/659178",
     R"PAGE(<html><head><title>Pebble iOS Notifications &mdash; Kickstarter</title></head><body><p>No native video here</p></body></html>)PAGE"},
    {"http://embed.crooksandliars.com/embed/8RUoRhRi",
     R"PAGE(<html><head></head><body><script>
var manifest = {"title": "Fox & Friends Says Protecting Atheists From Discrimination Is Anti-Christian!", "description": "Crooks description here", "poster": "//crooksandliars.com/files/crooks.jpg", "created": 1428207000, "author": "Heather", "duration": 236, "flavors": [{"url": "https://cdn.example.com/crooks-low.mp4", "type": "mp4_low", "mime": "video/mp4"}, {"url": "https://cdn.example.com/crooks-high.mp4", "type": "mp4_high", "mime": "video/mp4"}, {"url": "https://cdn.example.com/crooks-low.webm", "type": "webm_low", "mime": "video/webm"}]};
</script></body></html>)PAGE"},
    {"http://www.presstv.ir/Detail/2016/04/09/459911/Australian-sewerage-treatment-facility-/",
     R"PAGE(<html><head>
<meta name="title" content="PressTV-Organic mattresses used to clean waste water"/>
<meta property="og:image" content="https://cdn.example.com/presstv.jpg"/>
<meta property="og:description" content="PressTV description here"/>
</head><body><form><input type="hidden" name="inpPlayback" value="/videos/459911_low.mp4"/></form></body></html>)PAGE"},
};

static ExtractContext ctx_for(const Value& params = Value::object({})) {
    WebpageFetcher fetch = [](const FetchRequest& req) -> std::optional<FetchResult> {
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
        if (url.find("hls.universal-music.de/get") != std::string::npos)
            return FetchResult{kM3u8Media, url};
        if (url.find(".m3u8") != std::string::npos)
            return FetchResult{kM3u8Media, url};
        if (url.find(".mpd") != std::string::npos) return FetchResult{kMpd, url};
        if (url.find(".f4m") != std::string::npos) return FetchResult{kF4m, url};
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

static size_t arr_count(const Value& info, const char* key) {
    const Value* v = info.find(key);
    return (v && v->is_array()) ? v->as_array().size() : 0;
}

static std::string arr_str(const Value& info, const char* key, size_t i) {
    const Value* v = info.find(key);
    if (!v || !v->is_array() || v->as_array().size() <= i) return "";
    const Value& e = v->as_array()[i];
    return e.is_string() ? e.as_string() : "";
}

static std::string thumb_url(const Value& info) {
    const Value* v = info.find("thumbnails");
    if (!v || !v->is_array() || v->as_array().empty()) return "";
    const Value* u = v->as_array()[0].find("url");
    return u && u->is_string() ? u->as_string() : "";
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

int main() {
    auto ctx = ctx_for();

    // ---- URL matching: every group6 extractor matches its own URL ----
    {
        const std::vector<std::pair<std::string, std::string>> cases = {
            {"https://player.daystar.tv/0MTO2ITM", "DaystarClip"},
            {"https://www.newsy.com/stories/nft-trend-leads-to-fraudulent-art-auctions/", "Newsy"},
            {"http://www.slideshare.net/Dataversity/keynote-presentation-managing-scale-and-complexity", "Slideshare"},
            {"http://www.spiegel.de/video/vulkan-tungurahua-in-ecuador-ist-wieder-aktiv-video-1259285.html", "Spiegel"},
            {"http://tv.dfb.de/video/u-19-em-stimmen-zum-spiel-gegen-russland/11633/", "DFB"},
            {"https://www.peer.tv/de/841", "PeerTV"},
            {"https://www.crtvg.es/tvg/a-carta/os-caimans-do-tea-5839623", "Crtvg"},
            {"https://www.universal-music.de/sido/videos/jedes-wort-ist-gold-wert-457803", "UMGDe"},
            {"https://www.theepochtimes.com/they-can-do-audio-video-physical-surveillance-on-you-24h-365d-a-year-rex-lee-on-intrusive-apps_4661688.html", "Epoch"},
            {"https://www.angel.com/watch/tuttle-twins/episode/2f3d0382-ea82-4cdc-958e-84fbadadc710/season-1/episode-1/when-laws-give-you-lemons", "Angel"},
            {"https://www.kicker.de/pogba-dembel-co-die-top-11-der-abloesefreien-spieler-905049/video", "Kicker"},
            {"http://www.inc.com/tip-sheet/bill-gates-says-these-5-books-will-make-you-smarter.html", "Inc"},
            {"http://www.tvanouvelles.ca/videos/5117035533001", "TVANouvelles"},
            {"http://www.tvanouvelles.ca/2016/11/17/des-policiers-qui-ont-la-meche-un-peu-courte", "TVANouvellesArticle"},
            {"https://hytale.com/news/2021/07/summer-2021-development-update", "Hytale"},
            {"https://clipchamp.com/watch/gRXZ4ZhdDaU", "Clipchamp"},
            {"https://www.iltalehti.fi/ulkomaat/a/9fbd067f-94e4-46cd-8748-9d958eb4dae2", "Iltalehti"},
            {"https://onefootball.com/en/video/highlights-fc-zuerich-3-3-fc-basel-34012334", "OneFootball"},
            {"https://www.blogger.com/video.g?token=<redacted>", "Blogger"},
            {"https://tv.telezueri.ch/sonntalk/bundesrats-vakanzen-eu-rahmenabkommen-133214569", "AZMedien"},
            {"https://www.telebaern.tv/telebaern-news/montag-1-oktober-2018-ganze-sendung-133531189#video=0_7xjo9lf1", "AZMedien"},
            {"http://utv.unistra.fr/video.php?id_video=154", "Unistra"},
            {"http://video.golem.de/handy/14095/iphone-6-und-6-plus-test.html", "Golem"},
            {"http://www.bostonglobe.com/metro/2017/02/11/tree-finally-succumbs-disease-leaving-hole-neighborhood/h1b4lviqzMTIn9sVy8F3gP/story.html", "BostonGlobe"},
            {"http://cjsw.com/program/freshly-squeezed/episode/20170620", "CJSW"},
            {"https://lecture2go.uni-hamburg.de/veranstaltungen/-/v/17473", "Lecture2Go"},
            {"https://www.rds.ca/videos/Hockey/NationalHockeyLeague/teams/9/forum-du-5-a-7-jesperi-kotkaniemi-de-retour-de-finlande-3.1377606", "RDS"},
            {"https://www.yfanefa.com/record/2717", "Yfanefa"},
            {"http://www.canalc2.tv/video/12163", "Canalc2"},
            {"https://www.kickstarter.com/projects/1404461844/intersection-the-story-of-josh-grant/description", "KickStarter"},
            {"https://embed.crooksandliars.com/embed/8RUoRhRi", "CrooksAndLiars"},
            {"http://www.presstv.ir/Detail/2016/04/09/459911/Australian-sewerage-treatment-facility-/", "PressTV"},
        };
        for (const auto& [u, key] : cases) {
            InfoExtractor* ie = find_extractor(u);
            CHECK(ie != nullptr);
            if (ie) CHECK_EQ(ie->ie_key(), key);
        }
        // _WORKING=False extractors still register.
        CHECK(find_extractor("https://lecture2go.uni-hamburg.de/veranstaltungen/-/v/17473") != nullptr);
        CHECK(!find_extractor("https://lecture2go.uni-hamburg.de/veranstaltungen/-/v/17473")->working());
        CHECK(!find_extractor("https://www.rds.ca/videos/Hockey/NationalHockeyLeague/teams/9/forum-du-5-a-7-jesperi-kotkaniemi-de-retour-de-finlande-3.1377606")->working());
    }

    // ---- DaystarClip ----
    {
        Value info = extract_url("https://player.daystar.tv/0MTO2ITM", ctx);
        CHECK_EQ(info.get_string("id"), "0MTO2ITM");
        CHECK_EQ(info.get_string("title"), "The Dark World of COVID Pt. 1 | Aaron Siri");
        CHECK_EQ(info.get_string("description"), "Daystar description here");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/daystar.jpg");
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://www.lightcast.com/embed/daystar-video.m3u8");
        CHECK_EQ(fmt(info, 0).get_string("ext"), "mp4");
    }

    // ---- Newsy ----
    {
        Value info = extract_url("https://www.newsy.com/stories/nft-trend-leads-to-fraudulent-art-auctions/", ctx);
        CHECK_EQ(info.get_string("id"), "609d65125b086c24fb529312");
        CHECK_EQ(info.get_string("display_id"), "nft-trend-leads-to-fraudulent-art-auctions");
        CHECK_EQ(info.get_string("title"), "NFT Art Auctions Have A Piracy Problem");
        CHECK_EQ(info.get_string("description"), "LD description of the NFT story");
        CHECK_NEAR(info_num(info, "duration"), 339630, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1621339200, 0.001);
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.newsy.com/images/videos/x/1620927824_xyrrP4.jpg");
        CHECK_EQ(thumb_url(info), "https://cdn.newsy.com/images/videos/x/1620927824_xyrrP4.jpg");
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/newsy.m3u8");
    }

    // ---- Slideshare ----
    {
        Value info = extract_url("http://www.slideshare.net/Dataversity/keynote-presentation-managing-scale-and-complexity", ctx);
        CHECK_EQ(info.get_string("_type"), "video");
        CHECK_NEAR(info_num(info, "id"), 25665706, 0.001);
        CHECK_EQ(info.get_string("title"), "Managing Scale and Complexity");
        CHECK_EQ(info.get_string("ext"), "mp4");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/bucket/keynote-presentation-managing-scale-and-complexity-SD.mp4");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/ss.jpg");
        CHECK_EQ(info.get_string("description"), "This was a keynote presentation at the NoSQL Now! 2013 Conference.");
    }

    // ---- Spiegel ----
    {
        Value info = extract_url("http://www.spiegel.de/video/vulkan-tungurahua-in-ecuador-ist-wieder-aktiv-video-1259285.html", ctx);
        CHECK_EQ(info.get_string("_type"), "url_transparent");
        CHECK_EQ(info.get_string("id"), "1259285");
        CHECK_EQ(info.get_string("display_id"), "1259285");
        CHECK_EQ(info.get_string("ie_key"), "JWPlatform");
        CHECK_EQ(info.get_string("url"), "jwplatform:II0BUyxY");
        CHECK_EQ(info.get_string("title"), "Vulkan Tungurahua in Ecuador ist wieder aktiv - DER SPIEGEL");
    }

    // ---- DFB ----
    {
        Value info = extract_url("http://tv.dfb.de/video/u-19-em-stimmen-zum-spiel-gegen-russland/11633/", ctx);
        CHECK_EQ(info.get_string("id"), "11633");
        CHECK_EQ(info.get_string("display_id"), "u-19-em-stimmen-zum-spiel-gegen-russland");
        CHECK_EQ(info.get_string("title"), "U 19-EM: Stimmen zum Spiel gegen Russland");
        CHECK_EQ(info.get_string("upload_date"), "20150714");
        CHECK_EQ(info.get_string("thumbnail"), "http://tv.dfb.de/images/11633_640x360.jpg");
        CHECK_EQ(fmt_count(info), size_t(3));
        const Value* hls = fmt_by_url(info, "dfb.m3u8");
        CHECK(hls != nullptr);
        if (hls) {
            CHECK_EQ(hls->get_string("format_id"), "hls");
            CHECK_EQ(hls->get_string("url"), "https://cdn.example.com/dfb.m3u8?hdnea=dfbtoken1");
        }
        const Value* f800 = fmt_by_url(info, "vod//low.mp4");
        CHECK(f800 != nullptr);
        if (f800) CHECK_EQ(f800->get_string("format_id"), "hds-800");
        const Value* f2500 = fmt_by_url(info, "other.example.com/high.mp4");
        CHECK(f2500 != nullptr);
        if (f2500) CHECK_EQ(f2500->get_string("format_id"), "hds-2500");
    }

    // ---- PeerTV ----
    {
        Value info = extract_url("https://www.peer.tv/de/841", ctx);
        CHECK_EQ(info.get_string("id"), "841");
        CHECK_EQ(info.get_string("title"), "Die Brunnenburg");
        CHECK_EQ(info.get_string("description"), "PeerTV description here");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/peer.jpg");
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hls");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/peer.m3u8");
    }

    // ---- Crtvg ----
    {
        Value info = extract_url("https://www.crtvg.es/tvg/a-carta/os-caimans-do-tea-5839623", ctx);
        CHECK_EQ(info.get_string("id"), "os-caimans-do-tea-5839623");
        CHECK_EQ(arr_str(info, "_old_archive_ids", 0), "crtvg 5839623");
        CHECK_EQ(info.get_string("title"), "Os caimáns do Tea");
        CHECK_EQ(info.get_string("description"), "CRTVG description here");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/crtvg.jpg");
        CHECK_EQ(fmt_count(info), size_t(3));
        CHECK(fmt_by_url(info, "playlist.m3u8") != nullptr);
        const Value* v720 = fmt_by_url(info, "manifest.mpd");
        CHECK(v720 != nullptr);
        if (v720) CHECK_EQ(v720->get_string("format_id"), "v720");
    }

    // ---- UMGDe ----
    {
        Value info = extract_url("https://www.universal-music.de/sido/videos/jedes-wort-ist-gold-wert-457803", ctx);
        CHECK_EQ(info.get_string("id"), "457803");
        CHECK_EQ(info.get_string("display_id"), "jedes-wort-ist-gold-wert-457803");
        CHECK_EQ(info.get_string("title"), "Jedes Wort ist Gold wert");
        CHECK_EQ(arr_str(info, "artists", 0), "Sido");
        CHECK_EQ(info.get_string("description"), "UMG description text here");
        CHECK_NEAR(info_num(info, "duration"), 210, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1513591200, 0.001);
        CHECK_EQ(thumb_url(info), "https://images.universal-music.de/img/assets/umg.jpg");
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://hls.universal-music.de/get?id=457803");
        CHECK_EQ(fmt(info, 0).get_string("ext"), "mp4");
    }

    // ---- Epoch ----
    {
        Value info = extract_url("https://www.theepochtimes.com/they-can-do-audio-video-physical-surveillance-on-you-24h-365d-a-year-rex-lee-on-intrusive-apps_4661688.html", ctx);
        CHECK_EQ(info.get_string("id"), "a3dd732c-4750-4bc8-8156-69180668bda1");
        CHECK_EQ(info.get_string("title"), "Epoch Test Title - The Epoch Times");
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hls");
        CHECK_EQ(fmt(info, 0).get_string("url"), "http://vs1.youmaker.com/assets/a3dd732c-4750-4bc8-8156-69180668bda1/playlist.m3u8");
    }

    // ---- Angel ----
    {
        Value info = extract_url("https://www.angel.com/watch/tuttle-twins/episode/2f3d0382-ea82-4cdc-958e-84fbadadc710/season-1/episode-1/when-laws-give-you-lemons", ctx);
        CHECK_EQ(info.get_string("id"), "2f3d0382-ea82-4cdc-958e-84fbadadc710");
        CHECK_EQ(info.get_string("title"), "Tuttle Twins Season 1, Episode 1: When Laws Give You Lemons");
        CHECK_EQ(info.get_string("description"), "Angel description here");
        CHECK_EQ(info.get_string("thumbnail"), "https://images.angelstudios.com/image/upload/angel-app/tuttle.jpg");
        CHECK_EQ(thumb_url(info), "https://images.angelstudios.com/image/upload/angel-app/tuttle-ld.jpg");
        CHECK_NEAR(info_num(info, "duration"), 1359, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1705312800, 0.001);
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/angel.m3u8");
    }

    // ---- Kicker ----
    {
        Value info = extract_url("https://www.kicker.de/pogba-dembel-co-die-top-11-der-abloesefreien-spieler-905049/video", ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("ie_key"), "Dailymotion");
        CHECK_EQ(info.get_string("url"), "https://www.dailymotion.com/video/km04mrK0DrRAVxy2GcA");
        CHECK_EQ(info.get_string("title"), "Kicker Test Title");
    }

    // ---- Inc ----
    {
        Value info = extract_url("http://www.inc.com/tip-sheet/bill-gates-says-these-5-books-will-make-you-smarter.html", ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("ie_key"), "Kaltura");
        CHECK_EQ(info.get_string("url"), "kaltura:1034971:1_wqig47aq");
    }

    // ---- TVANouvelles ----
    {
        Value info = extract_url("http://www.tvanouvelles.ca/videos/5117035533001", ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("id"), "5117035533001");
        CHECK_EQ(info.get_string("ie_key"), "BrightcoveNew");
        CHECK_EQ(info.get_string("url"), "http://players.brightcove.net/1741764581/default_default/index.html?videoId=5117035533001");
    }

    // ---- TVANouvellesArticle ----
    {
        Value info = extract_url("http://www.tvanouvelles.ca/2016/11/17/des-policiers-qui-ont-la-meche-un-peu-courte", ctx);
        CHECK_EQ(info.get_string("_type"), "playlist");
        CHECK_EQ(info.get_string("id"), "des-policiers-qui-ont-la-meche-un-peu-courte");
        CHECK_EQ(info.get_string("title"), "Des policiers qui ont la mèche un peu courte?");
        CHECK_EQ(info.get_string("description"), "TVA article description here");
        CHECK_EQ(entry_count(info), size_t(2));
        CHECK_EQ(entry(info, 0).get_string("url"), "http://www.tvanouvelles.ca/videos/5117035533001");
        CHECK_EQ(entry(info, 0).get_string("ie_key"), "TVANouvelles");
        CHECK_EQ(entry(info, 0).get_string("id"), "5117035533001");
        CHECK_EQ(entry(info, 1).get_string("id"), "5117035533002");
    }

    // ---- Hytale ----
    {
        Value info = extract_url("https://hytale.com/news/2021/07/summer-2021-development-update", ctx);
        CHECK_EQ(info.get_string("_type"), "playlist");
        CHECK_EQ(info.get_string("id"), "summer-2021-development-update");
        CHECK_EQ(info.get_string("title"), "Summer 2021 Development Update");
        CHECK_EQ(entry_count(info), size_t(2));
        CHECK_EQ(entry(info, 0).get_string("_type"), "url_transparent");
        CHECK_EQ(entry(info, 0).get_string("ie_key"), "CloudflareStream");
        CHECK_EQ(entry(info, 0).get_string("title"), "Avatar Personalization");
        CHECK_EQ(entry(info, 0).get_string("url"), "https://cloudflarestream.com/ed51a2609d21bad6e14145c37c334999/manifest/video.mpd?parentOrigin=https%3A%2F%2Fhytale.com");
        CHECK_EQ(entry(info, 1).get_string("title"), "Second Clip");
    }

    // ---- Clipchamp ----
    {
        Value info = extract_url("https://clipchamp.com/watch/gRXZ4ZhdDaU", ctx);
        CHECK_EQ(info.get_string("id"), "gRXZ4ZhdDaU");
        CHECK_EQ(info.get_string("title"), "Untitled video");
        CHECK_EQ(info.get_string("uploader"), "Alexander Schwartz");
        CHECK_NEAR(info_num(info, "timestamp"), 1680775200, 0.001);
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/cc.jpg");
        CHECK_EQ(fmt_count(info), size_t(3));
        const Value* dash720 = fmt_by_url(info, "video.mpd");
        CHECK(dash720 != nullptr);
        if (dash720) CHECK_EQ(dash720->get_string("format_id"), "dash-v720");
        const Value* hls = fmt_by_url(info, "video.m3u8");
        CHECK(hls != nullptr);
        if (hls) {
            CHECK_EQ(hls->get_string("format_id"), "hls");
            CHECK_EQ(hls->get_string("url"), "https://customer-abc123.cloudflarestream.com/cfs1234abcd/manifest/video.m3u8?parentOrigin=https%3A%2F%2Fclipchamp.com");
        }
    }

    // ---- Iltalehti ----
    {
        Value info = extract_url("https://www.iltalehti.fi/ulkomaat/a/9fbd067f-94e4-46cd-8748-9d958eb4dae2", ctx);
        CHECK_EQ(info.get_string("_type"), "playlist");
        CHECK_EQ(info.get_string("id"), "9");
        CHECK_EQ(info.get_string("title"), "Iltalehti Test Title");
        CHECK_EQ(entry_count(info), size_t(2));
        CHECK_EQ(entry(info, 0).get_string("url"), "jwplatform:gYjjaf1L");
        CHECK_EQ(entry(info, 0).get_string("ie_key"), "JWPlatform");
        CHECK_EQ(entry(info, 0).get_string("id"), "gYjjaf1L");
        CHECK_EQ(entry(info, 1).get_string("url"), "jwplatform:18R6zkLi");
        CHECK_EQ(entry(info, 1).get_string("id"), "18R6zkLi");
    }

    // ---- OneFootball ----
    {
        Value info = extract_url("https://onefootball.com/en/video/highlights-fc-zuerich-3-3-fc-basel-34012334", ctx);
        CHECK_EQ(info.get_string("_type"), "url_transparent");
        CHECK_EQ(info.get_string("id"), "34012334");
        CHECK_EQ(info.get_string("ie_key"), "JWPlatform");
        CHECK_EQ(info.get_string("url"), "https://cdn.jwplayer.com/manifests/Y2VtcWAT.m3u8");
        CHECK_EQ(info.get_string("title"), "Highlights: FC Zürich 3-3 FC Basel");
        CHECK_EQ(info.get_string("description"), "OneFootball LD desc");
        CHECK_NEAR(info_num(info, "duration"), 375, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1635847200, 0.001);
        CHECK_EQ(thumb_url(info), "https://cdn.jwplayer.com/v2/media/Y2VtcWAT/poster.jpg?width=720");
        CHECK_EQ(arr_str(info, "_old_archive_ids", 0), "onefootball 34012334");
    }

    // ---- Blogger (unicode_escape decode: \u0026 -> &) ----
    {
        Value info = extract_url("https://www.blogger.com/video.g?token=<redacted>", ctx);
        CHECK_EQ(info.get_string("id"), "BLOGGER-video-3c740e3a49197e16-796");
        CHECK_EQ(info.get_string("title"), "BLOGGER-video-3c740e3a49197e16-796");
        CHECK_EQ(info.get_string("thumbnail"), "https://i9.ytimg.com/vi_blogger/abc/hqdefault.jpg?a=1&b=2");
        CHECK_NEAR(info_num(info, "duration"), 76.068, 0.001);
        CHECK_EQ(fmt_count(info), size_t(2));
        CHECK_EQ(fmt(info, 0).get_string("ext"), "mp4");
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "18");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/blogger.mp4?mime=video%2Fmp4&dur=76.068&format_id=18");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "22");
    }

    // ---- AZMedien (Apollo state lookup) ----
    {
        Value info = extract_url("https://tv.telezueri.ch/sonntalk/bundesrats-vakanzen-eu-rahmenabkommen-133214569", ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("id"), "1_anruz3wy");
        CHECK_EQ(info.get_string("ie_key"), "Kaltura");
        CHECK_EQ(info.get_string("url"), "kaltura:1719221:1_anruz3wy");
    }

    // ---- AZMedien (#video fragment) ----
    {
        Value info = extract_url("https://www.telebaern.tv/telebaern-news/montag-1-oktober-2018-ganze-sendung-133531189#video=0_7xjo9lf1", ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("id"), "0_7xjo9lf1");
        CHECK_EQ(info.get_string("ie_key"), "Kaltura");
        CHECK_EQ(info.get_string("url"), "kaltura:1719221:0_7xjo9lf1");
    }

    // ---- Unistra ----
    {
        Value info = extract_url("http://utv.unistra.fr/video.php?id_video=154", ctx);
        CHECK_EQ(info.get_string("id"), "154");
        CHECK_EQ(info.get_string("title"), "M!ss Yella");
        CHECK_EQ(info.get_string("description"), "Unistra description here");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/unistra.jpg");
        CHECK_EQ(fmt_count(info), size_t(2));
        const Value* hd = fmt_by_url(info, "154-HD.mp4");
        CHECK(hd != nullptr);
        if (hd) {
            CHECK_EQ(hd->get_string("format_id"), "HD");
            CHECK_NEAR(hd->get_number("quality"), 1, 0.001);
            CHECK_EQ(hd->get_string("url"), "http://vod-flash.u-strasbg.fr:8080/videos/154-HD.mp4");
        }
        const Value* sd = fmt_by_url(info, "154-SD.mp4");
        CHECK(sd != nullptr);
        if (sd) {
            CHECK_EQ(sd->get_string("format_id"), "SD");
            CHECK_NEAR(sd->get_number("quality"), 0, 0.001);
        }
    }

    // ---- Golem ----
    {
        Value info = extract_url("http://video.golem.de/handy/14095/iphone-6-und-6-plus-test.html", ctx);
        CHECK_EQ(info.get_string("id"), "14095");
        CHECK_EQ(info.get_string("title"), "iPhone 6 und 6 Plus - Test");
        CHECK_NEAR(info_num(info, "duration"), 300.44, 0.001);
        // Python iterates every child element, so the <teaser> becomes a
        // format too (ext unknown_video, filesize null).
        CHECK_EQ(fmt_count(info), size_t(3));
        const Value* high = fmt_by_url(info, "14095-high.mp4");
        CHECK(high != nullptr);
        if (high) {
            CHECK_EQ(high->get_string("format_id"), "high");
            CHECK_EQ(high->get_string("ext"), "mp4");
            CHECK_NEAR(high->get_number("filesize"), 65309548, 0.001);
            CHECK_NEAR(high->get_number("height"), 720, 0.001);
            CHECK_NEAR(high->get_number("width"), 1280, 0.001);
        }
        const Value* teaser = fmt_by_url(info, "14095.jpg");
        CHECK(teaser != nullptr);
        if (teaser) {
            CHECK_EQ(teaser->get_string("format_id"), "teaser");
            CHECK_EQ(teaser->get_string("ext"), "unknown_video");
            const Value* fs = teaser->find("filesize");
            CHECK(fs != nullptr && fs->is_null());
        }
        const Value* thumbs = info.find("thumbnails");
        CHECK(thumbs != nullptr && thumbs->as_array().size() == 1);
        if (thumbs && thumbs->as_array().size() == 1) {
            CHECK_EQ(thumbs->as_array()[0].get_string("url"), "http://video.golem.de/teaser/14095.jpg");
            CHECK_NEAR(thumbs->as_array()[0].get_number("width"), 640, 0.001);
            CHECK_NEAR(thumbs->as_array()[0].get_number("height"), 360, 0.001);
        }
    }

    // ---- BostonGlobe ----
    {
        Value info = extract_url("http://www.bostonglobe.com/metro/2017/02/11/tree-finally-succumbs-disease-leaving-hole-neighborhood/h1b4lviqzMTIn9sVy8F3gP/story.html", ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("ie_key"), "BrightcoveNew");
        CHECK_EQ(info.get_string("url"), "http://players.brightcove.net/245991542/SJWAiyYWg_default/index.html?videoId=5320421710001");
    }

    // ---- CJSW ----
    {
        Value info = extract_url("http://cjsw.com/program/freshly-squeezed/episode/20170620", ctx);
        CHECK_EQ(info.get_string("id"), "91d9f016-a2e7-46c5-8dcb-7cbcd7437c41");
        CHECK_EQ(info.get_string("title"), "Freshly Squeezed – Episode June 20, 2017");
        CHECK_EQ(info.get_string("description"), "CJSW description here");
        CHECK_EQ(info.get_string("series"), "Freshly Squeezed");
        CHECK_EQ(info.get_string("episode_id"), "20170620");
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/audio/91d9f016-a2e7-46c5-8dcb-7cbcd7437c41.mp3");
        CHECK_EQ(fmt(info, 0).get_string("ext"), "mp3");
        CHECK_EQ(fmt(info, 0).get_string("vcodec"), "none");
    }

    // ---- Lecture2Go (_WORKING=False; format order is the C++ set order,
    // so formats are looked up by URL, not by index) ----
    {
        Value info = extract_url("https://lecture2go.uni-hamburg.de/veranstaltungen/-/v/17473", ctx);
        CHECK_EQ(info.get_string("id"), "17473");
        CHECK_EQ(info.get_string("title"), "2 - Endliche Automaten und reguläre Sprachen");
        CHECK_EQ(info.get_string("creator"), "Frank Heitmann");
        CHECK_NEAR(info_num(info, "duration"), 5220, 0.001);
        const Value* vc = info.find("view_count");
        CHECK(vc != nullptr && vc->is_null());
        CHECK_EQ(fmt_count(info), size_t(4));
        CHECK(fmt_by_url(info, "l2g.f4m") == nullptr);  // f4m expands to media URLs
        const Value* f800 = fmt_by_url(info, "vod//low.mp4");
        CHECK(f800 != nullptr);
        if (f800) CHECK_EQ(f800->get_string("format_id"), "hds-800");
        const Value* mp4 = fmt_by_url(info, "l2g.mp4");
        CHECK(mp4 != nullptr);
        if (mp4) CHECK_EQ(mp4->get_string("format_id"), "https");
        const Value* hls = fmt_by_url(info, "l2g.m3u8");
        CHECK(hls != nullptr);
        if (hls) CHECK_EQ(hls->get_string("format_id"), "hls");
    }

    // ---- RDS (_WORKING=False) ----
    {
        Value info = extract_url("https://www.rds.ca/videos/Hockey/NationalHockeyLeague/teams/9/forum-du-5-a-7-jesperi-kotkaniemi-de-retour-de-finlande-3.1377606", ctx);
        CHECK_EQ(info.get_string("_type"), "url_transparent");
        CHECK_EQ(info.get_string("id"), "2083309");
        CHECK_EQ(info.get_string("display_id"), "forum-du-5-a-7-jesperi-kotkaniemi-de-retour-de-finlande");
        CHECK_EQ(info.get_string("ie_key"), "NineCNineMedia");
        CHECK_EQ(info.get_string("url"), "9c9media:rds_web:2083309");
        CHECK_EQ(info.get_string("title"), "Forum du 5 à 7 : Kotkaniemi de retour de Finlande");
        CHECK_EQ(info.get_string("description"), "RDS description here");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/rds-big.jpg");
        CHECK_NEAR(info_num(info, "timestamp"), 1606125600, 0.001);
        CHECK_NEAR(info_num(info, "duration"), 773, 0.001);
        const Value* al = info.find("age_limit");
        CHECK(al != nullptr && al->is_null());
    }

    // ---- Yfanefa ----
    {
        Value info = extract_url("https://www.yfanefa.com/record/2717", ctx);
        CHECK_EQ(info.get_string("id"), "record-2717");
        CHECK_EQ(info.get_string("title"), "THE HALLAMSHIRE RIFLES LEAVING SHEFFIELD, 1914");
        CHECK_EQ(info.get_string("thumbnail"), "https://media.yfanefa.com/storage/v1/file/yfa.jpg");
        CHECK_NEAR(info_num(info, "duration"), 5239, 0.001);
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hls");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/yfa.m3u8");
    }

    // ---- Canalc2 ----
    {
        Value info = extract_url("http://www.canalc2.tv/video/12163", ctx);
        CHECK_EQ(info.get_string("id"), "12163");
        CHECK_EQ(info.get_string("title"), "Terrasses du Numérique");
        CHECK_NEAR(info_num(info, "duration"), 122, 0.001);
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "http");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/canalc2.mp4");
    }

    // ---- KickStarter ----
    {
        Value info = extract_url("https://www.kickstarter.com/projects/1404461844/intersection-the-story-of-josh-grant/description", ctx);
        CHECK_EQ(info.get_string("id"), "1404461844");
        CHECK_EQ(info.get_string("title"), "Intersection: The Story of Josh Grant");
        CHECK_EQ(info.get_string("description"), "Kickstarter description here");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/ks.jpg");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/ks.mp4");
    }

    // ---- KickStarter (no native video -> Generic) ----
    {
        Value info = extract_url("https://www.kickstarter.com/projects/597507018/pebble-e-paper-watch-for-iphone-and-android/posts/659178", ctx);
        CHECK_EQ(info.get_string("_type"), "url_transparent");
        CHECK_EQ(info.get_string("ie_key"), "Generic");
        CHECK_EQ(info.get_string("title"), "Pebble iOS Notifications");
        CHECK(info.get_string("url").find("__youtubedl_smuggle=") != std::string::npos);
        CHECK(info.get_string("url").find("to_generic") != std::string::npos);
    }

    // ---- CrooksAndLiars ----
    {
        Value info = extract_url("https://embed.crooksandliars.com/embed/8RUoRhRi", ctx);
        CHECK_EQ(info.get_string("id"), "8RUoRhRi");
        CHECK_EQ(info.get_string("title"), "Fox & Friends Says Protecting Atheists From Discrimination Is Anti-Christian!");
        CHECK_EQ(info.get_string("description"), "Crooks description here");
        CHECK_EQ(info.get_string("thumbnail"), "https://crooksandliars.com/files/crooks.jpg");
        CHECK_NEAR(info_num(info, "timestamp"), 1428207000, 0.001);
        CHECK_EQ(info.get_string("uploader"), "Heather");
        CHECK_NEAR(info_num(info, "duration"), 236, 0.001);
        CHECK_EQ(info.get_string("url"), "https://embed.crooksandliars.com/embed/8RUoRhRi");
        CHECK_EQ(fmt_count(info), size_t(3));
        const Value* low = fmt_by_url(info, "crooks-low.mp4");
        CHECK(low != nullptr);
        if (low) {
            CHECK_EQ(low->get_string("format_id"), "mp4_low");
            CHECK_NEAR(low->get_number("quality"), 1, 0.001);
        }
        const Value* high = fmt_by_url(info, "crooks-high.mp4");
        CHECK(high != nullptr);
        if (high) CHECK_NEAR(high->get_number("quality"), 3, 0.001);
        const Value* webm = fmt_by_url(info, "crooks-low.webm");
        CHECK(webm != nullptr);
        if (webm) CHECK_NEAR(webm->get_number("quality"), 0, 0.001);
    }

    // ---- PressTV ----
    {
        Value info = extract_url("http://www.presstv.ir/Detail/2016/04/09/459911/Australian-sewerage-treatment-facility-/", ctx);
        CHECK_EQ(info.get_string("id"), "459911");
        CHECK_EQ(info.get_string("display_id"), "Australian-sewerage-treatment-facility-");
        CHECK_EQ(info.get_string("title"), "Organic mattresses used to clean waste water");
        CHECK_EQ(info.get_string("upload_date"), "20160409");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/presstv.jpg");
        CHECK_EQ(info.get_string("description"), "PressTV description here");
        CHECK_EQ(fmt_count(info), size_t(4));
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "180p");
        CHECK_EQ(fmt(info, 0).get_string("url"), "http://192.99.219.222:82/presstv/videos/459911_low_low200.mp4");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "360p");
        CHECK_EQ(fmt(info, 2).get_string("format_id"), "720p");
        CHECK_EQ(fmt(info, 3).get_string("format_id"), "1080p");
        CHECK_EQ(fmt(info, 3).get_string("url"), "http://192.99.219.222:82/presstv/videos/459911_low.mp4");
        CHECK_NEAR(fmt(info, 3).get_number("height"), 1080, 0.001);
    }

    return test_finish("extractors_group6");
}
