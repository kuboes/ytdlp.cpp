// Tests for src/extractors_group16.cpp (site extractors, group 16).
// The fetcher serves canned pages, so no real site is contacted.
// Fixtures are minimal pages containing exactly what each Python
// _real_extract reads (see yt-dlp-src/yt_dlp/extractor/*.py); expected
// values are from cpp/scripts/oracle_group16.py (fresh run).
#include "extractor_base.hpp"
#include "extractors_group16.hpp"
#include "utils_url.hpp"

#include <functional>
#include <memory>
#include <set>

#include "test_common.hpp"

using namespace ytdlp;

// Fixtures generated from cpp/scripts/oracle_group16.py (same strings).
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

static const char* kXHS_PAGE = R"PAGE(<html><head><title>XHS</title>
<meta property="og:title" content="OG title here">
</head><body>
<script>window.__INITIAL_STATE__ = {"note": {"noteDetailMap": {"6411cf99000000001300b6d9": {"note": {"title": "XHS title", "desc": "XHS desc #tag1[topic]# #tag2[topic]#", "tagList": [{"name": "tag1"}, {"name": "tag2"}], "user": {"userId": "5c31698d0000000007018a31"}, "video": {"media": {"stream": {"h264": [{"masterUrl": "https://cdn.example.com/xhs-720.mp4", "backupUrls": ["https://cdn.example.com/xhs-720-bak.mp4"], "fps": 30, "width": 1280, "height": 720, "videoCodec": "h264", "audioCodec": "aac", "audioBitrate": 128000, "videoBitrate": 2000000, "audioChannels": 2, "avgBitrate": 2128000, "qualityType": "HD", "size": 12345678, "duration": 101726}, {"masterUrl": "https://cdn.example.com/xhs-360.mp4", "backupUrls": [], "fps": 30, "width": 640, "height": 360, "videoCodec": "h264", "audioCodec": "aac", "audioBitrate": 64000, "videoBitrate": 800000, "audioChannels": 2, "avgBitrate": 864000, "qualityType": "SD", "size": 5000000, "duration": 101726}]}, "consumer": {"originVideoKey": "orig-key-123"}}}, "imageList": [{"urlDefault": "https://cdn.example.com/xhs-thumb.jpg", "urlPre": "https://cdn.example.com/xhs-thumb-pre.jpg", "height": 720, "width": 1280}]}}}}};</script>
</body></html>)PAGE";

static const char* kXPC_PAGE = R"PAGE(<html><head><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"detail": {"video": {"vid": "vid123", "appKey": "appkey1"}}}}}</script></head><body></body></html>)PAGE";

static const char* kXPC_API = R"PAGE({"data": {"title": "XPC title", "description": "XPC desc", "duration": 151, "categories": ["cat1", "cat2"], "keywords": ["k1", "k2"], "cover": "https://cdn.example.com/xpc.jpg", "owner": {"username": "XPC user", "id": 10357277}, "resource": {"progressive": [{"url": "https://cdn.example.com/xpc-720.mp4", "width": 1280, "height": 720}, {"url": "https://cdn.example.com/xpc-360.mp4", "width": 640, "height": 360}], "hls": {"url": "https://cdn.example.com/xpc/index.m3u8"}, "dash": {"url": "https://cdn.example.com/xpc/manifest.mpd"}}}})PAGE";

static const char* kXMINUS_PAGE = R"PAGE(<html><head><title>XMinus</title></head><body>
<a href="/artist/123">Test Artist</a>
<span class="minustrack-full-title">Test Song</span>
<span class="player-duration">2:36</span>
<div class="dw-info">320 кбит/c 5.9 мб</div>
<span><i class="icon-chart-bar"></i>1234</span>
<pre id="lyrics-original">line1
line2</pre>
<div id="player-bottom" data-k="abcdef"></div>
</body></html>)PAGE";

static const char* kXNXX_PAGE = R"PAGE(<html><head>
<meta property="og:title" content="XNXX title">
<meta property="og:image" content="https://cdn.example.com/xnxx.jpg">
<meta property="og:duration" content="469">
</head><body>
<script>
setVideoTitle('XNXX title');
setVideoUrlLow('https://cdn.example.com/xnxx-low.mp4');
setVideoUrlHigh('https://cdn.example.com/xnxx-high.mp4');
setVideoHLS('https://cdn.example.com/xnxx/index.m3u8');
setThumbUrl('https://cdn.example.com/xnxx-thumb.jpg');
setThumbUrl169('https://cdn.example.com/xnxx-thumb169.jpg');
</script>
<span id="nb-views-number">1,234</span>
</body></html>)PAGE";

static const char* kXXXY_PAGE = R"PAGE(<html><head>
<title>XXXY title - XXXYMovies.com</title>
<meta name="keywords" content="cat1,cat2,cat3">
</head><body>
<div class="block_header"><h1>XXXY title</h1></div>
<script>video_url: 'https://cdn.example.com/xxxy.mp4', preview_url: 'https://cdn.example.com/xxxy.jpg',</script>
<span>Duration:</span> 15:31
<div class="video_views"> 5678</div>
> Likes <b>(123)</b>
> Dislike <b>(4)</b>
</body></html>)PAGE";

static const char* kXBOX_PAGE = R"PAGE(<html><head>
<meta property="og:title" content="Xbox title">
</head><body>
<video controls src="https://cdn.example.com/xbox.mp4"></video>
<div>>Recorded: 07-Aug-2014</div>
<div>>Size: 26.8 MB</div>
<div>>Duration: 56 Seconds</div>
<div>>Views: 987</div>
</body></html>)PAGE";

static const char* kXVIDEOS_PAGE = R"PAGE(<html><head><title>XVideos title - XVIDEOS.COM</title>
<meta property="og:title" content="XVideos OG title">
<meta property="og:duration" content="1238">
</head><body>
<script>
setVideoTitle('XVideos title');
setThumbUrl('https://cdn.example.com/xv-thumb.jpg');
setThumbUrl169('https://cdn.example.com/xv-thumb169.jpg');
setVideoUrlLow('https://cdn.example.com/xv-low.mp4');
setVideoUrlHigh('https://cdn.example.com/xv-high.mp4');
setVideoHLS('https://cdn.example.com/xv/index.m3u8');
</script>
<a href="https://cdn.example.com/xv-flv.flv?flv_url=https%3A%2F%2Fcdn.example.com%2Fxv-flv.mp4&amp;">x</a>
</body></html>)PAGE";

static const char* kXIMALAYA_TRACK = R"PAGE({"title": "Ximalaya title", "nickname": "Ximalaya user", "uid": 61425525, "intro": "line1\r\nline2", "category_name": "cat1", "duration": 93, "play_count": 1000, "favorites_count": 55, "cover_url": "https://cdn.example.com/xm.jpg", "cover_url_142": "https://cdn.example.com/xm142.jpg", "play_path_32": "https://cdn.example.com/xm-24k.mp3", "play_path_64": "https://cdn.example.com/xm-64k.mp3"})PAGE";

static const char* kXIMALAYA_ALBUM_P1 = R"PAGE({"data": {"trackTotalCount": 2, "pageSize": 1, "tracks": [{"albumTitle": "Album title", "url": "/sound/111", "trackId": 111, "title": "Track 1"}]}})PAGE";

static const char* kXIMALAYA_ALBUM_P2 = R"PAGE({"data": {"trackTotalCount": 2, "pageSize": 1, "tracks": [{"albumTitle": "Album title", "url": "/sound/222", "trackId": 222, "title": "Track 2"}]}})PAGE";

static const char* kYAPFILES_LOAD = R"PAGE({"player": {"playlist": "https://api.yapfiles.ru/playlist/123.json", "title": "YapFiles title", "poster": "https://cdn.example.com/yap.jpg", "hd": 720, "length": 72}})PAGE";

static const char* kYAPFILES_PLAYLIST = R"PAGE({"player": {"main": {"file": "https://cdn.example.com/yap-sd.mp4", "file_hd": "https://cdn.example.com/yap-hd.mp4"}}})PAGE";

static const char* kYFANEFA_PAGE = R"PAGE(<html><head>
<meta property="og:title" content="Yfanefa OG title">
</head><body>
<script>iwPlayer.options["player1"] = {"url": "https://cdn.example.com/yfanefa.mp4", "signature": "?sig=abc", "preview": "https://cdn.example.com/yfanefa.jpg", "duration": 5239};</script>
</body></html>)PAGE";

static const char* kYAHOO_CAAS = R"PAGE({"items": [{"data": {"partnerData": {"type": "video", "uuid": "f885cf7f-43d4-3450-9fac-46ac30ece521", "title": "Yahoo title", "summary": "Yahoo summary"}}}]})PAGE";

static const char* kYAHOO_STREAMS_META = R"PAGE({"query": {"results": {"mediaObj": [{"meta": {"title": "Yahoo title", "description": "Yahoo desc", "thumbnail": "http://cdn.example.com/yahoo.jpg", "publish_time": "2013-11-29T10:00:00Z", "duration": 128, "view_count": 1234, "show_name": "Yahoo show"}}]}}})PAGE";

static const char* kYAHOO_STREAMS_MP4 = R"PAGE({"query": {"results": {"mediaObj": [{"status": {"msg": "ok"}, "streams": [{"host": "https://cdn.example.com", "path": "/yahoo-720.mp4", "format": "mp4", "bitrate": 1500, "width": 1280, "height": 720, "framerate": 30}, {"host": "https://cdn.example.com", "path": "/yahoo-360.mp4", "format": "mp4", "bitrate": 800, "width": 640, "height": 360, "framerate": 30}], "closedcaptions": [{"url": "https://cdn.example.com/yahoo-en.vtt", "lang": "en-US", "content_type": "text/vtt"}]}]}}})PAGE";

static const char* kYAHOO_STREAMS_WEBM = R"PAGE({"query": {"results": {"mediaObj": [{"status": {"msg": "ok"}, "streams": [{"host": "https://cdn.example.com", "path": "/yahoo-720.webm", "format": "webm", "bitrate": 1200, "width": 1280, "height": 720, "framerate": 30}], "closedcaptions": []}]}}})PAGE";

static const char* kYJP_PAGE = R"PAGE(<html><head>
<meta property="og:title" content="YJP OG title">
<meta property="og:description" content="YJP OG desc">
<meta property="og:image" content="https://cdn.example.com/yjp.jpg">
</head><body>
<script>window.__PRELOADED_STATE__ = {"articleDetail": {"headline": "YJP headline", "paragraphs": [{"objectItems": [{"video": {"vid": 12345}}]}]}, "pageData": {"spaceId": "space1", "description": "YJP page desc", "ogpImage": "https://cdn.example.com/yjp-ogp.jpg"}};</script>
</body></html>)PAGE";

static const char* kYJP_API = R"PAGE({"ResultSet": {"Result": [{"VideoUrlSet": {"VideoUrl": [{"delivery": "hls", "Url": "https://cdn.example.com/yjp/index.m3u8"}, {"delivery": "http", "Url": "https://cdn.example.com/yjp-720.mp4", "bitrate": 1500, "height": 720, "width": 1280}]}}]}})PAGE";

static const char* kYDISK_PAGE = R"PAGE(<html><head></head><body>
<script id="store-prefetch" type="application/json">{"rootResourceId": "res1", "resources": {"res1": {"name": "ydisk-video.mp4", "uid": "uid1", "meta": {"ext": "mp4", "mime_type": "video/mp4", "size": 12345678, "short_url": "https://disk.yandex.com/i/abc123"}, "videoStreams": {"duration": 123456, "videos": [{"url": "https://cdn.example.com/ydisk/index.m3u8", "dimension": "adaptive"}, {"url": "https://cdn.example.com/ydisk-720.mp4", "dimension": "720p", "size": {"width": 1280, "height": 720}}]}}}, "users": {"uid1": {"displayName": "YDisk user"}}, "environment": {}}</script>
</body></html>)PAGE";

static const char* kYDISK_DL = R"PAGE({"href": "https://cdn.example.com/ydisk-source.mp4"})PAGE";

static const char* kYVIDEO_GRAPHQL = R"PAGE({"player": {"content": {"content": {"computed_title": "YandexVideo title", "content_url": "https://cdn.example.com/yvideo.mp4", "description": "YVideo desc", "dislikes": 5, "duration": 300, "likes": 100, "program_title": "YVideo show", "release_date": 1700000000, "release_year": 2023, "restriction_age": 12, "season": {"season_number": 2, "id": "s2"}, "streams": [{"url": "https://cdn.example.com/yvideo/index.m3u8"}, {"url": "https://cdn.example.com/yvideo/manifest.mpd"}], "thumbnail": "https://cdn.example.com/yvideo.jpg", "title": "YandexVideo title", "views_count": 9999}}}})PAGE";

static const char* kYVIDEO_PREVIEW_PAGE = R"PAGE(<html><body><script>window.Ya.__inline_params__ = JSON.parse('{\u0022video\u0022: {\u0022url\u0022: \u0022https://cdn.example.com/yvpreview.mp4\u0022}}');</script></body></html>)PAGE";

static const char* kZEN_PAGE = R"PAGE(<html><body><script>
var _params = ({"ssrData": {"videoMetaResponse": {"title": "Zen title", "description": "Zen desc", "image": "https://cdn.example.com/zen.jpg", "publicationDate": 1700000000, "tags": ["t1", "t2"], "source": {"title": "Zen channel"}, "video": {"duration": 250, "views": 5000, "id": "60c7c443da18892ebfe85ed7", "streams": ["https://cdn.example.com/zen-720.mp4?ct=0&type=720p", "https://cdn.example.com/zen/index.m3u8?ct=8", "https://cdn.example.com/zen/manifest.mpd?ct=6"]}}}});
</script></body></html>)PAGE";

