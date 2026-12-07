"""Oracle for the C++ group17 port: run Python yt-dlp's real extractors
on the same fixtures the C++ tests embed, and dump JSON.

Usage: python3 cpp/scripts/oracle_group17.py [case ...]
"""
import io
import json
import os
import sys

sys.path.insert(0, '/home/hatch/workspace/yt-dlp-cpp/yt-dlp-src')
sys.path.insert(0, '/home/hatch/workspace/yt-dlp-cpp/yt-dlp-src/test')
from test.helper import FakeYDL
from yt_dlp.extractor.common import InfoExtractor
from yt_dlp.extractor.xhamster import _ByteGenerator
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


def _xh_encrypt(plain, algo_id, seed):
    gen = _ByteGenerator(algo_id, seed)
    cipher = bytes(b ^ next(gen) for b in plain.encode('latin-1'))
    return (bytes([algo_id]) + seed.to_bytes(4, 'little', signed=True) + cipher).hex()


XHAMSTER_HLS_HEX = _xh_encrypt('https://cdn.example.com/xh/index.m3u8', 1, 12345)
XHAMSTER_STD_HEX = _xh_encrypt('720p', 2, -987654321)

XHAMSTER_PAGE = None  # built below with json.dumps


def _xh_page():
    import json as _json
    initials = {
        "videoModel": {
            "title": "XH title", "description": "XH desc", "created": 1350194821,
            "author": {"name": "XH user", "pageURL": "https://xhamster.com/users/xhuser"},
            "thumbURL": "https://cdn.example.com/xh-thumb.jpg", "duration": 893,
            "views": 12345, "rating": {"likes": 100, "dislikes": 5}, "comments": 42,
            "categories": [{"name": "Cat1"}, {"name": "Cat2"}],
            "sources": {
                "mp4": {"720p": "https://cdn.example.com/xh-720.mp4",
                        "360p": "https://cdn.example.com/xh-360.mp4"},
                "download": {"720p": {"size": 1234567}, "360p": {"size": 500000}},
            },
        },
        "xplayerSettings": {
            "sources": {
                "hls": {"url": XHAMSTER_HLS_HEX,
                        "fallback": "https://cdn.example.com/xh-fallback.m3u8"},
                "standard": {"mp4": [{"url": "https://xhcdn.example.com/%s/video.mp4" % XHAMSTER_STD_HEX,
                                      "fallback": "https://cdn.example.com/xh-std-fb.mp4",
                                      "quality": "720p", "label": "720p"}]},
            },
        },
    }
    return ("<html><head><title>XH</title></head><body>\n"
            "<script>window.initials = " + _json.dumps(initials) + ";</script>\n</body></html>")


XHAMSTER_PAGE = _xh_page()

XHAMSTER_OLD_PAGE = """<html><head><title>Old title - xHamster.com</title></head><body>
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
</body></html>"""

XHAMSTER_EMBED_PAGE = """<html><body>
<a href="https://xhamster.com/videos/test-video-3328539">watch</a>
</body></html>"""

XHAMSTER_USER_P1 = """<html><body>
<a class="video-thumb__image-container" href="https://xhamster.com/videos/vid-one-111">one</a>
<a class="video-thumb__image-container" href="https://xhamster.com/videos/vid-two-222">two</a>
<a data-page="next" href="https://xhamster.com/users/testuser/videos/2">next</a>
</body></html>"""

XHAMSTER_USER_P2 = """<html><body>
<a class="video-thumb__image-container" href="https://xhamster.com/videos/vid-three-333">three</a>
</body></html>"""

YOUKU_UPS = """{"data": {"video": {"title": "Youku title", "seconds": 702.08, "logo": "https://cdn.example.com/youku.jpg", "username": "Youku user", "userid": 38465621, "tags": ["t1", "t2"]}, "uploader": {"homepage": "https://www.youku.com/profile/index/?uid=UMTUzODYyNDg0"}, "stream": [{"m3u8_url": "https://cdn.example.com/youku-720.m3u8", "stream_type": "mp4hd", "size": 12345678, "width": 1280, "height": 720}, {"m3u8_url": "https://cdn.example.com/youku-tail.m3u8", "stream_type": "mp4", "size": 100, "channel_type": "tail"}, {"m3u8_url": "https://cdn.example.com/youku-360.m3u8", "stream_type": "flvhd", "size": 5000000, "width": 640, "height": 360}]}}"""

YOUKU_SHOW_PAGE = """<html><head>
<meta name="description" content="Show title, more stuff">
</head><body>
<script>var PageConfig = {"showid": "show123"};</script>
<div class="p-intro"><div class="intro-more">Show description here</div></div>
</body></html>"""

