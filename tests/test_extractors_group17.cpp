// Tests for src/extractors_group17.cpp (site extractors, group 17).
// The fetcher serves canned pages, so no real site is contacted.
// Fixtures are minimal pages containing exactly what each Python
// _real_extract reads (see yt-dlp-src/yt_dlp/extractor/*.py); expected
// values are from cpp/scripts/oracle_group17.py (fresh run).
#include "extractor_base.hpp"
#include "extractors_group17.hpp"
#include "utils_url.hpp"

#include <functional>
#include <memory>
#include <set>
#include <string>

#include "test_common.hpp"

using namespace ytdlp;

// Fixtures generated from cpp/scripts/oracle_group17.py (same strings).
static const char* kM3U8_MEDIA = R"PAGE(#EXTM3U
#EXT-X-VERSION:3
#EXT-X-TARGETDURATION:10
#EXT-X-MEDIA-SEQUENCE:0
#EXTINF:10.0,
seg1.ts
#EXTINF:10.0,
seg2.ts
)PAGE";

static const char* kM3U8_MASTER = R"PAGE(#EXTM3U
#EXT-X-VERSION:3
#EXT-X-STREAM-INF:BANDWIDTH=800000,RESOLUTION=640x360,CODECS="avc1.4d401e,mp4a.40.2"
low.m3u8
#EXT-X-STREAM-INF:BANDWIDTH=2500000,RESOLUTION=1280x720,CODECS="avc1.64001f,mp4a.40.2"
high.m3u8
)PAGE";

static const char* kMPD = R"PAGE(<?xml version="1.0" encoding="UTF-8"?>
<MPD xmlns="urn:mpeg:dash:schema:mpd:2011" mediaPresentationDuration="PT60S" type="static">
  <Period id="p0" duration="PT60S">
    <AdaptationSet mimeType="video/mp4" contentType="video">
      <SegmentTemplate timescale="1" duration="6" media="seg-$Number$.m4s" initialization="init-$Bandwidth$.m4s"/>
      <Representation id="v720" bandwidth="2500000" width="1280" height="720" codecs="avc1.64001f" frameRate="30"/>
      <Representation id="v360" bandwidth="800000" width="640" height="360" codecs="avc1.4d401e"/>
    </AdaptationSet>
  </Period>
</MPD>)PAGE";

// XHamster initials hex strings, produced by the oracle's _xh_encrypt
// (algo 1, seed 12345 -> m3u8 URL; algo 2, seed -987654321 -> "720p").
static const char* kXH_PAGE = R"PAGE(<html><head><title>XH</title></head><body>
<script>window.initials = {"videoModel": {"title": "XH title", "description": "XH desc", "created": 1350194821, "author": {"name": "XH user", "pageURL": "https://xhamster.com/users/xhuser"}, "thumbURL": "https://cdn.example.com/xh-thumb.jpg", "duration": 893, "views": 12345, "rating": {"likes": 100, "dislikes": 5}, "comments": 42, "categories": [{"name": "Cat1"}, {"name": "Cat2"}], "sources": {"mp4": {"720p": "https://cdn.example.com/xh-720.mp4", "360p": "https://cdn.example.com/xh-360.mp4"}, "download": {"720p": {"size": 1234567}, "360p": {"size": 500000}}}}, "xplayerSettings": {"sources": {"hls": {"url": "01393000002ca7620dcb8d852e0fbf10eb0547f3a4e48f83236ba817bec483613cde2b0721ca9e85e860", "fallback": "https://cdn.example.com/xh-fallback.m3u8"}, "standard": {"mp4": [{"url": "https://xhcdn.example.com/024f9721c5fc6180ee/video.mp4", "fallback": "https://cdn.example.com/xh-std-fb.mp4", "quality": "720p", "label": "720p"}]}}}};</script>
</body></html>)PAGE";

static const char* kXH_OLD_PAGE = R"PAGE(<html><head><title>Old title - xHamster.com</title></head><body>
<h1>Old XH title</h1>
<span>Description: </span>Old XH desc
<span itemprop="author"><a href="/users/olduser"><span class="u">OldUser</span></a></span>
<meta itemprop="duration" content="PT5M30S">
<meta content="UserViews:12345">
<span hint="100 Likes / 5 Dislikes">likes</span>
<span hint="2021-03-04 12:00:00 UTC">date</span>
</label>Comments (7)</div>
<table><tr><td><span>Categories: <a href="/c1">Cat1</a> <a href="/c2">Cat2</a></span></td></tr></table>
<script>
var x = {sources: {"720p": "https://cdn.example.com/xh-old-720.mp4", "360p": "https://cdn.example.com/xh-old-360.mp4"},
file: 'https://cdn.example.com/xh-old-file.mp4',
"thumbUrl": "https://cdn.example.com/xh-old-thumb.jpg"};
</script>
</body></html>)PAGE";

static const char* kXH_EMBED_PAGE = R"PAGE(<html><body>
<a href="https://xhamster.com/videos/test-video-3328539">watch</a>
</body></html>)PAGE";

static const char* kXH_USER_P1 = R"PAGE(<html><body>
<a class="video-thumb__image-container" href="https://xhamster.com/videos/vid-one-111">one</a>
<a class="video-thumb__image-container" href="https://xhamster.com/videos/vid-two-222">two</a>
<a data-page="next" href="https://xhamster.com/users/testuser/videos/2">next</a>
</body></html>)PAGE";

static const char* kXH_USER_P2 = R"PAGE(<html><body>
<a class="video-thumb__image-container" href="https://xhamster.com/videos/vid-three-333">three</a>
</body></html>)PAGE";

static const char* kYOUKU_UPS = R"PAGE({"data": {"video": {"title": "Youku title", "seconds": 702.08, "logo": "https://cdn.example.com/youku.jpg", "username": "Youku user", "userid": 38465621, "tags": ["t1", "t2"]}, "uploader": {"homepage": "https://www.youku.com/profile/index/?uid=UMTUzODYyNDg0"}, "stream": [{"m3u8_url": "https://cdn.example.com/youku-720.m3u8", "stream_type": "mp4hd", "size": 12345678, "width": 1280, "height": 720}, {"m3u8_url": "https://cdn.example.com/youku-tail.m3u8", "stream_type": "mp4", "size": 100, "channel_type": "tail"}, {"m3u8_url": "https://cdn.example.com/youku-360.m3u8", "stream_type": "flvhd", "size": 5000000, "width": 640, "height": 360}]}})PAGE";

static const char* kYOUKU_SHOW_PAGE = R"PAGE(<html><head>
<meta name="description" content="Show title, more stuff">
</head><body>
<script>var PageConfig = {"showid": "show123"};</script>
<div class="p-intro"><div class="intro-more">Show description here</div></div>
</body></html>)PAGE";

static const char* kYOUKU_SHOW_MODULE = R"PAGE(cb({"html": "<div class=\"p-drama-grid\"><a href=\"//v.youku.com/v_show/id_X111.html\">ep1</a><a href=\"//v.youku.com/v_show/id_X222.html\">ep2</a></div><div id=\"reload_1\"></div><ul><li data-id=\"reload_1\"></li><li data-id=\"reload_2\"></li></ul>"}))PAGE";

static const char* kYOUKU_SHOW_EPISODE = R"PAGE(cb({"html": "<div class=\"p-drama-grid\"><a href=\"//v.youku.com/v_show/id_X333.html\">ep3</a></div>"}))PAGE";

static const char* kZAN_PAGE = R"PAGE(<html><head>
<meta name="csrf-token" content="csrf123">
<meta name="vod-pct" content="pct456">
<meta name="live-player-token" content="token789">
<meta name="live-url" content="https://cdn.example.com/zan/index.m3u8">
<meta name="open-live-date" content="2022-02-28T00:00:00+09:00">
<meta property="og:title" content="Zan OG title">
</head><body>
<div class="linkTxt"><a class="d-flex align-items-center" href="https://www.zan-live.com/en/live/detail/1797">Detail</a></div>
</body></html>)PAGE";

static const char* kZAN_PAGE_MA = R"PAGE(<html><head>
<meta name="csrf-token" content="csrf123">
<meta name="vod-pct" content="pct456">
<meta name="live-player-token" content="token789">
<meta name="live-url" content="https://cdn.example.com/zan/index.m3u8">
<meta name="open-live-date" content="2022-02-28T00:00:00+09:00">
<meta name="multiangle-type" content="4_2x2">
<meta name="multiangle-number" content="2">
<meta name="multiangle-margin" content="10">
<meta property="og:title" content="Zan OG title">
</head><body>
<div class="linkTxt"><a class="d-flex align-items-center" href="https://www.zan-live.com/en/live/detail/1797">Detail</a></div>
</body></html>)PAGE";

static const char* kZAN_STATUS = R"PAGE({"isSuccess": true, "result": {"isFinished": false, "canPlay": true, "isVod": true, "srvTime": 1646060400}})PAGE";

static const char* kZAN_M3U8 = R"PAGE(#EXTM3U
#EXT-X-VERSION:3
#EXT-X-STREAM-INF:BANDWIDTH=800000,RESOLUTION=640x360,DISPLAY-NAME="360p"
https://cdn.example.com/zan-360.m3u8
#EXT-X-STREAM-INF:BANDWIDTH=2500000,RESOLUTION=1280x720,DISPLAY-NAME="720p"
https://cdn.example.com/zan-720.m3u8
)PAGE";

