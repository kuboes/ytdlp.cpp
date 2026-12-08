// Tests for src/extractors_group21.cpp (site extractors, group 21).
// The fetcher serves canned pages, so no real site is contacted.
// Fixtures are the same canned pages/JSON as in
// cpp/scripts/oracle_group21.py; expected values are from
// cpp/scripts/oracle_group21.out (fresh run).
#include "extractor_base.hpp"
#include "extractors_group21.hpp"
#include "utils_url.hpp"

#include <functional>
#include <memory>
#include <set>
#include <string>

#include <openssl/evp.h>

#include "test_common.hpp"

using namespace ytdlp;

static const char* kM3u8Master = R"JSON(#EXTM3U
#EXT-X-VERSION:3
#EXT-X-STREAM-INF:BANDWIDTH=800000,RESOLUTION=640x360,CODECS="avc1.4d401e,mp4a.40.2"
low.m3u8
#EXT-X-STREAM-INF:BANDWIDTH=2500000,RESOLUTION=1280x720,CODECS="avc1.64001f,mp4a.40.2"
high.m3u8
)JSON";

static const char* kM3u8Media = R"JSON(#EXTM3U
#EXT-X-VERSION:3
#EXT-X-TARGETDURATION:10
#EXT-X-MEDIA-SEQUENCE:0
#EXTINF:10.0,
seg1.ts
#EXTINF:10.0,
seg2.ts
)JSON";

static const char* kMpd = R"JSON(<?xml version="1.0" encoding="UTF-8"?>
<MPD xmlns="urn:mpeg:dash:schema:mpd:2011" mediaPresentationDuration="PT60S" type="static">
  <Period id="p0" duration="PT60S">
    <AdaptationSet mimeType="video/mp4" contentType="video">
      <SegmentTemplate timescale="1" duration="6" media="seg-$Number$.m4s" initialization="init-$Bandwidth$.m4s"/>
      <Representation id="v720" bandwidth="2500000" width="1280" height="720" codecs="avc1.64001f" frameRate="30"/>
      <Representation id="v360" bandwidth="800000" width="640" height="360" codecs="avc1.4d401e"/>
    </AdaptationSet>
  </Period>
</MPD>)JSON";

static const char* kDplayToken = R"JSON({"data": {"attributes": {"token": "dplay-token-1"}}})JSON";
static const char* kDplayVideo = R"JSON({"data": {"id": "13628", "attributes": {"name": "Svensken lär sig njuta av livet", "description": "DPlay desc", "videoDuration": 2649856, "publishStart": "2013-04-08T10:00:00Z", "seasonNumber": 1, "episodeNumber": 1}}, "included": [{"type": "channel", "attributes": {"name": "Kanal 5"}}, {"type": "image", "attributes": {"src": "https://cdn.example.com/dplay/thumb.jpg", "width": 640, "height": 360}}, {"type": "show", "attributes": {"name": "Nugammalt - 77 händelser som format Sverige"}}, {"type": "tag", "attributes": {"name": "history"}}, {"type": "tag", "attributes": {"name": "sweden"}}]})JSON";
static const char* kDplayPlayback = R"JSON({"data": {"attributes": {"streaming": {"hls": {"url": "https://cdn.example.com/dplay/index.m3u8"}, "dash": {"url": "https://cdn.example.com/dplay/index.mpd"}}}}})JSON";
static const char* kDplayPlaybackV3 = R"JSON({"data": {"attributes": {"streaming": [{"type": "hls", "url": "https://cdn.example.com/dplay/index.m3u8"}, {"type": "dash", "url": "https://cdn.example.com/dplay/index.mpd"}]}}})JSON";
static const char* kDplayVideoGo = R"JSON({"data": {"id": "5352642", "attributes": {"name": "Trapped in a Twister", "description": "Twisters destroy Midwest towns.", "videoDuration": 2490237, "publishStart": "2024-07-15T10:00:00Z", "seasonNumber": 1, "episodeNumber": 1}}, "included": [{"type": "channel", "attributes": {"name": "Discovery"}}, {"type": "image", "attributes": {"src": "https://cdn.example.com/dplay/go-thumb.jpg", "width": 1280, "height": 720}}, {"type": "show", "attributes": {"name": "In The Eye Of The Storm"}}]})JSON";
static const char* kDplayVideoIn = R"JSON({"data": {"id": "27104", "attributes": {"name": "Fugu and More", "description": "The Japanese catch the deadliest fish.", "videoDuration": 1319320, "publishStart": "2020-02-21T10:00:00Z", "seasonNumber": 8, "episodeNumber": 2}}, "included": [{"type": "channel", "attributes": {"name": "Discovery Channel"}}, {"type": "image", "attributes": {"src": "https://cdn.example.com/dplay/in-thumb.jpg", "width": 640, "height": 360}}, {"type": "show", "attributes": {"name": "How Do They Do It?"}}]})JSON";
static const char* kDplayVideoDe = R"JSON({"data": {"id": "4756322", "attributes": {"name": "German Gold", "description": "DMAX desc", "videoDuration": 2648000, "publishStart": "2023-05-17T10:00:00Z", "seasonNumber": 5, "episodeNumber": 1}}, "included": [{"type": "channel", "attributes": {"name": "DMAX"}}, {"type": "image", "attributes": {"src": "https://cdn.example.com/dplay/de-thumb.jpg", "width": 640, "height": 360}}, {"type": "show", "attributes": {"name": "Goldrausch in Australien"}}, {"type": "tag", "attributes": {"name": "goldrausch"}}]})JSON";
static const char* kDplayMetaDe = R"JSON({"uid": "DCB331270001100", "taxonomies": [{"category": "genre", "title": " Gold "}, {"category": "genre", "title": "Schatzsucher"}, {"category": "other", "title": "Ignored"}]})JSON";
static const char* kDplayShowIt = R"JSON({"included": [{}, {"attributes": {"component": {"mandatoryParams": "showId=98765", "filters": [{"options": [{"id": 1}, {"id": 2}]}]}}}]})JSON";
static const char* kDplaySeasonIt = R"JSON({"meta": {"totalPages": 1}, "data": [{"id": "111", "attributes": {"path": "deal-with-it-show/episode-one"}}, {"id": "222", "attributes": {"path": "deal-with-it-show/episode-two"}}]})JSON";
static const char* kDplayShowIn = R"JSON({"included": [{}, {}, {}, {}, {"attributes": {"component": {"mandatoryParams": "showId=54321", "filters": [{"options": [{"id": 3}]}]}}}]})JSON";
static const char* kDplaySeasonIn = R"JSON({"meta": {"totalPages": 1}, "data": [{"id": "333", "attributes": {"path": "how-do-they-do-it/fugu-and-more"}}]})JSON";

