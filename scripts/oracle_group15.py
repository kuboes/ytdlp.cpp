"""Oracle for the C++ group15 port: run Python yt-dlp's real extractors
on the same fixtures the C++ tests embed, and dump JSON.

Usage: python3 cpp/scripts/oracle_group15.py [case ...]
"""
import base64
import io
import json
import os
import sys
import urllib.parse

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

VIDLII_PAGE = """<html><head><title>Vidlii is against me - VidLii</title>
<meta name="description" content="Vidlii description here">
<meta name="twitter:image" content="https://www.vidlii.com/usfi/thmp/tJluaH4BJ3v.jpg">
<meta itemprop="datePublished" content="2017-11-07">
<meta property="video:duration" content="212">
</head><body>
<h1>Vidlii is against me</h1>
<script>var player = {src: 'https://cdn.example.com/vidlii-720.mp4', img: 'https://cdn.example.com/vidlii-thumb.jpg', src: 'https://cdn.example.com/vidlii-360.mp4', duration: 212, rating: 4.5};</script>
<div class="wt_person"><a href="/user/APPle5auc31995">APPle5auc31995</a></div>
<div id="des_text">Vidlii description here</div>
<strong>1,234</strong> views
<span id="cmt_num">56</span>
<div>Category :</div><div><a href="/results?q=news">News &amp; Politics</a></div>
<a href="/results?q=Vidlii">Vidlii</a>
<a href="/results?q=Jan">Jan</a>
</body></html>"""



VIQEO_PAGE = """<html><body><script>
SLOT_DATA = {"mediaFiles": [{"url": "https://cdn.example.com/viqeo-720.mp4", "type": "video/mp4", "quality": "720p", "width": 1280, "height": 720, "fps": 30}, {"url": "https://cdn.example.com/viqeo-thumb.jpg", "type": "image/jpeg", "quality": "thumb"}], "duration": 76};
</script></body></html>"""

VISIR_PAGE = """<html><head><title>Visir video</title></head><body>
<div class="article-item__date">21. jan&uacute;ar 2026</div>
<div class="article-item press-ads"><div class="-large">Visir description here</div><span class="article-item__viewcount">1234</span></div>
<script>App.Player.Init({"File": "abc123/index.m3u8", "Title": "Sveppi og Siggi", "Categoryname": "island-i-dag", "MediaDuration": 792, "Image": "https://www.visir.is/thumb.jpg"});</script>
</body></html>"""


VIDYARD_PLAYER = """{"payload": {"playerUuid": "player-uuid-1", "name": "Homepage Video", "chapters": [{"facadeUuid": "oTDMPlUv--51Th455G5u7Q", "videoId": 50347, "name": "Homepage Video", "description": "Look I changed the description.", "milliseconds": 99000, "sources": {"hls": [{"profile": "auto", "url": "https://cdn.example.com/vidyard/index.m3u8"}], "mp4": [{"url": "https://cdn.example.com/vidyard-720.mp4", "mimeType": "video/mp4", "profile": "720p"}]}, "captions": [{"vttUrl": "https://cdn.example.com/vidyard-en.vtt", "language": "en", "name": "English"}], "thumbnailUrls": {"small": {"url": "https://cdn.vidyard.com/thumbnails/50347/small.jpg"}, "normal": {"url": "https://cdn.vidyard.com/thumbnails/50347/normal.jpg"}}, "tags": [{"name": "these"}, {"name": "are"}, {"name": "all"}, {"name": "tags"}]}]}}"""

VIDYARD_META = """{"name": "Homepage Video", "seconds": 99, "thumbnailUrl": "https://cdn.vidyard.com/thumbnails/50347/meta.jpg", "videoSections": [{"title": "Adding new chapters", "milliseconds": 0}, {"title": "Previewing", "milliseconds": 74000}]}"""

VIDYARD_PLAYLIST_PLAYER = """{"payload": {"playerUuid": "playlist-uuid-1", "name": "PLAYLIST - Palm Beach", "chapters": [{"facadeUuid": "chap1id12345678901234", "videoId": 41974005, "name": "Install Palm Beach (Video 1 of 6)", "milliseconds": 258666, "sources": {"mp4": [{"url": "https://cdn.example.com/vidyard-chap1.mp4", "mimeType": "video/mp4", "profile": "720p"}]}, "thumbnailUrls": {"small": {"url": "https://cdn.vidyard.com/thumbnails/41974005/small.jpg"}}}, {"facadeUuid": "chap2id12345678901234", "videoId": 5861113, "name": "Install Palm Beach (Video 2 of 6)", "milliseconds": 167858, "sources": {"mp4": [{"url": "https://cdn.example.com/vidyard-chap2.mp4", "mimeType": "video/mp4", "profile": "360p"}]}, "thumbnailUrls": {"small": {"url": "https://cdn.vidyard.com/thumbnails/5861113/small.jpg"}}} ]}}"""

