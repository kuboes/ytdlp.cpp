"""Oracle for the C++ group12 port: run Python yt-dlp's real extractors
on the same fixtures the C++ tests embed, and dump JSON.

Usage: python3 cpp/scripts/oracle_group12.py [case ...]
"""
import base64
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

SIBNET_PAGE = """<html><body><iframe src="//video.sibnet.ru/shell.php?videoid=1887072"></iframe></body></html>"""

def _viously_encode(obj):
    raw = base64.b64encode(json.dumps(obj).encode()).decode()
    std = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/='
    custom = 'VIOUSLYABCDEFGHJKMNPQRTWXZviouslyabcdefghjkmnpqrtwxz9876543210+/='
    return raw.translate(str.maketrans(std, custom))

VIOUSLY_PAGE = """<html><body><div class="viously-player" id="F_xQzS2jwb3"></div></body></html>"""
VIOUSLY_JSON = _viously_encode({"video": {"title": "Turbo du 07/09/2014 : Renault Twingo 3",
    "description": "Turbo description here", "duration": 3716,
    "iso_date": "2023-03-28T00:00:00", "category": {"name": "motors"}}})

CAMTASIA_PAGE = """<html><head><meta name="DC.title" content="Fenn-AA_PA_Radar_Course_Lecture_1c_Final"/></head><body>
<script>fo.addVariable("csConfigFile", "config.xml");</script></body></html>"""
CAMTASIA_XML = """<root><playlist><array><fileset><video1><uri>video1.flv</uri><duration>2235.90</duration></video1><pip><uri>video1_pip.flv</uri><duration>2235.93</duration></pip></fileset></array></playlist></root>"""

ELEMENTOR_PAGE = """<html><body>
<div class="elementor-widget-video" data-settings="{&quot;youtube_url&quot;: &quot;https://www.youtube.com/watch?v=KgzuxwuQwM4&quot;}"></div>
<div class="elementor-widget-video-playlist" data-settings="{&quot;tabs&quot;: [{&quot;_id&quot;: &quot;tab1&quot;, &quot;title&quot;: &quot;Tab One&quot;, &quot;youtube_url&quot;: &quot;https://www.youtube.com/watch?v=AAAAAAAAAAA&quot;, &quot;vimeo_url&quot;: &quot;https://vimeo.com/123456789&quot;, &quot;hosted_url&quot;: {&quot;url&quot;: &quot;https://cdn.example.com/el-hosted.mp4&quot;}}]}"></div>
</body></html>"""

IVIDEON_PAGE = """<html><head><meta name="name" content="Meta Camera Name"/></head><body>
<script>var config = {"ivTvAppOptions": {"currentCameraInfo": {"camera_name": "Kassa 2024-01-02 03:04", "misc": {"description": "Cashier camera description"}}}};</script></body></html>"""

SAITosan_SID = '96:0{"sid":"S1abc"}'
SAITOSAN_OK = '42{"ok": true}'
SAITOSAN_DATA = '42{"url": "https://cdn.example.com/sai/av.m3u8", "name": "Test Saitosan", "broadcast_user": {"name": "Test Saitosan"}}'

NETAPP_DETAIL = """{"sections": [{"type": "Player", "video": "1843620950167202073"}, {"type": "VideoDetail", "name": "Seamless storage for modern Kubernetes deployments", "description": "NetApp video description", "createdAt": "2025-09-18T10:00:00Z"}]}"""
NETAPP_COLLECTION = """{"name": "Featured sessions", "items": [{"brightcoveVideoId": "111", "name": "Collection Video One", "description": "First video", "createdAt": "2025-09-18T10:00:00Z"}, {"brightcoveVideoId": "222", "name": "Collection Video Two", "description": "Second video", "createdAt": "2025-09-19T10:00:00Z"}]}"""

FUNKER_PAGE = """<html><body><iframe src="https://rumble.com/embed/v5pv5f"></iframe>
<div class="video-desc-paragraph"><p>Funker description here</p>About the Author</div></body></html>"""

ISLAM_PAGE = """<html><head>
<meta property="og:title" content="Omar - Young Omar"/>
<meta property="og:description" content="Islam description here"/>
<meta property="og:image" content="https://cdn.example.com/islam.jpg"/>
</head><body><div data-poster="https://cdn.example.com/islam-poster.jpg?x=1" data-token="tok123" data-expiry="9999999999" data-key="key123"></div></body></html>"""
ISLAM_STREAM = """{"response": {"tokenization": {"url": "https://cdn.example.com/islam/token.json"}}}"""
ISLAM_TOKEN = """{"Streams": {"Adaptive": "https://cdn.example.com/islam/index.m3u8"}}"""