static const char* kDmToken = R"JSON({"access_token": "dm-token-1", "token_type": "Bearer"})JSON";
static const char* kDmMedia = R"JSON({"data": {"media": {"description": "Office Christmas Party Review", "geoblockedCountries": {"allowed": []}, "xid": "x5kesuj", "stats": {"likes": {"total": 42}, "views": {"total": 1000}}}}})JSON";
static const char* kDmMetadata = R"JSON({"title": "Office Christmas Party Review", "duration": 187, "created_time": 1493651285, "owner": {"screenname": "Deadline", "id": "x1xm8ri"}, "explicit": false, "tags": ["comedy", "review"], "qualities": {"720": [{"type": "application/x-mpegURL", "url": "https://cdn.example.com/dm/index.m3u8"}], "480": [{"type": "video/mp4", "url": "https://cdn.example.com/dm/video480.mp4"}]}, "posters": {"720": "https://cdn.example.com/dm/poster720.jpg"}, "thumbnails": {"360": "https://cdn.example.com/dm/thumb360.jpg"}, "subtitles": {"data": {"en": {"urls": ["https://cdn.example.com/dm/en.vtt"]}}}})JSON";
static const char* kDmPlaylist = R"JSON({"data": {"collection": {"videos": {"edges": [{"node": {"xid": "xaaa111", "url": "https://www.dailymotion.com/video/xaaa111"}}, {"node": {"xid": "xbbb222", "url": "https://www.dailymotion.com/video/xbbb222"}}]}}}})JSON";
static const char* kDmSearch = R"JSON({"data": {"search": {"videos": {"edges": [{"node": {"xid": "xccc333"}}, {"node": {"xid": "xddd444"}}]}}}})JSON";
static const char* kDmUser = R"JSON({"data": {"channel": {"videos": {"edges": [{"node": {"xid": "xeee555", "url": "https://www.dailymotion.com/video/xeee555"}}]}}}})JSON";

static const char* kDreisatPage = R"JSON(<html><body><div data-zdfplayer-jsb='{"content": "https://api.zdf.de/content/documents/231124_traumziele.json", "apiToken": "zdf-token-1"}'></div></body></html>)JSON";
static const char* kDreisatContent = R"JSON({"title": "Traumziele Südostasiens (1/2): Die Philippinen und Vietnam", "teaserHeadline": "Traumziele teaser", "leadParagraph": "Dreisat desc", "editorialDate": "2025-05-22T10:00:00Z", "teaserImageRef": {"layouts": {"768x432": "https://cdn.example.com/3sat/thumb768.jpg", "original": "https://cdn.example.com/3sat/thumb-orig.jpg"}}, "mainVideoContent": {"http://zdf.de/rels/target": {"duration": 2625, "aspectRatio": "16:9", "streamAnchorTag": [{"anchorOffset": 0.0, "anchorLabel": "Intro"}, {"anchorOffset": 120.5, "anchorLabel": "Chapter 2"}], "streams": {"default": {"http://zdf.de/rels/streams/ptmd": "https://api.zdf.de/tmd/2/android_native_6/vod/ptmd/mediathek/231124_traumziele"}}}}, "programmeItem": [{"http://zdf.de/rels/target": {"episodeNumber": 1, "contentId": "POS_cc7ff51c-98cf-4d12-b99d-f7a551de1c95", "http://zdf.de/rels/cmdm/series": {"seriesUuid": "series-uuid-1", "seriesTitle": "Traumziele"}, "http://zdf.de/rels/cmdm/season": {"seasonUuid": "season-uuid-1", "seasonTitle": "Season 1", "seasonNumber": 1}}}]})JSON";
static const char* kDreisatPtmd = R"JSON({"basename": "231124_traumziele_philippinen_und_vietnam_dokreise", "attributes": {"duration": {"value": 2625000}}, "captions": [{"uri": "https://cdn.example.com/3sat/de.vtt", "language": "deu"}], "priorityList": [{"formitaeten": [{"type": "hls", "qualities": [{"mimeCodec": "avc1.64001f,mp4a.40.2", "highestVerticalResolution": 720, "audio": {"tracks": [{"uri": "https://cdn.example.com/3sat/index.m3u8", "class": "main", "language": "deu"}]}}]}, {"type": "http", "qualities": [{"mimeCodec": "avc1.64001f,mp4a.40.2", "highestVerticalResolution": 720, "audio": {"tracks": [{"uri": "https://cdn.example.com/3sat/video_720k_720.mp4", "class": "main", "language": "deu", "filesize": 123456}]}}]}]}]})JSON";

static const char* kDuoplayEpisodePage = R"JSON(<html><body><video-player manifest-url="https://cdn.example.com/duoplay/index.m3u8" :episode='{"title": "Mõrvad Männikülas", "subtitle": "Timukas, teine osa", "synopsis": "Duoplay desc", "images": {"original": "https://cdn.example.com/duoplay/thumb.jpg"}, "airtime": "2025-01-25T20:30:00", "cast": "Alfred Molina, Rossif Sutherland", "year": 2022, "category": "series", "telecast_id": "10162", "season_id": 1, "episode_nr": 8, "episode_id": "8"}'></video-player></body></html>)JSON";
static const char* kDuoplayMoviePage = R"JSON(<html><body><video-player manifest-url="https://cdn.example.com/duoplay/index.m3u8" :episode='{"title": "Estonia - 27 aastat vastamata küsimusi", "synopsis": "Movie desc", "images": {"original": "https://cdn.example.com/duoplay/mthumb.jpg"}, "airtime": "2025-09-28T20:00:00", "cast": "Actor One, Actor Two", "year": 2021, "category": "film", "telecast_id": "7573", "season_id": 0, "episode_nr": 0, "episode_id": "0"}'></video-player></body></html>)JSON";
static const char* kDuoplaySession = R"JSON({"session": "duoplay-session-1"})JSON";