VIEWLIFT_STATUS = """{"video": {"gist": {"title": "#whilewewatch", "description": "While we watch desc", "videoImageUrl": "https://cdn.example.com/viewlift.jpg", "runtime": 3600, "publishDate": 1334350096000}, "streamingInfo": {"videoAssets": {"hls": "https://cdn.example.com/viewlift/index.m3u8", "mpeg": [{"url": "https://cdn.example.com/viewlift-480.mp4", "bitrate": 800, "renditionValue": "480p", "codec": "avc1"}]}}, "parentalRating": "TV-14", "contentDetails": {"closedCaptions": [{"url": "https://cdn.example.com/viewlift-en.vtt", "language": "en"}]}, "categories": [{"title": "Documentary"}], "tags": [{"title": "tag1"}]}}"""

VIEWLIFT_MODULES = """{"modules": [{"moduleType": "VideoDetailModule", "contentData": [{"gist": {"id": "74849a00-85a9-11e1-9660-123139220831"}}]}]}"""

VIIDEA_PAGE = """<html><body><script>
var x = {cfg: {"obj_id": 20171, "livepipe": "//videolectures.net", "videos": [1]}, onReady: function() {}};
</script></body></html>"""

VIIDEA_LECTURE = """{"lecture": [{"title": "Automatics, robotics and biocybernetics", "time": "2013-06-27T10:00:00", "description_wiki": "Viidea description here", "thumb": "https://cdn.example.com/viidea.jpg", "type": "lecture"}]}"""

VIIDEA_SMIL = """<smil><head><meta name="title" content="Automatics, robotics and biocybernetics"/></head><body><switch dur="565"><video src="https://cdn.example.com/viidea-720.mp4" width="1280" height="720" system-bitrate="2500000"/><video src="https://cdn.example.com/viidea-360.mp4" width="640" height="360" system-bitrate="800000"/></switch></body></smil>"""

VOICY_ARTICLE_LIST = """{"Status": 0, "Value": {"PlaylistId": 122754, "PlaylistName": "声日記プレイリスト", "SpeakerName": "ちょまど", "SpeakerId": 7339, "ChannelName": "ゆるふわ日常ラジオ", "ChannelId": 1253, "Published": "2021-01-21", "VoiceData": [{"ArticleId": 122754, "ArticleTitle": "1/21声日記", "MediaName": "Voice desc", "VoiceHlsFile": "https://cdn.example.com/voicy.m3u8", "VoiceFile": "https://cdn.example.com/voicy.mp3"}]}}"""

VOICY_PROGRAM_PAGE1 = """{"Status": 0, "Value": {"PlaylistData": [{"PlaylistId": 111, "PlaylistName": "P1", "SpeakerName": "ちょまど", "SpeakerId": 7339, "ChannelName": "ゆるふわ日常ラジオ", "ChannelId": 1253, "Published": "2021-01-21", "PlayCount": 5, "VoiceData": []}, {"PlaylistId": 222, "PlaylistName": "P2", "SpeakerName": "ちょまど", "SpeakerId": 7339, "ChannelName": "ゆるふわ日常ラジオ", "ChannelId": 1253, "Published": "2021-01-20", "PlayCount": 3, "VoiceData": []}]}}"""

VOICY_PROGRAM_PAGE2 = """{"Status": 0, "Value": {"PlaylistData": []}}"""

VOLEJ_MATCH = """{"videos": [{"qualities": [{"cloud_front_path": "https://cdn.example.com/volej-1080.mp4", "quality": 6000, "id": "q1080"}, {"cloud_front_path": "https://cdn.example.com/volej-720.mp4", "quality": 2400, "id": "q720"}]}], "competition_name": "ZLATÁ EVROPSKÁ VOLEJBALOVÁ LIGA", "season": "2023-2024", "match_time": "2024-06-16T12:00:00", "category": {"title": "ženy"}, "poster": "https://cdn.example.com/volej.jpg", "teams": [{"shortcut": "SWE"}, {"shortcut": "CZE"}]}"""

VOLEJ_TEAM = """{"title": "VK Jihostroj České Budějovice"}"""

VOLEJ_CLUB_PAGE = """{"meta": {"pageCount": 1}, "data": [{"id": 270579}, {"id": 270580}]}"""

VOLEJ_CATEGORIES = """[{"slug": "chance-cesky-pohar", "id": 42, "title": "Chance Český pohár"}, {"slug": "other", "id": 43, "title": "Other"}]"""

VOLEJ_CAT_PAGE = """{"meta": {"pageCount": 1}, "data": [{"id": 487520}]}"""