YOUKU_SHOW_MODULE = """cb({"html": "<div class=\\"p-drama-grid\\"><a href=\\"//v.youku.com/v_show/id_X111.html\\">ep1</a><a href=\\"//v.youku.com/v_show/id_X222.html\\">ep2</a></div><div id=\\"reload_1\\"></div><ul><li data-id=\\"reload_1\\"></li><li data-id=\\"reload_2\\"></li></ul>"})"""

YOUKU_SHOW_EPISODE = """cb({"html": "<div class=\\"p-drama-grid\\"><a href=\\"//v.youku.com/v_show/id_X333.html\\">ep3</a></div>"})"""

ZAN_PAGE = """<html><head>
<meta name="csrf-token" content="csrf123">
<meta name="vod-pct" content="pct456">
<meta name="live-player-token" content="token789">
<meta name="live-url" content="https://cdn.example.com/zan/index.m3u8">
<meta name="open-live-date" content="2022-02-28T00:00:00+09:00">
<meta property="og:title" content="Zan OG title">
</head><body>
<div class="linkTxt"><a class="d-flex align-items-center" href="https://www.zan-live.com/en/live/detail/1797">Detail</a></div>
</body></html>"""

ZAN_PAGE_MA = """<html><head>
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
</body></html>"""

ZAN_STATUS = """{"isSuccess": true, "result": {"isFinished": false, "canPlay": true, "isVod": true, "srvTime": 1646060400}}"""

ZAN_M3U8 = """#EXTM3U
#EXT-X-VERSION:3
#EXT-X-STREAM-INF:BANDWIDTH=800000,RESOLUTION=640x360,DISPLAY-NAME="360p"
https://cdn.example.com/zan-360.m3u8
#EXT-X-STREAM-INF:BANDWIDTH=2500000,RESOLUTION=1280x720,DISPLAY-NAME="720p"
https://cdn.example.com/zan-720.m3u8
"""

ZAN_DETAIL = """<html><head>
<meta property="og:title" content="Zan detail title">
<meta property="og:image" content="https://cdn.example.com/zan-thumb.jpg">
</head><body>
<div class="p-eventinfo__detail"><div class="groupDetail">Zan event description</div></div>
</body></html>"""

YM_TRACK = """{"track": {"id": 4878838, "title": "Track title", "durationMs": 193040, "fileSize": 1234567, "albums": [{"id": 540508, "title": "Album title", "year": 2009, "genre": "pop", "coverUri": "avatars.yandex.net/get-music-content/123/abc%%", "artists": [{"name": "Album Artist"}], "trackPosition": {"volume": 1, "index": 3}}], "artists": [{"name": "Track Artist"}]}}"""

YM_TRACK_DL = """{"codec": "mp3", "bitrate": 192, "src": "https://music.yandex.ru/api/v2.1/handlers/track/4878838:540508/download-src"}"""

YM_TRACK_FD = """{"host": "storage.mds.yandex.net", "path": "/get-mp3/abc/def.mp3", "ts": "ts123", "s": "s456"}"""

YM_ALBUM = """{"title": "Album title", "id": 540508, "year": 2009, "artists": [{"name": "Album Artist"}], "volumes": [[{"id": 1, "albums": [{"id": 540508}]}, {"id": 2, "albums": [{"id": 540508}]}]]}"""

YM_PLAYLIST = """{"playlist": {"title": "PL title", "description": "PL desc", "tracks": [{"id": 1, "albums": [{"id": 540508}]}, {"id": 2, "albums": [{"id": 540508}]}], "trackIds": [1, 2, 3]}}"""

YM_TRACK_ENTRIES = """[{"id": 3, "albums": [{"id": 540508}]}]"""

YM_ARTIST_TRACKS = """{"artist": {"name": "Artist Name"}, "tracks": [{"id": 10, "albums": [{"id": 540508}]}, {"id": 11, "albums": [{"id": 540508}]}], "trackIds": [10, 11]}"""

YM_ARTIST_ALBUMS = """{"artist": {"name": "Artist Name"}, "albums": [{"id": 540508}, {"id": 540509}]}"""

YAHOO_SEARCH_P1 = """{"results": [{"rurl": "https://news.yahoo.com/video/a-104538833.html"}, {"rurl": "https://news.yahoo.com/video/b-104538834.html"}], "m": {"last": 29, "total": 60}}"""

YAHOO_SEARCH_P2 = """{"results": [{"rurl": "https://news.yahoo.com/video/c-104538835.html"}], "m": {"last": 59, "total": 60}}"""

ZDF_TOKEN = """{"type": "Bearer", "token": "tok123", "expires": 9999999999}"""