static const char* kDetikPage = R"JSON(<html><head>
<meta property="og:title" content="Video CNN Indonesia - Momen Charles">
<meta property="og:description" content="Detik desc">
<meta name="video_id" content="846189">
<meta name="dtk:video_id" content="846189">
<meta name="duration" content="83">
<meta name="dtk:publishdateunix" content="1662869995000">
<meta name="dtk:createdateunix" content="1662869995000">
<meta name="dtk:author" content="REUTERS - desk">
<meta name="keywords" content="raja charles, raja charles iii">
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "LD title", "description": "LD desc", "thumbnailUrl": "https://cdn.example.com/detik/thumb.jpg", "uploadDate": "2022-09-11T10:00:00Z"}</script>
</head><body>
<script src="https://cdn.detik.net.id/detikVideo/player.js"> {videoUrl: 'https://cdn.example.com/detik/index.m3u8', imageUrl: 'https://cdn.example.com/detik/thumb2.jpg'} </script>
</body></html>)JSON";
static const char* kDetikFlowplayerPage = R"JSON(<html><head>
<meta property="og:title" content="Flowplayer title">
<meta property="og:description" content="Flowplayer desc">
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "LD title 2", "description": "LD desc 2", "thumbnailUrl": "https://cdn.example.com/detik/fthumb.jpg", "uploadDate": "2022-09-11T10:00:00Z"}</script>
</head><body>
<script src="https://awscdn.detik.net.id/flowplayer/player.js"> {'videoUrl': 'https://cdn.example.com/detik/flow.m3u8', 'imageUrl': 'https://cdn.example.com/detik/flowthumb.jpg'} </script>
<p>identifier : 'flow-id-99'</p>
</body></html>)JSON";

// JWT with exp 4102444800 (same as the oracle's _jwt()).
static const char* kDchJwt = "eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9.eyJleHAiOjQxMDI0NDQ4MDB9.sig";
static const char* kDchConcert = R"JSON({"title": "Kirill Petrenko conducts Mendelssohn and Shostakovich", "_embedded": {"videos": [{"id": "53785-1", "title": "Work 1", "name_composer": "Mendelssohn", "duration_total": 1000, "date": {"published": 1624548600}, "short_description": "Work 1 desc", "cuepoints": [], "_links": {"streams": {"href": "//api.digitalconcerthall.com/v2/streams/53785-1"}}}, {"id": "53785-2", "title": "Work 2", "name_composer": "Shostakovich", "duration_total": 1500, "date": {"published": 1624548600}, "short_description": "Work 2 desc", "cuepoints": [], "_links": {"streams": {"href": "//api.digitalconcerthall.com/v2/streams/53785-2"}}}, {"id": "53785-3", "title": "Interview", "name_composer": null, "duration_total": 500, "date": {"published": 1624548600}, "short_description": "Interview desc", "cuepoints": [], "_links": {"streams": {"href": "//api.digitalconcerthall.com/v2/streams/53785-3"}}}]}, "_links": {"artist": [{"name": "Berliner Philharmoniker"}, {"name": "Kirill Petrenko"}]}, "image": {"thumb": "https://images.digitalconcerthall.com/cms/thumbnails/t_{width}x{height}.jpg"}})JSON";
static const char* kDchConcertOne = R"JSON({"title": "[Magic Night]", "_embedded": {"videos": [{"id": "53201-1", "title": "[Magic Night]", "name_composer": "Kurt Weill", "duration_total": 2798, "date": {"published": 1624548600}, "short_description": "One desc", "cuepoints": [{"time": 0, "duration": 100, "text": "Start"}, {"time": 100, "duration": 50, "text": "Part 2"}], "_links": {"streams": {"href": "//api.digitalconcerthall.com/v2/streams/53201-1"}}}]}, "_links": {"artist": [{"name": "Members of the Berliner Philharmoniker"}, {"name": "Simon Rössler"}]}, "image": {"thumb": "https://images.digitalconcerthall.com/cms/thumbnails/t_{width}x{height}.jpg"}})JSON";
static const char* kDchFilm = R"JSON({"id": "388", "title": "The Berliner Philharmoniker and Frank Peter Zimmermann", "short_description": "Film desc", "_links": {"artist": [{"name": "Frank Peter Zimmermann"}], "streams": {"href": "//api.digitalconcerthall.com/v2/streams/388"}}, "image": {"thumb": "https://images.digitalconcerthall.com/cms/thumbnails/f_{width}x{height}.jpg"}, "duration_total": 3600, "date": {"published": 1657785600}, "cuepoints": []})JSON";
static const char* kDchStreams = R"JSON({"channel": [{"stream": [{"url": "https://cdn.example.com/dch/index.m3u8"}]}], "short_description": "Stream desc"})JSON";
static const char* kDchOauthDevice = R"JSON({"access_token": "eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9.eyJleHAiOjQxMDI0NDQ4MDB9.sig"})JSON";
static const char* kDchOauthRefresh = R"JSON({"access_token": "eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9.eyJleHAiOjQxMDI0NDQ4MDB9.sig", "refresh_token": "new-refresh-token"})JSON";

static const char* kDangalUserId = "0123456789abcdef0123456789abcdef";
static const char* kDangalMetadata = R"JSON({"data": {"content_id": "647c61dc1e7171310dcd49b4", "display_title": "EP 1 | KITANI MOHABBAT HAI SEASON 2", "title": "EP 1 | KITANI MOHABBAT HAI SEASON 2", "show_name": "Season 2", "catalog_id": "645c9ea41e717158ca574966", "duration": 2325, "release_date_uts": 1262304000}})JSON";
static const char* kDangalDetails = R"JSON({"data": {"adaptive_url": "https://cdn.example.com/dangal/index.m3u8"}})JSON";
static const char* kDangalSeasonInfo = R"JSON({"data": {"subcategories": [{"friendly_id": "ep-01-30-1"}, {"friendly_id": "ep-31-60-1"}]}})JSON";
static const char* kDangalEpisodes = R"JSON({"data": {"items": [{"friendly_id": "kitani-mohabbat-hai-season-2-ep-number-01", "content_id": "647c61dc1e7171310dcd49b4", "display_title": "EP 1 | KITANI MOHABBAT HAI SEASON 2", "title": "EP 1", "show_name": "Season 2", "catalog_id": "645c9ea41e717158ca574966", "duration": 2325, "release_date_uts": 1262304000}, {"friendly_id": "kitani-mohabbat-hai-season-2-ep-number-02", "content_id": "647c61dc1e7171310dcd49b5", "display_title": "EP 2 | KITANI MOHABBAT HAI SEASON 2", "title": "EP 2", "show_name": "Season 2", "catalog_id": "645c9ea41e717158ca574966", "duration": 2400, "release_date_uts": 1262390400}]}})JSON";

