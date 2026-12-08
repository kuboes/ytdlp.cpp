"""Oracle for the C++ group23 port: run Python yt-dlp's real extractors
on the same fixtures the C++ tests embed, and dump JSON.

Usage: python3 cpp/scripts/oracle_group23.py [case ...]
"""
import io
import json
import os
import re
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


# ---- Tele5 / DiscoveryPlus ----
TELE5_CMS_TREK = {"blocks": [
    {"videoId": "4140114"},
    {"videoId": "4140115"},
]}
TELE5_CMS_FILM = {"blocks": [
    {"videoId": "4102641"},
]}


def disco_video(video_id, name, desc, dur_ms, pub, season, episode, show):
    return {"data": {"id": video_id, "attributes": {
        "name": name, "description": desc, "videoDuration": dur_ms,
        "publishStart": pub, "seasonNumber": season, "episodeNumber": episode,
    }}, "included": [
        {"type": "channel", "attributes": {"name": "Tele5"}},
        {"type": "image", "attributes": {
            "src": "https://eu1-prod-images.disco-api.com/tele5/thumb.jpg",
            "width": 1280, "height": 720}},
        {"type": "show", "attributes": {"name": show}},
    ]}


TELE5_TOKEN = {"data": {"attributes": {"token": "disco-token-123"}}}
TELE5_STREAMING = {"data": {"attributes": {"streaming": [
    {"type": "hls", "url": "https://cdn.example.com/tele5/index.m3u8"},
    {"type": "mp4", "url": "https://cdn.example.com/tele5/video.mp4"},
]}}}

# ---- Phoenix / ZDF PTMD ----
PHOENIX_ARTICLE = {"absaetze": [{
    "titel": "Spitzbergen", "typ": "video", "basename": "221215_phx_spitzbergen",
}], "subtitel": "Phoenix subtitel"}
PHOENIX_ARTICLE_YT = {"absaetze": [{
    "titel": "YT title", "typ": "video-youtube", "id": "dQw4w9WgXcQ",
}], "subtitel": "sub"}
PHOENIX_DETAILS = {
    "title": "Spitzbergen",
    "leadParagraph": "Film von Tilmann Bünz",
    "editorialDate": "2019-04-18T10:00:00Z",
    "contentType": "episode",
    "tvService": "Phoenix",
    "tracking": {"nielsen": {"content": {
        "assetid": "221215_phx_spitzbergen", "length": 728,
        "program": "Dokumentationen"}}},
    "teaserImageRef": {"layouts": {
        "768x432": "https://www.phoenix.de/sixcms/media.php/21/Bergspitzen1.png",
        "original": "https://www.phoenix.de/sixcms/media.php/21/Bergspitzen1-orig.png"}},
}
PHOENIX_PTMD = {
    "basename": "221215_phx_spitzbergen",
    "attributes": {"duration": {"value": 728000}},
    "captions": [{"uri": "https://cdn.example.com/phx/subs.vtt", "language": "deu"}],
    "priorityList": [{"formitaeten": [{
        "type": "http",
        "qualities": [{
            "mimeCodec": "avc1.640028,mp4a.40.2",
            "highestVerticalResolution": 720,
            "audio": {"tracks": [
                {"uri": "https://cdn.example.com/phx/video720.mp4",
                 "filesize": 123456, "language": "deu", "class": "main"},
                {"uri": "https://cdn.example.com/phx/video360.mp4",
                 "filesize": 65432, "language": "deu", "class": "main"},
            ]},
        }],
    }]}],
}

# ---- TheWeatherChannel / ThePlatform SMIL ----
TWC_API = {"dal": {"getCMSAssetsUrlConfig": {"cfg1": {"data": [{
    "id": "81acef2d-ee8c-4545-ba83-bff3cc80db97",
    "title": "Invest 95L In Atlantic Has A Medium Chance Of Development",
    "description": "TWC desc",
    "duration": "34",
    "providername": "TWC - Digital",
    "providerid": "b5a999e0-9e04-11e1-9ee2-001d092f5a10",
    "publishdate": "2023-07-21T10:00:00Z",
    "cc_url": "https://cdn.example.com/twc/cc.vtt",
    "seometa": {"title": "SEO title", "description": "SEO desc"},
    "variants": {
        "thumb": "https://cdn.example.com/twc/thumb.jpg",
        "tp": "https://link.theplatform.com/s/g1Tz3B/media/guid/123/81acef2d-ee8c-4545-ba83-bff3cc80db97",
        "hls": "https://cdn.example.com/twc/index.m3u8",
        "mp4": "https://cdn.example.com/twc/video.mp4",
    },
}]}}}}
TWC_SMIL = """<smil xmlns="http://www.w3.org/2005/SMIL21/Language">
<head><meta name="title" content="TWC SMIL"/></head>
<body><switch>
<video src="https://cdn.example.com/twc/smil-index.m3u8" system-bitrate="800000" width="640" height="360"/>
<video src="https://cdn.example.com/twc/smil-video.mp4" system-bitrate="2500000" width="1280" height="720"/>
</switch></body></smil>"""