ZDF_GRAPHQL_VIDEO = """{"data": {"videoByCanonical": {"canonical": "vid1", "title": "ZDF title", "leadParagraph": "ZDF desc", "editorialDate": "2026-05-19T00:00:00.000Z", "teaser": {"description": "teaser desc", "image": {"list": {"2400x1350": "https://www.zdf.de/assets/img~2400x1350?cb=1", "original": "https://www.zdf.de/assets/img~original?cb=1"}}}, "episodeInfo": {"episodeNumber": 5, "seasonNumber": 2023}, "smartCollection": {"canonical": "series-100", "title": "ZDF series"}, "currentMedia": {"nodes": [{"ptmdTemplate": "https://api.zdf.de/tmd/2/android_native_6/vod/ptmd/mediathek/250328_sendung_hsh/3", "duration": 5304000, "aspectRatio": "16:9", "streamAnchorTags": {"nodes": [{"anchorOffset": 0, "anchorLabel": "Start"}, {"anchorOffset": 60, "anchorLabel": "Middle"}]}, "vodMediaType": "VOD", "label": "x", "id": "m1"}]}}}}"""

ZDF_PTMD = """{"basename": "260519_2015_sendung_his", "attributes": {"duration": {"value": 5304000}}, "captions": [{"uri": "https://cdn.example.com/zdf-de.vtt", "language": "deu"}], "priorityList": [{"formitaeten": [{"type": "h264_aac_mp4_http_na_na", "qualities": [{"highestVerticalResolution": 720, "mimeCodec": "avc1.64001f, mp4a.40.2", "audio": {"tracks": [{"uri": "https://cdn.example.com/zdf-720.mp4", "class": "main", "language": "deu", "filesize": 12345678}, {"uri": "https://cdn.example.com/zdf-720-ad.mp4", "class": "ad", "language": "deu"}]}}]}]}, {"formitaeten": [{"type": "hls", "qualities": [{"highestVerticalResolution": 1080, "mimeCodec": "avc1.640028, mp4a.40.2", "audio": {"tracks": [{"uri": "https://cdn.example.com/zdf/index.m3u8", "class": "main", "language": "deu"}]}}]}]}]}"""

ZDF_GRAPHQL_VIDEO_NULL = """{"data": {"videoByCanonical": null}}"""

ZDF_FALLBACK = """{"document": {"titel": "FB title", "beschreibung": "FB desc", "date": "2026-06-13T00:00:00.000Z", "streamApiUrlAndroid": "https://api.zdf.de/tmd/2/android_native_6/vod/ptmd/mediathek/fb123", "teaserBild": {"2400x1350": {"url": "https://cdn.example.com/fb.jpg", "width": 2400, "height": 1350}}, "captions": [{"uri": "https://cdn.example.com/fb-de.vtt", "language": "deu"}]}, "meta": {"editorialDate": "2026-06-13T00:00:00.000Z"}}"""

ZDF_CHANNEL_COLLECTION = """{"data": {"smartCollectionByCanonical": {"title": "Channel title", "infoText": "Channel desc", "video": {"sharingUrl": "https://www.zdf.de/video/dokus/vid-x", "canonical": "vid-x"}, "seasons": {"seasons": [{"number": 2026}]}}}}"""

ZDF_CHANNEL_SEASON = """{"data": {"smartCollectionByCanonical": {"seasons": {"nodes": [{"episodes": {"nodes": [{"sharingUrl": "https://www.zdf.de/video/dokus/ep1", "canonical": "ep1", "teaser": {"title": "Ep 1"}, "leadParagraph": "Ep desc", "editorialDate": "2026-05-19T00:00:00.000Z", "episodeInfo": {"episodeNumber": 1, "seasonNumber": 2026}}], "pageInfo": {"hasNextPage": false, "endCursor": null}}}]}}}}"""

ZING_SONG = """{"data": {"encodeId": "ZWZB9WAB", "title": "Song title", "alias": "Song alias", "thumbnail": "https://cdn.example.com/zing.jpg", "thumbnailM": "https://cdn.example.com/zing-m.jpg", "duration": 255, "artistsNames": "Artist One", "artists": [{"name": "Artist One"}], "album": {"name": "Album name", "title": "Album title", "artistsNames": "Artist One"}, "genres": [{"name": "Pop"}]}}"""

ZING_STREAMING = """{"data": {"128": "https://cdn.example.com/zing-128.mp3", "320": "https://cdn.example.com/zing-320.mp3", "hls": {"720": "https://cdn.example.com/zing/index.m3u8"}}}"""

