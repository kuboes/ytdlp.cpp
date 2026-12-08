"""Oracle for the C++ group22 port: run Python yt-dlp's real extractors
on the same fixtures the C++ tests embed, and dump JSON.

Usage: python3 cpp/scripts/oracle_group22.py [case ...]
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


def _j(obj):
    return json.dumps(obj, ensure_ascii=False)


def _rot13(s):
    out = []
    for c in s:
        o = ord(c)
        if ord('a') <= o <= ord('z'):
            o = ord('a') + (o - ord('a') + 13) % 26
        elif ord('A') <= o <= ord('Z'):
            o = ord('A') + (o - ord('A') + 13) % 26
        out.append(chr(o))
    return ''.join(out)


def _jwt(payload):
    def b64(o):
        return base64.urlsafe_b64encode(json.dumps(o, separators=(',', ':')).encode()).decode().rstrip('=')
    return b64({"alg": "HS256", "typ": "JWT"}) + '.' + b64(payload) + '.sig'


# ---- Kompas / Jixie ----
KOMPAS_PAGE = """<html><head>
<meta property="og:title" content="Kim Jong Un Siap Kirim Nuklir Lawan AS dan Korsel">
<meta property="og:description" content="Kompas desc">
<meta property="og:image" content="https://cdn.example.com/kompas/thumb.jpg">
</head><body>kompas</body></html>"""
JIXIE_API = {"data": {
    "title": "Kim Jong Un Siap Kirim Nuklir Lawan AS dan Korsel",
    "streams": [
        {"type": "HLS", "url": "https://cdn.example.com/kompas/index.m3u8"},
        {"type": "MP4", "url": "https://cdn.example.com/kompas/video.mp4", "width": 1280, "height": 720},
    ],
    "metadata": {
        "description": "Kompas video desc",
        "duration": 85.066667,
        "thumbnails": [{"url": "https://cdn.example.com/kompas/thumb2.jpg"}],
        "keywords": "news,politics",
        "categories": "news",
    },
    "owner_id": "9262bf2590d558736cac4fff7978fcb1",
}}

# ---- VTM / Medialaan ----
VTM_PAGE = """<html><head><title>VTM page</title></head><body>
<script>window.__APOLLO_STATE__ = {"Video:{\\"uuid\\":\\"e7534523-279f-4b4d-a5c9-a33ffdbe23e1\\"}": {"myChannelsVideo": "192445"}};</script>
</body></html>"""
MYCHANNELS_EMBED = """<html><head></head><body>
<script>window.mychannels.brand_config = {"brand": "vtm"};</script>
</body></html>"""
MYCHANNELS_API = {
    "title": "Gast vernielt Genkse hotelkamer",
    "description": "VTM desc",
    "durationMs": 74000,
    "genre": {"title": "Documentaries"},
    "live": False,
    "publicationTimestampMs": 1611060180000,
    "tags": [{"title": "news"}, {"title": "hotel"}],
    "image": {"baseUrl": "https://images.mychannels.video/imgix/thumb.jpg"},
    "channel": {"title": "VTM", "id": 867},
    "organisation": {"title": "VTM", "id": 74},
    "show": {"title": "Op Interventie", "id": 2658},
    "streams": [
        {"url": "https://cdn.example.com/vtm/index.m3u8"},
        {"url": "https://cdn.example.com/vtm/video_720.mp4", "quality": "720p"},
    ],
}
MYCHANNELS_API_MEDIALAAN = dict(MYCHANNELS_API)
MYCHANNELS_API_MEDIALAAN.update({
    "title": "De terugkeer van Ally de Aap en wie vertrekt er nog bij NAC?",
    "description": "In een nieuwe Gegenpressing video bespreken Yadran Blanco en Dennis Kas het nieuws omrent NAC.",
    "durationMs": 238000,
    "genre": {"title": "Sports"},
    "publicationTimestampMs": 1611663540000,
    "tags": [{"title": "nac"}, {"title": "voetbal"}],
    "channel": {"title": "BN DeStem", "id": 418},
    "organisation": {"title": "BN De Stem", "id": 26},
    "show": {"title": "Korte Reportage", "id": 972},
})

# ---- RadioCanada / TouTv ----
RC_META = {"Metas": [
    {"name": "Title", "text": "Le parcours du tireur capté sur vidéo"},
    {"name": "Description", "text": "Images des caméras de surveillance fournies par la GRC"},
    {"name": "length", "text": "120"},
    {"name": "Date", "text": "2014-10-23"},
    {"name": "imageHR", "text": "https://cdn.example.com/rc/thumb.jpg"},
    {"name": "closedCaption", "text": "https://cdn.example.com/rc/fr.vtt"},
]}
RC_VALIDATION = {"url": "https://cdn.example.com/rc/index.m3u8"}
TOUTV_PRESENTATION = {
    "IdMedia": "122017",
    "Details": {
        "OriginalTitle": "Saison 2015 Épisode 17",
        "Description": "La photo de famille 2",
        "LengthInSeconds": 1500,
        "ImageUrl": "https://cdn.example.com/toutv/thumb.jpg",
    },
    "ProgramTitle": "Garfield tout court",
    "SeasonNumber": 2015,
    "SeasonTitle": "Saison 2015",
    "EpisodeNumber": 17,
    "EpisodeTitle": "Épisode 17",
    "AppCode": "toutv",
}

# ---- Popcorntimes ----
POPCORN_URL = "https://cdn.example.com/popcorn/haensel.mp4"
POPCORN_LOC = _rot13(base64.b64encode(POPCORN_URL.encode()).decode())
POPCORN_PAGE = f"""<html><head>
<meta property="og:title" content="Hänsel und Gretel">
<meta property="og:image" content="https://cdn.example.com/popcorn/poster.jpg">
<meta property="video:director" content="John Paul">
<meta property="video:release_date" content="1954-10-09">
<meta property="video:duration" content="4260">
<meta property="ya:ovs:bitrate" content="5380">
<meta property="og:video:width" content="720">
<meta property="og:video:height" content="540">
</head><body>
<h1>Hänsel und Gretel</h1>
<script>var PCTMLOC = '{POPCORN_LOC}';</script>
<div class="pt-movie-desc">A fairy tale opera film.</div>
<img class="video-preview" src="https://cdn.example.com/popcorn/preview.jpg">
</body></html>"""

# ---- NZOnScreen ----
NZONSCREEN_PAGE = """<html><head>
<title>Shoop Shoop Diddy Wop Cumma Cumma Wang Dang | Music Video | NZ On Screen</title>
<meta property="og:title" content="Monte Video - &quot;Shoop Shoop, Diddy Wop&quot;">
</head><body>
<div data-video-config='{"uuid": "726ed6585c6bfb30", "label": "Monte Video - \\"Shoop Shoop, Diddy Wop\\"", "description": "Monte Video desc", "thumbnail": {"path": "https://www.nzonscreen.com/content/images/thumb.jpg"}, "duration": 158, "h264": {"lo_res": "https://cdn.example.com/nz/lo.mp4", "hi_res": "https://cdn.example.com/nz/hi.mp4", "lo_res_mb": 10, "hi_res_mb": 150, "height": 720, "width": 1280}}'></div>
</body></html>"""

# ---- Pinkbike ----
PINKBIKE_PAGE = """<html><head>
<meta property="og:title" content="Brandon Semenuk - RAW 100 Video - Pinkbike">
<meta property="og:description" content="Official release: www.redbull.ca/rupertwalker">
<meta property="og:image" content="https://cdn.example.com/pinkbike/thumb.jpg">
<meta property="video:duration" content="100">
</head><body>
<div data-quality="720p" src="https://cdn.example.com/pinkbike/720.mp4"></div>
<div data-quality="480p" src="https://cdn.example.com/pinkbike/480.mp4"></div>
<div id="media-description">Official release: www.redbull.ca/rupertwalker</div>
<a rel="author" href="/u/revelco">revelco</a>
<span class="fullTime" title="Apr 6, 2015">Apr 6, 2015</span>
<dt>Location</dt><dd>Victoria, British Columbia, Canada</dd>
<span class="stat-num">1,234</span> <span class="stat-label">Views</span>
<span class="stat-num">56</span> <span class="stat-label">Comments</span>
</body></html>"""

# ---- On24 ----
ON24_JSON = {
    "presentationLogInfo": {"eventid": 2197467},
    "localelanguagecode": "en",
    "description": "Pearson Test of English General Teacher Training Guide",
    "mediaUrlInfo": [
        {"url": "audio.wav", "code": "audio"},
        {"url": "video.mp4", "code": "fhvideo1"},
    ],
    "session": {"startdate": 1582149600000},
    "registrantcount": 42,
}

# ---- Mzaalo ----
MZAALO_DETAILS = {"data": {
    "streamURL": "https://cdn.example.com/mzaalo/index.m3u8",
    "title": "Jamun",
    "description": "Jamun desc",
    "duration": "5527",
    "language": "HIN",
    "genre": ["Drama"],
    "maturity_rating": "13+",
    "images": [{"url": "https://cdn.example.com/mzaalo/t1.jpg"},
               {"url": "https://cdn.example.com/mzaalo/t2.jpg"}],
    "subtitles": {"en": "https://cdn.example.com/mzaalo/en.vtt"},
}}

# ---- Expressen ----
EXPRESSEN_PAGE = """<html><head>
<meta property="og:title" content="Ledarsnack">
</head><body>
<div data-video-tracking-info='{"contentId": "ba90f5a9-78d1-4511-aa02-c177b9c99136", "titleRaw": "Ledarsnack: Om arbetslösheten", "descriptionRaw": "Expressen desc", "socialMediaImage": "https://cdn.example.com/exp/thumb.jpg", "videoTotalSecondsDuration": 788, "publishDate": "2018-05-18T10:00:00Z"}'></div>
<div data-article-data='{"stream": "https://cdn.example.com/exp/index.m3u8", "title": "Fallback title", "image": "https://cdn.example.com/exp/thumb2.jpg", "totalSecondsDuration": 788}'></div>
</body></html>"""

# ---- Monstercat ----
MONSTERCAT_PAGE = """<html><head><title>Monstercat</title></head><body>
<h1>The Secret Language of Trees</h1>
<div class="h-normal text-uppercase mb-desktop-medium mb-smallish">BT</div>
<div class="font-italic mb-medium d-tablet-none d-phone-block">Released July 11, 2023</div>
<table class="table table-small"><tbody>
<tr><td class="py-xsmall">1</td><td><div class="d-inline-flex flex-column">Track One <span>extra</span></div></td>
<td><div class="d-block fs-xxsmall">BT</div></td>
<td><button class="btn-play cursor-pointer mr-small" data-track-id="track-1" data-release-id="742779548009"></button></td></tr>
<tr><td class="py-xsmall">2</td><td><div class="d-inline-flex flex-column">Track Two <span>extra</span></div></td>
<td><div class="d-block fs-xxsmall">BT, Guest</div></td>
<td><button class="btn-play cursor-pointer mr-small" data-track-id="track-2" data-release-id="742779548009"></button></td></tr>
</tbody></table>
</body></html>"""

# ---- PhilharmonieDeParis ----
PDP_CONFIG = {
    "title": "Danses symphoniques",
    "files": {
        "mobile": {"file": "https://cdn.example.com/pdp/index.m3u8"},
        "desktop": {"file": "https://cdn.example.com/pdp/index.m3u8"},
        "thumbnail": "https://cdn.example.com/pdp/thumb.jpg",
    },
}
PDP_CONFIG_CHAPTERS = {
    "title": "Concert Chapters",
    "chapters": [
        {"title": "Chapter One", "files": {
            "mobile": {"file": "https://cdn.example.com/pdp/ch1.m3u8"},
            "desktop": {"file": "https://cdn.example.com/pdp/ch1.m3u8"},
            "thumbnail": "https://cdn.example.com/pdp/ch1.jpg"}},
        {"title": "Chapter Two", "files": {
            "mobile": {"file": "https://cdn.example.com/pdp/ch2.m3u8"},
            "desktop": {"file": "https://cdn.example.com/pdp/ch2.m3u8"},
            "thumbnail": "https://cdn.example.com/pdp/ch2.jpg"}},
    ],
}

# ---- RTL2 ----
RTL2_PAGE = """<html><body>
<div data-collection="5512" data-video="21040">rtl2</div>
</body></html>"""
RTL2_JSON = {"video": {
    "titel": "GRIP sucht den Sommerkönig",
    "streamurl": "rtmp://cdn.example.com/ondemand/mp4:grip/video.mp4",
    "streamurl_hls": "https://cdn.example.com/rtl2/master.m3u8",
    "image": "https://cdn.example.com/rtl2/thumb.jpg",
    "beschreibung": "RTL2 desc",
    "duration": 1234,
}}

# ---- CNBC ----
CNBC_PAGE = """<html><head>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "LD title", "description": "LD desc", "thumbnailUrl": "https://cdn.example.com/cnbc/ld-thumb.jpg", "uploadDate": "2023-12-07T10:00:00Z"}</script>
</head><body>
<script>window.__s_data={"page": {"page": {"layout": [{"columns": [{"modules": [{"name": "clipPlayer", "data": {"id": "107344774", "title": "Here is a first look at McDonald's new spinoff brand, CosMc's", "description": "CNBC desc", "author": [{"name": "Sean Conlon"}], "datePublished": "2023-12-07T10:00:00Z", "uploadDate": "2023-12-07T09:00:00Z", "dateLastPublished": "2023-12-08T10:00:00Z", "thumbnail": "https://cdn.example.com/cnbc/thumb.jpg", "duration": 65, "section": {"title": "News Videos"}, "playbackURL": "https://cdn.example.com/cnbc/master.m3u8"}}]}]}]}}};</script>
</body></html>"""

# ---- Gaskrank ----
GASKRANK_PAGE = """<html><head>
<meta property="og:title" content="Strike! Einparken können nur Männer">
<meta name="title" content="Strike! title meta">
</head><body>
<p>Video von: Bikefun | vom: 10.01.2017</p>
<p>Homepage: <a href="#">www.iomtt.com</a></p>
<a href="/tv/tags/motorrad-fun/">motorrad-fun</a>
<div class="gkRight"><span><i class="icon-eye-open"></i></span> 1.234</div>
<span itemprop="ratingValue">4,5</span>
<a href="https://movies.gaskrank.tv/201601/26955-strike.mp4">dl</a>
<video src="https://movies.gaskrank.tv/201601/26955-strike.mp4" poster="https://cdn.example.com/gaskrank/thumb.jpg"></video>
</body></html>"""

# ---- Moviepilot ----
MOVIEPILOT_PAGE = """<html><head></head><body>
<script id="__NEXT_DATA__" type="application/json">{"props": {"initialProps": {"pageProps": {"title": "Moviepilot Trailer", "summary": "Moviepilot desc", "video": {"remoteId": "x5kesuj"}}}}}</script>
</body></html>"""

# ---- StarTV ----
STARTV_PAGE = """<html><head>
<meta property="og:title" content="StarTV OG title">
<meta property="og:description" content="StarTV OG desc">
<meta property="og:image" content="https://cdn.example.com/startv/thumb.jpg">
</head><body>
<script>var x = {"videoUrl": "https://api.example.com/startv/info/123"};</script>
</body></html>"""
STARTV_INFO = {"data": {
    "id": 12345,
    "title": "StarTV title",
    "description": "StarTV desc",
    "release_date": 1700000000,
    "flavors": {"hls": "https://cdn.example.com/startv/index.m3u8"},
}}

# ---- StreetVoice ----
STREETVOICE_SONG = {
    "name": "流浪",
    "synopsis": "StreetVoice desc",
    "image": "https://cdn.example.com/sv/thumb.jpg",
    "length": 270,
    "created_at": "2010-09-23T10:00:00Z",
    "user": {"username": "skippylu", "id": 999, "profile": {"nickname": "Crispy脆樂團"}},
    "album": {"name": "Album One"},
    "plays_count": 1000,
    "likes_count": 50,
    "comments_count": 5,
    "share_count": 3,
}

# ---- MirrorCoUK ----
MIRROR_PAGE = """<html><body>
<div class="json-placeholder" data-json="{&quot;videoData&quot;: {&quot;videoId&quot;: &quot;abc123&quot;}}"></div>
</body></html>"""

# ---- JWPlatform ----
JWPLAYER_JSON = {
    "title": "JW Title",
    "description": "JW desc",
    "playlist": [{
        "title": "JW Title",
        "description": "JW desc",
        "image": "https://cdn.example.com/jw/thumb.jpg",
        "duration": 60,
        "sources": [
            {"file": "https://cdn.example.com/jw/index.m3u8", "type": "hls"},
            {"file": "https://cdn.example.com/jw/video.mp4", "type": "mp4", "label": "720p", "width": 1280, "height": 720},
        ],
        "tracks": [{"file": "https://cdn.example.com/jw/en.vtt", "kind": "captions", "label": "English"}],
    }],
}

# ---- NubilesPorn ----
NUBILES_PAGE = """<html><head></head><body>
<h2>Trying To Focus My One Track Mind - S3:E1</h2>
<div class="watch-page-video-wrapper"><video src="https://cdn.example.com/nubiles/video.mp4" poster="https://images.nubiles-porn.com/videos/trying_to_focus_my_one_track_mind/samples/cover1280.jpg"></video></div>
<div class="site-link"><a href="/video/website/64">YoungerMommy.com</a></div>
<div class="content-pane-description">Nubiles desc text</div>
<span class="date">Feb 12, 2023</span>
<span id="likecount">42</span>
<span class="score">4.5</span>
<div class="categories"><a class="btn">Category One</a><a class="btn">Category Two</a></div>
<div class="tags"><span>x</span><div><a class="btn">tag1</a><a class="btn">tag2</a></div></div>
<span class="content-pane-performer">Performer One</span>
<span class="content-pane-performer">Performer Two</span>
</body></html>"""

# ---- SportBox ----
SPORTBOX_PAGE = """<html><head>
<meta property="og:title" content="SportBox OG title">
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "LD title", "description": "LD desc", "thumbnailUrl": "https://cdn.example.com/sportbox/ld.jpg", "uploadDate": "2023-01-01T10:00:00Z"}</script>
</head><body>
<script>
playerOptions.sources = [{"src": "https://cdn.example.com/sportbox/index.m3u8"}, {"src": "https://cdn.example.com/sportbox/video.mp4"}];
playerOptions = {"mediaId": "sb-123", "poster": "https://cdn.example.com/sportbox/poster.jpg", "duration": 90};
</script>
<p>Просмотров: 12345</p>
</body></html>"""

# ---- Meipai ----
MEIPAI_PAGE = """<html><head>
<meta property="og:title" content="Meipai title">
<meta property="og:description" content="Meipai desc">
<meta property="og:image" content="https://cdn.example.com/meipai/thumb.jpg">
<meta property="og:video:release_date" content="2020-01-01T10:00:00Z">
<meta property="og:video:tag" content="tag1,tag2">
<meta property="og:video:director" content="Meipai Creator">
<meta name="interactionCount" content="999">
<meta name="duration" content="PT1M30S">
</head><body>
<script>var p = {file: encodeURIComponent('https://cdn.example.com/meipai/index.m3u8')};</script>
<div data-video="https://cdn.example.com/meipai/video.mp4"></div>
</body></html>"""

# ---- Nuvid ----
NUVID_JSON = {
    "title": "Nuvid title",
    "files": {"lq": "https://cdn.example.com/nuvid/360.mp4", "hq": "https://cdn.example.com/nuvid/720.mp4"},
    "duration": "1:23",
    "poster": "https://cdn.example.com/nuvid/poster.jpg",
}
NUVID_MOBILE = """<html><body>
<div class="video-tmb-wrap"><img src="https://cdn.example.com/nuvid/t1.jpg" /></div>
<div class="video-tmb-wrap"><img src="https://cdn.example.com/nuvid/t2.jpg" /></div>
</body></html>"""

# ---- ShemarooMe ----
from yt_dlp.aes import aes_cbc_encrypt_bytes
_SHEM_KEY = bytes(range(16))
_SHEM_M3U8 = "https://cdn.example.com/shem/index.m3u8"
_SHEM_ENC = aes_cbc_encrypt_bytes(_SHEM_M3U8.encode('ascii'), _SHEM_KEY, bytes(16))
SHEM_PAGE = """<html><head>
<meta property="og:image" content="https://cdn.example.com/shem/thumb.jpg">
</head><body>
<input type="hidden" id="ma_title" value="Shemaroo title">
<input type="hidden" id="content_definition" value="HD">
<input type="hidden" id="catalog_id" value="cat-1">
<input type="hidden" id="item_category" value="movie">
<input type="hidden" id="content_id" value="cont-1">
<p itemprop="uploadDate">2020-05-01</p>
<div>Synopsis</div><p>Shemaroo desc text</p></div>
</body></html>"""
SHEM_LISTS = {
    "status": True,
    "new_play_url": base64.b64encode(_SHEM_ENC).decode(),
    "key": base64.b64encode(_SHEM_KEY).decode(),
    "stream_key": "shem-stream-key",
    "subtitle": "//cdn.example.com/shem/en.srt",
}

# ---- Holodex ----
HOLODEX_PLAYLIST = {
    "name": "Holodex PL",
    "videos": [{"id": "9kQ2GtvDV3s"}, {"id": "dQw4w9WgXcQ"}],
}

# ---- Scrolller ----
SCROLLLER_JSON = {"data": {"getSubredditPost": {
    "id": "r-test",
    "title": "Scrolller title",
    "isNsfw": False,
    "mediaSources": [
        {"url": "https://cdn.example.com/scrolller/thumb.jpg", "width": 640, "height": 360},
        {"url": "https://cdn.example.com/scrolller/video.mp4", "width": 1280, "height": 720},
    ],
}}}

# ---- MediaWorksNZ ----
MEDIAWORKSNZ_JSON = {"asset": {
    "drm": "NonDRM",
    "type": "video",
    "streamingUrl": "https://cdn.example.com/mwnz/index.m3u8",
    "title": "MediaWorks title",
    "description": "MediaWorks desc",
    "duration": 120,
    "dateadded": "2020-01-01T10:00:00Z",
    "brand": "Newshub",
    "thumbnails": ["https://cdn.example.com/mwnz/t1.jpg", "https://cdn.example.com/mwnz/t2.jpg"],
}}

# ---- PornoVoisines ----
PV_SETTINGS_URL = {"video_settings_url": "https://cdn.example.com/pv/settings.json"}
PV_SETTINGS = {"data": {
    "variants": {
        "HLS": "https://cdn.example.com/pv/index.m3u8",
        "MP4": [{"url": "https://cdn.example.com/pv/720.mp4", "height": 720, "bitrate": 1000}],
    },
    "main": {"duration": 600},
    "subtitles": "https://cdn.example.com/pv/fr.srt",
}}
PV_PAGE = """<html><head>
<meta property="og:title" content="PV title">
<meta property="og:description" content="PV desc">
</head><body>
<img class="thumb" src="https://cdn.example.com/pv/thumb.jpg">
<p>Le <b>2020/01/02</b></p>
<p>1234 vues</p>
<p>Note : 4,5</p>
<p>Catégories : <b>Cat1, Cat2</b></p>
</body></html>"""

# ---- Streamable ----
STREAMABLE_JSON = {
    "status": 2,
    "title": "Streamable title",
    "reddit_title": "Streamable reddit title",
    "description": "Streamable desc",
    "thumbnail_url": "//cdn.example.com/streamable/thumb.jpg",
    "owner": {"user_name": "streamuser"},
    "date_added": 1700000000,
    "duration": 60,
    "plays": 100,
    "files": {
        "mp4": {"url": "//cdn.example.com/streamable/video.mp4", "width": 1280, "height": 720,
                "size": 12345, "framerate": 30, "bitrate": 2000,
                "input_metadata": {"video_codec_name": "h264", "audio_codec_name": "aac"}},
    },
}

# ---- GoPro ----
GOPRO_PAGE = """<html><head>
<meta property="og:title" content="GoPro OG title">
<meta property="og:image" content="https://cdn.example.com/gopro/thumb.jpg">
</head><body>
<script>window.__reflectData = {"collectionMedia": [{"id": "gopro-1", "source_duration": 60, "music_track_artist": "Artist One", "music_track_name": "Track One"}], "collection": {"title": "GoPro Collection", "created_at": "2020-01-01T10:00:00Z"}, "account": {"nickname": "goprouser"}};</script>
</body></html>"""
GOPRO_DOWNLOAD = {"_embedded": {"variations": [
    {"url": "https://cdn.example.com/gopro/1080.mp4", "quality": "1080p", "label": "High",
     "type": "mp4", "width": 1920, "height": 1080},
    {"url": "https://cdn.example.com/gopro/720.mp4", "quality": "720p", "label": "Medium",
     "type": "mp4", "width": 1280, "height": 720},
]}}

# ---- NDTV ----
NDTV_PAGE = """<html><head>
<meta property="og:title" content="NDTV OG title">
<meta property="og:description" content="NDTV desc (Read more)">
<meta property="og:image" content="https://cdn.example.com/ndtv/thumb.jpg">
<meta name="publish-date" content="2020-01-02">
</head><body>
<script>var __title = 'NDTV video title'; var filename = 'ndtv-video.mp4'; var duration = '1:23';</script>
</body></html>"""

# ---- ManyVids ----
MANYVIDS_PRIVATE = {"data": {
    "teaser": {"filepath": "https://cdn.example.com/mv/teaser.mp4"},
    "transcodedFilepath": "https://cdn.example.com/mv/transcoded.mp4",
    "filepath": "https://cdn.example.com/mv/full_720.mp4",
}}
MANYVIDS_PUBLIC = {"data": {
    "title": "ManyVids title",
    "description": "ManyVids desc",
    "model": {"displayName": "Model One"},
    "screenshot": "https://cdn.example.com/mv/shot.jpg",
    "thumbnail": "https://cdn.example.com/mv/thumb.jpg",
    "views": "1,234",
    "likes": "56",
    "launchDate": "2020-01-02T10:00:00Z",
    "videoDuration": "5:00",
    "tagList": [{"label": "tag1"}, {"label": "tag2"}],
}}

# ---- Sina ----
SINA_PAGE = """<html><body>
<script>var video_id: '12345';</script>
</body></html>"""
SINA_H5PLAY = {"code": 1, "data": {
    "title": "Sina title",
    "description": " Sina desc ",
    "image": "https://cdn.example.com/sina/thumb.jpg",
    "length": 60,
    "create_time": 1700000000,
    "videos": {"mp4": {
        "hd": {"file_api": "https://cdn.example.com/sina/video.mp4", "file_id": "file-1"},
        "sd": {"file_api": "https://cdn.example.com/sina/video-sd.mp4", "file_id": "file-2"},
    }},
}}

# ---- Libsyn ----
LIBSYN_PAGE = """<html><head><title>Libsyn</title></head><body>
<h3>Podcast Show</h3>
<div class="episode-title">Episode Title</div>
<script>var playlistItem = {"item_title": "Episode Title", "media_url_libsyn": "https://cdn.example.com/libsyn/ep.mp3", "media_url": "https://cdn.example.com/libsyn/ep2.mp3", "download_link": "https://cdn.example.com/libsyn/ep-dl.mp3", "release_date": "January 2, 2020"};</script>
<p id="info_text_body">Libsyn description text</p>
<div class="release_date">Released: January 2, 2020</div>
</body></html>"""

# ---- MuseAI ----
MUSEAI_PAGE = """<html><body>
<script>player.setData({"url": "https://cdn.example.com/muse/video/data", "filename": "video.mp4", "width": 1280, "height": 720, "size": 12345, "title": "MuseAI title", "description": "MuseAI desc", "duration": 60, "tcreated": 1700000000, "owner_name": "Muse Owner", "owner_username": "museowner", "views": 100, "mature": false});</script>
</body></html>"""

# ---- Piapro ----
PIAPRO_PAGE = """<html><head>
<meta name="twitter:image" content="https://cdn.example.com/piapro/thumb.jpg">
</head><body>
<div class="contents_title">Piapro song title</div>
<div class="contents_description">Piapro desc</div>
<div class="contents_creator"><a href="/creator123">Creator Name</a></div>
<div class="contents_creator_txt">Creator Name</div>
<a href="?categoryId=1">cat</a>
<p>投稿日： 2020-01-02 12:00 </p>
<p>長さ： 3:21 </p>
<p>閲覧数： 1,234 </p>
<p>サイズ： 1,234,567 </p>
<script>var x = {"url": "https://cdn.example.com/piapro/song.mp3"};</script>
</body></html>"""

# ---- GBNews ----
GBNEWS_PAGE = """<html><head>
<meta property="og:title" content="BBC deletes post after furious backlash">
<meta property="og:description" content="The post was criticised by former employers">
<meta property="og:image" content="https://cdn.example.com/gbnews/thumb.jpg">
</head><body>
<div class="simplestream" data-id="GB003" data-env="production" data-uvid="52264136" data-key="key1" data-type="vod"></div>
</body></html>"""
GBNEWS_SSMP = {"response": {"api_hostname": "https://api.example.com/gb"}}
GBNEWS_STREAM = {"response": {"stream": "https://cdn.example.com/gbnews/index.m3u8"}}

# ---- MediaKlikk ----
MEDIAKLIKK_PAGE = """<html><head>
<meta property="og:title" content="MediaKlikk OG title">
</head><body>
<script>loadPlayer({"contentId": 12345, "title": "MediaKlikk title", "token": "tok%3Dabc", "bgImage": "https://cdn.example.com/mk/thumb.jpg"});</script>
</body></html>"""
MEDIAKLIKK_PLAYER = """<html><body>
<script>pl.setup({"playlist": [{"type": "hls", "file": "https://cdn.example.com/mk/index.m3u8"}, {"type": "mp4", "file": "https://cdn.example.com/mk/video.mp4"}]});</script>
</body></html>"""

# ---- Pornbox ----
PORNBOX_PUBLIC = {
    "scene_name": " Pornbox Scene ",
    "small_description": " Pornbox desc ",
    "studio": "Studio One",
    "runtime": "1:00:00",
    "models": [{"model_name": "Model A"}],
    "male_models": [{"model_name": "Model B"}],
    "player_poster": "https://cdn.example.com/pb/thumb.jpg",
    "niches": [{"niche": "Niche1"}, {"niche": "Niche2"}],
    "studios": {"release_date": "2020-01-02T10:00:00Z"},
    "publish_date": "2020-01-03T10:00:00Z",
    "price": {"is_available_for_free": True},
    "is_purchased": True,
    "subtitles": ["en", "fr"],
    "medias": [{"title": "Full video", "media_id": 999}],
}
PORNBOX_STREAM = {"qualities": [
    {"src": "https://cdn.example.com/pb/720.mp4", "bitrate": 1000000, "quality": "hd", "size": "720p"},
    {"src": "https://cdn.example.com/pb/1080.mp4", "bitrate": 2000000, "quality": "1080p", "size": "1080p"},
]}
PORNBOX_PUBLIC_LOCKED = dict(PORNBOX_PUBLIC)
PORNBOX_PUBLIC_LOCKED.update({"is_purchased": False})

# ---- PodbayFM ----
PODCAST_EPISODE = {
    "_id": "62306451f4a48e58d0c4d6a8",
    "title": "Part One: Kissinger",
    "mediaURL": "https://cdn.example.com/podbay/ep.mp3",
    "description": "<p>Podbay desc</p>",
    "image": _jwt({"url": "https://cdn.example.com/podbay/thumb.jpg"}),
    "timestamp": 1647338400,
    "duration": 5001,
}
PODBAY_PAGE = """<html><body>
<script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"episode": """ + _j(PODCAST_EPISODE) + """}}}</script>
</body></html>"""
PODBAY_CHANNEL_P0 = {"podcast": {
    "title": "Behind the Bastards",
    "episodes": [dict(PODCAST_EPISODE), dict(PODCAST_EPISODE, _id="62306451f4a48e58d0c4d6a9",
                                             title="Part Two", timestamp=1647424800)],
}}
PODBAY_CHANNEL_P1 = {"podcast": {"title": "Behind the Bastards", "episodes": []}}

# ---- Germanupa ----
GERMANUPA_PAGE = """<html><body>
<iframe data-src="https://germanupa.de/media/oembed?url=https%3A%2F%2Fvimeo.com%2F909179246"></iframe>
</body></html>"""

# ---- MySpass ----
MYSPASS_XML = """<?xml version="1.0" encoding="UTF-8"?>
<video>
<title>17.02.2013 - Die Highlights, Teil 2</title>
<url_flv>http://cdn.example.com/myspass2009/11741/1/2/video.mp4</url_flv>
<imagePreview>https://cdn.example.com/myspass/thumb.jpg</imagePreview>
<description>MySpass desc</description>
<duration>5:23</duration>
<format>Absolute Mehrheit</format>
<season>2</season>
<season_id>544</season_id>
<episode>1</episode>
</video>"""

# ---- ElPais ----
ELPAIS_PAGE = """<html><head>
<meta property="og:title" content="ElPais OG title">
<meta property="og:description" content="ElPais desc">
<meta property="og:image" content="https://cdn.example.com/elpais/thumb.jpg">
<meta name="datePublished" content="2014-02-06">
</head><body>
<script>var url_cache = "https://cdn.example.com/elpais/"; var id_multimedia = 'abc123'; var tituloVideo = 'Tiempo nuevo, recetas viejas';</script>
</body></html>"""
ELPAIS_VDPEP = 'callback({"mp4": "video.mp4"});'

# ---- SharePoint ----
SHAREPOINT_PAGE = """<html><body>
<script>var g_fileInfo = {"VroomItemId": "sp-1", ".transformUrl": "https://tenant.sharepoint.com/sites/x/_layouts/15/videomanifest?x=1", ".ctag": "ctag1", "downloadUrl": "https://tenant.sharepoint.com/sites/x/video.mp4", "extension": "mp4", "name": "video.mp4", "size": 12345, "isAudio": false, "title": "SharePoint title", "authorId": "user1", "MediaServiceFastMetadata": "{\\"media\\": {\\"duration\\": 600000000}}", "thumbnailUrl": "https://cdn.example.com/sp/thumb.jpg"};</script>
</body></html>"""

# ---- SoftWhiteUnderbelly ----
SOFTWHITE_PAGE = """<html><head>
<meta name="description" content="Soft White Underbelly interview and portrait of Kenneth.">
<meta property="og:image" content="https://vhx.imgix.net/softwhiteunderbelly/assets/thumb.jpg">
</head><body>
<script>var x = {embed_url: 'https://embed.vhx.tv/videos/3201266?autoplay=1'};</script>
<div id="watch-info"><div class="video-title">Appalachian Man interview-Kenneth</div></div>
</body></html>"""

# ---- Plyr ----
PLYR_VIMEO_PAGE = """<html><body>
<div data-plyr-embed-id="https://player.vimeo.com/video/522319456/90e5c96063?dnt=1" data-plyr-provider="vimeo"></div>
</body></html>"""
PLYR_YOUTUBE_PAGE = """<html><body>
<div data-plyr-provider="youtube" data-plyr-embed-id="GF-BjYKoAqI"></div>
</body></html>"""
PLYR_VNIS_PAGE = """<html><body>
<div data-plyr-embed-id="B1TZV8rNZoc" data-plyr-provider="youtube"></div>
</body></html>"""

PAGES = {
    'https://video.kompas.com/watch/164474/kim-jong-un-siap-kirim-nuklir-lawan-as-dan-korsel': KOMPAS_PAGE,
    'https://vtm.be/gast-vernielt-genkse-hotelkamer~ve7534523-279f-4b4d-a5c9-a33ffdbe23e1': VTM_PAGE,
    'https://mychannels.video/embed/193993': MYCHANNELS_EMBED,
    'https://mychannels.video/embed/192445': MYCHANNELS_EMBED,
    'https://popcorntimes.tv/de/m/A1XCFvz/haensel-und-gretel-opera-fantasy': POPCORN_PAGE,
    'https://www.nzonscreen.com/title/shoop-shoop-diddy-wop-cumma-cumma-wang-dang-1982': NZONSCREEN_PAGE,
    'http://www.pinkbike.com/video/402811': PINKBIKE_PAGE,
    'https://www.expressen.se/tv/ledare/ledarsnack/ledarsnack-om-arbetslosheten-bland-kvinnor-i-speciellt-utsatta-omraden/': EXPRESSEN_PAGE,
    'https://www.monstercat.com/release/742779548009': MONSTERCAT_PAGE,
    'http://www.rtl2.de/sendung/grip-das-motormagazin/folge/folge-203-0': RTL2_PAGE,
    'https://www.cnbc.com/video/2023/12/07/mcdonalds-just-unveiled-cosmcsits-new-spinoff-brand.html': CNBC_PAGE,
    'http://www.gaskrank.tv/tv/motorrad-fun/strike-einparken-durch-anfaenger-crash-mit-groesserem-flurschaden.htm': GASKRANK_PAGE,
    'https://www.moviepilot.de/movies/some-movie': MOVIEPILOT_PAGE,
    'https://www.moviepilot.de/movies/some-movie/trailer': MOVIEPILOT_PAGE,
    'https://www.startv.com.tr/dizi/cocuk/bolumler/3-bolum': STARTV_PAGE,
    'https://www.mirror.co.uk/tv/tv-news/love-island-fans-baffled-after-27163139': MIRROR_PAGE,
    'https://members.nubiles-porn.com/video/watch/165320/trying-to-focus-my-one-track-mind-s3e1': NUBILES_PAGE,
    'http://news.sportbox.ru/vdl/player/ci/211355': SPORTBOX_PAGE,
    'http://www.meipai.com/media/531697625': MEIPAI_PAGE,
    'http://m.nuvid.com/video/12345': NUVID_MOBILE,
    'https://www.shemaroome.com/movies/dil-hai-tumhaara': SHEM_PAGE,
    'https://podbay.fm/p/behind-the-bastards/e/1647338400': PODBAY_PAGE,
    'https://germanupa.de/mediathek/4-figma-beratung-deine-sprechstunde-fuer-figma-fragen': GERMANUPA_PAGE,
    'https://www.softwhiteunderbelly.com/videos/kenneth-final1': SOFTWHITE_PAGE,
    'https://www.gbnews.com/news/bbc-claudine-gay-harvard-university-antisemitism-row': GBNEWS_PAGE,
    'https://www.mediaklikk.hu/video/2020/01/02/example/': MEDIAKLIKK_PAGE,
    'https://muse.ai/embed/YdTWvUW': MUSEAI_PAGE,
    'https://piapro.jp/t/NXYR': PIAPRO_PAGE,
    'https://html5-player.libsyn.com/embed/episode/id/12345': LIBSYN_PAGE,
    'http://video.sina.com.cn/v/b/101314253-1290078633.html': SINA_PAGE,
    'https://www.ndtv.com/video/example-1234567': NDTV_PAGE,
    'http://blogs.elpais.com/la-voz-de-inaki/2014/02/tiempo-nuevo-recetas-viejas.html': ELPAIS_PAGE,
    'http://www.pornovoisines.com/videos/show/919/recherche-appartement.html': PV_PAGE,
    'https://gopro.com/v/ZNVvED8QDzR5V': GOPRO_PAGE,
    'https://tenant.sharepoint.com/sites/x/stream.aspx?id=abc123': SHAREPOINT_PAGE,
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
    body = ''
    if isinstance(data, (bytes, bytearray)):
        body = data.decode('utf-8', 'replace')
    elif isinstance(data, str):
        body = data
    if url.startswith('https://apidam.jixie.io/api/public/stream'):
        return FakeResponse(_j(JIXIE_API), url)
    if url.startswith('https://api.mychannels.world/v1/embed/video/192445'):
        return FakeResponse(_j(MYCHANNELS_API), url)
    if url.startswith('https://api.mychannels.world/v1/embed/video/193993'):
        return FakeResponse(_j(MYCHANNELS_API_MEDIALAAN), url)
    if url.startswith('https://services.radio-canada.ca/media/meta/v1/index.ashx'):
        return FakeResponse(_j(RC_META), url)
    if url.startswith('https://services.radio-canada.ca/media/validation/v2/'):
        return FakeResponse(_j(RC_VALIDATION), url)
    if url.startswith('https://services.radio-canada.ca/toutv/presentation/'):
        return FakeResponse(_j(TOUTV_PRESENTATION), url)
    if url.startswith('https://event.on24.com/apic/utilApp/EventConsoleCachedServlet'):
        return FakeResponse(_j(ON24_JSON), url)
    if url.startswith('https://production.mzaalo.com/platform/api/v2/player/details'):
        return FakeResponse(_j(MZAALO_DETAILS), url)
    if url.startswith('https://service.rtl2.de/api-player-vipo/video.php'):
        return FakeResponse(_j(RTL2_JSON), url)
    if url.startswith('https://api.example.com/startv/info/'):
        return FakeResponse(_j(STARTV_INFO), url)
    if url.startswith('https://streetvoice.com/api/v4/song/123688/'):
        if url.endswith('/hls/file/') or url.endswith('/file/') or url.endswith('/file/original/'):
            kind = url.split('/song/123688/')[1]
            return FakeResponse(_j({'file': f'https://cdn.example.com/sv/{kind.replace("/", "_")}.mp3.128k'}), url)
        return FakeResponse(_j(STREETVOICE_SONG), url)
    if url.startswith('https://cdn.jwplayer.com/v2/media/'):
        return FakeResponse(_j(JWPLAYER_JSON), url)
    if url.startswith('https://www.nuvid.com/player_config_json/'):
        return FakeResponse(_j(NUVID_JSON), url)
    if url.startswith('https://www.shemaroome.com/users/user_all_lists'):
        return FakeResponse(_j(SHEM_LISTS), url)
    if url.startswith('https://holodex.net/api/v2/playlist/'):
        return FakeResponse(_j(HOLODEX_PLAYLIST), url)
    if url.startswith('https://api.scrolller.com/api/v2/graphql'):
        return FakeResponse(_j(SCROLLLER_JSON), url)
    if 'pornovoisines.com/api/video/' in url:
        return FakeResponse(_j(PV_SETTINGS_URL), url)
    if url.startswith('https://cdn.example.com/pv/settings.json'):
        return FakeResponse(_j(PV_SETTINGS), url)
    if url.startswith('https://ajax.streamable.com/videos/'):
        return FakeResponse(_j(STREAMABLE_JSON), url)
    if url.startswith('https://api.gopro.com/media/'):
        return FakeResponse(_j(GOPRO_DOWNLOAD), url)
    if url.startswith('https://www.manyvids.com/bff/store/video/530341/private'):
        return FakeResponse(_j(MANYVIDS_PRIVATE), url)
    if url.startswith('https://www.manyvids.com/bff/store/video/530341'):
        return FakeResponse(_j(MANYVIDS_PUBLIC), url)
    if url.startswith('http://s.video.sina.com.cn/video/h5play'):
        return FakeResponse(_j(SINA_H5PLAY), url)
    if url.startswith('https://mm-v2.simplestream.com/ssmp/api.php'):
        return FakeResponse(_j(GBNEWS_SSMP), url)
    if url.startswith('https://api.example.com/gb/api/'):
        return FakeResponse(_j(GBNEWS_STREAM), url)
    if url.startswith('https://player.mediaklikk.hu/playernew/player.php'):
        return FakeResponse(MEDIAKLIKK_PLAYER, url)
    if url.startswith('https://pornbox.com/contents/212108'):
        return FakeResponse(_j(PORNBOX_PUBLIC), url)
    if url.startswith('https://pornbox.com/contents/999'):
        return FakeResponse(_j(PORNBOX_PUBLIC_LOCKED), url)
    if url.startswith('https://pornbox.com/media/999/stream'):
        return FakeResponse(_j(PORNBOX_STREAM), url)
    if url.startswith('https://podbay.fm/api/podcast'):
        if 'page=1' in url:
            return FakeResponse(_j(PODBAY_CHANNEL_P1), url)
        return FakeResponse(_j(PODBAY_CHANNEL_P0), url)
    if url.startswith('http://elpais.com/vdpep/1/'):
        return FakeResponse(ELPAIS_VDPEP, url)
    if url.startswith('https://otoplayer.philharmoniedeparis.fr/fr/config/1129666.json'):
        return FakeResponse(_j(PDP_CONFIG), url)
    if url.startswith('https://otoplayer.philharmoniedeparis.fr/fr/config/1032066.json'):
        return FakeResponse(_j(PDP_CONFIG_CHAPTERS), url)
    if url.startswith('https://tenant.sharepoint.com/sites/x/_layouts/15/videomanifest'):
        if 'format=dash' in url:
            return FakeResponse(MPD, url)
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://vodupload-api.mediaworks.nz/library/asset/published/'):
        return FakeResponse(_j(MEDIAWORKSNZ_JSON), url)
    if url.startswith('https://muse.ai/embed/'):
        return FakeResponse(MUSEAI_PAGE, url)
    if url.startswith('https://www.1news.co.nz/2022/09/29/cows-painted-green-on-parliament-lawn-in-climate-protest/'):
        return FakeResponse(_j({"content_elements": [{"subtype": "video", "embed": {"config": {"brightcoveAccount": "963482464001", "brightcoveVideoId": "6312993358112"}}}], "headlines": {"basic": "Cows painted green"}}), url)
    if url.startswith('http://www.myspass.de/myspass/includes/apps/video/getvideometadataxml.php'):
        return FakeResponse(MYSPASS_XML, url)
    if 'manifest.f4m' in url:
        if fatal:
            raise ExtractorError('no fixture (f4m): ' + url)
        return False
    if url.startswith('https://cdn.example.com/cnbc/master.m3u8') or url.startswith('https://cdn.example.com/rtl2/master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/'):
        if url.endswith('.m3u8'):
            return FakeResponse(M3U8_MASTER, url)
        if url.endswith('.mpd'):
            return FakeResponse(MPD, url)
        if url.endswith('.mp4'):
            return FakeResponse('', url)
    if url in PAGES:
        return FakeResponse(PAGES[url], url)
    if url.endswith('.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.endswith('.mpd'):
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
    from yt_dlp.extractor.kompas import KompasVideoIE
    from yt_dlp.extractor.vtm import VTMIE
    from yt_dlp.extractor.medialaan import MedialaanIE
    from yt_dlp.extractor.radiocanada import RadioCanadaIE, RadioCanadaAudioVideoIE
    from yt_dlp.extractor.toutv import TouTvIE
    from yt_dlp.extractor.popcorntimes import PopcorntimesIE
    from yt_dlp.extractor.nzonscreen import NZOnScreenIE
    from yt_dlp.extractor.pinkbike import PinkbikeIE
    from yt_dlp.extractor.on24 import On24IE
    from yt_dlp.extractor.mzaalo import MzaaloIE
    from yt_dlp.extractor.expressen import ExpressenIE
    from yt_dlp.extractor.monstercat import MonstercatIE
    from yt_dlp.extractor.philharmoniedeparis import PhilharmonieDeParisIE
    from yt_dlp.extractor.rtl2 import RTL2IE
    from yt_dlp.extractor.cnbc import CNBCVideoIE
    from yt_dlp.extractor.gaskrank import GaskrankIE
    from yt_dlp.extractor.moviepilot import MoviepilotIE
    from yt_dlp.extractor.startv import StarTVIE
    from yt_dlp.extractor.streetvoice import StreetVoiceIE
    from yt_dlp.extractor.mirrorcouk import MirrorCoUKIE
    from yt_dlp.extractor.jwplatform import JWPlatformIE
    from yt_dlp.extractor.nubilesporn import NubilesPornIE
    from yt_dlp.extractor.sportbox import SportBoxIE
    from yt_dlp.extractor.meipai import MeipaiIE
    from yt_dlp.extractor.nuvid import NuvidIE
    from yt_dlp.extractor.shemaroome import ShemarooMeIE
    from yt_dlp.extractor.holodex import HolodexIE
    from yt_dlp.extractor.scrolller import ScrolllerIE
    from yt_dlp.extractor.mediaworksnz import MediaWorksNZVODIE
    from yt_dlp.extractor.pornovoisines import PornoVoisinesIE
    from yt_dlp.extractor.streamable import StreamableIE
    from yt_dlp.extractor.gopro import GoProIE
    from yt_dlp.extractor.ndtv import NDTVIE
    from yt_dlp.extractor.manyvids import ManyVidsIE
    from yt_dlp.extractor.sina import SinaIE
    from yt_dlp.extractor.embedly import EmbedlyIE
    from yt_dlp.extractor.libsyn import LibsynIE
    from yt_dlp.extractor.museai import MuseAIIE
    from yt_dlp.extractor.piapro import PiaproIE
    from yt_dlp.extractor.gbnews import GBNewsIE
    from yt_dlp.extractor.mediaklikk import MediaKlikkIE
    from yt_dlp.extractor.pornbox import PornboxIE
    from yt_dlp.extractor.podbayfm import PodbayFMIE, PodbayFMChannelIE
    from yt_dlp.extractor.germanupa import GermanupaIE
    from yt_dlp.extractor.myspass import MySpassIE
    from yt_dlp.extractor.elpais import ElPaisIE
    from yt_dlp.extractor.mux import MuxIE
    from yt_dlp.extractor.softwhiteunderbelly import SoftWhiteUnderbellyIE
    from yt_dlp.extractor.sharepoint import SharePointIE
    return {
        'kompas': (KompasVideoIE, 'https://video.kompas.com/watch/164474/kim-jong-un-siap-kirim-nuklir-lawan-as-dan-korsel'),
        'vtm': (VTMIE, 'https://vtm.be/gast-vernielt-genkse-hotelkamer~ve7534523-279f-4b4d-a5c9-a33ffdbe23e1'),
        'medialaan': (MedialaanIE, 'https://mychannels.video/embed/193993'),
        'radiocanada': (RadioCanadaIE, 'http://ici.radio-canada.ca/widgets/mediaconsole/medianet/7184272'),
        'radiocanada_audiovideo': (RadioCanadaAudioVideoIE, 'http://ici.radio-canada.ca/audio-video/media-7527184/barack-obama-au-vietnam'),
        'toutv': (TouTvIE, 'http://ici.tou.tv/garfield-tout-court/S2015E17'),
        'popcorntimes': (PopcorntimesIE, 'https://popcorntimes.tv/de/m/A1XCFvz/haensel-und-gretel-opera-fantasy'),
        'nzonscreen': (NZOnScreenIE, 'https://www.nzonscreen.com/title/shoop-shoop-diddy-wop-cumma-cumma-wang-dang-1982'),
        'pinkbike': (PinkbikeIE, 'http://www.pinkbike.com/video/402811/'),
        'on24': (On24IE, 'https://event.on24.com/wcc/r/2197467/5DF57BE53237F36A43B478DD36277A84'),
        'mzaalo': (MzaaloIE, 'https://www.mzaalo.com/play/movie/c0958d9f-f90e-4503-a755-44358758921d/Jamun'),
        'expressen': (ExpressenIE, 'https://www.expressen.se/tv/ledare/ledarsnack/ledarsnack-om-arbetslosheten-bland-kvinnor-i-speciellt-utsatta-omraden/'),
        'monstercat': (MonstercatIE, 'https://www.monstercat.com/release/742779548009'),
        'pdp': (PhilharmonieDeParisIE, 'https://philharmoniedeparis.fr/fr/live/concert/1129666-danses-symphoniques'),
        'pdp_chapters': (PhilharmonieDeParisIE, 'https://philharmoniedeparis.fr/fr/live/concert/1032066-akademie-fur-alte-musik-berlin'),
        'rtl2': (RTL2IE, 'http://www.rtl2.de/sendung/grip-das-motormagazin/folge/folge-203-0'),
        'cnbc': (CNBCVideoIE, 'https://www.cnbc.com/video/2023/12/07/mcdonalds-just-unveiled-cosmcsits-new-spinoff-brand.html'),
        'gaskrank': (GaskrankIE, 'http://www.gaskrank.tv/tv/motorrad-fun/strike-einparken-durch-anfaenger-crash-mit-groesserem-flurschaden.htm'),
        'moviepilot': (MoviepilotIE, 'https://www.moviepilot.de/movies/some-movie'),
        'startv': (StarTVIE, 'https://www.startv.com.tr/dizi/cocuk/bolumler/3-bolum'),
        'streetvoice': (StreetVoiceIE, 'https://streetvoice.com/skippylu/songs/123688/'),
        'mirrorcouk': (MirrorCoUKIE, 'https://www.mirror.co.uk/tv/tv-news/love-island-fans-baffled-after-27163139'),
        'jwplatform': (JWPlatformIE, 'http://content.jwplatform.com/players/nPripu9l-ALJ3XQCI.js'),
        'nubilesporn': (NubilesPornIE, 'https://members.nubiles-porn.com/video/watch/165320/trying-to-focus-my-one-track-mind-s3e1'),
        'sportbox': (SportBoxIE, 'http://news.sportbox.ru/vdl/player/ci/211355'),
        'meipai': (MeipaiIE, 'http://www.meipai.com/media/531697625'),
        'nuvid': (NuvidIE, 'https://www.nuvid.com/video/12345'),
        'shemaroome': (ShemarooMeIE, 'https://www.shemaroome.com/movies/dil-hai-tumhaara'),
        'holodex_single': (HolodexIE, 'https://holodex.net/watch/9kQ2GtvDV3s'),
        'holodex_playlist': (HolodexIE, 'https://holodex.net/api/v2/playlist/123'),
        'scrolller': (ScrolllerIE, 'https://scrolller.com/a-helping-hand-1k9pxikxkw'),
        'mediaworksnz': (MediaWorksNZVODIE, 'https://vodupload-api.mediaworks.nz/library/asset/published/VID00359'),
        'pornovoisines': (PornoVoisinesIE, 'http://www.pornovoisines.com/videos/show/919/recherche-appartement.html'),
        'streamable': (StreamableIE, 'https://streamable.com/abc123'),
        'gopro': (GoProIE, 'https://gopro.com/v/ZNVvED8QDzR5V'),
        'ndtv': (NDTVIE, 'https://www.ndtv.com/video/example-1234567'),
        'manyvids': (ManyVidsIE, 'https://www.manyvids.com/Video/530341/mv-tips-tricks'),
        'sina': (SinaIE, 'http://video.sina.com.cn/v/b/101314253-1290078633.html'),
        'embedly': (EmbedlyIE, 'https://cdn.embedly.com/widgets/media.html?src=https%3A%2F%2Fwww.youtube.com%2Fwatch%3Fv%3DdQw4w9WgXcQ&url=https%3A%2F%2Fexample.com'),
        'libsyn': (LibsynIE, 'https://html5-player.libsyn.com/embed/episode/id/12345'),
        'museai': (MuseAIIE, 'https://muse.ai/embed/YdTWvUW'),
        'piapro': (PiaproIE, 'https://piapro.jp/t/NXYR'),
        'gbnews': (GBNewsIE, 'https://www.gbnews.com/news/bbc-claudine-gay-harvard-university-antisemitism-row'),
        'mediaklikk': (MediaKlikkIE, 'https://www.mediaklikk.hu/video/2020/01/02/example/'),
        'pornbox': (PornboxIE, 'https://pornbox.com/application/watch-page/212108'),
        'pornbox_locked': (PornboxIE, 'https://pornbox.com/application/watch-page/999'),
        'podbayfm': (PodbayFMIE, 'https://podbay.fm/p/behind-the-bastards/e/1647338400'),
        'podbayfm_channel': (PodbayFMChannelIE, 'https://podbay.fm/p/behind-the-bastards'),
        'germanupa': (GermanupaIE, 'https://germanupa.de/mediathek/4-figma-beratung-deine-sprechstunde-fuer-figma-fragen'),
        'myspass': (MySpassIE, 'http://www.myspass.de/myspass/shows/tvshows/absolute-mehrheit/Absolute-Mehrheit-vom-17022013-Die-Highlights-Teil-2--/11741/'),
        'elpais': (ElPaisIE, 'http://blogs.elpais.com/la-voz-de-inaki/2014/02/tiempo-nuevo-recetas-viejas.html'),
        'mux': (MuxIE, 'https://player.mux.com/OCtRWZiZqKvLbnZ32WSEYiGNvHdAmB01j'),
        'softwhite': (SoftWhiteUnderbellyIE, 'https://www.softwhiteunderbelly.com/videos/kenneth-final1'),
        'sharepoint': (SharePointIE, 'https://tenant.sharepoint.com/sites/x/stream.aspx?id=abc123'),
    }[cls]


def main():
    cases = sys.argv[1:] or None
    import inspect
    src = inspect.getsource(get_ie)
    keys = []
    for line in src.splitlines():
        if "': (" in line:
            keys.append(line.split("'")[1])
    # VTM requires a login cookie in Python; the C++ port skips
    # _real_initialize (no cookie store), so neutralize it here.
    from yt_dlp.extractor.vtm import VTMIE
    VTMIE._real_initialize = lambda self: None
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
    # Webpage-only extractors (no _real_extract).
    from yt_dlp.extractor.plyr import PlyrEmbedIE
    for key, url, page in [
        ('plyr_vimeo', 'https://www.dhm.de/zeughauskino/filmreihen/online-filmreihen/filme-des-marshall-plans/200000000-mouths/', PLYR_VIMEO_PAGE),
        ('plyr_youtube', 'https://www.inarcassa.it/', PLYR_YOUTUBE_PAGE),
        ('plyr_youtube_bare', 'https://www.vnis.edu.vn', PLYR_VNIS_PAGE),
    ]:
        if cases and key not in cases:
            continue
        try:
            info = list(PlyrEmbedIE._extract_embed_urls(url, page))
        except Exception as e:
            print(f'=== {key}: ERROR {type(e).__name__}: {e}')
            continue
        print(f'=== {key} ===')
        print(dump(info))


if __name__ == '__main__':
    main()
