// Tests for src/extractors_group26.cpp (site extractors, group 26).
// The fetcher serves canned pages, so no real site is contacted.
// Fixtures are the same canned pages/JSON as in
// cpp/scripts/oracle_group26.py; expected values are from
// cpp/scripts/oracle_group26.out (fresh run 2026-12-08).
#include "extractor_base.hpp"
#include "extractors_group26.hpp"
#include "utils_url.hpp"

#include <ctime>
#include <functional>
#include <memory>
#include <string>
#include <utility>

#include "test_common.hpp"

using namespace ytdlp;

static const char* kM3u8Master = R"G26(#EXTM3U
#EXT-X-VERSION:3
#EXT-X-STREAM-INF:BANDWIDTH=800000,RESOLUTION=640x360,CODECS="avc1.4d401e,mp4a.40.2"
low.m3u8
#EXT-X-STREAM-INF:BANDWIDTH=2500000,RESOLUTION=1280x720,CODECS="avc1.64001f,mp4a.40.2"
high.m3u8
)G26";
static const char* kMpd = R"G26(<?xml version="1.0" encoding="UTF-8"?>
<MPD xmlns="urn:mpeg:dash:schema:mpd:2011" mediaPresentationDuration="PT60S" type="static">
  <Period id="p0" duration="PT60S">
    <AdaptationSet mimeType="video/mp4" contentType="video">
      <SegmentTemplate timescale="1" duration="6" media="seg-$Number$.m4s" initialization="init-$Bandwidth$.m4s"/>
      <Representation id="v720" bandwidth="2500000" width="1280" height="720" codecs="avc1.64001f" frameRate="30"/>
      <Representation id="v360" bandwidth="800000" width="640" height="360" codecs="avc1.4d401e"/>
    </AdaptationSet>
  </Period>
</MPD>)G26";

// MTV page JSON (same fixture as the oracle). The videoDetail is shared
// by all MTV-family cases; only the display_id differs per URL.
static const char* kMtvDetail = R"G26({"mgid": "mgid:arc:video:cc.com:11111111-2222-3333-4444-555555555555", "title": "Test Clip Title", "channel": {"name": "Comedy Central"}, "images": [{"url": "https://images.paramount.tech/uri/mgid:arc:imageassetref:cc.com:abc123?width=640"}], "fullDescription": "Full desc here", "description": "Short desc", "parentEntity": {"title": "South Park"}, "seasonNumber": 24, "episodeAiringOrder": 2, "duration": {"milliseconds": 134552}, "originalPublishDate": "2021-03-10T00:00:00Z", "publishDate": {"timestamp": 1615352400}, "originalAirDate": "2021-03-10T05:00:00Z", "airDate": {"timestamp": 1615352400}, "videoServiceUrl": "https://api.mtvnservices.com/video/cc123", "authRequired": false})G26";
static const char* kMtvDetailAuth = R"G26({"mgid": "mgid:arc:video:cc.com:11111111-2222-3333-4444-555555555555", "title": "Test Clip Title", "channel": {"name": "Comedy Central"}, "images": [{"url": "https://images.paramount.tech/uri/mgid:arc:imageassetref:cc.com:abc123?width=640"}], "fullDescription": "Full desc here", "description": "Short desc", "parentEntity": {"title": "South Park"}, "seasonNumber": 24, "episodeAiringOrder": 2, "duration": {"milliseconds": 134552}, "originalPublishDate": "2021-03-10T00:00:00Z", "publishDate": {"timestamp": 1615352400}, "originalAirDate": "2021-03-10T05:00:00Z", "airDate": {"timestamp": 1615352400}, "videoServiceUrl": "https://api.mtvnservices.com/video/cc123", "authRequired": true})G26";
static std::string mtv_page(bool auth) {
    std::string d = auth ? kMtvDetailAuth : kMtvDetail;
    std::string s = R"G26({"children": [{"type": "MainContainer", "children": [{"type": "AviaWrapper", "children": [{"type": "FlexWrapper", "children": [{"type": "Player", "props": {"videoDetail": )G26";
    s += d;
    s += "}}";  // close props + Player
    if (auth) {
        s += R"G26(, {"type": "AuthSuiteWrapper", "props": {"videoConfig": {"videoId": "vid123", "other": "x"}}})G26";
    }
    s += "]}]}]}]";  // close FlexWrapper children+dict, AviaWrapper children+dict, MainContainer children+dict, top children
    if (auth) {
        s += R"G26(, "props": {"authSuiteConfig": {"resourceId": "res1", "clientId": "cid1", "countryCode": "US"}})G26";
    }
    s += "}";
    return s;
}
static const char* kMtvServiceHls = R"G26({"stitchedstream": {"manifesttype": "hls", "source": "https://cdn.example.com/mtv/master.m3u8"}})G26";
static const char* kM3u8Media = R"G26(#EXTM3U
#EXT-X-VERSION:3
#EXT-X-TARGETDURATION:10
#EXT-X-MEDIA-SEQUENCE:0
#EXTINF:10.0,
seg1.ts
#EXTINF:10.0,
seg2.ts
)G26";

// ---- OnDemandChina ----
static const char* kOdcPage = R"G26(<html><head>
<meta property="og:title" content="EP 1 The Calling">
<meta property="og:description" content="OG desc">
<meta name="keywords" content="Social Humanities, Documentary, Medical, Social">
</head><body>odc</body></html>)G26";
static const char* kOdcEpisodeJson = R"G26({"data": {"episode": {"id": 264394, "title": "EP 1 The Calling", "titleEn": "EP 1 The Calling", "titleZhHans": "第1集 令出如山", "synopsisEn": "English synopsis", "synopsis": "疫情严峻，党政军民学、东西南北中协同应考", "videoDuration": 3256880, "images": {"thumbnail": "https://d2y2efdi5wgkcl.cloudfront.net/fit-in/256x256/media-io/2020/9/11/image.d9816e81.jpg"}}}})G26";
static const char* kOdcPlaybackJson = R"G26({"sources": [{"type": "hls", "url": "https://cdn.example.com/odc/master.m3u8"}, {"type": "dash", "url": "https://cdn.example.com/odc/manifest.mpd"}]})G26";

// ---- PokerGo ----
static const char* kPokerGoVideoJson = R"G26({"data": {"source": "aVLOxDzY", "title": "Poker After Dark | Season 12 (2020) | Cry Me a River | Episode 2", "description": "PokerGo desc", "duration": 2700.12, "images": [{"url": "https://cdn.jwplayer.com/v2/media/aVLOxDzY/poster.jpg?width=720", "label": "poster", "width": 720, "height": 405}], "show_tags": [{"video_id": "2a70ec4e-4a80-414b-97ec-725d9b72a7dc", "season": 12, "episode_number": 2, "tag": {"name": "poker after dark"}}]}})G26";
static const char* kPokerGoCollectionJson = R"G26({"data": {"collection_video": [{"id": "2a70ec4e-4a80-414b-97ec-725d9b72a7dc"}, {"id": "3b80ec4e-4a80-414b-97ec-725d9b72a7dd"}]}})G26";

// ---- CBSSports ----
static const char* kCbsVideoJson = R"G26([{"id": "b56c03a6-231a-4bbe-9c55-af3c8a8e9636", "title": "Cover 3: Stanford Spring Gleaning", "description": "The Cover 3 crew break down everything you need to know about the Stanford Cardinal this spring.", "dateCreated": {"epoch": 1617218398}, "metaData": {"duration": 502, "mpxOutletId": 123, "files": [{"url": "https://cdn.example.com/cbs/master.m3u8"}]}, "image": {"path": "https://cdn.example.com/cbs/thumb.jpg", "width": 640, "height": 360, "size": 12345}}])G26";
static const char* kCbsVideo247Json = R"G26([{"id": "4f1265cb-c3b5-44a8-bb1d-1914119a0ccc", "title": "2021 QB Jake Garcia senior highlights through five games", "description": "md5 desc", "dateCreated": {"epoch": 1607114223}, "metaData": {"duration": 208, "mpxOutletId": 124, "files": [{"url": "https://cdn.example.com/cbs/master.m3u8"}]}, "image": null}])G26";
static const char* kCbsPage = R"G26(<html><body>
<iframe src="https://www.cbssports.com/player/embed/?args=player_id%3Db56c03a6-231a-4bbe-9c55-af3c8a8e9636%26ids%3Db56c03a6-231a-4bbe-9c55-af3c8a8e9636%26resizable%3D1"></iframe>
</body></html>)G26";
static const char* kCbsPage247 = R"G26(<html><body>
<iframe data-src="https://www.cbssports.com/player/embed/?args=player_id%3D4f1265cb-c3b5-44a8-bb1d-1914119a0ccc%26ids%3D4f1265cb-c3b5-44a8-bb1d-1914119a0ccc%26resizable%3D1"></iframe>
</body></html>)G26";

// ---- R7 ----
static const char* kR7VideoJson = R"G26({"title": "Policiais humilham suspeito à beira da morte: \"Morre com dignidade\"", "media_url_hls": "https://cdn.example.com/r7/master.m3u8", "media_url": "https://cdn.example.com/r7/video.mp4", "description": "R7 desc", "thumb": "https://cdn.example.com/r7/thumb.jpg", "media_duration": 98, "likes": 12, "views": 3456})G26";
static const char* kR7VideoMediaJson = R"G26({"title": "Policiais humilham suspeito à beira da morte: \"Morre com dignidade\"", "media_url_hls": "https://cdn.example.com/r7/media.m3u8", "media_url": "https://cdn.example.com/r7/video.mp4", "description": "R7 desc", "thumb": "https://cdn.example.com/r7/thumb.jpg", "media_duration": 98, "likes": 12, "views": 3456})G26";
static const char* kR7ArticlePage = R"G26(<html><body>
<div id="player-54e7050b0cf2ff57e0279389">player</div>
</body></html>)G26";

// ---- Laracasts ----
static const char* kLaracastsLessonJson = R"G26({"vimeoId": "922040563", "id": 456, "path": "/series/30-days-to-learn-laravel-11/episodes/1", "title": "Hello, Laravel", "chapter": 1, "position": 1, "body": "Lesson desc", "largeThumbnail": "https://laracasts.s3.amazonaws.com/videos/thumbnails/youtube/30-days-to-learn-laravel-11-1.png", "length": 519, "dateSegments": {"published": "2024-03-12"}})G26";
static std::string laracasts_ep_page() {
    return std::string("<html><body><div id=\"app\" data-page='{\"props\": {\"lesson\": ") +
           kLaracastsLessonJson + "}}'></div></body></html>";
}
static std::string laracasts_series_page() {
    std::string lesson_novimeo = kLaracastsLessonJson;
    // vimeoId null + different title: filtered out of the playlist.
    size_t p = lesson_novimeo.find("\"922040563\"");
    lesson_novimeo.replace(p, 11, "null");
    size_t t = lesson_novimeo.find("Hello, Laravel");
    lesson_novimeo.replace(t, 14, "Locked lesson");
    std::string series = R"G26({"title": "30 Days to Learn Laravel", "id": 210, "body": "Series desc", "large_thumbnail": "https://laracasts.s3.amazonaws.com/series/thumbnails/social-cards/30-days-to-learn-laravel-11.png?v=2", "runTime": "30600", "taxonomy": {"name": "Frameworks"}, "topics": [{"name": "Laravel"}], "lastUpdated": "2024-05-11", "chapters": [{"episodes": [)G26";
    series += kLaracastsLessonJson;
    series += ", ";
    series += lesson_novimeo;
    series += "]}]}";
    return std::string("<html><body><div id=\"app\" data-page='{\"props\": {\"series\": ") +
           series + "}}'></div></body></html>";
}

// ---- Joj ----
static const char* kJojPage = R"G26(<html><head>
<meta property="og:title" content="OG title">
<meta property="og:image" content="https://img.joj.sk/thumb.jpg">
</head><body><script>
videoTitle: "NOVÉ BÝVANIE",
bitrates = {"mp4": ["https://cdn.example.com/joj/720p.mp4", "https://cdn.example.com/joj/480p.mp4", "https://cdn.example.com/joj/pal.video.mp4"]};
videoDuration: 3118,
</script></body></html>)G26";
static const char* kJojPageXml = R"G26(<html><head>
<meta property="og:title" content="OG title 2">
<meta property="og:image" content="https://img.joj.sk/thumb2.jpg">
</head><body><script>
videoTitle: "Second Title",
bitrates = {};
videoDuration: 100,
</script></body></html>)G26";
static const char* kJojXml = R"G26(<?xml version="1.0" encoding="UTF-8"?>
<playlist><files>
<file path="dat/abc123.mp4" id="720p"/>
<file path="dat/def456.mp4" label="480p"/>
</files></playlist>)G26";