static const char* kZAN_DETAIL = R"PAGE(<html><head>
<meta property="og:title" content="Zan detail title">
<meta property="og:image" content="https://cdn.example.com/zan-thumb.jpg">
</head><body>
<div class="p-eventinfo__detail"><div class="groupDetail">Zan event description</div></div>
</body></html>)PAGE";

static const char* kYM_TRACK = R"PAGE({"track": {"id": 4878838, "title": "Track title", "durationMs": 193040, "fileSize": 1234567, "albums": [{"id": 540508, "title": "Album title", "year": 2009, "genre": "pop", "coverUri": "avatars.yandex.net/get-music-content/123/abc%%", "artists": [{"name": "Album Artist"}], "trackPosition": {"volume": 1, "index": 3}}], "artists": [{"name": "Track Artist"}]}})PAGE";

static const char* kYM_TRACK_DL = R"PAGE({"codec": "mp3", "bitrate": 192, "src": "https://music.yandex.ru/api/v2.1/handlers/track/4878838:540508/download-src"})PAGE";

static const char* kYM_TRACK_FD = R"PAGE({"host": "storage.mds.yandex.net", "path": "/get-mp3/abc/def.mp3", "ts": "ts123", "s": "s456"})PAGE";

static const char* kYM_ALBUM = R"PAGE({"title": "Album title", "id": 540508, "year": 2009, "artists": [{"name": "Album Artist"}], "volumes": [[{"id": 1, "albums": [{"id": 540508}]}, {"id": 2, "albums": [{"id": 540508}]}]]})PAGE";

static const char* kYM_PLAYLIST = R"PAGE({"playlist": {"title": "PL title", "description": "PL desc", "tracks": [{"id": 1, "albums": [{"id": 540508}]}, {"id": 2, "albums": [{"id": 540508}]}], "trackIds": [1, 2, 3]}})PAGE";

static const char* kYM_TRACK_ENTRIES = R"PAGE([{"id": 3, "albums": [{"id": 540508}]}])PAGE";

static const char* kYM_ARTIST_TRACKS = R"PAGE({"artist": {"name": "Artist Name"}, "tracks": [{"id": 10, "albums": [{"id": 540508}]}, {"id": 11, "albums": [{"id": 540508}]}], "trackIds": [10, 11]})PAGE";

static const char* kYM_ARTIST_ALBUMS = R"PAGE({"artist": {"name": "Artist Name"}, "albums": [{"id": 540508}, {"id": 540509}]})PAGE";

static const char* kYAHOO_SEARCH_P1 = R"PAGE({"results": [{"rurl": "https://news.yahoo.com/video/a-104538833.html"}, {"rurl": "https://news.yahoo.com/video/b-104538834.html"}], "m": {"last": 29, "total": 60}})PAGE";

static const char* kYAHOO_SEARCH_P2 = R"PAGE({"results": [{"rurl": "https://news.yahoo.com/video/c-104538835.html"}], "m": {"last": 59, "total": 60}})PAGE";

static const char* kZDF_TOKEN = R"PAGE({"type": "Bearer", "token": "tok123", "expires": 9999999999})PAGE";

static const char* kZDF_GRAPHQL_VIDEO = R"PAGE({"data": {"videoByCanonical": {"canonical": "vid1", "title": "ZDF title", "leadParagraph": "ZDF desc", "editorialDate": "2026-05-19T00:00:00.000Z", "teaser": {"description": "teaser desc", "image": {"list": {"2400x1350": "https://www.zdf.de/assets/img~2400x1350?cb=1", "original": "https://www.zdf.de/assets/img~original?cb=1"}}}, "episodeInfo": {"episodeNumber": 5, "seasonNumber": 2023}, "smartCollection": {"canonical": "series-100", "title": "ZDF series"}, "currentMedia": {"nodes": [{"ptmdTemplate": "https://api.zdf.de/tmd/2/android_native_6/vod/ptmd/mediathek/250328_sendung_hsh/3", "duration": 5304000, "aspectRatio": "16:9", "streamAnchorTags": {"nodes": [{"anchorOffset": 0, "anchorLabel": "Start"}, {"anchorOffset": 60, "anchorLabel": "Middle"}]}, "vodMediaType": "VOD", "label": "x", "id": "m1"}]}}}})PAGE";

static const char* kZDF_PTMD = R"PAGE({"basename": "260519_2015_sendung_his", "attributes": {"duration": {"value": 5304000}}, "captions": [{"uri": "https://cdn.example.com/zdf-de.vtt", "language": "deu"}], "priorityList": [{"formitaeten": [{"type": "h264_aac_mp4_http_na_na", "qualities": [{"highestVerticalResolution": 720, "mimeCodec": "avc1.64001f, mp4a.40.2", "audio": {"tracks": [{"uri": "https://cdn.example.com/zdf-720.mp4", "class": "main", "language": "deu", "filesize": 12345678}, {"uri": "https://cdn.example.com/zdf-720-ad.mp4", "class": "ad", "language": "deu"}]}}]}]}, {"formitaeten": [{"type": "hls", "qualities": [{"highestVerticalResolution": 1080, "mimeCodec": "avc1.640028, mp4a.40.2", "audio": {"tracks": [{"uri": "https://cdn.example.com/zdf/index.m3u8", "class": "main", "language": "deu"}]}}]}]}]})PAGE";

static const char* kZDF_GRAPHQL_VIDEO_NULL = R"PAGE({"data": {"videoByCanonical": null}})PAGE";

static const char* kZDF_FALLBACK = R"PAGE({"document": {"titel": "FB title", "beschreibung": "FB desc", "date": "2026-06-13T00:00:00.000Z", "streamApiUrlAndroid": "https://api.zdf.de/tmd/2/android_native_6/vod/ptmd/mediathek/fb123", "teaserBild": {"2400x1350": {"url": "https://cdn.example.com/fb.jpg", "width": 2400, "height": 1350}}, "captions": [{"uri": "https://cdn.example.com/fb-de.vtt", "language": "deu"}]}, "meta": {"editorialDate": "2026-06-13T00:00:00.000Z"}})PAGE";

static const char* kZDF_CHANNEL_COLLECTION = R"PAGE({"data": {"smartCollectionByCanonical": {"title": "Channel title", "infoText": "Channel desc", "video": {"sharingUrl": "https://www.zdf.de/video/dokus/vid-x", "canonical": "vid-x"}, "seasons": {"seasons": [{"number": 2026}]}}}})PAGE";

static const char* kZDF_CHANNEL_SEASON = R"PAGE({"data": {"smartCollectionByCanonical": {"seasons": {"nodes": [{"episodes": {"nodes": [{"sharingUrl": "https://www.zdf.de/video/dokus/ep1", "canonical": "ep1", "teaser": {"title": "Ep 1"}, "leadParagraph": "Ep desc", "editorialDate": "2026-05-19T00:00:00.000Z", "episodeInfo": {"episodeNumber": 1, "seasonNumber": 2026}}], "pageInfo": {"hasNextPage": false, "endCursor": null}}}]}}}})PAGE";

static const char* kZING_SONG = R"PAGE({"data": {"encodeId": "ZWZB9WAB", "title": "Song title", "alias": "Song alias", "thumbnail": "https://cdn.example.com/zing.jpg", "thumbnailM": "https://cdn.example.com/zing-m.jpg", "duration": 255, "artistsNames": "Artist One", "artists": [{"name": "Artist One"}], "album": {"name": "Album name", "title": "Album title", "artistsNames": "Artist One"}, "genres": [{"name": "Pop"}]}})PAGE";

static const char* kZING_STREAMING = R"PAGE({"data": {"128": "https://cdn.example.com/zing-128.mp3", "320": "https://cdn.example.com/zing-320.mp3", "hls": {"720": "https://cdn.example.com/zing/index.m3u8"}}})PAGE";

static const char* kZING_LYRIC = R"PAGE({"data": {"file": "https://cdn.example.com/zing.lrc"}})PAGE";

static const char* kZING_VIDEO = R"PAGE({"data": {"encodeId": "ZO8ZF7C7", "title": "Video title", "alias": "Video alias", "thumbnail": "https://cdn.example.com/zing-v.jpg", "thumbnailM": "https://cdn.example.com/zing-v-m.jpg", "duration": 207, "artistsNames": "K-ICM, RYO", "artists": [{"name": "K-ICM"}, {"name": "RYO"}], "album": {"name": "Video album", "title": "Video album", "artistsNames": "K-ICM, RYO"}, "streaming": {}}})PAGE";

static const char* kZING_VIDEO_INFO = R"PAGE({"source": {"720": "https://cdn.example.com/zing-v-720.mp4", "1080": "https://cdn.example.com/zing-v-1080.mp4"}})PAGE";

static const char* kZING_ALBUM = R"PAGE({"data": {"id": "ZOC7WUZC", "encodeId": "ZOC7WUZC", "name": "Album title", "title": "Album title", "song": {"items": [{"link": "/bai-hat/Song-One/ZWZB9WAB.html"}, {"link": "/bai-hat/Song-Two/ZWZB9WAC.html"}]}}})PAGE";