# ---- Cisco Webex ----
WEBEX_STREAM = {
    "recordUUID": "88e7a42f7b19f5b423c54754aecc2ce9",
    "recordName": "Webex recording title",
    "description": "Webex desc",
    "ownerDisplayName": "Owner Name",
    "ownerUserName": "owneruser",
    "createTime": "2023-01-15T10:00:00Z",
    "duration": 3600000,
    "fallbackPlaySrc": "https://cdn.example.com/webex/video.mp4",
    "preventDownload": False,
    "downloadRecordingInfo": {"downloadInfo": {
        "mp4URL": "https://cdn.example.com/webex/dl.mp4",
        "audioURL": "https://cdn.example.com/webex/audio.mp3",
    }},
}
WEBEX_RCID_PAGE = """<html><body>
<a href="https://demosubdomain.webex.com/recordingservice/sites/demositeurl/recording/88e7a42f7b19f5b423c54754aecc2ce9/playback">rec</a>
</body></html>"""

# ---- RadioRadicale ----
RR_PAGE = """<html><head>
<meta property="og:title" content="RadioRadicale title">
<meta property="og:description" content="RadioRadicale desc">
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "LD title", "uploadDate": "2016-04-07T10:00:00Z", "thumbnailUrl": "https://www.radioradicale.it/photo400/0/0/9/0/1/00901768.jpg"}</script>
</head><body>
<script>jQuery.extend(Drupal.settings, {"RRscheda": {"luogo": "Napoli", "playlist": [{"title": "RR video", "sources": [{"src": "https://cdn.example.com/rr/index.m3u8"}], "subtitles": [{"srclang": "it", "src": "https://cdn.example.com/rr/subs.vtt", "label": "Italiano"}]}]}});</script>
</body></html>"""
RR_PAGE_MULTI = """<html><head>
<meta property="og:title" content="Parlamento riunito">
<meta property="og:description" content="RR multi desc">
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "LD title 2", "uploadDate": "2024-10-30T10:00:00Z"}</script>
</head><body>
<script>jQuery.extend(Drupal.settings, {"RRscheda": {"luogo": "CAMERA", "playlist": [{"title": "Part 1", "sources": [{"src": "https://cdn.example.com/rr/p1.m3u8"}]}, {"title": "Part 2", "sources": [{"src": "https://cdn.example.com/rr/p2.m3u8"}]}]}});</script>
</body></html>"""

# ---- Flickr ----
FLICKR_BEACON = {"site_key": "flickr-site-key-1"}
FLICKR_INFO = {"stat": "ok", "photo": {
    "id": "5645318632",
    "secret": "abc123secret",
    "media": "video",
    "title": {"_content": "Dark Hollow Waterfalls"},
    "description": {"_content": "Waterfalls desc"},
    "dateuploaded": "1303528740",
    "video": {"duration": "19"},
    "owner": {"nsid": "10922353@N03", "realname": "Forest Wander",
             "path_alias": "forestwander-nature-pictures"},
    "comments": {"_content": "12"},
    "views": "12345",
    "tags": {"tag": [{"_content": "waterfall"}, {"_content": "virginia"}]},
    "license": "5",
}}
FLICKR_STREAMS = {"stat": "ok", "streams": {"stream": [
    {"type": "720p", "_content": "https://cdn.example.com/flickr/720.mp4"},
    {"type": "360p", "_content": "https://cdn.example.com/flickr/360.mp4"},
    {"type": "orig", "_content": "https://cdn.example.com/flickr/orig.mp4"},
]}}