KELBY_PAGE = """<html><body><script>var x = {"playlist":"https:\\/\\/content.jwplatform.com\\/feeds\\/kelby.json"};</script></body></html>"""
KELBY_JSON = """{"title": "Mastering Selections in Photoshop", "description": "Kelby course description", "playlist": [{"mediaid": "MkiOnLqK", "title": "Trailer - Mastering Selections in Photoshop", "description": "Kelby trailer description", "image": "https://cdn.example.com/kelby.jpg", "pubdate": 1601568639, "duration": 90, "images": [{"src": "https://cdn.example.com/kelby-thumb.jpg", "width": 720}], "sources": [{"file": "https://cdn.example.com/kelby.m3u8", "type": "application/vnd.apple.mpegurl"}, {"file": "https://cdn.example.com/kelby-720.mp4", "type": "video/mp4", "label": "720p", "height": 720, "width": 1280}, {"file": "https://cdn.example.com/kelby-audio.mp4", "type": "audio/mp4", "label": "Audio"}], "tracks": [{"kind": "captions", "file": "https://cdn.example.com/kelby-en.vtt"}]}]}"""

MANGOMOLO_PAGE = """<html><body><form><input type="hidden" name="userid" value="168"/><input type="hidden" name="duration" value="300"/></form>
<script>var player = {file: "https://cdn.example.com/mango/playlist.m3u8"};</script></body></html>"""
MANGOMOLO_EMBED_PAGE = """<html><body><iframe src="https://player.mangomolo.com/v1/video?id=29431242&user_id=168"></iframe></body></html>"""

PANDA_META = """{"PlayList": {"hls": [{"url": "https://cdn.example.com/panda/index.m3u8"}]}, "media": {"title": "Panda Live Title", "startTime": "2024-01-02 03:04:05", "ivsThumbnail": "https://cdn.example.com/panda.jpg", "userNick": "PandaUser", "user": 1234, "likeCnt": 56}}"""

VIDLY_EMBED = """initCallback({"player": "vidlyplayer", "config": {"type": "video/mp4", "source": "https://cdn.example.com/vidly-sd.mp4", "source_hd": "https://cdn.example.com/vidly-hd.mp4"}})"""

WHYP_TRACK = {"id": 18337, "title": "Example Track", "slug": "example-track",
    "description": "Whyp track description", "duration": 135.63,
    "created_at": "2022-01-26T10:00:00Z", "artwork_url": "https://cdn.example.com/whyp.jpg",
    "audio_url": "https://cdn.example.com/whyp-audio.flac", "audio_size": 12345,
    "lossy_url": "https://cdn.example.com/whyp-lossy.mp3", "lossy_size": 111,
    "lossless_url": "https://cdn.example.com/whyp-lossless.flac", "lossless_size": 222}
def _devalue_flatten(obj):
    arr = []
    def add(v):
        if isinstance(v, dict):
            idx = len(arr); arr.append(None)
            arr[idx] = {k: add(x) for k, x in v.items()}
            return idx
        if isinstance(v, list):
            idx = len(arr); arr.append(None)
            arr[idx] = [add(x) for x in v]
            return idx
        idx = len(arr); arr.append(v); return idx
    assert add(obj) == 0
    return arr

WHYP_PAGE = '<html><body><script id="__NUXT_DATA__" type="application/json">' + json.dumps(_devalue_flatten(
    {"pinia": {"track": {"data": {"18337": WHYP_TRACK}}, "user": {"data": {"1": {"username": "Brad", "id": 1}}}}})) + '</script></body></html>'

def _b64url(b):
    return base64.urlsafe_b64encode(b).rstrip(b'=').decode()
CANAL_JWT = _b64url(b'{"alg":"HS256","typ":"JWT"}') + '.' + _b64url(json.dumps({"exp": 9999999999}).encode()) + '.sig'
CANAL_TOKEN = json.dumps({"access": CANAL_JWT})
CANAL_CONTENT = """{"name": "Lora del Rio (Sevilla)", "description": "Canal description here", "image": "https://cdn.example.com/canal.jpg", "duration": 123.4, "created_at": "2022-03-24T10:00:00Z", "tags": ["sevilla", "lora"]}"""
CANAL_RESOURCES = """{"results": [{"media_url": "https://cdn.example.com/canal/index.m3u8"}, {"media_url": "https://cdn.example.com/canal-direct.mp4"}]}"""

CTS_PAGE = """<html><head>
<meta name="description" content="CTS description here"/>
<meta name="title" content="CTS News Title"/>
<meta name="image" content="https://cdn.example.com/cts.jpg"/>
</head><body><form><input type="hidden" name="get_id" value="201501291578109"/></form>
<p>2015/01/29 12:00</p></body></html>"""
CTS_FEED = """{"source_url": "https://cdn.example.com/cts.mp4"}"""
CTS_YT_PAGE = """<html><head><meta name="title" content="CTS YT Title"/></head><body>
<iframe src="https://www.youtube.com/embed/OVbfO7d0_hQ"></iframe></body></html>"""