VOX_VOLUME_PAGE = """<html><body><script>
setup = {"player_setup": {"title": "Volume Title", "video": {"title_short": "Short", "description_long": "Volume description here", "formatted_metadata": {"thumbnail": "https://cdn.example.com/vox-thumb.jpg", "video_publish_date": "2015-09-15T00:00:00Z"}}}, "embed_assets": {"chorus": {"hls_url": "https://cdn.example.com/vox/index.m3u8", "mp4_url": "https://cdn.example.com/vox-1500k.mp4", "duration": 285}}};
</script></body></html>"""

VOX_PAGE = """<html><head><meta property="og:title" content="Vox page title"><meta property="og:description" content="Vox page desc"></head><body>
<script>Chorus.VideoContext.addVideo([{"provider_video_id": "22986359b", "provider_video_type": "volume", "title": "Mississippi laws", "description": "Mississippi desc"}]);</script>
<div data-volume-uuid="a1b2c3d4e"></div>
</body></html>"""

VRSQUARE_PAGE = """<html><head>
<meta property="og:title" content="そこ曲がったら、櫻坂？ ７年間お疲れ様！菅井友香の卒業を祝う会！前半 2022年11月6日放送分">
<meta name="description" content="VrSquare description here">
<meta property="og:image" content="https://media.livr.jp/vod/img/thumb.jpg">
</head><body>
<div class="layout-product-data-time">25:15</div>
<a class="search-tag">タグ1</a><a class="search-tag">タグ2</a>
</body></html>"""

VRSQUARE_STATUS = """{"result_code": "00000"}"""

VRSQUARE_PLAY_URL = """{"urls": [{"url": "https://cdn.example.com/vrsquare/index.m3u8"}]}"""

VRSQUARE_CHANNEL_PAGE = """<html><head><meta property="og:title" content="AKB48＋チャンネル"></head><body></body></html>"""

VRSQUARE_CHANNEL_PAGE1 = """{"contents_render_list": ["<div class=\\"video\\" data-url=\\"/contents/P470896661\\"></div><div class=\\"video\\" data-url=\\"/contents/P589523973\\"></div>"], "has_next": true}"""

VRSQUARE_CHANNEL_PAGE2 = """{"contents_render_list": ["<div class=\\"video\\" data-url=\\"/contents/P316939908\\"></div>"], "has_next": false}"""

VRSQUARE_SEARCH_PAGE1 = """{"contents_render_list": ["<div class=\\"video\\" data-url=\\"/contents/P470896661\\"></div>"], "has_next": false}"""

VRSQUARE_SECTION_PAGE = """<html><head><meta property="og:title" content="そこ曲がったら、櫻坂？VR"></head><body>
<div class="video" data-url="/contents/P470896661"></div>
<div class="video" data-url="/contents/P589523973"></div>
</body></html>"""

VTVGO_PAGE = """<html><head><meta property="og:title" content="Bếp VTV | Vịt chao riềng | Số 24"><meta property="og:description" content="VTVGo description here"><meta property="og:image" content="https://vtvgo-images.vtvdigital.vn/images/20230201/thumb.jpg"></head><body>
<script>var link = "https://cdn.example.com/vtvgo/index.m3u8";</script>
</body></html>"""

VTV_PAGE = """<html><head><meta property="og:title" content="Thời sự 20h VTV1 - 12/6/2024 - Video đã phát trên VTV1 | VTV.VN"><meta property="og:description" content="VTV description here"><meta property="og:image" content="https://cdn-images.vtv.vn/thumb.jpg"></head><body>
<div class="video-highlight-box"><div class="VCSortableInPreviewMode" data-vid="vtv.mediacdn.vn/2024/06/12/video123"></div></div>
</body></html>"""

WAPO_ARTICLE_PAGE = """<html><head><meta property="og:title" content="Sinkhole of bureaucracy"></head><body>
<div class="posttv-video-embed" data-uuid="fc433c38-b146-11e3-b8b3-44b1d1cd4c1f"></div>
<div class="posttv-video-embed" data-uuid="41255e28-b14a-11e3-b8b3-44b1d1cd4c1f"></div>
</body></html>"""

WAPO_ARTICLE_NEXTJS = """<html><head><meta property="og:title" content="One airline figured out how to make sure its airplanes never disappear"></head><body>
<script id="__NEXT_DATA__" type="application/json">{"props":{"pageProps":{"globalContent":{"content_elements":[{"type":"video","_id":"0e4bb54c-9065-11e4-a66f-0ca5037a597d"},{"type":"text","content":"hi"}]}}}}</script>
</body></html>"""

WAT_JSON_HLS = """{"media": {"title": "Burger Quiz - S03 EP21", "preview": "https://photos.tf1.fr/1280/720/burger-quiz.jpg", "duration": 2312}, "mediametrie": {"chapters": [{"estatS4": "2023-08-19"}]}, "delivery": {"format": "hls", "url": "https://cdn.example.com/wat/index.m3u8"}}"""