# ---- NBC / USANetwork / ThePlatform ----
NBC_GRAPHQL = {"data": {"bonanzaPage": {"metadata": {
    "description": "NBC desc",
    "episodeNumber": 86,
    "keywords": "tonight,fallon",
    "locked": False,
    "mpxAccountId": "NnzsPC",
    "mpxGuid": "4185302",
    "rating": "TV-14",
    "resourceId": "nbcentertainment",
    "seasonNumber": 2,
    "secondaryTitle": "Jimmy Fallon Surprises Fans at Ben & Jerry's",
    "seriesShortTitle": "Tonight",
}}}}
NBC_TP_META = {
    "title": "Jimmy Fallon Surprises Fans at Ben & Jerry's",
    "description": "TP desc",
    "defaultThumbnailUrl": "https://cdn.example.com/nbc/thumb.jpg",
    "duration": 236504,
    "pubDate": 1424246400000,
    "billingCode": "NBCU-COM",
    "author": "NBC Author",
    "categories": [{"label": "category", "name": "Series/The Tonight Show Starring Jimmy Fallon"}],
    "keywords": "tonight; fallon",
    "ratings": [{"rating": "TV-14"}],
    "$seasonNumber": 2,
    "$episodeNumber": 86,
    "$show": "Tonight",
    "captions": [{"src": "https://cdn.example.com/nbc/caps.vtt", "lang": "en",
                 "type": "text/vtt"}],
}
NBC_SMIL = """<smil xmlns="http://www.w3.org/2005/SMIL21/Language">
<head><meta name="title" content="NBC SMIL"/></head>
<body><switch>
<video src="https://cdn.example.com/nbc/master.m3u8" system-bitrate="2500000" width="1280" height="720"/>
</switch></body></smil>"""

# ---- HBO / Cinemax ----
HBO_PAGE = """<html><head><title>HBO page</title></head><body>
<div data-state="{&quot;video&quot;: {&quot;locationUrl&quot;: &quot;/warrior/video/s1-ep-1-recap-20126903.xml&quot;}}"></div>
</body></html>"""
HBO_XML = """<?xml version="1.0" encoding="UTF-8"?>
<video>
<id>20126903</id>
<title>S1 Ep 1: Recap</title>
<program>Warrior</program>
<duration><tv14>PT45M</tv14></duration>
<captionUrl>https://cdn.example.com/hbo/caps.ttml</captionUrl>
<titleCardSizes><size width="640"><path>https://cdn.example.com/hbo/thumb640.jpg</path></size></titleCardSizes>
<videos><sources>
<size width="pro7"><path>https://cdn.example.com/hbo/pro7.mp4</path></size>
<tarball>https://cdn.example.com/hbo/video.tar</tarball>
<hls>https://cdn.example.com/hbo/video.tar</hls>
<dash>https://cdn.example.com/hbo/video.tar</dash>
</sources></videos>
</video>"""

# ---- Floatplane / SaucePlus ----
FP_POST = {
    "id": "2Yf3UedF7C",
    "title": "8K Yule Log Fireplace",
    "text": "FP desc",
    "likes": 100, "dislikes": 5, "comments": 42,
    "releaseDate": "2019-12-06T10:00:00Z",
    "thumbnail": {"path": "https://pbs.floatplane.com/thumb.jpg"},
    "creator": {"title": "LinusTechTips", "id": "59f94c0bdd241b70349eb72b",
                "urlname": "linustechtips"},
    "channel": {"title": "Linus Tech Tips", "id": "63fe42c309e691e4e36de93d",
                "urlname": "linustechtips"},
    "metadata": {"hasVideo": True, "hasAudio": False},
    "videoAttachments": [{"id": "yuleLogLTT", "type": "video"}],
    "audioAttachments": [],
}
FP_STREAM = {"groups": [{
    "origins": [{"url": "https://cdn.example.com/fp/"}],
    "variants": [
        {"url": "chunk.m3u8", "name": "720p", "label": "720p",
         "meta": {"video": {"width": 1280, "height": 720, "codec": "avc1",
                            "bitrate": {"average": 2500000}, "fps": 30},
                  "audio": {"codec": "mp4a", "bitrate": {"average": 128000},
                            "channelCount": 2}}},
        {"url": "chunk-360.m3u8", "name": "360p", "label": "360p",
         "meta": {"video": {"width": 640, "height": 360, "codec": "avc1",
                            "bitrate": {"average": 800000}, "fps": 30},
                  "audio": {"codec": "mp4a", "bitrate": {"average": 96000},
                            "channelCount": 2}}},
    ],
}]}
FP_MEDIA = {
    "title": "8K Yule Log Fireplace with Crackling Fire Sounds - 10 Hours",
    "duration": 36035,
    "thumbnail": {"path": "https://pbs.floatplane.com/video_thumbnails/yuleLogLTT/thumb.jpg"},
    "textTracks": [{"src": "https://cdn.example.com/fp/subs.vtt",
                    "language": "en", "generated": False}],
}
FP_CREATOR = [{
    "id": "59f94c0bdd241b70349eb72b",
    "title": "LinusTechTips",
    "about": "LTT about",
    "channels": [{"id": "63fe42c309e691e4e36de93d", "urlname": "linustechtips",
                  "title": "Linus Tech Tips", "about": "Channel about"}],
}]
FP_CREATOR_PAGE = [
    {"id": "2Yf3UedF7C", "title": "Post one", "releaseDate": "2019-12-06T10:00:00Z"},
    {"id": "3tK2tInhoN", "title": "Post two", "releaseDate": "2019-12-07T10:00:00Z"},
]
SAUCE_POST = dict(FP_POST)
SAUCE_POST.update({
    "id": "YbBwIa2A5g",
    "title": "Scare the Coyote - Episode 3",
    "text": "",
    "creator": {"title": "Scare The Coyote", "id": "683e0a3269688656a5a49a44",
                "urlname": "ScareTheCoyote"},
    "channel": {"title": "Scare The Coyote", "id": "683e0a326968866ceba49a45",
                "urlname": "ScareTheCoyote"},
    "videoAttachments": [{"id": "eit4Ugu5TL", "type": "video"}],
})