static const char* kZEN_CHANNEL_PAGE = R"PAGE(<html><body><script>
var _params = ({"ssrData": {"exportResponse": {"channel": {"source": {"title": "Zen channel title", "description": "Zen channel desc"}}, "feedData": {"items": [{"tab": "longs", "link": "https://dzen.ru/media/id/606fd806cc13cb3c58c05cf5/vid1-60c7c443da18892ebfe85ed7", "id": "60c7c443da18892ebfe85ed7", "title": "Zen video 1"}, {"tab": "shorts", "link": "https://dzen.ru/media/id/606fd806cc13cb3c58c05cf5/vid2-60c7c443da18892ebfe85ed8", "id": "60c7c443da18892ebfe85ed8", "title": "Zen video 2"}], "more": {"link": null}}}}}});
</script></body></html>)PAGE";

static const char* kYAPPY_PAGE = R"PAGE(<html><head>
<meta property="og:title" content="Yappy OG title">
<meta property="og:image" content="https://cdn.example.com/yappy-og.jpg">
</head><body>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "Yappy LD title", "description": "Yappy LD desc", "uploadDate": "2022-08-30T10:00:00Z", "thumbnailUrl": "https://cdn.example.com/yappy-ld.jpg", "interactionStatistic": {"userInteractionCount": 777}}</script>
<script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"data": {"link": "https://cdn.example.com/yappy.mp4", "audio": {"link": "https://cdn.example.com/yappy.mp3"}, "thumbnail": "https://cdn.example.com/yappy-thumb.jpg", "description": "Yappy desc", "publishedAt": "2022-08-30T10:00:00Z", "viewsCount": 1234, "likesCount": 56, "creator": {"firstName": "Yappy", "uuid": "59a0c8c485e5410b9c43474bf4c6a373"}, "categories": [{"name": "cat1"}, {"name": "cat2"}], "sharingCount": 7}}}}</script>
</body></html>)PAGE";

static const char* kYAPPY_LIST_P1 = R"PAGE({"results": [{"uuid": "47fea6d8586f48d1a0cf96a7342aabd2", "description": "Video 1"}, {"uuid": "3862451954ad4bd58ae2ccefddb0bd33", "description": "Video 2"}]})PAGE";

static const char* kYAPPY_LIST_P2 = R"PAGE({"results": []})PAGE";

static const char* kYLE_PAGE = R"PAGE(<html><head>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "K1, J2: Pouchit | Modernit miehet", "thumbnailUrl": "https://cdn.example.com/yle.jpg"}</script>
</head><body></body></html>)PAGE";

static const char* kYLE_API = R"PAGE({"data": {"ongoing_ondemand": {"description": {"fin": "Yle desc fin"}, "title": {"fin": "Pouchit"}, "series": {"title": {"fin": "Modernit miehet"}}, "episode_number": 2, "content_rating": {"age_restriction": 7}, "start_time": "2019-01-05T10:00:00Z", "duration": {"duration_in_seconds": 1435}, "manifest_url": "https://cdn.example.com/yle/index.m3u8", "subtitles": [{"uri": "https://cdn.example.com/yle-fi.srt", "language": "fi", "kind": "subtitles"}, {"uri": "https://cdn.example.com/yle-sv.srt", "language": "sv", "kind": "subtitles"}]}}})PAGE";

static const char* kYOUJIZZ_PAGE = R"PAGE(<html><head><title>YouJizz title - YouJizz</title></head><body>
<script>
Encodings = [{"filename": "https://cdn.example.com/youjizz-720.mp4", "name": "720p"}, {"filename": "https://cdn.example.com/youjizz/index.m3u8", "name": "hls"}];
</script>
<strong>Runtime:</strong>47:54
<strong>Uploaded By: <a href="/user/x">YouJizz user</a></strong>
</body></html>)PAGE";

static const char* kYOUNOW_INFO = R"PAGE({"errorCode": 0, "errorMsg": "", "userId": 14629760, "broadcastId": 123456, "awsUrl": "https://cdn.example.com/younow.jpg", "tags": ["tag1", "tag2"], "viewers": 100, "likes": 50, "user": {"profileUrlString": "its_Kateee_"}})PAGE";

static const char* kYOUNOW_MOMENTS_P1 = R"PAGE({"items": [{"type": "moment", "momentId": 20712117, "text": "Moment 1", "views": 10, "likes": 2, "created": 1490432040, "owner": {"name": "GABO", "userId": 35917228}}, {"type": "collection", "momentsIds": [20712118], "created": 1490432000}]})PAGE";

static const char* kYOUNOW_MOMENTS_P2 = R"PAGE({"items": []})PAGE";

static const char* kYOUNOW_MOMENT = R"PAGE({"item": {"momentId": 20712117, "text": "Moment 1", "views": 10, "likes": 2, "created": 1490432040, "owner": {"name": "GABO", "userId": 35917228}}})PAGE";

static const char* kYOUNOW_MOMENT2 = R"PAGE({"item": {"momentId": 20712118, "text": "Moment 2", "views": 5, "likes": 1, "created": 1490431000, "owner": {"name": "GABO", "userId": 35917228}}})PAGE";

static const char* kYOUPORN_PAGE = R"PAGE(<html><head>
<meta property="og:title" content="YouPorn OG title">
<meta property="og:description" content="YouPorn OG desc">
</head><body>
<div id="watch-container"></div>
<div class="watchVideoTitle">YouPorn title</div>
<div id="description">YouPorn description here</div>
<div class="submitByLink">YouPorn user</div>
<div>UPLOADED: <span>Jan 15, 2020</span></div>
<div data-value="12345"><label>Views:</label></div>
>All Comments (67)
<div>Categories: <a href="/category/x">cat1</a><a href="/category/y">cat2</a></div>
<div>Tags:</div><div class="tagBoxContent"><a href="/porntags/x">tag1</a><a href="/porntags/y">tag2</a></div>
<script>
playervars: {"duration": 600, "mediaDefinitions": [{"format": "hls", "videoUrl": "https://cdn.example.com/youporn/hls.json"}, {"format": "mp4", "videoUrl": "https://cdn.example.com/youporn/mp4.json"}]};
imageurl = 'https://cdn.example.com/youporn.jpg';
</script>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "YouPorn LD title", "description": "YouPorn LD desc", "uploadDate": "2020-01-15T10:00:00Z", "thumbnailUrl": "https://cdn.example.com/youporn-ld.jpg", "interactionStatistic": {"userInteractionCount": 999}}</script>
</body></html>)PAGE";

static const char* kYOUPORN_HLS_JSON = R"PAGE([{"format": "hls", "videoUrl": "https://cdn.example.com/youporn/index.m3u8", "defaultQuality": false}, {"format": "hls", "videoUrl": "https://cdn.example.com/youporn/720.m3u8", "defaultQuality": true}])PAGE";

static const char* kYOUPORN_MP4_JSON = R"PAGE([{"format": "mp4", "videoUrl": "https://cdn.example.com/youporn/720p_1500k_505835/file.mp4", "videoSize": 12345678, "quality": 720}, {"format": "mp4", "videoUrl": "https://cdn.example.com/youporn/360p_800k_505835/file.mp4", "videoSize": 5000000, "quality": 360}])PAGE";

static const char* kYOUPORN_LIST_P1 = R"PAGE(<html><body>
<a class="video-title" href="https://www.youporn.com/watch/111/">Video 1</a>
<a class="video-title" href="https://www.youporn.com/watch/222/">Video 2</a>
<div id="next"><a href="/category/popular-with-women/popular/?page=2">Next</a></div>
</body></html>)PAGE";

static const char* kYOUPORN_LIST_P2 = R"PAGE(<html><body>
<a class="video-title" href="https://www.youporn.com/watch/333/">Video 3</a>
</body></html>)PAGE";

static const char* kYOUPORN_COLLECTION = R"PAGE(<html><body>
<a class="video-title" href="https://www.youporn.com/watch/111/">Video 1</a>
<div class="collection-infos">Collection: Sexy Lips 10 VIDEOS 100 VIEWS 5 days LAST UPDATED From: ph-littlewillyb</div>
</body></html>)PAGE";

static const char* kZAIKO_STREAM_PAGE = R"PAGE(<html><body>
<stream-page :stream-access='{"video_source": "https://zaiko.io/player/123"}' :event='{"name": "Zaiko event", "genres": ["Tech House"]}' :profile='{"name": "Zaiko user", "id": 454}' :stream='{"start": {"timestamp": 1583809200}}'></stream-page>
</body></html>)PAGE";

static const char* kZAIKO_PLAYER_PAGE = R"PAGE(<html><body>
<player :initial_event_info='{"status": "vod", "title": "Zaiko VOD title", "endpoint": "https://cdn.example.com/zaiko/index.m3u8", "poster_url": "https://cdn.example.com/zaiko.jpg"}'></player>
</body></html>)PAGE";

static const char* kZAIKO_EVENT_PAGE = R"PAGE(<html><head><meta property="og:image" content="https://cdn.example.com/zaiko-event.jpg"></head><body></body></html>)PAGE";

static const char* kZAIKO_ETICKET_PAGE = R"PAGE(<html><body>
<eticket :ticket-details='{"event_name": "Zaiko event", "event_img_url": "https://cdn.example.com/zaiko-ticket.jpg"}' :streams='[{"url": "https://zaiko.io/event/324868/stream/20571/20571"}]'></eticket>
</body></html>)PAGE";

static const char* kZAPIKS_PAGE = R"PAGE(<html><head>
<meta name="duration" content="PT5M30S">
<meta name="uploadDate" content="2020-01-15">
</head><body>
<div class="video-responsive" data-media-url="https://cdn.example.com/zapiks.mp4" data-playlist='{"mediaid": "12345", "title": "Zapiks title", "image": "https://cdn.example.com/zapiks.jpg", "sources": [{"file": "https://cdn.example.com/zapiks-720.mp4", "label": "720p"}, {"file": "https://cdn.example.com/zapiks-360.mp4", "label": "360p"}]}'></div>
<div class="description-text">Zapiks description here</div>
<span class="bs-label" title="tag1">tag1</span>
<span class="bs-label" title="tag2">tag2</span>
<div class="video-content-view-counter">1 234 vues</div>
<a class="video-content-user-link" href="/user/12345">Zapiks user</a>
</body></html>)PAGE";

static const char* kZEENEWS_PAGE = R"PAGE(<html><head>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "ZeeNews title", "description": "ZeeNews desc", "uploadDate": "2022-10-19T10:00:00Z", "thumbnailUrl": "https://cdn.example.com/zeenews.jpg", "embedUrl": "https://cdn.example.com/zeenews/index.m3u8", "interactionStatistic": {"userInteractionCount": 4321}}</script>
</head><body></body></html>)PAGE";

static const char* kZENPORN_PAGE = R"PAGE(<html><body>
<a href="https://mstn.nv7s.com/embed/9563799/">embed</a>
</body></html>)PAGE";

static const char* kZENPORN_INFO = R"PAGE({"video": {"title": "ZenPorn title", "description": "ZenPorn desc", "thumb": "https://cdn.example.com/zenporn.jpg", "post_date": "2023-09-25", "user": {"username": "ZenPorn user"}}})PAGE";

static const char* kZENPORN_FILE = R"PAGE([{"video_url": "L3plbnBvcm4ubXA0", "format": "mp4"}])PAGE";

static const char* kZETLAND_PAGE = R"PAGE(<html><head>
<meta name="author" content="Zetland author">
<meta property="og:title" content="Zetland OG title">
<meta property="og:description" content="Zetland OG desc">
<meta property="og:image" content="https://cdn.example.com/zetland.jpg">
<meta property="article:published_time" content="2024-01-16T10:00:00Z">
</head><body>
<script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"initialState": {"consume": {"story": {"story": {"story_content": {"content": {"title": "Zetland story title"}, "meta": {"audioFiles": ["https://cdn.example.com/zetland.mp3"], "seriesId": "62d54630-e87b-4ab1-a255-8de58dbe1b14"}, "socialDescription": "Zetland social desc"}, "sharer": {"name": "Zetland sharer", "sharer_id": "a81VP3BY"}, "published_at": "2024-01-16T10:00:00Z", "revised_at": "2024-01-18T10:00:00Z"}}}}, "metaInfo": {"meta": {"title": "Zetland meta title", "description": "Zetland meta desc", "author": "Zetland meta author"}, "ld": {"headline": "Zetland LD headline", "description": "Zetland LD desc", "author": {"name": "Zetland LD author", "url": "https://www.zetland.dk/skribent/a81VP3BY"}, "image": "https://cdn.example.com/zetland-ld.jpg", "dateModified": "2024-01-18T10:00:00Z", "datePublished": "2024-01-16T10:00:00Z", "dateCreated": "2024-01-16T10:00:00Z"}, "og": {"og:title": "Zetland OG title 2", "og:description": "Zetland OG desc 2", "og:image": "https://cdn.example.com/zetland-og.jpg"}}}}}</script>
</body></html>)PAGE";

static const char* kZHIHU_API = R"PAGE({"title": "Zhihu title", "image_url": "https://cdn.example.com/zhihu.jpg", "published_at": 1612959715, "play_count": 1000, "liked_count": 50, "comment_count": 10, "author": {"name": "Zhihu user", "id": "244ecb13b0fd7daf92235288c8ca3365", "url_token": "zhihu-user"}, "video": {"thumbnail": "https://cdn.example.com/zhihu-thumb.jpg", "duration": 146.333, "playlist": {"ld": {"url": "https://cdn.example.com/zhihu-ld.mp4", "sample_rate": 44100, "size": 1000000, "fps": 30, "height": 720, "bitrate": 1500, "width": 1280}, "sd": {"url": "https://cdn.example.com/zhihu-sd.mp4", "sample_rate": 44100, "size": 500000, "fps": 30, "height": 360, "bitrate": 800, "width": 640}}}})PAGE";

static const char* kZOOM_PAGE = R"PAGE(<html><body>
<script>window.__data__ = {"meetingId": "meet1", "fileId": "file1", "title": "Zoom title"};</script>
</body></html>)PAGE";