// ---- NOSNL ----
static std::string nosnl_page(const char* data_json) {
    return std::string("<html><head></head><body><script id=\"__NEXT_DATA__\" type=\"application/json\">"
                       "{\"props\": {\"pageProps\": {\"data\": ") +
           data_json + "}}}</script></body></html>";
}
static const char* kNosnlVideoItem = R"G26({"type": "video", "id": 2440340, "title": "'We hebben een huis vol met scheuren'", "description": "NOSNL desc", "duration": "1:35", "source": {"url": "https://cdn.example.com/nosnl/master.m3u8"}, "imagesByRatio": [[{"url": "https://cdn.nos.nl/image/2022/08/12/887149/3840x2160a.jpg", "width": 3840, "height": 2160}]]})G26";
static const char* kNosnlAudioItem = R"G26({"type": "audio", "id": 2440789, "title": "Wekdienst audio", "media": {"src": "https://cdn.example.com/nosnl/audio.mp3"}})G26";
static std::string nosnl_data_2() {
    std::string item2 = kNosnlVideoItem;
    size_t p = item2.find("2440340");
    item2.replace(p, 7, "2440341");
    size_t t = item2.find("'We hebben een huis vol met scheuren'");
    item2.replace(t, 37, "Second video");
    return std::string(R"G26({"id": 2440409, "title": "Vannacht sliepen weer enkele honderden asielzoekers in Ter Apel buiten", "description": "NOSNL desc 2", "keywords": ["aanmeldcentrum", "COA"], "modifiedAt": "2022-08-14T10:00:00Z", "publishedAt": "2022-08-13T10:00:00Z", "shareImageSrc": "https://cdn.nos.nl/image/2022/07/18/880346/1024x576a.jpg", "categories": [{"label": "Regionaal nieuws"}, {"label": "Binnenland"}], "items": [)G26") +
           kNosnlVideoItem + ", " + item2 + "]}";
}
static std::string nosnl_data_video() {
    return std::string(R"G26({"id": 2452718, "title": "Xi en Trudeau botsen voor de camera op G20-top: 'Je hebt gelekt'", "description": "NOSNL desc 3", "keywords": ["Xi", "Trudeau"], "modifiedAt": "2022-11-17T10:00:00Z", "publishedAt": "2022-11-17T10:00:00Z", "shareImageSrc": "https://cdn.nos.nl/image/2022/11/17/916155/1024x576a.jpg", "categories": [{"label": "Buitenland"}], "video": )G26") +
           kNosnlVideoItem + "}";
}
static std::string nosnl_data_audio() {
    return std::string(R"G26({"id": 2440789, "title": "Wekdienst 16/8: Groningse acties", "description": "NOSNL desc 4", "keywords": ["wekdienst"], "modifiedAt": "2022-08-16T10:00:00Z", "publishedAt": "2022-08-16T10:00:00Z", "shareImageSrc": "https://cdn.nos.nl/image/2022/08/16/888178/1024x576a.jpg", "categories": [{"label": "Binnenland"}, {"label": "Buitenland"}], "items": [)G26") +
           kNosnlVideoItem + ", " + kNosnlAudioItem + "]}";
}

// ---- SkyNewsArabia ----
static const char* kSnaVideoJson = R"G26({"id": 794902, "headline": "نصف مليون مصباح على شجرة كريسماس", "summary": "SNA desc", "date": "2015-11-28T12:00:00Z", "runTime": "35:19", "tags": ["tag1", "tag2"], "topicTitle": "Topic", "mediaAsset": {"imageUrl": "/{width}x{height}/img.jpg"}, "videoUrl": [{"url": "http://www.skynewsarabia.com/web/media/xyz/0123456789abcdef0123456789abcdef"}]})G26";
static const char* kSnaArticleVideoJson = R"G26({"id": 794549, "headline": "بالفيديو.. ألعاب ذكية تحاكي واقع المنطقة", "summary": "SNA article desc", "date": "2015-11-26T12:00:00Z", "tags": ["tag3"], "topicTitle": "Topic 2", "mediaAsset": {"type": "VIDEO", "imageUrl": "/{width}x{height}/img2.jpg", "videoUrl": [{"url": "http://www.skynewsarabia.com/web/media/abc/fedcba9876543210fedcba9876543210"}]}})G26";
static std::string sna_article_list_json() {
    std::string item2 = kSnaVideoJson;
    size_t p = item2.find("794902");
    item2.replace(p, 6, "794903");
    return std::string(R"G26({"id": 794844, "headline": "إحباط تهريب أسلحة لميليشيات الحوثي وصالح بجنوب اليمن", "summary": "SNA list desc", "mediaAsset": {"type": "IMAGE"}, "inlineItems": [)G26") +
           std::string("{\"type\": \"VIDEO\", ") + (kSnaVideoJson + 1) + ", " +
           std::string("{\"type\": \"VIDEO\", ") + (item2.c_str() + 1) + ", " +
           R"G26({"type": "IMAGE", "id": 1}]})G26";
}

// ---- Epicon ----
static const char* kEpiconPage = R"G26(<html><head>
<meta property="og:description" content="Epicon desc">
<meta property="og:image" content="https://cdn.example.com/epicon/thumb.jpg">
</head><body>
<div class="mylist-icon iconclick" id="12345">fav</div>
<script>setplaytitle="Air Battle of Srinagar"</script>
</body></html>)G26";
static const char* kEpiconAjaxJson = R"G26({"success": true, "url": {"video_url": "https://cdn.example.com/epicon/master.m3u8"}, "subtitles": [{"file": "//cdn.example.com/epicon/en.vtt", "lang": "English"}, {"file": "https://cdn.example.com/epicon/hi.vtt", "lang": "Hindi"}]})G26";
static const char* kEpiconSeriesPage = R"G26(<html><body>
<a ct-tray-url="tv-shows/1-of-something/season-1/ep-1">Ep 1</a>
<a ct-tray-url="tv-shows/1-of-something/season-1/ep-2">Ep 2</a>
</body></html>)G26";

// ---- Noice ----
static std::string noice_page(const char* content_json) {
    return std::string("<html><head></head><body><script id=\"__NEXT_DATA__\" type=\"application/json\">"
                       "{\"props\": {\"pageProps\": {\"contentDetails\": ") +
           content_json + "}}}</script></body></html>";
}
static const char* kNoiceContent = R"G26({"id": "7694bb04-ff0f-40fa-a60b-5b39f29584b2", "title": "Eps 1. Belajar dari Wishnutama: Kreatif Bukan Followers! (bersama Wishnutama)", "description": "Noice desc", "htmlDescription": "<p>HTML desc</p>", "image": "https://images.noiceid.cc/catalog/content-1668496302560", "createdAt": "2022-11-15T10:00:00Z", "publishedAt": "2022-11-15T10:00:00Z", "updatedAt": "2022-11-21T10:00:00Z", "duration": 3567, "genres": [{"name": "Bisnis dan Keuangan"}], "seasonName": "Season 1", "seasonNumber": 1, "catalog": {"title": "Noice Space Talks", "id": "9dab1024-5b92-4265-ae1c-63da87359832"}, "catalogId": "9dab1024-5b92-4265-ae1c-63da87359832", "rawContentUrl": "https://cdn.example.com/noice/audio.mp3", "meta": {"aggregations": {"likes": 100, "dislikes": 2, "comments": 5, "followers": 1000}}})G26";
static std::string noice_content_m3u8() {
    std::string s = kNoiceContent;
    const std::string old_url = "https://cdn.example.com/noice/audio.mp3";
    size_t p = s.find(old_url);
    s.replace(p, old_url.size(), "https://cdn.example.com/noice/master.m3u8");
    return s;
}
static std::string noice_content_url() {
    std::string s = kNoiceContent;
    size_t p = s.find("\"rawContentUrl\"");
    s.replace(p, 15, "\"url\"");
    const std::string old_url = "https://cdn.example.com/noice/audio.mp3";
    size_t q = s.find(old_url);
    s.replace(q, old_url.size(), "https://cdn.example.com/noice/audio2.mp3");
    return s;
}

// ---- Fptplay ----
static const char* kFptPage = R"G26(<html><head>
<meta property="og:title" content="OG FPT title">
<meta property="og:description" content="OG FPT desc">
</head><body>
<h4 class="mb-1 text-2xl text-white">Nhân Duyên Đại Nhân Xin Dừng Bước</h4>
<p title="Tập 1A" class="epi-title active">Tập 1A</p>
<p class="overflow-hidden">FPT desc</p>
</body></html>)G26";
static const char* kFptPage3 = R"G26(<html><head>
<meta property="og:title" content="OG FPT title 3">
<meta property="og:description" content="OG FPT desc 3">
</head><body>
<h4 class="mb-1 text-2xl text-white">Má Tôi Là Đại Gia</h4>
<p title="Tập 3" class="epi-title active">Tập 3</p>
<p class="overflow-hidden">FPT desc 3</p>
</body></html>)G26";
static const char* kFptPageNoTitle = R"G26(<html><head>
<meta property="og:title" content="OG FPT title 2">
<meta property="og:description" content="OG FPT desc 2">
</head><body>
<p class="overflow-hidden">FPT desc 2</p>
</body></html>)G26";
static const char* kFptApiJson = R"G26({"data": {"url": "https://cdn.example.com/fpt/master.m3u8"}})G26";

// ---- LiTV ----
static std::string litv_page(const char* page_props_json) {
    return std::string("<html><head></head><body><script id=\"__NEXT_DATA__\" type=\"application/json\">"
                       "{\"props\": {\"pageProps\": ") +
           page_props_json + "}}</script></body></html>";
}
static const char* kLitvProgram = R"G26({"content_id": "VOD00041610", "series_id": "S1", "content_type": "drama", "title": "花千骨", "secondary_mark": "第1集", "description": "LiTV desc", "picture": "litv/thumb.jpg", "genres": [{"name": "奇幻"}, {"name": "愛情"}], "episode": 1, "assets": [{"asset_id": "A123"}]})G26";
static std::string litv_program_playlist() {
    return std::string("{\"programInformation\": ") + kLitvProgram +
           R"G26(, "seriesTree": {"content_id": "VOD00041606", "title": "花千骨", "seasons": [{"episodes": [{"content_id": "VOD00041610"}, {"content_id": "VOD00041611"}]}]}})G26";
}
static const char* kLitvProgramLive = R"G26({"content_id": "LIVE001", "series_id": "", "content_type": "live", "title": "Live Channel", "description": "Live desc", "picture": "litv/live.jpg", "genres": [], "episode": 0})G26";
static const char* kLitvApiJson = R"G26({"result": {"AssetURLs": ["https://cdn.example.com/litv/master.m3u8"]}})G26";

// ---- Nest ----
static const char* kNestCamerasJson = R"G26({"items": [{"uuid": "uuid-123", "live_stream_host": "stream.example.com", "nexus_api_nest_domain_host": "thumb.example.com", "title": "Outside Front", "name": "Outside", "where": "Los Angeles", "description": "Nest desc", "timezone": "America/Los_Angeles", "is_public": true}]})G26";
static const char* kNestClipJson = R"G26({"items": [{"title": "Shootout at Veterans Boulevard at Fleur De Lis Drive", "thumbnail_url": "https://clips.dropcam.com/34e0432adc3c46a98529443d8ad5aa76.jpg", "download_url": "https://clips.dropcam.com/34e0432adc3c46a98529443d8ad5aa76.mp4", "start_time": 1692262897.191}]})G26";

// ---- Mirrativ ----
static const char* kMirrativPage = R"G26(<html><head><meta property="og:title" content="Mirrativ live title"><title>Mirrativ live title - Mirrativ</title></head><body></body></html>)G26";
static const char* kMirrativPageArchive = R"G26(<html><head><title>Archive title - Mirrativ</title></head><body></body></html>)G26";
static const char* kMirrativLiveJson = R"G26({"status": {}, "is_live": true, "is_archive": false, "archive_url_hls": null, "streaming_url_hls": "https://cdn.example.com/mirrativ/master.m3u8", "title": "API live title", "description": "Mirrativ desc", "image_url": "https://cdn.example.com/mirrativ/thumb.jpg", "owner": {"name": "Test User", "user_id": "118572165"}, "started_at": 1646229192, "created_at": 1646229167, "ended_at": null, "total_viewer_num": 1241})G26";
static const char* kMirrativArchiveJson = R"G26({"status": {}, "is_live": false, "is_archive": true, "archive_url_hls": "https://cdn.example.com/mirrativ/master.m3u8", "streaming_url_hls": null, "title": "Archive title", "description": "Mirrativ desc", "image_url": "https://cdn.example.com/mirrativ/thumb.jpg", "owner": {"name": "Test User", "user_id": "118572165"}, "started_at": 1646229000, "created_at": 1646229167, "ended_at": 1646232600, "total_viewer_num": 1241})G26";
static const char* kMirrativUserProfileJson = R"G26({"name": "Test User", "description": "User desc"})G26";
static const char* kMirrativHistoryP1Json = R"G26({"lives": [{"live_id": "LIVEARCH1", "title": "Archive 1", "is_archive": true, "is_live": false}, {"live_id": "LIVELIVE1", "title": "Live 1", "is_archive": false, "is_live": true}, {"live_id": "LIVEGONE1", "title": "Gone 1", "is_archive": false, "is_live": false}], "next_page": 2})G26";
static const char* kMirrativHistoryP2Json = R"G26({"lives": [{"live_id": "LIVEARCH2", "title": "Archive 2", "is_archive": true, "is_live": false}], "next_page": null})G26";
static const char* kMirrativErrorJson = R"G26({"status": {"error": "Live not found"}})G26";

// ---- HiDive ----
static const char* kHidiveSettingsJson = R"G26({"restrictionReason": "None", "renditions": {"en_1080p_HD": {"bitrates": {"hls": "https://cdn.example.com/hidive/master.m3u8"}, "ccFiles": [[0, "English", "https://cdn.example.com/hidive/en.vtt"], [1, "English SDH", "https://cdn.example.com/hidive/en-sdh.vtt"]]}, "en_720p_HD": {"bitrates": {"hls": "https://cdn.example.com/hidive/master.m3u8"}}, "ja_1080p_HD": {"bitrates": {"hls": "https://cdn.example.com/hidive/master2.m3u8"}}}})G26";
static const char* kHidiveSettingsGeoJson = R"G26({"restrictionReason": "RegionRestricted", "renditions": {}})G26";
static const char* kHidiveSettingsErrJson = R"G26({"restrictionReason": "SomeReason", "renditions": {}})G26";

// ---- NZHerald ----
static const char* kNzhPageEmbed = R"G26(<html><body><iframe src="http://players.brightcove.net/1308227299001/S1BXZn8t_default/index.html?videoId=6261791733001"></iframe></body></html>)G26";
static const char* kNzhPageEmbedUrl = R"G26(<html><body><script>var x = {"embedUrl": "http://players.brightcove.net/1308227299001/S1BXZn8t_default/index.html?videoId=6261791733002"};</script></body></html>)G26";
static const char* kNzhPageFusionVideo = R"G26(<html><body><script>Fusion.globalContent = {"video": {"brightcoveId": "6312191736112"}};</script></body></html>)G26";
static const char* kNzhPageFusionCustom = R"G26(<html><body><script>Fusion.globalContent = {"customVideo": {"embed": {"id": "CUST123"}}};</script></body></html>)G26";
static const char* kNzhPageFusionNoVideo = R"G26(<html><body><script>Fusion.globalContent = {"customVideo": {"embed": {"id": "CUST999"}}};</script></body></html>)G26";
static const char* kNzhApiCustomJson = R"G26({"brightcoveId": "6315123873112"})G26";

// ---- Gaia ----
static const char* kGaiaPathinfoJson = R"G26({"id": 12345})G26";
static const char* kGaiaNodeJson = R"G26({"title": "Connecting with Universal Consciousness", "created": 1447707266, "feature": {"nid": 89356, "duration": 936}, "preview": {"nid": 89351, "duration": 53}, "fields": {"body": [{"value": "Gaia desc"}], "teaser": [{"value": "Gaia teaser"}], "season": [{"value": "2"}], "series_nid": [{"nid": "777"}], "episode": [{"value": "5"}]}, "fivestar": {"up_count": {"value": 10}, "down_count": {"value": 3}}, "comment_count": 7, "series": {"title": "Gaia Series"}})G26";
static const char* kGaiaMediaJson = R"G26({"mediaUrls": {"bcHLS": "https://cdn.example.com/gaia/master.m3u8"}, "textTracks": {"captions": {"en": "https://cdn.example.com/gaia/en.vtt"}, "subtitles": {"es": "https://cdn.example.com/gaia/es.vtt"}}})G26";
static const char* kGaiaPathinfoTeaserJson = R"G26({"id": 12346})G26";
static const char* kGaiaNodeTeaserJson = R"G26({"title": "Teaser Video", "created": 1447707300, "feature": {"nid": 89360, "duration": 120}, "fields": {"teaser": [{"value": "Teaser only desc"}]}, "comment_count": 0})G26";
static const char* kGaiaMediaTeaserJson = R"G26({"mediaUrls": {"bcHLS": "https://cdn.example.com/gaia/master.m3u8"}, "textTracks": {}})G26";