DAILYMAIL_PAGE = """<html><body><div data-opts='{"title": "DM Title Here", "descr": "DM description here", "poster": "https://cdn.example.com/dm.jpg", "plugins": {"sources": {"url": "https://cdn.example.com/dm-sources.json"}}}'></div></body></html>"""
DAILYMAIL_SOURCES = """{"renditions": [{"url": "https://cdn.example.com/dm-720.mp4", "encodingRate": 2500, "videoContainer": "MP4", "frameWidth": 1280, "frameHeight": 720, "videoCodec": "h264"}, {"url": "https://cdn.example.com/dm-hls.m3u8", "encodingRate": 1000, "videoContainer": "M2TS", "frameWidth": 640, "frameHeight": 360, "videoCodec": "h264"}]}"""

INA_PAGE = """<html><body><div asset-details-url="https://api.ina.fr/assets/I12055569"></div></body></html>"""
INA_API = """{"resourceUrl": "https://cdn.example.com/ina.mp4", "type": "video", "title": "Ina Title Here", "description": "Ina description here", "dateOfBroadcast": "2007-07-12", "duration": 123, "resourceThumbnail": "https://cdn.example.com/ina.jpg"}"""

LISTENNOTES_PAGE = """<html><head>
<meta property="og:description" content="36:55 - ListenNotes OG description here"/>
<meta property="og:title" content="OG ListenNotes Title"/>
</head><body><h1>H1 ListenNotes Title</h1>
<script id="original-content" type="application/json">{"audio": "https://cdn.example.com/ln.mp3", "data-title": "Tim O'Reilly on noticing", "nlp_entities": [{"name": "Tim O'Reilly"}, {"name": "Ross Dawson"}], "channel_url": "https://www.listennotes.com/podcasts/amplifying-cognition-ross-dawson-ed84wITivxF/", "channel_short_uuid": "ed84wITivxF", "uuid": "e1312583fa7b4e24acfbb5131050be00"}</script>
<div id="episode-play-button-toolbar" data-image="https://cdn.example.com/ln.jpg" data-channel-title="Amplifying Cognition" data-episode-uuid="e1312583fa7b4e24acfbb5131050be00"></div>
<div class="ln-text-p"><p>ListenNotes description here</p></div>
</body></html>"""

NOZ_PAGE = """<html><head><meta property="og:description" content="Noz description here"/></head><body>
<script src="https://cdn.example.com/videojs_123.js"></script></body></html>"""
NOZ_EDGE = """so.addVariable("config_url","http://example.com/x,https%3A%2F%2Fcdn.example.com%2Fnoz-config.xml");"""
NOZ_XML = """<root><title>Noz Title Here</title><article><thumbnail><url>https://cdn.example.com/noz.jpg</url></thumbnail><movie><file><duration>215</duration><qualities><qual><name>HD</name><id>1</id><height>720</height><width>1280</width><bitrate>2500000</bitrate><html_urls><video_url format="video/mp4">https://cdn.example.com/noz-720.mp4</video_url></html_urls></qual><qual><name>SD</name><id>2</id><height>360</height><width>640</width><bitrate>800000</bitrate><html_urls><video_url format="application/vnd.apple.mpegurl">https://cdn.example.com/noz.m3u8</video_url></html_urls></qual></qualities></file></movie></article></root>"""

TELE13_PAGE = """<html><head><meta name="description" content="Tele13 description here"/></head><body>
<script>jwplayer('player-vivo').setup({sources: [{file: "https://cdn.example.com/t13-sd.mp4", label: "SD"}, {file: "https://cdn.example.com/t13.m3u8", label: "HD"}], title: "Tele13 Title Here", image: "https://cdn.example.com/t13.jpg"})</script></body></html>"""

CAMFM_SHOW_PAGE = """<html><body><h1>Soul Mining</h1>
<img class="thumb-expand" src="/images/soul.jpg"/>
<div class="small-12 medium-8 cell"><p>CamFM show description here</p></div>
<a href="javascript:popup('/player/43336', 'listen')">Listen 1</a>
<a href="javascript:popup('/player/43337', 'listen')">Listen 2</a>
</body></html>"""
CAMFM_EP_PAGE = """<html><body>
<audio src="https://audio.camfm.co.uk/ep43336.mp3" type="audio/mpeg"></audio>
<div class="caption">AITAA: Am I the Agony Aunt?<span class="x"><i>y</i></span></div>
<div class="card-section"><b>Show</b><br/>Episode description here &gt;Aired at 19:00 Tue 16/05/2023&lt; <span class="label">Entertainment</span></div>
<div class="cover-art" style="background-image:url('https://cdn.example.com/camfm.jpg')"></div>
</body></html>"""