static const char* kDropoutPage = R"JSON(<html><head><meta name="description" content="Dropout desc">
<meta property="og:image" content="https://vhx.imgix.net/dropout/thumb.jpg?auto=format"></head><body>
<script>var embed_url: 'https://embed.vhx.tv/videos/738153?autoplay=1';</script>
<div id="watch-info"><div class="video-title">Yes or No</div>
<div class="text"><span class="site-font-secondary-color">Season 2, Episode 6</span></div>
<div class="series-title">Game Changer</div>
<span data-meta-field-name="release_dates" data-meta-field-value="May 8, 2020"></span>
</div></body></html>)JSON";
static const char* kDropoutSeasonPage = R"JSON(<html><body>
<a class="browse-item-link" href="https://watch.dropout.tv/game-changer/season:2/videos/yes-or-no">ep1</a>
<a class="browse-item-link" href="https://watch.dropout.tv/game-changer/season:2/videos/no-or-yes">ep2</a>
</body></html>)JSON";
static const char* kDropoutSeasonEmpty = "<html><body></body></html>";

static bool starts_with(const std::string& s, const std::string& prefix) {
    return s.rfind(prefix, 0) == 0;
}

static std::string md5_hex_of(const std::string& input) {
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int len = 0;
    EVP_MD_CTX* ctx = EVP_MD_CTX_new();
    EVP_DigestInit_ex(ctx, EVP_md5(), nullptr);
    EVP_DigestUpdate(ctx, input.data(), input.size());
    EVP_DigestFinal_ex(ctx, digest, &len);
    EVP_MD_CTX_free(ctx);
    static const char* h = "0123456789abcdef";
    std::string out;
    for (unsigned int i = 0; i < len; ++i) {
        out += h[digest[i] >> 4];
        out += h[digest[i] & 15];
    }
    return out;
}