// ---- Mojevideo ----
static const char* kMojePage = R"G26(<html><head>
<meta property="og:title" content="Chlapci dobetónovali sme, máme hotovo!">
<meta property="og:description" content="Moje desc">
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "Chlapci dobetónovali sme, máme hotovo!", "description": "Moje desc", "thumbnailUrl": "https://fs5.mojevideo.sk/imgfb/250236.jpg", "duration": "PT21S", "uploadDate": "2023-09-19T12:00:00Z", "author": {"@type": "Person", "name": "Moje User"}, "interactionStatistic": [{"@type": "InteractionCounter", "interactionType": "https://schema.org/LikeAction", "userInteractionCount": "123"}, {"@type": "InteractionCounter", "interactionType": "https://schema.org/DislikeAction", "userInteractionCount": "4"}, {"@type": "InteractionCounter", "interactionType": "https://schema.org/WatchAction", "userInteractionCount": "5678"}, {"@type": "InteractionCounter", "interactionType": "https://schema.org/CommentAction", "userInteractionCount": "9"}]}</script>
</head><body><script>
var vId = 123456;
var vEx = "1699999999";
var vHash = ['hash1', 'hash2', 'hash3', 'hash4', 'hash5'];
</script></body></html>)G26";
static const char* kMojePageHex = R"G26(<html><head>
<meta property="og:title" content="BAND-MAID - onset (Instrumental) Live - Zepp Tokyo (Full HD)">
<meta property="og:description" content="Band desc">
</head><body><script>
var vEx = "1699999999";
var vHash = ['h1', 'h2'];
</script></body></html>)G26";

// ---- EroProfile ----
static const char* kEroPage = R"G26(<html><head><title>sexy babe softcore - EroProfile</title></head><body>
<h1>sexy babe softcore</h1>
<script>glbUpdViews('','3733775');</script>
<video poster="https://cdn.example.com/ero/thumb.jpg" controls>
<source src="https://cdn.example.com/ero/video.m4v" type="video/mp4">
</video>
</body></html>)G26";
static const char* kEroPageLogin = R"G26(<html><body><p>You must be logged in to view this video.</p></body></html>)G26";
static const char* kEroAlbumP1 = R"G26(<html><head><title>Album: BBW 2 - EroProfile</title></head><body>
<a href="/m/videos/view/video-one">Video One</a>
<a href="/m/videos/view/video-two">Video Two</a>
<a href="/m/videos/album/BBW-2-893?pnum=2">2</a>
<a href="/m/videos/album/BBW-2-893?pnum=3">3</a>
</body></html>)G26";
static const char* kEroAlbumP2 = R"G26(<html><body>
<a href="/m/videos/view/video-three">Video Three</a>
<a href="/m/videos/album/BBW-2-893?pnum=2">2</a>
<a href="/m/videos/album/BBW-2-893?pnum=3">3</a>
</body></html>)G26";
static const char* kEroAlbumP3 = R"G26(<html><body>
<a href="/m/videos/view/video-four">Video Four</a>
<a href="/m/videos/album/BBW-2-893?pnum=2">2</a>
<a href="/m/videos/album/BBW-2-893?pnum=3">3</a>
</body></html>)G26";

// ---- StreamCZ ----
static const char* kStreamGqlJson = R"G26({"data": {"episode": {"id": "57953890", "spl": "https://cdn.example.com/stream/abc/", "urlName": "57953890", "name": "Bůh", "perex": "Stream desc", "duration": 1369.6, "views": 12345}}})G26";
static const char* kStreamGql2Json = R"G26({"data": {"episode": {"id": "64087937", "spl": "https://cdn.example.com/stream/def/", "urlName": "64087937", "name": "Kdo to mluví?", "perex": "Stream desc 2", "duration": 50.2, "views": 999}}})G26";
static const char* kStreamSplJson = R"G26({"data": {"http_stream": {"qualities": {"360p": {"url": "https://cdn.example.com/stream/360p.ts", "bandwidth": 800000, "duration": 1369600, "resolution": [640, 360], "codec": "avc1.4d401e,mp4a.40.2"}}}, "mp4": {"720p": {"url": "videos/720p.mp4", "bandwidth": 2500000, "duration": 1369600, "resolution": [1280, 720], "codec": "avc1.64001f,mp4a.40.2"}}, "subtitles": {"en": {"language": "en", "urls": {"srt": "subtitles/en.srt"}}}}})G26";
static const char* kStreamSplRedirectJson = R"G26({"Location": "https://cdn.example.com/stream/def/spl2,3b"})G26";

// ---- NHL ----
static std::string nhl_video_json(const char* video_id, const char* title) {
    return std::string(R"G26({"type": "video", "id": )G26") + video_id + R"G26(, "title": ")G26" + title +
           R"G26(", "description": "NHL desc", "date": "2016-04-22T01:30:00Z", "duration": "PT2M30S", "playbacks": [{"name": "http-720p", "url": "https://cdn.example.com/nhl/video_2500k.mp4", "width": 1280, "height": 720}, {"name": "hls", "url": "https://cdn.example.com/nhl/master.m3u8"}], "image": {"cuts": {"a": {"src": "https://cdn.example.com/nhl/thumb1.jpg", "width": 640, "height": 360}, "b": {"src": "https://cdn.example.com/nhl/thumb2.jpg", "width": 1280, "height": 720}}}})G26";
}
static std::string nhl_article_json(const char* video_id, const char* title) {
    return std::string(R"G26({"type": "article", "id": 278258934, "title": "Article title", "media": {"video": )G26") +
           nhl_video_json(video_id, title) + "}}";
}
static std::string nhl_videos_json() {
    return std::string(R"G26({"type": "article", "id": 278258935, "title": "Videos article", "media": {"videos": [)G26") +
           nhl_video_json("40784404", "First video") + ", " +
           nhl_video_json("40784405", "Second video") + "]}}";
}

// ---- Rule34Video ----
static const char* kR34Page = R"G26(<html><head><title>Shot It-(mmd hmv)</title>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "JSON-LD title", "description": "https://discord.gg/aBqPrHSHvv", "thumbnailUrl": "https://rule34video.com/contents/videos_screenshots/3065000/3065157/preview.jpg", "duration": "PT5M47S", "uploadDate": "2021-12-19T00:00:00Z", "author": {"@type": "Person", "name": "Sweet HMV"}, "interactionStatistic": [{"@type": "InteractionCounter", "interactionType": "https://schema.org/WatchAction", "userInteractionCount": "12345"}, {"@type": "InteractionCounter", "interactionType": "https://schema.org/LikeAction", "userInteractionCount": "678"}]}</script>
</head><body>
<a href="https://cdn.rule34video.com/videos/3065157/3065157-720p.mp4?download=true&x=1" class="dl">MP4 720p</a>
<a href="https://cdn.rule34video.com/videos/3065157/3065157-360p.mp4?download=true&x=1" class="dl">MP4 360p</a>
<script>var preview_url: 'https://rule34video.com/contents/videos_screenshots/3065000/3065157/preview.jpg';</script>
<div><i class="icon-clock"></i> <span>5:47</span></div>
<div><i class="icon-eye"></i> <span>12 345</span></div>
<div class="voters count">678</div>
<a href="#tab_comments">Comments (42)</a>
<div class="col"><div class="label">Categories:</div><div class="item">3D</div><div class="item">MMD</div><div class="item">iwara</div></div>
<div class="col"><div class="label">Artist:</div><div class="item">WildeerStudio</div></div>
<div class="col"><div class="label">Uploaded By:</div><a class="name" href="https://rule34video.com/members/22119/">Sweet HMV</a></div>
<a class="tag_item" href="https://rule34video.com/tags/123/">mmd</a>
<a class="tag_item" href="https://rule34video.com/tags/456/">hmv</a>
</body></html>)G26";

// Fake JWTs with exp = now + 3600 (the oracle fabricates the same shape;
// tokens never leave the test).
static std::string b64url(const std::string& s) {
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string out;
    for (size_t i = 0; i < s.size(); i += 3) {
        size_t n = std::min<size_t>(3, s.size() - i);
        int v = (unsigned char)s[i] << 16;
        if (n > 1) v |= (unsigned char)s[i + 1] << 8;
        if (n > 2) v |= (unsigned char)s[i + 2];
        out += t[(v >> 18) & 63];
        out += t[(v >> 12) & 63];
        if (n > 1) out += t[(v >> 6) & 63];
        if (n > 2) out += t[v & 63];
    }
    return out;
}
static std::string mtv_jwt(bool with_methods) {
    long exp = (long)std::time(nullptr) + 3600;
    std::string payload = "{\"exp\": " + std::to_string(exp) +
                          (with_methods ? ", \"accessMethods\": [\"x\"]" : "") + "}";
    return b64url("{\"alg\":\"HS256\",\"typ\":\"JWT\"}") + "." + b64url(payload) + ".fakesig";
}
static std::string mtv_access_json() {
    return "{\"applicationAccessToken\": \"" + mtv_jwt(true) +
           "\", \"deviceRefreshToken\": \"" + mtv_jwt(false) + "\"}";
}
static std::string mtv_media_json() {
    return "{\"mediaToken\": \"" + mtv_jwt(false) + "\"}";
}

static bool starts_with(const std::string& s, const std::string& prefix) {
    return s.rfind(prefix, 0) == 0;
}
static bool contains(const std::string& s, const std::string& sub) {
    return s.find(sub) != std::string::npos;
}