static const char* kZING_CHART = R"PAGE({"data": {"RTChart": {"items": [{"link": "/bai-hat/A/ZWZB9WAB.html"}, {"link": "/bai-hat/B/ZWZB9WAC.html"}]}}})PAGE";

static const char* kZING_TOP100 = R"PAGE({"data": {"vn": {"items": [{"link": "/bai-hat/A/ZWZB9WAB.html"}]}, "us": {"items": [{"link": "/bai-hat/B/ZWZB9WAC.html"}]}}})PAGE";

static const char* kZING_CHART_NEW = R"PAGE({"data": {"items": [{"link": "/bai-hat/A/ZWZB9WAB.html"}]}})PAGE";

static const char* kZING_WEEK_CHART = R"PAGE({"data": {"items": [{"link": "/bai-hat/A/ZWZB9WAB.html"}, {"link": "/bai-hat/B/ZWZB9WAC.html"}], "country": "vn"}})PAGE";

static const char* kZING_CHART_MV = R"PAGE({"data": {"items": [{"link": "/video-clip/A/ZO8ZF7C7.html"}, {"link": "/video-clip/B/ZO8ZF7C8.html"}], "hasMore": false, "total": 2}})PAGE";

static const char* kZING_USER_INFO = R"PAGE({"data": {"id": "IWZ98609", "name": "Mr. Siro", "biography": "Bio here", "sections": [{"sectionId": "aAlbum", "items": [{"link": "/album/A/ZWZAEZZD.html"}]}, {"sectionId": "aSingle", "items": [{"link": "/bai-hat/S/ZWZB9WAB.html"}]}]}})PAGE";

static const char* kZING_USER_SONGS = R"PAGE({"data": {"items": [{"link": "/bai-hat/A/ZWZB9WAB.html"}], "hasMore": false, "total": 1}})PAGE";

static const char* kZING_NEW_RELEASE = R"PAGE({"data": [{"link": "/bai-hat/A/ZWZB9WAB.html"}, {"link": "/bai-hat/B/ZWZB9WAC.html"}]})PAGE";

static const char* kZING_HUB = R"PAGE({"data": {"title": "Hub title", "description": "Hub desc", "sections": [{"sectionId": "hub", "items": [{"link": "/bai-hat/A/ZWZB9WAB.html"}, {"link": "/bai-hat/B/ZWZB9WAC.html"}]}, {"sectionId": "other", "items": [{"link": "/bai-hat/C/ZWZB9WAD.html"}]}]}})PAGE";

static const char* kZING_RADIO = R"PAGE({"data": {"streaming": "https://cdn.example.com/zing-radio/index.m3u8", "title": "Radio title", "thumbnail": "https://cdn.example.com/radio.jpg", "thumbnailM": "https://cdn.example.com/radio-m.jpg", "activeUsers": 1234, "totalReaction": 56, "description": "Radio desc"}})PAGE";

static const char* kZING_PODCAST_INFO = R"PAGE({"data": {"title": "Podcast title", "description": "Podcast desc"}})PAGE";

static const char* kZING_PODCAST_LIST = R"PAGE({"data": {"items": [{"link": "/eps/Ep-One/ZZD9ACWI.html"}], "hasMore": false, "total": 1}})PAGE";

static const char* kZING_CGRS = R"PAGE({"data": {"items": [{"link": "/pgr/Pod-One/68Z9W66B.html"}, {"link": "/pgr/Pod-Two/68Z9W66C.html"}]}})PAGE";

static const char* kZATTOO_CHANNELS = R"PAGE({"channel_groups": [{"channels": [{"cid": "cid123", "display_alias": "srf1"}, {"cid": "cid456", "display_alias": "zdf"}]}]})PAGE";

static const char* kZATTOO_PROGRAM = R"PAGE({"programs": [{"cid": "cid123", "t": "Program title", "et": "Episode title", "d": "Program desc", "i_url": "https://cdn.example.com/zattoo.jpg", "channel_name": "ZDF HD", "e_no": 1655, "s_no": null, "year": 2022, "c": ["cat1"], "g": ["tag1", "tag2"]}]})PAGE";

static const char* kZATTOO_WATCH_DASH = R"PAGE({"stream": {"watch_urls": [{"url": "https://cdn.example.com/zattoo/manifest.mpd", "maxrate": 5000, "audio_channel": "A"}]}})PAGE";

static const char* kZATTOO_WATCH_HLS = R"PAGE({"stream": {"watch_urls": [{"url": "https://cdn.example.com/zattoo/index.m3u8", "maxrate": 3000, "audio_channel": "B"}]}})PAGE";

static const char* kZATTOO_PLAYLIST = R"PAGE({"recordings": [{"program_id": 250170418, "id": 193615508}, {"program_id": 1, "id": 2}]})PAGE";

static const char* kZATTOO_MOVIE = R"PAGE({"title": "Movie title", "description": "Movie desc", "duration": 5400, "year": 2021, "episode_number": null, "season_number": null, "categories": ["cat"], "terms_catalog": [{"terms": [{"token": "tok123"}]}], "type": "movie"})PAGE";

static const std::map<std::string, const char*> kPages = {
    {"https://xhamster.com/videos/femaleagent-shy-beauty-takes-the-bait-1509445", kXH_PAGE},
    {"http://xhamster.com/movies/5667973/.html", kXH_OLD_PAGE},
    {"http://xhamster.com/xembed.php?video=3328539", kXH_EMBED_PAGE},
    {"https://xhamster.com/users/testuser/videos/1", kXH_USER_P1},
    {"https://xhamster.com/users/testuser/videos/2", kXH_USER_P2},
    {"http://list.youku.com/show/id_zc7c670be07ff11e48b3f.html", kYOUKU_SHOW_PAGE},
    {"https://www.zan-live.com/en/live/play/1797/663", kZAN_PAGE},
    {"https://www.zan-live.com/en/live/play/1797/664", kZAN_PAGE_MA},
    {"https://www.zan-live.com/en/live/detail/1797", kZAN_DETAIL},
    {"https://www.zdf.de/sport/das-aktuelle-sportstudio-220", ""},
};

static bool starts_with(const std::string& s, const std::string& prefix) {
    return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
}

