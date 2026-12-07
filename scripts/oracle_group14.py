"""Oracle for the C++ group14 port: run Python yt-dlp's real extractors
on the same fixtures the C++ tests embed, and dump JSON.

Usage: python3 cpp/scripts/oracle_group14.py [case ...]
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

UDEMY_PAGE = """<html><head><title>Java Tutorial | Udemy</title></head><body>
<div ng-init='course={"id": 999, "title": "Java Tutorial"};'></div>
</body></html>"""

UDEMY_LECTURE = """{"title": "Introduction and Installation", "description": "Intro desc here",
"asset": {"id": 160614, "asset_type": "Video", "thumbnail_url": "https://cdn.example.com/udemy.jpg",
"data": {"duration": 579.29, "outputs": {"720": {"url": "https://cdn.example.com/udemy-720.mp4", "height": 720, "width": 1280}}},
"download_urls": {"Video": [{"label": "720", "file": "https://cdn.example.com/udemy-720.mp4", "type": "video/mp4"}]},
"stream_urls": {"Video": [{"label": "720", "file": "https://cdn.example.com/udemy/index.m3u8", "type": "application/x-mpegURL"}]},
"captions": [{"url": "https://cdn.example.com/udemy-en.vtt", "locale": {"locale": "en"}, "source": "user"}]}}"""

UDEMY_CURRICULUM = """{"results": [
{"_class": "chapter", "object_index": 1, "title": "Getting Started"},
{"_class": "lecture", "id": 172757, "title": "Introduction and Installation", "asset": {"asset_type": "Video"}},
{"_class": "lecture", "id": 172758, "title": "Reading Notes", "asset": {"asset_type": "Article"}},
{"_class": "quiz", "id": 172759, "title": "Quiz One"},
{"_class": "lecture", "id": 172760, "title": "Installation on Mac", "asset": {"asset_type": "Video"}}
]}"""

UDN_PAGE = """<html><body>
<script>var options = {"video": {"mp4": "https://api.example.com/udn/mp4", "m3u8": "https://api.example.com/udn/index.m3u8"}, "title": "UDN Title Here", "poster": "https://cdn.example.com/udn.jpg"};</script>
</body></html>"""

ULIZA_PLAYER_PAGE = """<html><body><script>
var src = "https://vms-api.p.uliza.jp/v1/prog-index.m3u8?ss=88f3109a-f503-4d0f-a9f7-9f39ac745d84";
</script></body></html>"""

ULIZA_DVR_MASTER = """#EXTM3U
#EXT-X-VERSION:3
#EXT-X-STREAM-INF:BANDWIDTH=800000,RESOLUTION=640x360
https://cdn.example.com/hls/dvr/low.m3u8
#EXT-X-STREAM-INF:BANDWIDTH=2500000,RESOLUTION=1280x720
https://cdn.example.com/hls/dvr/high.m3u8
"""

ULIZA_PORTAL_PAGE = """<html><head><title>プレゼンテーションプレイヤーのサンプル</title></head><body>
<script src="https://player-api.p.uliza.jp/v1/players/uliza_jp_gallery_normal/promotion/admin?type=presentation&name=cookings&targetid=player1"></script>
</body></html>"""

UOL_DETAIL = """{"item": {"mediaId": 15951931, "title": "Miss simpatia e encontrada morta", "revision": 2,
"description": "<p>UOL description here</p>", "duration": "10:23", "publishDate": "2016-08-05 10:31:00",
"viewsQtty": 12345, "tags": [{"description": "tag1"}, {"description": "tag2"}],
"thumbSmall": "https://cdn.example.com/uol-s.jpg", "thumbMedium": "https://cdn.example.com/uol-m.jpg",
"thumbWmedium": "https://cdn.example.com/uol-wm.jpg", "thumbLarge": "https://cdn.example.com/uol-l.jpg",
"thumbWlarge": "https://cdn.example.com/uol-wl.jpg", "thumbXlarge": "https://cdn.example.com/uol-xl.jpg"}}"""

UOL_FORMATS = """{"HLS": {"url": "https://cdn.example.com/uol/index.m3u8", "token": "tok1", "sign": "sig1"},
"720p": {"url": "https://cdn.example.com/uol-720.mp4"},
"mobile": {"url": "https://cdn.example.com/uol-mobile.mp4"}}"""

UPLYNK_ASSET = """{"asset": "e89eaf2ce9054aa89d92ddb2d817a52e", "desc": "030816-kgo-530pm-solar-eclipse-vid_web.mp4",
"default_poster_url": "https://cdn.example.com/uplynk.jpg", "duration": 530.2739166666679,
"owner": "4413701bf5a1488db55b767f8ae9d4fa"}"""

UPLYNK_PREPLAY = """{"sid": "abc123session"}"""

URORT_JSON = """[{"BandId": 33124, "$id": "24", "Title": "The Bomb", "BandName": "Gerilja",
"Image": "gerilja.jpg", "Released": "2010-03-23T00:00:00",
"Files": [{"Quality": 192, "FileType": "mp3", "FileRef": "track1.mp3"},
{"Quality": 128, "FileType": "mp3", "FileRef": "track2.mp3"}]}]"""

URPLAY_PAGE = """<html><head><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"productData": {
"title": "Om vetenskap, kritiskt tänkande och motstånd", "description": "UR description here",
"duration": 2269, "publishedAt": "2017-12-14T00:00:00Z",
"image": {"1_hd": "https://assets.ur.se/id/203704/images/1_hd.jpg"},
"series": {"seriesTitle": "UR Samtiden - Livet, universum och rymdens märkliga musik"},
"categories": ["Kultur & historia"], "keywords": ["Kritiskt tänkande", "Vetenskap"],
"episodeNumber": null, "ageRanges": [{"from": 15}],
"streamingInfo": {"sv": {"srt": {"language": "swe", "location": "https://cdn.example.com/ur-sv.srt"}}}
}}}}</script></head><body></body></html>"""

URPLAY_SOURCES = """{"sources": {"hls": "https://cdn.example.com/ur/index.m3u8"}}"""

USATODAY_PAGE = """<html><body>
<div class="ui-video-data">{"id": 81729424, "brightcove_id": "4799374959001",
"title": "US, France warn Syrian regime ahead of new peace talks",
"thumbnail": "https://cdn.example.com/usatoday.jpg",
"description": "USAToday description here", "length": "1:23",
"asset_metadata": {"items": {"brightcoveaccount": "29906170001", "brightcoveid": "4799374959001"}}}</div>
</body></html>"""

USTREAM_API = """{"video": {"title": "Young Americans for Liberty February 7, 2012 2:28 AM",
"file_size": "123456", "media_urls": {"mp4": "https://cdn.example.com/ustream.mp4", "flv": null},
"description": "Ustream description here", "created_at": 1328577035, "length": 123.5, "views": 100,
"owner": {"username": "yaliberty", "id": "6780869"},
"thumbnail": {"small": "https://cdn.example.com/us-s.jpg", "large": "https://cdn.example.com/us-l.jpg"}}}"""

USTREAM_EMBED_PAGE = """<html><body><script>
ustream.vars.offAirContentVideoIds=["111","222","333"];
</script></body></html>"""

USTREAM_CHANNEL_PAGE = """<html><head>
<meta property="ustream:channel_id" content="10874166"/>
</head><body></body></html>"""

USTREAM_CHANNEL_JSON = """{"data": "<div data-content-id=\\"111\\"></div>\\n<div data-content-id=\\"222\\"></div>",
"nextUrl": null}"""

VBOX7_OPTIONS = """{"options": {"src": "https://cdn.example.com/vb/0946fff23c_720.mp4",
"title": "Vbox7 Title Here", "uploader": "zdraveibulgaria", "duration": 2640,
"resolutions": [360, 720]}}"""

VBOX7_PAGE = """<html><head>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject",
"name": "Vbox7 LD Title", "description": "Vbox7 LD description",
"thumbnailUrl": "https://cdn.example.com/vbox7.jpg", "uploadDate": "2016-08-12T00:00:00Z"}</script>
</head><body></body></html>"""

VEVO_TOKEN = """{"legacy_token": "tok123"}"""

VEVO_VIDEO = """{"artists": [{"name": "Hurts", "role": "Main"}],
"title": "Somebody to Die For", "genres": ["Pop"], "isExplicit": false,
"imageUrl": "https://cdn.example.com/vevo.jpg", "releaseDate": "2013-06-24T00:00:00Z",
"duration": 240, "views": {"total": 12345}}"""

VEVO_STREAMS = """[{"version": 1, "url": "https://cdn.example.com/vevo/video_720p_1280x720_h264_2500_aac_128.mp4"},
{"version": 3, "url": "https://cdn.example.com/vevo/index.m3u8"}]"""

VEVO_PLAYLIST_PAGE = """<html><body><script>window.__INITIAL_STORE__ = {"default": {"playlists": {"rock123": {"playlistId": "rock123", "name": "Rock Playlist", "description": "Rock desc", "isrcs": ["GB1101300280", "USUV71302923"]}}}};</script></body></html>"""

VGTV_API = """{"status": "active",
"streamUrls": {"hls": "https://cdn.example.com/vgtv/index.m3u8",
"mp4": "https://cdn.example.com/vgtv/640_360_800.mp4",
"pseudostreaming": ["https://cdn.example.com/vgtv/1280_720_2500.mp4"]},
"streamType": "vod", "title": "Hevnen er søt: Episode 10 - Abu",
"description": "VGTV description here", "images": {"main": "https://cdn.example.com/vgtv.jpg"},
"published": 1404626400, "duration": 648000, "displays": 12345}"""

BTARTICLE_PAGE = """<html><body><video data-id="23199" src="https://cdn.example.com/bt.mp4"></video></body></html>"""

VICE_VIDEOS = """{"data": {"videos": [{"body": "<p>Vice desc here</p>", "locked": false,
"rating": "TV-14", "thumbnail_url": "https://cdn.example.com/vice.jpg",
"title": "  Pet Cremator Title  "}]}}"""

VICE_PREPLAY = """{"video": {"video_duration": 300, "created_at": 1489664942000,
"video_rating": "TV-14",
"episode": {"episode_number": 3, "id": "ep1"},
"channel": {"name": "vice", "id": "57a204088cb727dec794c67b"},
"season": {"season_number": 1, "id": "s1"},
"show": {"base": {"display_title": "Vice Show Title"}}},
"playURL": "https://cdn.example.com/vice/index.m3u8",
"subtitleURLs": [{"url": "https://cdn.example.com/vice-en.vtt", "languages": [{"language_code": "en"}]}]}"""

VICE_SHOWS = """{"data": {"shows": [{"dek": "Show desc here", "id": "57a2040c8cb727dec794c901",
"title": "F*ck, That\\u2019s Delicious"}]}}"""

VICE_SHOW_PAGE1 = """{"data": {"videos": [
{"body": "", "id": "v1", "url": "https://video.vice.com/en_us/video/a/58c69e38a55424f1227dc3f7"},
{"body": "", "id": "v2", "url": "https://video.vice.com/en_us/video/b/58c69e38a55424f1227dc3f8"}]}}"""

VICE_SHOW_PAGE2 = """{"data": {"videos": []}}"""

VICE_ARTICLES = """{"data": {"articles": [{"body": "article body text here",
"embed_code": "<div data-video-url=\\"https://video.vice.com/en_us/video/x/58c69e38a55424f1227dc3f7\\"></div>"}]}}"""

VIDDLER_API = """{"video": {"title": "Video Made Easy", "description": "Viddler desc here",
"upload_time": 1335371429, "thumbnail_url": "//cdn.example.com/viddler.jpg",
"author": "viddler", "length": 100.89, "view_count": 1000, "comment_count": 5,
"tags": [{"text": "video content"}, {"text": "how to"}],
"files": [{"status": "ready", "profile_id": "720p", "profile_name": "720p",
"url": "//cdn.example.com/vid-720.mov", "width": 1280, "height": 720, "size": 12345, "ext": "mov",
"cdn_url": "//cdn2.example.com/vid-720.mov", "html5_video_source": "//cdn.example.com/vid-720.mp4"},
{"status": "encoding", "profile_id": "1080p", "profile_name": "1080p",
"url": "//cdn.example.com/vid-1080.mov", "width": 1920, "height": 1080, "size": 99999, "ext": "mov"}]}}"""

VIDEA_XML = """<?xml version="1.0" encoding="UTF-8"?>
<root><video><title>Videa Title Here</title>
<poster_src>//cdn.example.com/videa.jpg</poster_src>
<duration>21</duration><is_adult_content>0</is_adult_content></video>
<video_sources>
<video_source name="720p" exp="1234567890" codecs="avc1.64001f, mp4a.40.2" mimetype="video/mp4" width="1280" height="720">https://cdn.example.com/videa-720.mp4</video_source>
<video_source name="360p" codecs="avc1.4d401e, mp4a.40.2" mimetype="video/mp4" width="640" height="360">https://cdn.example.com/videa-360.mp4</video_source>
</video_sources>
<hash_values><hash_value_720p>abc123hash</hash_value_720p></hash_values></root>"""

VIDEOCAMPUS_PAGE = """<html><head>
<meta property="og:title" content="Was ist selbstgesteuertes Lernen?"/>
<meta property="og:description" content="Videocampus description here"/>
<meta property="og:image" content="https://videocampus.sachsen.de/cache/6f4a85096ba24cb398e6ce54446b57ae.jpg"/>
</head><body></body></html>"""

VIMP_PAGE = """<html><head><title>Designtheorie 1 SoSe 2020 - Channels - ViMP OTH Regensburg</title></head><body></body></html>"""

VIMP_AJAX0 = '"/video/Design-A/aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"\n"/video/Design-B/bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"'

VIMP_AJAX1 = '''no videos here'''

VIDEOPRESS_API = """{"title": "VideoPress Demo", "description": "", "duration": 635000,
"file_url_base": {"https": "https://videos.files.wordpress.com/"},
"files": {"std": {"mp4": "std/video.mp4", "ogg": "std/video.ogg"}, "hd": {"mp4": "hd/video.mp4"}},
"original": "https://videos.files.wordpress.com/original/video.mp4",
"poster": "https://videos.files.wordpress.com/poster.jpg", "rating": "G",
"upload_date": "2015-06-22T08:38:55+00:00", "width": 1280, "height": 720}"""

VIDFLEX_PAGE = """<html><head>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject",
"name": "NWT: Mic\\u2019d up with Jamie Lee Rattray",
"description": "Vidflex description here", "uploadDate": "2021-10-15T00:00:00Z",
"duration": "PT115S", "thumbnailUrl": "https://wpmedia01-a.akamaihd.net/en/asset/public/image/vf.jpg",
"keywords": "English,2021,National Women's Team"}</script>
</head><body><script>var x = {content_api: "https://example.com/vidflex/content.json"};</script></body></html>"""

_VIDFLEX_CONFIG = {"media": {"source": [
    {"src": "https://cdn.example.com/vidflex/index.m3u8", "type": "application/x-mpegURL"},
    {"src": "https://cdn.example.com/vidflex/video_720k.mp4", "type": "video/mp4"}]}}
VIDFLEX_CONTENT = json.dumps({"config": base64.b64encode(
    json.dumps(_VIDFLEX_CONFIG).encode()).decode()})

VIDIO_AUTH = """{"api_key": "testkey123"}"""

VIDIO_API = """{"videos": [{"title": "DJ_AMBRED - Booyah (Live 2015)",
"description": " Vidio description here ", "image_url_medium": "https://cdn.example.com/vidio.jpg",
"duration": 149, "total_likes": 100, "total_view_count": 2000, "total_dislikes": 5,
"total_comments": 10, "created_at": "2015-10-15T10:00:00Z", "tag_list": ["tag-a", "tag-b"]}],
"clips": [{"hls_url": "https://cdn.example.com/vidio/index.m3u8"}],
"channels": [{"name": "Cover Music Video", "id": 280236}],
"users": [{"name": "TWELVE Pic", "username": "twelvepictures"}]}"""

VIDIO_PREMIER_LIST = """{"data": [
{"id": "p1", "attributes": {"name": "Playlist One"},
"relationships": {"videos": {"links": {"related": "https://api.vidio.com/playlists/p1/videos"}}}},
{"id": "p2", "attributes": {"name": "Playlist Two"},
"relationships": {"videos": {"links": {"related": "https://api.vidio.com/playlists/p2/videos"}}}}]}"""

VIDIO_PREMIER_ENTRIES = """{"data": [
{"id": "165683", "links": {"watchpage": "https://www.vidio.com/watch/165683-dj_ambred-booyah-live-2015"}},
{"id": "165684", "links": {"watchpage": "https://www.vidio.com/watch/165684-second-video"}}],
"links": {"next": null}}"""

VIDIO_LIVE = """{"livestreamings": [{"title": "SCTV", "description": " Live desc here ",
"image": "https://cdn.example.com/vidio-live.jpg", "like": 10, "dislike": 2,
"start_time": "2020-01-01T00:00:00Z", "is_drm": false, "is_premium": false,
"stream_token_url": "https://cdn.example.com/vidio-live/index.m3u8",
"stream_url": "https://cdn.example.com/vidio-live2/index.m3u8"}],
"users": [{"name": "SCTV", "username": "sctv"}]}"""

VIDIO_TOKEN = """{"token": "tok=abc"}"""

# Videa nonce: generated from VideaIE._STATIC_SECRET at runtime (the secret
# itself is never printed); l is one repeated secret char so the nonce
# reveals only that single character.
from yt_dlp.extractor.videa import VideaIE as _VideaIE
_SECRET = _VideaIE._STATIC_SECRET
_c = _SECRET[31]
_idx = _SECRET.index(_c)
_R = '0123456789abcdef' * 2
_s = ['x'] * 64
for _i in range(32):
    _s[_i - (_idx - 31)] = _R[_i]
VIDEA_NONCE = _c * 32 + ''.join(_s)
VIDEA_PLAYER_PAGE = ('<html><body><script>var _xt = "%s";</script></body></html>' % VIDEA_NONCE)
VIDEA_VIDEO_PAGE = ('<html><body><iframe src="/player?v=8YfIAjxwWGwT8HVQ"></iframe></body></html>')

PAGES = {
    'https://www.udemy.com/java-tutorial/': UDEMY_PAGE,
    'https://www.udemy.com/java-tutorial': UDEMY_PAGE,
    'https://video.udn.com/embed/news/300040': UDN_PAGE,
    'https://urplay.se/program/203704-ur-samtiden-livet-universum-och-rymdens-markliga-musik-om-vetenskap-kritiskt-tankande-och-motstand': URPLAY_PAGE,
    'https://player-api.p.uliza.jp/v1/players/timeshift-disabled/pia/admin?type=normal&playerobjectname=ulizaPlayer&name=livestream01_dvr&repeatable=true': ULIZA_PLAYER_PAGE,
    'https://ulizaportal.jp/pages/005f18b7-e810-5618-cb82-0987c5755d44': ULIZA_PORTAL_PAGE,
    'https://www.ustream.tv/embed/10299409': USTREAM_EMBED_PAGE,
    'http://www.ustream.tv/channel/channeljapan': USTREAM_CHANNEL_PAGE,
    'https://www.vbox7.com/play:0946fff23c': VBOX7_PAGE,
    'https://www.vevo.com/watch/playlist/rock123': VEVO_PLAYLIST_PAGE,
    'http://www.bt.no/nyheter/lokalt/Kjemper-for-internatet-1788214.html': BTARTICLE_PAGE,
    'https://videocampus.sachsen.de/video/Was-ist-selbstgesteuertes-Lernen/fc99c527e4205b121cb7c74433469262': VIDEOCAMPUS_PAGE,
    'https://vimp.oth-regensburg.de/channel/Designtheorie-1-SoSe-2020/3': VIMP_PAGE,
    'http://videa.hu/videok/allatok/az-orult-kigyasz-285-kigyot-kigyo-8YfIAjxwWGwT8HVQ': VIDEA_VIDEO_PAGE,
    'http://videa.hu/player?v=8YfIAjxwWGwT8HVQ': VIDEA_PLAYER_PAGE,
    'https://video.hockeycanada.ca/en/c/nwt-micd-up-with-jamie-lee-rattray.107486': VIDFLEX_PAGE,
}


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
    url = url.split('#', 1)[0]
    if url.startswith('https://www.udemy.com/api-2.0/users/me/subscribed-courses/'):
        return FakeResponse(UDEMY_LECTURE, url)
    if url.startswith('https://www.udemy.com/api-2.0/courses/'):
        return FakeResponse(UDEMY_CURRICULUM, url)
    if url.startswith('https://api.example.com/udn/mp4'):
        return FakeResponse('https://cdn.example.com/udn_720p_2500.mp4', url)
    if url.startswith('https://api.example.com/udn/index.m3u8'):
        return FakeResponse('https://cdn.example.com/udn/index.m3u8', url)
    if url.startswith('https://dce-frontoffice.imggaming.com/api/v2/stream/'):
        return FakeResponse('{"playerUrlCallback": "https://example.com/dve/123.json"}', url)
    if url.startswith('https://example.com/dve/123.json'):
        return FakeResponse('{"name": "UFC Fight Night", "hlsUrl": "https://cdn.example.com/ufc/index.m3u8", "dashUrl": "https://cdn.example.com/ufc/index.mpd", "thumbnailUrl": "https://cdn.example.com/ufc.jpg", "description": "UFC desc here", "duration": 3600, "tags": ["mma"], "subtitles": [{"url": "https://cdn.example.com/ufc-en.vtt", "lang": "en_US"}]}', url)
    if url.startswith('https://vms-api.p.uliza.jp/v1/prog-index.m3u8'):
        return FakeResponse(ULIZA_DVR_MASTER, url)
    if url.startswith('https://api.mais.uol.com.br/apiuol/v3/media/detail/'):
        return FakeResponse(UOL_DETAIL, url)
    if url.startswith('https://croupier.mais.uol.com.br/v3/formats/'):
        return FakeResponse(UOL_FORMATS, url)
    if url.startswith('http://content.uplynk.com/player/assetinfo/'):
        return FakeResponse(UPLYNK_ASSET, url)
    if url.startswith('http://content.uplynk.com/e89eaf2ce9054aa89d92ddb2d817a52e.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://xxx.uplynk.com/preplay/'):
        return FakeResponse(UPLYNK_PREPLAY, url)
    if url.startswith('http://urort.p3.no/breeze/urort/TrackDTOViews'):
        return FakeResponse(URORT_JSON, url)
    if url.startswith('https://media-api.urplay.se/config-streaming/v1/urplay/sources/'):
        return FakeResponse(URPLAY_SOURCES, url)
    if url.startswith('http://www.usatoday.com/media/'):
        return FakeResponse(USATODAY_PAGE, url)
    if url.startswith('https://api.ustream.tv/videos/'):
        return FakeResponse(USTREAM_API, url)
    if url.startswith('http://www.ustream.tv/ajax/socialstream/videos/'):
        return FakeResponse(USTREAM_CHANNEL_JSON, url)
    if url.startswith('https://www.vbox7.com/aj/player/item/options'):
        return FakeResponse(VBOX7_OPTIONS, url)
    if url.startswith('https://accounts.vevo.com/token'):
        return FakeResponse(VEVO_TOKEN, url)
    if url.startswith('https://apiv2.vevo.com/video/GB1101300280/streams'):
        return FakeResponse(VEVO_STREAMS, url)
    if url.startswith('https://apiv2.vevo.com/video/GB1101300280'):
        return FakeResponse(VEVO_VIDEO, url)
    if url.startswith('http://svp.vg.no/svp/api/v1/'):
        return FakeResponse(VGTV_API, url)
    if url.startswith('https://video.vice.com/api/v1/graphql'):
        if '%2C+page%3A+2%2C' in url:
            return FakeResponse(VICE_SHOW_PAGE2, url)
        if '%2C+page%3A+1%2C' in url:
            return FakeResponse(VICE_SHOW_PAGE1, url)
        if 'shows%28' in url:
            return FakeResponse(VICE_SHOWS, url)
        if 'articles%28' in url:
            return FakeResponse(VICE_ARTICLES, url)
        return FakeResponse(VICE_VIDEOS, url)
    if url.startswith('https://vms.vice.com/'):
        return FakeResponse(VICE_PREPLAY, url)
    if url.startswith('http://api.viddler.com/api/v2/'):
        return FakeResponse(VIDDLER_API, url)
    if url.startswith('http://videa.hu/player/xml'):
        return FakeResponse(VIDEA_XML, url)
    if url.startswith('https://videocampus.sachsen.de/media/hlsMedium/'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://vimp.oth-regensburg.de/media/ajax/component/boxList/'):
        if 'page=1' in url:
            return FakeResponse(VIMP_AJAX1, url)
        return FakeResponse(VIMP_AJAX0, url)
    if url.startswith('https://public-api.wordpress.com/rest/v1.1/videos/'):
        return FakeResponse(VIDEOPRESS_API, url)
    if url.startswith('https://example.com/vidflex/content.json'):
        return FakeResponse(VIDFLEX_CONTENT, url)
    if url.startswith('https://www.vidio.com/auth'):
        return FakeResponse(VIDIO_AUTH, url)
    if url.startswith('https://api.vidio.com/videos/'):
        return FakeResponse(VIDIO_API, url)
    if url.startswith('https://api.vidio.com/content_profiles/'):
        return FakeResponse(VIDIO_PREMIER_LIST, url)
    if url.startswith('https://api.vidio.com/playlists/p1/videos'):
        return FakeResponse(VIDIO_PREMIER_ENTRIES, url)
    if url.startswith('https://www.vidio.com/api/livestreamings/'):
        return FakeResponse(VIDIO_LIVE, url)
    if url.startswith('https://www.vidio.com/live/204/tokens'):
        return FakeResponse(VIDIO_TOKEN, url)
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
    from yt_dlp.extractor.udemy import UdemyIE, UdemyCourseIE
    from yt_dlp.extractor.udn import UDNEmbedIE
    from yt_dlp.extractor.ufctv import UFCTVIE
    from yt_dlp.extractor.uliza import UlizaPlayerIE, UlizaPortalIE
    from yt_dlp.extractor.uol import UOLIE
    from yt_dlp.extractor.uplynk import UplynkIE, UplynkPreplayIE
    from yt_dlp.extractor.urort import UrortIE
    from yt_dlp.extractor.urplay import URPlayIE
    from yt_dlp.extractor.usatoday import USATodayIE
    from yt_dlp.extractor.ustream import UstreamIE, UstreamChannelIE
    from yt_dlp.extractor.vbox7 import Vbox7IE
    from yt_dlp.extractor.vevo import VevoIE, VevoPlaylistIE
    from yt_dlp.extractor.vgtv import VGTVIE, BTArticleIE, BTVestlendingenIE
    from yt_dlp.extractor.vice import ViceIE, ViceShowIE, ViceArticleIE
    from yt_dlp.extractor.viddler import ViddlerIE
    from yt_dlp.extractor.videa import VideaIE
    from yt_dlp.extractor.videocampus_sachsen import VideocampusSachsenIE, ViMPPlaylistIE
    from yt_dlp.extractor.videopress import VideoPressIE
    from yt_dlp.extractor.vidflex import VidflexIE
    from yt_dlp.extractor.vidio import VidioIE, VidioPremierIE, VidioLiveIE
    from yt_dlp.utils import smuggle_url
    return {
        'udemy': (UdemyIE, 'https://www.udemy.com/java-tutorial/#/lecture/172757'),
        'udemy_course': (UdemyCourseIE, 'https://www.udemy.com/java-tutorial/'),
        'udn': (UDNEmbedIE, 'https://video.udn.com/embed/news/300040'),
        'ufctv': (UFCTVIE, 'https://www.ufc.tv/video/123456'),
        'uliza_player': (UlizaPlayerIE, 'https://player-api.p.uliza.jp/v1/players/timeshift-disabled/pia/admin?type=normal&playerobjectname=ulizaPlayer&name=livestream01_dvr&repeatable=true'),
        'uliza_portal': (UlizaPortalIE, 'https://ulizaportal.jp/pages/005f18b7-e810-5618-cb82-0987c5755d44'),
        'uol': (UOLIE, 'http://mais.uol.com.br/view/15954259'),
        'uplynk': (UplynkIE, 'http://content.uplynk.com/e89eaf2ce9054aa89d92ddb2d817a52e.m3u8'),
        'uplynk_preplay': (UplynkPreplayIE, 'https://xxx.uplynk.com/preplay/e89eaf2ce9054aa89d92ddb2d817a52e.json'),
        'urort': (UrortIE, 'https://urort.p3.no/#!/Band/Gerilja'),
        'urplay': (URPlayIE, 'https://urplay.se/program/203704-ur-samtiden-livet-universum-och-rymdens-markliga-musik-om-vetenskap-kritiskt-tankande-och-motstand'),
        'usatoday': (USATodayIE, 'http://www.usatoday.com/media/cinematic/video/81729424/us-france-warn-syrian-regime-ahead-of-new-peace-talks/'),
        'ustream': (UstreamIE, 'http://www.ustream.tv/recorded/20274954'),
        'ustream_embed': (UstreamIE, 'https://www.ustream.tv/embed/10299409'),
        'ustream_channel': (UstreamChannelIE, 'http://www.ustream.tv/channel/channeljapan'),
        'vbox7': (Vbox7IE, 'http://vbox7.com/play:0946fff23c'),
        'vevo': (VevoIE, 'http://www.vevo.com/watch/hurts/somebody-to-die-for/GB1101300280'),
        'vevo_playlist': (VevoPlaylistIE, 'https://www.vevo.com/watch/playlist/rock123'),
        'vgtv': (VGTVIE, 'http://www.vgtv.no/#!/video/84196/hevnen-er-soet-episode-10-abu'),
        'btarticle': (BTArticleIE, 'http://www.bt.no/nyheter/lokalt/Kjemper-for-internatet-1788214.html'),
        'btvestlendingen': (BTVestlendingenIE, 'http://www.bt.no/spesial/vestlendingen/#!/86588'),
        'vice': (ViceIE, 'https://video.vice.com/en_us/video/pet-cremator/58c69e38a55424f1227dc3f7'),
        'vice_show': (ViceShowIE, 'https://video.vice.com/en_us/show/fck-thats-delicious'),
        'vice_article': (ViceArticleIE, 'https://www.vice.com/en_us/article/on-set-with-the-woman-making-mormon-porn-in-utah'),
        'viddler': (ViddlerIE, 'http://www.viddler.com/v/43903784'),
        'videa': (VideaIE, 'http://videa.hu/videok/allatok/az-orult-kigyasz-285-kigyot-kigyo-8YfIAjxwWGwT8HVQ'),
        'videocampus': (VideocampusSachsenIE, 'https://videocampus.sachsen.de/video/Was-ist-selbstgesteuertes-Lernen/fc99c527e4205b121cb7c74433469262'),
        'vimp_playlist': (ViMPPlaylistIE, 'https://vimp.oth-regensburg.de/channel/Designtheorie-1-SoSe-2020/3'),
        'videopress': (VideoPressIE, 'https://videopress.com/embed/kUJmAcSf'),
        'vidflex': (VidflexIE, 'https://video.hockeycanada.ca/en/c/nwt-micd-up-with-jamie-lee-rattray.107486'),
        'vidio': (VidioIE, 'http://www.vidio.com/watch/165683-dj_ambred-booyah-live-2015'),
        'vidio_premier': (VidioPremierIE, 'https://www.vidio.com/premier/2885/badai-pasti-berlalu'),
        'vidio_premier_smuggled': (VidioPremierIE, smuggle_url(
            'https://www.vidio.com/premier/2885/badai-pasti-berlalu',
            {'url': 'https://api.vidio.com/playlists/p1/videos', 'id': 'p1', 'title': 'Playlist One'})),
        'vidio_live': (VidioLiveIE, 'https://www.vidio.com/live/204-sctv'),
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
        if key in ('ufctv',):
            # ImgGamingBaseIE._real_initialize raises login-required when no
            # Authorization header is set; the C++ port skips the login gate.
            cls._real_initialize = lambda self: None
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
