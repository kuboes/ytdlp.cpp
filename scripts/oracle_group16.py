"""Oracle for the C++ group16 port: run Python yt-dlp's real extractors
on the same fixtures the C++ tests embed, and dump JSON.

Usage: python3 cpp/scripts/oracle_group16.py [case ...]
"""
import io
import json
import os
import sys

sys.path.insert(0, '/home/hatch/workspace/yt-dlp-cpp/yt-dlp-src')
sys.path.insert(0, '/home/hatch/workspace/yt-dlp-cpp/yt-dlp-src/test')
from test.helper import FakeYDL
from yt_dlp.extractor.common import InfoExtractor
from yt_dlp.utils import ExtractorError

M3U8_MEDIA = """#EXTM3U
#EXT-X-VERSION:3
#EXT-X-TARGETDURATION:10
#EXT-X-MEDIA-SEQUENCE:0
#EXTINF:10.0,
seg1.ts
#EXTINF:10.0,
seg2.ts
"""

M3U8_MASTER = """#EXTM3U
#EXT-X-VERSION:3
#EXT-X-STREAM-INF:BANDWIDTH=800000,RESOLUTION=640x360,CODECS="avc1.4d401e,mp4a.40.2"
low.m3u8
#EXT-X-STREAM-INF:BANDWIDTH=2500000,RESOLUTION=1280x720,CODECS="avc1.64001f,mp4a.40.2"
high.m3u8
"""

MPD = """<?xml version="1.0" encoding="UTF-8"?>
<MPD xmlns="urn:mpeg:dash:schema:mpd:2011" mediaPresentationDuration="PT60S" type="static">
  <Period id="p0" duration="PT60S">
    <AdaptationSet mimeType="video/mp4" contentType="video">
      <SegmentTemplate timescale="1" duration="6" media="seg-$Number$.m4s" initialization="init-$Bandwidth$.m4s"/>
      <Representation id="v720" bandwidth="2500000" width="1280" height="720" codecs="avc1.64001f" frameRate="30"/>
      <Representation id="v360" bandwidth="800000" width="640" height="360" codecs="avc1.4d401e"/>
    </AdaptationSet>
  </Period>
</MPD>"""

XHS_PAGE = """<html><head><title>XHS</title>
<meta property="og:title" content="OG title here">
</head><body>
<script>window.__INITIAL_STATE__ = {"note": {"noteDetailMap": {"6411cf99000000001300b6d9": {"note": {"title": "XHS title", "desc": "XHS desc #tag1[topic]# #tag2[topic]#", "tagList": [{"name": "tag1"}, {"name": "tag2"}], "user": {"userId": "5c31698d0000000007018a31"}, "video": {"media": {"stream": {"h264": [{"masterUrl": "https://cdn.example.com/xhs-720.mp4", "backupUrls": ["https://cdn.example.com/xhs-720-bak.mp4"], "fps": 30, "width": 1280, "height": 720, "videoCodec": "h264", "audioCodec": "aac", "audioBitrate": 128000, "videoBitrate": 2000000, "audioChannels": 2, "avgBitrate": 2128000, "qualityType": "HD", "size": 12345678, "duration": 101726}, {"masterUrl": "https://cdn.example.com/xhs-360.mp4", "backupUrls": [], "fps": 30, "width": 640, "height": 360, "videoCodec": "h264", "audioCodec": "aac", "audioBitrate": 64000, "videoBitrate": 800000, "audioChannels": 2, "avgBitrate": 864000, "qualityType": "SD", "size": 5000000, "duration": 101726}]}, "consumer": {"originVideoKey": "orig-key-123"}}}, "imageList": [{"urlDefault": "https://cdn.example.com/xhs-thumb.jpg", "urlPre": "https://cdn.example.com/xhs-thumb-pre.jpg", "height": 720, "width": 1280}]}}}}};</script>
</body></html>"""

XPC_PAGE = """<html><head><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"detail": {"video": {"vid": "vid123", "appKey": "appkey1"}}}}}</script></head><body></body></html>"""
XPC_API = """{"data": {"title": "XPC title", "description": "XPC desc", "duration": 151, "categories": ["cat1", "cat2"], "keywords": ["k1", "k2"], "cover": "https://cdn.example.com/xpc.jpg", "owner": {"username": "XPC user", "id": 10357277}, "resource": {"progressive": [{"url": "https://cdn.example.com/xpc-720.mp4", "width": 1280, "height": 720}, {"url": "https://cdn.example.com/xpc-360.mp4", "width": 640, "height": 360}], "hls": {"url": "https://cdn.example.com/xpc/index.m3u8"}, "dash": {"url": "https://cdn.example.com/xpc/manifest.mpd"}}}}"""

XMINUS_PAGE = """<html><head><title>XMinus</title></head><body>
<a href="/artist/123">Test Artist</a>
<span class="minustrack-full-title">Test Song</span>
<span class="player-duration">2:36</span>
<div class="dw-info">320 кбит/c 5.9 мб</div>
<span><i class="icon-chart-bar"></i>1234</span>
<pre id="lyrics-original">line1\rline2</pre>
<div id="player-bottom" data-k="abcdef"></div>
</body></html>"""

XNXX_PAGE = """<html><head>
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
</body></html>"""

XXXY_PAGE = """<html><head>
<title>XXXY title - XXXYMovies.com</title>
<meta name="keywords" content="cat1,cat2,cat3">
</head><body>
<div class="block_header"><h1>XXXY title</h1></div>
<script>video_url: 'https://cdn.example.com/xxxy.mp4', preview_url: 'https://cdn.example.com/xxxy.jpg',</script>
<span>Duration:</span> 15:31
<div class="video_views"> 5678</div>
> Likes <b>(123)</b>
> Dislike <b>(4)</b>
</body></html>"""