WAT_JSON_DASH = """{"media": {"title": "Soupe de figues", "preview": "https://photos.tf1.fr/1280/720/soupe.jpg", "duration": 120}, "mediametrie": {"chapters": [{"estatS4": "2014-08-19"}]}, "delivery": {"format": "dash", "url": "https://das-q1.tf1.fr/wat/manifest.mpd"}}"""

WDR_JSONP = """jsonpCallback({"mediaType": "vod", "trackerData": {"trackerClipTitle": "Biathlon-Staffel verpasst Podest", "trackerClipSubcategory": "Sportschau", "trackerClipId": "mdb-1557833", "trackerClipAirTime": "2018-01-12"}, "mediaResource": {"dflt": {"videoURL": "https://cdn.example.com/wdr/index.m3u8"}, "alt": {"videoURL": "https://cdn.example.com/wdr/video.mp4"}, "captionsHash": {"vtt": "https://cdn.example.com/wdr/subs.vtt"}, "captionURL": "https://cdn.example.com/wdr/caption.xml"}});"""

WDR_PAGE_MEDIALINK = """<html><body>
<a class="mediaLink" data-extension-ard='{"mediaObj": {"url": "https://deviceids-medp.wdr.de/ondemand/155/1557833.js", "ref": "mdb-1557833"}}'>Video</a>
</body></html>"""

WDR_PAGE_PLAYLIST = """<html><body>
<a href="/mediathek/video/sendungen/aktuelle-stunde/aktuelle-stunde-121.html" data-extension="x">1</a>
<a href="/mediathek/video/sendungen/aktuelle-stunde/aktuelle-stunde-122.html" data-extension="y">2</a>
</body></html>"""

WDR_TOC = """{"elefantenkino_wippe": {"xmlPath": "data/wippe.xml"}}"""

WDR_ELEFANT_XML = """<?xml version="1.0"?><root><movie><title>Wippe</title><zmdb_url>https://deviceids-medp.wdr.de/ondemand/119/1198320.js</zmdb_url></movie></root>"""

WEBCASTER_XML = """<?xml version="1.0" encoding="UTF-8"?>
<root><event_name>Сибирь - Нефтехимик. Лучшие моменты</event_name><image>https://cdn.example.com/webcaster.jpg</image><iphone><track title="720p">https://cdn.example.com/webcaster/index.m3u8</track><track_noise title="noise 720p">https://cdn.example.com/webcaster/noise-index.m3u8</track_noise></iphone></root>"""

WEBCASTER_FEED_XML = """<?xml version="1.0"?><root><video_hd>http://bl.webcaster.pro/quote/start/free_c8cefd240aa593681c8d068cff59f407_hd/q393859/eb173f99dd5f558674dae55f4ba6806d/1480289104</video_hd></root>"""

WOS_PAGE = """<html><head><meta property="og:title" content="The temperature of the sun"><meta name="description" content="Hans Bethe talks about calculating the temperature of the sun"><meta property="og:image" content="https://cdn.example.com/wos.jpg"></head><body>
<script>$("#embedCode").html(getEmbedCode('', 'hans.bethe', '4536', '238', 'regular', 'false', '', '', 'hans-bethe-sun', '1'))</script>
</body></html>"""

WOS_PLAYLIST_PAGE = """<html><body>
<div id="speakerName"> <span>Donald Knuth</span></div>
<span id="primaryField">Scientist</span>
<div id="td_4536"></div>
<div id="td_55908"></div>
</body></html>"""

WEVIDI_PAGE = """<html><head><meta property="og:image" content="https://cdn.example.com/wevidi-thumb.jpg"></head><body>
<div class="video_title">YouTube Alternative: WeVidi - customizable channels &amp; more</div>
<div class="descr_long">WeVidi description here</div>
<div class="username">eclecRC</div>
<script>WVPlayer({"srcVID": "abc", "srcUID": "def", "srcNAME": "ghi.mp4", "resolutions": [3, 5, 6], "duration": 932.098})</script>
</body></html>"""

WHOWATCH_ARCHIVE = """{"comment_count": 42, "archive_play_count": 1000, "live": {"title": "森黒之 最後の放送", "live_status": "FINISHED", "running_time": 10802, "category": {"name": "雑談"}, "telop": "最後の見送り", "nice_info": {"total_count": 500}, "latest_thumbnail_url": "https://cdn.example.com/whowatch-thumb.jpg", "started_at": 1780615257000, "user": {"name": "Yossan", "account_name": "ふ:yossan", "user_path": "w:yossan"}}}"""

WHOWATCH_PLAY_ARCHIVE = """{"hls_url": "https://cdn.example.com/whowatch/index.m3u8"}"""

WHOWATCH_LIVE = """{"comment_count": 10, "live": {"title": "Live title", "live_status": "PUBLISHING", "view_count": 123, "total_view_count": 456, "category": {"name": "雑談"}, "telop": "母業", "nice_info": {"total_count": 7}, "latest_thumbnail_url": "https://cdn.example.com/whowatch-live.jpg", "started_at": 1784016434000, "user": {"name": "よるの⭐️ひかり", "account_name": "ふ:pikari", "user_path": "w:pikari"}}}"""