ZING_STREAMING_MP3ONLY = """{"data": {"128": "https://cdn.example.com/zing-128.mp3", "320": "https://cdn.example.com/zing-320.mp3"}}"""

ZING_LYRIC = """{"data": {"file": "https://cdn.example.com/zing.lrc"}}"""

ZING_VIDEO = """{"data": {"encodeId": "ZO8ZF7C7", "title": "Video title", "alias": "Video alias", "thumbnail": "https://cdn.example.com/zing-v.jpg", "thumbnailM": "https://cdn.example.com/zing-v-m.jpg", "duration": 207, "artistsNames": "K-ICM, RYO", "artists": [{"name": "K-ICM"}, {"name": "RYO"}], "album": {"name": "Video album", "title": "Video album", "artistsNames": "K-ICM, RYO"}, "streaming": {}}}"""

ZING_VIDEO_INFO = """{"source": {"720": "https://cdn.example.com/zing-v-720.mp4", "1080": "https://cdn.example.com/zing-v-1080.mp4"}}"""

ZING_ALBUM = """{"data": {"id": "ZOC7WUZC", "encodeId": "ZOC7WUZC", "name": "Album title", "title": "Album title", "song": {"items": [{"link": "/bai-hat/Song-One/ZWZB9WAB.html"}, {"link": "/bai-hat/Song-Two/ZWZB9WAC.html"}]}}}"""

ZING_CHART = """{"data": {"RTChart": {"items": [{"link": "/bai-hat/A/ZWZB9WAB.html"}, {"link": "/bai-hat/B/ZWZB9WAC.html"}]}}}"""

ZING_TOP100 = """{"data": {"vn": {"items": [{"link": "/bai-hat/A/ZWZB9WAB.html"}]}, "us": {"items": [{"link": "/bai-hat/B/ZWZB9WAC.html"}]}}}"""

ZING_CHART_NEW = """{"data": {"items": [{"link": "/bai-hat/A/ZWZB9WAB.html"}]}}"""

ZING_WEEK_CHART = """{"data": {"items": [{"link": "/bai-hat/A/ZWZB9WAB.html"}, {"link": "/bai-hat/B/ZWZB9WAC.html"}], "country": "vn"}}"""

ZING_CHART_MV = """{"data": {"items": [{"link": "/video-clip/A/ZO8ZF7C7.html"}, {"link": "/video-clip/B/ZO8ZF7C8.html"}], "hasMore": false, "total": 2}}"""

ZING_USER_INFO = """{"data": {"id": "IWZ98609", "name": "Mr. Siro", "biography": "Bio here", "sections": [{"sectionId": "aAlbum", "items": [{"link": "/album/A/ZWZAEZZD.html"}]}, {"sectionId": "aSingle", "items": [{"link": "/bai-hat/S/ZWZB9WAB.html"}]}]}}"""

ZING_USER_SONGS = """{"data": {"items": [{"link": "/bai-hat/A/ZWZB9WAB.html"}], "hasMore": false, "total": 1}}"""

ZING_NEW_RELEASE = """{"data": [{"link": "/bai-hat/A/ZWZB9WAB.html"}, {"link": "/bai-hat/B/ZWZB9WAC.html"}]}"""

ZING_HUB = """{"data": {"title": "Hub title", "description": "Hub desc", "sections": [{"sectionId": "hub", "items": [{"link": "/bai-hat/A/ZWZB9WAB.html"}, {"link": "/bai-hat/B/ZWZB9WAC.html"}]}, {"sectionId": "other", "items": [{"link": "/bai-hat/C/ZWZB9WAD.html"}]}]}}"""

ZING_RADIO = """{"data": {"streaming": "https://cdn.example.com/zing-radio/index.m3u8", "title": "Radio title", "thumbnail": "https://cdn.example.com/radio.jpg", "thumbnailM": "https://cdn.example.com/radio-m.jpg", "activeUsers": 1234, "totalReaction": 56, "description": "Radio desc"}}"""

ZING_PODCAST_INFO = """{"data": {"title": "Podcast title", "description": "Podcast desc"}}"""

ZING_PODCAST_LIST = """{"data": {"items": [{"link": "/eps/Ep-One/ZZD9ACWI.html"}], "hasMore": false, "total": 1}}"""

ZING_CGRS = """{"data": {"items": [{"link": "/pgr/Pod-One/68Z9W66B.html"}, {"link": "/pgr/Pod-Two/68Z9W66C.html"}]}}"""

ZATTOO_CHANNELS = """{"channel_groups": [{"channels": [{"cid": "cid123", "display_alias": "srf1"}, {"cid": "cid456", "display_alias": "zdf"}]}]}"""