XBOX_PAGE = """<html><head>
<meta property="og:title" content="Xbox title">
</head><body>
<video controls src="https://cdn.example.com/xbox.mp4"></video>
<div>>Recorded: 07-Aug-2014</div>
<div>>Size: 26.8 MB</div>
<div>>Duration: 56 Seconds</div>
<div>>Views: 987</div>
</body></html>"""

XVIDEOS_PAGE = """<html><head><title>XVideos title - XVIDEOS.COM</title>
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
</body></html>"""

XIMALAYA_TRACK = """{"title": "Ximalaya title", "nickname": "Ximalaya user", "uid": 61425525, "intro": "line1\\r\\nline2", "category_name": "cat1", "duration": 93, "play_count": 1000, "favorites_count": 55, "cover_url": "https://cdn.example.com/xm.jpg", "cover_url_142": "https://cdn.example.com/xm142.jpg", "play_path_32": "https://cdn.example.com/xm-24k.mp3", "play_path_64": "https://cdn.example.com/xm-64k.mp3"}"""
XIMALAYA_ALBUM_P1 = """{"data": {"trackTotalCount": 2, "pageSize": 1, "tracks": [{"albumTitle": "Album title", "url": "/sound/111", "trackId": 111, "title": "Track 1"}]}}"""
XIMALAYA_ALBUM_P2 = """{"data": {"trackTotalCount": 2, "pageSize": 1, "tracks": [{"albumTitle": "Album title", "url": "/sound/222", "trackId": 222, "title": "Track 2"}]}}"""

YAPFILES_LOAD = """{"player": {"playlist": "https://api.yapfiles.ru/playlist/123.json", "title": "YapFiles title", "poster": "https://cdn.example.com/yap.jpg", "hd": 720, "length": 72}}"""
YAPFILES_PLAYLIST = """{"player": {"main": {"file": "https://cdn.example.com/yap-sd.mp4", "file_hd": "https://cdn.example.com/yap-hd.mp4"}}}"""

YFANEFA_PAGE = """<html><head>
<meta property="og:title" content="Yfanefa OG title">
</head><body>
<script>iwPlayer.options["player1"] = {"url": "https://cdn.example.com/yfanefa.mp4", "signature": "?sig=abc", "preview": "https://cdn.example.com/yfanefa.jpg", "duration": 5239};</script>
</body></html>"""

YAHOO_CAAS = """{"items": [{"data": {"partnerData": {"type": "video", "uuid": "f885cf7f-43d4-3450-9fac-46ac30ece521", "title": "Yahoo title", "summary": "Yahoo summary"}}}]}"""
YAHOO_STREAMS_META = """{"query": {"results": {"mediaObj": [{"meta": {"title": "Yahoo title", "description": "Yahoo desc", "thumbnail": "http://cdn.example.com/yahoo.jpg", "publish_time": "2013-11-29T10:00:00Z", "duration": 128, "view_count": 1234, "show_name": "Yahoo show"}}]}}}"""
YAHOO_STREAMS_MP4 = """{"query": {"results": {"mediaObj": [{"status": {"msg": "ok"}, "streams": [{"host": "https://cdn.example.com", "path": "/yahoo-720.mp4", "format": "mp4", "bitrate": 1500, "width": 1280, "height": 720, "framerate": 30}, {"host": "https://cdn.example.com", "path": "/yahoo-360.mp4", "format": "mp4", "bitrate": 800, "width": 640, "height": 360, "framerate": 30}], "closedcaptions": [{"url": "https://cdn.example.com/yahoo-en.vtt", "lang": "en-US", "content_type": "text/vtt"}]}]}}}"""
YAHOO_STREAMS_WEBM = """{"query": {"results": {"mediaObj": [{"status": {"msg": "ok"}, "streams": [{"host": "https://cdn.example.com", "path": "/yahoo-720.webm", "format": "webm", "bitrate": 1200, "width": 1280, "height": 720, "framerate": 30}], "closedcaptions": []}]}}}"""

YJP_PAGE = """<html><head>
<meta property="og:title" content="YJP OG title">
<meta property="og:description" content="YJP OG desc">
<meta property="og:image" content="https://cdn.example.com/yjp.jpg">
</head><body>
<script>window.__PRELOADED_STATE__ = {"articleDetail": {"headline": "YJP headline", "paragraphs": [{"objectItems": [{"video": {"vid": 12345}}]}]}, "pageData": {"spaceId": "space1", "description": "YJP page desc", "ogpImage": "https://cdn.example.com/yjp-ogp.jpg"}};</script>
</body></html>"""
YJP_API = """{"ResultSet": {"Result": [{"VideoUrlSet": {"VideoUrl": [{"delivery": "hls", "Url": "https://cdn.example.com/yjp/index.m3u8"}, {"delivery": "http", "Url": "https://cdn.example.com/yjp-720.mp4", "bitrate": 1500, "height": 720, "width": 1280}]}}]}}"""

YDISK_PAGE = """<html><head></head><body>
<script id="store-prefetch" type="application/json">{"rootResourceId": "res1", "resources": {"res1": {"name": "ydisk-video.mp4", "uid": "uid1", "meta": {"ext": "mp4", "mime_type": "video/mp4", "size": 12345678, "short_url": "https://disk.yandex.com/i/abc123"}, "videoStreams": {"duration": 123456, "videos": [{"url": "https://cdn.example.com/ydisk/index.m3u8", "dimension": "adaptive"}, {"url": "https://cdn.example.com/ydisk-720.mp4", "dimension": "720p", "size": {"width": 1280, "height": 720}}]}}}, "users": {"uid1": {"displayName": "YDisk user"}}, "environment": {}}</script>
</body></html>"""
YDISK_DL = """{"href": "https://cdn.example.com/ydisk-source.mp4"}"""