// Captured request URL for the ZingMp3 song API call (sig assertion).
static std::string g_zing_song_url;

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
        std::string data = req.data.value_or("");
        if (starts_with(url, "https://cdn.example.com/xh/index.m3u8"))
            return FetchResult{kM3U8_MASTER, url};
        if (starts_with(url, "https://ups.youku.com/ups/get.json"))
            return FetchResult{kYOUKU_UPS, url};
        if (starts_with(url, "http://list.youku.com/show/module"))
            return FetchResult{kYOUKU_SHOW_MODULE, url};
        if (starts_with(url, "http://list.youku.com/show/episode"))
            return FetchResult{kYOUKU_SHOW_EPISODE, url};
        if (starts_with(url, "https://www.zan-live.com/api/live/"))
            return FetchResult{kZAN_STATUS, url};
        if (starts_with(url, "https://cdn.example.com/zan/index.m3u8"))
            return FetchResult{kZAN_M3U8, url};
        if (starts_with(url, "https://music.yandex.ru/handlers/track.jsx"))
            return FetchResult{kYM_TRACK, url};
        if (starts_with(url, "https://music.yandex.ru/handlers/album.jsx"))
            return FetchResult{kYM_ALBUM, url};
        if (starts_with(url, "https://music.yandex.ru/handlers/playlist.jsx"))
            return FetchResult{kYM_PLAYLIST, url};
        if (starts_with(url, "https://music.yandex.ru/handlers/track-entries.jsx"))
            return FetchResult{kYM_TRACK_ENTRIES, url};
        if (starts_with(url, "https://music.yandex.ru/handlers/artist.jsx")) {
            if (url.find("what=albums") != std::string::npos) return FetchResult{kYM_ARTIST_ALBUMS, url};
            return FetchResult{kYM_ARTIST_TRACKS, url};
        }
        if (url.find("/download/m") != std::string::npos &&
            url.find("music.yandex.ru/api/v2.1/handlers/track/") != std::string::npos)
            return FetchResult{kYM_TRACK_DL, url};
        if (starts_with(url, "https://music.yandex.ru/api/v2.1/handlers/track/4878838:540508/download-src"))
            return FetchResult{kYM_TRACK_FD, url};
        if (starts_with(url, "https://video.search.yahoo.com/search/")) {
            if (url.find("b=30") != std::string::npos) return FetchResult{kYAHOO_SEARCH_P2, url};
            return FetchResult{kYAHOO_SEARCH_P1, url};
        }
        if (starts_with(url, "https://zdf-prod-futura.zdf.de/mediathekV2/token"))
            return FetchResult{kZDF_TOKEN, url};
        if (starts_with(url, "https://zdf-prod-futura.zdf.de/mediathekV2/document/"))
            return FetchResult{kZDF_FALLBACK, url};
        if (starts_with(url, "https://api.zdf.de/graphql")) {
            if (url.find("operationName=seasonByCanonical") != std::string::npos)
                return FetchResult{kZDF_CHANNEL_SEASON, url};
            if (url.find("operationName=GetSmartCollectionByCanonical") != std::string::npos)
                return FetchResult{kZDF_CHANNEL_COLLECTION, url};
            if (data.find("wildberger") != std::string::npos)
                return FetchResult{kZDF_GRAPHQL_VIDEO_NULL, url};
            return FetchResult{kZDF_GRAPHQL_VIDEO, url};
        }
        if (starts_with(url, "https://api.zdf.de/tmd/2/"))
            return FetchResult{kZDF_PTMD, url};
        if (starts_with(url, "https://cdn.example.com/zdf/index.m3u8"))
            return FetchResult{kM3U8_MASTER, url};
        if (starts_with(url, "https://zingmp3.vn/api/v2/page/get/song")) {
            g_zing_song_url = url;
            return FetchResult{kZING_SONG, url};
        }
        if (starts_with(url, "https://zingmp3.vn/api/v2/page/get/video"))
            return FetchResult{kZING_VIDEO, url};
        if (starts_with(url, "https://zingmp3.vn/api/v2/song/get/streaming"))
            return FetchResult{kZING_STREAMING, url};
        if (starts_with(url, "https://zingmp3.vn/api/v2/lyric/get/lyric"))
            return FetchResult{kZING_LYRIC, url};
        if (starts_with(url, "http://api.mp3.zing.vn/api/mobile/video/getvideoinfo"))
            return FetchResult{kZING_VIDEO_INFO, url};
        if (starts_with(url, "https://zingmp3.vn/api/v2/page/get/playlist"))
            return FetchResult{kZING_ALBUM, url};
        if (starts_with(url, "https://zingmp3.vn/api/v2/page/get/chart-home"))
            return FetchResult{kZING_CHART, url};
        if (starts_with(url, "https://zingmp3.vn/api/v2/page/get/top-100"))
            return FetchResult{kZING_TOP100, url};
        if (starts_with(url, "https://zingmp3.vn/api/v2/page/get/newrelease-chart"))
            return FetchResult{kZING_CHART_NEW, url};
        if (starts_with(url, "https://zingmp3.vn/api/v2/page/get/week-chart"))
            return FetchResult{kZING_WEEK_CHART, url};
        if (starts_with(url, "https://zingmp3.vn/api/v2/video/get/list"))
            return FetchResult{kZING_CHART_MV, url};
        if (starts_with(url, "https://zingmp3.vn/api/v2/page/get/artist"))
            return FetchResult{kZING_USER_INFO, url};
        if (starts_with(url, "https://zingmp3.vn/api/v2/song/get/list"))
            return FetchResult{kZING_USER_SONGS, url};
        if (starts_with(url, "https://zingmp3.vn/api/v2/chart/get/new-release"))
            return FetchResult{kZING_NEW_RELEASE, url};
        if (starts_with(url, "https://zingmp3.vn/api/v2/page/get/hub-detail"))
            return FetchResult{kZING_HUB, url};
        if (starts_with(url, "https://zingmp3.vn/api/v2/livestream/get/info"))
            return FetchResult{kZING_RADIO, url};
        if (starts_with(url, "https://zingmp3.vn/api/v2/page/get/podcast-program"))
            return FetchResult{kZING_PODCAST_INFO, url};
        if (starts_with(url, "https://zingmp3.vn/api/v2/podcast/episode/get/list"))
            return FetchResult{kZING_PODCAST_LIST, url};
        if (starts_with(url, "https://zingmp3.vn/api/v2/page/get/podcast-categories"))
            return FetchResult{kZING_CGRS, url};
        if (starts_with(url, "https://zingmp3.vn/api/v2/podcast/program/get/top-episode"))
            return FetchResult{kZING_CGRS, url};
        if (starts_with(url, "https://zingmp3.vn/api/v2/podcast/program/get/list-by-type"))
            return FetchResult{kZING_CGRS, url};
        if (starts_with(url, "https://zingmp3.vn/api/v2/page/get/podcast-category"))
            return FetchResult{kZING_PODCAST_INFO, url};
        if (starts_with(url, "https://zingmp3.vn/api/v2/podcast/program/get/list-by-cate"))
            return FetchResult{kZING_PODCAST_LIST, url};
        if (starts_with(url, "https://cdn.example.com/zing/index.m3u8"))
            return FetchResult{kM3U8_MASTER, url};
        if (starts_with(url, "https://cdn.example.com/zing-radio/index.m3u8"))
            return FetchResult{kM3U8_MASTER, url};
        if (url.find("/zapi/v2/cached/channels/") != std::string::npos)
            return FetchResult{kZATTOO_CHANNELS, url};
        if (url.find("/zapi/v2/cached/program/power_details/") != std::string::npos)
            return FetchResult{kZATTOO_PROGRAM, url};
        if (url.find("/zapi/watch/") != std::string::npos ||
            url.find("/zapi/v3/watch/replay/") != std::string::npos) {
            if (data.find("stream_type=dash") != std::string::npos)
                return FetchResult{kZATTOO_WATCH_DASH, url};
            return FetchResult{kZATTOO_WATCH_HLS, url};
        }
        if (url.find("/zapi/v2/playlist") != std::string::npos)
            return FetchResult{kZATTOO_PLAYLIST, url};
        if (url.find("/zapi/vod/movies/") != std::string::npos)
            return FetchResult{kZATTOO_MOVIE, url};
        if (starts_with(url, "https://cdn.example.com/zattoo/manifest.mpd"))
            return FetchResult{kMPD, url};
        if (starts_with(url, "https://cdn.example.com/zattoo/index.m3u8"))
            return FetchResult{kM3U8_MASTER, url};
        if (url.size() >= 4 && url.substr(url.size() - 4) == ".mp4")
            return FetchResult{"", url};
        auto it = kPages.find(url);
        if (it != kPages.end()) return FetchResult{it->second, url};
        if (url.find(".m3u8") != std::string::npos) {
            if (url.find("index") != std::string::npos) return FetchResult{kM3U8_MASTER, url};
            return FetchResult{kM3U8_MEDIA, url};
        }
        if (url.find(".mpd") != std::string::npos) return FetchResult{kMPD, url};
        return std::nullopt;
    };
    return make_context(fetch, params);
}

// Helpers shared with the other group tests.
static const Value& fmt(const Value& info, size_t i) {
    const Value* formats = info.find("formats");
    CHECK(formats != nullptr);
    return formats->as_array().at(i);
}

static size_t fmt_count(const Value& info) {
    const Value* formats = info.find("formats");
    return formats ? formats->as_array().size() : 0;
}

static double info_num(const Value& info, const char* key) {
    const Value* v = info.find(key);
    return v && v->is_number() ? v->as_number() : -999999;
}

static std::string info_str(const Value& info, const char* key) {
    const Value* v = info.find(key);
    return v && v->is_string() ? v->as_string() : "";
}

static bool info_bool(const Value& info, const char* key) {
    const Value* v = info.find(key);
    return v && v->is_bool() && v->as_bool();
}

static bool info_is_null(const Value& info, const char* key) {
    const Value* v = info.find(key);
    return v && v->is_null();
}

static std::string fmt_str(const Value& info, size_t i, const char* key) {
    const Value* v = fmt(info, i).find(key);
    return v && v->is_string() ? v->as_string() : "";
}

static double fmt_num(const Value& info, size_t i, const char* key) {
    const Value* v = fmt(info, i).find(key);
    return v && v->is_number() ? v->as_number() : -999999;
}

static bool fmt_bool(const Value& info, size_t i, const char* key) {
    const Value* v = fmt(info, i).find(key);
    return v && v->is_bool() && v->as_bool();
}

static bool fmt_is_null(const Value& info, size_t i, const char* key) {
    const Value* v = fmt(info, i).find(key);
    return v && v->is_null();
}

static size_t fmt_idx_by_id(const Value& info, const std::string& format_id) {
    const Value* formats = info.find("formats");
    if (!formats) return static_cast<size_t>(-1);
    for (size_t i = 0; i < formats->as_array().size(); ++i) {
        const Value* f = formats->as_array()[i].find("format_id");
        if (f && f->is_string() && f->as_string() == format_id) return i;
    }
    return static_cast<size_t>(-1);
}

static size_t fmt_idx_by_url(const Value& info, const std::string& url) {
    const Value* formats = info.find("formats");
    if (!formats) return static_cast<size_t>(-1);
    for (size_t i = 0; i < formats->as_array().size(); ++i) {
        const Value* u = formats->as_array()[i].find("url");
        if (u && u->is_string() && u->as_string() == url) return i;
    }
    return static_cast<size_t>(-1);
}

static size_t entry_count(const Value& info) {
    const Value* entries = info.find("entries");
    return entries ? entries->as_array().size() : 0;
}

static std::string entry_str(const Value& info, size_t i, const char* key) {
    const Value* entries = info.find("entries");
    if (!entries) return "";
    const Value* v = entries->as_array().at(i).find(key);
    return v && v->is_string() ? v->as_string() : "";
}

static double entry_num(const Value& info, size_t i, const char* key) {
    const Value* entries = info.find("entries");
    if (!entries) return -999999;
    const Value* v = entries->as_array().at(i).find(key);
    return v && v->is_number() ? v->as_number() : -999999;
}