static const char* kZOOM_INFO = R"PAGE({"result": {"viewMp4Url": "https://cdn.example.com/zoom-view.mp4", "viewResolvtions": [1280, 720], "shareMp4Url": "https://cdn.example.com/zoom-share.mp4", "shareResolvtions": [1920, 1080], "viewMp4WithshareUrl": "https://cdn.example.com/zoom-viewshare_1280x720.mp4", "transcriptUrl": "/transcript.vtt", "ccUrl": "/cc.vtt", "chapterUrl": "/chapter.vtt", "recording": {"fileSizeInMB": "100.5"}, "meet": {"topic": "Zoom title"}, "duration": 7299}})PAGE";

static const char* kZOOM_SHARE_PAGE = R"PAGE(<html><body>
<script>window.__data__ = {"meetingId": "meet1", "fileId": "", "title": "Zoom share title"};</script>
</body></html>)PAGE";

static const char* kZOOM_SHARE_INFO = R"PAGE({"result": {"redirectUrl": "/rec/play/abc123"}})PAGE";

static const char* kZOOM_CLIPS = R"PAGE({"result": {"mediaInfo": {"mediaTopic": "Zoom clip title", "ownerName": "Zoom user", "createdTime": 1781866637000, "mediaDuration": 60, "playUrl": "https://cdn.example.com/zoomclip/index.m3u8"}, "statisticsInfo": {"count": 42}}})PAGE";

static const char* kZYPE_JSON = R"PAGE({"response": {"body": {"outputs": [{"name": "m3u8", "url": "https://cdn.example.com/zype/index.m3u8"}, {"name": "720p", "url": "https://cdn.example.com/zype-720.mp4", "bitrate": 1500, "height": 720, "width": 1280}, {"name": "mp3", "url": "https://cdn.example.com/zype.mp3", "bitrate": 128}], "subtitles": [{"label": "English", "file": "https://cdn.example.com/zype-en.vtt"}]}, "video": {"title": "Zype title", "friendly_title": "zype-title", "description": "Zype desc", "published_at": "2017-09-09T00:00:00Z", "duration": 300, "request_count": 100, "rating": 4, "season": 1, "episode": 2, "thumbnails": [{"url": "https://cdn.example.com/zype.jpg", "width": 1280, "height": 720}]}}})PAGE";
static const std::map<std::string, const char*> kPages = {
    {"https://www.xiaohongshu.com/explore/6411cf99000000001300b6d9", kXHS_PAGE},
    {"https://www.xinpianchang.com/a11766551", kXPC_PAGE},
    {"http://x-minus.org/track/4542/test.html", kXMINUS_PAGE},
    {"http://www.xnxx.com/video-55awb78/skyrim_test_video", kXNXX_PAGE},
    {"http://xxxymovies.com/videos/138669/ecstatic-orgasm-sofcore/", kXXXY_PAGE},
    {"https://gameclips.io/iAbdulelah/074a69a9-5faf-46aa-b93b-9909c1720325", kXBOX_PAGE},
    {"http://xvideos.com/video.ucuvbkfda4e/title", kXVIDEOS_PAGE},
    {"https://www.yfanefa.com/record/2717", kYFANEFA_PAGE},
    {"https://news.yahoo.co.jp/articles/a70fe3a064f1cfec937e2252c7fc6c1ba3201c0e", kYJP_PAGE},
    {"https://disk.yandex.ru/i/abc123", kYDISK_PAGE},
    {"https://yandex.ru/video/preview/12345", kYVIDEO_PREVIEW_PAGE},
    {"https://zen.yandex.ru/media/id/606fd806cc13cb3c58c05cf5/vot-eto-focus-60c7c443da18892ebfe85ed7", kZEN_PAGE},
    {"https://dzen.ru/channel1", kZEN_CHANNEL_PAGE},
    {"https://yappy.media/video/47fea6d8586f48d1a0cf96a7342aabd2", kYAPPY_PAGE},
    {"https://areena.yle.fi/1-4371942", kYLE_PAGE},
    {"http://www.youjizz.com/videos/zeichentrick-1-2189178.html", kYOUJIZZ_PAGE},
    {"https://www.youporn.com/watch/505835", kYOUPORN_PAGE},
    {"https://www.youporn.com/category/popular-with-women/popular/", kYOUPORN_LIST_P1},
    {"https://www.youporn.com/collections/videos/33044251/", kYOUPORN_COLLECTION},
    {"https://zaiko.io/event/324868/stream/20571/20571", kZAIKO_STREAM_PAGE},
    {"https://zaiko.io/player/123", kZAIKO_PLAYER_PAGE},
    {"https://zaiko.io/event/324868", kZAIKO_EVENT_PAGE},
    {"https://zaiko.io/account/eticket/TZjMwMzQ2Y2EzMXwyMDIzMDYwNzEyMTMyNXw1MDViOWU2Mw==", kZAIKO_ETICKET_PAGE},
    {"https://www.zapiks.fr/ep2s3-bon-appetit-eh-be-viva.html", kZAPIKS_PAGE},
    {"https://zeenews.india.com/hindi/india/video/test-slug/1402138", kZEENEWS_PAGE},
    {"https://zenporn.com/video/15627016/desi-bhabi-ki-chudai", kZENPORN_PAGE},
    {"https://www.zetland.dk/historie/sO9aq2MY-a81VP3BY-66e69", kZETLAND_PAGE},
    {"https://ffgolf.zoom.us/rec/play/qhEhXbrxq1Zoucx8CMtHzq1Z_2YZRPVCqWK_K-2FkEGRsSLDeOX8Tu4P6jtjZcRry8QhIbvKZdtr4UNo.QcPn2debFskI9whJ", kZOOM_PAGE},
    {"https://us02web.zoom.us/rec/share/hkUk5Zxcga0nkyNGhVCRfzkA2gX_mzgS3LpTxEEWJz9Y_QpIQ4mZFOUx7KZRZDQA.9LGQBdqmDAYgiZ_8", kZOOM_SHARE_PAGE},
    {"https://us02web.zoom.us/rec/play/abc123", kZOOM_PAGE},
};

static bool starts_with(const std::string& s, const std::string& prefix) {
    return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
}