ZATTOO_PROGRAM = """{"programs": [{"cid": "cid123", "t": "Program title", "et": "Episode title", "d": "Program desc", "i_url": "https://cdn.example.com/zattoo.jpg", "channel_name": "ZDF HD", "e_no": 1655, "s_no": null, "year": 2022, "c": ["cat1"], "g": ["tag1", "tag2"]}]}"""

ZATTOO_WATCH_DASH = """{"stream": {"watch_urls": [{"url": "https://cdn.example.com/zattoo/manifest.mpd", "maxrate": 5000, "audio_channel": "A"}]}}"""

ZATTOO_WATCH_HLS = """{"stream": {"watch_urls": [{"url": "https://cdn.example.com/zattoo/index.m3u8", "maxrate": 3000, "audio_channel": "B"}]}}"""

ZATTOO_PLAYLIST = """{"recordings": [{"program_id": 250170418, "id": 193615508}, {"program_id": 1, "id": 2}]}"""

ZATTOO_MOVIE = """{"title": "Movie title", "description": "Movie desc", "duration": 5400, "year": 2021, "episode_number": null, "season_number": null, "categories": ["cat"], "terms_catalog": [{"terms": [{"token": "tok123"}]}], "type": "movie"}"""

PAGES = {
    'https://xhamster.com/videos/femaleagent-shy-beauty-takes-the-bait-1509445': XHAMSTER_PAGE,
    'http://xhamster.com/movies/5667973/.html': XHAMSTER_OLD_PAGE,
    'http://xhamster.com/xembed.php?video=3328539': XHAMSTER_EMBED_PAGE,
    'https://xhamster.com/users/testuser/videos/1': XHAMSTER_USER_P1,
    'https://xhamster.com/users/testuser/videos/2': XHAMSTER_USER_P2,
    'http://list.youku.com/show/id_zc7c670be07ff11e48b3f.html': YOUKU_SHOW_PAGE,
    'https://www.zan-live.com/en/live/play/1797/663': ZAN_PAGE,
    'https://www.zan-live.com/en/live/play/1797/664': ZAN_PAGE_MA,
    'https://www.zan-live.com/en/live/detail/1797': ZAN_DETAIL,
    'https://www.zdf.de/sport/das-aktuelle-sportstudio-220': '',  # _request_webpage only
}