static size_t arr_count(const Value& info, const char* key) {
    const Value* v = info.find(key);
    return v && v->is_array() ? v->as_array().size() : 0;
}

static std::string arr_str(const Value& info, const char* key, size_t i) {
    const Value* v = info.find(key);
    if (!v || !v->is_array() || i >= v->as_array().size()) return "";
    const Value& e = v->as_array()[i];
    return e.is_string() ? e.as_string() : "";
}

int main() {
    auto ctx = ctx_for();

    {
        auto info = extract_url("https://xhamster.com/videos/femaleagent-shy-beauty-takes-the-bait-1509445", ctx);
        CHECK_EQ(info_str(info, "id"), "1509445");
        CHECK_EQ(info_str(info, "display_id"), "femaleagent-shy-beauty-takes-the-bait");
        CHECK_EQ(info_str(info, "title"), "XH title");
        CHECK_EQ(info_str(info, "description"), "XH desc");
        CHECK_EQ(info_num(info, "timestamp"), 1350194821);
        CHECK_EQ(info_str(info, "uploader"), "XH user");
        CHECK_EQ(info_str(info, "uploader_id"), "xhuser");
        CHECK_EQ(info_str(info, "uploader_url"), "https://xhamster.com/users/xhuser");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/xh-thumb.jpg");
        CHECK_EQ(info_num(info, "duration"), 893);
        CHECK_EQ(info_num(info, "view_count"), 12345);
        CHECK_EQ(info_num(info, "like_count"), 100);
        CHECK_EQ(info_num(info, "dislike_count"), 5);
        CHECK_EQ(info_num(info, "comment_count"), 42);
        CHECK_EQ(info_num(info, "age_limit"), 18);
        CHECK_EQ(arr_count(info, "categories"), 2u);
        CHECK_EQ(arr_str(info, "categories", 0), "Cat1");
        CHECK_EQ(arr_str(info, "categories", 1), "Cat2");
        CHECK_EQ(fmt_count(info), 5u);
        size_t i720 = fmt_idx_by_url(info, "https://cdn.example.com/xh-720.mp4");
        CHECK(i720 != static_cast<size_t>(-1));
        CHECK_EQ(fmt_str(info, i720, "format_id"), "mp4-720p");
        CHECK_EQ(fmt_num(info, i720, "height"), 720);
        CHECK_EQ(fmt_num(info, i720, "filesize"), 1234567);
        size_t i360 = fmt_idx_by_url(info, "https://cdn.example.com/xh-360.mp4");
        CHECK(i360 != static_cast<size_t>(-1));
        CHECK_EQ(fmt_str(info, i360, "format_id"), "mp4-360p");
        CHECK_EQ(fmt_num(info, i360, "height"), 360);
        CHECK_EQ(fmt_num(info, i360, "filesize"), 500000);
        CHECK(fmt_idx_by_id(info, "hls-800") != static_cast<size_t>(-1));
        CHECK(fmt_idx_by_id(info, "hls-2500") != static_cast<size_t>(-1));
        size_t istd = fmt_idx_by_url(info, "https://xhcdn.example.com/720p/video.mp4");
        CHECK(istd != static_cast<size_t>(-1));
        CHECK_EQ(fmt_str(info, istd, "format_id"), "mp4-720p");
        CHECK_EQ(fmt_num(info, istd, "height"), 720);
        CHECK(fmt_bool(info, istd, "__needs_testing"));
    }

    {
        auto info = extract_url("http://xhamster.com/movies/5667973/.html", ctx);
        CHECK_EQ(info_str(info, "id"), "5667973");
        CHECK(info_is_null(info, "display_id"));
        CHECK_EQ(info_str(info, "title"), "Old XH title");
        CHECK_EQ(info_str(info, "description"), "Old XH desc\n");
        CHECK_EQ(info_str(info, "upload_date"), "20210304");
        CHECK_EQ(info_str(info, "uploader"), "OldUser");
        CHECK_EQ(info_str(info, "uploader_id"), "olduser");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/xh-old-thumb.jpg");
        CHECK_EQ(info_num(info, "duration"), 330);
        CHECK_EQ(info_num(info, "view_count"), 12345);
        CHECK_EQ(info_num(info, "like_count"), 100);
        CHECK_EQ(info_num(info, "dislike_count"), 5);
        CHECK_EQ(info_num(info, "comment_count"), 7);
        CHECK(info_is_null(info, "age_limit"));
        CHECK_EQ(arr_count(info, "categories"), 2u);
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "720p");
        CHECK_EQ(fmt_num(info, 0, "height"), 720);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/xh-old-720.mp4");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "360p");
        CHECK_EQ(fmt_num(info, 1, "height"), 360);
        CHECK_EQ(fmt_str(info, 2, "url"), "https://cdn.example.com/xh-old-file.mp4");
        CHECK(fmt(info, 2).find("format_id") == nullptr);
    }

    {
        auto info = extract_url("http://xhamster.com/xembed.php?video=3328539", ctx);
        CHECK_EQ(info_str(info, "_type"), "url");
        CHECK_EQ(info_str(info, "ie_key"), "XHamster");
        CHECK_EQ(info_str(info, "url"), "https://xhamster.com/videos/test-video-3328539");
        CHECK(info.find("id") == nullptr);
    }

    {
        auto info = extract_url("https://xhamster.com/users/testuser/videos", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "testuser");
        CHECK_EQ(entry_count(info), 3u);
        CHECK_EQ(entry_str(info, 0, "url"), "https://xhamster.com/videos/vid-one-111");
        CHECK_EQ(entry_str(info, 1, "url"), "https://xhamster.com/videos/vid-two-222");
        CHECK_EQ(entry_str(info, 2, "url"), "https://xhamster.com/videos/vid-three-333");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "XHamster");
    }

    {
        auto info = extract_url("http://v.youku.com/v_show/id_XOTUxMzg4NDMy.html", ctx);
        CHECK_EQ(info_str(info, "id"), "XOTUxMzg4NDMy");
        CHECK_EQ(info_str(info, "title"), "Youku title");
        CHECK_EQ(info_num(info, "duration"), 702.08);
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/youku.jpg");
        CHECK_EQ(info_str(info, "uploader"), "Youku user");
        CHECK_EQ(info_str(info, "uploader_id"), "38465621");
        CHECK_EQ(info_str(info, "uploader_url"), "https://www.youku.com/profile/index/?uid=UMTUzODYyNDg0");
        CHECK_EQ(arr_count(info, "tags"), 2u);
        CHECK_EQ(arr_str(info, "tags", 0), "t1");
        CHECK_EQ(fmt_count(info), 2u);
        size_t ih3 = fmt_idx_by_id(info, "h3");
        CHECK(ih3 != static_cast<size_t>(-1));
        CHECK_EQ(fmt_str(info, ih3, "url"), "https://cdn.example.com/youku-720.m3u8");
        CHECK_EQ(fmt_num(info, ih3, "width"), 1280);
        CHECK_EQ(fmt_num(info, ih3, "height"), 720);
        CHECK_EQ(fmt_num(info, ih3, "filesize"), 12345678);
        CHECK_EQ(fmt_str(info, ih3, "protocol"), "m3u8_native");
        size_t ih4 = fmt_idx_by_id(info, "h4");
        CHECK(ih4 != static_cast<size_t>(-1));
        CHECK_EQ(fmt_str(info, ih4, "url"), "https://cdn.example.com/youku-360.m3u8");
        CHECK_EQ(fmt_num(info, ih4, "width"), 640);
        CHECK_EQ(fmt_num(info, ih4, "height"), 360);
    }

    {
        auto info = extract_url("http://list.youku.com/show/id_zc7c670be07ff11e48b3f.html", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "zc7c670be07ff11e48b3f");
        CHECK_EQ(info_str(info, "title"), "Show title");
        CHECK_EQ(info_str(info, "description"), "Show description here");
        CHECK_EQ(entry_count(info), 3u);
        CHECK_EQ(entry_str(info, 0, "url"), "http://v.youku.com/v_show/id_X111.html");
        CHECK_EQ(entry_str(info, 1, "url"), "http://v.youku.com/v_show/id_X222.html");
        CHECK_EQ(entry_str(info, 2, "url"), "http://v.youku.com/v_show/id_X333.html");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "Youku");
    }

    {
        auto info = extract_url("https://www.zan-live.com/en/live/play/1797/663", ctx);
        CHECK_EQ(info_str(info, "id"), "663");
        CHECK_EQ(info_str(info, "alt_title"), "Zan OG title");
        CHECK_EQ(info_str(info, "title"), "Zan detail title");
        CHECK_EQ(info_str(info, "description"), "Zan event description");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/zan-thumb.jpg");
        CHECK(!info_bool(info, "is_live"));
        CHECK_EQ(info_num(info, "release_timestamp"), 1645974000);
        CHECK_EQ(fmt_count(info), 2u);
        CHECK(fmt_idx_by_id(info, "800") != static_cast<size_t>(-1));
        CHECK(fmt_idx_by_id(info, "2500") != static_cast<size_t>(-1));
        size_t i800 = fmt_idx_by_id(info, "800");
        CHECK_EQ(fmt_num(info, i800, "height"), 360);
        size_t i2500 = fmt_idx_by_id(info, "2500");
        CHECK_EQ(fmt_num(info, i2500, "height"), 720);
    }

    {
        // Multi-angle split via extractor arg zan:split_angles=true.
        auto ctx_ma = ctx_for(Value::object({
            {"extractor_args", Value::object({
                {"zan", Value::object({
                    {"split_angles", Value::array({Value("true")})},
                })},
            })},
        }));
        auto info = extract_url("https://www.zan-live.com/en/live/play/1797/664", ctx_ma);
        CHECK_EQ(info_str(info, "id"), "664");
        CHECK_EQ(fmt_count(info), 4u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "800-angle1");
        CHECK_EQ(fmt_num(info, 0, "height"), 160);
        CHECK_EQ(fmt_str(info, 0, "protocol"), "m3u8");
        CHECK_EQ(fmt_num(info, 0, "source_preference"), -1);
        CHECK_EQ(fmt_str(info, 1, "format_id"), "800-angle2");
        CHECK_EQ(fmt_num(info, 1, "source_preference"), -2);
        CHECK_EQ(fmt_str(info, 2, "format_id"), "2500-angle1");
        CHECK_EQ(fmt_num(info, 2, "height"), 340);
        CHECK_EQ(fmt_str(info, 3, "format_id"), "2500-angle2");
        const Value* dopts = fmt(info, 0).find("downloader_options");
        CHECK(dopts != nullptr);
        const Value* fargs = dopts ? dopts->find("ffmpeg_args_out") : nullptr;
        CHECK(fargs != nullptr && fargs->is_array() && fargs->as_array().size() == 6);
        if (fargs && fargs->is_array() && fargs->as_array().size() >= 2) {
            CHECK_EQ(fargs->as_array()[1].as_string(),
                     "crop=trunc((iw*1/2-11.25)/2)*2:trunc((ih*1/2-20)/2)*2:trunc(iw*0/2+5.625):trunc(ih*0/2+10)");
        }
    }

    {
        auto info = extract_url("http://music.yandex.ru/album/540508/track/4878838", ctx);
        CHECK_EQ(info_str(info, "id"), "4878838");
        CHECK_EQ(info_str(info, "ext"), "mp3");
        CHECK_EQ(info_str(info, "url"),
                 "http://storage.mds.yandex.net/get-mp3/8a63a007def3da9d1b92dfe5e8d52c96/ts123/get-mp3/abc/def.mp3?track-id=4878838");
        CHECK_EQ(info_str(info, "title"), "Track Artist - Track title");
        CHECK_EQ(info_str(info, "track"), "Track title");
        CHECK_EQ(info_str(info, "artist"), "Track Artist");
        CHECK_EQ(info_str(info, "album"), "Album title");
        CHECK_EQ(info_str(info, "album_artist"), "Album Artist");
        CHECK_EQ(info_str(info, "genre"), "pop");
        CHECK_EQ(info_num(info, "release_year"), 2009);
        CHECK_EQ(info_num(info, "disc_number"), 1);
        CHECK_EQ(info_num(info, "track_number"), 3);
        CHECK_EQ(info_num(info, "duration"), 193.04);
        CHECK_EQ(info_num(info, "filesize"), 1234567);
        CHECK_EQ(info_str(info, "thumbnail"), "http://avatars.yandex.net/get-music-content/123/abcorig");
        CHECK_EQ(info_str(info, "acodec"), "mp3");
        CHECK_EQ(info_num(info, "abr"), 192);
    }

    {
        auto info = extract_url("http://music.yandex.ru/album/540508", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "540508");
        CHECK_EQ(info_str(info, "title"), "Album Artist - Album title (2009)");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_num(info, 0, "id"), 1);
        CHECK_EQ(entry_num(info, 1, "id"), 2);
        CHECK_EQ(entry_str(info, 0, "ie_key"), "YandexMusicTrack");
        CHECK_EQ(entry_str(info, 0, "url"), "http://music.yandex.ru/album/540508/track/1");
    }

    {
        auto info = extract_url("http://music.yandex.ru/users/music.partners/playlists/1245", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "1245");
        CHECK_EQ(info_str(info, "title"), "PL title");
        CHECK_EQ(info_str(info, "description"), "PL desc");
        CHECK_EQ(entry_count(info), 3u);
        CHECK_EQ(entry_num(info, 0, "id"), 1);
        CHECK_EQ(entry_num(info, 1, "id"), 2);
        CHECK_EQ(entry_num(info, 2, "id"), 3);
    }

    {
        auto info = extract_url("https://music.yandex.ru/artist/617526/tracks", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "617526");
        CHECK_EQ(info_str(info, "title"), "Artist Name - Треки");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_num(info, 0, "id"), 10);
        CHECK_EQ(entry_num(info, 1, "id"), 11);
    }

    {
        auto info = extract_url("https://music.yandex.ru/artist/617526/albums", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "617526");
        CHECK_EQ(info_str(info, "title"), "Artist Name - Альбомы");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_num(info, 0, "id"), 540508);
        CHECK_EQ(entry_num(info, 1, "id"), 540509);
        CHECK_EQ(entry_str(info, 0, "ie_key"), "YandexMusicAlbum");
    }

    {
        // yvsearch2: limit 2, so only page 1 is fetched.
        auto info = extract_url("yvsearch2:test query", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "test query");
        CHECK_EQ(info_str(info, "title"), "test query");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "url"), "https://news.yahoo.com/video/a-104538833.html");
        CHECK_EQ(entry_str(info, 1, "url"), "https://news.yahoo.com/video/b-104538834.html");
        // No limit (yvsearchall): page 1 (last=29 < 59) then page 2 at b=30 (last=59 -> stop).
        auto info_all = extract_url("yvsearchall:test query", ctx);
        CHECK_EQ(entry_count(info_all), 3u);
        CHECK_EQ(entry_str(info_all, 2, "url"), "https://news.yahoo.com/video/c-104538835.html");
    }

    {
        auto info = extract_url("https://www.zdf.de/video/dokus/ein-tag-im-juli---ahrtalflut-2021-movie-100/terra-x-history-ein-tag-im-juli-ahrtalflut-2021-100", ctx);
        CHECK_EQ(info_str(info, "id"), "terra-x-history-ein-tag-im-juli-ahrtalflut-2021-100");
        CHECK_EQ(info_str(info, "title"), "ZDF title");
        CHECK_EQ(info_str(info, "description"), "ZDF desc");
        CHECK_EQ(info_num(info, "timestamp"), 1779148800);
        CHECK_EQ(info_num(info, "episode_number"), 5);
        CHECK_EQ(info_num(info, "season_number"), 2023);
        CHECK_EQ(info_str(info, "series"), "ZDF series");
        CHECK_EQ(info_str(info, "series_id"), "series-100");
        CHECK_EQ(info_num(info, "duration"), 5304);
        CHECK(!info_bool(info, "is_live"));
        CHECK_EQ(arr_count(info, "_old_archive_ids"), 1u);
        CHECK_EQ(arr_str(info, "_old_archive_ids", 0), "zdf 260519_2015_sendung_his");
        // Chapters: the offset-0 chapter is dropped (Python traverse filter quirk).
        const Value* chapters = info.find("chapters");
        CHECK(chapters != nullptr && chapters->is_array() && chapters->as_array().size() == 1);
        if (chapters && chapters->is_array() && !chapters->as_array().empty()) {
            CHECK_EQ(chapters->as_array()[0].find("start_time")->as_number(), 60);
            CHECK_EQ(chapters->as_array()[0].find("title")->as_string(), "Middle");
        }
        const Value* thumbs = info.find("thumbnails");
        CHECK(thumbs != nullptr && thumbs->is_array() && thumbs->as_array().size() == 2);
        if (thumbs && thumbs->is_array() && thumbs->as_array().size() == 2) {
            CHECK_EQ(thumbs->as_array()[0].find("id")->as_string(), "2400x1350");
            CHECK_EQ(thumbs->as_array()[0].find("preference")->as_number(), 0);
            CHECK_EQ(thumbs->as_array()[0].find("width")->as_number(), 2400);
            CHECK_EQ(thumbs->as_array()[0].find("height")->as_number(), 1350);
            CHECK_EQ(thumbs->as_array()[1].find("id")->as_string(), "original");
            CHECK_EQ(thumbs->as_array()[1].find("preference")->as_number(), 1);
        }
        const Value* subs = info.find("subtitles");
        CHECK(subs != nullptr);
        const Value* deu = subs ? subs->find("deu") : nullptr;
        CHECK(deu != nullptr && deu->is_array() && deu->as_array().size() == 1);
        if (deu && deu->is_array() && !deu->as_array().empty())
            CHECK_EQ(deu->as_array()[0].find("url")->as_string(), "https://cdn.example.com/zdf-de.vtt");
        CHECK_EQ(fmt_count(info), 4u);
        size_t imp4 = fmt_idx_by_url(info, "https://cdn.example.com/zdf-720.mp4");
        CHECK(imp4 != static_cast<size_t>(-1));
        CHECK_EQ(fmt_str(info, imp4, "format_id"), "http-h264_aac_mp4_http_na_na");
        CHECK_EQ(fmt_str(info, imp4, "format_note"), "main");
        CHECK_EQ(fmt_num(info, imp4, "height"), 720);
        CHECK_EQ(fmt_num(info, imp4, "width"), 1280);
        CHECK_EQ(fmt_num(info, imp4, "filesize"), 12345678);
        CHECK_EQ(fmt_str(info, imp4, "language"), "deu");
        CHECK_EQ(fmt_num(info, imp4, "language_preference"), 10);
        CHECK(fmt_is_null(info, imp4, "tbr"));
        size_t iad = fmt_idx_by_url(info, "https://cdn.example.com/zdf-720-ad.mp4");
        CHECK(iad != static_cast<size_t>(-1));
        CHECK_EQ(fmt_str(info, iad, "format_note"), "ad");
        CHECK_EQ(fmt_num(info, iad, "language_preference"), -10);
        CHECK(fmt_is_null(info, iad, "filesize"));
        CHECK(fmt_idx_by_id(info, "hls-800") != static_cast<size_t>(-1));
        CHECK(fmt_idx_by_id(info, "hls-2500") != static_cast<size_t>(-1));
    }

    {
        auto info = extract_url("https://www.zdfheute.de/video/heute-journal/wildberger-ki-einsatz-rede-texte-100.html", ctx);
        CHECK_EQ(info_str(info, "id"), "wildberger-ki-einsatz-rede-texte-100");
        CHECK_EQ(info_str(info, "title"), "FB title");
        CHECK_EQ(info_str(info, "description"), "FB desc");
        CHECK_EQ(info_num(info, "timestamp"), 1781308800);
        CHECK_EQ(info_num(info, "duration"), 5304);
        CHECK_EQ(arr_count(info, "_old_archive_ids"), 1u);
        CHECK_EQ(arr_str(info, "_old_archive_ids", 0), "zdf 260519_2015_sendung_his");
        const Value* thumbs = info.find("thumbnails");
        CHECK(thumbs != nullptr && thumbs->is_array() && thumbs->as_array().size() == 1);
        if (thumbs && thumbs->is_array() && !thumbs->as_array().empty()) {
            CHECK_EQ(thumbs->as_array()[0].find("id")->as_string(), "2400x1350");
            CHECK_EQ(thumbs->as_array()[0].find("url")->as_string(), "https://cdn.example.com/fb.jpg");
        }
        CHECK_EQ(fmt_count(info), 4u);
        size_t imp4 = fmt_idx_by_url(info, "https://cdn.example.com/zdf-720.mp4");
        CHECK(imp4 != static_cast<size_t>(-1));
        CHECK(fmt_is_null(info, imp4, "width"));
        CHECK_EQ(fmt_str(info, imp4, "format_note"), "main");
    }

    {
        auto info = extract_url("https://www.zdf.de/sport/das-aktuelle-sportstudio-220", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "das-aktuelle-sportstudio-220");
        CHECK_EQ(info_str(info, "title"), "Channel title");
        CHECK_EQ(info_str(info, "description"), "Channel desc");
        CHECK_EQ(entry_count(info), 1u);
        CHECK_EQ(entry_str(info, 0, "id"), "ep1");
        CHECK_EQ(entry_str(info, 0, "title"), "Ep 1");
        CHECK_EQ(entry_str(info, 0, "description"), "Ep desc");
        CHECK_EQ(entry_num(info, 0, "timestamp"), 1779148800);
        CHECK_EQ(entry_num(info, 0, "episode_number"), 1);
        CHECK_EQ(entry_num(info, 0, "season_number"), 2026);
        CHECK_EQ(entry_str(info, 0, "url"), "https://www.zdf.de/video/dokus/ep1");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "ZDF");
    }

    {
        auto info = extract_url("https://zingmp3.vn/bai-hat/Test-Song/ZWZB9WAB.html", ctx);
        // The signed request URL carries the expected sig.
        CHECK(g_zing_song_url.find("sig=fdfad3ba810e7d8c655b0f25d97f9ca21bd937fb855d9f086e64a710ff057f1419cfa8a0bf94ff91664998212385d34abb645896257066242282bb4c069e6c8c") != std::string::npos);
        CHECK_EQ(info_str(info, "id"), "ZWZB9WAB");
        CHECK_EQ(info_str(info, "title"), "Song title");
        CHECK_EQ(info_str(info, "track"), "Song title");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/zing.jpg");
        CHECK_EQ(info_num(info, "duration"), 255);
        CHECK_EQ(info_str(info, "artist"), "Artist One");
        CHECK_EQ(info_str(info, "album"), "Album name");
        CHECK_EQ(info_str(info, "album_artist"), "Artist One");
        const Value* subs = info.find("subtitles");
        CHECK(subs != nullptr);
        const Value* origin = subs ? subs->find("origin") : nullptr;
        CHECK(origin != nullptr && origin->is_array() && origin->as_array().size() == 1);
        if (origin && origin->is_array() && !origin->as_array().empty())
            CHECK_EQ(origin->as_array()[0].find("url")->as_string(), "https://cdn.example.com/zing.lrc");
        CHECK_EQ(fmt_count(info), 4u);
        size_t i128 = fmt_idx_by_id(info, "128");
        CHECK(i128 != static_cast<size_t>(-1));
        CHECK_EQ(fmt_str(info, i128, "url"), "https://cdn.example.com/zing-128.mp3");
        CHECK_EQ(fmt_num(info, i128, "tbr"), 128);
        CHECK_EQ(fmt_str(info, i128, "ext"), "mp3");
        size_t i320 = fmt_idx_by_id(info, "320");
        CHECK(i320 != static_cast<size_t>(-1));
        CHECK_EQ(fmt_num(info, i320, "tbr"), 320);
        CHECK(fmt_idx_by_id(info, "hls-800") != static_cast<size_t>(-1));
        CHECK(fmt_idx_by_id(info, "hls-2500") != static_cast<size_t>(-1));
    }

    {
        auto info = extract_url("https://zingmp3.vn/video-clip/K-ICM-x-RYO-Video/ZO8ZF7C7.html", ctx);
        CHECK_EQ(info_str(info, "id"), "ZO8ZF7C7");
        CHECK_EQ(info_str(info, "title"), "Video title");
        CHECK_EQ(info_num(info, "duration"), 207);
        CHECK_EQ(info_str(info, "artist"), "K-ICM, RYO");
        CHECK_EQ(info_str(info, "album"), "Video album");
        CHECK_EQ(fmt_count(info), 2u);
        size_t i720 = fmt_idx_by_id(info, "mp4-720");
        CHECK(i720 != static_cast<size_t>(-1));
        CHECK_EQ(fmt_str(info, i720, "url"), "https://cdn.example.com/zing-v-720.mp4");
        CHECK_EQ(fmt_num(info, i720, "height"), 720);
        size_t i1080 = fmt_idx_by_id(info, "mp4-1080");
        CHECK(i1080 != static_cast<size_t>(-1));
        CHECK_EQ(fmt_str(info, i1080, "url"), "https://cdn.example.com/zing-v-1080.mp4");
        CHECK_EQ(fmt_num(info, i1080, "height"), 1080);
    }

    {
        auto info = extract_url("https://zingmp3.vn/album/Album/ZOC7WUZC.html", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "ZOC7WUZC");
        CHECK_EQ(info_str(info, "title"), "Album title");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "url"), "https://zingmp3.vn/bai-hat/Song-One/ZWZB9WAB.html");
        CHECK_EQ(entry_str(info, 1, "url"), "https://zingmp3.vn/bai-hat/Song-Two/ZWZB9WAC.html");
    }

    {
        auto info = extract_url("https://zingmp3.vn/zing-chart", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "zing-chart");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "url"), "https://zingmp3.vn/bai-hat/A/ZWZB9WAB.html");
    }

    {
        auto info = extract_url("https://zingmp3.vn/top100", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "top100");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "url"), "https://zingmp3.vn/bai-hat/A/ZWZB9WAB.html");
        CHECK_EQ(entry_str(info, 1, "url"), "https://zingmp3.vn/bai-hat/B/ZWZB9WAC.html");
    }

    {
        auto info = extract_url("https://zingmp3.vn/zing-chart-tuan/Bai-hat-Viet-Nam/IWZ9Z08I.html", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "IWZ9Z08I");
        CHECK_EQ(info_str(info, "title"), "zing-chart-vn");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "url"), "https://zingmp3.vn/bai-hat/A/ZWZB9WAB.html");
        CHECK_EQ(entry_str(info, 1, "url"), "https://zingmp3.vn/bai-hat/B/ZWZB9WAC.html");
    }

    {
        auto info = extract_url("https://zingmp3.vn/the-loai-video/Viet-Nam/IWZ9Z08I.html", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "IWZ9Z08I");
        CHECK_EQ(info_str(info, "title"), "the-loai-video_Viet-Nam");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "url"), "https://zingmp3.vn/video-clip/A/ZO8ZF7C7.html");
        CHECK_EQ(entry_str(info, 1, "url"), "https://zingmp3.vn/video-clip/B/ZO8ZF7C8.html");
    }

    {
        auto info = extract_url("https://zingmp3.vn/Mr-Siro/bai-hat", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "IWZ98609");
        CHECK_EQ(info_str(info, "title"), "Mr. Siro - bai-hat");
        CHECK_EQ(info_str(info, "description"), "Bio here");
        CHECK_EQ(entry_count(info), 1u);
        CHECK_EQ(entry_str(info, 0, "url"), "https://zingmp3.vn/bai-hat/A/ZWZB9WAB.html");
    }

    {
        auto info = extract_url("https://zingmp3.vn/Mr-Siro/album", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "IWZ98609");
        CHECK_EQ(info_str(info, "title"), "Mr. Siro - album");
        CHECK_EQ(info_str(info, "description"), "Bio here");
        CHECK_EQ(entry_count(info), 1u);
        CHECK_EQ(entry_str(info, 0, "url"), "https://zingmp3.vn/album/A/ZWZAEZZD.html");
    }

    {
        auto info = extract_url("https://zingmp3.vn/moi-phat-hanh", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "moi-phat-hanh");
        CHECK_EQ(entry_count(info), 1u);
        CHECK_EQ(entry_str(info, 0, "url"), "https://zingmp3.vn/bai-hat/A/ZWZB9WAB.html");
    }

    {
        auto info = extract_url("https://zingmp3.vn/new-release/song", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "new-release-song");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "url"), "https://zingmp3.vn/bai-hat/A/ZWZB9WAB.html");
        CHECK_EQ(entry_str(info, 1, "url"), "https://zingmp3.vn/bai-hat/B/ZWZB9WAC.html");
    }

    {
        auto info = extract_url("https://zingmp3.vn/hub/Nhac-Moi/IWZ9Z0CA.html", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "IWZ9Z0CA");
        CHECK_EQ(info_str(info, "title"), "Hub title");
        CHECK_EQ(info_str(info, "description"), "Hub desc");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "url"), "https://zingmp3.vn/bai-hat/A/ZWZB9WAB.html");
        CHECK_EQ(entry_str(info, 1, "url"), "https://zingmp3.vn/bai-hat/B/ZWZB9WAC.html");
    }

    {
        auto info = extract_url("https://zingmp3.vn/liveradio/IWZ979UB.html", ctx);
        CHECK_EQ(info_str(info, "id"), "IWZ979UB");
        CHECK_EQ(info_str(info, "title"), "Radio title");
        CHECK_EQ(info_str(info, "description"), "Radio desc");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/radio.jpg");
        CHECK(info_bool(info, "is_live"));
        CHECK_EQ(info_num(info, "view_count"), 1234);
        CHECK_EQ(info_num(info, "like_count"), 56);
        CHECK_EQ(fmt_count(info), 2u);
        CHECK(fmt_idx_by_id(info, "800") != static_cast<size_t>(-1));
        CHECK(fmt_idx_by_id(info, "2500") != static_cast<size_t>(-1));
        const Value* subs = info.find("subtitles");
        CHECK(subs != nullptr && subs->is_object() && subs->as_object().empty());
    }

    {
        auto info = extract_url("https://zingmp3.vn/pgr/Pod-One/68Z9W66B.html", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "68Z9W66B");
        CHECK_EQ(info_str(info, "title"), "Podcast title");
        CHECK_EQ(info_str(info, "description"), "Podcast desc");
        CHECK_EQ(entry_count(info), 1u);
        CHECK_EQ(entry_str(info, 0, "url"), "https://zingmp3.vn/eps/Ep-One/ZZD9ACWI.html");
    }

    {
        auto info = extract_url("https://zingmp3.vn/cgr", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "cgr");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "url"), "https://zingmp3.vn/pgr/Pod-One/68Z9W66B.html");
        CHECK_EQ(entry_str(info, 1, "url"), "https://zingmp3.vn/pgr/Pod-Two/68Z9W66C.html");
    }

    {
        auto ctx_z = ctx_for(Value::object({
            {"zattoo_power_guide_hash", Value("pgh-test")},
        }));
        auto info = extract_url("https://zattoo.com/program/zdf/250170418", ctx_z);
        CHECK_EQ(info_str(info, "id"), "250170418");
        CHECK_EQ(info_str(info, "title"), "Program title");
        CHECK_EQ(info_str(info, "description"), "Program desc");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/zattoo.jpg");
        CHECK_EQ(info_str(info, "creator"), "ZDF HD");
        CHECK_EQ(info_str(info, "episode"), "Episode title");
        CHECK_EQ(info_num(info, "episode_number"), 1655);
        CHECK_EQ(info_num(info, "release_year"), 2022);
        CHECK_EQ(arr_count(info, "categories"), 1u);
        CHECK_EQ(arr_str(info, "categories", 0), "cat1");
        CHECK_EQ(arr_count(info, "tags"), 2u);
        CHECK_EQ(arr_str(info, "tags", 0), "tag1");
        CHECK_EQ(arr_str(info, "tags", 1), "tag2");
        CHECK_EQ(fmt_count(info), 4u);
        size_t idv720 = fmt_idx_by_id(info, "dash-5000-A-v720");
        CHECK(idv720 != static_cast<size_t>(-1));
        CHECK_EQ(fmt_num(info, idv720, "quality"), 1);
        CHECK_EQ(fmt_str(info, idv720, "protocol"), "http_dash_segments");
        CHECK_EQ(fmt_num(info, idv720, "height"), 720);
        size_t idv360 = fmt_idx_by_id(info, "dash-5000-A-v360");
        CHECK(idv360 != static_cast<size_t>(-1));
        CHECK_EQ(fmt_num(info, idv360, "quality"), 1);
        size_t ih800 = fmt_idx_by_id(info, "hls7-3000-B-800");
        CHECK(ih800 != static_cast<size_t>(-1));
        CHECK(fmt_is_null(info, ih800, "quality"));
        size_t ih2500 = fmt_idx_by_id(info, "hls7-3000-B-2500");
        CHECK(ih2500 != static_cast<size_t>(-1));
        CHECK(fmt_is_null(info, ih2500, "quality"));
    }

    {
        auto ctx_z = ctx_for(Value::object({
            {"zattoo_power_guide_hash", Value("pgh-test")},
        }));
        auto info = extract_url("https://zattoo.com/live/srf1", ctx_z);
        CHECK_EQ(info_str(info, "id"), "srf1");
        CHECK_EQ(info_str(info, "title"), "srf1");
        CHECK(info_bool(info, "is_live"));
        CHECK_EQ(fmt_count(info), 4u);
        CHECK(fmt_idx_by_id(info, "dash-5000-A-v720") != static_cast<size_t>(-1));
        CHECK(fmt_idx_by_id(info, "hls7-3000-B-2500") != static_cast<size_t>(-1));
    }

    {
        auto ctx_z = ctx_for(Value::object({
            {"zattoo_power_guide_hash", Value("pgh-test")},
        }));
        auto info = extract_url("https://zattoo.com/recordings?recording=193615508", ctx_z);
        CHECK_EQ(info_str(info, "id"), "250170418");
        CHECK_EQ(info_str(info, "title"), "Program title");
        CHECK_EQ(info_str(info, "creator"), "ZDF HD");
        CHECK_EQ(info_str(info, "episode"), "Episode title");
        CHECK_EQ(info_str(info, "description"), "Program desc");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/zattoo.jpg");
        CHECK_EQ(info_num(info, "episode_number"), 1655);
        CHECK_EQ(info_num(info, "release_year"), 2022);
        CHECK_EQ(fmt_count(info), 4u);
        CHECK(fmt_idx_by_id(info, "dash-5000-A-v720") != static_cast<size_t>(-1));
        CHECK(fmt_idx_by_id(info, "hls7-3000-B-2500") != static_cast<size_t>(-1));
    }

    {
        auto ctx_z = ctx_for(Value::object({
            {"zattoo_power_guide_hash", Value("pgh-test")},
        }));
        auto info = extract_url("https://zattoo.com/vod/movies/999", ctx_z);
        CHECK_EQ(info_str(info, "id"), "999");
        CHECK_EQ(info_str(info, "title"), "Movie title");
        CHECK_EQ(info_str(info, "description"), "Movie desc");
        CHECK_EQ(info_num(info, "duration"), 5400);
        CHECK_EQ(info_num(info, "release_year"), 2021);
        CHECK_EQ(fmt_count(info), 4u);
        CHECK(fmt_idx_by_id(info, "dash-5000-A-v720") != static_cast<size_t>(-1));
        CHECK(fmt_idx_by_id(info, "hls7-3000-B-2500") != static_cast<size_t>(-1));
    }

    {
        // No power guide hash -> login-required error.
        CHECK_THROWS(extract_url("https://zattoo.com/program/zdf/250170418", ctx));
    }

    {
        // NetPlusTV uses the netplus.tv host.
        auto ctx_n = ctx_for(Value::object({
            {"zattoo_power_guide_hash", Value("pgh-test")},
        }));
        auto info = extract_url("https://netplus.tv/program/daserste/210177916", ctx_n);
        CHECK_EQ(info_str(info, "id"), "210177916");
        CHECK_EQ(fmt_count(info), 4u);
    }

    CHECK_EQ(all_extractors().size(), 587u);
    test_finish("test_extractors_group17");
    return 0;
}