YVIDEO_GRAPHQL = """{"player": {"content": {"content": {"computed_title": "YandexVideo title", "content_url": "https://cdn.example.com/yvideo.mp4", "description": "YVideo desc", "dislikes": 5, "duration": 300, "likes": 100, "program_title": "YVideo show", "release_date": 1700000000, "release_year": 2023, "restriction_age": 12, "season": {"season_number": 2, "id": "s2"}, "streams": [{"url": "https://cdn.example.com/yvideo/index.m3u8"}, {"url": "https://cdn.example.com/yvideo/manifest.mpd"}], "thumbnail": "https://cdn.example.com/yvideo.jpg", "title": "YandexVideo title", "views_count": 9999}}}}"""
YVIDEO_PREVIEW_PAGE = """<html><body><script>window.Ya.__inline_params__ = JSON.parse('{\\u0022video\\u0022: {\\u0022url\\u0022: \\u0022https://cdn.example.com/yvpreview.mp4\\u0022}}');</script></body></html>"""

ZEN_PAGE = """<html><body><script>
var _params = ({"ssrData": {"videoMetaResponse": {"title": "Zen title", "description": "Zen desc", "image": "https://cdn.example.com/zen.jpg", "publicationDate": 1700000000, "tags": ["t1", "t2"], "source": {"title": "Zen channel"}, "video": {"duration": 250, "views": 5000, "id": "60c7c443da18892ebfe85ed7", "streams": ["https://cdn.example.com/zen-720.mp4?ct=0&type=720p", "https://cdn.example.com/zen/index.m3u8?ct=8", "https://cdn.example.com/zen/manifest.mpd?ct=6"]}}}});
</script></body></html>"""
ZEN_CHANNEL_PAGE = """<html><body><script>
var _params = ({"ssrData": {"exportResponse": {"channel": {"source": {"title": "Zen channel title", "description": "Zen channel desc"}}, "feedData": {"items": [{"tab": "longs", "link": "https://dzen.ru/media/id/606fd806cc13cb3c58c05cf5/vid1-60c7c443da18892ebfe85ed7", "id": "60c7c443da18892ebfe85ed7", "title": "Zen video 1"}, {"tab": "shorts", "link": "https://dzen.ru/media/id/606fd806cc13cb3c58c05cf5/vid2-60c7c443da18892ebfe85ed8", "id": "60c7c443da18892ebfe85ed8", "title": "Zen video 2"}], "more": {"link": null}}}}}});
</script></body></html>"""

YAPPY_PAGE = """<html><head>
<meta property="og:title" content="Yappy OG title">
<meta property="og:image" content="https://cdn.example.com/yappy-og.jpg">
</head><body>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "Yappy LD title", "description": "Yappy LD desc", "uploadDate": "2022-08-30T10:00:00Z", "thumbnailUrl": "https://cdn.example.com/yappy-ld.jpg", "interactionStatistic": {"userInteractionCount": 777}}</script>
<script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"data": {"link": "https://cdn.example.com/yappy.mp4", "audio": {"link": "https://cdn.example.com/yappy.mp3"}, "thumbnail": "https://cdn.example.com/yappy-thumb.jpg", "description": "Yappy desc", "publishedAt": "2022-08-30T10:00:00Z", "viewsCount": 1234, "likesCount": 56, "creator": {"firstName": "Yappy", "uuid": "59a0c8c485e5410b9c43474bf4c6a373"}, "categories": [{"name": "cat1"}, {"name": "cat2"}], "sharingCount": 7}}}}</script>
</body></html>"""
YAPPY_LIST_P1 = """{"results": [{"uuid": "47fea6d8586f48d1a0cf96a7342aabd2", "description": "Video 1"}, {"uuid": "3862451954ad4bd58ae2ccefddb0bd33", "description": "Video 2"}]}"""
YAPPY_LIST_P2 = """{"results": []}"""

YLE_PAGE = """<html><head>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "K1, J2: Pouchit | Modernit miehet", "thumbnailUrl": "https://cdn.example.com/yle.jpg"}</script>
</head><body></body></html>"""
YLE_API = """{"data": {"ongoing_ondemand": {"description": {"fin": "Yle desc fin"}, "title": {"fin": "Pouchit"}, "series": {"title": {"fin": "Modernit miehet"}}, "episode_number": 2, "content_rating": {"age_restriction": 7}, "start_time": "2019-01-05T10:00:00Z", "duration": {"duration_in_seconds": 1435}, "manifest_url": "https://cdn.example.com/yle/index.m3u8", "subtitles": [{"uri": "https://cdn.example.com/yle-fi.srt", "language": "fi", "kind": "subtitles"}, {"uri": "https://cdn.example.com/yle-sv.srt", "language": "sv", "kind": "subtitles"}]}}}"""

YOUJIZZ_PAGE = """<html><head><title>YouJizz title - YouJizz</title></head><body>
<script>
Encodings = [{"filename": "https://cdn.example.com/youjizz-720.mp4", "name": "720p"}, {"filename": "https://cdn.example.com/youjizz/index.m3u8", "name": "hls"}];
</script>
<strong>Runtime:</strong>47:54
<strong>Uploaded By: <a href="/user/x">YouJizz user</a></strong>
</body></html>"""

YOUNOW_INFO = """{"errorCode": 0, "errorMsg": "", "userId": 14629760, "broadcastId": 123456, "awsUrl": "https://cdn.example.com/younow.jpg", "tags": ["tag1", "tag2"], "viewers": 100, "likes": 50, "user": {"profileUrlString": "its_Kateee_"}}"""
YOUNOW_MOMENTS_P1 = """{"items": [{"type": "moment", "momentId": 20712117, "text": "Moment 1", "views": 10, "likes": 2, "created": 1490432040, "owner": {"name": "GABO", "userId": 35917228}}, {"type": "collection", "momentsIds": [20712118], "created": 1490432000}]}"""
YOUNOW_MOMENTS_P2 = """{"items": []}"""
YOUNOW_MOMENT = """{"item": {"momentId": 20712117, "text": "Moment 1", "views": 10, "likes": 2, "created": 1490432040, "owner": {"name": "GABO", "userId": 35917228}}}"""
YOUNOW_MOMENT2 = """{"item": {"momentId": 20712118, "text": "Moment 2", "views": 5, "likes": 1, "created": 1490431000, "owner": {"name": "GABO", "userId": 35917228}}}"""