static ExtractContext ctx_for(const Value& params = Value::object({})) {
    WebpageFetcher fetch = [](const FetchRequest& req) -> std::optional<FetchResult> {
        std::string url = req.url;
        if (auto h = url.find('#'); h != std::string::npos) url = url.substr(0, h);
        if (!req.query.empty()) {
            url += (url.find('?') == std::string::npos) ? "?" : "&";
            bool first = true;
            for (const auto& [k, v] : req.query) {
                if (!first) url += "&";
                first = false;
                url += k + "=" + v;
            }
        }
        // MTV services
        if (starts_with(url, "https://www.cc.com/video-clips/abc123"))
            return FetchResult{mtv_page(false), url};
        if (starts_with(url, "https://www.cc.com/video-clips/auth99"))
            return FetchResult{mtv_page(true), url};
        if (starts_with(url, "https://www.vh1.com/video-clips/def456"))
            return FetchResult{mtv_page(false), url};
        if (starts_with(url, "https://www.nick.com/episodes/ghi789"))
            return FetchResult{mtv_page(false), url};
        if (starts_with(url, "https://southpark.cc.com/video-clips/d7wr06"))
            return FetchResult{mtv_page(false), url};
        if (starts_with(url, "https://southpark.cc.com/es/episodios/er4a32"))
            return FetchResult{mtv_page(false), url};
        if (starts_with(url, "https://www.southpark.de/en/video-clips/ct46op"))
            return FetchResult{mtv_page(false), url};
        if (starts_with(url, "https://www.southpark.lat/en/video-clips/ct46op"))
            return FetchResult{mtv_page(false), url};
        if (starts_with(url, "https://www.southparkstudios.nu/episodes/y3uvvc"))
            return FetchResult{mtv_page(false), url};
        if (starts_with(url, "https://www.southparkstudios.com.br/video-clips/3vifo0"))
            return FetchResult{mtv_page(false), url};
        if (starts_with(url, "https://www.southparkstudios.co.uk/video-clips/8kabfr"))
            return FetchResult{mtv_page(false), url};
        if (starts_with(url, "https://api.mtvnservices.com/video/cc123"))
            return FetchResult{kMtvServiceHls, url};
        if (starts_with(url, "https://auth.mtvnservices.com/accessToken"))
            return FetchResult{mtv_access_json(), url};
        if (starts_with(url, "https://auth.mtvnservices.com/mediaToken"))
            return FetchResult{mtv_media_json(), url};
        if (starts_with(url, "https://cdn.example.com/mtv/master.m3u8"))
            return FetchResult{kM3u8Master, url};
        if (starts_with(url, "https://cdn.example.com/mtv/manifest.mpd"))
            return FetchResult{kMpd, url};
        // OnDemandChina
        if (starts_with(url, "https://www.ondemandchina.com/en/watch/together-against-covid-19/ep-1"))
            return FetchResult{kOdcPage, url};
        if (starts_with(url, "https://odc-graphql.odkmedia.io/graphql"))
            return FetchResult{kOdcEpisodeJson, url};
        if (starts_with(url, "https://odkmedia.io/odc/api/v2/playback/264394/"))
            return FetchResult{kOdcPlaybackJson, url};
        // PokerGo
        if (starts_with(url, "https://api.pokergo.com/v2/properties/1dfb3940-7d53-4980-b0b0-f28b369a000d/videos/2a70ec4e"))
            return FetchResult{kPokerGoVideoJson, url};
        if (starts_with(url, "https://api.pokergo.com/v2/properties/1dfb3940-7d53-4980-b0b0-f28b369a000d/collections/19ffe481"))
            return FetchResult{kPokerGoCollectionJson, url};
        // CBSSports
        if (starts_with(url, "https://www.cbssports.com/api/content/video/"))
            return FetchResult{contains(url, "4f1265cb") ? kCbsVideo247Json : kCbsVideoJson, url};
        if (starts_with(url, "https://www.cbssports.com/college-football/video/cover-3"))
            return FetchResult{kCbsPage, url};
        if (starts_with(url, "https://247sports.com/Video/2021-QB-Jake-Garcia"))
            return FetchResult{kCbsPage247, url};
        // R7
        if (starts_with(url, "http://player-api.r7.com/video/i/54e7050b0cf2ff57e0279389"))
            return FetchResult{kR7VideoJson, url};
        if (starts_with(url, "http://player-api.r7.com/video/i/54e7050b0cf2ff57e027938a"))
            return FetchResult{kR7VideoMediaJson, url};
        if (starts_with(url, "http://tv.r7.com/record-play/balanco-geral/videos/"))
            return FetchResult{kR7ArticlePage, url};
        if (starts_with(url, "https://cdn.example.com/r7/media.m3u8"))
            return FetchResult{kM3u8Media, url};
        // Laracasts (episode branch first: the series URL is its prefix)
        if (starts_with(url, "https://laracasts.com/series/30-days-to-learn-laravel-11/episodes/1"))
            return FetchResult{laracasts_ep_page(), url};
        if (starts_with(url, "https://laracasts.com/series/30-days-to-learn-laravel-11"))
            return FetchResult{laracasts_series_page(), url};
        // Joj
        if (starts_with(url, "https://media.joj.sk/embed/a388ec4c-6019-4a4a-9312-b1bee194e932"))
            return FetchResult{kJojPage, url};
        if (starts_with(url, "https://media.joj.sk/embed/b388ec4c-6019-4a4a-9312-b1bee194e933"))
            return FetchResult{kJojPageXml, url};
        if (starts_with(url, "https://media.joj.sk/services/Video.php?clip=b388ec4c"))
            return FetchResult{kJojXml, url};
        // NOSNL
        if (starts_with(url, "https://nos.nl/artikel/2440409-"))
            return FetchResult{nosnl_page(nosnl_data_2().c_str()), url};
        if (starts_with(url, "https://nos.nl/video/2452718-"))
            return FetchResult{nosnl_page(nosnl_data_video().c_str()), url};
        if (starts_with(url, "https://nos.nl/artikel/2440789-"))
            return FetchResult{nosnl_page(nosnl_data_audio().c_str()), url};
        // SkyNewsArabia
        if (starts_with(url, "http://api.skynewsarabia.com/web/rest/v2/video/794902.json"))
            return FetchResult{kSnaVideoJson, url};
        if (starts_with(url, "http://api.skynewsarabia.com/web/rest/v2/article/794549.json"))
            return FetchResult{kSnaArticleVideoJson, url};
        if (starts_with(url, "http://api.skynewsarabia.com/web/rest/v2/article/794844.json"))
            return FetchResult{sna_article_list_json(), url};
        // Epicon
        if (starts_with(url, "https://www.epicon.in/documentaries/air-battle-of-srinagar"))
            return FetchResult{kEpiconPage, url};
        if (starts_with(url, "https://www.epicon.in/ajaxplayer/"))
            return FetchResult{kEpiconAjaxJson, url};
        if (starts_with(url, "https://www.epicon.in/tv-shows/1-of-something"))
            return FetchResult{kEpiconSeriesPage, url};
        // Noice
        if (starts_with(url, "https://open.noice.id/content/7694bb04"))
            return FetchResult{noice_page(kNoiceContent), url};
        if (starts_with(url, "https://open.noice.id/content/8694bb04"))
            return FetchResult{noice_page(noice_content_m3u8().c_str()), url};
        if (starts_with(url, "https://open.noice.id/content/9694bb04"))
            return FetchResult{noice_page(noice_content_url().c_str()), url};
        // Fptplay
        if (starts_with(url, "https://fptplay.vn/xem-video/nhan-duyen-dai-nhan-xin-dung-buoc-621a123016f369ebbde55945"))
            return FetchResult{kFptPage, url};
        if (starts_with(url, "https://fptplay.vn/xem-video/ma-toi-la-dai-gia-61f3aa8a6b3b1d2e73c60eb5/tap-3"))
            return FetchResult{kFptPage3, url};
        if (starts_with(url, "https://fptplay.vn/xem-video/no-title-61f3aa8a6b3b1d2e73c60ec/tap-4"))
            return FetchResult{kFptPageNoTitle, url};
        if (starts_with(url, "https://api.fptplay.net/api/v6.2_w/stream/vod/"))
            return FetchResult{kFptApiJson, url};
        // LiTV
        if (starts_with(url, "https://www.litv.tv/drama/watch/VOD00041610"))
            return FetchResult{litv_page((std::string("{\"programInformation\": ") + kLitvProgram + "}").c_str()), url};
        if (starts_with(url, "https://www.litv.tv/drama/watch/VOD00041606"))
            return FetchResult{litv_page(litv_program_playlist().c_str()), url};
        if (starts_with(url, "https://www.litv.tv/live/watch/LIVE001"))
            return FetchResult{litv_page((std::string("{\"programInformation\": ") + kLitvProgramLive + "}").c_str()), url};
        if (starts_with(url, "https://www.litv.tv/api/get-urls-no-auth"))
            return FetchResult{kLitvApiJson, url};
        // Nest
        if (starts_with(url, "https://video.nest.com/api/dropcam/cameras.get_by_public_token"))
            return FetchResult{kNestCamerasJson, url};
        if (starts_with(url, "https://video.nest.com/api/dropcam/videos.get_by_filename"))
            return FetchResult{kNestClipJson, url};
        // Nest HLS carries ?public=... so it misses the .m3u8 suffix check.
        if (starts_with(url, "https://stream.example.com/"))
            return FetchResult{kM3u8Master, url};
        // Mirrativ
        if (starts_with(url, "https://www.mirrativ.com/live/UQomuS7EMgHoxRHjEhNiHw"))
            return FetchResult{kMirrativPage, url};
        if (starts_with(url, "https://www.mirrativ.com/live/POxyuG1KmW2982lqlDTuPw"))
            return FetchResult{kMirrativPageArchive, url};
        if (starts_with(url, "https://www.mirrativ.com/live/ERRLIVE123"))
            return FetchResult{kMirrativPage, url};
        if (starts_with(url, "https://www.mirrativ.com/api/live/live?live_id=ERRLIVE123"))
            return FetchResult{kMirrativErrorJson, url};
        if (starts_with(url, "https://www.mirrativ.com/api/live/live?live_id=UQomuS7EMgHoxRHjEhNiHw"))
            return FetchResult{kMirrativLiveJson, url};
        if (starts_with(url, "https://www.mirrativ.com/api/live/live?live_id=POxyuG1KmW2982lqlDTuPw"))
            return FetchResult{kMirrativArchiveJson, url};
        if (starts_with(url, "https://www.mirrativ.com/api/user/profile?user_id=110943130"))
            return FetchResult{kMirrativUserProfileJson, url};
        if (starts_with(url, "https://www.mirrativ.com/api/live/live_history?user_id=110943130&page=1"))
            return FetchResult{kMirrativHistoryP1Json, url};
        if (starts_with(url, "https://www.mirrativ.com/api/live/live_history?user_id=110943130&page=2"))
            return FetchResult{kMirrativHistoryP2Json, url};
        // HiDive (POST body carries Title/Key; geo/error variants differ there)
        if (starts_with(url, "https://www.hidive.com/play/settings")) {
            std::string body = req.data.value_or("");
            if (body.find("geo-show") != std::string::npos)
                return FetchResult{kHidiveSettingsGeoJson, url};
            if (body.find("err-show") != std::string::npos)
                return FetchResult{kHidiveSettingsErrJson, url};
            return FetchResult{kHidiveSettingsJson, url};
        }
        // NZHerald
        if (starts_with(url, "https://www.nzherald.co.nz/travel/pencarrow-coastal-trail/HDVTPJEPP46HJ2UEMK4EGD2DFI/"))
            return FetchResult{kNzhPageEmbed, url};
        if (starts_with(url, "https://www.nzherald.co.nz/travel/other-trail/HDVTPJEPP46HJ2UEMK4EGD2DFJ/"))
            return FetchResult{kNzhPageEmbedUrl, url};
        if (starts_with(url, "https://www.nzherald.co.nz/nz/queen-elizabeth-death-nz-public-holiday-announced-for-september-26/CEOPBSXO2JDCLNK3H7E3BIE2FA/"))
            return FetchResult{kNzhPageFusionVideo, url};
        if (starts_with(url, "https://www.nzherald.co.nz/nz/politics/reserve-bank-rejects-political-criticisms-stands-by-review/2JO5Q4WLZRCBBNWTLACZMOP4RA/"))
            return FetchResult{kNzhPageFusionCustom, url};
        if (starts_with(url, "https://www.nzherald.co.nz/nz/no-video-here/AAAAAAAAAAAAAAAAAAAAAAAA/"))
            return FetchResult{kNzhPageFusionNoVideo, url};
        if (starts_with(url, "https://www.nzherald.co.nz/pf/api/v3/content/fetch/full-content-by-id")) {
            if (url.find("CUST999") != std::string::npos)
                return FetchResult{"{}", url};
            return FetchResult{kNzhApiCustomJson, url};
        }
        // Gaia (the test fetcher appends query params raw, not %-encoded)
        if (starts_with(url, "https://brooklyn.gaia.com/pathinfo?path=video/connecting-universal-consciousness"))
            return FetchResult{kGaiaPathinfoJson, url};
        if (starts_with(url, "https://brooklyn.gaia.com/pathinfo?path=video/teaser-video"))
            return FetchResult{kGaiaPathinfoTeaserJson, url};
        if (starts_with(url, "https://brooklyn.gaia.com/node/12345"))
            return FetchResult{kGaiaNodeJson, url};
        if (starts_with(url, "https://brooklyn.gaia.com/node/12346"))
            return FetchResult{kGaiaNodeTeaserJson, url};
        if (starts_with(url, "https://brooklyn.gaia.com/media/89356"))
            return FetchResult{kGaiaMediaJson, url};
        if (starts_with(url, "https://brooklyn.gaia.com/media/89351"))
            return FetchResult{kGaiaMediaJson, url};
        if (starts_with(url, "https://brooklyn.gaia.com/media/89360"))
            return FetchResult{kGaiaMediaTeaserJson, url};
        // Mojevideo
        if (starts_with(url, "https://www.mojevideo.sk/video/3d17c/chlapci_dobetonovali_sme_mame_hotovo.html"))
            return FetchResult{kMojePage, url};
        if (starts_with(url, "https://www.mojevideo.sk/video/2feb2/band_maid_onset_"))
            return FetchResult{kMojePageHex, url};
        // EroProfile
        if (starts_with(url, "http://www.eroprofile.com/m/videos/view/sexy-babe-softcore"))
            return FetchResult{kEroPage, url};
        if (starts_with(url, "http://www.eroprofile.com/m/videos/view/login-required-video"))
            return FetchResult{kEroPageLogin, url};
        if (starts_with(url, "https://www.eroprofile.com/m/videos/album/BBW-2-893?pnum=2"))
            return FetchResult{kEroAlbumP2, url};
        if (starts_with(url, "https://www.eroprofile.com/m/videos/album/BBW-2-893?pnum=3"))
            return FetchResult{kEroAlbumP3, url};
        if (starts_with(url, "https://www.eroprofile.com/m/videos/album/BBW-2-893"))
            return FetchResult{kEroAlbumP1, url};
        // StreamCZ
        if (starts_with(url, "https://www.televizeseznam.cz/api/graphql")) {
            std::string body = req.data.value_or("");
            if (body.find("64087937") != std::string::npos)
                return FetchResult{kStreamGql2Json, url};
            return FetchResult{kStreamGqlJson, url};
        }
        if (starts_with(url, "https://cdn.example.com/stream/abc/spl2,3"))
            return FetchResult{kStreamSplJson, url};
        if (starts_with(url, "https://cdn.example.com/stream/def/spl2,3b"))
            return FetchResult{kStreamSplJson, url};
        if (starts_with(url, "https://cdn.example.com/stream/def/spl2,3"))
            return FetchResult{kStreamSplRedirectJson, url};
        // NHL
        if (starts_with(url, "https://nhl.bamcontent.com/nhl/id/v1/43663503/details/web-v1.json"))
            return FetchResult{nhl_video_json("43663503", "Anisimov cleans up mess"), url};
        if (starts_with(url, "https://nhl.bamcontent.com/nhl/id/v1/278258934/details/web-v1.json"))
            return FetchResult{nhl_article_json("40784403", "Wideman suspended by NHL"), url};
        if (starts_with(url, "https://nhl.bamcontent.com/nhl/id/v1/278258935/details/web-v1.json"))
            return FetchResult{nhl_videos_json(), url};
        if (starts_with(url, "https://nhl.bamcontent.com/wch/id/v1/44983703/details/web-v1.json"))
            return FetchResult{nhl_video_json("44983703", "WCH video"), url};
        // Rule34Video
        if (starts_with(url, "https://rule34video.com/video/3065157/shot-it-mmd-hmv/"))
            return FetchResult{kR34Page, url};
        // Generic cdn fallbacks
        if (starts_with(url, "https://cdn.example.com/")) {
            if (url.size() >= 5 && url.compare(url.size() - 5, 5, ".m3u8") == 0)
                return FetchResult{kM3u8Master, url};
            if (url.size() >= 4 && url.compare(url.size() - 4, 4, ".mpd") == 0)
                return FetchResult{kMpd, url};
            return FetchResult{"", url};
        }
        if (url.size() >= 5 && url.compare(url.size() - 5, 5, ".m3u8") == 0)
            return FetchResult{kM3u8Master, url};
        if (url.size() >= 4 && url.compare(url.size() - 4, 4, ".mpd") == 0)
            return FetchResult{kMpd, url};
        return std::nullopt;
    };
    return make_context(fetch, params);
}

