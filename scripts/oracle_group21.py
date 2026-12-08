"""Oracle for the C++ group21 port: run Python yt-dlp's real extractors
on the same fixtures the C++ tests embed, and dump JSON.

Usage: python3 cpp/scripts/oracle_group21.py [case ...]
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
from yt_dlp.utils import ExtractorError, PagedList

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

# ---- DPlay / Discovery ----
DPLAY_TOKEN = {"data": {"attributes": {"token": "disco-token-123"}}}
DPLAY_VIDEO = {"data": {
    "id": "13628",
    "attributes": {
        "name": "Svensken lär sig njuta av livet",
        "description": "DPlay desc",
        "videoDuration": 2649856,
        "publishStart": "2013-04-08T10:00:00Z",
        "seasonNumber": 1,
        "episodeNumber": 1,
    }},
    "included": [
        {"type": "channel", "attributes": {"name": "Kanal 5"}},
        {"type": "image", "attributes": {"src": "https://cdn.example.com/dplay/thumb.jpg", "width": 640, "height": 360}},
        {"type": "show", "attributes": {"name": "Nugammalt - 77 händelser som format Sverige"}},
        {"type": "tag", "attributes": {"name": "history"}},
        {"type": "tag", "attributes": {"name": "sweden"}},
    ]}
DPLAY_PLAYBACK = {"data": {"attributes": {"streaming": {
    "hls": {"url": "https://cdn.example.com/dplay/index.m3u8"},
    "dash": {"url": "https://cdn.example.com/dplay/index.mpd"}}}}}
DPLAY_PLAYBACK_V3 = {"data": {"attributes": {"streaming": [
    {"type": "hls", "url": "https://cdn.example.com/dplay/index.m3u8"},
    {"type": "dash", "url": "https://cdn.example.com/dplay/index.mpd"}]}}}
DPLAY_VIDEO_GO = {"data": {
    "id": "5352642",
    "attributes": {
        "name": "Trapped in a Twister",
        "description": "Twisters destroy Midwest towns.",
        "videoDuration": 2490237,
        "publishStart": "2024-07-15T10:00:00Z",
        "seasonNumber": 1,
        "episodeNumber": 1,
    }},
    "included": [
        {"type": "channel", "attributes": {"name": "Discovery"}},
        {"type": "image", "attributes": {"src": "https://cdn.example.com/dplay/go-thumb.jpg", "width": 1280, "height": 720}},
        {"type": "show", "attributes": {"name": "In The Eye Of The Storm"}},
    ]}
DPLAY_VIDEO_IN = {"data": {
    "id": "27104",
    "attributes": {
        "name": "Fugu and More",
        "description": "The Japanese catch the deadliest fish.",
        "videoDuration": 1319320,
        "publishStart": "2020-02-21T10:00:00Z",
        "seasonNumber": 8,
        "episodeNumber": 2,
    }},
    "included": [
        {"type": "channel", "attributes": {"name": "Discovery Channel"}},
        {"type": "image", "attributes": {"src": "https://cdn.example.com/dplay/in-thumb.jpg", "width": 640, "height": 360}},
        {"type": "show", "attributes": {"name": "How Do They Do It?"}},
    ]}
DPLAY_VIDEO_DE = {"data": {
    "id": "4756322",
    "attributes": {
        "name": "German Gold",
        "description": "DMAX desc",
        "videoDuration": 2648000,
        "publishStart": "2023-05-17T10:00:00Z",
        "seasonNumber": 5,
        "episodeNumber": 1,
    }},
    "included": [
        {"type": "channel", "attributes": {"name": "DMAX"}},
        {"type": "image", "attributes": {"src": "https://cdn.example.com/dplay/de-thumb.jpg", "width": 640, "height": 360}},
        {"type": "show", "attributes": {"name": "Goldrausch in Australien"}},
        {"type": "tag", "attributes": {"name": "goldrausch"}},
    ]}
DPLAY_META_DE = {"uid": "DCB331270001100", "taxonomies": [
    {"category": "genre", "title": " Gold "},
    {"category": "genre", "title": "Schatzsucher"},
    {"category": "other", "title": "Ignored"},
]}
DPLAY_SHOW_IT = {"included": [{}, {"attributes": {"component": {
    "mandatoryParams": "showId=98765",
    "filters": [{"options": [{"id": 1}, {"id": 2}]}]}}}]}
DPLAY_SEASON_IT = {"meta": {"totalPages": 1}, "data": [
    {"id": "111", "attributes": {"path": "deal-with-it-show/episode-one"}},
    {"id": "222", "attributes": {"path": "deal-with-it-show/episode-two"}}]}
DPLAY_SHOW_IN = {"included": [{}, {}, {}, {}, {"attributes": {"component": {
    "mandatoryParams": "showId=54321",
    "filters": [{"options": [{"id": 3}]}]}}}]}
DPLAY_SEASON_IN = {"meta": {"totalPages": 1}, "data": [
    {"id": "333", "attributes": {"path": "how-do-they-do-it/fugu-and-more"}}]}

# ---- Dailymotion ----
DM_TOKEN = {"access_token": "dm-token-123"}
DM_MEDIA = {"data": {"media": {
    "description": "Office Christmas Party Review",
    "geoblockedCountries": {"allowed": []},
    "xid": "x5kesuj",
    "stats": {"likes": {"total": 42}, "views": {"total": 1000}}}}}
DM_METADATA = {
    "title": "Office Christmas Party Review",
    "duration": 187,
    "created_time": 1493651285,
    "owner": {"screenname": "Deadline", "id": "x1xm8ri"},
    "explicit": False,
    "tags": ["comedy", "review"],
    "qualities": {
        "720": [{"type": "application/x-mpegURL", "url": "https://cdn.example.com/dm/index.m3u8"}],
        "480": [{"type": "video/mp4", "url": "https://cdn.example.com/dm/video480.mp4"}],
    },
    "posters": {"720": "https://cdn.example.com/dm/poster720.jpg"},
    "thumbnails": {"360": "https://cdn.example.com/dm/thumb360.jpg"},
    "subtitles": {"data": {"en": {"urls": ["https://cdn.example.com/dm/en.vtt"]}}},
}
DM_PLAYLIST = {"data": {"collection": {"videos": {"edges": [
    {"node": {"xid": "xaaa111", "url": "https://www.dailymotion.com/video/xaaa111"}},
    {"node": {"xid": "xbbb222", "url": "https://www.dailymotion.com/video/xbbb222"}}]}}}}
DM_SEARCH = {"data": {"search": {"videos": {"edges": [
    {"node": {"xid": "xccc333"}},
    {"node": {"xid": "xddd444"}}]}}}}
DM_USER = {"data": {"channel": {"videos": {"edges": [
    {"node": {"xid": "xeee555", "url": "https://www.dailymotion.com/video/xeee555"}}]}}}}

# ---- DreiSat (ZDF base) ----
DREISAT_PAGE = ('<html><body><div data-zdfplayer-jsb=\'{"content": '
                '"https://api.zdf.de/content/documents/231124_traumziele.json", '
                '"apiToken": "zdf-token-1"}\'></div></body></html>')
DREISAT_CONTENT = {
    "title": "Traumziele Südostasiens (1/2): Die Philippinen und Vietnam",
    "teaserHeadline": "Traumziele teaser",
    "leadParagraph": "Dreisat desc",
    "editorialDate": "2025-05-22T10:00:00Z",
    "teaserImageRef": {"layouts": {"768x432": "https://cdn.example.com/3sat/thumb768.jpg",
                                   "original": "https://cdn.example.com/3sat/thumb-orig.jpg"}},
    "mainVideoContent": {"http://zdf.de/rels/target": {
        "duration": 2625,
        "aspectRatio": "16:9",
        "streamAnchorTag": [
            {"anchorOffset": 0.0, "anchorLabel": "Intro"},
            {"anchorOffset": 120.5, "anchorLabel": "Chapter 2"}],
        "streams": {"default": {
            "http://zdf.de/rels/streams/ptmd": "https://api.zdf.de/tmd/2/android_native_6/vod/ptmd/mediathek/231124_traumziele"}},
    }},
    "programmeItem": [{"http://zdf.de/rels/target": {
        "episodeNumber": 1,
        "contentId": "POS_cc7ff51c-98cf-4d12-b99d-f7a551de1c95",
        "http://zdf.de/rels/cmdm/series": {"seriesUuid": "series-uuid-1", "seriesTitle": "Traumziele"},
        "http://zdf.de/rels/cmdm/season": {"seasonUuid": "season-uuid-1", "seasonTitle": "Season 1", "seasonNumber": 1},
    }}],
}
DREISAT_PTMD = {
    "basename": "231124_traumziele_philippinen_und_vietnam_dokreise",
    "attributes": {"duration": {"value": 2625000}},
    "captions": [{"uri": "https://cdn.example.com/3sat/de.vtt", "language": "deu"}],
    "priorityList": [{"formitaeten": [
        {"type": "hls", "qualities": [{"mimeCodec": "avc1.64001f,mp4a.40.2",
                                       "highestVerticalResolution": 720,
                                       "audio": {"tracks": [
                                           {"uri": "https://cdn.example.com/3sat/index.m3u8",
                                            "class": "main", "language": "deu"}]}}]},
        {"type": "http", "qualities": [{"mimeCodec": "avc1.64001f,mp4a.40.2",
                                        "highestVerticalResolution": 720,
                                        "audio": {"tracks": [
                                            {"uri": "https://cdn.example.com/3sat/video_720k_720.mp4",
                                             "class": "main", "language": "deu",
                                             "filesize": 123456}]}}]},
    ]}],
}

# ---- Duoplay ----
DUOPLAY_EPISODE = {"title": "Mõrvad Männikülas", "subtitle": "Timukas, teine osa",
                   "synopsis": "Duoplay desc", "images": {"original": "https://cdn.example.com/duoplay/thumb.jpg"},
                   "airtime": "2025-01-25T20:30:00", "cast": "Alfred Molina, Rossif Sutherland",
                   "year": 2022, "category": "series", "telecast_id": "10162",
                   "season_id": 1, "episode_nr": 8, "episode_id": "8"}
DUOPLAY_MOVIE = {"title": "Estonia - 27 aastat vastamata küsimusi",
                 "synopsis": "Movie desc", "images": {"original": "https://cdn.example.com/duoplay/mthumb.jpg"},
                 "airtime": "2025-09-28T20:00:00", "cast": "Actor One, Actor Two",
                 "year": 2021, "category": "film", "telecast_id": "7573",
                 "season_id": 0, "episode_nr": 0, "episode_id": "0"}
DUOPLAY_PAGE = ('<html><body><video-player manifest-url="https://cdn.example.com/duoplay/index.m3u8" '
                ':episode=\'' + json.dumps(DUOPLAY_EPISODE, ensure_ascii=False) + '\'></video-player></body></html>')
DUOPLAY_MOVIE_PAGE = ('<html><body><video-player manifest-url="https://cdn.example.com/duoplay/index.m3u8" '
                      ':episode=\'' + json.dumps(DUOPLAY_MOVIE, ensure_ascii=False) + '\'></video-player></body></html>')
DUOPLAY_SESSION = {"session": "duoplay-session-1"}

# ---- DetikEmbed ----
DETIK_PAGE = """<html><head>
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
</body></html>"""
DETIK_FLOWPLAYER_PAGE = """<html><head>
<meta property="og:title" content="Flowplayer title">
<meta property="og:description" content="Flowplayer desc">
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "LD title 2", "description": "LD desc 2", "thumbnailUrl": "https://cdn.example.com/detik/fthumb.jpg", "uploadDate": "2022-09-11T10:00:00Z"}</script>
</head><body>
<script src="https://awscdn.detik.net.id/flowplayer/player.js"> {'videoUrl': 'https://cdn.example.com/detik/flow.m3u8', 'imageUrl': 'https://cdn.example.com/detik/flowthumb.jpg'} </script>
<p>identifier : 'flow-id-99'</p>
</body></html>"""

# ---- DigitalConcertHall ----
def _jwt(exp):
    def b64(o):
        return base64.urlsafe_b64encode(json.dumps(o, separators=(',', ':')).encode()).decode().rstrip('=')
    return b64({"alg": "HS256", "typ": "JWT"}) + '.' + b64({"exp": exp}) + '.sig'

DCH_JWT = _jwt(4102444800)
DCH_CONCERT = {
    "title": "Kirill Petrenko conducts Mendelssohn and Shostakovich",
    "_embedded": {"videos": [
        {"id": "53785-1", "title": "Work 1", "name_composer": "Mendelssohn",
         "duration_total": 1000, "date": {"published": 1624548600},
         "short_description": "Work 1 desc", "cuepoints": [],
         "_links": {"streams": {"href": "//api.digitalconcerthall.com/v2/streams/53785-1"}}},
        {"id": "53785-2", "title": "Work 2", "name_composer": "Shostakovich",
         "duration_total": 1500, "date": {"published": 1624548600},
         "short_description": "Work 2 desc", "cuepoints": [],
         "_links": {"streams": {"href": "//api.digitalconcerthall.com/v2/streams/53785-2"}}},
        {"id": "53785-3", "title": "Interview", "name_composer": None,
         "duration_total": 500, "date": {"published": 1624548600},
         "short_description": "Interview desc", "cuepoints": [],
         "_links": {"streams": {"href": "//api.digitalconcerthall.com/v2/streams/53785-3"}}},
    ]},
    "_links": {"artist": [{"name": "Berliner Philharmoniker"}, {"name": "Kirill Petrenko"}]},
    "image": {"thumb": "https://images.digitalconcerthall.com/cms/thumbnails/t_{width}x{height}.jpg"},
}
DCH_CONCERT_ONE = {
    "title": "[Magic Night]",
    "_embedded": {"videos": [
        {"id": "53201-1", "title": "[Magic Night]", "name_composer": "Kurt Weill",
         "duration_total": 2798, "date": {"published": 1624548600},
         "short_description": "One desc",
         "cuepoints": [{"time": 0, "duration": 100, "text": "Start"}, {"time": 100, "duration": 50, "text": "Part 2"}],
         "_links": {"streams": {"href": "//api.digitalconcerthall.com/v2/streams/53201-1"}}},
    ]},
    "_links": {"artist": [{"name": "Members of the Berliner Philharmoniker"}, {"name": "Simon Rössler"}]},
    "image": {"thumb": "https://images.digitalconcerthall.com/cms/thumbnails/t_{width}x{height}.jpg"},
}
DCH_FILM = {
    "id": "388",
    "title": "The Berliner Philharmoniker and Frank Peter Zimmermann",
    "short_description": "Film desc",
    "_links": {"artist": [{"name": "Frank Peter Zimmermann"}],
               "streams": {"href": "//api.digitalconcerthall.com/v2/streams/388"}},
    "image": {"thumb": "https://images.digitalconcerthall.com/cms/thumbnails/f_{width}x{height}.jpg"},
    "duration_total": 3600,
    "date": {"published": 1657785600},
    "cuepoints": [],
}
DCH_STREAMS = {"channel": [{"stream": [{"url": "https://cdn.example.com/dch/index.m3u8"}]}],
               "short_description": "Stream desc"}
DCH_OAUTH_DEVICE = {"access_token": _jwt(4102444800)}
DCH_OAUTH_REFRESH = {"access_token": _jwt(4102444800), "refresh_token": "new-refresh-token"}

# ---- DangalPlay ----
DANGAL_USER_ID = '0123456789abcdef0123456789abcdef'
DANGAL_METADATA = {"data": {
    "content_id": "647c61dc1e7171310dcd49b4",
    "display_title": "EP 1 | KITANI MOHABBAT HAI SEASON 2",
    "title": "EP 1 | KITANI MOHABBAT HAI SEASON 2",
    "show_name": "Season 2",
    "catalog_id": "645c9ea41e717158ca574966",
    "duration": 2325,
    "release_date_uts": 1262304000,
}}
DANGAL_DETAILS = {"data": {"adaptive_url": "https://cdn.example.com/dangal/index.m3u8"}}
DANGAL_SEASON_INFO = {"data": {"subcategories": [
    {"friendly_id": "ep-01-30-1"},
    {"friendly_id": "ep-31-60-1"},
]}}
DANGAL_EPISODES = {"data": {"items": [
    {"friendly_id": "kitani-mohabbat-hai-season-2-ep-number-01",
     "content_id": "647c61dc1e7171310dcd49b4", "display_title": "EP 1 | KITANI MOHABBAT HAI SEASON 2",
     "title": "EP 1", "show_name": "Season 2", "catalog_id": "645c9ea41e717158ca574966",
     "duration": 2325, "release_date_uts": 1262304000},
    {"friendly_id": "kitani-mohabbat-hai-season-2-ep-number-02",
     "content_id": "647c61dc1e7171310dcd49b5", "display_title": "EP 2 | KITANI MOHABBAT HAI SEASON 2",
     "title": "EP 2", "show_name": "Season 2", "catalog_id": "645c9ea41e717158ca574966",
     "duration": 2400, "release_date_uts": 1262390400},
]}}

# ---- Dropout ----
DROPOUT_PAGE = """<html><head><meta name="description" content="Dropout desc">
<meta property="og:image" content="https://vhx.imgix.net/dropout/thumb.jpg?auto=format"></head><body>
<script>var embed_url: 'https://embed.vhx.tv/videos/738153?autoplay=1';</script>
<div id="watch-info"><div class="video-title">Yes or No</div>
<div class="text"><span class="site-font-secondary-color">Season 2, Episode 6</span></div>
<div class="series-title">Game Changer</div>
<span data-meta-field-name="release_dates" data-meta-field-value="May 8, 2020"></span>
</div></body></html>"""
DROPOUT_SEASON_PAGE = """<html><body>
<a class="browse-item-link" href="https://watch.dropout.tv/game-changer/season:2/videos/yes-or-no">ep1</a>
<a class="browse-item-link" href="https://watch.dropout.tv/game-changer/season:2/videos/no-or-yes">ep2</a>
</body></html>"""
DROPOUT_SEASON_EMPTY = "<html><body></body></html>"

PAGES = {
    'https://www.dplay.se/videos/nugammalt-77-handelser-som-format-sverige/nugammalt-77-handelser-som-format-sverige-101': None,
    'https://www.3sat.de/dokumentation/reise/traumziele-suedostasiens-die-philippinen-und-vietnam-102.html': DREISAT_PAGE,
    'https://duoplay.ee/10162/morvad-mannikulas?ep=8': DUOPLAY_PAGE,
    'https://duoplay.ee/7573/estonia-27-aastat-vastamata-kusimusi': DUOPLAY_MOVIE_PAGE,
    'https://watch.dropout.tv/game-changer/season:2/videos/yes-or-no': DROPOUT_PAGE,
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


def _j(obj):
    return json.dumps(obj, ensure_ascii=False)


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
    body = ''
    if isinstance(data, (bytes, bytearray)):
        body = data.decode('utf-8', 'replace')
    elif isinstance(data, str):
        body = data
    if url.startswith('https://disco-api.dplay.se/token'):
        return FakeResponse(_j(DPLAY_TOKEN), url)
    if url.startswith('https://disco-api.dplay.se/content/videos/'):
        return FakeResponse(_j(DPLAY_VIDEO), url)
    if url.startswith('https://disco-api.dplay.se/playback/videoPlaybackInfo/'):
        return FakeResponse(_j(DPLAY_PLAYBACK), url)
    if url.startswith('https://us1-prod-direct.go.discovery.com/token'):
        return FakeResponse(_j(DPLAY_TOKEN), url)
    if url.startswith('https://us1-prod-direct.go.discovery.com/content/videos/'):
        return FakeResponse(_j(DPLAY_VIDEO_GO), url)
    if url.startswith('https://us1-prod-direct.go.discovery.com/playback/v3/videoPlaybackInfo'):
        return FakeResponse(_j(DPLAY_PLAYBACK_V3), url)
    if url.startswith('https://us1-prod-direct.discoveryplus.com/token'):
        return FakeResponse(_j(DPLAY_TOKEN), url)
    if url.startswith('https://us1-prod-direct.discoveryplus.com/content/videos/'):
        return FakeResponse(_j(DPLAY_VIDEO_GO), url)
    if url.startswith('https://us1-prod-direct.discoveryplus.com/playback/v3/videoPlaybackInfo'):
        return FakeResponse(_j(DPLAY_PLAYBACK_V3), url)
    if url.startswith('https://ap2-prod-direct.discoveryplus.in/token'):
        return FakeResponse(_j(DPLAY_TOKEN), url)
    if url.startswith('https://ap2-prod-direct.discoveryplus.in/content/videos/'):
        return FakeResponse(_j(DPLAY_VIDEO_IN), url)
    if url.startswith('https://ap2-prod-direct.discoveryplus.in/playback/v3/videoPlaybackInfo'):
        return FakeResponse(_j(DPLAY_PLAYBACK_V3), url)
    if url.startswith('https://de-api.loma-cms.com/feloma/videos/'):
        return FakeResponse(_j(DPLAY_META_DE), url)
    if url.startswith('https://eu1-prod.disco-api.com/token'):
        return FakeResponse(_j(DPLAY_TOKEN), url)
    if url.startswith('https://eu1-prod.disco-api.com/content/videos/'):
        return FakeResponse(_j(DPLAY_VIDEO_DE), url)
    if url.startswith('https://eu1-prod.disco-api.com/playback/v3/videoPlaybackInfo'):
        return FakeResponse(_j(DPLAY_PLAYBACK_V3), url)
    if url.startswith('https://disco-api.discoveryplus.it/token'):
        return FakeResponse(_j(DPLAY_TOKEN), url)
    if url.startswith('https://disco-api.discoveryplus.it/cms/routes/programmi/'):
        return FakeResponse(_j(DPLAY_SHOW_IT), url)
    if url.startswith('https://disco-api.discoveryplus.it/content/videos'):
        return FakeResponse(_j(DPLAY_SEASON_IT), url)
    if url.startswith('https://ap2-prod-direct.discoveryplus.in/cms/routes/show/'):
        return FakeResponse(_j(DPLAY_SHOW_IN), url)
    if url.startswith('https://ap2-prod-direct.discoveryplus.in/content/videos'):
        return FakeResponse(_j(DPLAY_SEASON_IN), url)
    if url.startswith('https://eu1-prod-direct.discoveryplus.com/token'):
        return FakeResponse(_j(DPLAY_TOKEN), url)
    if url.startswith('https://eu1-prod-direct.discoveryplus.com/content/videos/'):
        return FakeResponse(_j(DPLAY_VIDEO_DE), url)
    if url.startswith('https://eu1-prod-direct.discoveryplus.com/playback/v3/videoPlaybackInfo'):
        return FakeResponse(_j(DPLAY_PLAYBACK_V3), url)
    if url.startswith('https://graphql.api.dailymotion.com/oauth/token'):
        return FakeResponse(_j(DM_TOKEN), url)
    if url.startswith('https://graphql.api.dailymotion.com/'):
        if 'SEARCH_QUERY' in body:
            return FakeResponse(_j(DM_SEARCH), url)
        if '"collection"' in body or 'collection(' in body:
            return FakeResponse(_j(DM_PLAYLIST), url)
        if '"channel"' in body or 'channel(' in body:
            return FakeResponse(_j(DM_USER), url)
        return FakeResponse(_j(DM_MEDIA), url)
    if url.startswith('https://www.dailymotion.com/player/metadata/video/'):
        return FakeResponse(_j(DM_METADATA), url)
    if url.startswith('https://api.zdf.de/content/documents/'):
        return FakeResponse(_j(DREISAT_CONTENT), url)
    if url.startswith('https://api.zdf.de/tmd/2/android_native_6/vod/ptmd/mediathek/231124_traumziele'):
        return FakeResponse(_j(DREISAT_PTMD), url)
    if url.startswith('https://sts.euddn.net/session/register'):
        return FakeResponse(_j(DUOPLAY_SESSION), url)
    if url.startswith('https://api.digitalconcerthall.com/v2/oauth2/token'):
        if 'grant_type=refresh_token' in body:
            return FakeResponse(_j(DCH_OAUTH_REFRESH), url)
        return FakeResponse(_j(DCH_OAUTH_DEVICE), url)
    if url.startswith('https://api.digitalconcerthall.com/v2/concert/53201'):
        return FakeResponse(_j(DCH_CONCERT_ONE), url)
    if url.startswith('https://api.digitalconcerthall.com/v2/concert/53785'):
        return FakeResponse(_j(DCH_CONCERT), url)
    if url.startswith('https://api.digitalconcerthall.com/v2/film/388'):
        return FakeResponse(_j(DCH_FILM), url)
    if url.startswith('https://api.digitalconcerthall.com/v2/streams/'):
        return FakeResponse(_j(DCH_STREAMS), url)
    if url.startswith('https://ottapi.dangalplay.com/catalogs/shows/kitani-mohabbat-hai-season-2/episodes/'):
        return FakeResponse(_j(DANGAL_METADATA), url)
    if url.startswith('https://ottapi.dangalplay.com/v2/users/get_all_details.gzip'):
        return FakeResponse(_j(DANGAL_DETAILS), url)
    if url.startswith('https://ottapi.dangalplay.com/catalogs/shows/items/kitani-mohabbat-hai-season-1.gzip'):
        return FakeResponse(_j(DANGAL_SEASON_INFO), url)
    if url.startswith('https://ottapi.dangalplay.com/catalogs/shows/items/kitani-mohabbat-hai-season-1/subcategories/'):
        return FakeResponse(_j(DANGAL_EPISODES), url)
    if url.startswith('https://ottapi.dangalplay.com/catalogs/shows/items/kitani-mohabbat-hai-season-2.gzip'):
        return FakeResponse(_j(DANGAL_SEASON_INFO), url)
    if url.startswith('https://ottapi.dangalplay.com/catalogs/shows/items/kitani-mohabbat-hai-season-2/subcategories/'):
        return FakeResponse(_j(DANGAL_EPISODES), url)
    if url.startswith('https://watch.dropout.tv/dimension-20-fantasy-high'):
        if 'page=2' in url:
            return FakeResponse(DROPOUT_SEASON_EMPTY, url)
        return FakeResponse(DROPOUT_SEASON_PAGE, url)
    if url.startswith('https://cdn.example.com/dplay/index.mpd'):
        return FakeResponse(MPD, url)
    if url.startswith('https://cdn.example.com/3sat/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/duoplay/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/dch/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/dangal/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/detik/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/detik/flow.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/dm/index.m3u8'):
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
    if isinstance(obj, PagedList):
        return [materialize(x) for x in obj]
    if isinstance(obj, types.GeneratorType):
        return [materialize(x) for x in obj]
    if isinstance(obj, dict):
        return {k: materialize(v) for k, v in obj.items()}
    if isinstance(obj, (list, tuple)):
        return [materialize(x) for x in obj]
    return obj


def dump(obj):
    return json.dumps(materialize(obj), indent=1, sort_keys=True,
                      ensure_ascii=False, default=str)


def get_ie(cls):
    from yt_dlp.extractor.dplay import (
        DPlayIE, GoDiscoveryIE, DiscoveryPlusIE, DiscoveryPlusIndiaIE,
        DiscoveryNetworksDeIE, DiscoveryPlusItalyIE, DiscoveryPlusItalyShowIE,
        DiscoveryPlusIndiaShowIE)
    from yt_dlp.extractor.dailymotion import (
        DailymotionIE, DailymotionPlaylistIE, DailymotionSearchIE, DailymotionUserIE)
    from yt_dlp.extractor.dreisat import DreiSatIE
    from yt_dlp.extractor.duoplay import DuoplayIE
    from yt_dlp.extractor.digitalconcerthall import DigitalConcertHallIE
    from yt_dlp.extractor.dangalplay import DangalPlayIE, DangalPlaySeasonIE
    from yt_dlp.extractor.dropout import DropoutIE, DropoutSeasonIE
    return {
        'dplay_se': (DPlayIE, 'https://www.dplay.se/videos/nugammalt-77-handelser-som-format-sverige/nugammalt-77-handelser-som-format-sverige-101'),
        'dplay_go': (GoDiscoveryIE, 'https://go.discovery.com/video/in-the-eye-of-the-storm-discovery-atve-us/trapped-in-a-twister'),
        'dplay_plus_us': (DiscoveryPlusIE, 'https://www.discoveryplus.com/video/property-brothers-forever-home/food-and-family'),
        'dplay_plus_in': (DiscoveryPlusIndiaIE, 'https://www.discoveryplus.in/videos/how-do-they-do-it/fugu-and-more?seasonId=8&type=EPISODE'),
        'dplay_de': (DiscoveryNetworksDeIE, 'https://dmax.de/sendungen/goldrausch-in-australien/german-gold'),
        'dplay_it': (DiscoveryPlusItalyIE, 'https://www.discoveryplus.com/it/video/i-signori-della-neve/stagione-2-episodio-1-i-preparativi'),
        'dplay_it_show': (DiscoveryPlusItalyShowIE, 'https://www.discoveryplus.it/programmi/deal-with-it-stai-al-gioco'),
        'dplay_in_show': (DiscoveryPlusIndiaShowIE, 'https://www.discoveryplus.in/show/how-do-they-do-it'),
        'dm_video': (DailymotionIE, 'https://www.dailymotion.com/video/x5kesuj_office-christmas-party-review'),
        'dm_playlist': (DailymotionPlaylistIE, 'https://www.dailymotion.com/playlist/xv4bw'),
        'dm_search': (DailymotionSearchIE, 'https://www.dailymotion.com/search/king of turtles/videos'),
        'dm_user': (DailymotionUserIE, 'https://www.dailymotion.com/user/nqtv'),
        'dreisat': (DreiSatIE, 'https://www.3sat.de/dokumentation/reise/traumziele-suedostasiens-die-philippinen-und-vietnam-102.html'),
        'duoplay_episode': (DuoplayIE, 'https://duoplay.ee/10162/morvad-mannikulas?ep=8'),
        'duoplay_movie': (DuoplayIE, 'https://duoplay.ee/7573/estonia-27-aastat-vastamata-kusimusi'),
        'dch_concert': (DigitalConcertHallIE, 'https://www.digitalconcerthall.com/en/concert/53201'),
        'dch_film': (DigitalConcertHallIE, 'https://www.digitalconcerthall.com/en/film/388'),
        'dch_work': (DigitalConcertHallIE, 'https://www.digitalconcerthall.com/en/work/53785-1'),
        'dangal_episode': (DangalPlayIE, 'https://www.dangalplay.com/shows/kitani-mohabbat-hai-season-2/kitani-mohabbat-hai-season-2-ep-number-01'),
        'dangal_season': (DangalPlaySeasonIE, 'https://www.dangalplay.com/shows/kitani-mohabbat-hai-season-1'),
        'dropout': (DropoutIE, 'https://watch.dropout.tv/game-changer/season:2/videos/yes-or-no'),
        'dropout_season': (DropoutSeasonIE, 'https://watch.dropout.tv/dimension-20-fantasy-high/season:1'),
    }[cls]


def get_ydl(cls):
    if cls.startswith('dangal'):
        return FakeYDL({'username': 'token', 'password': DANGAL_USER_ID})
    if cls.startswith('dch'):
        return FakeYDL({'username': 'token', 'password': DCH_JWT})
    return FakeYDL()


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
        ydl = get_ydl(key)
        ie = cls(ydl)
        try:
            info = ie.extract(url)
        except Exception as e:
            print(f'=== {key}: ERROR {type(e).__name__}: {e}')
            continue
        print(f'=== {key} ===')
        print(dump(info))
    # Webpage-only extractors (no _real_extract).
    from yt_dlp.extractor.detik import DetikEmbedIE
    for key, url, page in [
        ('detik_video', 'https://www.cnnindonesia.com/embed/video/846189', DETIK_PAGE),
        ('detik_flowplayer', 'https://www.insertlive.com/embed/video/290482', DETIK_FLOWPLAYER_PAGE),
    ]:
        if cases and key not in cases:
            continue
        ie = DetikEmbedIE(FakeYDL())
        try:
            info = list(ie._extract_from_webpage(url, page))
        except Exception as e:
            print(f'=== {key}: ERROR {type(e).__name__}: {e}')
            continue
        print(f'=== {key} ===')
        print(dump(info))


if __name__ == '__main__':
    main()