static ExtractContext ctx_for() {
    WebpageFetcher fetch = [](const FetchRequest& req) -> std::optional<FetchResult> {
        std::string url = req.url;
        // Python never sends the fragment; strip it like urllib does.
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
        if (starts_with(url, "https://mod-api.xinpianchang.com/mod/api/v2/media/vid123"))
            return FetchResult{kXPC_API, url};
        if (starts_with(url, "https://cdn.example.com/xpc/index.m3u8"))
            return FetchResult{kM3U8_MASTER, url};
        if (starts_with(url, "https://cdn.example.com/xpc/manifest.mpd"))
            return FetchResult{kMPD, url};
        if (starts_with(url, "https://cdn.example.com/xnxx/index.m3u8"))
            return FetchResult{kM3U8_MASTER, url};
        if (starts_with(url, "https://cdn.example.com/xv/index.m3u8"))
            return FetchResult{kM3U8_MASTER, url};
        if (starts_with(url, "https://m.ximalaya.com/tracks/12345.json"))
            return FetchResult{kXIMALAYA_TRACK, url};
        if (starts_with(url, "https://www.ximalaya.com/revision/album/v1/getTracksList"))
            return FetchResult{url.find("pageNum=1") != std::string::npos ? kXIMALAYA_ALBUM_P1 : kXIMALAYA_ALBUM_P2, url};
        if (starts_with(url, "http://api.yapfiles.ru/load/vMDE1NjcyNDUt0413/"))
            return FetchResult{kYAPFILES_LOAD, url};
        if (starts_with(url, "https://api.yapfiles.ru/playlist/123.json"))
            return FetchResult{kYAPFILES_PLAYLIST, url};
        if (starts_with(url, "https://us.yahoo.com/caas/content/article"))
            return FetchResult{kYAHOO_CAAS, url};
        if (starts_with(url, "https://video-api.yql.yahoo.com/v1/video/sapi/streams/f885cf7f-43d4-3450-9fac-46ac30ece521")) {
            if (url.find("format=webm") != std::string::npos) return FetchResult{kYAHOO_STREAMS_WEBM, url};
            if (url.find("format=mp4") != std::string::npos) return FetchResult{kYAHOO_STREAMS_MP4, url};
            return FetchResult{kYAHOO_STREAMS_META, url};
        }
        if (starts_with(url, "https://feapi-yvpub.yahooapis.jp/v1/content/12345"))
            return FetchResult{kYJP_API, url};
        if (starts_with(url, "https://cloud-api.yandex.net/v1/disk/public/resources/download"))
            return FetchResult{kYDISK_DL, url};
        if (starts_with(url, "https://cdn.example.com/ydisk/index.m3u8"))
            return FetchResult{kM3U8_MASTER, url};
        if (starts_with(url, "https://frontend.vh.yandex.ru/graphql"))
            return FetchResult{kYVIDEO_GRAPHQL, url};
        if (starts_with(url, "https://cdn.example.com/yvideo/index.m3u8"))
            return FetchResult{kM3U8_MASTER, url};
        if (starts_with(url, "https://cdn.example.com/yvideo/manifest.mpd"))
            return FetchResult{kMPD, url};
        if (starts_with(url, "https://cdn.example.com/zen/index.m3u8"))
            return FetchResult{kM3U8_MASTER, url};
        if (starts_with(url, "https://cdn.example.com/zen/manifest.mpd"))
            return FetchResult{kMPD, url};
        if (starts_with(url, "https://cdn.example.com/yjp/index.m3u8"))
            return FetchResult{kM3U8_MASTER, url};
        if (starts_with(url, "https://yappy.media/api/video/list/59a0c8c485e5410b9c43474bf4c6a373"))
            return FetchResult{url.find("page=1") != std::string::npos ? kYAPPY_LIST_P1 : kYAPPY_LIST_P2, url};
        if (starts_with(url, "https://player.api.yle.fi/v1/preview/1-4371942.json"))
            return FetchResult{kYLE_API, url};
        if (starts_with(url, "https://cdn.example.com/yle/index.m3u8"))
            return FetchResult{kM3U8_MASTER, url};
        if (starts_with(url, "https://cdn.example.com/youjizz/index.m3u8"))
            return FetchResult{kM3U8_MASTER, url};
        if (starts_with(url, "https://api.younow.com/php/api/broadcast/info/curId=0/user=its_Kateee_"))
            return FetchResult{kYOUNOW_INFO, url};
        if (starts_with(url, "https://cdn.younow.com/php/api/moment/profile/channelId=14629760")) {
            if (url.find("createdBefore=1490432000") != std::string::npos) return FetchResult{kYOUNOW_MOMENTS_P2, url};
            return FetchResult{kYOUNOW_MOMENTS_P1, url};
        }
        if (starts_with(url, "https://cdn.younow.com/php/api/moment/fetch/id=20712117"))
            return FetchResult{kYOUNOW_MOMENT, url};
        if (starts_with(url, "https://cdn.younow.com/php/api/moment/fetch/id=20712118"))
            return FetchResult{kYOUNOW_MOMENT2, url};
        if (starts_with(url, "https://cdn.example.com/youporn/hls.json"))
            return FetchResult{kYOUPORN_HLS_JSON, url};
        if (starts_with(url, "https://cdn.example.com/youporn/mp4.json"))
            return FetchResult{kYOUPORN_MP4_JSON, url};
        if (starts_with(url, "https://cdn.example.com/youporn/index.m3u8"))
            return FetchResult{kM3U8_MASTER, url};
        if (starts_with(url, "https://cdn.example.com/youporn/720.m3u8"))
            return FetchResult{kM3U8_MEDIA, url};
        if (starts_with(url, "https://www.youporn.com/category/popular-with-women/popular/?page=2"))
            return FetchResult{kYOUPORN_LIST_P2, url};
        if (starts_with(url, "https://www.zetland.dk/historie/"))
            return FetchResult{kZETLAND_PAGE, url};
        if (starts_with(url, "https://www.zhihu.com/api/v4/zvideos/1342930761977176064"))
            return FetchResult{kZHIHU_API, url};
        if (url.find("/nws/recording/1.0/play/info/file1") != std::string::npos)
            return FetchResult{kZOOM_INFO, url};
        if (starts_with(url, "https://us02web.zoom.us/nws/recording/1.0/play/share-info/meet1"))
            return FetchResult{kZOOM_SHARE_INFO, url};
        if (starts_with(url, "https://zoomclips.zoom.us/nws/marvel/2.0/clips/share/6YEG4i_qS0eiT7UH9zPeYw"))
            return FetchResult{kZOOM_CLIPS, url};
        if (starts_with(url, "https://mstn.nv7s.com/api/json/video/86400/9000000/9563000/9563799.json"))
            return FetchResult{kZENPORN_INFO, url};
        if (starts_with(url, "https://mstn.nv7s.com/api/videofile.php"))
            return FetchResult{kZENPORN_FILE, url};
        if (starts_with(url, "https://player.zype.com/embed/5b400b834b32992a310622b9.json"))
            return FetchResult{kZYPE_JSON, url};
        if (starts_with(url, "https://cdn.example.com/zype/index.m3u8"))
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
    return make_context(fetch);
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

static std::string fmt_str_at(const Value& info, size_t i, const char* key) {
    const Value* v = fmt(info, i).find(key);
    return v && v->is_string() ? v->as_string() : "";
}

static double fmt_num_at(const Value& info, size_t i, const char* key) {
    const Value* v = fmt(info, i).find(key);
    return v && v->is_number() ? v->as_number() : -999999;
}

static bool fmt_bool_at(const Value& info, size_t i, const char* key) {
    const Value* v = fmt(info, i).find(key);
    return v && v->is_bool() && v->as_bool();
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

static std::string entry_str(const Value& info, size_t i, const char* key) {
    const Value* v = entry(info, i).find(key);
    return v && v->is_string() ? v->as_string() : "";
}

static double entry_num(const Value& info, size_t i, const char* key) {
    const Value* v = entry(info, i).find(key);
    return v && v->is_number() ? v->as_number() : -999999;
}

static std::string entry_fmt_str(const Value& info, size_t i, size_t j, const char* key) {
    const Value* formats = entry(info, i).find("formats");
    if (!formats || !formats->is_array() || formats->as_array().size() <= j) return "";
    const Value* v = formats->as_array()[j].find(key);
    return v && v->is_string() ? v->as_string() : "";
}

static size_t arr_count(const Value& info, const char* key) {
    const Value* v = info.find(key);
    return v && v->is_array() ? v->as_array().size() : 0;
}

static std::string arr_str(const Value& info, const char* key, size_t i) {
    const Value* v = info.find(key);
    if (!v || !v->is_array() || v->as_array().size() <= i) return "";
    const Value& e = v->as_array()[i];
    return e.is_string() ? e.as_string() : "";
}

static double arr_num(const Value& info, const char* key, size_t i) {
    const Value* v = info.find(key);
    if (!v || !v->is_array() || v->as_array().size() <= i) return -999999;
    const Value& e = v->as_array()[i];
    return e.is_number() ? e.as_number() : -999999;
}

static size_t thumb_count(const Value& info) {
    const Value* v = info.find("thumbnails");
    return v && v->is_array() ? v->as_array().size() : 0;
}

static std::string thumb_url(const Value& info, size_t i) {
    const Value* v = info.find("thumbnails");
    if (!v || !v->is_array() || v->as_array().size() <= i) return "";
    const Value* u = v->as_array()[i].find("url");
    return u && u->is_string() ? u->as_string() : "";
}

static std::string thumb_id(const Value& info, size_t i) {
    const Value* v = info.find("thumbnails");
    if (!v || !v->is_array() || v->as_array().size() <= i) return "";
    const Value* u = v->as_array()[i].find("id");
    return u && u->is_string() ? u->as_string() : "";
}

static const Value* subs_lang(const Value& info, const char* lang) {
    const Value* subs = info.find("subtitles");
    if (!subs) return nullptr;
    return subs->find(lang);
}

static size_t subs_count(const Value& info, const char* lang) {
    const Value* arr = subs_lang(info, lang);
    return arr && arr->is_array() ? arr->as_array().size() : 0;
}

static std::string subs_url(const Value& info, const char* lang, size_t i) {
    const Value* arr = subs_lang(info, lang);
    if (!arr || !arr->is_array() || arr->as_array().size() <= i) return "";
    const Value* u = arr->as_array()[i].find("url");
    return u && u->is_string() ? u->as_string() : "";
}

static std::string subs_str(const Value& info, const char* lang, size_t i, const char* key) {
    const Value* arr = subs_lang(info, lang);
    if (!arr || !arr->is_array() || arr->as_array().size() <= i) return "";
    const Value* u = arr->as_array()[i].find(key);
    return u && u->is_string() ? u->as_string() : "";
}

int main() {
    auto ctx = ctx_for();

    {
        auto info = extract_url("https://www.xiaohongshu.com/explore/6411cf99000000001300b6d9", ctx);
        CHECK_EQ(info_str(info, "description"), "XHS desc #tag1[topic]# #tag2[topic]#");
        CHECK_EQ(info_str(info, "id"), "6411cf99000000001300b6d9");
        CHECK_EQ(arr_count(info, "tags"), 2u);
        CHECK_EQ(arr_str(info, "tags", 0), "tag1");
        CHECK_EQ(arr_str(info, "tags", 1), "tag2");
        CHECK_EQ(info_str(info, "title"), "XHS title");
        CHECK_EQ(info_str(info, "uploader_id"), "5c31698d0000000007018a31");
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/xhs-720.mp4");
        CHECK_EQ(fmt_str(info, 0, "format"), "HD");
        CHECK_EQ(fmt_str(info, 0, "acodec"), "aac");
        CHECK_EQ(fmt_str(info, 0, "vcodec"), "h264");
        CHECK_NEAR(fmt_num(info, 0, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "tbr"), 2128, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "abr"), 128, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "vbr"), 2000, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "fps"), 30, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "filesize"), 12345678, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "duration"), 101.726, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "audio_channels"), 2, 0.001);
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/xhs-720-bak.mp4");
        CHECK_EQ(fmt_str(info, 1, "format"), "HD");
        CHECK_EQ(fmt_str(info, 1, "acodec"), "aac");
        CHECK_EQ(fmt_str(info, 1, "vcodec"), "h264");
        CHECK_NEAR(fmt_num(info, 1, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "tbr"), 2128, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "abr"), 128, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "vbr"), 2000, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "fps"), 30, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "filesize"), 12345678, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "duration"), 101.726, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "audio_channels"), 2, 0.001);
        CHECK_EQ(fmt_str(info, 2, "url"), "https://cdn.example.com/xhs-360.mp4");
        CHECK_EQ(fmt_str(info, 2, "format"), "SD");
        CHECK_EQ(fmt_str(info, 2, "acodec"), "aac");
        CHECK_EQ(fmt_str(info, 2, "vcodec"), "h264");
        CHECK_NEAR(fmt_num(info, 2, "height"), 360, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "width"), 640, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "tbr"), 864, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "abr"), 64, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "vbr"), 800, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "fps"), 30, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "filesize"), 5000000, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "duration"), 101.726, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "audio_channels"), 2, 0.001);
        CHECK_EQ(thumb_count(info), 2u);
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/xhs-thumb.jpg");
        CHECK_EQ(thumb_url(info, 1), "https://cdn.example.com/xhs-thumb-pre.jpg");
    }

    {
        auto info = extract_url("https://www.xinpianchang.com/a11766551", ctx);
        CHECK_EQ(arr_count(info, "categories"), 2u);
        CHECK_EQ(arr_str(info, "categories", 0), "cat1");
        CHECK_EQ(arr_str(info, "categories", 1), "cat2");
        CHECK_EQ(info_str(info, "description"), "XPC desc");
        CHECK_NEAR(info_num(info, "duration"), 151, 0.001);
        CHECK_EQ(info_str(info, "id"), "a11766551");
        CHECK_EQ(arr_count(info, "tags"), 2u);
        CHECK_EQ(arr_str(info, "tags", 0), "k1");
        CHECK_EQ(arr_str(info, "tags", 1), "k2");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/xpc.jpg");
        CHECK_EQ(info_str(info, "title"), "XPC title");
        CHECK_EQ(info_str(info, "uploader"), "XPC user");
        CHECK_EQ(info_str(info, "uploader_id"), "10357277");
        CHECK_EQ(fmt_count(info), 6u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/xpc-720.mp4");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp4");
        CHECK_NEAR(fmt_num(info, 0, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "width"), 1280, 0.001);
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/xpc-360.mp4");
        CHECK_EQ(fmt_str(info, 1, "ext"), "mp4");
        CHECK_NEAR(fmt_num(info, 1, "height"), 360, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "width"), 640, 0.001);
        CHECK_EQ(fmt_str(info, 2, "url"), "https://cdn.example.com/xpc/low.m3u8");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "800");
        CHECK_EQ(fmt_str(info, 2, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 2, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 2, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 2, "vcodec"), "avc1.4d401e");
        CHECK_NEAR(fmt_num(info, 2, "height"), 360, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "width"), 640, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "tbr"), 800.0, 0.001);
        CHECK_EQ(fmt_str(info, 2, "manifest_url"), "https://cdn.example.com/xpc/index.m3u8");
        CHECK_EQ(fmt_str(info, 3, "url"), "https://cdn.example.com/xpc/high.m3u8");
        CHECK_EQ(fmt_str(info, 3, "format_id"), "2500");
        CHECK_EQ(fmt_str(info, 3, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 3, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 3, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 3, "vcodec"), "avc1.64001f");
        CHECK_NEAR(fmt_num(info, 3, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 3, "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(info, 3, "tbr"), 2500.0, 0.001);
        CHECK_EQ(fmt_str(info, 3, "manifest_url"), "https://cdn.example.com/xpc/index.m3u8");
        CHECK_EQ(fmt_str(info, 4, "url"), "https://cdn.example.com/xpc/manifest.mpd");
        CHECK_EQ(fmt_str(info, 4, "format_id"), "v720");
        CHECK_EQ(fmt_str(info, 4, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 4, "protocol"), "http_dash_segments");
        CHECK_EQ(fmt_str(info, 4, "format_note"), "DASH video");
        CHECK_EQ(fmt_str(info, 4, "acodec"), "none");
        CHECK_EQ(fmt_str(info, 4, "vcodec"), "avc1.64001f");
        CHECK_NEAR(fmt_num(info, 4, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 4, "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(info, 4, "tbr"), 2500.0, 0.001);
        CHECK_NEAR(fmt_num(info, 4, "fps"), 30, 0.001);
        CHECK_EQ(fmt_str(info, 4, "manifest_url"), "https://cdn.example.com/xpc/manifest.mpd");
        CHECK_EQ(fmt_str(info, 5, "url"), "https://cdn.example.com/xpc/manifest.mpd");
        CHECK_EQ(fmt_str(info, 5, "format_id"), "v360");
        CHECK_EQ(fmt_str(info, 5, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 5, "protocol"), "http_dash_segments");
        CHECK_EQ(fmt_str(info, 5, "format_note"), "DASH video");
        CHECK_EQ(fmt_str(info, 5, "acodec"), "none");
        CHECK_EQ(fmt_str(info, 5, "vcodec"), "avc1.4d401e");
        CHECK_NEAR(fmt_num(info, 5, "height"), 360, 0.001);
        CHECK_NEAR(fmt_num(info, 5, "width"), 640, 0.001);
        CHECK_NEAR(fmt_num(info, 5, "tbr"), 800.0, 0.001);
        CHECK_EQ(fmt_str(info, 5, "manifest_url"), "https://cdn.example.com/xpc/manifest.mpd");
    }

    {
        auto info = extract_url("http://x-minus.org/track/4542/test.html", ctx);
        // url embeds a time-based token; only the prefix is stable.
        CHECK(info_str(info, "url").rfind("http://x-minus.me/dl/minus?id=4542&tkn2=", 0) == 0);
        CHECK_EQ(info_str(info, "description"), "line1 line2");
        CHECK_NEAR(info_num(info, "duration"), 156, 0.001);
        CHECK_EQ(info_str(info, "ext"), "mp3");
        CHECK_NEAR(info_num(info, "filesize_approx"), 5900000.0, 0.001);
        CHECK_EQ(info_str(info, "id"), "4542");
        CHECK_NEAR(info_num(info, "tbr"), 320.0, 0.001);
        CHECK_EQ(info_str(info, "title"), "Test Artist-Test Song");
        CHECK_NEAR(info_num(info, "view_count"), 1234, 0.001);
        CHECK_EQ(fmt_count(info), 0u);
    }

    {
        auto info = extract_url("http://www.xnxx.com/video-55awb78/skyrim_test_video", ctx);
        CHECK_NEAR(info_num(info, "age_limit"), 18, 0.001);
        CHECK_NEAR(info_num(info, "duration"), 469, 0.001);
        CHECK_EQ(info_str(info, "id"), "55awb78");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/xnxx.jpg");
        CHECK_EQ(info_str(info, "title"), "XNXX title");
        CHECK_NEAR(info_num(info, "view_count"), 1234, 0.001);
        CHECK_EQ(fmt_count(info), 4u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/xnxx-low.mp4");
        CHECK_EQ(fmt_str(info, 0, "format_id"), "low");
        CHECK_NEAR(fmt_num(info, 0, "quality"), -1, 0.001);
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/xnxx-high.mp4");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "high");
        CHECK_NEAR(fmt_num(info, 1, "quality"), 0, 0.001);
        CHECK_EQ(fmt_str(info, 2, "url"), "https://cdn.example.com/xnxx/low.m3u8");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 2, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 2, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 2, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 2, "vcodec"), "avc1.4d401e");
        CHECK_NEAR(fmt_num(info, 2, "height"), 360, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "width"), 640, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "tbr"), 800.0, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "quality"), 1, 0.001);
        CHECK_EQ(fmt_str(info, 2, "manifest_url"), "https://cdn.example.com/xnxx/index.m3u8");
        CHECK_EQ(fmt_str(info, 3, "url"), "https://cdn.example.com/xnxx/high.m3u8");
        CHECK_EQ(fmt_str(info, 3, "format_id"), "hls-2500");
        CHECK_EQ(fmt_str(info, 3, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 3, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 3, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 3, "vcodec"), "avc1.64001f");
        CHECK_NEAR(fmt_num(info, 3, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 3, "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(info, 3, "tbr"), 2500.0, 0.001);
        CHECK_NEAR(fmt_num(info, 3, "quality"), 1, 0.001);
        CHECK_EQ(fmt_str(info, 3, "manifest_url"), "https://cdn.example.com/xnxx/index.m3u8");
    }

    {
        auto info = extract_url("http://xxxymovies.com/videos/138669/ecstatic-orgasm-sofcore/", ctx);
        CHECK_EQ(arr_count(info, "categories"), 3u);
        CHECK_EQ(arr_str(info, "categories", 0), "cat1");
        CHECK_EQ(arr_str(info, "categories", 1), "cat2");
        CHECK_EQ(arr_str(info, "categories", 2), "cat3");
        CHECK_NEAR(info_num(info, "dislike_count"), 4, 0.001);
        CHECK_EQ(info_str(info, "display_id"), "ecstatic-orgasm-sofcore");
        CHECK_NEAR(info_num(info, "duration"), 931, 0.001);
        CHECK_EQ(info_str(info, "id"), "138669");
        CHECK_NEAR(info_num(info, "like_count"), 123, 0.001);
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/xxxy.jpg");
        CHECK_EQ(info_str(info, "title"), "XXXY title");
        CHECK_EQ(info_str(info, "url"), "https://cdn.example.com/xxxy.mp4");
        CHECK_NEAR(info_num(info, "view_count"), 5678, 0.001);
        CHECK_EQ(fmt_count(info), 0u);
    }

    {
        auto info = extract_url("https://gameclips.io/iAbdulelah/074a69a9-5faf-46aa-b93b-9909c1720325", ctx);
        CHECK_NEAR(info_num(info, "duration"), 56, 0.001);
        CHECK_NEAR(info_num(info, "filesize_approx"), 26800000, 0.001);
        CHECK_EQ(info_str(info, "id"), "074a69a9-5faf-46aa-b93b-9909c1720325");
        CHECK_EQ(info_str(info, "title"), "Xbox title");
        CHECK_EQ(info_str(info, "upload_date"), "20140807");
        CHECK_NEAR(info_num(info, "view_count"), 987, 0.001);
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/xbox.mp4");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp4");
    }

    {
        auto info = extract_url("http://xvideos.com/video.ucuvbkfda4e/title", ctx);
        CHECK_NEAR(info_num(info, "age_limit"), 18, 0.001);
        CHECK_NEAR(info_num(info, "duration"), 1238, 0.001);
        CHECK_EQ(info_str(info, "id"), "ucuvbkfda4e");
        CHECK_EQ(info_str(info, "title"), "XVideos title");
        CHECK_EQ(fmt_count(info), 5u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/xv-flv.mp4");
        CHECK_EQ(fmt_str(info, 0, "format_id"), "flv");
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/xv-low.mp4");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "mp4-low");
        CHECK_NEAR(fmt_num(info, 1, "quality"), -2, 0.001);
        CHECK_EQ(fmt_str(info, 2, "url"), "https://cdn.example.com/xv-high.mp4");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "mp4-high");
        CHECK_EQ(fmt_str(info, 3, "url"), "https://cdn.example.com/xv/low.m3u8");
        CHECK_EQ(fmt_str(info, 3, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 3, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 3, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 3, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 3, "vcodec"), "avc1.4d401e");
        CHECK_NEAR(fmt_num(info, 3, "height"), 360, 0.001);
        CHECK_NEAR(fmt_num(info, 3, "width"), 640, 0.001);
        CHECK_NEAR(fmt_num(info, 3, "tbr"), 800.0, 0.001);
        CHECK_EQ(fmt_str(info, 3, "manifest_url"), "https://cdn.example.com/xv/index.m3u8");
        CHECK_EQ(fmt_str(info, 4, "url"), "https://cdn.example.com/xv/high.m3u8");
        CHECK_EQ(fmt_str(info, 4, "format_id"), "hls-2500");
        CHECK_EQ(fmt_str(info, 4, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 4, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 4, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 4, "vcodec"), "avc1.64001f");
        CHECK_NEAR(fmt_num(info, 4, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 4, "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(info, 4, "tbr"), 2500.0, 0.001);
        CHECK_EQ(fmt_str(info, 4, "manifest_url"), "https://cdn.example.com/xv/index.m3u8");
        CHECK_EQ(thumb_count(info), 2u);
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/xv-thumb.jpg");
        CHECK_EQ(thumb_url(info, 1), "https://cdn.example.com/xv-thumb169.jpg");
    }

    {
        auto info = extract_url("https://www.xvideos.com/lili_love#quickies/a/ipdtikh1a4c", ctx);
        CHECK_EQ(info_str(info, "id"), "ipdtikh1a4c");
        CHECK_EQ(info_str(info, "ie_key"), "XVideos");
        CHECK_EQ(info_str(info, "url"), "https://www.xvideos.com/video.ipdtikh1a4c/_");
        CHECK_EQ(fmt_count(info), 0u);
    }

    {
        auto info = extract_url("https://www.ximalaya.com/sound/12345", ctx);
        CHECK_EQ(arr_count(info, "categories"), 1u);
        CHECK_EQ(arr_str(info, "categories", 0), "cat1");
        CHECK_EQ(info_str(info, "description"), "line1\nline2");
        CHECK_NEAR(info_num(info, "duration"), 93, 0.001);
        CHECK_EQ(info_str(info, "id"), "12345");
        CHECK_NEAR(info_num(info, "like_count"), 55, 0.001);
        CHECK_EQ(info_str(info, "title"), "Ximalaya title");
        CHECK_EQ(info_str(info, "uploader"), "Ximalaya user");
        CHECK_EQ(info_str(info, "uploader_id"), "61425525");
        CHECK_EQ(info_str(info, "uploader_url"), "https://www.ximalaya.com/zhubo/61425525/");
        CHECK_NEAR(info_num(info, "view_count"), 1000, 0.001);
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/xm-24k.mp3");
        CHECK_EQ(fmt_str(info, 0, "format_id"), "24k");
        CHECK_EQ(fmt_str(info, 0, "vcodec"), "none");
        CHECK_NEAR(fmt_num(info, 0, "abr"), 24, 0.001);
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/xm-64k.mp3");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "64k");
        CHECK_EQ(fmt_str(info, 1, "vcodec"), "none");
        CHECK_NEAR(fmt_num(info, 1, "abr"), 64, 0.001);
        CHECK_EQ(thumb_count(info), 2u);
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/xm.jpg");
        CHECK_EQ(thumb_id(info, 0), "cover_url");
        CHECK_EQ(thumb_url(info, 1), "https://cdn.example.com/xm142.jpg");
        CHECK_EQ(thumb_id(info, 1), "cover_url_142");
    }

    {
        auto info = extract_url("https://www.ximalaya.com/album/5534601", ctx);
        CHECK_EQ(info_str(info, "id"), "5534601");
        CHECK_EQ(info_str(info, "title"), "Album title");
        CHECK_EQ(fmt_count(info), 0u);
        CHECK_EQ(entry_count(info), 2u);
    }

    {
        auto info = extract_url("https://www.yapfiles.ru/get_player/?v=vMDE1NjcyNDUt0413", ctx);
        CHECK_NEAR(info_num(info, "duration"), 72, 0.001);
        CHECK_EQ(info_str(info, "id"), "vMDE1NjcyNDUt0413");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/yap.jpg");
        CHECK_EQ(info_str(info, "title"), "YapFiles title");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/yap-sd.mp4");
        CHECK_EQ(fmt_str(info, 0, "format_id"), "sd");
        CHECK_NEAR(fmt_num(info, 0, "quality"), 0, 0.001);
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/yap-hd.mp4");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "hd");
        CHECK_NEAR(fmt_num(info, 1, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "quality"), 1, 0.001);
    }

    {
        auto info = extract_url("https://www.yfanefa.com/record/2717", ctx);
        CHECK_NEAR(info_num(info, "duration"), 5239, 0.001);
        CHECK_EQ(info_str(info, "id"), "record-2717");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/yfanefa.jpg");
        CHECK_EQ(info_str(info, "title"), "Yfanefa OG title");
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/yfanefa.mp4?sig=abc");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp4");
    }

    {
        auto info = extract_url("https://news.yahoo.com/video/china-moses-crazy-blues-104538833.html", ctx);
        CHECK_EQ(info_str(info, "description"), "Yahoo desc");
        CHECK_EQ(info_str(info, "display_id"), "china-moses-crazy-blues-104538833");
        CHECK_NEAR(info_num(info, "duration"), 128, 0.001);
        CHECK_EQ(info_str(info, "id"), "f885cf7f-43d4-3450-9fac-46ac30ece521");
        CHECK(!info_bool(info, "is_live"));
        CHECK_EQ(info_str(info, "series"), "Yahoo show");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/yahoo.jpg");
        CHECK_NEAR(info_num(info, "timestamp"), 1385719200, 0.001);
        CHECK_EQ(info_str(info, "title"), "Yahoo title");
        CHECK_NEAR(info_num(info, "view_count"), 1234, 0.001);
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/yahoo-720.webm");
        CHECK_EQ(fmt_str(info, 0, "format_id"), "webm-1200");
        CHECK_NEAR(fmt_num(info, 0, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "tbr"), 1200, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "fps"), 30, 0.001);
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/yahoo-720.mp4");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "mp4-1500");
        CHECK_NEAR(fmt_num(info, 1, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "tbr"), 1500, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "fps"), 30, 0.001);
        CHECK_EQ(fmt_str(info, 2, "url"), "https://cdn.example.com/yahoo-360.mp4");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "mp4-800");
        CHECK_NEAR(fmt_num(info, 2, "height"), 360, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "width"), 640, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "tbr"), 800, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "fps"), 30, 0.001);
        CHECK_EQ(subs_count(info, "en-US"), 1u);
        CHECK_EQ(subs_url(info, "en-US", 0), "https://cdn.example.com/yahoo-en.vtt");
        CHECK_EQ(subs_str(info, "en-US", 0, "ext"), "vtt");
    }

    {
        auto info = extract_url("https://news.yahoo.co.jp/articles/a70fe3a064f1cfec937e2252c7fc6c1ba3201c0e", ctx);
        CHECK_EQ(info_str(info, "description"), "YJP page desc");
        CHECK_EQ(info_str(info, "id"), "a70fe3a064f1cfec937e2252c7fc6c1ba3201c0e");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/yjp-ogp.jpg");
        CHECK_EQ(info_str(info, "title"), "YJP headline");
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/yjp/low.m3u8");
        CHECK_EQ(fmt_str(info, 0, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 0, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 0, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 0, "vcodec"), "avc1.4d401e");
        CHECK_NEAR(fmt_num(info, 0, "height"), 360, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "width"), 640, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "tbr"), 800.0, 0.001);
        CHECK_EQ(fmt_str(info, 0, "manifest_url"), "https://cdn.example.com/yjp/index.m3u8");
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/yjp/high.m3u8");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "hls-2500");
        CHECK_EQ(fmt_str(info, 1, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 1, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 1, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 1, "vcodec"), "avc1.64001f");
        CHECK_NEAR(fmt_num(info, 1, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "tbr"), 2500.0, 0.001);
        CHECK_EQ(fmt_str(info, 1, "manifest_url"), "https://cdn.example.com/yjp/index.m3u8");
        CHECK_EQ(fmt_str(info, 2, "url"), "https://cdn.example.com/yjp-720.mp4");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "http-1500");
        CHECK_NEAR(fmt_num(info, 2, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "tbr"), 1500, 0.001);
    }

    {
        auto info = extract_url("https://disk.yandex.ru/i/abc123", ctx);
        CHECK_NEAR(info_num(info, "duration"), 123.456, 0.001);
        CHECK_EQ(info_str(info, "id"), "abc123");
        CHECK_EQ(info_str(info, "title"), "ydisk-video.mp4");
        CHECK_EQ(info_str(info, "uploader"), "YDisk user");
        CHECK_EQ(info_str(info, "uploader_id"), "uid1");
        CHECK_EQ(fmt_count(info), 4u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/ydisk-source.mp4");
        CHECK_EQ(fmt_str(info, 0, "format_id"), "source");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp4");
        CHECK_NEAR(fmt_num(info, 0, "filesize"), 12345678, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "quality"), 1, 0.001);
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/ydisk/low.m3u8");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 1, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 1, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 1, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 1, "vcodec"), "avc1.4d401e");
        CHECK_NEAR(fmt_num(info, 1, "height"), 360, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "width"), 640, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "tbr"), 800.0, 0.001);
        CHECK_EQ(fmt_str(info, 1, "manifest_url"), "https://cdn.example.com/ydisk/index.m3u8");
        CHECK_EQ(fmt_str(info, 2, "url"), "https://cdn.example.com/ydisk/high.m3u8");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "hls-2500");
        CHECK_EQ(fmt_str(info, 2, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 2, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 2, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 2, "vcodec"), "avc1.64001f");
        CHECK_NEAR(fmt_num(info, 2, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "tbr"), 2500.0, 0.001);
        CHECK_EQ(fmt_str(info, 2, "manifest_url"), "https://cdn.example.com/ydisk/index.m3u8");
        CHECK_EQ(fmt_str(info, 3, "url"), "https://cdn.example.com/ydisk-720.mp4");
        CHECK_EQ(fmt_str(info, 3, "format_id"), "hls-720p");
        CHECK_EQ(fmt_str(info, 3, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 3, "protocol"), "m3u8_native");
        CHECK_NEAR(fmt_num(info, 3, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 3, "width"), 1280, 0.001);
    }

    {
        auto info = extract_url("https://yandex.ru/portal/video?stream_id=4dbb36ec4e0526d58f9f2dc8f0ecf374", ctx);
        CHECK_NEAR(info_num(info, "age_limit"), 12, 0.001);
        CHECK_EQ(info_str(info, "description"), "YVideo desc");
        CHECK_NEAR(info_num(info, "dislike_count"), 5, 0.001);
        CHECK_NEAR(info_num(info, "duration"), 300, 0.001);
        CHECK_EQ(info_str(info, "id"), "4dbb36ec4e0526d58f9f2dc8f0ecf374");
        CHECK_NEAR(info_num(info, "like_count"), 100, 0.001);
        CHECK_NEAR(info_num(info, "release_year"), 2023, 0.001);
        CHECK_EQ(info_str(info, "season_id"), "s2");
        CHECK_NEAR(info_num(info, "season_number"), 2, 0.001);
        CHECK_EQ(info_str(info, "series"), "YVideo show");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/yvideo.jpg");
        CHECK_NEAR(info_num(info, "timestamp"), 1700000000, 0.001);
        CHECK_EQ(info_str(info, "title"), "YandexVideo title");
        CHECK_NEAR(info_num(info, "view_count"), 9999, 0.001);
        CHECK_EQ(fmt_count(info), 5u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/yvideo/low.m3u8");
        CHECK_EQ(fmt_str(info, 0, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 0, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 0, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 0, "vcodec"), "avc1.4d401e");
        CHECK_NEAR(fmt_num(info, 0, "height"), 360, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "width"), 640, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "tbr"), 800.0, 0.001);
        CHECK_EQ(fmt_str(info, 0, "manifest_url"), "https://cdn.example.com/yvideo/index.m3u8");
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/yvideo/high.m3u8");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "hls-2500");
        CHECK_EQ(fmt_str(info, 1, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 1, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 1, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 1, "vcodec"), "avc1.64001f");
        CHECK_NEAR(fmt_num(info, 1, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "tbr"), 2500.0, 0.001);
        CHECK_EQ(fmt_str(info, 1, "manifest_url"), "https://cdn.example.com/yvideo/index.m3u8");
        CHECK_EQ(fmt_str(info, 2, "url"), "https://cdn.example.com/yvideo/manifest.mpd");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "dash-v720");
        CHECK_EQ(fmt_str(info, 2, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 2, "protocol"), "http_dash_segments");
        CHECK_EQ(fmt_str(info, 2, "format_note"), "DASH video");
        CHECK_EQ(fmt_str(info, 2, "acodec"), "none");
        CHECK_EQ(fmt_str(info, 2, "vcodec"), "avc1.64001f");
        CHECK_NEAR(fmt_num(info, 2, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "tbr"), 2500.0, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "fps"), 30, 0.001);
        CHECK_EQ(fmt_str(info, 2, "manifest_url"), "https://cdn.example.com/yvideo/manifest.mpd");
        CHECK_EQ(fmt_str(info, 3, "url"), "https://cdn.example.com/yvideo/manifest.mpd");
        CHECK_EQ(fmt_str(info, 3, "format_id"), "dash-v360");
        CHECK_EQ(fmt_str(info, 3, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 3, "protocol"), "http_dash_segments");
        CHECK_EQ(fmt_str(info, 3, "format_note"), "DASH video");
        CHECK_EQ(fmt_str(info, 3, "acodec"), "none");
        CHECK_EQ(fmt_str(info, 3, "vcodec"), "avc1.4d401e");
        CHECK_NEAR(fmt_num(info, 3, "height"), 360, 0.001);
        CHECK_NEAR(fmt_num(info, 3, "width"), 640, 0.001);
        CHECK_NEAR(fmt_num(info, 3, "tbr"), 800.0, 0.001);
        CHECK_EQ(fmt_str(info, 3, "manifest_url"), "https://cdn.example.com/yvideo/manifest.mpd");
        CHECK_EQ(fmt_str(info, 4, "url"), "https://cdn.example.com/yvideo.mp4");
    }

    {
        auto info = extract_url("https://yandex.ru/video/preview/12345", ctx);
        CHECK_EQ(info_str(info, "url"), "https://cdn.example.com/yvpreview.mp4");
        CHECK_EQ(fmt_count(info), 0u);
    }

    {
        auto info = extract_url("https://zen.yandex.ru/media/id/606fd806cc13cb3c58c05cf5/vot-eto-focus-60c7c443da18892ebfe85ed7", ctx);
        CHECK_EQ(info_str(info, "description"), "Zen desc");
        CHECK_NEAR(info_num(info, "duration"), 250, 0.001);
        CHECK_EQ(info_str(info, "id"), "60c7c443da18892ebfe85ed7");
        CHECK_EQ(arr_count(info, "tags"), 2u);
        CHECK_EQ(arr_str(info, "tags", 0), "t1");
        CHECK_EQ(arr_str(info, "tags", 1), "t2");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/zen.jpg");
        CHECK_NEAR(info_num(info, "timestamp"), 1700000000, 0.001);
        CHECK_EQ(info_str(info, "title"), "Zen title");
        CHECK_EQ(info_str(info, "uploader"), "Zen channel");
        CHECK_NEAR(info_num(info, "view_count"), 5000, 0.001);
        CHECK_EQ(fmt_count(info), 5u);
        { size_t fi = fmt_idx_by_url(info, "https://cdn.example.com/zen-720.mp4?ct=0&type=720p"); CHECK(fi != static_cast<size_t>(-1));
          CHECK_EQ(fmt_str_at(info, fi, "format_id"), "720p");
          CHECK_EQ(fmt_str_at(info, fi, "ext"), "mp4");
          CHECK_NEAR(fmt_num_at(info, fi, "quality"), -1, 0.001);
        }
        { size_t fi = fmt_idx_by_url(info, "https://cdn.example.com/zen/low.m3u8"); CHECK(fi != static_cast<size_t>(-1));
          CHECK_EQ(fmt_str_at(info, fi, "format_id"), "hls-800");
          CHECK_EQ(fmt_str_at(info, fi, "ext"), "mp4");
          CHECK_EQ(fmt_str_at(info, fi, "protocol"), "m3u8_native");
          CHECK_EQ(fmt_str_at(info, fi, "acodec"), "mp4a.40.2");
          CHECK_EQ(fmt_str_at(info, fi, "vcodec"), "avc1.4d401e");
          CHECK_NEAR(fmt_num_at(info, fi, "height"), 360, 0.001);
          CHECK_NEAR(fmt_num_at(info, fi, "width"), 640, 0.001);
          CHECK_NEAR(fmt_num_at(info, fi, "tbr"), 800.0, 0.001);
          CHECK_EQ(fmt_str_at(info, fi, "manifest_url"), "https://cdn.example.com/zen/index.m3u8?ct=8");
        }
        { size_t fi = fmt_idx_by_url(info, "https://cdn.example.com/zen/high.m3u8"); CHECK(fi != static_cast<size_t>(-1));
          CHECK_EQ(fmt_str_at(info, fi, "format_id"), "hls-2500");
          CHECK_EQ(fmt_str_at(info, fi, "ext"), "mp4");
          CHECK_EQ(fmt_str_at(info, fi, "protocol"), "m3u8_native");
          CHECK_EQ(fmt_str_at(info, fi, "acodec"), "mp4a.40.2");
          CHECK_EQ(fmt_str_at(info, fi, "vcodec"), "avc1.64001f");
          CHECK_NEAR(fmt_num_at(info, fi, "height"), 720, 0.001);
          CHECK_NEAR(fmt_num_at(info, fi, "width"), 1280, 0.001);
          CHECK_NEAR(fmt_num_at(info, fi, "tbr"), 2500.0, 0.001);
          CHECK_EQ(fmt_str_at(info, fi, "manifest_url"), "https://cdn.example.com/zen/index.m3u8?ct=8");
        }
        { size_t fi = fmt_idx_by_url(info, "https://cdn.example.com/zen/manifest.mpd?ct=6"); CHECK(fi != static_cast<size_t>(-1));
          CHECK_EQ(fmt_str_at(info, fi, "format_id"), "dash-v720");
          CHECK_EQ(fmt_str_at(info, fi, "ext"), "mp4");
          CHECK_EQ(fmt_str_at(info, fi, "protocol"), "http_dash_segments");
          CHECK_EQ(fmt_str_at(info, fi, "format_note"), "DASH video");
          CHECK_EQ(fmt_str_at(info, fi, "acodec"), "none");
          CHECK_EQ(fmt_str_at(info, fi, "vcodec"), "avc1.64001f");
          CHECK_NEAR(fmt_num_at(info, fi, "height"), 720, 0.001);
          CHECK_NEAR(fmt_num_at(info, fi, "width"), 1280, 0.001);
          CHECK_NEAR(fmt_num_at(info, fi, "tbr"), 2500.0, 0.001);
          CHECK_NEAR(fmt_num_at(info, fi, "fps"), 30, 0.001);
          CHECK_EQ(fmt_str_at(info, fi, "manifest_url"), "https://cdn.example.com/zen/manifest.mpd?ct=6");
        }
        { size_t fi = fmt_idx_by_id(info, "dash-v360"); CHECK(fi != static_cast<size_t>(-1));
          CHECK_EQ(fmt_str_at(info, fi, "format_id"), "dash-v360");
          CHECK_EQ(fmt_str_at(info, fi, "ext"), "mp4");
          CHECK_EQ(fmt_str_at(info, fi, "protocol"), "http_dash_segments");
          CHECK_EQ(fmt_str_at(info, fi, "format_note"), "DASH video");
          CHECK_EQ(fmt_str_at(info, fi, "acodec"), "none");
          CHECK_EQ(fmt_str_at(info, fi, "vcodec"), "avc1.4d401e");
          CHECK_NEAR(fmt_num_at(info, fi, "height"), 360, 0.001);
          CHECK_NEAR(fmt_num_at(info, fi, "width"), 640, 0.001);
          CHECK_NEAR(fmt_num_at(info, fi, "tbr"), 800.0, 0.001);
          CHECK_EQ(fmt_str_at(info, fi, "manifest_url"), "https://cdn.example.com/zen/manifest.mpd?ct=6");
        }
    }

    {
        auto info = extract_url("https://dzen.ru/channel1", ctx);
        CHECK_EQ(info_str(info, "description"), "Zen channel desc");
        CHECK_EQ(info_str(info, "id"), "channel1");
        CHECK_EQ(info_str(info, "title"), "Zen channel title");
        CHECK_EQ(fmt_count(info), 0u);
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "url"), "https://dzen.ru/media/id/606fd806cc13cb3c58c05cf5/vid1-60c7c443da18892ebfe85ed7");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "ZenYandex");
        CHECK_EQ(entry_str(info, 0, "id"), "60c7c443da18892ebfe85ed7");
        CHECK_EQ(entry_str(info, 0, "title"), "Zen video 1");
        CHECK_EQ(entry_str(info, 1, "url"), "https://dzen.ru/media/id/606fd806cc13cb3c58c05cf5/vid2-60c7c443da18892ebfe85ed8");
        CHECK_EQ(entry_str(info, 1, "ie_key"), "ZenYandex");
        CHECK_EQ(entry_str(info, 1, "id"), "60c7c443da18892ebfe85ed8");
        CHECK_EQ(entry_str(info, 1, "title"), "Zen video 2");
    }

    {
        auto info = extract_url("https://yappy.media/video/47fea6d8586f48d1a0cf96a7342aabd2", ctx);
        CHECK_EQ(arr_count(info, "categories"), 2u);
        CHECK_EQ(arr_str(info, "categories", 0), "cat1");
        CHECK_EQ(arr_str(info, "categories", 1), "cat2");
        CHECK_EQ(info_str(info, "description"), "Yappy desc");
        CHECK_EQ(info_str(info, "id"), "47fea6d8586f48d1a0cf96a7342aabd2");
        CHECK_NEAR(info_num(info, "like_count"), 56, 0.001);
        CHECK_NEAR(info_num(info, "repost_count"), 7, 0.001);
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/yappy-thumb.jpg");
        CHECK_NEAR(info_num(info, "timestamp"), 1661853600, 0.001);
        CHECK_EQ(info_str(info, "title"), "Yappy LD desc");
        CHECK_EQ(info_str(info, "uploader"), "Yappy");
        CHECK_EQ(info_str(info, "uploader_id"), "59a0c8c485e5410b9c43474bf4c6a373");
        CHECK_NEAR(info_num(info, "view_count"), 1234, 0.001);
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/yappy.mp4");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/yappy.mp3");
        CHECK_EQ(fmt_str(info, 1, "ext"), "mp3");
        CHECK_EQ(fmt_str(info, 1, "acodec"), "mp3");
        CHECK_EQ(fmt_str(info, 1, "vcodec"), "none");
    }

    {
        auto info = extract_url("https://yappy.media/profile/59a0c8c485e5410b9c43474bf4c6a373", ctx);
        CHECK_EQ(info_str(info, "id"), "59a0c8c485e5410b9c43474bf4c6a373");
        CHECK_EQ(fmt_count(info), 0u);
        CHECK_EQ(entry_count(info), 2u);
    }

    {
        auto info = extract_url("https://areena.yle.fi/1-4371942", ctx);
        CHECK_NEAR(info_num(info, "age_limit"), 7, 0.001);
        CHECK_EQ(info_str(info, "description"), "Yle desc fin");
        CHECK_NEAR(info_num(info, "duration"), 1435, 0.001);
        CHECK_NEAR(info_num(info, "episode_number"), 2, 0.001);
        CHECK_EQ(info_str(info, "id"), "1-4371942");
        CHECK_NEAR(info_num(info, "release_timestamp"), 1546682400, 0.001);
        CHECK_NEAR(info_num(info, "season_number"), 1, 0.001);
        CHECK_EQ(info_str(info, "series"), "Modernit miehet");
        CHECK_EQ(info_str(info, "title"), "Pouchit");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/yle/low.m3u8");
        CHECK_EQ(fmt_str(info, 0, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 0, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 0, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 0, "vcodec"), "avc1.4d401e");
        CHECK_NEAR(fmt_num(info, 0, "height"), 360, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "width"), 640, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "tbr"), 800.0, 0.001);
        CHECK_EQ(fmt_str(info, 0, "manifest_url"), "https://cdn.example.com/yle/index.m3u8");
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/yle/high.m3u8");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "hls-2500");
        CHECK_EQ(fmt_str(info, 1, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 1, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 1, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 1, "vcodec"), "avc1.64001f");
        CHECK_NEAR(fmt_num(info, 1, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "tbr"), 2500.0, 0.001);
        CHECK_EQ(fmt_str(info, 1, "manifest_url"), "https://cdn.example.com/yle/index.m3u8");
        CHECK_EQ(thumb_count(info), 1u);
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/yle.jpg");
        CHECK_EQ(subs_count(info, "fi"), 1u);
        CHECK_EQ(subs_url(info, "fi", 0), "https://cdn.example.com/yle-fi.srt");
        CHECK_EQ(subs_str(info, "fi", 0, "ext"), "srt");
        CHECK_EQ(subs_str(info, "fi", 0, "name"), "subtitles");
        CHECK_EQ(subs_count(info, "sv"), 1u);
        CHECK_EQ(subs_url(info, "sv", 0), "https://cdn.example.com/yle-sv.srt");
        CHECK_EQ(subs_str(info, "sv", 0, "ext"), "srt");
        CHECK_EQ(subs_str(info, "sv", 0, "name"), "subtitles");
    }

    {
        auto info = extract_url("http://www.youjizz.com/videos/zeichentrick-1-2189178.html", ctx);
        CHECK_NEAR(info_num(info, "duration"), 2874, 0.001);
        CHECK_EQ(info_str(info, "id"), "2189178");
        CHECK_EQ(info_str(info, "title"), "YouJizz title - YouJizz");
        CHECK_EQ(info_str(info, "uploader"), "YouJizz user");
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/youjizz-720.mp4");
        CHECK_EQ(fmt_str(info, 0, "format_id"), "720p");
        CHECK_NEAR(fmt_num(info, 0, "height"), 720, 0.001);
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/youjizz/low.m3u8");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 1, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 1, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 1, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 1, "vcodec"), "avc1.4d401e");
        CHECK_NEAR(fmt_num(info, 1, "height"), 360, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "width"), 640, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "tbr"), 800.0, 0.001);
        CHECK_EQ(fmt_str(info, 1, "manifest_url"), "https://cdn.example.com/youjizz/index.m3u8");
        CHECK_EQ(fmt_str(info, 2, "url"), "https://cdn.example.com/youjizz/high.m3u8");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "hls-2500");
        CHECK_EQ(fmt_str(info, 2, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 2, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 2, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 2, "vcodec"), "avc1.64001f");
        CHECK_NEAR(fmt_num(info, 2, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "tbr"), 2500.0, 0.001);
        CHECK_EQ(fmt_str(info, 2, "manifest_url"), "https://cdn.example.com/youjizz/index.m3u8");
    }

    {
        auto info = extract_url("https://www.younow.com/its_Kateee_", ctx);
        CHECK_EQ(arr_count(info, "categories"), 2u);
        CHECK_EQ(arr_str(info, "categories", 0), "tag1");
        CHECK_EQ(arr_str(info, "categories", 1), "tag2");
        CHECK_EQ(info_str(info, "creator"), "its_Kateee_");
        CHECK_EQ(info_str(info, "id"), "its_Kateee_");
        CHECK(info_bool(info, "is_live"));
        CHECK_NEAR(info_num(info, "like_count"), 50, 0.001);
        CHECK_EQ(arr_count(info, "tags"), 2u);
        CHECK_EQ(arr_str(info, "tags", 0), "tag1");
        CHECK_EQ(arr_str(info, "tags", 1), "tag2");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/younow.jpg");
        CHECK_EQ(info_str(info, "title"), "its_Kateee_");
        CHECK_EQ(info_str(info, "uploader"), "its_Kateee_");
        CHECK_NEAR(info_num(info, "uploader_id"), 14629760, 0.001);
        CHECK_EQ(info_str(info, "uploader_url"), "https://www.younow.com/its_Kateee_");
        CHECK_NEAR(info_num(info, "view_count"), 100, 0.001);
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.younow.com/php/api/broadcast/videoPath/hls=1/broadcastId=123456/channelId=14629760");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 0, "protocol"), "m3u8");
    }

    {
        auto info = extract_url("https://www.younow.com/its_Kateee_/channel", ctx);
        CHECK_EQ(info_str(info, "id"), "14629760");
        CHECK_EQ(info_str(info, "title"), "its_Kateee_ moments");
        CHECK_EQ(fmt_count(info), 0u);
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "extractor_key"), "YouNowMoment");
        CHECK_EQ(entry_str(info, 0, "id"), "20712117");
        CHECK_EQ(entry_str(info, 0, "title"), "Moment 1");
        CHECK_EQ(entry_str(info, 0, "uploader"), "GABO");
        CHECK_EQ(entry_str(info, 0, "uploader_id"), "35917228");
        CHECK_EQ(entry_str(info, 0, "uploader_url"), "https://www.younow.com/GABO");
        CHECK_EQ(entry_str(info, 0, "creator"), "GABO");
        CHECK_NEAR(entry_num(info, 0, "view_count"), 10, 0.001);
        CHECK_NEAR(entry_num(info, 0, "like_count"), 2, 0.001);
        CHECK_NEAR(entry_num(info, 0, "timestamp"), 1490432040, 0.001);
        CHECK_EQ(entry_fmt_str(info, 0, 0, "url"), "https://hls.younow.com/momentsplaylists/live/20712117/20712117.m3u8");
        CHECK_EQ(entry_fmt_str(info, 0, 0, "protocol"), "m3u8_native");
        CHECK_EQ(entry_fmt_str(info, 0, 0, "ext"), "mp4");
        CHECK_EQ(entry_str(info, 1, "extractor_key"), "YouNowMoment");
        CHECK_EQ(entry_str(info, 1, "id"), "20712118");
        CHECK_EQ(entry_str(info, 1, "title"), "Moment 2");
        CHECK_EQ(entry_str(info, 1, "uploader"), "GABO");
        CHECK_EQ(entry_str(info, 1, "uploader_id"), "35917228");
        CHECK_EQ(entry_str(info, 1, "uploader_url"), "https://www.younow.com/GABO");
        CHECK_EQ(entry_str(info, 1, "creator"), "GABO");
        CHECK_NEAR(entry_num(info, 1, "view_count"), 5, 0.001);
        CHECK_NEAR(entry_num(info, 1, "like_count"), 1, 0.001);
        CHECK_NEAR(entry_num(info, 1, "timestamp"), 1490431000, 0.001);
        CHECK_EQ(entry_fmt_str(info, 1, 0, "url"), "https://hls.younow.com/momentsplaylists/live/20712118/20712118.m3u8");
        CHECK_EQ(entry_fmt_str(info, 1, 0, "protocol"), "m3u8_native");
        CHECK_EQ(entry_fmt_str(info, 1, 0, "ext"), "mp4");
    }

    {
        auto info = extract_url("https://www.younow.com/GABO/20712117/36319236/3b316doc/m", ctx);
        CHECK_EQ(info_str(info, "creator"), "GABO");
        CHECK_EQ(info_str(info, "id"), "20712117");
        CHECK_NEAR(info_num(info, "like_count"), 2, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1490432040, 0.001);
        CHECK_EQ(info_str(info, "title"), "Moment 1");
        CHECK_EQ(info_str(info, "uploader"), "GABO");
        CHECK_EQ(info_str(info, "uploader_id"), "35917228");
        CHECK_EQ(info_str(info, "uploader_url"), "https://www.younow.com/GABO");
        CHECK_NEAR(info_num(info, "view_count"), 10, 0.001);
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://hls.younow.com/momentsplaylists/live/20712117/20712117.m3u8");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 0, "protocol"), "m3u8_native");
    }

    {
        auto info = extract_url("https://www.youporn.com/watch/505835/title", ctx);
        CHECK_EQ(arr_count(info, "categories"), 1u);
        CHECK_EQ(arr_str(info, "categories", 0), "cat2");
        CHECK_NEAR(info_num(info, "comment_count"), 67, 0.001);
        CHECK_EQ(info_str(info, "description"), "YouPorn LD desc");
        CHECK_EQ(info_str(info, "display_id"), "title");
        CHECK_NEAR(info_num(info, "duration"), 600, 0.001);
        CHECK_EQ(info_str(info, "id"), "505835");
        CHECK_EQ(arr_count(info, "tags"), 2u);
        CHECK_EQ(arr_str(info, "tags", 0), "tag1");
        CHECK_EQ(arr_str(info, "tags", 1), "tag2");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/youporn.jpg");
        CHECK_NEAR(info_num(info, "timestamp"), 1579082400, 0.001);
        CHECK_EQ(info_str(info, "title"), "YouPorn LD title");
        CHECK_EQ(info_str(info, "upload_date"), "20200115");
        CHECK_EQ(info_str(info, "uploader"), "YouPorn user");
        CHECK_NEAR(info_num(info, "view_count"), 12345, 0.001);
        CHECK_EQ(fmt_count(info), 5u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/youporn/low.m3u8");
        CHECK_EQ(fmt_str(info, 0, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 0, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 0, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 0, "vcodec"), "avc1.4d401e");
        CHECK_NEAR(fmt_num(info, 0, "height"), 360, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "width"), 640, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "tbr"), 800.0, 0.001);
        CHECK_EQ(fmt_str(info, 0, "manifest_url"), "https://cdn.example.com/youporn/index.m3u8");
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/youporn/high.m3u8");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "hls-2500");
        CHECK_EQ(fmt_str(info, 1, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 1, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 1, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 1, "vcodec"), "avc1.64001f");
        CHECK_NEAR(fmt_num(info, 1, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "tbr"), 2500.0, 0.001);
        CHECK_EQ(fmt_str(info, 1, "manifest_url"), "https://cdn.example.com/youporn/index.m3u8");
        CHECK_EQ(fmt_str(info, 2, "url"), "https://cdn.example.com/youporn/720.m3u8");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "hls");
        CHECK_EQ(fmt_str(info, 2, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 2, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 3, "url"), "https://cdn.example.com/youporn/720p_1500k_505835/file.mp4");
        CHECK_EQ(fmt_str(info, 3, "format_id"), "720p-1500k");
        CHECK_NEAR(fmt_num(info, 3, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 3, "tbr"), 1500, 0.001);
        CHECK_NEAR(fmt_num(info, 3, "filesize"), 12345678, 0.001);
        CHECK_EQ(fmt_str(info, 4, "url"), "https://cdn.example.com/youporn/360p_800k_505835/file.mp4");
        CHECK_EQ(fmt_str(info, 4, "format_id"), "360p-800k");
        CHECK_NEAR(fmt_num(info, 4, "height"), 360, 0.001);
        CHECK_NEAR(fmt_num(info, 4, "tbr"), 800, 0.001);
        CHECK_NEAR(fmt_num(info, 4, "filesize"), 5000000, 0.001);
        CHECK_EQ(thumb_count(info), 1u);
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/youporn-ld.jpg");
    }

    {
        auto info = extract_url("https://www.youporn.com/category/popular-with-women/popular/", ctx);
        CHECK_EQ(info_str(info, "id"), "popular-with-women/popular");
        CHECK_EQ(info_str(info, "title"), "Category popular with women videos by popular");
        CHECK_EQ(fmt_count(info), 0u);
        CHECK_EQ(entry_count(info), 3u);
        CHECK_EQ(entry_str(info, 0, "url"), "https://www.youporn.com/watch/111/");
        CHECK_EQ(entry_str(info, 1, "url"), "https://www.youporn.com/watch/222/");
        CHECK_EQ(entry_str(info, 2, "url"), "https://www.youporn.com/watch/333/");
    }

    {
        auto info = extract_url("https://www.youporn.com/collections/videos/33044251/", ctx);
        CHECK_EQ(info_str(info, "id"), "33044251");
        CHECK_EQ(info_str(info, "title"), "Collection Sexy Lips videos");
        CHECK_EQ(info_str(info, "uploader"), "ph-littlewillyb");
        CHECK_EQ(fmt_count(info), 0u);
        CHECK_EQ(entry_count(info), 1u);
        CHECK_EQ(entry_str(info, 0, "url"), "https://www.youporn.com/watch/111/");
    }

    {
        auto info = extract_url("https://zaiko.io/event/324868/stream/20571/20571", ctx);
        CHECK_EQ(info_str(info, "alt_title"), "Zaiko VOD title");
        CHECK_EQ(arr_count(info, "categories"), 1u);
        CHECK_EQ(arr_str(info, "categories", 0), "Tech House");
        CHECK_EQ(info_str(info, "id"), "324868");
        CHECK_EQ(info_str(info, "live_status"), "was_live");
        CHECK_NEAR(info_num(info, "release_timestamp"), 1583809200, 0.001);
        CHECK_EQ(info_str(info, "title"), "Zaiko event");
        CHECK_EQ(info_str(info, "uploader"), "Zaiko user");
        CHECK_EQ(info_str(info, "uploader_id"), "454");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/zaiko/low.m3u8");
        CHECK_EQ(fmt_str(info, 0, "format_id"), "");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 0, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 0, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 0, "vcodec"), "avc1.4d401e");
        CHECK_NEAR(fmt_num(info, 0, "height"), 360, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "width"), 640, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "tbr"), 800.0, 0.001);
        CHECK_EQ(fmt_str(info, 0, "manifest_url"), "https://cdn.example.com/zaiko/index.m3u8");
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/zaiko/high.m3u8");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "");
        CHECK_EQ(fmt_str(info, 1, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 1, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 1, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 1, "vcodec"), "avc1.64001f");
        CHECK_NEAR(fmt_num(info, 1, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "tbr"), 2500.0, 0.001);
        CHECK_EQ(fmt_str(info, 1, "manifest_url"), "https://cdn.example.com/zaiko/index.m3u8");
        CHECK_EQ(thumb_count(info), 2u);
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/zaiko.jpg");
        CHECK_EQ(thumb_id(info, 0), "zaiko.jpg");
        CHECK_EQ(thumb_url(info, 1), "https://cdn.example.com/zaiko-event.jpg");
        CHECK_EQ(thumb_id(info, 1), "zaiko-event.jpg");
    }

    {
        auto info = extract_url("https://zaiko.io/account/eticket/TZjMwMzQ2Y2EzMXwyMDIzMDYwNzEyMTMyNXw1MDViOWU2Mw==", ctx);
        CHECK_EQ(info_str(info, "id"), "f30346ca31-20230607121325-505b9e63");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/zaiko-ticket.jpg");
        CHECK_EQ(info_str(info, "title"), "Zaiko event");
        CHECK_EQ(fmt_count(info), 0u);
        CHECK_EQ(entry_count(info), 1u);
        CHECK_EQ(entry_str(info, 0, "url"), "https://zaiko.io/event/324868/stream/20571/20571");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "Zaiko");
    }

    {
        auto info = extract_url("https://www.zapiks.fr/ep2s3-bon-appetit-eh-be-viva.html", ctx);
        CHECK_EQ(info_str(info, "description"), "Zapiks description here");
        CHECK_EQ(info_str(info, "display_id"), "ep2s3-bon-appetit-eh-be-viva");
        CHECK_NEAR(info_num(info, "duration"), 330, 0.001);
        CHECK_EQ(arr_count(info, "tags"), 2u);
        CHECK_EQ(arr_str(info, "tags", 0), "tag1");
        CHECK_EQ(arr_str(info, "tags", 1), "tag2");
        CHECK_NEAR(info_num(info, "timestamp"), 1579046400, 0.001);
        CHECK_EQ(info_str(info, "uploader"), "Zapiks user");
        CHECK_NEAR(info_num(info, "view_count"), 1234, 0.001);
        CHECK_EQ(fmt_count(info), 0u);
    }

    {
        auto info = extract_url("https://zeenews.india.com/hindi/india/video/test-slug/1402138", ctx);
        CHECK_EQ(info_str(info, "description"), "ZeeNews desc");
        CHECK_EQ(info_str(info, "display_id"), "test-slug");
        CHECK_EQ(info_str(info, "id"), "1402138");
        CHECK_NEAR(info_num(info, "timestamp"), 1666173600, 0.001);
        CHECK_EQ(info_str(info, "title"), "ZeeNews title");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/zeenews/low.m3u8");
        CHECK_EQ(fmt_str(info, 0, "format_id"), "800");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 0, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 0, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 0, "vcodec"), "avc1.4d401e");
        CHECK_NEAR(fmt_num(info, 0, "height"), 360, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "width"), 640, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "tbr"), 800.0, 0.001);
        CHECK_EQ(fmt_str(info, 0, "manifest_url"), "https://cdn.example.com/zeenews/index.m3u8");
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/zeenews/high.m3u8");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "2500");
        CHECK_EQ(fmt_str(info, 1, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 1, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 1, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 1, "vcodec"), "avc1.64001f");
        CHECK_NEAR(fmt_num(info, 1, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "tbr"), 2500.0, 0.001);
        CHECK_EQ(fmt_str(info, 1, "manifest_url"), "https://cdn.example.com/zeenews/index.m3u8");
        CHECK_EQ(thumb_count(info), 1u);
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/zeenews.jpg");
    }

    {
        auto info = extract_url("https://zenporn.com/video/15627016/desi-bhabi-ki-chudai", ctx);
        CHECK_NEAR(info_num(info, "age_limit"), 18, 0.001);
        CHECK_EQ(info_str(info, "description"), "ZenPorn desc");
        CHECK_EQ(info_str(info, "display_id"), "15627016");
        CHECK_EQ(info_str(info, "ext"), "unknown_video");
        CHECK_EQ(info_str(info, "id"), "9563799");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/zenporn.jpg");
        CHECK_EQ(info_str(info, "title"), "ZenPorn title");
        CHECK_EQ(info_str(info, "upload_date"), "20230925");
        CHECK_EQ(info_str(info, "uploader"), "ZenPorn user");
        CHECK_EQ(info_str(info, "url"), "https://mstn.nv7s.com/zenporn.mp4");
        CHECK_EQ(fmt_count(info), 0u);
    }

    {
        auto info = extract_url("https://www.zetland.dk/historie/sO9aq2MY-a81VP3BY-66e69", ctx);
        CHECK_EQ(info_str(info, "description"), "Zetland meta desc");
        CHECK_EQ(info_str(info, "id"), "sO9aq2MY-a81VP3BY-66e69");
        CHECK_NEAR(info_num(info, "modified_timestamp"), 1705572000, 0.001);
        CHECK_NEAR(info_num(info, "release_timestamp"), 1705399200, 0.001);
        CHECK_EQ(info_str(info, "series_id"), "62d54630-e87b-4ab1-a255-8de58dbe1b14");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/zetland-ld.jpg");
        CHECK_NEAR(info_num(info, "timestamp"), 1705399200, 0.001);
        CHECK_EQ(info_str(info, "title"), "Zetland story title");
        CHECK_EQ(info_str(info, "uploader"), "Zetland sharer");
        CHECK_EQ(info_str(info, "uploader_id"), "a81VP3BY");
        CHECK_EQ(info_str(info, "uploader_url"), "https://www.zetland.dk/skribent/a81VP3BY");
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/zetland.mp3");
        CHECK_EQ(fmt_str(info, 0, "vcodec"), "none");
    }

    {
        auto info = extract_url("https://www.zhihu.com/zvideo/1342930761977176064", ctx);
        CHECK_NEAR(info_num(info, "comment_count"), 10, 0.001);
        CHECK_NEAR(info_num(info, "duration"), 146.333, 0.001);
        CHECK_EQ(info_str(info, "id"), "1342930761977176064");
        CHECK_NEAR(info_num(info, "like_count"), 50, 0.001);
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/zhihu-thumb.jpg");
        CHECK_NEAR(info_num(info, "timestamp"), 1612959715, 0.001);
        CHECK_EQ(info_str(info, "title"), "Zhihu title");
        CHECK_EQ(info_str(info, "uploader"), "Zhihu user");
        CHECK_EQ(info_str(info, "uploader_id"), "244ecb13b0fd7daf92235288c8ca3365");
        CHECK_EQ(info_str(info, "uploader_url"), "https://www.zhihu.com/people/zhihu-user");
        CHECK_NEAR(info_num(info, "view_count"), 1000, 0.001);
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/zhihu-ld.mp4");
        CHECK_EQ(fmt_str(info, 0, "format_id"), "ld");
        CHECK_NEAR(fmt_num(info, 0, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "tbr"), 1500.0, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "fps"), 30, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "filesize"), 1000000, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "asr"), 44100, 0.001);
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/zhihu-sd.mp4");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "sd");
        CHECK_NEAR(fmt_num(info, 1, "height"), 360, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "width"), 640, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "tbr"), 800.0, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "fps"), 30, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "filesize"), 500000, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "asr"), 44100, 0.001);
    }

    {
        auto info = extract_url("https://ffgolf.zoom.us/rec/play/qhEhXbrxq1Zoucx8CMtHzq1Z_2YZRPVCqWK_K-2FkEGRsSLDeOX8Tu4P6jtjZcRry8QhIbvKZdtr4UNo.QcPn2debFskI9whJ", ctx);
        CHECK_NEAR(info_num(info, "duration"), 7299, 0.001);
        CHECK_EQ(info_str(info, "id"), "qhEhXbrxq1Zoucx8CMtHzq1Z_2YZRPVCqWK_K-2FkEGRsSLDeOX8Tu4P6jtjZcRry8QhIbvKZdtr4UNo.QcPn2debFskI9whJ");
        CHECK_EQ(info_str(info, "title"), "Zoom title");
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/zoom-view.mp4");
        CHECK_EQ(fmt_str(info, 0, "format_id"), "view");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 0, "format_note"), "Camera stream");
        CHECK_NEAR(fmt_num(info, 0, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "preference"), 0, 0.001);
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/zoom-share.mp4");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "share");
        CHECK_EQ(fmt_str(info, 1, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 1, "format_note"), "Screen share stream");
        CHECK_NEAR(fmt_num(info, 1, "height"), 1080, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "width"), 1920, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "preference"), -1, 0.001);
        CHECK_EQ(fmt_str(info, 2, "url"), "https://cdn.example.com/zoom-viewshare_1280x720.mp4");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "view_with_share");
        CHECK_EQ(fmt_str(info, 2, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 2, "format_note"), "Screen share with camera");
        CHECK_NEAR(fmt_num(info, 2, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "preference"), 1, 0.001);
        CHECK_EQ(subs_count(info, "cc"), 1u);
        CHECK_EQ(subs_url(info, "cc", 0), "https://ffgolf.zoom.us/cc.vtt");
        CHECK_EQ(subs_str(info, "cc", 0, "ext"), "vtt");
        CHECK_EQ(subs_count(info, "chapter"), 1u);
        CHECK_EQ(subs_url(info, "chapter", 0), "https://ffgolf.zoom.us/chapter.vtt");
        CHECK_EQ(subs_str(info, "chapter", 0, "ext"), "vtt");
        CHECK_EQ(subs_count(info, "transcript"), 1u);
        CHECK_EQ(subs_url(info, "transcript", 0), "https://ffgolf.zoom.us/transcript.vtt");
        CHECK_EQ(subs_str(info, "transcript", 0, "ext"), "vtt");
    }

    {
        auto info = extract_url("https://us02web.zoom.us/rec/share/hkUk5Zxcga0nkyNGhVCRfzkA2gX_mzgS3LpTxEEWJz9Y_QpIQ4mZFOUx7KZRZDQA.9LGQBdqmDAYgiZ_8", ctx);
        CHECK_NEAR(info_num(info, "duration"), 7299, 0.001);
        CHECK_EQ(info_str(info, "id"), "hkUk5Zxcga0nkyNGhVCRfzkA2gX_mzgS3LpTxEEWJz9Y_QpIQ4mZFOUx7KZRZDQA.9LGQBdqmDAYgiZ_8");
        CHECK_EQ(info_str(info, "title"), "Zoom title");
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/zoom-view.mp4");
        CHECK_EQ(fmt_str(info, 0, "format_id"), "view");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 0, "format_note"), "Camera stream");
        CHECK_NEAR(fmt_num(info, 0, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "preference"), 0, 0.001);
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/zoom-share.mp4");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "share");
        CHECK_EQ(fmt_str(info, 1, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 1, "format_note"), "Screen share stream");
        CHECK_NEAR(fmt_num(info, 1, "height"), 1080, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "width"), 1920, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "preference"), -1, 0.001);
        CHECK_EQ(fmt_str(info, 2, "url"), "https://cdn.example.com/zoom-viewshare_1280x720.mp4");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "view_with_share");
        CHECK_EQ(fmt_str(info, 2, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 2, "format_note"), "Screen share with camera");
        CHECK_NEAR(fmt_num(info, 2, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "preference"), 1, 0.001);
        CHECK_EQ(subs_count(info, "cc"), 1u);
        CHECK_EQ(subs_url(info, "cc", 0), "https://us02web.zoom.us/cc.vtt");
        CHECK_EQ(subs_str(info, "cc", 0, "ext"), "vtt");
        CHECK_EQ(subs_count(info, "chapter"), 1u);
        CHECK_EQ(subs_url(info, "chapter", 0), "https://us02web.zoom.us/chapter.vtt");
        CHECK_EQ(subs_str(info, "chapter", 0, "ext"), "vtt");
        CHECK_EQ(subs_count(info, "transcript"), 1u);
        CHECK_EQ(subs_url(info, "transcript", 0), "https://us02web.zoom.us/transcript.vtt");
        CHECK_EQ(subs_str(info, "transcript", 0, "ext"), "vtt");
    }

    {
        auto info = extract_url("https://zoom.us/clips/share/6YEG4i_qS0eiT7UH9zPeYw", ctx);
        CHECK_NEAR(info_num(info, "duration"), 60, 0.001);
        CHECK_EQ(info_str(info, "id"), "6YEG4i_qS0eiT7UH9zPeYw");
        CHECK_NEAR(info_num(info, "release_timestamp"), 1781866637, 0.001);
        CHECK_EQ(info_str(info, "title"), "Zoom clip title");
        CHECK_EQ(info_str(info, "uploader"), "Zoom user");
        CHECK_NEAR(info_num(info, "view_count"), 42, 0.001);
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/zoomclip/index.m3u8");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 0, "protocol"), "m3u8_native");
    }

    {
        auto info = extract_url("https://player.zype.com/embed/5b400b834b32992a310622b9.js?api_key=test&autoplay=false", ctx);
        CHECK_NEAR(info_num(info, "average_rating"), 4, 0.001);
        CHECK_EQ(info_str(info, "description"), "Zype desc");
        CHECK_EQ(info_str(info, "display_id"), "zype-title");
        CHECK_NEAR(info_num(info, "duration"), 300, 0.001);
        CHECK_NEAR(info_num(info, "episode_number"), 2, 0.001);
        CHECK_EQ(info_str(info, "id"), "5b400b834b32992a310622b9");
        CHECK_NEAR(info_num(info, "season_number"), 1, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1504915200, 0.001);
        CHECK_EQ(info_str(info, "title"), "Zype title");
        CHECK_NEAR(info_num(info, "view_count"), 100, 0.001);
        CHECK_EQ(fmt_count(info), 4u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/zype/low.m3u8");
        CHECK_EQ(fmt_str(info, 0, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 0, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 0, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 0, "vcodec"), "avc1.4d401e");
        CHECK_NEAR(fmt_num(info, 0, "height"), 360, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "width"), 640, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "tbr"), 800.0, 0.001);
        CHECK_EQ(fmt_str(info, 0, "manifest_url"), "https://cdn.example.com/zype/index.m3u8");
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/zype/high.m3u8");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "hls-2500");
        CHECK_EQ(fmt_str(info, 1, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 1, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 1, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 1, "vcodec"), "avc1.64001f");
        CHECK_NEAR(fmt_num(info, 1, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "tbr"), 2500.0, 0.001);
        CHECK_EQ(fmt_str(info, 1, "manifest_url"), "https://cdn.example.com/zype/index.m3u8");
        CHECK_EQ(fmt_str(info, 2, "url"), "https://cdn.example.com/zype-720.mp4");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "720p");
        CHECK_NEAR(fmt_num(info, 2, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "tbr"), 1500, 0.001);
        CHECK_EQ(fmt_str(info, 3, "url"), "https://cdn.example.com/zype.mp3");
        CHECK_EQ(fmt_str(info, 3, "format_id"), "mp3");
        CHECK_EQ(fmt_str(info, 3, "vcodec"), "none");
        CHECK_NEAR(fmt_num(info, 3, "tbr"), 128, 0.001);
        CHECK_EQ(thumb_count(info), 1u);
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/zype.jpg");
        CHECK_EQ(subs_count(info, "English"), 1u);
        CHECK_EQ(subs_url(info, "English", 0), "https://cdn.example.com/zype-en.vtt");
    }
    return test_finish("test_extractors_group16");
}