YOUPORN_PAGE = """<html><head>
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
</body></html>"""
YOUPORN_HLS_JSON = """[{"format": "hls", "videoUrl": "https://cdn.example.com/youporn/index.m3u8", "defaultQuality": false}, {"format": "hls", "videoUrl": "https://cdn.example.com/youporn/720.m3u8", "defaultQuality": true}]"""
YOUPORN_MP4_JSON = """[{"format": "mp4", "videoUrl": "https://cdn.example.com/youporn/720p_1500k_505835/file.mp4", "videoSize": 12345678, "quality": 720}, {"format": "mp4", "videoUrl": "https://cdn.example.com/youporn/360p_800k_505835/file.mp4", "videoSize": 5000000, "quality": 360}]"""
YOUPORN_LIST_P1 = """<html><body>
<a class="video-title" href="https://www.youporn.com/watch/111/">Video 1</a>
<a class="video-title" href="https://www.youporn.com/watch/222/">Video 2</a>
<div id="next"><a href="/category/popular-with-women/popular/?page=2">Next</a></div>
</body></html>"""
YOUPORN_LIST_P2 = """<html><body>
<a class="video-title" href="https://www.youporn.com/watch/333/">Video 3</a>
</body></html>"""
YOUPORN_COLLECTION = """<html><body>
<a class="video-title" href="https://www.youporn.com/watch/111/">Video 1</a>
<div class="collection-infos">Collection: Sexy Lips 10 VIDEOS 100 VIEWS 5 days LAST UPDATED From: ph-littlewillyb</div>
</body></html>"""

ZAIKO_STREAM_PAGE = """<html><body>
<stream-page :stream-access='{"video_source": "https://zaiko.io/player/123"}' :event='{"name": "Zaiko event", "genres": ["Tech House"]}' :profile='{"name": "Zaiko user", "id": 454}' :stream='{"start": {"timestamp": 1583809200}}'></stream-page>
</body></html>"""
ZAIKO_PLAYER_PAGE = """<html><body>
<player :initial_event_info='{"status": "vod", "title": "Zaiko VOD title", "endpoint": "https://cdn.example.com/zaiko/index.m3u8", "poster_url": "https://cdn.example.com/zaiko.jpg"}'></player>
</body></html>"""
ZAIKO_EVENT_PAGE = """<html><head><meta property="og:image" content="https://cdn.example.com/zaiko-event.jpg"></head><body></body></html>"""
ZAIKO_ETICKET_PAGE = """<html><body>
<eticket :ticket-details='{"event_name": "Zaiko event", "event_img_url": "https://cdn.example.com/zaiko-ticket.jpg"}' :streams='[{"url": "https://zaiko.io/event/324868/stream/20571/20571"}]'></eticket>
</body></html>"""

ZAPIKS_PAGE = """<html><head>
<meta name="duration" content="PT5M30S">
<meta name="uploadDate" content="2020-01-15">
</head><body>
<div class="video-responsive" data-media-url="https://cdn.example.com/zapiks.mp4" data-playlist='{"mediaid": "12345", "title": "Zapiks title", "image": "https://cdn.example.com/zapiks.jpg", "sources": [{"file": "https://cdn.example.com/zapiks-720.mp4", "label": "720p"}, {"file": "https://cdn.example.com/zapiks-360.mp4", "label": "360p"}]}'></div>
<div class="description-text">Zapiks description here</div>
<span class="bs-label" title="tag1">tag1</span>
<span class="bs-label" title="tag2">tag2</span>
<div class="video-content-view-counter">1 234 vues</div>
<a class="video-content-user-link" href="/user/12345">Zapiks user</a>
</body></html>"""

ZEENEWS_PAGE = """<html><head>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "ZeeNews title", "description": "ZeeNews desc", "uploadDate": "2022-10-19T10:00:00Z", "thumbnailUrl": "https://cdn.example.com/zeenews.jpg", "embedUrl": "https://cdn.example.com/zeenews/index.m3u8", "interactionStatistic": {"userInteractionCount": 4321}}</script>
</head><body></body></html>"""

ZENPORN_PAGE = """<html><body>
<a href="https://mstn.nv7s.com/embed/9563799/">embed</a>
</body></html>"""
ZENPORN_INFO = """{"video": {"title": "ZenPorn title", "description": "ZenPorn desc", "thumb": "https://cdn.example.com/zenporn.jpg", "post_date": "2023-09-25", "user": {"username": "ZenPorn user"}}}"""
ZENPORN_FILE = """[{"video_url": "L3plbnBvcm4ubXA0", "format": "mp4"}]"""

ZETLAND_PAGE = """<html><head>
<meta name="author" content="Zetland author">
<meta property="og:title" content="Zetland OG title">
<meta property="og:description" content="Zetland OG desc">
<meta property="og:image" content="https://cdn.example.com/zetland.jpg">
<meta property="article:published_time" content="2024-01-16T10:00:00Z">
</head><body>
<script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"initialState": {"consume": {"story": {"story": {"story_content": {"content": {"title": "Zetland story title"}, "meta": {"audioFiles": ["https://cdn.example.com/zetland.mp3"], "seriesId": "62d54630-e87b-4ab1-a255-8de58dbe1b14"}, "socialDescription": "Zetland social desc"}, "sharer": {"name": "Zetland sharer", "sharer_id": "a81VP3BY"}, "published_at": "2024-01-16T10:00:00Z", "revised_at": "2024-01-18T10:00:00Z"}}}}, "metaInfo": {"meta": {"title": "Zetland meta title", "description": "Zetland meta desc", "author": "Zetland meta author"}, "ld": {"headline": "Zetland LD headline", "description": "Zetland LD desc", "author": {"name": "Zetland LD author", "url": "https://www.zetland.dk/skribent/a81VP3BY"}, "image": "https://cdn.example.com/zetland-ld.jpg", "dateModified": "2024-01-18T10:00:00Z", "datePublished": "2024-01-16T10:00:00Z", "dateCreated": "2024-01-16T10:00:00Z"}, "og": {"og:title": "Zetland OG title 2", "og:description": "Zetland OG desc 2", "og:image": "https://cdn.example.com/zetland-og.jpg"}}}}}</script>
</body></html>"""