static const Value* getf(const Value& v, const char* key) { return v.find(key); }
static std::string strf(const Value& v, const char* key) {
    const Value* f = v.find(key);
    return (f && f->is_string()) ? f->as_string() : std::string();
}
static double numf(const Value& v, const char* key) {
    const Value* f = v.find(key);
    return (f && f->is_number()) ? f->as_number() : -1;
}
static int boolf(const Value& v, const char* key) {
    const Value* f = v.find(key);
    if (!f) return -1;
    if (f->is_bool()) return f->as_bool() ? 1 : 0;
    return -1;
}
static size_t arr_size(const Value& v, const char* key) {
    const Value* f = v.find(key);
    return (f && f->is_array()) ? f->as_array().size() : 0;
}
static std::string arr_str(const Value& v, const char* key, size_t i) {
    const Value* f = v.find(key);
    if (!f || !f->is_array() || i >= f->as_array().size()) return std::string("\x01");
    const Value& e = f->as_array()[i];
    return e.is_string() ? e.as_string() : std::string("\x01");
}
static std::string fmt_id(const Value& info, size_t i) {
    const Value* f = getf(info, "formats");
    if (!f || !f->is_array() || i >= f->as_array().size()) return std::string("\x01");
    return strf(f->as_array()[i], "format_id");
}
static std::string fmt_url(const Value& info, size_t i) {
    const Value* f = getf(info, "formats");
    if (!f || !f->is_array() || i >= f->as_array().size()) return std::string("\x01");
    return strf(f->as_array()[i], "url");
}
static std::string fmt_str(const Value& info, size_t i, const char* key) {
    const Value* f = getf(info, "formats");
    if (!f || !f->is_array() || i >= f->as_array().size()) return std::string("\x01");
    return strf(f->as_array()[i], key);
}
static double fmt_num(const Value& info, size_t i, const char* key) {
    const Value* f = getf(info, "formats");
    if (!f || !f->is_array() || i >= f->as_array().size()) return -1;
    return numf(f->as_array()[i], key);
}
static std::string fmt_hdr(const Value& info, size_t i, const char* key) {
    const Value* f = getf(info, "formats");
    if (!f || !f->is_array() || i >= f->as_array().size()) return std::string("\x01");
    const Value* h = f->as_array()[i].find("http_headers");
    if (!h || !h->is_object()) return std::string("\x01");
    return strf(*h, key);
}
static std::string entry_str(const Value& info, size_t i, const char* key) {
    const Value* e = getf(info, "entries");
    if (!e || !e->is_array() || i >= e->as_array().size()) return std::string("\x01");
    return strf(e->as_array()[i], key);
}
static double entry_num(const Value& info, size_t i, const char* key) {
    const Value* e = getf(info, "entries");
    if (!e || !e->is_array() || i >= e->as_array().size()) return -1;
    return numf(e->as_array()[i], key);
}
static std::string entry_fmt_id(const Value& info, size_t i, size_t j) {
    const Value* e = getf(info, "entries");
    if (!e || !e->is_array() || i >= e->as_array().size()) return std::string("\x01");
    return fmt_id(e->as_array()[i], j);
}
static std::string entry_fmt_url(const Value& info, size_t i, size_t j) {
    const Value* e = getf(info, "entries");
    if (!e || !e->is_array() || i >= e->as_array().size()) return std::string("\x01");
    return fmt_url(e->as_array()[i], j);
}
static std::string thumb_url(const Value& info, size_t i) {
    const Value* f = getf(info, "thumbnails");
    if (!f || !f->is_array() || i >= f->as_array().size()) return std::string("\x01");
    return strf(f->as_array()[i], "url");
}
static double thumb_num(const Value& info, size_t i, const char* key) {
    const Value* f = getf(info, "thumbnails");
    if (!f || !f->is_array() || i >= f->as_array().size()) return -1;
    return numf(f->as_array()[i], key);
}
static std::string thumb_str(const Value& info, size_t i, const char* key) {
    const Value* f = getf(info, "thumbnails");
    if (!f || !f->is_array() || i >= f->as_array().size()) return std::string("\x01");
    return strf(f->as_array()[i], key);
}
static std::string entry_thumb_url(const Value& info, size_t i, size_t j) {
    const Value* e = getf(info, "entries");
    if (!e || !e->is_array() || i >= e->as_array().size()) return std::string("\x01");
    return thumb_url(e->as_array()[i], j);
}
static double entry_thumb_num(const Value& info, size_t i, size_t j, const char* key) {
    const Value* e = getf(info, "entries");
    if (!e || !e->is_array() || i >= e->as_array().size()) return -1;
    return thumb_num(e->as_array()[i], j, key);
}
static std::string subs_url(const Value& info, const char* lang, size_t i = 0) {
    const Value* f = getf(info, "subtitles");
    if (!f || !f->is_object()) return std::string("\x01");
    const Value* arr = f->find(lang);
    if (!arr || !arr->is_array() || i >= arr->as_array().size()) return std::string("\x01");
    return strf(arr->as_array()[i], "url");
}
static std::string subs_str(const Value& info, const char* lang, size_t i, const char* key) {
    const Value* f = getf(info, "subtitles");
    if (!f || !f->is_object()) return std::string("\x01");
    const Value* arr = f->find(lang);
    if (!arr || !arr->is_array() || i >= arr->as_array().size()) return std::string("\x01");
    return strf(arr->as_array()[i], key);
}
static bool subs_has(const Value& info, const char* key) {
    const Value* f = getf(info, "subtitles");
    return f && f->is_object() && f->find(key) != nullptr;
}

// All MTV-family cases share one fixture; only display_id differs.
static void check_mtv(const Value& info, const std::string& display_id) {
    CHECK_EQ(strf(info, "id"), "11111111-2222-3333-4444-555555555555");
    CHECK_EQ(strf(info, "display_id"), display_id);
    CHECK_EQ(strf(info, "title"), "Test Clip Title");
    CHECK_EQ(strf(info, "description"), "Full desc here");
    CHECK_EQ(strf(info, "channel"), "Comedy Central");
    CHECK_EQ(strf(info, "series"), "South Park");
    CHECK_NEAR(numf(info, "season_number"), 24, 0.001);
    CHECK_NEAR(numf(info, "episode_number"), 2, 0.001);
    CHECK_NEAR(numf(info, "duration"), 134.552, 0.001);
    CHECK_NEAR(numf(info, "timestamp"), 1615334400, 0.001);
    CHECK_NEAR(numf(info, "release_timestamp"), 1615352400, 0.001);
    CHECK_EQ(thumb_url(info, 0), "https://images.paramount.tech/uri/mgid:arc:imageassetref:cc.com:abc123?width=640");
    CHECK_EQ(arr_size(info, "formats"), 2);
    CHECK_EQ(fmt_id(info, 0), "hls-800");
    CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/mtv/low.m3u8");
    CHECK_EQ(fmt_id(info, 1), "hls-2500");
    CHECK_EQ(fmt_url(info, 1), "https://cdn.example.com/mtv/high.m3u8");
    CHECK(!subs_has(info, "en"));
}