# ---- RENTV ----
RENTV_PAGE = """<html><body><script>config = {"title": "RENTV title", "description": "RENTV desc", "image": "https://cdn.example.com/rentv/thumb.jpg", "duration": 1200, "date": 1472230800, "src": [{"src": "https://cdn.example.com/rentv/index.m3u8"}, {"src": "https://cdn.example.com/rentv/video.mp4"}]};</script></body></html>"""
RENTV_ARTICLE_PAGE = """<html><body>
<script>jQuery.extend(Drupal.settings, {"ren_jwplayer": {"p1": {"mediaid": 118577}, "p2": {"mediaid": "118578"}}});</script>
</body></html>"""

# ---- Screencast ----
SCREENCAST_PAGE = """<html><head>
<meta property="og:title" content="Color Measurement with Ocean Optics Spectrometers">
<meta property="og:description" content="Screencast desc">
<meta property="og:image" content="https://cdn.example.com/sc/thumb.jpg">
<meta property="og:video" content="https://cdn.example.com/sc/video.m4v">
</head><body>
<embed name="Video" src="https://cdn.example.com/sc/video.m4v">
</body></html>"""

# ---- HearThisAt ----
HEARTHIS_JSON = {
    "id": 150939,
    "user": {"username": "Moofi"},
    "title": "Dr. Kreep",
    "genre": "Experimental",
    "description": "HearThis desc",
    "artwork_url": "https://cdn.example.com/ht/thumb.jpg",
    "playback_count": "1234",
    "duration": "70",
    "release_timestamp": 1421564134,
    "stream_url": "https://cdn.example.com/ht/stream.mp3",
    "download_url": "https://cdn.example.com/ht/dl.wav",
    "download_filename": "dr-kreep.wav",
}

# ---- InfoQ ----
INFOQ_PAGE = """<html><head><title>A Few of My Favorite [Python] Things</title>
<meta name="description" content="Mike Pirnat presents some tips.">
</head><body>
<script>var jsclassref = 'aHR0cDovL2V4YW1wbGUuY29tL3ZpZGVvLm1wNA==';</script>
<script>InfoQConstants.scp = 'policy-abc'; InfoQConstants.scs = 'sig-xyz'; InfoQConstants.sck = 'key-123';</script>
<script>P.s = 'https://cdn.example.com/infoq/video.mp4';</script>
<form id="mp3Form"><input type="hidden" name="filename" value="talk.mp3"></form>
</body></html>"""

# ---- Nintendo ----
NINTENDO_GRAPHQL = {"data": {"direct": {
    "id": "direct-1",
    "name": "Nintendo Direct 9.4.2019",
    "startDate": "2019-09-04T15:00:00Z",
    "description": {"text": "Nintendo desc"},
    "contentRating": {"order": 17},
    "contentDescriptors": [{"label": "Mild Fantasy Violence"},
                           {"label": "In-Game Purchases"}],
    "thumbnail": "thumb/direct.jpg",
    "video": {"publicId": "2oPmiviVePUA1IqAZzjuVh"},
    "liveStream": None,
}}}
NINTENDO_GRAPHQL_YT = {"data": {"direct": {
    "id": "direct-2",
    "name": "YT Direct",
    "startDate": "2023-08-31T10:00:00Z",
    "description": {"text": "YT desc"},
    "contentRating": {"order": 6},
    "contentDescriptors": [],
    "thumbnail": "thumb/yt.jpg",
    "video": None,
    "liveStream": "dQw4w9WgXcQ",
}}}