// Extract a string field from a compact JSON object body.
static std::string json_str_field(const std::string& body, const std::string& key) {
    std::string needle = "\"" + key + "\":\"";
    size_t pos = body.find(needle);
    if (pos == std::string::npos) return std::string();
    size_t start = pos + needle.size();
    size_t end = body.find('"', start);
    return body.substr(start, end - start);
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
        std::string body = req.data.value_or("");
        if (starts_with(url, "https://disco-api.dplay.se/token"))
            return FetchResult{kDplayToken, url};
        if (starts_with(url, "https://disco-api.dplay.se/content/videos/"))
            return FetchResult{kDplayVideo, url};
        if (starts_with(url, "https://disco-api.dplay.se/playback/videoPlaybackInfo/"))
            return FetchResult{kDplayPlayback, url};
        if (starts_with(url, "https://us1-prod-direct.go.discovery.com/token"))
            return FetchResult{kDplayToken, url};
        if (starts_with(url, "https://us1-prod-direct.go.discovery.com/content/videos/"))
            return FetchResult{kDplayVideoGo, url};
        if (starts_with(url, "https://us1-prod-direct.go.discovery.com/playback/v3/videoPlaybackInfo"))
            return FetchResult{kDplayPlaybackV3, url};
        if (starts_with(url, "https://us1-prod-direct.discoveryplus.com/token"))
            return FetchResult{kDplayToken, url};
        if (starts_with(url, "https://us1-prod-direct.discoveryplus.com/content/videos/"))
            return FetchResult{kDplayVideoGo, url};
        if (starts_with(url, "https://us1-prod-direct.discoveryplus.com/playback/v3/videoPlaybackInfo"))
            return FetchResult{kDplayPlaybackV3, url};
        if (starts_with(url, "https://ap2-prod-direct.discoveryplus.in/token"))
            return FetchResult{kDplayToken, url};
        if (starts_with(url, "https://ap2-prod-direct.discoveryplus.in/content/videos/"))
            return FetchResult{kDplayVideoIn, url};
        if (starts_with(url, "https://ap2-prod-direct.discoveryplus.in/playback/v3/videoPlaybackInfo"))
            return FetchResult{kDplayPlaybackV3, url};
        if (starts_with(url, "https://ap2-prod-direct.discoveryplus.in/cms/routes/show/"))
            return FetchResult{kDplayShowIn, url};
        if (starts_with(url, "https://ap2-prod-direct.discoveryplus.in/content/videos"))
            return FetchResult{kDplaySeasonIn, url};
        if (starts_with(url, "https://de-api.loma-cms.com/feloma/videos/"))
            return FetchResult{kDplayMetaDe, url};
        if (starts_with(url, "https://eu1-prod.disco-api.com/token"))
            return FetchResult{kDplayToken, url};
        if (starts_with(url, "https://eu1-prod.disco-api.com/content/videos/"))
            return FetchResult{kDplayVideoDe, url};
        if (starts_with(url, "https://eu1-prod.disco-api.com/playback/v3/videoPlaybackInfo"))
            return FetchResult{kDplayPlaybackV3, url};
        if (starts_with(url, "https://disco-api.discoveryplus.it/token"))
            return FetchResult{kDplayToken, url};
        if (starts_with(url, "https://disco-api.discoveryplus.it/cms/routes/programmi/"))
            return FetchResult{kDplayShowIt, url};
        if (starts_with(url, "https://disco-api.discoveryplus.it/content/videos"))
            return FetchResult{kDplaySeasonIt, url};
        if (starts_with(url, "https://eu1-prod-direct.discoveryplus.com/token"))
            return FetchResult{kDplayToken, url};
        if (starts_with(url, "https://eu1-prod-direct.discoveryplus.com/content/videos/"))
            return FetchResult{kDplayVideoDe, url};
        if (starts_with(url, "https://eu1-prod-direct.discoveryplus.com/playback/v3/videoPlaybackInfo"))
            return FetchResult{kDplayPlaybackV3, url};
        if (starts_with(url, "https://graphql.api.dailymotion.com/oauth/token"))
            return FetchResult{kDmToken, url};
        if (starts_with(url, "https://graphql.api.dailymotion.com/")) {
            if (body.find("SEARCH_QUERY") != std::string::npos) return FetchResult{kDmSearch, url};
            if (body.find("collection(") != std::string::npos) return FetchResult{kDmPlaylist, url};
            if (body.find("channel(") != std::string::npos) return FetchResult{kDmUser, url};
            return FetchResult{kDmMedia, url};
        }
        if (starts_with(url, "https://www.dailymotion.com/player/metadata/video/"))
            return FetchResult{kDmMetadata, url};
        if (starts_with(url, "https://api.zdf.de/content/documents/"))
            return FetchResult{kDreisatContent, url};
        if (starts_with(url, "https://api.zdf.de/tmd/2/android_native_6/vod/ptmd/mediathek/231124_traumziele"))
            return FetchResult{kDreisatPtmd, url};
        if (starts_with(url, "https://sts.euddn.net/session/register"))
            return FetchResult{kDuoplaySession, url};
        if (starts_with(url, "https://api.digitalconcerthall.com/v2/oauth2/token")) {
            if (body.find("grant_type=refresh_token") != std::string::npos)
                return FetchResult{kDchOauthRefresh, url};
            return FetchResult{kDchOauthDevice, url};
        }
        if (starts_with(url, "https://api.digitalconcerthall.com/v2/concert/53201"))
            return FetchResult{kDchConcertOne, url};
        if (starts_with(url, "https://api.digitalconcerthall.com/v2/concert/53785"))
            return FetchResult{kDchConcert, url};
        if (starts_with(url, "https://api.digitalconcerthall.com/v2/film/388"))
            return FetchResult{kDchFilm, url};
        if (starts_with(url, "https://api.digitalconcerthall.com/v2/streams/"))
            return FetchResult{kDchStreams, url};
        if (starts_with(url, "https://ottapi.dangalplay.com/catalogs/shows/kitani-mohabbat-hai-season-2/episodes/"))
            return FetchResult{kDangalMetadata, url};
        if (starts_with(url, "https://ottapi.dangalplay.com/catalogs/shows/items/kitani-mohabbat-hai-season-1.gzip"))
            return FetchResult{kDangalSeasonInfo, url};
        if (starts_with(url, "https://ottapi.dangalplay.com/catalogs/shows/items/kitani-mohabbat-hai-season-1/subcategories/"))
            return FetchResult{kDangalEpisodes, url};
        if (starts_with(url, "https://ottapi.dangalplay.com/v2/users/get_all_details.gzip")) {
            // Validate the MD5-signed request body, as the oracle does.
            std::string catalog = json_str_field(body, "catalog_id");
            std::string content = json_str_field(body, "content_id");
            std::string ts = json_str_field(body, "ts");
            std::string md5 = json_str_field(body, "md5");
            std::string expect = md5_hex_of(catalog + content + std::string(kDangalUserId) +
                                            ts + "f53d31a4377e4ef31fa0");
            if (catalog != "645c9ea41e717158ca574966" ||
                content != "647c61dc1e7171310dcd49b4" || md5 != expect)
                return std::nullopt;
            return FetchResult{kDangalDetails, url};
        }
        if (starts_with(url, "https://www.3sat.de/dokumentation/reise/traumziele-suedostasiens-die-philippinen-und-vietnam-102.html"))
            return FetchResult{kDreisatPage, url};
        if (starts_with(url, "https://duoplay.ee/10162/morvad-mannikulas"))
            return FetchResult{kDuoplayEpisodePage, url};
        if (starts_with(url, "https://duoplay.ee/7573/estonia-27-aastat-vastamata-kusimusi"))
            return FetchResult{kDuoplayMoviePage, url};
        if (starts_with(url, "https://watch.dropout.tv/game-changer/season:2/videos/yes-or-no"))
            return FetchResult{kDropoutPage, url};
        if (starts_with(url, "https://watch.dropout.tv/dimension-20-fantasy-high/season:1")) {
            if (url.find("page=2") != std::string::npos)
                return FetchResult{kDropoutSeasonEmpty, url};
            return FetchResult{kDropoutSeasonPage, url};
        }
        if (url.find(".m3u8") != std::string::npos) return FetchResult{kM3u8Master, url};
        if (url.find(".mpd") != std::string::npos) return FetchResult{kMpd, url};
        if (url.find(".mp4") != std::string::npos) return FetchResult{"", url};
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
static size_t arr_size(const Value& v, const char* key) {
    const Value* f = v.find(key);
    return (f && f->is_array()) ? f->as_array().size() : 0;
}
static std::string fmt_id(const Value& info, size_t i) {
    const Value* f = getf(info, "formats");
    if (!f || !f->is_array() || i >= f->as_array().size()) return std::string("\x01");
    return strf(f->as_array()[i], "format_id");
}
static std::string entry_str(const Value& info, size_t i, const char* key) {
    const Value* e = getf(info, "entries");
    if (!e || !e->is_array() || i >= e->as_array().size()) return std::string("\x01");
    return strf(e->as_array()[i], key);
}
static std::string thumb_url(const Value& info, size_t i) {
    const Value* f = getf(info, "thumbnails");
    if (!f || !f->is_array() || i >= f->as_array().size()) return std::string("\x01");
    return strf(f->as_array()[i], "url");
}

int main() {
    auto ctx = ctx_for();

    {
        auto info = extract_url("https://www.dplay.se/videos/nugammalt-77-handelser-som-format-sverige/nugammalt-77-handelser-som-format-sverige-101", ctx);
        CHECK_EQ(strf(info, "id"), "13628");
        CHECK_EQ(strf(info, "title"), "Svensken lär sig njuta av livet");
        CHECK_NEAR(numf(info, "duration"), 2649.856, 0.01);
        CHECK_EQ(numf(info, "timestamp"), 1365415200);
        CHECK_EQ(strf(info, "series"), "Nugammalt - 77 händelser som format Sverige");
        CHECK_EQ(numf(info, "season_number"), 1);
        CHECK_EQ(numf(info, "episode_number"), 1);
        CHECK_EQ(strf(info, "creator"), "Kanal 5");
        CHECK_EQ(arr_size(info, "tags"), 2u);
        CHECK_EQ(arr_size(info, "thumbnails"), 1u);
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/dplay/thumb.jpg");
        CHECK_EQ(arr_size(info, "formats"), 4u);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_id(info, 1), "hls-2500");
        CHECK_EQ(fmt_id(info, 2), "dash-v720");
        CHECK_EQ(fmt_id(info, 3), "dash-v360");
    }
    {
        auto info = extract_url("https://go.discovery.com/video/in-the-eye-of-the-storm-discovery-atve-us/trapped-in-a-twister", ctx);
        CHECK_EQ(strf(info, "id"), "5352642");
        CHECK_EQ(strf(info, "title"), "Trapped in a Twister");
        CHECK_EQ(numf(info, "timestamp"), 1721037600);
        CHECK_NEAR(numf(info, "duration"), 2490.237, 0.01);
        CHECK_EQ(arr_size(info, "formats"), 4u);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_id(info, 3), "dash-v360");
    }
    {
        auto info = extract_url("https://www.discoveryplus.com/video/property-brothers-forever-home/food-and-family", ctx);
        CHECK_EQ(strf(info, "id"), "5352642");
        CHECK_EQ(strf(info, "title"), "Trapped in a Twister");
        CHECK_EQ(arr_size(info, "formats"), 4u);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_id(info, 1), "hls-2500");
    }
    {
        auto info = extract_url("https://www.discoveryplus.in/videos/how-do-they-do-it/fugu-and-more?seasonId=8&type=EPISODE", ctx);
        CHECK_EQ(strf(info, "id"), "27104");
        CHECK_EQ(strf(info, "title"), "Fugu and More");
        CHECK_EQ(numf(info, "timestamp"), 1582279200);
        CHECK_NEAR(numf(info, "duration"), 1319.32, 0.01);
        CHECK_EQ(numf(info, "season_number"), 8);
        CHECK_EQ(numf(info, "episode_number"), 2);
        CHECK_EQ(arr_size(info, "formats"), 4u);
    }
    {
        auto info = extract_url("https://dmax.de/sendungen/goldrausch-in-australien/german-gold", ctx);
        CHECK_EQ(strf(info, "id"), "4756322");
        CHECK_EQ(strf(info, "title"), "German Gold");
        CHECK_EQ(numf(info, "timestamp"), 1684317600);
        CHECK_EQ(numf(info, "season_number"), 5);
        CHECK_EQ(numf(info, "episode_number"), 1);
        CHECK_EQ(strf(info, "creator"), "DMAX");
        CHECK_EQ(arr_size(info, "tags"), 1u);
        CHECK_EQ(arr_size(info, "formats"), 4u);
    }
    {
        auto info = extract_url("https://www.discoveryplus.com/it/video/i-signori-della-neve/stagione-2-episodio-1-i-preparativi", ctx);
        CHECK_EQ(strf(info, "id"), "4756322");
        CHECK_EQ(strf(info, "title"), "German Gold");
        CHECK_EQ(arr_size(info, "formats"), 4u);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
    }
    {
        auto info = extract_url("https://www.discoveryplus.it/programmi/deal-with-it-stai-al-gioco", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "deal-with-it-stai-al-gioco");
        CHECK_EQ(arr_size(info, "entries"), 4u);
        CHECK_EQ(entry_str(info, 0, "ie_key"), "DPlay");
        CHECK_EQ(entry_str(info, 0, "id"), "111");
        CHECK_EQ(entry_str(info, 0, "url"), "https://www.discoveryplus.it/videos/deal-with-it-show/episode-one");
        CHECK_EQ(entry_str(info, 1, "id"), "222");
        CHECK_EQ(entry_str(info, 2, "id"), "111");
        CHECK_EQ(entry_str(info, 3, "url"), "https://www.discoveryplus.it/videos/deal-with-it-show/episode-two");
    }
    {
        auto info = extract_url("https://www.discoveryplus.in/show/how-do-they-do-it", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "how-do-they-do-it");
        CHECK_EQ(arr_size(info, "entries"), 1u);
        CHECK_EQ(entry_str(info, 0, "ie_key"), "DiscoveryPlusIndia");
        CHECK_EQ(entry_str(info, 0, "id"), "333");
        CHECK_EQ(entry_str(info, 0, "url"), "https://www.discoveryplus.in/videos/how-do-they-do-it/fugu-and-more");
    }
    {
        auto info = extract_url("https://www.dailymotion.com/video/x5kesuj_office-christmas-party-review", ctx);
        CHECK_EQ(strf(info, "id"), "x5kesuj");
        CHECK_EQ(strf(info, "title"), "Office Christmas Party Review");
        CHECK_EQ(numf(info, "duration"), 187);
        CHECK_EQ(numf(info, "timestamp"), 1493651285);
        CHECK_EQ(strf(info, "uploader"), "Deadline");
        CHECK_EQ(numf(info, "view_count"), 1000);
        CHECK_EQ(numf(info, "like_count"), 42);
        CHECK_EQ(numf(info, "age_limit"), 0);
        CHECK_EQ(arr_size(info, "thumbnails"), 2u);
        CHECK_EQ(arr_size(info, "formats"), 3u);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_id(info, 1), "hls-2500");
        CHECK_EQ(fmt_id(info, 2), "http-480");
        const Value* subs = getf(info, "subtitles");
        CHECK(subs && subs->is_object());
        const Value* en = subs ? subs->find("en") : nullptr;
        CHECK(en && en->is_array() && en->as_array().size() == 1u);
    }
    {
        auto info = extract_url("https://www.dailymotion.com/playlist/xv4bw", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "xv4bw");
        CHECK_EQ(arr_size(info, "entries"), 2u);
        CHECK_EQ(entry_str(info, 0, "ie_key"), "Dailymotion");
        CHECK_EQ(entry_str(info, 0, "id"), "xaaa111");
        CHECK_EQ(entry_str(info, 1, "id"), "xbbb222");
    }
    {
        auto info = extract_url("https://www.dailymotion.com/search/king of turtles/videos", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "king of turtles");
        CHECK_EQ(strf(info, "title"), "king of turtles");
        CHECK_EQ(arr_size(info, "entries"), 2u);
        CHECK_EQ(entry_str(info, 0, "id"), "xccc333");
        CHECK_EQ(entry_str(info, 1, "id"), "xddd444");
    }
    {
        auto info = extract_url("https://www.dailymotion.com/user/nqtv", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "nqtv");
        CHECK_EQ(arr_size(info, "entries"), 1u);
        CHECK_EQ(entry_str(info, 0, "id"), "xeee555");
    }
    {
        auto info = extract_url("https://www.3sat.de/dokumentation/reise/traumziele-suedostasiens-die-philippinen-und-vietnam-102.html", ctx);
        CHECK_EQ(strf(info, "id"), "231124_traumziele_philippinen_und_vietnam_dokreise");
        CHECK_EQ(numf(info, "timestamp"), 1747908000);
        CHECK_NEAR(numf(info, "duration"), 2625.0, 0.01);
        CHECK_EQ(arr_size(info, "formats"), 3u);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_id(info, 1), "hls-2500");
        CHECK_EQ(fmt_id(info, 2), "http-http");
        CHECK_EQ(arr_size(info, "chapters"), 1u);
        const Value* ch = getf(info, "chapters");
        CHECK(ch && ch->is_array() && ch->as_array().size() == 1u);
        if (ch && ch->is_array() && !ch->as_array().empty()) {
            CHECK_NEAR(numf(ch->as_array()[0], "start_time"), 120.5, 0.01);
            CHECK_EQ(strf(ch->as_array()[0], "title"), "Chapter 2");
        }
        CHECK_EQ(arr_size(info, "thumbnails"), 2u);
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/3sat/thumb768.jpg");
        CHECK_EQ(thumb_url(info, 1), "https://cdn.example.com/3sat/thumb-orig.jpg");
        const Value* subs = getf(info, "subtitles");
        CHECK(subs && subs->is_object() && subs->find("deu") != nullptr);
        CHECK_EQ(strf(info, "series"), "Traumziele");
        CHECK_EQ(numf(info, "season_number"), 1);
        CHECK_EQ(numf(info, "episode_number"), 1);
        CHECK_EQ(strf(info, "episode_id"), "POS_cc7ff51c-98cf-4d12-b99d-f7a551de1c95");
    }
    {
        auto info = extract_url("https://duoplay.ee/10162/morvad-mannikulas?ep=8", ctx);
        CHECK_EQ(strf(info, "id"), "10162_8");
        CHECK_EQ(strf(info, "title"), "Timukas, teine osa");
        CHECK_EQ(numf(info, "timestamp"), 1737829800);
        CHECK_EQ(numf(info, "season_number"), 1);
        CHECK_EQ(numf(info, "episode_number"), 8);
        CHECK_EQ(strf(info, "series"), "Mõrvad Männikülas");
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "800");
        CHECK_EQ(fmt_id(info, 1), "2500");
    }
    {
        auto info = extract_url("https://duoplay.ee/7573/estonia-27-aastat-vastamata-kusimusi", ctx);
        CHECK_EQ(strf(info, "id"), "7573");
        CHECK_EQ(strf(info, "title"), "Estonia - 27 aastat vastamata küsimusi");
        CHECK_EQ(strf(info, "series"), "Estonia - 27 aastat vastamata küsimusi");
        CHECK_EQ(numf(info, "season_number"), 0);
        CHECK_EQ(numf(info, "episode_number"), 0);
        CHECK_EQ(strf(info, "episode_id"), "0");
        const Value* ep = getf(info, "episode");
        CHECK(!ep || ep->is_null());
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "800");
    }
    {
        auto dch_ctx = ctx_for(Value::object({{"username", Value("token")},
                                              {"password", Value(kDchJwt)}}));
        auto info = extract_url("https://www.digitalconcerthall.com/en/concert/53201", dch_ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "53201");
        CHECK_EQ(strf(info, "title"), "[Magic Night]");
        CHECK_EQ(strf(info, "thumbnail"), "https://images.digitalconcerthall.com/cms/thumbnails/t_0x0.jpg");
        CHECK_EQ(arr_size(info, "entries"), 1u);
        const Value* entries = getf(info, "entries");
        CHECK(entries && entries->is_array() && entries->as_array().size() == 1u);
        if (entries && entries->is_array() && !entries->as_array().empty()) {
            const Value& e0 = entries->as_array()[0];
            CHECK_EQ(strf(e0, "id"), "53201-1");
            CHECK_EQ(strf(e0, "title"), "[Magic Night]");
            CHECK_EQ(arr_size(e0, "formats"), 2u);
            CHECK_EQ(fmt_id(e0, 0), "hls-800");
            CHECK_EQ(fmt_id(e0, 1), "hls-2500");
            CHECK_EQ(arr_size(e0, "chapters"), 2u);
            const Value* ch = getf(e0, "chapters");
            if (ch && ch->is_array() && ch->as_array().size() == 2u) {
                CHECK_EQ(numf(ch->as_array()[0], "start_time"), 0);
                CHECK_EQ(numf(ch->as_array()[0], "end_time"), 100);
                CHECK_EQ(strf(ch->as_array()[0], "title"), "Start");
                CHECK_EQ(numf(ch->as_array()[1], "start_time"), 100);
                CHECK_EQ(numf(ch->as_array()[1], "end_time"), 150);
                CHECK_EQ(strf(ch->as_array()[1], "title"), "Part 2");
            }
        }
    }
    {
        auto dch_ctx = ctx_for(Value::object({{"username", Value("token")},
                                              {"password", Value(kDchJwt)}}));
        auto info = extract_url("https://www.digitalconcerthall.com/en/film/388", dch_ctx);
        CHECK_EQ(strf(info, "id"), "388");
        CHECK_EQ(strf(info, "title"), "The Berliner Philharmoniker and Frank Peter Zimmermann");
        CHECK_EQ(arr_size(info, "entries"), 1u);
        const Value* entries = getf(info, "entries");
        if (entries && entries->is_array() && !entries->as_array().empty()) {
            const Value& e0 = entries->as_array()[0];
            CHECK_EQ(strf(e0, "id"), "388");
            CHECK_EQ(strf(e0, "description"), "Film desc");
            CHECK_EQ(arr_size(e0, "formats"), 2u);
            CHECK_EQ(fmt_id(e0, 0), "hls-800");
        }
    }
    {
        auto dch_ctx = ctx_for(Value::object({{"username", Value("token")},
                                              {"password", Value(kDchJwt)}}));
        auto info = extract_url("https://www.digitalconcerthall.com/en/work/53785-1", dch_ctx);
        CHECK_EQ(strf(info, "id"), "53785");
        CHECK_EQ(strf(info, "title"), "Kirill Petrenko conducts Mendelssohn and Shostakovich");
        CHECK_EQ(arr_size(info, "entries"), 1u);
        const Value* entries = getf(info, "entries");
        if (entries && entries->is_array() && !entries->as_array().empty()) {
            const Value& e0 = entries->as_array()[0];
            CHECK_EQ(strf(e0, "id"), "53785-1");
            CHECK_EQ(strf(e0, "title"), "Work 1");
            CHECK_EQ(strf(e0, "composer"), "Mendelssohn");
            CHECK_EQ(numf(e0, "duration"), 1000);
            CHECK_EQ(numf(e0, "timestamp"), 1624548600);
            CHECK_EQ(strf(e0, "description"), "Work 1 desc");
            CHECK_EQ(strf(e0, "thumbnail"), "https://images.digitalconcerthall.com/cms/thumbnails/t_0x0.jpg");
            const Value* ch = getf(e0, "chapters");
            CHECK(ch && ch->is_null());
            CHECK_EQ(arr_size(e0, "formats"), 2u);
            CHECK_EQ(fmt_id(e0, 0), "hls-800");
            CHECK_EQ(fmt_id(e0, 1), "hls-2500");
        }
    }
    {
        auto dangal_ctx = ctx_for(Value::object({{"username", Value("token")},
                                                 {"password", Value(kDangalUserId)}}));
        auto info = extract_url("https://www.dangalplay.com/shows/kitani-mohabbat-hai-season-2/kitani-mohabbat-hai-season-2-ep-number-01", dangal_ctx);
        CHECK_EQ(strf(info, "id"), "647c61dc1e7171310dcd49b4");
        CHECK_EQ(strf(info, "title"), "EP 1 | KITANI MOHABBAT HAI SEASON 2");
        CHECK_EQ(strf(info, "episode"), "EP 1 | KITANI MOHABBAT HAI SEASON 2");
        CHECK_EQ(strf(info, "series"), "Season 2");
        CHECK_EQ(numf(info, "season_number"), 2);
        CHECK_EQ(numf(info, "episode_number"), 1);
        CHECK_EQ(numf(info, "release_timestamp"), 1262304000);
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "800");
        CHECK_EQ(fmt_id(info, 1), "2500");
        const Value* subs = getf(info, "subtitles");
        CHECK(subs && subs->is_object() && subs->as_object().empty());
    }
    {
        auto dangal_ctx = ctx_for(Value::object({{"username", Value("token")},
                                                 {"password", Value(kDangalUserId)}}));
        auto info = extract_url("https://www.dangalplay.com/shows/kitani-mohabbat-hai-season-1", dangal_ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "kitani-mohabbat-hai-season-1");
        CHECK_EQ(arr_size(info, "entries"), 4u);
        CHECK_EQ(entry_str(info, 0, "ie_key"), "DangalPlay");
        CHECK_EQ(entry_str(info, 0, "id"), "647c61dc1e7171310dcd49b4");
        CHECK_EQ(entry_str(info, 0, "display_id"), "kitani-mohabbat-hai-season-2-ep-number-01");
        CHECK_EQ(entry_str(info, 0, "title"), "EP 1 | KITANI MOHABBAT HAI SEASON 2");
        const Value* entries = getf(info, "entries");
        if (entries && entries->is_array() && entries->as_array().size() == 4u) {
            CHECK_EQ(numf(entries->as_array()[0], "season_number"), 1);
            CHECK_EQ(numf(entries->as_array()[0], "episode_number"), 1);
            CHECK_EQ(numf(entries->as_array()[1], "episode_number"), 2);
            CHECK_EQ(numf(entries->as_array()[3], "episode_number"), 2);
        }
    }
    {
        auto info = extract_url("https://watch.dropout.tv/game-changer/season:2/videos/yes-or-no", ctx);
        CHECK_EQ(strf(info, "_type"), "url_transparent");
        CHECK_EQ(strf(info, "ie_key"), "VHXEmbed");
        CHECK(strf(info, "url").find("https://embed.vhx.tv/videos/738153?autoplay=1") == 0);
        CHECK(strf(info, "url").find("referer") != std::string::npos);
        CHECK_EQ(strf(info, "id"), "738153");
        CHECK_EQ(strf(info, "display_id"), "yes-or-no");
        CHECK_EQ(strf(info, "title"), "Yes or No");
        CHECK_EQ(numf(info, "season_number"), 2);
        CHECK_EQ(numf(info, "episode_number"), 6);
        CHECK_EQ(strf(info, "release_date"), "20200508");
        CHECK_EQ(strf(info, "series"), "Game Changer");
        CHECK_EQ(strf(info, "thumbnail"), "https://vhx.imgix.net/dropout/thumb.jpg");
    }
    {
        auto info = extract_url("https://watch.dropout.tv/dimension-20-fantasy-high/season:1", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "dimension-20-fantasy-high-season-1");
        CHECK_EQ(strf(info, "title"), "Dimension 20 Fantasy High - Season 1");
        CHECK_EQ(arr_size(info, "entries"), 2u);
        CHECK_EQ(entry_str(info, 0, "ie_key"), "Dropout");
        CHECK_EQ(entry_str(info, 0, "url"), "https://watch.dropout.tv/game-changer/season:2/videos/yes-or-no");
        CHECK_EQ(entry_str(info, 1, "url"), "https://watch.dropout.tv/game-changer/season:2/videos/no-or-yes");
    }
    {
        auto results = detik_extract_from_webpage(ctx, "https://www.cnnindonesia.com/embed/video/846189", kDetikPage);
        CHECK_EQ(results.size(), 1u);
        if (!results.empty()) {
            const Value& info = results[0];
            CHECK_EQ(strf(info, "id"), "846189");
            CHECK_EQ(strf(info, "title"), "LD title");
            CHECK_EQ(numf(info, "duration"), 83);
            CHECK_EQ(numf(info, "timestamp"), 1662890400);
            CHECK_EQ(numf(info, "release_timestamp"), 1662869995);
            CHECK_EQ(strf(info, "uploader"), "REUTERS ");
            CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/detik/thumb2.jpg");
            CHECK_EQ(arr_size(info, "thumbnails"), 1u);
            CHECK_EQ(arr_size(info, "formats"), 2u);
            CHECK_EQ(fmt_id(info, 0), "800");
            CHECK_EQ(fmt_id(info, 1), "2500");
            const Value* tags = getf(info, "tags");
            CHECK(tags && tags->is_array() && tags->as_array().size() == 2u);
            if (tags && tags->is_array() && tags->as_array().size() == 2u) {
                CHECK_EQ(tags->as_array()[0].as_string(), "raja charles");
                CHECK_EQ(tags->as_array()[1].as_string(), " raja charles iii");
            }
        }
    }
    {
        auto results = detik_extract_from_webpage(ctx, "https://www.insertlive.com/embed/video/290482", kDetikFlowplayerPage);
        CHECK_EQ(results.size(), 1u);
        if (!results.empty()) {
            const Value& info = results[0];
            CHECK_EQ(strf(info, "id"), "flow-id-99");
            CHECK_EQ(strf(info, "title"), "LD title 2");
            CHECK_EQ(numf(info, "timestamp"), 1662890400);
            CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/detik/flowthumb.jpg");
            CHECK_EQ(arr_size(info, "formats"), 2u);
            CHECK_EQ(fmt_id(info, 0), "800");
            const Value* up = getf(info, "uploader");
            CHECK(!up || up->is_null());
            const Value* dur = getf(info, "duration");
            CHECK(!dur || dur->is_null());
        }
    }

    return test_finish("test_extractors_group21");
}