ZHIHU_API = """{"title": "Zhihu title", "image_url": "https://cdn.example.com/zhihu.jpg", "published_at": 1612959715, "play_count": 1000, "liked_count": 50, "comment_count": 10, "author": {"name": "Zhihu user", "id": "244ecb13b0fd7daf92235288c8ca3365", "url_token": "zhihu-user"}, "video": {"thumbnail": "https://cdn.example.com/zhihu-thumb.jpg", "duration": 146.333, "playlist": {"ld": {"url": "https://cdn.example.com/zhihu-ld.mp4", "sample_rate": 44100, "size": 1000000, "fps": 30, "height": 720, "bitrate": 1500, "width": 1280}, "sd": {"url": "https://cdn.example.com/zhihu-sd.mp4", "sample_rate": 44100, "size": 500000, "fps": 30, "height": 360, "bitrate": 800, "width": 640}}}}"""

ZOOM_PAGE = """<html><body>
<script>window.__data__ = {"meetingId": "meet1", "fileId": "file1", "title": "Zoom title"};</script>
</body></html>"""
ZOOM_INFO = """{"result": {"viewMp4Url": "https://cdn.example.com/zoom-view.mp4", "viewResolvtions": [1280, 720], "shareMp4Url": "https://cdn.example.com/zoom-share.mp4", "shareResolvtions": [1920, 1080], "viewMp4WithshareUrl": "https://cdn.example.com/zoom-viewshare_1280x720.mp4", "transcriptUrl": "/transcript.vtt", "ccUrl": "/cc.vtt", "chapterUrl": "/chapter.vtt", "recording": {"fileSizeInMB": "100.5"}, "meet": {"topic": "Zoom title"}, "duration": 7299}}"""
ZOOM_SHARE_PAGE = """<html><body>
<script>window.__data__ = {"meetingId": "meet1", "fileId": "", "title": "Zoom share title"};</script>
</body></html>"""
ZOOM_SHARE_INFO = """{"result": {"redirectUrl": "/rec/play/abc123"}}"""
ZOOM_CLIPS = """{"result": {"mediaInfo": {"mediaTopic": "Zoom clip title", "ownerName": "Zoom user", "createdTime": 1781866637000, "mediaDuration": 60, "playUrl": "https://cdn.example.com/zoomclip/index.m3u8"}, "statisticsInfo": {"count": 42}}}"""

ZYPE_JSON = """{"response": {"body": {"outputs": [{"name": "m3u8", "url": "https://cdn.example.com/zype/index.m3u8"}, {"name": "720p", "url": "https://cdn.example.com/zype-720.mp4", "bitrate": 1500, "height": 720, "width": 1280}, {"name": "mp3", "url": "https://cdn.example.com/zype.mp3", "bitrate": 128}], "subtitles": [{"label": "English", "file": "https://cdn.example.com/zype-en.vtt"}]}, "video": {"title": "Zype title", "friendly_title": "zype-title", "description": "Zype desc", "published_at": "2017-09-09T00:00:00Z", "duration": 300, "request_count": 100, "rating": 4, "season": 1, "episode": 2, "thumbnails": [{"url": "https://cdn.example.com/zype.jpg", "width": 1280, "height": 720}]}}}"""


PAGES = {
    'https://www.xiaohongshu.com/explore/6411cf99000000001300b6d9': XHS_PAGE,
    'https://www.xinpianchang.com/a11766551': XPC_PAGE,
    'http://x-minus.org/track/4542/test.html': XMINUS_PAGE,
    'http://www.xnxx.com/video-55awb78/skyrim_test_video': XNXX_PAGE,
    'http://xxxymovies.com/videos/138669/ecstatic-orgasm-sofcore/': XXXY_PAGE,
    'https://gameclips.io/iAbdulelah/074a69a9-5faf-46aa-b93b-9909c1720325': XBOX_PAGE,
    'http://xvideos.com/video.ucuvbkfda4e/title': XVIDEOS_PAGE,
    'https://www.yapfiles.ru/get_player/?v=vMDE1NjcyNDUt0413': None,
    'https://www.yfanefa.com/record/2717': YFANEFA_PAGE,
    'https://news.yahoo.co.jp/articles/a70fe3a064f1cfec937e2252c7fc6c1ba3201c0e': YJP_PAGE,
    'https://disk.yandex.ru/i/abc123': YDISK_PAGE,
    'https://yandex.ru/video/preview/12345': YVIDEO_PREVIEW_PAGE,
    'https://zen.yandex.ru/media/id/606fd806cc13cb3c58c05cf5/vot-eto-focus-60c7c443da18892ebfe85ed7': ZEN_PAGE,
    'https://dzen.ru/channel1': ZEN_CHANNEL_PAGE,
    'https://yappy.media/video/47fea6d8586f48d1a0cf96a7342aabd2': YAPPY_PAGE,
    'https://areena.yle.fi/1-4371942': YLE_PAGE,
    'http://www.youjizz.com/videos/zeichentrick-1-2189178.html': YOUJIZZ_PAGE,
    'https://www.youporn.com/watch/505835': YOUPORN_PAGE,
    'https://www.youporn.com/category/popular-with-women/popular/': YOUPORN_LIST_P1,
    'https://www.youporn.com/collections/videos/33044251/': YOUPORN_COLLECTION,
    'https://zaiko.io/event/324868/stream/20571/20571': ZAIKO_STREAM_PAGE,
    'https://zaiko.io/player/123': ZAIKO_PLAYER_PAGE,
    'https://zaiko.io/event/324868': ZAIKO_EVENT_PAGE,
    'https://zaiko.io/account/eticket/TZjMwMzQ2Y2EzMXwyMDIzMDYwNzEyMTMyNXw1MDViOWU2Mw==': ZAIKO_ETICKET_PAGE,
    'https://www.zapiks.fr/ep2s3-bon-appetit-eh-be-viva.html': ZAPIKS_PAGE,
    'https://zeenews.india.com/hindi/india/video/test-slug/1402138': ZEENEWS_PAGE,
    'https://zenporn.com/video/15627016/desi-bhabi-ki-chudai': ZENPORN_PAGE,
    'https://www.zetland.dk/historie/sO9aq2MY-a81VP3BY-66e69': ZETLAND_PAGE,
    'https://ffgolf.zoom.us/rec/play/qhEhXbrxq1Zoucx8CMtHzq1Z_2YZRPVCqWK_K-2FkEGRsSLDeOX8Tu4P6jtjZcRry8QhIbvKZdtr4UNo.QcPn2debFskI9whJ': ZOOM_PAGE,
    'https://us02web.zoom.us/rec/share/hkUk5Zxcga0nkyNGhVCRfzkA2gX_mzgS3LpTxEEWJz9Y_QpIQ4mZFOUx7KZRZDQA.9LGQBdqmDAYgiZ_8': ZOOM_SHARE_PAGE,
    'https://us02web.zoom.us/rec/play/abc123': ZOOM_PAGE,
}