# ---- Podchaser ----
PODCHASER_PODCAST = {
    "id": 36924,
    "title": "The Adam Friedland Show Podcast",
    "slug": "the-adam-friedland-show-podcast",
    "description": "Podchaser desc",
    "summary": {"categories": [{"text": "Comedy"}, {"text": "News"}]},
    "tags": [{"text": "comedy"}, {"text": "dark humor"}],
}
PODCHASER_EPISODE = {
    "id": 104365585,
    "title": "Ep. 285 \u2013 freeze me off",
    "slug": "ep-285-freeze-me-off",
    "description": "cam ahn",
    "audio_url": "https://cdn.example.com/pc/ep.mp3",
    "image_url": "https://cdn.example.com/pc/thumb.jpg",
    "length": 3708,
    "air_date": "2021-11-10T10:00:00Z",
    "rating": 4.0,
}
PODCHASER_LIST = {"entities": [PODCHASER_EPISODE, dict(PODCHASER_EPISODE, id=104365586, title="Ep. 286")]}

# ---- NPR ----
NPR_JSON = {"list": {"story": [{
    "title": {"$text": "New Music From Beach House"},
    "audio": [{
        "id": "446929930",
        "title": {"$text": "Your Mercy is Boundless (Bazum en Qo gtutyunqd)"},
        "duration": {"$text": "402"},
        "altImageUrl": {"$text": "https://cdn.example.com/npr/thumb.jpg"},
        "format": {
            "mp3": {"$text": "https://cdn.example.com/npr/audio.mp3"},
            "m3u8": {"$text": "https://cdn.example.com/npr/index.m3u8"},
        },
    }],
    "multimedia": [],
}]}}
NPR_PAGE = """<html><head>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "LD", "subjectOf": {"embedUrl": "https://cdn.example.com/npr/ld.m3u8"}}</script>
</head><body>npr</body></html>"""

# ---- Sapo ----
SAPO_RSS = """<?xml version="1.0" encoding="UTF-8"?>
<rss xmlns:mrss="http://videos.sapo.pt/mrss/" xmlns:media="http://search.yahoo.com/mrss/" version="2.0">
<channel><item>
<title>Benfica - Marcas na Hitória</title>
<pubDate>Fri, 29 Feb 2008 10:00:00 GMT</pubDate>
<mrss:synopse>Sapo desc</mrss:synopse>
<media:content url="https://cdn.example.com/sapo/thumb.jpg"/>
<mrss:time>264</mrss:time>
<mrss:author>tiago_1988</mrss:author>
<mrss:views>1000</mrss:views>
<mrss:comment_count>5</mrss:comment_count>
<mrss:tags>benfica cabral desporto</mrss:tags>
<mrss:m18>false</mrss:m18>
<mrss:videoFile>https://cdn.example.com/sapo/video/mov/1</mrss:videoFile>
<mrss:videoSize>640x360</mrss:videoSize>
<mrss:HD>false</mrss:HD>
</item></channel></rss>"""

PAGES = {
    'https://demosubdomain.webex.com/demositeurl/ldr.php?RCID=e58e803bc0f766bb5f6376d2e86adb5b': WEBEX_RCID_PAGE,
    'https://www.radioradicale.it/scheda/471591': RR_PAGE,
    'https://www.radioradicale.it/scheda/742783/parlamento-riunito-in-seduta-comune-11a-della-xix-legislatura': RR_PAGE_MULTI,
    'http://ren.tv/player/118577': RENTV_PAGE,
    'http://ren.tv/novosti/2016-10-26/video-mikroavtobus-popavshiy-v-dtp-s-gruzovikami-v-podmoskove-prevratilsya-v': RENTV_ARTICLE_PAGE,
    'http://www.screencast.com/t/3ZEjQXlT': SCREENCAST_PAGE,
    'https://demosubdomain.webex.com/recordingservice/sites/demositeurl/recording/88e7a42f7b19f5b423c54754aecc2ce9/playback': '',
    'https://demosubdomain.webex.com/recordingservice/sites/demositeurl/recording/88e7a42f7b19f5b423c54754aecc2ce9': '',
    'http://www.infoq.com/presentations/A-Few-of-My-Favorite-Python-Things': INFOQ_PAGE,
    'https://www.npr.org/sections/allsongs/2015/10/21/449974205/new-music-from-beach-house-chairlift-cmj-discoveries-and-more': NPR_PAGE,
}

HBO_XML_GOT = """<?xml version="1.0" encoding="UTF-8"?>
<video>
<id>22113301</id>
<title>Trailer</title>
<program>Game of Thrones</program>
<duration><tv14>PT2M</tv14></duration>
<titleCardSizes><size width="640"><path>https://cdn.example.com/hbo/got640.jpg</path></size></titleCardSizes>
<videos><sources>
<size width="pro7"><path>https://cdn.example.com/hbo/got-pro7.mp4</path></size>
</sources></videos>
</video>"""
HBO_PAGE_GOT = """<html><head><title>HBO page</title></head><body>
<div data-state="{&quot;video&quot;: {&quot;locationUrl&quot;: &quot;/video/got/trailer.xml&quot;}}"></div>
</body></html>"""
PAGES['https://www.hbo.com/video/game-of-thrones/seasons/season-8/videos/trailer'] = HBO_PAGE_GOT