POLSAT_PREPLAY = """{"result": {"mediaItem": {"displayInfo": {"title": "Polsat Title Here", "ageGroup": "12"}, "playback": {"mediaSources": [{"id": "src1", "quality": "720p"}]}}}}"""
POLSAT_DRM = """{"result": {"url": "https://cdn.example.com/polsat-720.mp4"}}"""

SPORT5_PAGE = """<html><body><script>var x = "clipId=abc-123";</script></body></html>"""
SPORT5_XML = """<root><Title>Sport5 Title Here</Title><Description>Sport5 description here</Description><Duration>228</Duration><PosterLinks><PosterIMG width="640" height="360">https://cdn.example.com/sport5.jpg</PosterIMG></PosterLinks><Categories><Category name="Sports"/><Category name="Football"/></Categories><PlaybackLinks><FileURL bitrate="2500" width="1280" height="720">https://cdn.example.com/sport5-720.mp4</FileURL></PlaybackLinks></root>"""

LNK_API = """{"videoInfo": {"videoUrl": "https://cdn.example.com/lnk/index.m3u8", "videoFairplayUrl": null, "drm": false, "title": "LNK Title Here", "description": "LNK description here", "viewsCount": 1234, "duration": 233, "airDate": "2019-11-23", "posterImage": "poster.jpg", "episodeNumber": 13431, "programTitle": "Naujausi ziniu reportazai"}}"""

CRACKED_PAGE = """<html><head>
<meta property="og:title" content="Cracked Title Here"/>
<meta name="description" content="Cracked description here"/>
</head><body><script>var CK_vidSrc = "https://cdn.example.com/cracked_1280X720.mp4";</script>
<script type="application/ld+json">{"date": "2014-07-10T00:00:00-04:00"}</script>
<span class="views" id="viewCounts">1,234 Views</span><span id="commentCounts">56</span></body></html>"""
CRACKED_YT_PAGE = """<html><head><meta property="og:title" content="Cracked YT Title"/></head><body>
<iframe src="https://www.youtube.com/embed/EjI00A3rZD0"></iframe></body></html>"""

HRF_PAGE = """<html><head>
<meta property="og:title" content="HRF Title Here"/>
<meta name="description" content="HRF description here"/>
</head><body><time datetime="2020-08-26T10:00:00">26.08.2020</time>
<div data-hr-mediaplayer-loader='{"mediaCollection": {"streams": [{"media": [{"dummy": 1}, {"maxHResolutionPx": 720, "url": "https://cdn.example.com/hrf-720x480-25p-1000kbit.mp4"}, {"maxHResolutionPx": 1080, "url": "https://cdn.example.com/hrf-1080x720-25p-2500kbit.mp4"}]} ], "subTitles": [{"sources": [{"url": "https://cdn.example.com/hrf-de.vtt"}]}]}, "playerConfig": {"pluginData": {"trackingAti@all": {"richMedia": {"duration": 1654}}}}}'></div>
<script>var t = {"thumbnailUrl": "https://cdn.example.com/hrf.jpg"};</script></body></html>"""

FAZ_PAGE = """<html><head>
<meta property="og:title" content="FAZ Title Here"/>
<meta property="og:description" content="FAZ description here"/>
</head><body><div data-videojs-media='&lt;root&gt;&lt;ENCODINGS&gt;&lt;LOW&gt;&lt;FILENAME&gt;https://cdn.example.com/faz-low_640x360_500.mp4&lt;/FILENAME&gt;&lt;AVERAGEBITRATE&gt;500&lt;/AVERAGEBITRATE&gt;&lt;CODEC&gt;h264&lt;/CODEC&gt;&lt;/LOW&gt;&lt;HIGH&gt;&lt;FILENAME&gt;https://cdn.example.com/faz-high_1280x720_1500.mp4&lt;/FILENAME&gt;&lt;AVERAGEBITRATE&gt;1500&lt;/AVERAGEBITRATE&gt;&lt;CODEC&gt;h264&lt;/CODEC&gt;&lt;/HIGH&gt;&lt;/ENCODINGS&gt;&lt;STILL&gt;&lt;STILL_BIG&gt;https://cdn.example.com/faz.jpg&lt;/STILL_BIG&gt;&lt;/STILL&gt;&lt;DURATION&gt;123&lt;/DURATION&gt;&lt;/root&gt;'></div></body></html>"""

MBN_PAGE = """<html><body><script>var u = "https://www.mbn.co.kr/player/?content_cls_cd=20&content_id=1276155";</script></body></html>"""
MBN_API = """{"movie_list": [{"url": "https://cdn.example.com/mbn/playlist_pd1.m3u8"}], "movie_title": "MBN Title Here", "play_sec": 3891, "bcast_date": "2021.07.03", "movie_start_Img": "https://cdn.example.com/mbn.jpg", "prog_nm": "MBN Series Name", "ad_contentnumber": 19}"""