class FakeResponse:
    def __init__(self, text, url):
        self._io = io.BytesIO(text.encode('utf-8') if isinstance(text, str) else text)
        self.headers = {}
        self.url = url

    def read(self, n=-1):
        return self._io.read(n)

    def close(self):
        pass

    def geturl(self):
        return self.url


def fake_request(self, url_or_request, video_id, note=None, errnote=None,
                 fatal=True, data=None, headers=None, query=None, extensions=None,
                 **kwargs):
    if isinstance(url_or_request, str):
        url = url_or_request
    elif hasattr(url_or_request, 'get_full_url'):
        url = url_or_request.get_full_url()
    elif hasattr(url_or_request, 'url'):
        url = url_or_request.url
    else:
        url = getattr(url_or_request, 'full_url', str(url_or_request))
    if query:
        from urllib.parse import urlencode
        url = url + ('&' if '?' in url else '?') + urlencode(query, doseq=True)
    if os.environ.get('ORACLE_DEBUG'):
        print('REQ:', repr(url), 'DATA:', repr(data)[:300], file=sys.stderr)
    url = url.split('#', 1)[0]
    if url.startswith('https://mod-api.xinpianchang.com/mod/api/v2/media/vid123'):
        return FakeResponse(XPC_API, url)
    if url.startswith('https://cdn.example.com/xpc/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/xpc/manifest.mpd'):
        return FakeResponse(MPD, url)
    if url.startswith('https://cdn.example.com/xnxx/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/xv/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://m.ximalaya.com/tracks/12345.json'):
        return FakeResponse(XIMALAYA_TRACK, url)
    if url.startswith('https://www.ximalaya.com/revision/album/v1/getTracksList'):
        if 'pageNum=1' in url:
            return FakeResponse(XIMALAYA_ALBUM_P1, url)
        return FakeResponse(XIMALAYA_ALBUM_P2, url)
    if url.startswith('http://api.yapfiles.ru/load/vMDE1NjcyNDUt0413/'):
        return FakeResponse(YAPFILES_LOAD, url)
    if url.startswith('https://api.yapfiles.ru/playlist/123.json'):
        return FakeResponse(YAPFILES_PLAYLIST, url)
    if url.startswith('https://us.yahoo.com/caas/content/article'):
        return FakeResponse(YAHOO_CAAS, url)
    if url.startswith('https://video-api.yql.yahoo.com/v1/video/sapi/streams/f885cf7f-43d4-3450-9fac-46ac30ece521'):
        if 'format=webm' in url:
            return FakeResponse(YAHOO_STREAMS_WEBM, url)
        if 'format=mp4' in url:
            return FakeResponse(YAHOO_STREAMS_MP4, url)
        return FakeResponse(YAHOO_STREAMS_META, url)
    if url.startswith('https://feapi-yvpub.yahooapis.jp/v1/content/12345'):
        return FakeResponse(YJP_API, url)
    if url.startswith('https://cloud-api.yandex.net/v1/disk/public/resources/download'):
        return FakeResponse(YDISK_DL, url)
    if url.startswith('https://cdn.example.com/ydisk/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://frontend.vh.yandex.ru/graphql'):
        return FakeResponse(YVIDEO_GRAPHQL, url)
    if url.startswith('https://cdn.example.com/yvideo/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/yvideo/manifest.mpd'):
        return FakeResponse(MPD, url)
    if url.startswith('https://cdn.example.com/zen/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/zen/manifest.mpd'):
        return FakeResponse(MPD, url)
    if url.startswith('https://cdn.example.com/yjp/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://yappy.media/api/video/list/59a0c8c485e5410b9c43474bf4c6a373'):
        if 'page=1' in url:
            return FakeResponse(YAPPY_LIST_P1, url)
        return FakeResponse(YAPPY_LIST_P2, url)
    if url.startswith('https://player.api.yle.fi/v1/preview/1-4371942.json'):
        return FakeResponse(YLE_API, url)
    if url.startswith('https://cdn.example.com/yle/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/youjizz/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://api.younow.com/php/api/broadcast/info/curId=0/user=its_Kateee_'):
        return FakeResponse(YOUNOW_INFO, url)
    if url.startswith('https://cdn.younow.com/php/api/moment/profile/channelId=14629760'):
        if 'createdBefore=1490432000' in url:
            return FakeResponse(YOUNOW_MOMENTS_P2, url)
        return FakeResponse(YOUNOW_MOMENTS_P1, url)
    if url.startswith('https://cdn.younow.com/php/api/moment/fetch/id=20712117'):
        return FakeResponse(YOUNOW_MOMENT, url)
    if url.startswith('https://cdn.younow.com/php/api/moment/fetch/id=20712118'):
        return FakeResponse(YOUNOW_MOMENT2, url)
    if url.startswith('https://cdn.example.com/youporn/hls.json'):
        return FakeResponse(YOUPORN_HLS_JSON, url)
    if url.startswith('https://cdn.example.com/youporn/mp4.json'):
        return FakeResponse(YOUPORN_MP4_JSON, url)
    if url.startswith('https://cdn.example.com/youporn/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/youporn/720.m3u8'):
        return FakeResponse(M3U8_MEDIA, url)
    if url.startswith('https://www.youporn.com/category/popular-with-women/popular/?page=2'):
        return FakeResponse(YOUPORN_LIST_P2, url)
    if url.startswith('https://www.zetland.dk/historie/'):
        return FakeResponse(ZETLAND_PAGE, url)
    if url.startswith('https://www.zhihu.com/api/v4/zvideos/1342930761977176064'):
        return FakeResponse(ZHIHU_API, url)
    if '/nws/recording/1.0/play/info/file1' in url:
        return FakeResponse(ZOOM_INFO, url)
    if url.startswith('https://us02web.zoom.us/nws/recording/1.0/play/share-info/meet1'):
        return FakeResponse(ZOOM_SHARE_INFO, url)
    if url.startswith('https://us02web.zoom.us/nws/recording/1.0/play/info/abc123'):
        return FakeResponse(ZOOM_INFO, url)
    if url.startswith('https://zoomclips.zoom.us/nws/marvel/2.0/clips/share/6YEG4i_qS0eiT7UH9zPeYw'):
        return FakeResponse(ZOOM_CLIPS, url)
    if url.startswith('https://mstn.nv7s.com/api/json/video/86400/9000000/9563000/9563799.json'):
        return FakeResponse(ZENPORN_INFO, url)
    if url.startswith('https://mstn.nv7s.com/api/videofile.php'):
        return FakeResponse(ZENPORN_FILE, url)
    if url.startswith('https://player.zype.com/embed/5b400b834b32992a310622b9.json'):
        return FakeResponse(ZYPE_JSON, url)
    if url.startswith('https://cdn.example.com/zype/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.endswith('.mp4'):
        return FakeResponse('', url)
    if url in PAGES and PAGES[url] is not None:
        return FakeResponse(PAGES[url], url)
    if '.m3u8' in url:
        if 'index' in url:
            return FakeResponse(M3U8_MASTER, url)
        return FakeResponse(M3U8_MEDIA, url)
    if '.mpd' in url:
        return FakeResponse(MPD, url)
    if fatal:
        raise ExtractorError('no fixture: ' + url)
    return False


InfoExtractor._request_webpage = fake_request


def materialize(obj):
    import types
    if isinstance(obj, types.GeneratorType):
        return [materialize(x) for x in obj]
    if isinstance(obj, dict):
        return {k: materialize(v) for k, v in obj.items()}
    if isinstance(obj, (list, tuple)):
        return [materialize(x) for x in obj]
    return obj


def dump(obj):
    return json.dumps(materialize(obj), indent=1, sort_keys=True, default=str, ensure_ascii=False)


def get_ie(cls):
    from yt_dlp.extractor.xiaohongshu import XiaoHongShuIE
    from yt_dlp.extractor.xinpianchang import XinpianchangIE
    from yt_dlp.extractor.xminus import XMinusIE
    from yt_dlp.extractor.xnxx import XNXXIE
    from yt_dlp.extractor.xxxymovies import XXXYMoviesIE
    from yt_dlp.extractor.xboxclips import XboxClipsIE
    from yt_dlp.extractor.xvideos import XVideosIE, XVideosQuickiesIE
    from yt_dlp.extractor.ximalaya import XimalayaIE, XimalayaAlbumIE
    from yt_dlp.extractor.yapfiles import YapFilesIE
    from yt_dlp.extractor.yfanefa import YfanefaIE
    from yt_dlp.extractor.yahoo import YahooIE, YahooJapanNewsIE
    from yt_dlp.extractor.yandexdisk import YandexDiskIE
    from yt_dlp.extractor.yandexvideo import YandexVideoIE, YandexVideoPreviewIE, ZenYandexIE, ZenYandexChannelIE
    from yt_dlp.extractor.yappy import YappyIE, YappyProfileIE
    from yt_dlp.extractor.yle_areena import YleAreenaIE
    from yt_dlp.extractor.youjizz import YouJizzIE
    from yt_dlp.extractor.younow import YouNowLiveIE, YouNowChannelIE, YouNowMomentIE
    from yt_dlp.extractor.youporn import (YouPornIE, YouPornCategoryIE, YouPornChannelIE,
                                          YouPornCollectionIE, YouPornTagIE, YouPornStarIE,
                                          YouPornVideosIE)
    from yt_dlp.extractor.zaiko import ZaikoIE, ZaikoETicketIE
    from yt_dlp.extractor.zapiks import ZapiksIE
    from yt_dlp.extractor.zeenews import ZeeNewsIE
    from yt_dlp.extractor.zenporn import ZenPornIE
    from yt_dlp.extractor.zetland import ZetlandDKArticleIE
    from yt_dlp.extractor.zhihu import ZhihuIE
    from yt_dlp.extractor.zoom import ZoomIE, ZoomClipsIE
    from yt_dlp.extractor.zype import ZypeIE
    return {
        'xiaohongshu': (XiaoHongShuIE, 'https://www.xiaohongshu.com/explore/6411cf99000000001300b6d9'),
        'xinpianchang': (XinpianchangIE, 'https://www.xinpianchang.com/a11766551'),
        'xminus': (XMinusIE, 'http://x-minus.org/track/4542/test.html'),
        'xnxx': (XNXXIE, 'http://www.xnxx.com/video-55awb78/skyrim_test_video'),
        'xxxymovies': (XXXYMoviesIE, 'http://xxxymovies.com/videos/138669/ecstatic-orgasm-sofcore/'),
        'xboxclips': (XboxClipsIE, 'https://gameclips.io/iAbdulelah/074a69a9-5faf-46aa-b93b-9909c1720325'),
        'xvideos': (XVideosIE, 'http://xvideos.com/video.ucuvbkfda4e/title'),
        'xvideos_quickies': (XVideosQuickiesIE, 'https://www.xvideos.com/lili_love#quickies/a/ipdtikh1a4c'),
        'ximalaya': (XimalayaIE, 'https://www.ximalaya.com/sound/12345'),
        'ximalaya_album': (XimalayaAlbumIE, 'https://www.ximalaya.com/album/5534601'),
        'yapfiles': (YapFilesIE, 'https://www.yapfiles.ru/get_player/?v=vMDE1NjcyNDUt0413'),
        'yfanefa': (YfanefaIE, 'https://www.yfanefa.com/record/2717'),
        'yahoo': (YahooIE, 'https://news.yahoo.com/video/china-moses-crazy-blues-104538833.html'),
        'yahoo_japan': (YahooJapanNewsIE, 'https://news.yahoo.co.jp/articles/a70fe3a064f1cfec937e2252c7fc6c1ba3201c0e'),
        'yandexdisk': (YandexDiskIE, 'https://disk.yandex.ru/i/abc123'),
        'yandexvideo': (YandexVideoIE, 'https://yandex.ru/portal/video?stream_id=4dbb36ec4e0526d58f9f2dc8f0ecf374'),
        'yandexvideo_preview': (YandexVideoPreviewIE, 'https://yandex.ru/video/preview/12345'),
        'zenyandex': (ZenYandexIE, 'https://zen.yandex.ru/media/id/606fd806cc13cb3c58c05cf5/vot-eto-focus-60c7c443da18892ebfe85ed7'),
        'zenyandex_channel': (ZenYandexChannelIE, 'https://dzen.ru/channel1'),
        'yappy': (YappyIE, 'https://yappy.media/video/47fea6d8586f48d1a0cf96a7342aabd2'),
        'yappy_profile': (YappyProfileIE, 'https://yappy.media/profile/59a0c8c485e5410b9c43474bf4c6a373'),
        'yle': (YleAreenaIE, 'https://areena.yle.fi/1-4371942'),
        'youjizz': (YouJizzIE, 'http://www.youjizz.com/videos/zeichentrick-1-2189178.html'),
        'younow_live': (YouNowLiveIE, 'https://www.younow.com/its_Kateee_'),
        'younow_channel': (YouNowChannelIE, 'https://www.younow.com/its_Kateee_/channel'),
        'younow_moment': (YouNowMomentIE, 'https://www.younow.com/GABO/20712117/36319236/3b316doc/m'),
        'youporn': (YouPornIE, 'https://www.youporn.com/watch/505835/title'),
        'youporn_category': (YouPornCategoryIE, 'https://www.youporn.com/category/popular-with-women/popular/'),
        'youporn_collection': (YouPornCollectionIE, 'https://www.youporn.com/collections/videos/33044251/'),
        'zaiko': (ZaikoIE, 'https://zaiko.io/event/324868/stream/20571/20571'),
        'zaiko_eticket': (ZaikoETicketIE, 'https://zaiko.io/account/eticket/TZjMwMzQ2Y2EzMXwyMDIzMDYwNzEyMTMyNXw1MDViOWU2Mw=='),
        'zapiks': (ZapiksIE, 'https://www.zapiks.fr/ep2s3-bon-appetit-eh-be-viva.html'),
        'zeenews': (ZeeNewsIE, 'https://zeenews.india.com/hindi/india/video/test-slug/1402138'),
        'zenporn': (ZenPornIE, 'https://zenporn.com/video/15627016/desi-bhabi-ki-chudai'),
        'zetland': (ZetlandDKArticleIE, 'https://www.zetland.dk/historie/sO9aq2MY-a81VP3BY-66e69'),
        'zhihu': (ZhihuIE, 'https://www.zhihu.com/zvideo/1342930761977176064'),
        'zoom': (ZoomIE, 'https://ffgolf.zoom.us/rec/play/qhEhXbrxq1Zoucx8CMtHzq1Z_2YZRPVCqWK_K-2FkEGRsSLDeOX8Tu4P6jtjZcRry8QhIbvKZdtr4UNo.QcPn2debFskI9whJ'),
        'zoom_share': (ZoomIE, 'https://us02web.zoom.us/rec/share/hkUk5Zxcga0nkyNGhVCRfzkA2gX_mzgS3LpTxEEWJz9Y_QpIQ4mZFOUx7KZRZDQA.9LGQBdqmDAYgiZ_8'),
        'zoom_clips': (ZoomClipsIE, 'https://zoom.us/clips/share/6YEG4i_qS0eiT7UH9zPeYw'),
        'zype': (ZypeIE, 'https://player.zype.com/embed/5b400b834b32992a310622b9.js?api_key=test&autoplay=false'),
    }[cls]


def main():
    cases = sys.argv[1:] or None
    import inspect
    src = inspect.getsource(get_ie)
    keys = []
    for line in src.splitlines():
        if "': (" in line:
            keys.append(line.split("'")[1])
    for key in keys:
        if cases and key not in cases:
            continue
        cls, url = get_ie(key)
        ydl = FakeYDL()
        ie = cls(ydl)
        try:
            info = ie.extract(url)
        except Exception as e:
            print(f'=== {key}: ERROR {type(e).__name__}: {e}')
            continue
        print(f'=== {key} ===')
        print(dump(info))


if __name__ == '__main__':
    main()