class FakeResponse:
    def __init__(self, text, url, headers=None):
        self._io = io.BytesIO(text.encode('utf-8') if isinstance(text, str) else text)
        self.headers = headers or {}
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
    data_s = data.decode('utf-8', 'replace') if isinstance(data, (bytes, bytearray)) else (data or '')
    # XHamster
    if url.startswith('https://cdn.example.com/xh/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/xh-fallback.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    # Youku
    if url.startswith('https://log.mmstat.com/eg.js'):
        return FakeResponse('', url, headers={'etag': '"cna-test-123"'})
    if url.startswith('https://ups.youku.com/ups/get.json'):
        return FakeResponse(YOUKU_UPS, url)
    if url.startswith('http://list.youku.com/show/module'):
        return FakeResponse(YOUKU_SHOW_MODULE, url)
    if url.startswith('http://list.youku.com/show/episode'):
        return FakeResponse(YOUKU_SHOW_EPISODE, url)
    # Zan
    if url.startswith('https://www.zan-live.com/api/live/'):
        return FakeResponse(ZAN_STATUS, url)
    if url.startswith('https://cdn.example.com/zan/index.m3u8'):
        return FakeResponse(ZAN_M3U8, url)
    # YandexMusic
    if url.startswith('https://music.yandex.ru/handlers/track.jsx'):
        return FakeResponse(YM_TRACK, url)
    if url.startswith('https://music.yandex.ru/handlers/album.jsx'):
        return FakeResponse(YM_ALBUM, url)
    if url.startswith('https://music.yandex.ru/handlers/playlist.jsx'):
        return FakeResponse(YM_PLAYLIST, url)
    if url.startswith('https://music.yandex.ru/handlers/track-entries.jsx'):
        return FakeResponse(YM_TRACK_ENTRIES, url)
    if url.startswith('https://music.yandex.ru/handlers/artist.jsx'):
        if 'what=albums' in url:
            return FakeResponse(YM_ARTIST_ALBUMS, url)
        return FakeResponse(YM_ARTIST_TRACKS, url)
    if '/download/m' in url and 'music.yandex.ru/api/v2.1/handlers/track/' in url:
        return FakeResponse(YM_TRACK_DL, url)
    if url.startswith('https://music.yandex.ru/api/v2.1/handlers/track/4878838:540508/download-src'):
        return FakeResponse(YM_TRACK_FD, url)
    # Yahoo search
    if url.startswith('https://video.search.yahoo.com/search/'):
        if 'b=30' in url:
            return FakeResponse(YAHOO_SEARCH_P2, url)
        return FakeResponse(YAHOO_SEARCH_P1, url)
    # ZDF
    if url.startswith('https://zdf-prod-futura.zdf.de/mediathekV2/token'):
        return FakeResponse(ZDF_TOKEN, url)
    if url.startswith('https://zdf-prod-futura.zdf.de/mediathekV2/document/'):
        return FakeResponse(ZDF_FALLBACK, url)
    if url.startswith('https://api.zdf.de/graphql'):
        if 'operationName=seasonByCanonical' in url:
            return FakeResponse(ZDF_CHANNEL_SEASON, url)
        if 'operationName=GetSmartCollectionByCanonical' in url:
            return FakeResponse(ZDF_CHANNEL_COLLECTION, url)
        if 'wildberger' in data_s:
            return FakeResponse(ZDF_GRAPHQL_VIDEO_NULL, url)
        return FakeResponse(ZDF_GRAPHQL_VIDEO, url)
    if url.startswith('https://api.zdf.de/tmd/2/'):
        return FakeResponse(ZDF_PTMD, url)
    if url.startswith('https://cdn.example.com/zdf/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    # ZingMp3
    if url.startswith('https://zingmp3.vn/api/v2/page/get/song'):
        return FakeResponse(ZING_SONG, url)
    if url.startswith('https://zingmp3.vn/api/v2/page/get/video'):
        return FakeResponse(ZING_VIDEO, url)
    if url.startswith('https://zingmp3.vn/api/v2/song/get/streaming'):
        return FakeResponse(ZING_STREAMING, url)
    if url.startswith('https://zingmp3.vn/api/v2/lyric/get/lyric'):
        return FakeResponse(ZING_LYRIC, url)
    if url.startswith('http://api.mp3.zing.vn/api/mobile/video/getvideoinfo'):
        return FakeResponse(ZING_VIDEO_INFO, url)
    if url.startswith('https://zingmp3.vn/api/v2/page/get/playlist'):
        return FakeResponse(ZING_ALBUM, url)
    if url.startswith('https://zingmp3.vn/api/v2/page/get/chart-home'):
        return FakeResponse(ZING_CHART, url)
    if url.startswith('https://zingmp3.vn/api/v2/page/get/top-100'):
        return FakeResponse(ZING_TOP100, url)
    if url.startswith('https://zingmp3.vn/api/v2/page/get/newrelease-chart'):
        return FakeResponse(ZING_CHART_NEW, url)
    if url.startswith('https://zingmp3.vn/api/v2/page/get/week-chart'):
        return FakeResponse(ZING_WEEK_CHART, url)
    if url.startswith('https://zingmp3.vn/api/v2/video/get/list'):
        return FakeResponse(ZING_CHART_MV, url)
    if url.startswith('https://zingmp3.vn/api/v2/page/get/artist'):
        return FakeResponse(ZING_USER_INFO, url)
    if url.startswith('https://zingmp3.vn/api/v2/song/get/list'):
        return FakeResponse(ZING_USER_SONGS, url)
    if url.startswith('https://zingmp3.vn/api/v2/chart/get/new-release'):
        return FakeResponse(ZING_NEW_RELEASE, url)
    if url.startswith('https://zingmp3.vn/api/v2/page/get/hub-detail'):
        return FakeResponse(ZING_HUB, url)
    if url.startswith('https://zingmp3.vn/api/v2/livestream/get/info'):
        return FakeResponse(ZING_RADIO, url)
    if url.startswith('https://zingmp3.vn/api/v2/page/get/podcast-program'):
        return FakeResponse(ZING_PODCAST_INFO, url)
    if url.startswith('https://zingmp3.vn/api/v2/podcast/episode/get/list'):
        return FakeResponse(ZING_PODCAST_LIST, url)
    if url.startswith('https://zingmp3.vn/api/v2/page/get/podcast-categories'):
        return FakeResponse(ZING_CGRS, url)
    if url.startswith('https://zingmp3.vn/api/v2/podcast/program/get/top-episode'):
        return FakeResponse(ZING_CGRS, url)
    if url.startswith('https://zingmp3.vn/api/v2/podcast/program/get/list-by-type'):
        return FakeResponse(ZING_CGRS, url)
    if url.startswith('https://zingmp3.vn/api/v2/page/get/podcast-category'):
        return FakeResponse(ZING_PODCAST_INFO, url)
    if url.startswith('https://zingmp3.vn/api/v2/podcast/program/get/list-by-cate'):
        return FakeResponse(ZING_PODCAST_LIST, url)
    if url.startswith('https://cdn.example.com/zing/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/zing-radio/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    # Zattoo
    if url.endswith('/token.json'):
        return FakeResponse('{"session_token": "sess-tok"}', url)
    if url.endswith('/zapi/v3/session/hello'):
        return FakeResponse('{}', url)
    if '/zapi/v2/cached/channels/' in url:
        return FakeResponse(ZATTOO_CHANNELS, url)
    if '/zapi/v2/cached/program/power_details/' in url:
        return FakeResponse(ZATTOO_PROGRAM, url)
    if '/zapi/watch/' in url or '/zapi/v3/watch/replay/' in url:
        if 'stream_type=dash' in data_s:
            return FakeResponse(ZATTOO_WATCH_DASH, url)
        return FakeResponse(ZATTOO_WATCH_HLS, url)
    if url.startswith('https://zattoo.com/zapi/v2/playlist') or '/zapi/v2/playlist' in url:
        return FakeResponse(ZATTOO_PLAYLIST, url)
    if '/zapi/vod/movies/' in url:
        return FakeResponse(ZATTOO_MOVIE, url)
    if url.startswith('https://cdn.example.com/zattoo/manifest.mpd'):
        return FakeResponse(MPD, url)
    if url.startswith('https://cdn.example.com/zattoo/index.m3u8'):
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
    import itertools
    import types
    if isinstance(obj, (types.GeneratorType, itertools.islice)):
        return [materialize(x) for x in obj]
    if isinstance(obj, dict):
        return {k: materialize(v) for k, v in obj.items()}
    if isinstance(obj, (list, tuple)):
        return [materialize(x) for x in obj]
    return obj


def dump(obj):
    return json.dumps(materialize(obj), indent=1, sort_keys=True, default=str, ensure_ascii=False)


def get_ie(cls):
    from yt_dlp.extractor.xhamster import XHamsterIE, XHamsterEmbedIE, XHamsterUserIE
    from yt_dlp.extractor.youku import YoukuIE, YoukuShowIE
    from yt_dlp.extractor.zan import ZanIE
    from yt_dlp.extractor.yandexmusic import (YandexMusicTrackIE, YandexMusicAlbumIE,
                                              YandexMusicPlaylistIE, YandexMusicArtistTracksIE,
                                              YandexMusicArtistAlbumsIE)
    from yt_dlp.extractor.yahoo import YahooSearchIE
    from yt_dlp.extractor.zdf import ZDFIE, ZDFChannelIE
    from yt_dlp.extractor.zingmp3 import (ZingMp3IE, ZingMp3AlbumIE, ZingMp3ChartHomeIE,
                                          ZingMp3WeekChartIE, ZingMp3ChartMusicVideoIE,
                                          ZingMp3UserIE, ZingMp3HubIE, ZingMp3LiveRadioIE,
                                          ZingMp3PodcastEpisodeIE, ZingMp3PodcastIE)
    from yt_dlp.extractor.zattoo import (ZattooIE, ZattooLiveIE, ZattooRecordingsIE,
                                         ZattooMoviesIE, NetPlusTVIE)
    return {
        'xhamster': (XHamsterIE, 'https://xhamster.com/videos/femaleagent-shy-beauty-takes-the-bait-1509445', {}, None),
        'xhamster_old': (XHamsterIE, 'http://xhamster.com/movies/5667973/.html', {}, None),
        'xhamster_embed': (XHamsterEmbedIE, 'http://xhamster.com/xembed.php?video=3328539', {}, None),
        'xhamster_user': (XHamsterUserIE, 'https://xhamster.com/users/testuser/videos', {}, None),
        'youku': (YoukuIE, 'http://v.youku.com/v_show/id_XOTUxMzg4NDMy.html', {}, None),
        'youku_show': (YoukuShowIE, 'http://list.youku.com/show/id_zc7c670be07ff11e48b3f.html', {}, None),
        'zan': (ZanIE, 'https://www.zan-live.com/en/live/play/1797/663', {}, None),
        'zan_multiangle': (ZanIE, 'https://www.zan-live.com/en/live/play/1797/664', {'extractor_args': {'zan': {'split_angles': ['true']}}}, None),
        'yandexmusic_track': (YandexMusicTrackIE, 'http://music.yandex.ru/album/540508/track/4878838', {}, None),
        'yandexmusic_album': (YandexMusicAlbumIE, 'http://music.yandex.ru/album/540508', {}, None),
        'yandexmusic_playlist': (YandexMusicPlaylistIE, 'http://music.yandex.ru/users/music.partners/playlists/1245', {}, None),
        'yandexmusic_artist_tracks': (YandexMusicArtistTracksIE, 'https://music.yandex.ru/artist/617526/tracks', {}, None),
        'yandexmusic_artist_albums': (YandexMusicArtistAlbumsIE, 'https://music.yandex.ru/artist/617526/albums', {}, None),
        'yahoo_search': (YahooSearchIE, 'yvsearch2:test query', {}, None),
        'zdf': (ZDFIE, 'https://www.zdf.de/video/dokus/ein-tag-im-juli---ahrtalflut-2021-movie-100/terra-x-history-ein-tag-im-juli-ahrtalflut-2021-100', {}, None),
        'zdf_fallback': (ZDFIE, 'https://www.zdfheute.de/video/heute-journal/wildberger-ki-einsatz-rede-texte-100.html', {}, None),
        'zdf_channel': (ZDFChannelIE, 'https://www.zdf.de/sport/das-aktuelle-sportstudio-220', {}, None),
        'zingmp3': (ZingMp3IE, 'https://mp3.zing.vn/bai-hat/Xa-Mai-Xa-Bao-Thy/ZWZB9WAB.html', {}, None),
        'zingmp3_video': (ZingMp3IE, 'https://zingmp3.vn/video-clip/Suong-Hoa-Dua-Loi-K-ICM-RYO/ZO8ZF7C7.html', {}, None),
        'zingmp3_album': (ZingMp3AlbumIE, 'https://zingmp3.vn/album/Ca-Phe-Quan-Quen-Hoang-Dung-My-Anh-Da-LAB-Thinh-Suy/ZOC7WUZC.html', {}, None),
        'zingmp3_chart': (ZingMp3ChartHomeIE, 'https://zingmp3.vn/zing-chart', {}, None),
        'zingmp3_top100': (ZingMp3ChartHomeIE, 'https://zingmp3.vn/top100', {}, None),
        'zingmp3_new': (ZingMp3ChartHomeIE, 'https://zingmp3.vn/moi-phat-hanh', {}, None),
        'zingmp3_week': (ZingMp3WeekChartIE, 'https://zingmp3.vn/zing-chart-tuan/Bai-hat-Viet-Nam/IWZ9Z08I.html', {}, None),
        'zingmp3_chart_mv': (ZingMp3ChartMusicVideoIE, 'https://zingmp3.vn/the-loai-video/Viet-Nam/IWZ9Z08I.html', {}, None),
        'zingmp3_user_songs': (ZingMp3UserIE, 'https://zingmp3.vn/Mr-Siro/bai-hat', {}, None),
        'zingmp3_user_album': (ZingMp3UserIE, 'https://zingmp3.vn/Mr-Siro/album', {}, None),
        'zingmp3_new_release': (ZingMp3UserIE, 'https://zingmp3.vn/new-release/song', {}, None),
        'zingmp3_hub': (ZingMp3HubIE, 'https://zingmp3.vn/hub/Nhac-Moi/IWZ9Z0CA.html', {}, None),
        'zingmp3_radio': (ZingMp3LiveRadioIE, 'https://zingmp3.vn/liveradio/IWZ979UB.html', {}, None),
        'zingmp3_podcast': (ZingMp3PodcastEpisodeIE, 'https://zingmp3.vn/pgr/Nhac-Moi-Moi-Ngay/68Z9W66B.html', {}, None),
        'zingmp3_podcast_cgr': (ZingMp3PodcastIE, 'https://zingmp3.vn/cgr', {}, None),
        'zattoo': (ZattooIE, 'https://zattoo.com/program/zdf/250170418', {}, 'pgh-test'),
        'zattoo_live': (ZattooLiveIE, 'https://zattoo.com/live/srf1', {}, 'pgh-test'),
        'zattoo_recordings': (ZattooRecordingsIE, 'https://zattoo.com/recordings?recording=193615508', {}, 'pgh-test'),
        'zattoo_movies': (ZattooMoviesIE, 'https://zattoo.com/vod/movies/7521', {}, 'pgh-test'),
        'netplus_video': (NetPlusTVIE, 'https://netplus.tv/program/daserste/210177916', {}, 'pgh-test'),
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
        cls, url, ydl_params, pgh = get_ie(key)
        ydl = FakeYDL(ydl_params or {})
        ie = cls(ydl)
        if pgh:
            ie._power_guide_hash = pgh
        try:
            info = ie.extract(url)
        except Exception as e:
            print(f'=== {key}: ERROR {type(e).__name__}: {e}')
            continue
        print(f'=== {key} ===')
        print(dump(info))


if __name__ == '__main__':
    main()