PARLER_API = """{"data": {"title": "Parler Title Here", "video": {"videoSrc": "https://cdn.example.com/parler.mp4", "thumbnailUrl": "https://cdn.example.com/parler.jpg"}, "body": "<p>Parler description here</p>", "date_created": "2022-08-06T10:00:00Z", "user": {"name": "Tulsi Gabbard", "username": "TulsiGabbard"}, "views": 100, "total_comments": 5, "echos": 2}}"""
PARLER_LINK_API = """{"data": {"link": "https://www.youtube.com/watch?v=r5vkSaz8PxQ"}}"""

LUMNI_PAGE = """<html><body><div data-factoryid="d2b9a4e5-a526-495b-866c-ab72737e3645"></div></body></html>"""

HUFFPOST_API = """{"data": {"title": "HuffPost Title Here", "running_time": "25:49", "schedule": {"starts_at": "2014-01-24T10:00:00Z"}, "description": "HuffPost description here", "images": {"small": "https://cdn.example.com/hp-320x180.jpg", "large": "https://cdn.example.com/hp-640x360.jpg", "bad": "https://cdn.example.com/hp.jpg"}, "sources": {"live": {"hls": "https://cdn.example.com/hp/index.m3u8", "mp4": "https://cdn.example.com/hp.mp4"}, "live_again": {}}}}"""

RTVS_PAGE = """<html><body><iframe id="player_rtvs_63118" src="https://www.stvr.sk/embed/63118"></iframe></body></html>"""
RTVS_IFRAME = """<html><body><script>var url = "//www.stvr.sk/json/63118?" + ruurl;</script></body></html>"""
RTVS_JSON = """{"playlist": [{"title": "RTVS Title Here", "description": "RTVS description here", "length": "1:23:06", "image": "https://cdn.example.com/rtvs.jpg", "datetime_create": "2015-04-09T10:00:00Z", "sources": [{"type": "application/x-mpegURL", "src": "https://cdn.example.com/rtvs/index.m3u8"}]}]}"""

STV_PAGE = """<html><body><script id="__NEXT_DATA__" type="application/json">{"props": {"initialReduxState": {"playerApiCache": {"/episodes/4125": {"results": {"video": {"id": 5333973339001, "length": 123456}, "summary": "STV description here", "views": 42, "programme": {"name": "Programme Name", "shortName": "Prog"}, "_subtitles": {"webvtt": "https://cdn.example.com/stv-en.vtt"}}}}}, "pageProps": {}}}</script></body></html>"""

PAGES = {
    'https://example.com/sibnet-page': SIBNET_PAGE,
    'https://example.com/viously-page': VIOUSLY_PAGE,
    'https://example.com/camtasia-page': CAMTASIA_PAGE,
    'https://example.com/config.xml': CAMTASIA_XML,
    'https://example.com/elementor-page': ELEMENTOR_PAGE,
    'https://www.ivideon.com/tv/camera/100-916ca13b5c4ad9f564266424a026386d/0/': IVIDEON_PAGE,
    'https://funker530.com/video/azov-patrol-caught-in-open-under-automatic-grenade-launcher-fire/': FUNKER_PAGE,
    'https://player.mangomolo.com/v1/live?channelid=MTIzNDU%3D': MANGOMOLO_PAGE,
    'https://media.netapp.com/video-detail/da25fc01-82ad-5284-95bc-26920200a222/seamless-storage-for-modern-kubernetes-deployments': None,
    'https://watch.islamchannel.tv/watch/38604310': ISLAM_PAGE,
    'https://members.kelbyone.com/course/glyn-dewis-mastering-selections/': KELBY_PAGE,
    'https://player.mangomolo.com/v1/video?id=29431242&user_id=168&signature=x': MANGOMOLO_PAGE,
    'https://example.com/mangomolo-embed': MANGOMOLO_EMBED_PAGE,
    'https://www.whyp.it/tracks/18337/home-page-example-track-b4kq7': WHYP_PAGE,
    'http://news.cts.com.tw/cts/international/201501/201501291578109.html': CTS_PAGE,
    'http://news.cts.com.tw/cts/money/201501/201501291578003.html': CTS_YT_PAGE,
    'http://www.dailymail.co.uk/video/tvshowbiz/video-1295863/test.html': DAILYMAIL_PAGE,
    'https://www.ina.fr/video/I12055569/francois-hollande-je-crois-que-c-est-clair-video.html': INA_PAGE,
    'https://www.listennotes.com/podcasts/thriving-on-overload/tim-oreilly-on-noticing-KrDgvNb_u1n/': LISTENNOTES_PAGE,
    'http://www.noz.de/video/25151/32-test': NOZ_PAGE,
    'https://cdn.example.com/videojs_123.js': NOZ_EDGE,
    'http://www.t13.cl/videos/actualidad/el-circulo-de-hierro-de-michelle-bachelet-en-su-regreso-a-la-moneda': TELE13_PAGE,
    'https://camfm.co.uk/shows/soul-mining/': CAMFM_SHOW_PAGE,
    'https://camfm.co.uk/player/43336': CAMFM_EP_PAGE,
    'http://vod.sport5.co.il/?Vc=147&Vi=176331&Page=1': SPORT5_PAGE,
    'https://www.cracked.com/video_19070_if-animal-actors-got-e21-true-hollywood-stories.html': CRACKED_PAGE,
    'https://www.cracked.com/video_19006_4-plot-holes-you-didnt-notice-in-your-favorite-movies.html': CRACKED_YT_PAGE,
    'https://www.hessenschau.de/tv-sendung/hessenschau-vom-26082020,video-130546.html': HRF_PAGE,
    'http://www.faz.net/multimedia/videos/stockholm-chemie-nobelpreis-fuer-drei-amerikanische-forscher-12610585.html': FAZ_PAGE,
    'https://www.mbn.co.kr/vod/programContents/previewlist/861/5433/1276155': MBN_PAGE,
    'https://www.lumni.fr/video/l-homme-et-son-environnement-dans-la-revolution-industrielle': LUMNI_PAGE,
    'https://www.stvr.sk/televizia/archiv/8249/63118': RTVS_PAGE,
    'https://www.stvr.sk/embed/63118': RTVS_IFRAME,
    'https://player.stv.tv/episode/4125/jennifer-saunders-memory-lane': STV_PAGE,
}