class FakeResponse:
    def __init__(self, text, url):
        self._io = io.BytesIO(text.encode('utf-8') if isinstance(text, str) else text)
        self.headers = {}
        self.url = url
        self.status = 200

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
    # Tele5 / disco
    if url.startswith('https://public.aurora.enhanced.live/site/shows/star-trek-enterprise/'):
        return FakeResponse(_j(TELE5_CMS_TREK), url)
    if url.startswith('https://public.aurora.enhanced.live/site/page/star-trek-enterprise/'):
        return FakeResponse(_j(TELE5_CMS_TREK), url)
    if url.startswith('https://public.aurora.enhanced.live/site/page/30-miles-from-nowhere-im-wald-hoert-dich-niemand-schreien/'):
        return FakeResponse(_j(TELE5_CMS_FILM), url)
    if url.startswith('https://eu1-prod.disco-api.com/token'):
        return FakeResponse(_j(TELE5_TOKEN), url)
    if url.startswith('https://eu1-prod.disco-api.com/content/videos/'):
        vid = url.split('/content/videos/')[1].split('?')[0].split('/')[0]
        meta = {
            '4140114': ('Vox Sola', 'Tele5 desc A', 2542760, '2026-02-07T10:00:00Z', 1, 22, 'Star Trek - Enterprise'),
            '4140115': ('Vox Sola 2', 'Tele5 desc B', 2400000, '2026-02-07T11:00:00Z', 1, 23, 'Star Trek - Enterprise'),
            '4102641': ('30 Miles from Nowhere - Im Wald hört dich niemand schreien',
                        'Tele5 desc C', 4849960, '2026-02-06T10:00:00Z', None, None,
                        '30 Miles from Nowhere - Im Wald hört dich niemand schreien'),
        }[vid]
        return FakeResponse(_j(disco_video(vid, *meta)), url)
    if url.startswith('https://eu1-prod.disco-api.com/playback/v3/videoPlaybackInfo'):
        return FakeResponse(_j(TELE5_STREAMING), url)
    # Phoenix
    if url.startswith('https://www.phoenix.de/response/id/893349'):
        return FakeResponse(_j(PHOENIX_ARTICLE), url)
    if url.startswith('https://www.phoenix.de/response/id/893350'):
        return FakeResponse(_j(PHOENIX_ARTICLE_YT), url)
    if url.startswith('https://www.phoenix.de/php/mediaplayer/data/beitrags_details.php'):
        return FakeResponse(_j(PHOENIX_DETAILS), url)
    if url.startswith('https://tmd.phoenix.de/tmd/2/android_native_6/vod/ptmd/phoenix/'):
        return FakeResponse(_j(PHOENIX_PTMD), url)
    # TheWeatherChannel
    if url.startswith('https://weather.com/api/v1/p/redux-dal'):
        return FakeResponse(_j(TWC_API), url)
    if url.startswith('https://link.theplatform.com/s/g1Tz3B/'):
        return FakeResponse(TWC_SMIL, url)
    # Cisco Webex
    if '/webappng/api/v1/recordings/' in url and '/stream' in url:
        return FakeResponse(_j(WEBEX_STREAM), url)
    # Flickr
    if url.startswith('https://www.flickr.com/hermes_error_beacon.gne'):
        return FakeResponse(_j(FLICKR_BEACON), url)
    if url.startswith('https://api.flickr.com/services/rest?'):
        if 'method=flickr.video.getStreamInfo' in url:
            return FakeResponse(_j(FLICKR_STREAMS), url)
        return FakeResponse(_j(FLICKR_INFO), url)
    # NBC / USANetwork
    if url.startswith('https://friendship.nbc.co/v2/graphql'):
        return FakeResponse(_j(NBC_GRAPHQL), url)
    if url.startswith('https://link.theplatform.com/s/NnzsPC/'):
        if 'format=SMIL' in url:
            return FakeResponse(NBC_SMIL, url)
        return FakeResponse(_j(NBC_TP_META), url)
    # HBO / Cinemax
    if url.startswith('https://www.cinemax.com/warrior/video/s1-ep-1-recap-20126903.xml'):
        return FakeResponse(HBO_XML, url)
    if url.startswith('https://www.hbo.com/video/got/trailer.xml'):
        return FakeResponse(HBO_XML_GOT, url)
    # Floatplane / SaucePlus
    for base, post, stream, media, creator, page in [
        ('https://www.floatplane.com', FP_POST, FP_STREAM, FP_MEDIA, FP_CREATOR, FP_CREATOR_PAGE),
        ('https://www.sauceplus.com', SAUCE_POST, FP_STREAM, FP_MEDIA, FP_CREATOR, FP_CREATOR_PAGE),
    ]:
        if url.startswith(base + '/api/v3/content/post'):
            return FakeResponse(_j(post), url)
        if url.startswith(base + '/api/v3/delivery/info'):
            return FakeResponse(_j(stream), url)
        if url.startswith(base + '/api/v3/content/video'):
            return FakeResponse(_j(media), url)
        if url.startswith(base + '/api/v3/creator/named'):
            return FakeResponse(_j(creator), url)
        if url.startswith(base + '/api/v3/content/creator'):
            if 'fetchAfter=20' in url:
                return FakeResponse(_j([]), url)
            return FakeResponse(_j(page), url)
    # RENTV handled via PAGES; article via PAGES
    # HearThisAt
    if url.startswith('https://api-v2.hearthis.at/'):
        return FakeResponse(_j(HEARTHIS_JSON), url)
    # Nintendo
    if url.startswith('https://graph.nintendo.com/'):
        if '09-04-2019' in url:
            return FakeResponse(_j(NINTENDO_GRAPHQL), url)
        return FakeResponse(_j(NINTENDO_GRAPHQL_YT), url)
    # Podchaser
    if url.startswith('https://api.podchaser.com/podcasts/36924/episodes/104365585/player_ids'):
        return FakeResponse(_j(PODCHASER_EPISODE), url)
    if url.startswith('https://api.podchaser.com/podcasts/'):
        import copy
        pod = copy.deepcopy(PODCHASER_PODCAST)
        pod['id'] = int(url.split('/podcasts/')[1].split('/')[0].split('?')[0])
        return FakeResponse(_j(pod), url)
    if url.startswith('https://api.podchaser.com/list/episode'):
        if '"start": 100' in body or '"start":100' in body:
            return FakeResponse(_j({"entities": []}), url)
        return FakeResponse(_j(PODCHASER_LIST), url)
    # NPR
    if url.startswith('http://api.npr.org/query'):
        return FakeResponse(_j(NPR_JSON), url)
    # Sapo
    if url.startswith('http://rd3.videos.sapo.pt/UBz95kOtiWYUMTA5Ghfi/rss2'):
        return FakeResponse(SAPO_RSS, url)
    # InfoQ validity probe
    if url.startswith('http://ress.infoq.com/downloads/mp3downloads/'):
        return FakeResponse('', url)
    if url.startswith('https://cdn.example.com/'):
        if url.endswith('.m3u8'):
            return FakeResponse(M3U8_MASTER, url)
        if url.endswith('.mpd'):
            return FakeResponse(MPD, url)
        if url.endswith('.mp4') or url.endswith('.mp3') or url.endswith('.wav'):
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
    if isinstance(obj, (types.GeneratorType, map)):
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
    from yt_dlp.extractor.tele5 import Tele5IE
    from yt_dlp.extractor.phoenix import PhoenixIE
    from yt_dlp.extractor.theweatherchannel import TheWeatherChannelIE
    from yt_dlp.extractor.ciscowebex import CiscoWebexIE
    from yt_dlp.extractor.radioradicale import RadioRadicaleIE
    from yt_dlp.extractor.flickr import FlickrIE
    from yt_dlp.extractor.nbc import NBCIE
    from yt_dlp.extractor.usanetwork import USANetworkIE
    from yt_dlp.extractor.hbo import HBOIE
    from yt_dlp.extractor.cinemax import CinemaxIE
    from yt_dlp.extractor.floatplane import FloatplaneIE, FloatplaneChannelIE
    from yt_dlp.extractor.sauceplus import SaucePlusIE, SaucePlusChannelIE
    from yt_dlp.extractor.rentv import RENTVIE, RENTVArticleIE
    from yt_dlp.extractor.screencast import ScreencastIE
    from yt_dlp.extractor.hearthisat import HearThisAtIE
    from yt_dlp.extractor.infoq import InfoQIE
    from yt_dlp.extractor.nintendo import NintendoIE
    from yt_dlp.extractor.podchaser import PodchaserIE
    from yt_dlp.extractor.npr import NprIE
    from yt_dlp.extractor.sapo import SapoIE
    return {
        'tele5': (Tele5IE, 'https://tele5.de/mediathek/star-trek-enterprise/vox-sola'),
        'tele5_single': (Tele5IE, 'https://tele5.de/mediathek/30-miles-from-nowhere-im-wald-hoert-dich-niemand-schreien'),
        'phoenix': (PhoenixIE, 'https://www.phoenix.de/sendungen/dokumentationen/spitzbergen-a-893349.html'),
        'phoenix_youtube': (PhoenixIE, 'https://www.phoenix.de/sendungen/dokumentationen/yt-a-893350.html'),
        'twc': (TheWeatherChannelIE, 'https://weather.com/storms/hurricane/video/invest-95l-in-atlantic-has-a-medium-chance-of-development'),
        'webex': (CiscoWebexIE, 'https://demosubdomain.webex.com/recordingservice/sites/demositeurl/recording/88e7a42f7b19f5b423c54754aecc2ce9/playback'),
        'webex_rcid': (CiscoWebexIE, 'https://demosubdomain.webex.com/demositeurl/ldr.php?RCID=e58e803bc0f766bb5f6376d2e86adb5b'),
        'radioradicale': (RadioRadicaleIE, 'https://www.radioradicale.it/scheda/471591'),
        'radioradicale_multi': (RadioRadicaleIE, 'https://www.radioradicale.it/scheda/742783/parlamento-riunito-in-seduta-comune-11a-della-xix-legislatura'),
        'flickr': (FlickrIE, 'http://www.flickr.com/photos/forestwander-nature-pictures/5645318632/in/photostream/'),
        'nbc': (NBCIE, 'http://www.nbc.com/the-tonight-show/video/jimmy-fallon-surprises-fans-at-ben-jerrys/2848237'),
        'usanetwork': (USANetworkIE, 'https://www.usanetwork.com/peacock-trailers/video/intelligence-trailer/4185302'),
        'hbo': (HBOIE, 'https://www.hbo.com/video/game-of-thrones/seasons/season-8/videos/trailer'),
        'cinemax': (CinemaxIE, 'https://www.cinemax.com/warrior/video/s1-ep-1-recap-20126903'),
        'floatplane': (FloatplaneIE, 'https://www.floatplane.com/post/2Yf3UedF7C'),
        'floatplane_channel': (FloatplaneChannelIE, 'https://www.floatplane.com/channel/linustechtips/home/linustechtips'),
        'sauceplus': (SaucePlusIE, 'https://www.sauceplus.com/post/YbBwIa2A5g'),
        'sauceplus_channel': (SaucePlusChannelIE, 'https://www.sauceplus.com/channel/ScareTheCoyote/home'),
        'rentv': (RENTVIE, 'http://ren.tv/video/epizod/118577'),
        'rentv_article': (RENTVArticleIE, 'http://ren.tv/novosti/2016-10-26/video-mikroavtobus-popavshiy-v-dtp-s-gruzovikami-v-podmoskove-prevratilsya-v'),
        'screencast': (ScreencastIE, 'http://www.screencast.com/t/3ZEjQXlT'),
        'hearthisat': (HearThisAtIE, 'https://hearthis.at/moofi/dr-kreep'),
        'infoq': (InfoQIE, 'http://www.infoq.com/presentations/A-Few-of-My-Favorite-Python-Things'),
        'nintendo': (NintendoIE, 'https://www.nintendo.com/nintendo-direct/09-04-2019/'),
        'nintendo_youtube': (NintendoIE, 'https://www.nintendo.com/en-ca/nintendo-direct/08-31-2023/'),
        'podchaser': (PodchaserIE, 'https://www.podchaser.com/podcasts/cum-town-36924/episodes/ep-285-freeze-me-off-104365585'),
        'podchaser_list': (PodchaserIE, 'https://www.podchaser.com/podcasts/the-bone-zone-28853'),
        'npr': (NprIE, 'https://www.npr.org/sections/allsongs/2015/10/21/449974205/new-music-from-beach-house-chairlift-cmj-discoveries-and-more'),
        'sapo': (SapoIE, 'http://videos.sapo.pt/UBz95kOtiWYUMTA5Ghfi'),
    }[cls]


def main():
    cases = sys.argv[1:] or None
    import inspect
    src = inspect.getsource(get_ie)
    keys = []
    for line in src.splitlines():
        if "': (" in line:
            keys.append(line.split("'")[1])
    # Floatplane/SaucePlus require a login cookie in Python; the C++ port
    # skips _real_initialize (no cookie store), so neutralize it here.
    from yt_dlp.extractor.floatplane import FloatplaneBaseIE, FloatplaneChannelBaseIE, FloatplaneIE
    from yt_dlp.extractor.sauceplus import SaucePlusIE
    FloatplaneBaseIE._real_initialize = lambda self: None
    FloatplaneIE._real_initialize = lambda self: None
    SaucePlusIE._real_initialize = lambda self: None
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