WHOWATCH_WATCH_INFO = """{"hls_url": "https://cdn.example.com/whowatch/live-index.m3u8"}"""

WIKIMEDIA_API = """{"query": {"pages": {"83227919": {"pageid": 83227919, "videoinfo": [{"url": "https://upload.wikimedia.org/wikipedia/commons/source.webm", "width": 1280, "height": 720, "size": 12345678, "duration": 45.327, "timestamp": "2020-08-19T08:54:06Z", "user": "ZDF Terra X Redaktion", "derivatives": [{"src": "https://upload.wikimedia.org/wikipedia/commons/transcoded/720p.webm", "width": 1280, "height": 720, "bandwidth": 2500000, "type": "video/webm; codecs=\\"vp9, opus\\""}, {"src": "https://upload.wikimedia.org/wikipedia/commons/transcoded/360p.webm", "width": 640, "height": 360, "bandwidth": 800000, "type": "video/webm"}], "timedtext": [{"src": "https://upload.wikimedia.org/wikipedia/commons/timedtext/en.vtt", "srclang": "en", "type": "text/vtt"}, {"src": "https://upload.wikimedia.org/wikipedia/commons/timedtext/de.srt", "srclang": "de", "type": "text/srt"}], "extmetadata": {"ObjectName": {"value": "Die Temperaturkurve der Erde"}, "ImageDescription": {"value": "Climate change, Temperature in history of Earth, Video of Terra X."}, "UsageTerms": {"value": "Creative Commons Attribution 4.0"}, "Categories": {"value": "Climate change|Terra X|ZDF"}}}]}}}}"""

WIMTV_REST_JS = """var x = 1; appAuth = "d2ltLWFwcC1hdXRoLXRva2Vu";"""

WIMTV_ENDPOINT_JS = """PRODUCTION_HOSTNAME_THUMB = "https://thumb.wim.tv"; PRODUCTION_HOSTNAME_THUMB + "/thumbs";"""

WIMTV_TOKEN = """{"access_token": "wim-token-123"}"""

WIMTV_PLAY = """{"srcs": [{"mimeType": "application/x-mpegurl", "uniqueStreamer": "https://cdn.example.com/wimtv/index.m3u8"}, {"mimeType": "video/flash", "uniqueStreamer": "rtmp://cdn.example.com/wimtv/stream"}], "resource": {"title": "AMA SUPERCROSS 2020 - R2 ST. LOUIS", "duration": "01:48:01", "thumbnailId": "thumb-uuid-1"}}"""