_sai_count = [0]


class FakeResponse:
    def __init__(self, text, url):
        self._io = io.BytesIO(text.encode('utf-8'))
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
    body = data.decode('utf-8') if isinstance(data, (bytes, bytearray)) else (data or '')
    if url.startswith('http://hankachi.saitosan-api.net:8002/socket.io/'):
        if 'sid=' not in url:
            return FakeResponse(SAITosan_SID, url)
        _sai_count[0] += 1
        n = _sai_count[0]
        if n == 3:
            return FakeResponse(SAITOSAN_OK, url)
        if n == 5:
            return FakeResponse(SAITOSAN_DATA, url)
        return FakeResponse('', url)
    if url.startswith('https://www.viously.com/export/json/'):
        return FakeResponse(VIOUSLY_JSON, url)
    if url.startswith('https://api.media.netapp.com/client/detail/'):
        return FakeResponse(NETAPP_DETAIL, url)
    if url.startswith('https://api.media.netapp.com/client/collection/'):
        return FakeResponse(NETAPP_COLLECTION, url)
    if url.startswith('https://v2-streams-elb.simplestreamcdn.com/api/show/stream/'):
        return FakeResponse(ISLAM_STREAM, url)
    if url.startswith('https://cdn.example.com/islam/token.json'):
        return FakeResponse(ISLAM_TOKEN, url)
    if url.startswith('https://content.jwplatform.com/feeds/kelby.json'):
        return FakeResponse(KELBY_JSON, url)
    if url.startswith('https://api.pandalive.co.kr/v1/live/play'):
        return FakeResponse(PANDA_META, url)
    if url.startswith('https://vid.ly/2i3o9j/embed'):
        return FakeResponse(VIDLY_EMBED, url)
    if url.startswith('https://api-rtva.interactvty.com/jwt/token/'):
        return FakeResponse(CANAL_TOKEN, url)
    if url.startswith('https://api-rtva.interactvty.com/api/2.0/contents/content/'):
        return FakeResponse(CANAL_CONTENT, url)
    if url.startswith('https://api-rtva.interactvty.com/api/2.0/contents/content_resources/'):
        return FakeResponse(CANAL_RESOURCES, url)
    if url.startswith('http://news.cts.com.tw/action/test_mp4feed.php'):
        return FakeResponse(CTS_FEED, url)
    if url.startswith('https://cdn.example.com/dm-sources.json'):
        return FakeResponse(DAILYMAIL_SOURCES, url)
    if url.startswith('https://api.ina.fr/assets/I12055569.json'):
        return FakeResponse(INA_API, url)
    if url.startswith('https://cdn.example.com/noz-config.xml'):
        return FakeResponse(NOZ_XML, url)
    if url.startswith('https://b2c-mobile.redefine.pl/rpc/navigation/'):
        return FakeResponse(POLSAT_PREPLAY, url)
    if url.startswith('https://b2c-mobile.redefine.pl/rpc/drm/'):
        return FakeResponse(POLSAT_DRM, url)
    if url.startswith('http://sport5-metadata-rr-d.nsacdn.com/vod/vod/abc-123/HDS/metadata.xml'):
        return FakeResponse(SPORT5_XML, url)
    if url.startswith('https://lnk.lt/api/video/video-config/'):
        return FakeResponse(LNK_API, url)
    if url.startswith('http://embed.live.huffingtonpost.com/api/segments/'):
        return FakeResponse(HUFFPOST_API, url)
    if url.startswith('https://www.stvr.sk/json/63118'):
        return FakeResponse(RTVS_JSON, url)
    if url.startswith('https://www.mbn.co.kr/player/mbnVodPlayer_2020.mbn'):
        return FakeResponse(MBN_API, url)
    if url.startswith('https://www.mbn.co.kr/player/mbnStreamAuth_new_vod.mbn'):
        return FakeResponse('https://cdn.example.com/mbn/manifest.m3u8', url)
    if url.startswith('https://api.parler.com/v0/public/parleys/df79fdba-07cc-48fe-b085-3293897520d7'):
        return FakeResponse(PARLER_API, url)
    if url.startswith('https://api.parler.com/v0/public/parleys/aaaaaaaa-1111-2222-3333-444444444444'):
        return FakeResponse(PARLER_LINK_API, url)
    if url in PAGES and PAGES[url] is not None:
        return FakeResponse(PAGES[url], url)
    if '.m3u8' in url:
        if 'high.m3u8' in url or url.endswith('.m3u8'):
            return FakeResponse(M3U8_MASTER if 'index' in url or 'auto_hd' in url or 'fifa' in url else M3U8_MEDIA, url)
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
    from yt_dlp.extractor.sibnet import SibnetEmbedIE
    from yt_dlp.extractor.viously import ViouslyIE
    from yt_dlp.extractor.camtasia import CamtasiaEmbedIE
    from yt_dlp.extractor.elementorembed import ElementorEmbedIE
    from yt_dlp.extractor.ivideon import IvideonIE
    from yt_dlp.extractor.saitosan import SaitosanIE
    from yt_dlp.extractor.netapp import NetAppVideoIE, NetAppCollectionIE
    from yt_dlp.extractor.funker530 import Funker530IE
    from yt_dlp.extractor.islamchannel import IslamChannelIE, IslamChannelSeriesIE
    from yt_dlp.extractor.kelbyone import KelbyOneIE
    from yt_dlp.extractor.mangomolo import MangomoloVideoIE, MangomoloLiveIE
    from yt_dlp.extractor.pandatv import PandaTvIE
    from yt_dlp.extractor.vidly import VidlyIE
    from yt_dlp.extractor.whyp import WhypIE
    from yt_dlp.extractor.canalsurmas import CanalsurmasIE
    from yt_dlp.extractor.ctsnews import CtsNewsIE
    from yt_dlp.extractor.dailymail import DailyMailIE
    from yt_dlp.extractor.ina import InaIE
    from yt_dlp.extractor.listennotes import ListenNotesIE
    from yt_dlp.extractor.noz import NozIE
    from yt_dlp.extractor.tele13 import Tele13IE
    from yt_dlp.extractor.camfm import CamFMShowIE, CamFMEpisodeIE
    from yt_dlp.extractor.polsatgo import PolsatGoIE
    from yt_dlp.extractor.sport5 import Sport5IE
    from yt_dlp.extractor.lnk import LnkIE
    from yt_dlp.extractor.cracked import CrackedIE
    from yt_dlp.extractor.hrfensehen import HRFernsehenIE
    from yt_dlp.extractor.faz import FazIE
    from yt_dlp.extractor.mbn import MBNIE
    from yt_dlp.extractor.parler import ParlerIE
    from yt_dlp.extractor.lumni import LumniIE
    from yt_dlp.extractor.huffpost import HuffPostIE
    from yt_dlp.extractor.rtvs import RTVSIE
    from yt_dlp.extractor.stv import STVPlayerIE
    return {
        'sibnet': (SibnetEmbedIE, 'https://example.com/sibnet-page'),
        'viously': (ViouslyIE, 'https://example.com/viously-page'),
        'camtasia': (CamtasiaEmbedIE, 'https://example.com/camtasia-page'),
        'elementor': (ElementorEmbedIE, 'https://example.com/elementor-page'),
        'ivideon': (IvideonIE, 'https://www.ivideon.com/tv/camera/100-916ca13b5c4ad9f564266424a026386d/0/'),
        'saitosan': (SaitosanIE, 'http://www.saitosan.net/bview.html?id=10031846'),
        'netapp_video': (NetAppVideoIE, 'https://media.netapp.com/video-detail/da25fc01-82ad-5284-95bc-26920200a222/seamless-storage-for-modern-kubernetes-deployments'),
        'netapp_collection': (NetAppCollectionIE, 'https://media.netapp.com/collection/9820e190-f2a6-47ac-9c0a-98e5e64234a4'),
        'funker530': (Funker530IE, 'https://funker530.com/video/azov-patrol-caught-in-open-under-automatic-grenade-launcher-fire/'),
        'islamchannel': (IslamChannelIE, 'https://watch.islamchannel.tv/watch/38604310'),
        'kelbyone': (KelbyOneIE, 'https://members.kelbyone.com/course/glyn-dewis-mastering-selections/'),
        'mangomolo_video': (MangomoloVideoIE, 'https://player.mangomolo.com/v1/video?id=29431242&user_id=168&signature=x'),
        'mangomolo_live': (MangomoloLiveIE, 'https://player.mangomolo.com/v1/live?channelid=MTIzNDU%3D'),
        'mangomolo_embed': (MangomoloVideoIE, 'https://example.com/mangomolo-embed'),
        'pandatv': (PandaTvIE, 'https://www.pandalive.co.kr/play/bebenim'),
        'vidly': (VidlyIE, 'https://vid.ly/2i3o9j/embed'),
        'whyp': (WhypIE, 'https://www.whyp.it/tracks/18337/home-page-example-track-b4kq7'),
        'canalsurmas': (CanalsurmasIE, 'https://www.canalsurmas.es/videos/44006-el-gran-queo-1-lora-del-rio-sevilla-20072014'),
        'ctsnews': (CtsNewsIE, 'http://news.cts.com.tw/cts/international/201501/201501291578109.html'),
        'ctsnews_yt': (CtsNewsIE, 'http://news.cts.com.tw/cts/money/201501/201501291578003.html'),
        'dailymail': (DailyMailIE, 'http://www.dailymail.co.uk/video/tvshowbiz/video-1295863/test.html'),
        'ina': (InaIE, 'https://www.ina.fr/video/I12055569/francois-hollande-je-crois-que-c-est-clair-video.html'),
        'listennotes': (ListenNotesIE, 'https://www.listennotes.com/podcasts/thriving-on-overload/tim-oreilly-on-noticing-KrDgvNb_u1n/'),
        'noz': (NozIE, 'http://www.noz.de/video/25151/32-test'),
        'tele13': (Tele13IE, 'http://www.t13.cl/videos/actualidad/el-circulo-de-hierro-de-michelle-bachelet-en-su-regreso-a-la-moneda'),
        'camfm_show': (CamFMShowIE, 'https://camfm.co.uk/shows/soul-mining/'),
        'camfm_episode': (CamFMEpisodeIE, 'https://camfm.co.uk/player/43336'),
        'polsatgo': (PolsatGoIE, 'https://polsatgo.pl/wideo/seriale/swiat-wedlug-kiepskich/5024045/sezon-1/5028300/swiat-wedlug-kiepskich-odcinek-88/4121'),
        'sport5': (Sport5IE, 'http://vod.sport5.co.il/?Vc=147&Vi=176331&Page=1'),
        'lnk': (LnkIE, 'https://lnk.lt/zinios/79791'),
        'cracked': (CrackedIE, 'https://www.cracked.com/video_19070_if-animal-actors-got-e21-true-hollywood-stories.html'),
        'cracked_yt': (CrackedIE, 'https://www.cracked.com/video_19006_4-plot-holes-you-didnt-notice-in-your-favorite-movies.html'),
        'hrfensehen': (HRFernsehenIE, 'https://www.hessenschau.de/tv-sendung/hessenschau-vom-26082020,video-130546.html'),
        'faz': (FazIE, 'http://www.faz.net/multimedia/videos/stockholm-chemie-nobelpreis-fuer-drei-amerikanische-forscher-12610585.html'),
        'mbn': (MBNIE, 'https://www.mbn.co.kr/vod/programContents/previewlist/861/5433/1276155'),
        'parler': (ParlerIE, 'https://parler.com/feed/df79fdba-07cc-48fe-b085-3293897520d7'),
        'parler_link': (ParlerIE, 'https://parler.com/feed/aaaaaaaa-1111-2222-3333-444444444444'),
        'lumni': (LumniIE, 'https://www.lumni.fr/video/l-homme-et-son-environnement-dans-la-revolution-industrielle'),
        'huffpost': (HuffPostIE, 'http://live.huffingtonpost.com/r/segment/legalese-it/52dd3e4b02a7602131000677'),
        'rtvs': (RTVSIE, 'https://www.stvr.sk/televizia/archiv/8249/63118'),
        'stv': (STVPlayerIE, 'https://player.stv.tv/episode/4125/jennifer-saunders-memory-lane'),
    }[cls]

EMBED_PAGES = {
    'sibnet': SIBNET_PAGE,
    'viously': VIOUSLY_PAGE,
    'camtasia': CAMTASIA_PAGE,
    'elementor': ELEMENTOR_PAGE,
    'mangomolo_embed': MANGOMOLO_EMBED_PAGE,
}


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
            if key in EMBED_PAGES:
                info = ie._extract_from_webpage(url, EMBED_PAGES[key])
            else:
                info = ie.extract(url)
        except Exception as e:
            print(f'=== {key}: ERROR {type(e).__name__}: {e}')
            continue
        print(f'=== {key} ===')
        print(dump(info))


if __name__ == '__main__':
    main()