int main() {
    auto ctx = ctx_for();

    {
        auto info = extract_url("https://www.cc.com/video-clips/abc123", ctx);
        check_mtv(info, "abc123");
    }
    {
        // authRequired path: JWT access/media token flow.
        auto info = extract_url("https://www.cc.com/video-clips/auth99", ctx);
        check_mtv(info, "auth99");
    }
    {
        auto info = extract_url("https://www.vh1.com/video-clips/def456", ctx);
        check_mtv(info, "def456");
    }
    {
        auto info = extract_url("https://www.nick.com/episodes/ghi789", ctx);
        check_mtv(info, "ghi789");
    }
    {
        auto info = extract_url("https://southpark.cc.com/video-clips/d7wr06/south-park-you-all-agreed-to-counseling", ctx);
        check_mtv(info, "d7wr06/south-park-you-all-agreed-to-counseling");
    }
    {
        auto info = extract_url("https://southpark.cc.com/es/episodios/er4a32/south-park-aumento-de-peso-4000-temporada-1-ep-2", ctx);
        check_mtv(info, "er4a32/south-park-aumento-de-peso-4000-temporada-1-ep-2");
    }
    {
        auto info = extract_url("https://www.southpark.de/en/video-clips/ct46op/south-park-tooth-fairy-cartman", ctx);
        check_mtv(info, "ct46op/south-park-tooth-fairy-cartman");
    }
    {
        auto info = extract_url("https://www.southpark.lat/en/video-clips/ct46op/south-park-tooth-fairy-cartman", ctx);
        check_mtv(info, "ct46op/south-park-tooth-fairy-cartman");
    }
    {
        auto info = extract_url("https://www.southparkstudios.nu/episodes/y3uvvc/south-park-grounded-vindaloop-season-18-ep-7", ctx);
        check_mtv(info, "y3uvvc/south-park-grounded-vindaloop-season-18-ep-7");
    }
    {
        auto info = extract_url("https://www.southparkstudios.com.br/video-clips/3vifo0/south-park-welcome-to-mar-a-lago7", ctx);
        check_mtv(info, "3vifo0/south-park-welcome-to-mar-a-lago7");
    }
    {
        auto info = extract_url("https://www.southparkstudios.co.uk/video-clips/8kabfr/south-park-respectclydesauthority", ctx);
        check_mtv(info, "8kabfr/south-park-respectclydesauthority");
    }

    // ---- OnDemandChina ----
    {
        auto info = extract_url("https://www.ondemandchina.com/en/watch/together-against-covid-19/ep-1", ctx);
        CHECK_EQ(strf(info, "id"), "264394");
        CHECK_EQ(strf(info, "title"), "EP 1 The Calling");
        CHECK_EQ(strf(info, "alt_title"), "第1集 令出如山");
        CHECK_EQ(strf(info, "description"), "English synopsis");
        CHECK_NEAR(numf(info, "duration"), 3256.88, 0.001);
        CHECK_EQ(strf(info, "thumbnail"), "https://d2y2efdi5wgkcl.cloudfront.net/fit-in/256x256/media-io/2020/9/11/image.d9816e81.jpg");
        CHECK_EQ(arr_size(info, "tags"), 4);
        CHECK_EQ(arr_str(info, "tags", 0), "Social Humanities");
        CHECK_EQ(arr_str(info, "tags", 3), "Social");
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_id(info, 0), "800");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/odc/low.m3u8");
        CHECK_EQ(fmt_id(info, 1), "2500");
        CHECK_EQ(fmt_url(info, 1), "https://cdn.example.com/odc/high.m3u8");
        CHECK(!subs_has(info, "en"));
    }
    // ---- PokerGo ----
    {
        auto info = extract_url("https://www.pokergo.com/videos/2a70ec4e-4a80-414b-97ec-725d9b72a7dc", ctx);
        CHECK_EQ(strf(info, "_type"), "url_transparent");
        CHECK_EQ(strf(info, "display_id"), "2a70ec4e-4a80-414b-97ec-725d9b72a7dc");
        CHECK_EQ(strf(info, "title"), "Poker After Dark | Season 12 (2020) | Cry Me a River | Episode 2");
        CHECK_EQ(strf(info, "description"), "PokerGo desc");
        CHECK_NEAR(numf(info, "duration"), 2700.12, 0.001);
        CHECK_NEAR(numf(info, "season_number"), 12, 0.001);
        CHECK_NEAR(numf(info, "episode_number"), 2, 0.001);
        CHECK_EQ(strf(info, "series"), "poker after dark");
        CHECK_EQ(strf(info, "url"), "https://cdn.jwplayer.com/v2/media/aVLOxDzY");
        CHECK_EQ(thumb_url(info, 0), "https://cdn.jwplayer.com/v2/media/aVLOxDzY/poster.jpg?width=720");
        CHECK_EQ(thumb_str(info, 0, "id"), "poster");
        CHECK_NEAR(thumb_num(info, 0, "width"), 720, 0.001);
        CHECK_NEAR(thumb_num(info, 0, "height"), 405, 0.001);
    }
    {
        auto info = extract_url("https://www.pokergo.com/collections/19ffe481-5dae-481a-8869-75cc0e3c4700", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "19ffe481-5dae-481a-8869-75cc0e3c4700");
        CHECK_EQ(arr_size(info, "entries"), 2);
        CHECK_EQ(entry_str(info, 0, "url"), "https://www.pokergo.com/videos/2a70ec4e-4a80-414b-97ec-725d9b72a7dc");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "PokerGo");
        CHECK_EQ(entry_str(info, 0, "id"), "2a70ec4e-4a80-414b-97ec-725d9b72a7dc");
        CHECK_EQ(entry_str(info, 1, "url"), "https://www.pokergo.com/videos/3b80ec4e-4a80-414b-97ec-725d9b72a7dd");
    }
    // ---- CBSSports ----
    {
        auto info = extract_url("https://www.cbssports.com/player/embed/?args=player_id%3Db56c03a6-231a-4bbe-9c55-af3c8a8e9636%26ids%3Db56c03a6-231a-4bbe-9c55-af3c8a8e9636%26resizable%3D1%26autoplay%3Dtrue%26domain%3Dcbssports.com%26comp_ads_enabled%3Dfalse%26watchAndRead%3D0%26startTime%3D0%26env%3Dprod", ctx);
        CHECK_EQ(strf(info, "id"), "b56c03a6-231a-4bbe-9c55-af3c8a8e9636");
        CHECK_EQ(strf(info, "title"), "Cover 3: Stanford Spring Gleaning");
        CHECK_EQ(strf(info, "description"), "The Cover 3 crew break down everything you need to know about the Stanford Cardinal this spring.");
        CHECK_NEAR(numf(info, "duration"), 502, 0.001);
        CHECK_NEAR(numf(info, "timestamp"), 1617218398, 0.001);
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/cbs/low.m3u8");
        CHECK_EQ(fmt_id(info, 1), "hls-2500");
        CHECK_EQ(fmt_url(info, 1), "https://cdn.example.com/cbs/high.m3u8");
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/cbs/thumb.jpg");
        CHECK_NEAR(thumb_num(info, 0, "width"), 640, 0.001);
        CHECK_NEAR(thumb_num(info, 0, "height"), 360, 0.001);
        CHECK_NEAR(thumb_num(info, 0, "filesize"), 12345, 0.001);
    }
    {
        auto info = extract_url("https://www.cbssports.com/college-football/video/cover-3-stanford-spring-gleaning/", ctx);
        CHECK_EQ(strf(info, "_type"), "url");
        CHECK_EQ(strf(info, "ie_key"), "CBSSportsEmbed");
        CHECK_EQ(strf(info, "url"), "https://www.cbssports.com/player/embed/?args=player_id%3Db56c03a6-231a-4bbe-9c55-af3c8a8e9636%26ids%3Db56c03a6-231a-4bbe-9c55-af3c8a8e9636%26resizable%3D1");
    }
    {
        auto info = extract_url("https://247sports.com/Video/2021-QB-Jake-Garcia-senior-highlights-through-five-games-10084854/", ctx);
        CHECK_EQ(strf(info, "_type"), "url");
        CHECK_EQ(strf(info, "ie_key"), "CBSSportsEmbed");
        CHECK_EQ(strf(info, "url"), "https://www.cbssports.com/player/embed/?args=player_id%3D4f1265cb-c3b5-44a8-bb1d-1914119a0ccc%26ids%3D4f1265cb-c3b5-44a8-bb1d-1914119a0ccc%26resizable%3D1");
    }
    // ---- R7 ----
    {
        auto info = extract_url("http://videos.r7.com/policiais-humilham-suspeito-a-beira-da-morte-morre-com-dignidade-/idmedia/54e7050b0cf2ff57e0279389.html", ctx);
        CHECK_EQ(strf(info, "id"), "54e7050b0cf2ff57e0279389");
        CHECK_EQ(strf(info, "title"), "Policiais humilham suspeito à beira da morte: \"Morre com dignidade\"");
        CHECK_EQ(strf(info, "description"), "R7 desc");
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/r7/thumb.jpg");
        CHECK_NEAR(numf(info, "duration"), 98, 0.001);
        CHECK_NEAR(numf(info, "like_count"), 12, 0.001);
        CHECK_NEAR(numf(info, "view_count"), 3456, 0.001);
        CHECK_EQ(arr_size(info, "formats"), 3);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/r7/low.m3u8");
        CHECK_EQ(fmt_id(info, 1), "hls-2500");
        CHECK_EQ(fmt_id(info, 2), "http");
        CHECK_EQ(fmt_url(info, 2), "https://cdn.example.com/r7/video.mp4");
        CHECK_EQ(fmt_str(info, 2, "protocol"), "");
        CHECK_EQ(fmt_str(info, 2, "ext"), "");
    }
    {
        // Single m3u8 format: the http format inherits its metadata.
        auto info = extract_url("http://videos.r7.com/policiais-humilham-suspeito-a-beira-da-morte-morre-com-dignidade-/idmedia/54e7050b0cf2ff57e027938a.html", ctx);
        CHECK_EQ(strf(info, "id"), "54e7050b0cf2ff57e027938a");
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_id(info, 0), "hls");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/r7/media.m3u8");
        CHECK_EQ(fmt_id(info, 1), "http");
        CHECK_EQ(fmt_url(info, 1), "https://cdn.example.com/r7/video.mp4");
        CHECK_EQ(fmt_str(info, 1, "protocol"), "http");
        CHECK_EQ(fmt_str(info, 1, "ext"), "mp4");
    }
    {
        auto info = extract_url("http://tv.r7.com/record-play/balanco-geral/videos/policiais-humilham-suspeito-a-beira-da-morte-morre-com-dignidade-16102015", ctx);
        CHECK_EQ(strf(info, "_type"), "url");
        CHECK_EQ(strf(info, "ie_key"), "R7");
        CHECK_EQ(strf(info, "url"), "http://player.r7.com/video/i/54e7050b0cf2ff57e0279389");
    }

    // ---- Laracasts ----
    {
        auto info = extract_url("https://laracasts.com/series/30-days-to-learn-laravel-11/episodes/1", ctx);
        CHECK_EQ(strf(info, "_type"), "url_transparent");
        CHECK_EQ(strf(info, "ie_key"), "Vimeo");
        CHECK_EQ(strf(info, "id"), "456");
        CHECK_EQ(strf(info, "title"), "Hello, Laravel");
        CHECK_EQ(strf(info, "description"), "Lesson desc");
        CHECK_NEAR(numf(info, "duration"), 519, 0.001);
        CHECK_NEAR(numf(info, "season_number"), 1, 0.001);
        CHECK_NEAR(numf(info, "episode_number"), 1, 0.001);
        CHECK_EQ(strf(info, "thumbnail"), "https://laracasts.s3.amazonaws.com/videos/thumbnails/youtube/30-days-to-learn-laravel-11-1.png");
        CHECK_EQ(strf(info, "upload_date"), "20240312");
        CHECK_EQ(strf(info, "webpage_url"), "https://laracasts.com/series/30-days-to-learn-laravel-11/episodes/1");
        CHECK_EQ(strf(info, "url"), "https://player.vimeo.com/video/922040563#__youtubedl_smuggle=%7B%22referer%22%3A+%22https%3A%2F%2Flaracasts.com%2F%22%7D");
    }
    {
        auto info = extract_url("https://laracasts.com/series/30-days-to-learn-laravel-11", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "210");
        CHECK_EQ(strf(info, "display_id"), "30-days-to-learn-laravel-11");
        CHECK_EQ(strf(info, "title"), "30 Days to Learn Laravel");
        CHECK_EQ(strf(info, "description"), "Series desc");
        CHECK_EQ(strf(info, "thumbnail"), "https://laracasts.s3.amazonaws.com/series/thumbnails/social-cards/30-days-to-learn-laravel-11.png?v=2");
        CHECK_NEAR(numf(info, "duration"), 30600, 0.001);
        CHECK_EQ(strf(info, "modified_date"), "20240511");
        CHECK_EQ(arr_size(info, "categories"), 1);
        CHECK_EQ(arr_str(info, "categories", 0), "Frameworks");
        CHECK_EQ(arr_size(info, "tags"), 1);
        CHECK_EQ(arr_str(info, "tags", 0), "Laravel");
        CHECK_EQ(arr_size(info, "entries"), 1);
        CHECK_EQ(entry_str(info, 0, "_type"), "url_transparent");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "Vimeo");
        CHECK_EQ(entry_str(info, 0, "id"), "456");
        CHECK_EQ(entry_str(info, 0, "title"), "Hello, Laravel");
    }
    // ---- Joj ----
    {
        auto info = extract_url("https://media.joj.sk/embed/a388ec4c-6019-4a4a-9312-b1bee194e932", ctx);
        CHECK_EQ(strf(info, "id"), "a388ec4c-6019-4a4a-9312-b1bee194e932");
        CHECK_EQ(strf(info, "title"), "NOVÉ BÝVANIE");
        CHECK_EQ(strf(info, "thumbnail"), "https://img.joj.sk/thumb.jpg");
        CHECK_NEAR(numf(info, "duration"), 3118, 0.001);
        CHECK_EQ(arr_size(info, "formats"), 3);
        CHECK_EQ(fmt_id(info, 0), "720p");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/joj/720p.mp4");
        CHECK_NEAR(fmt_num(info, 0, "height"), 720, 0.001);
        CHECK_EQ(fmt_id(info, 1), "480p");
        CHECK_NEAR(fmt_num(info, 1, "height"), 480, 0.001);
        CHECK_EQ(fmt_id(info, 2), "576p");
        CHECK_EQ(fmt_url(info, 2), "https://cdn.example.com/joj/pal.video.mp4");
        CHECK_NEAR(fmt_num(info, 2, "height"), 576, 0.001);
    }
    {
        auto info = extract_url("https://media.joj.sk/embed/b388ec4c-6019-4a4a-9312-b1bee194e933", ctx);
        CHECK_EQ(strf(info, "id"), "b388ec4c-6019-4a4a-9312-b1bee194e933");
        CHECK_EQ(strf(info, "title"), "Second Title");
        CHECK_EQ(strf(info, "thumbnail"), "https://img.joj.sk/thumb2.jpg");
        CHECK_NEAR(numf(info, "duration"), 100, 0.001);
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_id(info, 0), "720p");
        CHECK_EQ(fmt_url(info, 0), "http://n16.joj.sk/storage/abc123.mp4");
        CHECK_NEAR(fmt_num(info, 0, "height"), 720, 0.001);
        CHECK_EQ(fmt_id(info, 1), "480p");
        CHECK_EQ(fmt_url(info, 1), "http://n16.joj.sk/storage/def456.mp4");
        CHECK_NEAR(fmt_num(info, 1, "height"), 480, 0.001);
    }
    // ---- NOSNL ----
    {
        auto info = extract_url("https://nos.nl/artikel/2440409-vannacht-sliepen-weer-enkele-honderden-asielzoekers-in-ter-apel-buiten", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "2440409");
        CHECK_EQ(strf(info, "title"), "Vannacht sliepen weer enkele honderden asielzoekers in Ter Apel buiten");
        CHECK_EQ(strf(info, "description"), "NOSNL desc 2");
        CHECK_EQ(arr_size(info, "tags"), 2);
        CHECK_EQ(arr_str(info, "tags", 0), "aanmeldcentrum");
        CHECK_EQ(arr_str(info, "tags", 1), "COA");
        CHECK_NEAR(numf(info, "modified_timestamp"), 1660471200, 0.001);
        CHECK_NEAR(numf(info, "timestamp"), 1660384800, 0.001);
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.nos.nl/image/2022/07/18/880346/1024x576a.jpg");
        CHECK_EQ(arr_size(info, "categories"), 2);
        CHECK_EQ(arr_str(info, "categories", 0), "Regionaal nieuws");
        CHECK_EQ(arr_str(info, "categories", 1), "Binnenland");
        CHECK_EQ(arr_size(info, "entries"), 2);
        CHECK_EQ(entry_str(info, 0, "id"), "2440340");
        CHECK_EQ(entry_str(info, 0, "title"), "'We hebben een huis vol met scheuren'");
        CHECK_EQ(entry_str(info, 0, "description"), "NOSNL desc");
        CHECK_NEAR(entry_num(info, 0, "duration"), 95, 0.001);
        CHECK_EQ(entry_fmt_id(info, 0, 0), "800");
        CHECK_EQ(entry_fmt_url(info, 0, 0), "https://cdn.example.com/nosnl/low.m3u8");
        CHECK_EQ(entry_fmt_id(info, 0, 1), "2500");
        CHECK_EQ(entry_thumb_url(info, 0, 0), "https://cdn.nos.nl/image/2022/08/12/887149/3840x2160a.jpg");
        CHECK_NEAR(entry_thumb_num(info, 0, 0, "width"), 3840, 0.001);
        CHECK_NEAR(entry_thumb_num(info, 0, 0, "height"), 2160, 0.001);
        CHECK_EQ(entry_str(info, 1, "id"), "2440341");
        CHECK_EQ(entry_str(info, 1, "title"), "Second video");
    }
    {
        auto info = extract_url("https://nos.nl/video/2452718-xi-en-trudeau-botsen-voor-de-camera-op-g20-top-je-hebt-gelekt", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "2452718");
        CHECK_EQ(strf(info, "title"), "Xi en Trudeau botsen voor de camera op G20-top: 'Je hebt gelekt'");
        CHECK_NEAR(numf(info, "modified_timestamp"), 1668679200, 0.001);
        CHECK_NEAR(numf(info, "timestamp"), 1668679200, 0.001);
        CHECK_EQ(arr_size(info, "entries"), 1);
        CHECK_EQ(entry_str(info, 0, "id"), "2440340");
    }
    {
        auto info = extract_url("https://nos.nl/artikel/2440789-wekdienst-16-8-groningse-acties-tien-jaar-na-zware-aardbeving-femke-bol-in-actie-op-ek-atletiek", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "2440789");
        CHECK_EQ(arr_size(info, "entries"), 2);
        CHECK_EQ(entry_str(info, 0, "id"), "2440340");
        CHECK_EQ(entry_str(info, 1, "id"), "2440789");
        CHECK_EQ(entry_str(info, 1, "title"), "Wekdienst audio");
        CHECK_EQ(entry_str(info, 1, "url"), "https://cdn.example.com/nosnl/audio.mp3");
        CHECK_EQ(entry_str(info, 1, "ext"), "mp3");
    }
    // ---- SkyNewsArabia ----
    {
        auto info = extract_url("http://www.skynewsarabia.com/web/video/794902/xxx", ctx);
        CHECK_EQ(strf(info, "_type"), "url_transparent");
        CHECK_EQ(strf(info, "ie_key"), "LimelightMedia");
        CHECK_EQ(strf(info, "id"), "794902");
        CHECK_EQ(strf(info, "title"), "نصف مليون مصباح على شجرة كريسماس");
        CHECK_EQ(strf(info, "description"), "SNA desc");
        CHECK_NEAR(numf(info, "duration"), 2119, 0.001);
        CHECK_NEAR(numf(info, "timestamp"), 1448712000, 0.001);
        CHECK_EQ(arr_size(info, "tags"), 2);
        CHECK_EQ(arr_str(info, "tags", 0), "tag1");
        CHECK_EQ(arr_size(info, "categories"), 1);
        CHECK_EQ(arr_str(info, "categories", 0), "Topic");
        CHECK_EQ(strf(info, "thumbnail"), "http://www.skynewsarabia.com/web/images/1600x1200/img.jpg");
        CHECK_EQ(strf(info, "url"), "limelight:media:0123456789abcdef0123456789abcdef");
        CHECK_EQ(strf(info, "webpage_url"), "http://www.skynewsarabia.com/web/video/794902");
    }
    {
        auto info = extract_url("http://www.skynewsarabia.com/web/article/794549/xxx", ctx);
        CHECK_EQ(strf(info, "_type"), "url_transparent");
        CHECK_EQ(strf(info, "ie_key"), "LimelightMedia");
        CHECK_EQ(strf(info, "id"), "794549");
        CHECK_EQ(strf(info, "title"), "بالفيديو.. ألعاب ذكية تحاكي واقع المنطقة");
        CHECK_EQ(strf(info, "description"), "SNA article desc");
        CHECK_NEAR(numf(info, "timestamp"), 1448539200, 0.001);
        CHECK_EQ(numf(info, "duration"), -1);
        CHECK_EQ(arr_size(info, "tags"), 1);
        CHECK_EQ(arr_str(info, "tags", 0), "tag3");
        CHECK_EQ(arr_str(info, "categories", 0), "Topic 2");
        CHECK_EQ(strf(info, "thumbnail"), "http://www.skynewsarabia.com/web/images/1600x1200/img2.jpg");
        CHECK_EQ(strf(info, "url"), "limelight:media:fedcba9876543210fedcba9876543210");
        CHECK_EQ(strf(info, "webpage_url"), "http://www.skynewsarabia.com/web/article/794549/xxx");
    }
    {
        auto info = extract_url("http://www.skynewsarabia.com/web/article/794844/xxx", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "794844");
        CHECK_EQ(strf(info, "title"), "إحباط تهريب أسلحة لميليشيات الحوثي وصالح بجنوب اليمن");
        CHECK_EQ(strf(info, "description"), "SNA list desc");
        CHECK_EQ(arr_size(info, "entries"), 2);
        CHECK_EQ(entry_str(info, 0, "_type"), "url_transparent");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "LimelightMedia");
        CHECK_EQ(entry_str(info, 0, "id"), "794902");
        CHECK_EQ(entry_str(info, 0, "url"), "limelight:media:0123456789abcdef0123456789abcdef");
        CHECK_EQ(entry_str(info, 1, "id"), "794903");
    }

    // ---- Epicon ----
    {
        auto info = extract_url("https://www.epicon.in/documentaries/air-battle-of-srinagar", ctx);
        CHECK_EQ(strf(info, "id"), "air-battle-of-srinagar");
        CHECK_EQ(strf(info, "title"), "Air Battle of Srinagar");
        CHECK_EQ(strf(info, "description"), "Epicon desc");
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/epicon/thumb.jpg");
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_id(info, 0), "800");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/epicon/low.m3u8");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp4");
        CHECK_EQ(fmt_id(info, 1), "2500");
        CHECK_EQ(subs_url(info, "English"), "https://cdn.example.com/epicon/en.vtt");
        CHECK_EQ(subs_url(info, "Hindi"), "https://cdn.example.com/epicon/hi.vtt");
    }
    {
        auto info = extract_url("https://www.epicon.in/tv-shows/1-of-something", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "1-of-something");
        CHECK_EQ(arr_size(info, "entries"), 2);
        CHECK_EQ(entry_str(info, 0, "_type"), "url");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "Epicon");
        CHECK_EQ(entry_str(info, 0, "url"), "https://www.epicon.in/tv-shows/1-of-something/season-1/ep-1");
        CHECK_EQ(entry_str(info, 1, "url"), "https://www.epicon.in/tv-shows/1-of-something/season-1/ep-2");
    }
    // ---- Noice ----
    {
        auto info = extract_url("https://open.noice.id/content/7694bb04-ff0f-40fa-a60b-5b39f29584b2", ctx);
        CHECK_EQ(strf(info, "id"), "7694bb04-ff0f-40fa-a60b-5b39f29584b2");
        CHECK_EQ(strf(info, "title"), "Eps 1. Belajar dari Wishnutama: Kreatif Bukan Followers! (bersama Wishnutama)");
        CHECK_EQ(strf(info, "description"), "Noice desc");
        CHECK_EQ(strf(info, "thumbnail"), "https://images.noiceid.cc/catalog/content-1668496302560");
        CHECK_NEAR(numf(info, "duration"), 3567, 0.001);
        CHECK_NEAR(numf(info, "timestamp"), 1668506400, 0.001);
        CHECK_NEAR(numf(info, "release_timestamp"), 1668506400, 0.001);
        CHECK_NEAR(numf(info, "modified_timestamp"), 1669024800, 0.001);
        CHECK_EQ(arr_size(info, "categories"), 1);
        CHECK_EQ(arr_str(info, "categories", 0), "Bisnis dan Keuangan");
        CHECK_EQ(strf(info, "season"), "Season 1");
        CHECK_NEAR(numf(info, "season_number"), 1, 0.001);
        CHECK_EQ(strf(info, "channel"), "Noice Space Talks");
        CHECK_EQ(strf(info, "channel_id"), "9dab1024-5b92-4265-ae1c-63da87359832");
        CHECK_NEAR(numf(info, "like_count"), 100, 0.001);
        CHECK_NEAR(numf(info, "dislike_count"), 2, 0.001);
        CHECK_NEAR(numf(info, "comment_count"), 5, 0.001);
        CHECK_NEAR(numf(info, "channel_follower_count"), 1000, 0.001);
        CHECK_EQ(arr_size(info, "formats"), 1);
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/noice/audio.mp3");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp3");
        CHECK_EQ(fmt_str(info, 0, "vcodec"), "none");
        CHECK_EQ(fmt_str(info, 0, "acodec"), "mp3");
    }
    {
        auto info = extract_url("https://open.noice.id/content/8694bb04-ff0f-40fa-a60b-5b39f29584b2", ctx);
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_id(info, 0), "800");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/noice/low.m3u8");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp4");
    }
    {
        auto info = extract_url("https://open.noice.id/content/9694bb04-ff0f-40fa-a60b-5b39f29584b2", ctx);
        CHECK_EQ(arr_size(info, "formats"), 1);
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/noice/audio2.mp3");
    }
    // ---- Fptplay ----
    {
        auto info = extract_url("https://fptplay.vn/xem-video/nhan-duyen-dai-nhan-xin-dung-buoc-621a123016f369ebbde55945", ctx);
        CHECK_EQ(strf(info, "id"), "621a123016f369ebbde55945");
        CHECK_EQ(strf(info, "title"), "Nhân Duyên Đại Nhân Xin Dừng Bước - Tập 1A");
        CHECK_EQ(strf(info, "description"), "FPT desc");
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_id(info, 0), "800");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/fpt/low.m3u8");
        CHECK_EQ(fmt_id(info, 1), "2500");
    }
    {
        auto info = extract_url("https://fptplay.vn/xem-video/ma-toi-la-dai-gia-61f3aa8a6b3b1d2e73c60eb5/tap-3", ctx);
        CHECK_EQ(strf(info, "id"), "61f3aa8a6b3b1d2e73c60eb5");
        CHECK_EQ(strf(info, "title"), "Má Tôi Là Đại Gia - Tập 3");
        CHECK_EQ(strf(info, "description"), "FPT desc 3");
        CHECK_EQ(arr_size(info, "formats"), 2);
    }
    {
        auto info = extract_url("https://fptplay.vn/xem-video/no-title-61f3aa8a6b3b1d2e73c60ec/tap-4", ctx);
        CHECK_EQ(strf(info, "id"), "61f3aa8a6b3b1d2e73c60ec");
        CHECK_EQ(strf(info, "title"), "OG FPT title 2 - 4");
        CHECK_EQ(strf(info, "description"), "FPT desc 2");
    }
    // ---- LiTV ----
    {
        auto info = extract_url("https://www.litv.tv/drama/watch/VOD00041610", ctx);
        CHECK_EQ(strf(info, "id"), "VOD00041610");
        CHECK_EQ(strf(info, "title"), "花千骨第1集");
        CHECK_EQ(strf(info, "description"), "LiTV desc");
        CHECK_EQ(strf(info, "thumbnail"), "https://p-cdnstatic.svc.litv.tv/litv/thumb.jpg");
        CHECK_EQ(arr_size(info, "categories"), 2);
        CHECK_EQ(arr_str(info, "categories", 0), "奇幻");
        CHECK_EQ(arr_str(info, "categories", 1), "愛情");
        CHECK_NEAR(numf(info, "episode_number"), 1, 0.001);
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/litv/low.m3u8");
        CHECK_EQ(fmt_hdr(info, 0, "Accept-Encoding"), "identity");
        CHECK_EQ(fmt_id(info, 1), "hls-2500");
    }
    {
        auto info = extract_url("https://www.litv.tv/drama/watch/VOD00041606", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "VOD00041606");
        CHECK_EQ(strf(info, "title"), "花千骨");
        CHECK_EQ(arr_size(info, "entries"), 2);
        CHECK_EQ(entry_str(info, 0, "_type"), "url");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "");
        CHECK_EQ(entry_str(info, 0, "url"), "https://www.litv.tv/drama/watch/VOD00041610#__youtubedl_smuggle=%7B%22force_noplaylist%22%3A+true%7D");
        CHECK_EQ(entry_str(info, 1, "url"), "https://www.litv.tv/drama/watch/VOD00041611#__youtubedl_smuggle=%7B%22force_noplaylist%22%3A+true%7D");
    }
    {
        auto info = extract_url("https://www.litv.tv/live/watch/LIVE001", ctx);
        CHECK_EQ(strf(info, "id"), "LIVE001");
        CHECK_EQ(strf(info, "title"), "Live Channel");
        CHECK_EQ(strf(info, "description"), "Live desc");
        CHECK_EQ(strf(info, "thumbnail"), "https://p-cdnstatic.svc.litv.tv/litv/live.jpg");
        CHECK_NEAR(numf(info, "episode_number"), 0, 0.001);
        CHECK_EQ(arr_size(info, "formats"), 2);
    }
    // ---- Nest ----
    {
        auto info = extract_url("https://video.nest.com/embedded/live/4fvYdSo8AX?autoplay=0", ctx);
        CHECK_EQ(strf(info, "id"), "4fvYdSo8AX");
        CHECK_EQ(strf(info, "title"), "Outside Front");
        CHECK_EQ(strf(info, "alt_title"), "Outside");
        CHECK_EQ(strf(info, "location"), "Los Angeles");
        CHECK_EQ(strf(info, "description"), "Nest desc");
        // update_url_query sorts keys, so public precedes uuid (order is
        // semantically irrelevant; Python puts uuid first).
        CHECK_EQ(strf(info, "thumbnail"), "https://thumb.example.com/get_image?public=4fvYdSo8AX&uuid=uuid-123");
        CHECK_EQ(strf(info, "availability"), "");
        CHECK_EQ(boolf(info, "is_live"), 1);
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_id(info, 0), "");
        CHECK_EQ(fmt_url(info, 0), "https://stream.example.com/nexus_aac/uuid-123/low.m3u8");
        CHECK_EQ(fmt_id(info, 1), "");
        CHECK_EQ(fmt_url(info, 1), "https://stream.example.com/nexus_aac/uuid-123/high.m3u8");
    }
    {
        auto info = extract_url("https://video.nest.com/clip/34e0432adc3c46a98529443d8ad5aa76", ctx);
        CHECK_EQ(strf(info, "id"), "34e0432adc3c46a98529443d8ad5aa76");
        CHECK_EQ(strf(info, "title"), "Shootout at Veterans Boulevard at Fleur De Lis Drive");
        CHECK_EQ(strf(info, "thumbnail"), "https://clips.dropcam.com/34e0432adc3c46a98529443d8ad5aa76.jpg");
        CHECK_EQ(strf(info, "url"), "https://clips.dropcam.com/34e0432adc3c46a98529443d8ad5aa76.mp4");
        CHECK_NEAR(numf(info, "timestamp"), 1692262897.191, 0.001);
    }
    // ---- Mirrativ ----
    {
        auto info = extract_url("https://mirrativ.com/live/UQomuS7EMgHoxRHjEhNiHw", ctx);
        CHECK_EQ(strf(info, "id"), "UQomuS7EMgHoxRHjEhNiHw");
        CHECK_EQ(strf(info, "title"), "Mirrativ live title");
        CHECK_EQ(strf(info, "description"), "Mirrativ desc");
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/mirrativ/thumb.jpg");
        CHECK_EQ(boolf(info, "is_live"), 1);
        CHECK_EQ(boolf(info, "was_live"), 0);
        CHECK(info.find("duration") == nullptr);
        CHECK_NEAR(numf(info, "release_timestamp"), 1646229192, 0.001);
        CHECK_NEAR(numf(info, "timestamp"), 1646229167, 0.001);
        CHECK_EQ(strf(info, "uploader"), "Test User");
        CHECK_EQ(strf(info, "uploader_id"), "118572165");
        CHECK_NEAR(numf(info, "view_count"), 1241, 0.001);
        CHECK_EQ(arr_size(info, "formats"), 2);
        // Live streams keep the plain m3u8_id as format_id (Python rule).
        CHECK_EQ(fmt_id(info, 0), "hls");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/mirrativ/low.m3u8");
        CHECK_EQ(fmt_id(info, 1), "hls");
        CHECK_EQ(fmt_url(info, 1), "https://cdn.example.com/mirrativ/high.m3u8");
    }
    {
        auto info = extract_url("https://mirrativ.com/live/POxyuG1KmW2982lqlDTuPw", ctx);
        CHECK_EQ(strf(info, "id"), "POxyuG1KmW2982lqlDTuPw");
        CHECK_EQ(strf(info, "title"), "Archive title");
        CHECK_EQ(boolf(info, "is_live"), 0);
        CHECK_EQ(boolf(info, "was_live"), 1);
        CHECK_NEAR(numf(info, "duration"), 3600, 0.001);
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_id(info, 1), "hls-2500");
    }
    {
        auto info = extract_url("https://www.mirrativ.com/user/110943130", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "110943130");
        CHECK_EQ(strf(info, "title"), "Test User");
        CHECK_EQ(strf(info, "description"), "User desc");
        CHECK_EQ(arr_size(info, "entries"), 3);
        CHECK_EQ(entry_str(info, 0, "_type"), "url");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "");
        CHECK_EQ(entry_str(info, 0, "id"), "LIVEARCH1");
        CHECK_EQ(entry_str(info, 0, "title"), "Archive 1");
        CHECK_EQ(entry_str(info, 0, "url"), "https://www.mirrativ.com/live/LIVEARCH1");
        CHECK_EQ(entry_str(info, 1, "id"), "LIVELIVE1");
        CHECK_EQ(entry_str(info, 2, "id"), "LIVEARCH2");
        CHECK_EQ(entry_str(info, 2, "url"), "https://www.mirrativ.com/live/LIVEARCH2");
    }
    CHECK_THROWS(extract_url("https://mirrativ.com/live/ERRLIVE123", ctx));
    // ---- HiDive ----
    {
        auto info = extract_url("https://www.hidive.com/stream/the-comic-artist-and-his-assistants/s01e001", ctx);
        CHECK_EQ(strf(info, "id"), "the-comic-artist-and-his-assistants/s01e001");
        CHECK_EQ(strf(info, "title"), "the-comic-artist-and-his-assistants/s01e001");
        CHECK_EQ(strf(info, "series"), "the-comic-artist-and-his-assistants");
        CHECK_NEAR(numf(info, "season_number"), 1, 0.001);
        CHECK_NEAR(numf(info, "episode_number"), 1, 0.001);
        CHECK_EQ(arr_size(info, "formats"), 4);
        CHECK_EQ(fmt_id(info, 0), "en_1080p_HD-800");
        CHECK_EQ(fmt_str(info, 0, "language"), "en");
        CHECK_EQ(fmt_str(info, 0, "format_note"), "1080p, HD");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/hidive/low.m3u8");
        CHECK_EQ(fmt_id(info, 1), "en_1080p_HD-2500");
        CHECK_EQ(fmt_id(info, 2), "ja_1080p_HD-800");
        CHECK_EQ(fmt_str(info, 2, "language"), "ja");
        CHECK_EQ(fmt_id(info, 3), "ja_1080p_HD-2500");
        CHECK_EQ(subs_url(info, "english"), "https://cdn.example.com/hidive/en.vtt");
        CHECK_EQ(subs_url(info, "english-sdh"), "https://cdn.example.com/hidive/en-sdh.vtt");
        const Value* hdrs = info.find("http_headers");
        CHECK(hdrs && hdrs->is_object());
        if (hdrs) CHECK_EQ(strf(*hdrs, "Referer"), "https://www.hidive.com/stream/the-comic-artist-and-his-assistants/s01e001");
    }
    CHECK_THROWS(extract_url("https://www.hidive.com/stream/geo-show/s02e003", ctx));
    CHECK_THROWS(extract_url("https://www.hidive.com/stream/err-show/s01e001", ctx));
    // ---- NZHerald ----
    {
        auto info = extract_url("https://www.nzherald.co.nz/travel/pencarrow-coastal-trail/HDVTPJEPP46HJ2UEMK4EGD2DFI/", ctx);
        CHECK_EQ(strf(info, "_type"), "url");
        CHECK_EQ(strf(info, "ie_key"), "BrightcoveNew");
        CHECK_EQ(strf(info, "url"), "http://players.brightcove.net/1308227299001/S1BXZn8t_default/index.html?videoId=6261791733001");
    }
    {
        auto info = extract_url("https://www.nzherald.co.nz/travel/other-trail/HDVTPJEPP46HJ2UEMK4EGD2DFJ/", ctx);
        CHECK_EQ(strf(info, "_type"), "url");
        CHECK_EQ(strf(info, "ie_key"), "BrightcoveNew");
        CHECK_EQ(strf(info, "url"), "http://players.brightcove.net/1308227299001/S1BXZn8t_default/index.html?videoId=6261791733002");
    }
    {
        auto info = extract_url("https://www.nzherald.co.nz/nz/queen-elizabeth-death-nz-public-holiday-announced-for-september-26/CEOPBSXO2JDCLNK3H7E3BIE2FA/", ctx);
        CHECK_EQ(strf(info, "_type"), "url");
        CHECK_EQ(strf(info, "ie_key"), "BrightcoveNew");
        CHECK_EQ(strf(info, "url"), "http://players.brightcove.net/1308227299001/S1BXZn8t_default/index.html?videoId=6312191736112");
    }
    {
        auto info = extract_url("https://www.nzherald.co.nz/nz/politics/reserve-bank-rejects-political-criticisms-stands-by-review/2JO5Q4WLZRCBBNWTLACZMOP4RA/", ctx);
        CHECK_EQ(strf(info, "_type"), "url");
        CHECK_EQ(strf(info, "ie_key"), "BrightcoveNew");
        CHECK_EQ(strf(info, "url"), "http://players.brightcove.net/1308227299001/S1BXZn8t_default/index.html?videoId=6315123873112");
    }
    CHECK_THROWS(extract_url("https://www.nzherald.co.nz/nz/no-video-here/AAAAAAAAAAAAAAAAAAAAAAAA/", ctx));
    // ---- Gaia ----
    {
        auto info = extract_url("https://www.gaia.com/video/connecting-universal-consciousness?fullplayer=feature", ctx);
        CHECK_EQ(strf(info, "id"), "89356");
        CHECK_EQ(strf(info, "display_id"), "connecting-universal-consciousness");
        CHECK_EQ(strf(info, "title"), "Connecting with Universal Consciousness");
        CHECK_EQ(strf(info, "description"), "Gaia desc");
        CHECK_NEAR(numf(info, "timestamp"), 1447707266, 0.001);
        CHECK_NEAR(numf(info, "duration"), 936, 0.001);
        CHECK_NEAR(numf(info, "like_count"), 10, 0.001);
        CHECK_NEAR(numf(info, "dislike_count"), 3, 0.001);
        CHECK_NEAR(numf(info, "comment_count"), 7, 0.001);
        CHECK_EQ(strf(info, "series"), "Gaia Series");
        CHECK_NEAR(numf(info, "season_number"), 2, 0.001);
        CHECK_EQ(strf(info, "season_id"), "777");
        CHECK_NEAR(numf(info, "episode_number"), 5, 0.001);
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_id(info, 0), "800");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/gaia/low.m3u8");
        CHECK_EQ(subs_url(info, "en"), "https://cdn.example.com/gaia/en.vtt");
        CHECK_EQ(subs_url(info, "es"), "https://cdn.example.com/gaia/es.vtt");
    }
    {
        auto info = extract_url("https://www.gaia.com/video/connecting-universal-consciousness?fullplayer=preview", ctx);
        CHECK_EQ(strf(info, "id"), "89351");
        CHECK_NEAR(numf(info, "duration"), 53, 0.001);
        CHECK_EQ(strf(info, "title"), "Connecting with Universal Consciousness");
    }
    {
        auto info = extract_url("https://www.gaia.com/video/teaser-video?fullplayer=feature", ctx);
        CHECK_EQ(strf(info, "id"), "89360");
        CHECK_EQ(strf(info, "title"), "Teaser Video");
        CHECK_EQ(strf(info, "description"), "Teaser only desc");
        CHECK_NEAR(numf(info, "timestamp"), 1447707300, 0.001);
        CHECK_NEAR(numf(info, "duration"), 120, 0.001);
        CHECK_NEAR(numf(info, "comment_count"), 0, 0.001);
        CHECK(info.find("like_count") == nullptr);
        CHECK(info.find("dislike_count") == nullptr);
        CHECK(info.find("series") == nullptr);
        CHECK(info.find("season_number") == nullptr);
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK(!subs_has(info, "en"));
    }
    // ---- Mojevideo ----
    {
        auto info = extract_url("https://www.mojevideo.sk/video/3d17c/chlapci_dobetonovali_sme_mame_hotovo.html", ctx);
        CHECK_EQ(strf(info, "id"), "3d17c");
        CHECK_EQ(strf(info, "display_id"), "chlapci_dobetonovali_sme_mame_hotovo");
        CHECK_EQ(strf(info, "title"), "Chlapci dobetónovali sme, máme hotovo!");
        CHECK_EQ(strf(info, "description"), "Moje desc");
        CHECK_NEAR(numf(info, "duration"), 21, 0.001);
        CHECK_NEAR(numf(info, "timestamp"), 1695124800, 0.001);
        CHECK_EQ(strf(info, "uploader"), "Moje User");
        CHECK_NEAR(numf(info, "like_count"), 123, 0.001);
        CHECK_NEAR(numf(info, "dislike_count"), 4, 0.001);
        CHECK_NEAR(numf(info, "view_count"), 5678, 0.001);
        CHECK_NEAR(numf(info, "comment_count"), 9, 0.001);
        CHECK_EQ(arr_size(info, "thumbnails"), 1);
        CHECK_EQ(thumb_url(info, 0), "https://fs5.mojevideo.sk/imgfb/250236.jpg");
        CHECK_EQ(arr_size(info, "formats"), 5);
        CHECK_EQ(fmt_id(info, 0), "mp4-1");
        CHECK_NEAR(fmt_num(info, 0, "quality"), 1, 0.001);
        CHECK_EQ(fmt_str(info, 0, "format_note"), "normálna kvalita");
        // update_url_query sorts keys, so expires precedes md5 here.
        CHECK_EQ(fmt_url(info, 0), "https://cache01.mojevideo.sk/securevideos69/123456.mp4?expires=1699999999&md5=hash1");
        CHECK_EQ(fmt_id(info, 1), "mp4-0");
        CHECK_EQ(fmt_url(info, 1), "https://cache01.mojevideo.sk/securevideos69/123456_lq.mp4?expires=1699999999&md5=hash2");
        CHECK_EQ(fmt_id(info, 2), "mp4-2");
        CHECK_EQ(fmt_str(info, 2, "format_note"), "HD-720p");
        CHECK_EQ(fmt_id(info, 3), "mp4-3");
        CHECK_EQ(fmt_id(info, 4), "mp4-4");
        CHECK_EQ(fmt_str(info, 4, "format_note"), "2K-1440p");
        CHECK_EQ(fmt_url(info, 4), "https://cache01.mojevideo.sk/securevideos69/123456_2k.mp4?expires=1699999999&md5=hash5");
    }
    {
        auto info = extract_url("https://www.mojevideo.sk/video/2feb2/band_maid_onset_(instrumental)_live_zepp_tokyo_(full_hd).html", ctx);
        CHECK_EQ(strf(info, "id"), "2feb2");
        CHECK_EQ(strf(info, "display_id"), "band_maid_onset_(instrumental)_live_zepp_tokyo_(full_hd)");
        CHECK_EQ(strf(info, "title"), "BAND-MAID - onset (Instrumental) Live - Zepp Tokyo (Full HD)");
        CHECK_EQ(strf(info, "description"), "Band desc");
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_id(info, 0), "mp4-1");
        CHECK_EQ(fmt_url(info, 0), "https://cache01.mojevideo.sk/securevideos69/196274.mp4?expires=1699999999&md5=h1");
        CHECK_EQ(fmt_id(info, 1), "mp4-0");
        CHECK_EQ(fmt_url(info, 1), "https://cache01.mojevideo.sk/securevideos69/196274_lq.mp4?expires=1699999999&md5=h2");
        CHECK_EQ(arr_size(info, "thumbnails"), 0);
        CHECK(info.find("duration") == nullptr);
    }
    // ---- EroProfile ----
    {
        auto info = extract_url("http://www.eroprofile.com/m/videos/view/sexy-babe-softcore", ctx);
        CHECK_EQ(strf(info, "id"), "3733775");
        CHECK_EQ(strf(info, "display_id"), "sexy-babe-softcore");
        CHECK_EQ(strf(info, "title"), "sexy babe softcore");
        CHECK_NEAR(numf(info, "age_limit"), 18, 0.001);
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/ero/thumb.jpg");
        CHECK_EQ(arr_size(info, "formats"), 1);
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/ero/video.m4v");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp4");
    }
    CHECK_THROWS(extract_url("http://www.eroprofile.com/m/videos/view/login-required-video", ctx));
    {
        auto info = extract_url("https://www.eroprofile.com/m/videos/album/BBW-2-893", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "BBW-2-893");
        CHECK_EQ(strf(info, "title"), "BBW 2");
        CHECK_EQ(arr_size(info, "entries"), 4);
        CHECK_EQ(entry_str(info, 0, "_type"), "url");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "EroProfile");
        CHECK_EQ(entry_str(info, 0, "url"), "https://www.eroprofile.com/m/videos/view/video-one");
        CHECK_EQ(entry_str(info, 1, "url"), "https://www.eroprofile.com/m/videos/view/video-two");
        CHECK_EQ(entry_str(info, 2, "url"), "https://www.eroprofile.com/m/videos/view/video-three");
        CHECK_EQ(entry_str(info, 3, "url"), "https://www.eroprofile.com/m/videos/view/video-four");
    }
    // ---- StreamCZ ----
    {
        auto info = extract_url("https://www.televizeseznam.cz/video/lajna/buh-57953890", ctx);
        CHECK_EQ(strf(info, "id"), "57953890");
        CHECK_EQ(strf(info, "display_id"), "buh");
        CHECK_EQ(strf(info, "title"), "Bůh");
        CHECK_EQ(strf(info, "description"), "Stream desc");
        CHECK_NEAR(numf(info, "duration"), 1369.6, 0.001);
        CHECK_NEAR(numf(info, "view_count"), 12345, 0.001);
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_id(info, 0), "360p-ts");
        CHECK_EQ(fmt_str(info, 0, "ext"), "ts");
        CHECK_NEAR(fmt_num(info, 0, "source_preference"), -1, 0.001);
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/stream/360p.ts");
        CHECK_NEAR(fmt_num(info, 0, "tbr"), 800, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "duration"), 1369.6, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "width"), 640, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "height"), 360, 0.001);
        CHECK_EQ(fmt_str(info, 0, "vcodec"), "avc1.4d401e");
        CHECK_EQ(fmt_str(info, 0, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_id(info, 1), "720p-mp4");
        CHECK_EQ(fmt_str(info, 1, "ext"), "mp4");
        CHECK_NEAR(fmt_num(info, 1, "source_preference"), 1, 0.001);
        CHECK_EQ(fmt_url(info, 1), "https://cdn.example.com/stream/abc/videos/720p.mp4");
        CHECK_NEAR(fmt_num(info, 1, "tbr"), 2500, 0.001);
        CHECK_EQ(subs_url(info, "en"), "https://cdn.example.com/stream/abc/subtitles/en.srt");
        CHECK_EQ(subs_str(info, "en", 0, "ext"), "srt");
    }
    {
        auto info = extract_url("https://www.stream.cz/kdo-to-mluvi/kdo-to-mluvi-velke-odhaleni-prinasi-novy-porad-uz-od-25-srpna-64087937", ctx);
        CHECK_EQ(strf(info, "id"), "64087937");
        CHECK_EQ(strf(info, "title"), "Kdo to mluví?");
        CHECK_EQ(strf(info, "description"), "Stream desc 2");
        CHECK_NEAR(numf(info, "duration"), 50.2, 0.001);
        CHECK_NEAR(numf(info, "view_count"), 999, 0.001);
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_url(info, 1), "https://cdn.example.com/stream/def/videos/720p.mp4");
        CHECK_EQ(subs_url(info, "en"), "https://cdn.example.com/stream/def/subtitles/en.srt");
    }
    // ---- NHL ----
    {
        auto info = extract_url("https://www.nhl.com/video/anisimov-cleans-up-mess/t-277752844/c-43663503", ctx);
        CHECK_EQ(strf(info, "id"), "43663503");
        CHECK_EQ(strf(info, "title"), "Anisimov cleans up mess");
        CHECK_EQ(strf(info, "description"), "NHL desc");
        CHECK_NEAR(numf(info, "timestamp"), 1461288600, 0.001);
        CHECK_NEAR(numf(info, "duration"), 150, 0.001);
        CHECK_EQ(arr_size(info, "formats"), 3);
        CHECK_EQ(fmt_id(info, 0), "http-720p");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/nhl/video_2500k.mp4");
        CHECK_NEAR(fmt_num(info, 0, "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "tbr"), 2500, 0.001);
        CHECK_EQ(fmt_id(info, 1), "hls-800");
        CHECK_EQ(fmt_url(info, 1), "https://cdn.example.com/nhl/low.m3u8");
        CHECK_EQ(fmt_id(info, 2), "hls-2500");
        CHECK_EQ(arr_size(info, "thumbnails"), 2);
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/nhl/thumb1.jpg");
        CHECK_NEAR(thumb_num(info, 0, "width"), 640, 0.001);
        CHECK_EQ(thumb_url(info, 1), "https://cdn.example.com/nhl/thumb2.jpg");
        CHECK_NEAR(thumb_num(info, 1, "height"), 720, 0.001);
    }
    {
        auto info = extract_url("https://www.nhl.com/news/dennis-wideman-suspended/c-278258934", ctx);
        CHECK_EQ(strf(info, "id"), "40784403");
        CHECK_EQ(strf(info, "title"), "Wideman suspended by NHL");
        CHECK_EQ(arr_size(info, "formats"), 3);
    }
    {
        auto info = extract_url("https://www.nhl.com/news/some-news/c-278258935", ctx);
        CHECK_EQ(strf(info, "id"), "40784404");
        CHECK_EQ(strf(info, "title"), "First video");
    }
    {
        auto info = extract_url("https://www.wch2016.com/video/caneur-best-of-game-2-micd-up/t-281230378/c-44983703", ctx);
        CHECK_EQ(strf(info, "id"), "44983703");
        CHECK_EQ(strf(info, "title"), "WCH video");
    }
    // ---- Rule34Video ----
    {
        auto info = extract_url("https://rule34video.com/video/3065157/shot-it-mmd-hmv/", ctx);
        CHECK_EQ(strf(info, "id"), "3065157");
        CHECK_EQ(strf(info, "title"), "Shot It-(mmd hmv)");
        CHECK_EQ(strf(info, "thumbnail"), "https://rule34video.com/contents/videos_screenshots/3065000/3065157/preview.jpg");
        CHECK_NEAR(numf(info, "duration"), 347, 0.001);
        CHECK_NEAR(numf(info, "view_count"), 12345, 0.001);
        CHECK_NEAR(numf(info, "like_count"), 678, 0.001);
        CHECK_NEAR(numf(info, "comment_count"), 42, 0.001);
        CHECK_EQ(strf(info, "description"), "https://discord.gg/aBqPrHSHvv");
        CHECK_NEAR(numf(info, "timestamp"), 1639872000, 0.001);
        CHECK_NEAR(numf(info, "age_limit"), 18, 0.001);
        CHECK_EQ(arr_size(info, "categories"), 3);
        CHECK_EQ(arr_str(info, "categories", 0), "3D");
        CHECK_EQ(arr_str(info, "categories", 1), "MMD");
        CHECK_EQ(arr_str(info, "categories", 2), "iwara");
        CHECK_EQ(arr_size(info, "creators"), 1);
        CHECK_EQ(arr_str(info, "creators", 0), "WildeerStudio");
        CHECK_EQ(strf(info, "uploader"), "Sweet HMV");
        CHECK_EQ(strf(info, "uploader_url"), "https://rule34video.com/members/22119/");
        CHECK_EQ(arr_size(info, "tags"), 2);
        CHECK_EQ(arr_str(info, "tags", 0), "mmd");
        CHECK_EQ(arr_str(info, "tags", 1), "hmv");
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_url(info, 0), "https://cdn.rule34video.com/videos/3065157/3065157-720p.mp4?download=true&x=1");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp4");
        CHECK_NEAR(fmt_num(info, 0, "quality"), 720, 0.001);
        CHECK_EQ(fmt_url(info, 1), "https://cdn.rule34video.com/videos/3065157/3065157-360p.mp4?download=true&x=1");
        CHECK_NEAR(fmt_num(info, 1, "quality"), 360, 0.001);
    }

    return test_finish("test_extractors_group26");
}