PAGES = {
    'https://www.vidlii.com/watch?v=tJluaH4BJ3v': VIDLII_PAGE,
    'http://videolectures.net/promogram_igor_mekjavic_eng/': VIIDEA_PAGE,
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
    if url.startswith('https://cdn.viqeo.tv/embed/?vid='):
        return FakeResponse(VIQEO_PAGE, url)
    if url.startswith('https://www.visir.is/k/'):
        return FakeResponse(VISIR_PAGE, url)
    if url.startswith('https://vod.visir.is/abc123/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://wevidi.net/watch/2th7UO5F4KV'):
        return FakeResponse(WEVIDI_PAGE, url)
    if url.startswith('https://api.whowatch.tv/lives/73287032/play_archive'):
        return FakeResponse(WHOWATCH_PLAY_ARCHIVE, url)
    if url.startswith('https://api.whowatch.tv/lives/73287032'):
        return FakeResponse(WHOWATCH_ARCHIVE, url)
    if url.startswith('https://api.whowatch.tv/lives/74386035/watch_info'):
        return FakeResponse(WHOWATCH_WATCH_INFO, url)
    if url.startswith('https://api.whowatch.tv/lives/74386035'):
        return FakeResponse(WHOWATCH_LIVE, url)
    if url.startswith('https://commons.wikimedia.org/w/api.php'):
        return FakeResponse(WIKIMEDIA_API, url)
    if url.startswith('https://platform.wim.tv/common/libs/player/wimtv/wim-rest.js'):
        return FakeResponse(WIMTV_REST_JS, url)
    if url.startswith('https://platform.wim.tv/common/config/endpointconfig.js'):
        return FakeResponse(WIMTV_ENDPOINT_JS, url)
    if url.startswith('https://platform.wim.tv/wimtv-server/oauth/token'):
        return FakeResponse(WIMTV_TOKEN, url)
    if url.startswith('https://platform.wim.tv/wimtv-server/api/public/vod/db29fb32-bade-47b6-a3a6-cb69fe80267a/play'):
        return FakeResponse(WIMTV_PLAY, url)
    if url.startswith('https://mediainfo.tf1.fr/mediainfocombo/14010600'):
        return FakeResponse(WAT_JSON_HLS, url)
    if url.startswith('https://mediainfo.tf1.fr/mediainfocombo/11713067'):
        return FakeResponse(WAT_JSON_DASH, url)
    if 'deviceids-medp.wdr.de/ondemand/155/1557833.js' in url:
        return FakeResponse(WDR_JSONP, url)
    if url.startswith('http://www1.wdr.de/mediathek/video/sendungen/doku-am-freitag/video-geheimnis-aachener-dom-100.html'):
        return FakeResponse(WDR_PAGE_MEDIALINK, url)
    if url.startswith('http://www1.wdr.de/mediathek/video/sendungen/aktuelle-stunde/aktuelle-stunde-120.html'):
        return FakeResponse(WDR_PAGE_PLAYLIST, url)
    if url.startswith('https://www.wdrmaus.de/elefantenseite/data/tableOfContentsJS.php5'):
        return FakeResponse(WDR_TOC, url)
    if url.startswith('https://www.wdrmaus.de/elefantenseite/data/wippe.xml'):
        return FakeResponse(WDR_ELEFANT_XML, url)
    if url.startswith('http://bl.webcaster.pro/quote/start/free_c8cefd240aa593681c8d068cff59f407_hd'):
        return FakeResponse(WEBCASTER_XML, url)
    if url.startswith('http://bl.webcaster.pro/feed/start/free_c8cefd240aa593681c8d068cff59f407_hd'):
        return FakeResponse(WEBCASTER_FEED_XML, url)
    if url.startswith('http://www.webofstories.com/play/hans.bethe/71'):
        return FakeResponse(WOS_PAGE, url)
    if url.startswith('http://www.webofstories.com/playAll/donald.knuth'):
        return FakeResponse(WOS_PLAYLIST_PAGE, url)
    if url.startswith('https://livr.jp/contents/P470896661'):
        return FakeResponse(VRSQUARE_PAGE, url)
    if url.startswith('https://livr.jp/webApi/contentsStatus/P470896661'):
        return FakeResponse(VRSQUARE_STATUS, url)
    if url.startswith('https://livr.jp/webApi/play/url/P470896661'):
        return FakeResponse(VRSQUARE_PLAY_URL, url)
    if url.startswith('https://livr.jp/channel/H372648599'):
        return FakeResponse(VRSQUARE_CHANNEL_PAGE, url)
    if url.startswith('https://livr.jp/ajax/channel/H372648599'):
        return FakeResponse(VRSQUARE_CHANNEL_PAGE2 if 'p=2' in url else VRSQUARE_CHANNEL_PAGE1, url)
    if url.startswith('https://livr.jp/ajax/web-search'):
        return FakeResponse(VRSQUARE_SEARCH_PAGE1, url)
    if url.startswith('https://livr.jp/category/C133936275'):
        return FakeResponse(VRSQUARE_SECTION_PAGE, url)
    if url.startswith('https://vtvgo.vn/kho-video/bep-vtv-vit-chao-rieng-so-24-888456.html'):
        return FakeResponse(VTVGO_PAGE, url)
    if url.startswith('https://vtv.vn/video/thoi-su-20h-vtv1-12-6-2024-680411.htm'):
        return FakeResponse(VTV_PAGE, url)
    if url.startswith('http://www.washingtonpost.com/sf/national/2014/03/22/sinkhole-of-bureaucracy/'):
        return FakeResponse(WAPO_ARTICLE_PAGE, url)
    if url.startswith('http://www.washingtonpost.com/blogs/wonkblog/wp/2014/12/31/one-airline-figured-out-how-to-make-sure-its-airplanes-never-disappear/'):
        return FakeResponse(WAPO_ARTICLE_NEXTJS, url)
    if url.startswith('https://vmw.api.voicy.jp/articles_list'):
        return FakeResponse(VOICY_ARTICLE_LIST, url)
    if url.startswith('https://vmw.api.voicy.jp/program_list/all'):
        if 'pid=' in url:
            return FakeResponse(VOICY_PROGRAM_PAGE2, url)
        return FakeResponse(VOICY_PROGRAM_PAGE1, url)
    if url.startswith('https://api-volejtv-prod.apps.okd4.devopsie.cloud/api/match/270579'):
        return FakeResponse(VOLEJ_MATCH, url)
    if url.startswith('https://api-volejtv-prod.apps.okd4.devopsie.cloud/api/team/show/1173'):
        return FakeResponse(VOLEJ_TEAM, url)
    if url.startswith('https://api-volejtv-prod.apps.okd4.devopsie.cloud/api/match/by-team-id-paginated/1173'):
        return FakeResponse(VOLEJ_CLUB_PAGE, url)
    if url.startswith('https://api-volejtv-prod.apps.okd4.devopsie.cloud/api/category'):
        return FakeResponse(VOLEJ_CATEGORIES, url)
    if url.startswith('https://api-volejtv-prod.apps.okd4.devopsie.cloud/api/match/by-category-id-paginated/42'):
        return FakeResponse(VOLEJ_CAT_PAGE, url)
    if url.startswith('https://volume.vox-cdn.com/embed/22986359b'):
        return FakeResponse(VOX_VOLUME_PAGE, url)
    if url.startswith('http://www.theverge.com/2016/3/31/'):
        return FakeResponse(VOX_PAGE, url)
    if url.startswith('https://play.vidyard.com/player/oTDMPlUv--51Th455G5u7Q.json'):
        return FakeResponse(VIDYARD_PLAYER, url)
    if url.startswith('https://play.vidyard.com/player/pwu7pCYWSwAnPxs8nDoFrE.json'):
        return FakeResponse(VIDYARD_PLAYLIST_PLAYER, url)
    if url.startswith('https://play.vidyard.com/video/'):
        return FakeResponse(VIDYARD_META, url)
    if url.startswith('https://prod-api.viewlift.com/entitlement/video/status'):
        return FakeResponse(VIEWLIFT_STATUS, url)
    if url.startswith('https://prod-api-cached-2.viewlift.com/content/pages'):
        return FakeResponse(VIEWLIFT_MODULES, url)
    if url.startswith('http://videolectures.net/site/api/lecture/20171'):
        return FakeResponse(VIIDEA_LECTURE, url)
    if url.startswith('http://videolectures.net/promogram_igor_mekjavic_eng/video/1/smil.xml'):
        return FakeResponse(VIIDEA_SMIL, url)
    if url.startswith('https://media1.vocaroo.com/mp3/') or url.startswith('https://media.vocaroo.com/mp3/'):
        resp = FakeResponse('', url)
        resp.headers = {'x-bz-upload-timestamp': '1675059800370'}
        return resp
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
    from yt_dlp.extractor.vidlii import VidLiiIE
    from yt_dlp.extractor.viqeo import ViqeoIE
    from yt_dlp.extractor.visir import VisirIE
    from yt_dlp.extractor.vidyard import VidyardIE
    from yt_dlp.extractor.viewlift import ViewLiftEmbedIE, ViewLiftIE
    from yt_dlp.extractor.viidea import ViideaIE
    from yt_dlp.extractor.voicy import VoicyIE, VoicyChannelIE
    from yt_dlp.extractor.volejtv import VolejTVIE, VolejTVClubPlaylistIE, VolejTVCategoryPlaylistIE
    from yt_dlp.extractor.voxmedia import VoxMediaVolumeIE, VoxMediaIE
    from yt_dlp.extractor.vrsquare import VrSquareIE, VrSquareChannelIE, VrSquareSearchIE, VrSquareSectionIE
    from yt_dlp.extractor.vtv import VTVGoIE, VTVIE
    from yt_dlp.extractor.washingtonpost import WashingtonPostIE, WashingtonPostArticleIE
    from yt_dlp.extractor.wat import WatIE
    from yt_dlp.extractor.wdr import WDRIE, WDRPageIE, WDRElefantIE
    from yt_dlp.extractor.webcaster import WebcasterIE, WebcasterFeedIE
    from yt_dlp.extractor.webofstories import WebOfStoriesIE, WebOfStoriesPlaylistIE
    from yt_dlp.extractor.wevidi import WeVidiIE
    from yt_dlp.extractor.whowatch import WhoWatchIE
    from yt_dlp.extractor.wikimedia import WikimediaIE
    from yt_dlp.extractor.wimtv import WimTVIE
    return {
        'vidlii': (VidLiiIE, 'https://www.vidlii.com/watch?v=tJluaH4BJ3v'),
        'viqeo': (ViqeoIE, 'https://cdn.viqeo.tv/embed/?vid=cde96f09d25f39bee837'),
        'visir': (VisirIE, 'https://www.visir.is/k/eabb8f7f-ad87-46fb-9469-a0f1dc0fc4bc-1769022963988'),
        'vidyard': (VidyardIE, 'https://share.vidyard.com/watch/oTDMPlUv--51Th455G5u7Q'),
        'vidyard_playlist': (VidyardIE, 'https://thelink.hubs.vidyard.com/watch/pwu7pCYWSwAnPxs8nDoFrE'),
        'viewlift_embed': (ViewLiftEmbedIE, 'http://www.snagfilms.com/embed/player?filmId=74849a00-85a9-11e1-9660-123139220831&w=500'),
        'viewlift': (ViewLiftIE, 'http://www.snagfilms.com/films/title/lost_for_life'),
        'viidea': (ViideaIE, 'http://videolectures.net/promogram_igor_mekjavic_eng/'),
        'voicy': (VoicyIE, 'https://voicy.jp/channel/1253/122754'),
        'voicy_channel': (VoicyChannelIE, 'https://voicy.jp/channel/1253/'),
        'volejtv': (VolejTVIE, 'https://volej.tv/match/270579'),
        'volejtv_club': (VolejTVClubPlaylistIE, 'https://volej.tv/klub/1173'),
        'volejtv_category': (VolejTVCategoryPlaylistIE, 'https://volej.tv/kategorie/chance-cesky-pohar'),
        'vox_volume': (VoxMediaVolumeIE, 'https://volume.vox-cdn.com/embed/22986359b'),
        'voxmedia': (VoxMediaIE, 'http://www.theverge.com/2016/3/31/11336640/mississippi-lgbt-religious-freedom-bill'),
        'vrsquare': (VrSquareIE, 'https://livr.jp/contents/P470896661'),
        'vrsquare_channel': (VrSquareChannelIE, 'https://livr.jp/channel/H372648599'),
        'vrsquare_search': (VrSquareSearchIE, 'https://livr.jp/web-search?w=%23%E5%B0%8F%E6%A0%97%E6%9C%89%E4%BB%A5'),
        'vrsquare_section': (VrSquareSectionIE, 'https://livr.jp/category/C133936275'),
        'vtvgo': (VTVGoIE, 'https://vtvgo.vn/kho-video/bep-vtv-vit-chao-rieng-so-24-888456.html'),
        'vtv': (VTVIE, 'https://vtv.vn/video/thoi-su-20h-vtv1-12-6-2024-680411.htm'),
        'wapo': (WashingtonPostIE, 'https://www.washingtonpost.com/video/c/video/480ba4ee-1ec7-11e6-82c2-a7dcb313287d'),
        'wapo_article': (WashingtonPostArticleIE, 'http://www.washingtonpost.com/sf/national/2014/03/22/sinkhole-of-bureaucracy/'),
        'wapo_article_nextjs': (WashingtonPostArticleIE, 'http://www.washingtonpost.com/blogs/wonkblog/wp/2014/12/31/one-airline-figured-out-how-to-make-sure-its-airplanes-never-disappear/'),
        'wat': (WatIE, 'wat:14010600'),
        'wat_base36': (WatIE, 'http://www.wat.tv/video/soupe-figues-l-orange-aux-epices-6z1uz_2hvf7_.html'),
        'wdr': (WDRIE, 'http://deviceids-medp.wdr.de/ondemand/155/1557833.js'),
        'wdr_page': (WDRPageIE, 'http://www1.wdr.de/mediathek/video/sendungen/doku-am-freitag/video-geheimnis-aachener-dom-100.html'),
        'wdr_page_playlist': (WDRPageIE, 'http://www1.wdr.de/mediathek/video/sendungen/aktuelle-stunde/aktuelle-stunde-120.html'),
        'wdr_elefant': (WDRElefantIE, 'http://www.wdrmaus.de/elefantenseite/#elefantenkino_wippe'),
        'webcaster': (WebcasterIE, 'http://bl.webcaster.pro/quote/start/free_c8cefd240aa593681c8d068cff59f407_hd/q393859/eb173f99dd5f558674dae55f4ba6806d/1480289104?sr%3D105%26fa%3D1%26type_id%3D18'),
        'webcaster_feed': (WebcasterFeedIE, 'http://bl.webcaster.pro/feed/start/free_c8cefd240aa593681c8d068cff59f407_hd/q393859/eb173f99dd5f558674dae55f4ba6806d/1480289104'),
        'webofstories': (WebOfStoriesIE, 'http://www.webofstories.com/play/hans.bethe/71'),
        'webofstories_playlist': (WebOfStoriesPlaylistIE, 'http://www.webofstories.com/playAll/donald.knuth'),
        'wevidi': (WeVidiIE, 'https://wevidi.net/watch/2th7UO5F4KV'),
        'whowatch_archive': (WhoWatchIE, 'https://whowatch.tv/archives/73287032'),
        'whowatch_live': (WhoWatchIE, 'https://whowatch.tv/viewer/74386035'),
        'wikimedia': (WikimediaIE, 'https://commons.wikimedia.org/wiki/File:Die_Temperaturkurve_der_Erde_(ZDF,_Terra_X)_720p_HD_50FPS.webm'),
        'wimtv': (WimTVIE, 'https://platform.wim.tv/embed/?vod=db29fb32-bade-47b6-a3a6-cb69fe80267a'),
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
        if key.startswith('viewlift'):
            # The C++ port skips the token-cookie gate (no cookies in the
            # injected fetcher); the oracle does the same.
            cls._fetch_token = lambda self, site, url: None
        if key == 'viidea':
            # Upstream Viidea is broken in this snapshot: _download_smil
            # returns (element, urlh) but Viidea passes the tuple straight
            # to _parse_smil. Unpack it to get the intended behaviour.
            orig_smil = cls._download_smil
            cls._download_smil = lambda self, smil_url, video_id, **kw: orig_smil(
                self, smil_url, video_id, **kw)[0]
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
