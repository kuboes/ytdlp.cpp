"""Oracle for the C++ group19 port: run Python yt-dlp's real extractors
on the same fixtures the C++ tests embed, and dump JSON.

Usage: python3 cpp/scripts/oracle_group19.py [case ...]
"""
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

# ---- MTV / Bet ----
MTV_PAGE = {"children": [
    {"type": "MainContainer", "children": [
        {"type": "AviaWrapper", "children": [
            {"type": "FlexWrapper", "children": [
                {"type": "Player", "props": {"videoDetail": {
                    "mgid": "mgid:arc:video:bet.com:3022d121-d191-43fd-b5fb-b2c26f335497",
                    "title": "New Normal",
                    "description": "Bet clip description",
                    "channel": {"name": "BET"},
                    "parentEntity": {"title": "Tyler Perry's Sistas"},
                    "seasonNumber": 0, "episodeAiringOrder": 0,
                    "duration": {"milliseconds": 30080},
                    "originalPublishDate": "2025-08-15T00:00:00Z",
                    "originalAirDate": "2025-08-14T00:00:00Z",
                    "videoServiceUrl": "https://api.example.com/mtv/service/3022d121",
                    "images": [{"url": "https://images.example.com/bet-thumb.jpg"}],
                    "authRequired": False}}},
            ]},
        ]},
    ]},
]}
MTV_SERVICE = {"stitchedstream": {
    "manifesttype": "hls",
    "source": "https://cdn.example.com/mtv/index.m3u8"}}
MTV_SERVICE_DASH = {"stitchedstream": {
    "manifesttype": "dash",
    "source": "https://cdn.example.com/mtv/manifest.mpd"}}

# ---- Box ----
BOX_PAGE = """<html><head><title>Box</title></head><body>
<script>Box.postStreamData = {"/app-api/enduserapp/shared-item": {"itemType": "file", "itemID": 510727257538}};</script>
<script>Box.config = {"requestToken": "reqtok123"};</script>
</body></html>"""
BOX_PAGE_FILEID = """<html><head><title>Box</title></head><body>
<script>Box.config = {"requestToken": "reqtok456"};</script>
</body></html>"""
BOX_FILE = {"name": "Garber   St. Louis will be 28th MLS team  +scarving.mp4",
            "description": "Box file desc",
            "created_at": "2019-08-20T10:00:00Z",
            "created_by": {"name": "", "id": "235196876"},
            "representations": {"entries": [
                {"representation": "dash", "content": {
                    "url_template": "https://dl.boxcloud.com/api/2.0/internal_files/510727257538/content/{+asset_path}"}},
                {"representation": "mp4", "content": {
                    "url_template": "https://dl.boxcloud.com/file.mp4"}}]}}

# ---- BrainPOP ----
BP_MOVIE = {"data": {
    "access": {"allow": True, "reason": ""},
    "topic": {"topic_id": "1f3259fa457292b4", "name": "Martin Luther King, Jr.",
              "synopsis": "BrainPOP movie synopsis"},
    "feature": {
        "language": "en",
        "data": {"high_v2": "health/conflictresolution/martinlutherkingjr/high",
                 "low_v2": "health/conflictresolution/martinlutherkingjr/low",
                 "token": "tok123",
                 "subtitles_en": "/subs/en.vtt"},
        "localization": {}}}}
BP_TOPIC = {"data": {"topic": {"topic_id": "1f3259fa457292b4",
                               "name": "Martin Luther King, Jr.",
                               "synopsis": "BrainPOP topic synopsis"}}}
BP_JR_PAGE = """<html><body><script>
var content = {"category": {"unit": {"topic": {"EntryID": "347", "name": "Emotions",
"title": "Feelings", "synopsis": "Jr synopsis",
"movies": {"high": "health/feelingsandsel/emotions/high", "low": "health/feelingsandsel/emotions/low"}}}}};
</script><script>var player = {ec_token: 'jrtok99'};</script></body></html>"""

# ---- ABC ----
ABC_AUDIO_PAGE = """<html><head>
<meta property="og:title" content="NAB lifts interest rates, following Westpac and CBA - ABC listen">
<meta property="og:description" content="ABC audio description">
<meta property="og:image" content="https://live-production.example.com/thumb.jpg">
</head><body>
<a href="https://abcmedia.example.com/audio.mp3" data-duration="123" title="Download audio directly">dl</a>
</body></html>"""
ABC_SOURCES_PAGE = """<html><head>
<meta property="og:title" content="WWI Centenary - Behind The News">
<meta property="og:description" content="ABC video description">
<meta property="og:image" content="https://live-production.example.com/thumb2.jpg">
</head><body>
<script>inlineVideoData.push({"url": "https://abcmedia.example.com/v_720.mp4", "height": 720, "width": 1280, "bitrate": 2500, "filesize": 123456, "contentType": "video/mp4", "label": "720"});</script>
</body></html>"""
ABC_YT_PAGE = """<html><head>
<meta property="og:title" content="Fortnite Banned">
<meta property="og:description" content="ABC yt desc">
</head><body>
<a href="http://www.youtube.com/watch?v=tDL8Ld4dK_8"><span><strong>External Link:</strong></span></a>
</body></html>"""
ABC_IVIEW = {"title": "Series 1 Ep 1 Wood For The Trees",
             "seriesTitle": "Utopia",
             "description": "Utopia episode desc",
             "thumbnail": "https://cdn.iview.abc.net.au/thumbs/i/co/CO1211V001S00_5ad8353f4df09_1280.jpg",
             "eventDuration": 1800, "pubDate": "2023-07-26 10:00:00",
             "episodeHouseNumber": "CO1211V001S00",
             "seriesHouseNumber": "CO1211V",
             "channel": "abc1",
             "playlist": [{"type": "program", "streams": {
                 "hls": {"1080": "https://cdn.example.com/iview/1080.m3u8",
                         "720": "https://cdn.example.com/iview/720.m3u8",
                         "sd": "https://cdn.example.com/iview/sd.m3u8"},
             }, "captions": {"src-vtt": "https://cdn.example.com/iview/cap.vtt"}}]}
ABC_SHOWSERIES_PAGE = """<html><head><title>Upper Middle Bogan</title></head><body>
<script>window.__INITIAL_STATE__ = '{"route": {"pageData": {"_embedded": {"highlightVideo": {"shareUrl": "https://iview.abc.net.au/show/upper-middle-bogan/series/1/video/CO1108V001S00"}, "selectedSeries": {"id": "124870-1", "title": "Series 1", "description": "Umb series desc", "showTitle": "Upper Middle Bogan", "thumbnail": {"images": [{"name": "seriesThumbnail", "url": "https://cdn.example.com/umb.jpg"}]}, "_embedded": {"videoEpisodes": {"items": [{"shareUrl": "https://iview.abc.net.au/show/upper-middle-bogan/series/1/video/CO1108V001S00"}, {"shareUrl": "https://iview.abc.net.au/show/upper-middle-bogan/series/1/video/CO1108V002S00"}]}}}}}}}';</script>
</body></html>"""

# ---- ADN ----
ADN_CONFIG = {"player": {
    "image": "https://cdn.example.com/adn.jpg",
    "options": {
        "user": {"hasAccess": True, "refreshToken": "refreshtok",
                 "refreshTokenUrl": "https://gw.api.animationdigitalnetwork.fr/player/refresh/token"},
        "video": {"url": "https://gw.api.animationdigitalnetwork.fr/player/video/9841/link",
                  "startDate": "2019-01-01T00:00:00Z"}}}}
ADN_TOKEN = {"token": "adntoken123"}
ADN_LINKS = {"links": {
    "streaming": {
        "vf": {"1080p": "https://lb.example.com/adn/vf1080",
               "720p": "https://lb.example.com/adn/vf720"},
        "vostfr": {"720p": "https://lb.example.com/adn/vost720"}},
    },
    "metadata": {"title": "Fruits Basket - Episode 1",
                 "subtitle": "A ce soir !", "summary": "ADN summary", "rating": 4.5},
    "video": {"image": "https://cdn.example.com/adn-video.jpg", "duration": 1436}}
ADN_VIDEO = {"video": {
    "summary": "ADN video summary", "name": "Episode 1", "shortNumber": 1,
    "season": 1, "releaseDate": "2019-04-05", "rating": 4.5, "commentsCount": 12,
    "show": {"title": "Fruits Basket"}}}


# ---- Clyp ----
CLYP_META = {"Title": "research", "Description": "#Research", "Duration": 51.278,
             "DateCreated": "2015-06-28T16:26:21.000Z",
             "OggUrl": "https://clyp.it/ogg/iynkjk4b.ogg",
             "Mp3Url": "https://clyp.it/mp3/iynkjk4b.mp3",
             "SecureOggUrl": "https://clyp.it/secure-ogg/iynkjk4b.ogg"}
CLYP_PAGE = """<html><body><script>var wavStreamUrl = "https://clyp.it/wav/iynkjk4b.wav";</script></body></html>"""

# ---- BuzzFeed ----
BUZZFEED_PAGE = """<html><head>
<meta property="og:title" content="This Angry Ram Destroys A Punching Bag Like A Boss">
<meta property="og:description" content="Rambro!">
</head><body>
<div class="video-embed" data-x="1" rel:bf_bucket_data='{"video": {"url": "https://www.youtube.com/watch?v=aVCR29aE_OQ"}}'></div>
<iframe src="https://www.facebook.com/plugins/video.php?href=https%3A%2F%2Fwww.facebook.com%2Fvideo.php%3Fv%3D971793786185728"></iframe>
</body></html>"""

# ---- BYUtv ----
BYUTV_API = {"hls": {"videoUrl": "https://cdn.example.com/byutv/index.m3u8",
                     "title": "Season 5 Episode 5", "description": "BYUtv desc",
                     "imageThumbnail": "https://cdn.example.com/byutv.jpg",
                     "length": "24:46.486"},
             "mp4": {"videoUrl": "https://cdn.example.com/byutv/video.mp4",
                     "title": "Season 5 Episode 5", "description": "BYUtv desc",
                     "imageThumbnail": "https://cdn.example.com/byutv.jpg",
                     "length": "24:46.486"}}

# ---- CanalAlpha ----
CANALALPHA_PAGE = """<html><body><script>
window.__SERVER_STATE__ = {"1": {"data": {"data": {"title": "Jeudi 28 octobre 2021",
"longDesc": "<p>CanalAlpha desc</p>", "poster": "https://static.canalalpha.ch/poster/journal/journal_20211028.jpg",
"webPublishAt": "2021-10-28T10:00:00Z",
"video": {"duration": 1125, "manifests": {"hls": "https://cdn.example.com/ca/index.m3u8"},
"mp4": [{"$url": "https://cdn.example.com/ca/video.mp4", "res": {"width": 1280, "height": 720}}]}}}}};
</script></body></html>"""

# ---- CanalPlus ----
CANALPLUS_JSON = [{"ID": "1397061", "MEDIA": {
    "VIDEOS": {"HD": "https://cdn.example.com/cp/hd.mp4",
               "HLS": "https://cdn.example.com/cp/index.m3u8",
               "HDS": "https://cdn.example.com/cp/manifest.f4m"},
    "images": {"thumb": "https://cdn.example.com/cp/thumb.jpg"}},
    "INFOS": {"TITRAGE": {"TITRE": "Euro 2016 : Je prefere te prevenir", "SOUS_TITRE": "Lolywood - Episode 34"},
              "PUBLICATION": {"DATE": "2016-06-02"}, "DESCRIPTION": "CanalPlus desc",
              "DURATION": 300, "NB_VUES": 100, "NB_LIKES": 5, "NB_COMMENTS": 2}}]

# ---- CloudyCDN ----
CLOUDY_JSON = {"name": "D23-6000-105_cetstud", "duration": 1442,
               "upload_date": "2023-11-21T10:00:00Z",
               "source": {"poster": "https://store.bstrm.net/tmsp00060/assets/media/660858/placeholder1700589200.jpg",
                          "sources": [{"src": "https://cdn.example.com/cloudy/index.m3u8"}]}}

# ---- CrowdBunker ----
CB_DETAILS = {"video": {
    "title": "117) Pass vax et solutions", "description": "CB desc",
    "viewCount": 1000, "duration": 5386,
    "publishedAt": "2021-12-18T10:00:00Z",
    "captions": [{"languageCode": "fr", "file": {"url": "https://cdn.example.com/cb/fr.vtt"}}],
    "dashManifest": {"url": "https://cdn.example.com/cb/manifest.mpd"},
    "hlsManifest": {"url": "https://cdn.example.com/cb/index.m3u8"},
    "thumbnails": [{"url": "https://scw.divulg.org/cb-medias4/images/0z4Kms8pi8I/maxres.jpg",
                    "height": 720, "width": 1280}]},
    "channel": {"name": "Jeremie Mercier", "id": "UCeN_qQV829NYf0pvPJhW5dQ"},
    "likesCount": 42}
CB_CHANNEL_P1 = {"items": [{"uid": "vid1"}, {"uid": "vid2"}], "last": "tok1"}
CB_CHANNEL_P2 = {"items": [{"uid": "vid3"}], "last": None}

# ---- ChilloutZone ----
import base64 as _b64
COZ_INFO = {"mediaUrl": "https://cdn.example.com/coz/video.mp4",
            "title": "Enemene Meck - Alle Katzen weg",
            "description": "<p>Ist das der Umkehrschluss?</p>",
            "videoLength": 24, "videoWidth": 640, "videoHeight": 360}
COZ_PAGE = ('<html><body><script>var cozVidData = "' +
            _b64.b64encode(json.dumps(COZ_INFO).encode()).decode() + '";</script></body></html>')
COZ_YT_INFO = {"mediaUrl": "", "nativePlatform": "youtube",
               "nativeVideoId": "1YVQaAgHyRU", "sourcePriority": "native",
               "title": "YT title", "description": "YT desc",
               "videoLength": 100, "videoWidth": 1280, "videoHeight": 720}
COZ_YT_PAGE = ('<html><body><script>var cozVidData = "' +
               _b64.b64encode(json.dumps(COZ_YT_INFO).encode()).decode() + '";</script></body></html>')

# ---- Bundestag ----
BT_SHARE = {"status": {"code": 1, "message": "ok"},
            "audio1": "https://cdn.example.com/bt/7605304_aac_stereo_128kb_de_1.mp3",
            "download1": "https://cdn.example.com/bt/7605304_h264_1280x720_1500kb_de_1.mp4"}
BT_OVERLAY = """<html><body><h3>145. Sitzung vom 15.12.2023, TOP 24 Barrierefreiheit</h3>
<p>Befragung der Bundesregierung</p></body></html>"""

# ---- CCC ----
CCC_PAGE = """<html><body><div data-id="1839">event</div></body></html>"""
CCC_EVENT = {"title": "Introduction to Processor Design",
             "description": "CCC desc", "thumb_url": "https://static.media.ccc.de/thumb.jpg",
             "date": "2013-12-28T18:30:00+01:00", "length": 3710, "view_count": 500,
             "tags": ["tag1"], "persons": ["byterazor"],
             "recordings": [
                 {"recording_url": "https://cdn.example.com/ccc/video.mp4",
                  "language": "en", "folder": "h264-hd", "width": 1280, "height": 720,
                  "size": 3710},
                 {"recording_url": "https://cdn.example.com/ccc/audio.mp3",
                  "language": "en", "folder": "mp3", "size": 100}]}
CCC_CONF = {"title": "30C3", "events": [
    {"frontend_link": "https://media.ccc.de/v/30C3_-_5443_-_en_-_saal_g_-_201312281830_-_introduction_to_processor_design_-_byterazor"},
    {"frontend_link": "https://media.ccc.de/v/32c3-7368-shopshifting"}]}

# ---- CPAC ----
CPAC_CONTENT = {"page": {"details": {
    "videoUrl": "https://cdn.example.com/cpac/index.m3u8",
    "title_en_t": "News Conference to Celebrate National Kindness Week",
    "description_en_t": "CPAC desc", "liveDateTime": "2022-02-15T10:00:00Z",
    "category_en_t": "Politics", "image_en_s": "/img/cpac.jpg", "type": "video"}}}
CPAC_PROG = {"page": {"program": {"title_en_t": "Headline Politics",
                                  "description_en_t": "CPAC program desc"},
                     "itemList": {"totalPages": 2, "item": [
                         {"url_en_s": "/episode?id=aaaaaaaa-1111-2222-3333-444444444444"},
                         {"url_en_s": "/episode?id=bbbbbbbb-1111-2222-3333-444444444444"}]}}}
CPAC_PROG_P2 = {"page": {"program": {"title_en_t": "Headline Politics",
                                     "description_en_t": "CPAC program desc"},
                        "itemList": {"totalPages": 2, "item": [
                            {"url_en_s": "/episode?id=cccccccc-1111-2222-3333-444444444444"}]}}}

# ---- BrilliantPala ----
BPALA_PAGE = """<html><body><script>var user = {"username": "testuser"};</script></body></html>"""
BPALA_CONTENT = {"title": "Physical World, Units and Measurements  - 1",
                 "cover_image": "https://d1j3vi2u94ebt0.cloudfront.net/cover.png",
                 "video": {"streams": [
                     {"id": 23577, "url": "https://cdn.example.com/bpala/index.m3u8"},
                     {"id": 23578, "url": ""}]}}

# ---- CaracolTV ----
CARACOL_HOME = """<html><body><script src="https://play.caracoltv.com/coreConfig.js?v=1"></script></body></html>"""
CARACOL_CONFIG = """<html><body><script>var mediation = {"live": {"key": "testkey", "secret": "testsecret"}};</script></body></html>"""
CARACOL_FEED = {"items": [{"id": "series1", "name": "La teoria del promedio",
                           "description": "Caracol desc", "stream_url": "https://cdn.example.com/caracol/index.m3u8",
                           "extra_thumbs": [{"thumb_url": "https://cdn.example.com/caracol.jpg", "height": 720, "width": 1280}],
                           "item_order": 1, "entry_type": 1}]}
CARACOL_FEED_SEASONS = {"items": [{"id": "series2", "name": "Ella",
                                   "description": "Ella desc",
                                   "seasons": [{"id": "s1", "order": 1}]}]}
CARACOL_SEASON_FEED = {"items": [{"id": "ep1", "name": "Ella Ep 1",
                                  "description": "Ep desc",
                                  "stream_url": "https://cdn.example.com/caracol/ep1.m3u8",
                                  "extra_thumbs": [], "item_order": 1, "entry_type": 1}]}

# ---- Coub ----
COUB_JSON = {"title": "The Matrix Moonwalk", "picture": "https://cdn.example.com/coub.jpg",
             "duration": 4.6, "published_at": "2015-04-08T10:00:00Z",
             "channel": {"title": "Artyom Loskutnikov", "permalink": "artyom.loskutnikov"},
             "views_count": 1000, "likes_count": 50, "recoubs_count": 10,
             "age_restricted": False,
             "file_versions": {
                 "html5": {"video": {"high": {"url": "https://cdn.example.com/coub/high.mp4", "size": 1000},
                                     "med": {"url": "https://cdn.example.com/coub/med.mp4", "size": 500}},
                           "audio": {"high": {"url": "https://cdn.example.com/coub/high.mp3", "size": 100}}},
                 "iphone": {"url": "https://cdn.example.com/coub/iphone.mp4"},
                 "mobile": {"audio_url": "https://cdn.example.com/coub/mobile.mp3"}}}

# ---- CCMA ----
CCMA_JSON = {"media": {"url": [
    {"file": "https://cdn.example.com/ccma/manifest.mpd", "label": "720p"},
    {"file": "https://cdn.example.com/ccma/video.mp4", "label": "576p"}]},
    "informacio": {"titol": "L'espot de La Marato 2016", "titol_complet": "Full title",
                   "descripcio": "<p>CCMA desc</p>",
                   "durada": {"milisegons": 79000},
                   "tematica": {"text": "Divulgacio"},
                   "data_emissio": {"utc": "2016-11-08T10:00:00Z"},
                   "codi_etic": {"id": "X_TP"}, "capitol": 5, "programa": "Dedicada"},
    "subtitols": [{"url": "https://cdn.example.com/ccma/ca.vtt", "iso": "ca"}],
    "imatges": {"url": "https://img.3cat.cat/thumb.jpg", "amplada": 1280, "alcada": 720}}

# ---- CTVNews ----
CTV_PLAYLIST_PAGE = """<html><body><script>
clip.id = 901995;
clip.id = 901996;
</script></body></html>"""

# ---- BibelTV ----
BIBEL_NEXTJS = {"props": {"pageProps": {
    "videoPageData": {"videos": [{"crn": "344436", "id": "344436",
                                  "title": "Alte Wege", "description": "BibelTV desc",
                                  "duration": 150000, "schedulingStart": "2023-03-03T10:00:00Z",
                                  "seasonNumber": 1, "episodeNumber": 1,
                                  "viewCount": 100, "likeCount": 5,
                                  "images": [{"url": "https://bibeltv.imgix.net/thumb.jpg"}]}]},
    "seriePageData": {"title": "Ein Wunder fuer jeden Tag",
                      "description": "<p>Series desc</p>",
                      "videos": [{"crn": "111", "slug": "vid-one", "title": "Vid One",
                                  "description": "d1", "duration": 60000,
                                  "schedulingStart": "2023-01-01T10:00:00Z",
                                  "images": []},
                                 {"crn": "222", "slug": "vid-two", "title": "Vid Two",
                                  "description": "d2", "duration": 60000,
                                  "schedulingStart": "2023-01-02T10:00:00Z",
                                  "images": []}]}}}}
BIBEL_PAGE = ('<html><head><script id="__NEXT_DATA__" type="application/json">' +
              json.dumps(BIBEL_NEXTJS) + '</script></head><body></body></html>')
BIBEL_VIDEO_API = {"video": {"videoUrls": [
    {"src": "https://cdn.example.com/bibel/index.m3u8"},
    {"src": "https://cdn.example.com/bibel/video.mp4"}]}}
BIBEL_LIVE_PAGE = r'''<html><body><script>var data = {\"video\": {\"src\": [\"https://cdn.example.com/bibel/live.m3u8\"], \"title\": \"Bibel TV live\", \"poster\": \"https://streampreview.bibeltv.de/bibeltv.webp\"}};</script></body></html>'''

# ---- CuriosityStream ----
CS_MEDIA = {"title": "How Did You Develop The Internet?",
            "description": "CS desc", "image_large": "https://img.curiositystream.com/big.jpg",
            "duration": 158, "tags": ["tag1"], "producer": "Curiosity Stream",
            "primary_category": "Technology", "type": "Interview",
            "rating_percentage": 90, "collection_id": 2,
            "encodings": [{"master_playlist_url": "https://cdn.example.com/cs/index.m3u8",
                           "url": "https://cdn.example.com/cs/video.mp4",
                           "width": 1280, "height": 720, "video_bitrate": 2500,
                           "audio_bitrate": 128, "size_in_bytes": 100000,
                           "video_codec": "h264", "audio_codec": "aac",
                           "container_type": "mp4"}],
            "closed_captions": [{"file": "https://cdn.example.com/cs/en.vtt", "code": "en"}]}
CS_COLLECTION = {"title": "Staff Picks", "description": "CS collection desc",
                 "media": [{"id": 2, "is_collection": False},
                           {"id": 3, "is_collection": True}]}

# ---- CSpan ----
CSPAN_PAGE = """<html><head>
<meta property="og:title" content="CSPAN - International Health Care Models">
<meta property="og:description" content="CSpan desc">
</head><body>
<h1 class="video-page-title">CSPAN - International Health Care Models</h1>
<script>
jwsetup = {"title": "JW title", "file": "https://cdn.example.com/cspan/index.m3u8", "image": "https://cdn.example.com/cspan.jpg", "description": "JW desc"};
jwsetup.seclength = 3600;
</script>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "LD title", "description": "LD desc"}</script>
</body></html>"""
CSPAN_CONGRESS_PAGE = """<html><head>
<meta property="og:title" content="Congressional Chronicle - Members of Congress, Hearings and More">
<meta property="og:description" content="Congress desc">
</head><body>
<script>
jwsetup = {"title": "Congress title", "file": "https://cdn.example.com/cspan/congress.m3u8"};
</script>
</body></html>"""

# ---- CDA ----
CDA_PAGE = """<html><head>
<meta property="og:title" content="Oto dlaczego przed zakretem nalezy zwolnic.">
<meta property="og:description" content="CDA desc">
<meta property="og:image" content="https://cdn.example.com/cda.jpg">
</head><body>
<span itemprop="author"><span itemprop="name">crash404</span></span>
<span itemprop="ratingValue">4.5</span>
<script>player_data='{"video": {"file": "https://cdn.example.com/cda/video.mp4", "quality": "720p", "qualities": {"720p": "720p", "480p": "480p"}, "duration": "0:39", "ts": "ts1", "hash2": "h2"}}';</script>
</body></html>"""
CDA_FOLDER_PAGE = """<html><head>
<meta property="og:title" content="SERIA DRUGA">
</head><body>
<a href="/video/5749950c">v1</a>
<a href="/video/57413289">v2</a>
</body></html>"""
CDA_FOLDER_P1 = """<html><body>
<a href="/video/5749950c">v1</a>
<a href="/video/57413289">v2</a>
</body></html>"""

# ---- Onet / ClipRs ----
ONET_PAGE = """<html><head>
<meta property="og:title" content="PREMIJERA Frajle predstavljaju novi spot">
<meta property="og:description" content="Onet desc">
</head><body>
<div id="mvp:1488842.1399140381">x</div>
</body></html>"""
ONET_API = {"result": {"0": {
    "formats": {"video": {"hls": [{"url": "https://cdn.example.com/onet/index.m3u8"}],
                          "mp4": [{"url": "https://cdn.example.com/onet/video.mp4",
                                   "vertical_resolution": 720, "horizontal_resolution": 1280,
                                   "video_bitrate": 2500, "audio_bitrate": 128}]}},
    "meta": {"title": "PREMIJERA Frajle", "description": "Onet meta desc",
             "length": 229, "addDate": "2016-04-05 10:00:00"}}}}

PAGES = {
    'https://www.bet.com/video-clips/w9mk7v?json=true': None,  # handled by JSON branch
    'https://www.brainpop.com/health/conflictresolution/martinlutherkingjr/movie?ref=null': None,
    'https://jr.brainpop.com/health/feelingsandsel/emotions/': BP_JR_PAGE,
    'https://www.abc.net.au/news/2015-10-23/nab-lifts-interest-rates-following-westpac-and-cba/6880080': ABC_AUDIO_PAGE,
    'https://www.abc.net.au/btn/classroom/wwi-centenary/10527914': ABC_SOURCES_PAGE,
    'https://www.abc.net.au/btn/newsbreak/btn-newsbreak-20200814/12560476': ABC_YT_PAGE,
    'https://iview.abc.net.au/show/upper-middle-bogan': ABC_SHOWSERIES_PAGE,
    'https://clyp.it/iynkjk4b': CLYP_PAGE,
    'http://www.buzzfeed.com/abagg/this-angry-ram-destroys-a-punching-bag-like-a-boss?utm_term=4ldqpia': BUZZFEED_PAGE,
    'https://www.canalalpha.ch/play/le-journal/episode/24520/jeudi-28-octobre-2021': CANALALPHA_PAGE,
    'https://www.chilloutzone.net/video/enemene-meck-alle-katzen-weg.html': COZ_PAGE,
    'https://www.chilloutzone.net/video/eine-sekunde-bevor.html': COZ_YT_PAGE,
    'https://www.bundestag.de/mediathekoverlay?videoid=7605304&view=main': BT_OVERLAY,
    'https://media.ccc.de/v/30C3_-_5443_-_en_-_saal_g_-_201312281830_-_introduction_to_processor_design_-_byterazor': CCC_PAGE,
    'https://media.ccc.de/c/30c3': CCC_PAGE,
    'https://elearn.brilliantpala.org/courses/98/contents/36683/': BPALA_PAGE,
    'https://play.caracoltv.com/': CARACOL_HOME,
    'https://www.ctvnews.ca/1.2966224?ot=example.AjaxPageLayout.ot&maxItemsPerPage=1000000': CTV_PLAYLIST_PAGE,
    'https://www.bibeltv.de/mediathek/videos/344436-alte-wege': BIBEL_PAGE,
    'https://www.bibeltv.de/mediathek/serien/333485-ein-wunder-fuer-jeden-tag': BIBEL_PAGE,
    'https://www.bibeltv.de/livestreams/bibeltv/': BIBEL_LIVE_PAGE,
    'http://www.c-span.org/video/?c4486943/cspan-international-health-care-models': CSPAN_PAGE,
    'https://www.c-span.org/congress/?chamber=house&date=2017-12-13&t=1513208380': CSPAN_CONGRESS_PAGE,
    'https://www.cda.pl/video/5749950c/vfilm': CDA_PAGE,
    'https://www.cda.pl/domino264/folder/31188385': CDA_FOLDER_PAGE,
    'https://www.cda.pl/domino264/folder/31188385/vfilm/1': CDA_FOLDER_P1,
    'https://www.cda.pl/domino264/folder/31188385/vfilm/2': '',
    'http://www.clip.rs/premijera-frajle-predstavljaju-novi-spot-za-pesmu-moli-me-moli/3732': ONET_PAGE,
    'http://onet.tv/k/openerfestival/open-er-festival-2016-najdziwniejsze-wymagania-gwiazd/qbpyqc': ONET_PAGE,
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
    if url.startswith('https://www.bet.com/video-clips/w9mk7v'):
        return FakeResponse(_j(MTV_PAGE), url)
    if url.startswith('https://www.mtv.com/video-clips/syolsj'):
        return FakeResponse(_j(MTV_PAGE), url)
    if url.startswith('https://api.example.com/mtv/service/'):
        return FakeResponse(_j(MTV_SERVICE), url)
    if url.startswith('https://cdn.example.com/mtv/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://mlssoccer.app.box.com/s/0evd2o3e08l60lr4ygukepvnkord1o1x/file/510727257538'):
        return FakeResponse(BOX_PAGE_FILEID, url)
    if url.startswith('https://utexas.app.box.com/s/2x6vanv85fdl8j2eqlcxmv0gp1wvps6e'):
        return FakeResponse(BOX_PAGE, url)
    if url.startswith('https://app.box.com/app-api/enduserapp/elements/tokens'):
        return FakeResponse(_j({"510727257538": {"read": "boxtoken1"},
                                "787379022466": {"read": "boxtoken2"}}), url)
    if url.startswith('https://ent.box.com/app-api/enduserapp/elements/tokens'):
        return FakeResponse(_j({"510727257538": {"read": "boxtoken1"}}), url)
    if url.startswith('https://api.box.com/2.0/files/510727257538'):
        return FakeResponse(_j(BOX_FILE), url)
    if url.startswith('https://api.box.com/2.0/files/787379022466'):
        return FakeResponse(_j(dict(BOX_FILE, name="Webinar recording: Take the Leap!.mp4",
                                    created_at="2021-03-15T10:00:00Z",
                                    created_by={"name": "Patricia Mosele", "id": "239068974"})), url)
    if url.startswith('https://dl.boxcloud.com/api/2.0/internal_files/510727257538/content/manifest.mpd'):
        return FakeResponse(MPD, url)
    if url.startswith('https://dl.boxcloud.com/api/2.0/internal_files/787379022466/content/manifest.mpd'):
        return FakeResponse(MPD, url)
    if url.startswith('https://api.brainpop.com/api/content/published/bp/en/health/conflictresolution/martinlutherkingjr/movie'):
        return FakeResponse(_j(BP_MOVIE), url)
    if url.startswith('https://api.brainpop.com/api/content/published/bp/en/health/conflictresolution/martinlutherkingjr?'):
        return FakeResponse(_j(BP_TOPIC), url)
    if url.startswith('https://hls.brainpop.com/health/conflictresolution/martinlutherkingjr/high.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://hls.brainpop.com/health/conflictresolution/martinlutherkingjr/low.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://hls-jr.brainpop.com/health/feelingsandsel/emotions/high.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://hls-jr.brainpop.com/health/feelingsandsel/emotions/low.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://iview.abc.net.au/api/programs/CO1211V001S00'):
        return FakeResponse(_j(ABC_IVIEW), url)
    if url.startswith('http://iview.abc.net.au/auth/hls/sign'):
        return FakeResponse('hdnea-token-xyz', url)
    if url.startswith('https://cdn.example.com/iview/1080.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://gw.api.animationdigitalnetwork.fr/player/video/9841/configuration'):
        return FakeResponse(_j(ADN_CONFIG), url)
    if url.startswith('https://gw.api.animationdigitalnetwork.fr/player/refresh/token'):
        return FakeResponse(_j(ADN_TOKEN), url)
    if url.startswith('https://gw.api.animationdigitalnetwork.fr/player/video/9841/link'):
        return FakeResponse(_j(ADN_LINKS), url)
    if url.startswith('https://lb.example.com/adn/'):
        return FakeResponse(_j({"location": "https://cdn.example.com/adn/index.m3u8"}), url)
    if url.startswith('https://cdn.example.com/adn/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://gw.api.animationdigitalnetwork.fr/video/9841'):
        return FakeResponse(_j(ADN_VIDEO), url)
    if url.startswith('https://animationdigitalnetwork.com/video/911-tokyo-mew-mew-new'):
        return FakeResponse('', url)
    if url.startswith('https://gw.api.animationdigitalnetwork.fr/show/911/'):
        return FakeResponse(_j({"show": {"id": 911, "title": "Tokyo Mew Mew New"}}), url)
    if url.startswith('https://gw.api.animationdigitalnetwork.fr/video/show/911'):
        return FakeResponse(_j({"videos": [{"id": 101}, {"id": 102}]}), url)
    if url.startswith('https://api.clyp.it/iynkjk4b'):
        return FakeResponse(_j(CLYP_META), url)
    if url.startswith('https://api.byutv.org/api3/catalog/getvideosforcontent'):
        return FakeResponse(_j(BYUTV_API), url)
    if url.startswith('https://cdn.example.com/byutv/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('http://service.canal-plus.com/video/rest/getVideosLiees/cplus/1397061'):
        return FakeResponse(_j(CANALPLUS_JSON), url)
    if url.startswith('https://cdn.example.com/cp/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://player.cloudycdn.services/player/ltv/media/46k_d23-6000-105/'):
        return FakeResponse(_j(CLOUDY_JSON), url)
    if url.startswith('https://cdn.example.com/cloudy/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://api.divulg.org/post/0z4Kms8pi8I/details'):
        return FakeResponse(_j(CB_DETAILS), url)
    if url.startswith('https://cdn.example.com/cb/manifest.mpd'):
        return FakeResponse(MPD, url)
    if url.startswith('https://cdn.example.com/cb/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://api.divulg.org/organization/Milan_UHRIN/posts'):
        if 'after=tok1' in url:
            return FakeResponse(_j(CB_CHANNEL_P2), url)
        return FakeResponse(_j(CB_CHANNEL_P1), url)
    if url.startswith('https://cldf-wzw-od.r53.cdn.tv1.eu/13014bundestagod/_definst_/13014bundestag/ondemand/3777parlamentsfernsehen/archiv/app144277506/145293313/7605304/7605304_playlist.smil/playlist.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://webtv.bundestag.de/player/macros/_x_s-144277506/shareData.json?contentId=7605304'):
        return FakeResponse(_j(BT_SHARE), url)
    if url.startswith('https://media.ccc.de/public/events/1839'):
        return FakeResponse(_j(CCC_EVENT), url)
    if url.startswith('https://media.ccc.de/public/conferences/30c3'):
        return FakeResponse(_j(CCC_CONF), url)
    if url.startswith('https://www.cpac.ca/api/1/services/contentModel.json'):
        if '/episode/' in url:
            return FakeResponse(_j(CPAC_CONTENT), url)
        if 'page=2' in url:
            return FakeResponse(_j(CPAC_PROG_P2), url)
        return FakeResponse(_j(CPAC_PROG), url)
    if url.startswith('https://cdn.example.com/cpac/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://elearn.brilliantpala.org/api/v2.4/contents/36683/'):
        return FakeResponse(_j(BPALA_CONTENT), url)
    if url.startswith('https://cdn.example.com/bpala/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://play.caracoltv.com/coreConfig.js'):
        return FakeResponse(CARACOL_CONFIG, url)
    if url.startswith('https://eu-gateway.inmobly.com/applications/oauth'):
        return FakeResponse(_j({"token": "bearertok"}), url)
    if url.startswith('https://eu-gateway.inmobly.com/user/login'):
        return FakeResponse(_j({"user_token": "usertok123"}), url)
    if url.startswith('https://eu-gateway.inmobly.com/feed'):
        if 'include_ids=OTo4NGFm' in url:
            return FakeResponse(_j(CARACOL_FEED), url)
        if 'include_ids=OTo3OWM4' in url:
            return FakeResponse(_j(CARACOL_FEED_SEASONS), url)
        if 'season_id=s1' in url:
            return FakeResponse(_j(CARACOL_SEASON_FEED), url)
        return FakeResponse(_j({"items": []}), url)
    if url.startswith('https://cdn.example.com/caracol/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/caracol/ep1.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('http://coub.com/api/v2/coubs/5u5n1.json'):
        return FakeResponse(_j(COUB_JSON), url)
    if url.startswith('http://api-media.3cat.cat/pvideo/media.jsp'):
        return FakeResponse(_j(CCMA_JSON), url)
    if url.startswith('https://cdn.example.com/ccma/manifest.mpd'):
        return FakeResponse(MPD, url)
    if url.startswith('https://www.bibeltv.de/mediathek/api/video/344436'):
        return FakeResponse(_j(BIBEL_VIDEO_API), url)
    if url.startswith('https://cdn.example.com/bibel/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/bibel/live.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://api.curiositystream.com/v1/media/2'):
        return FakeResponse(_j({"data": CS_MEDIA}), url)
    if url.startswith('https://api.curiositystream.com/v2/collections/86'):
        return FakeResponse(_j({"data": CS_COLLECTION}), url)
    if url.startswith('https://api.curiositystream.com/v2/series/2'):
        return FakeResponse(_j({"data": CS_COLLECTION}), url)
    if url.startswith('https://cdn.example.com/cs/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/cspan/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/cspan/congress.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('http://qi.ckm.onetapi.pl/'):
        return FakeResponse(_j(ONET_API), url)
    if url.startswith('https://cdn.example.com/onet/index.m3u8'):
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
    return json.dumps(materialize(obj), indent=1, sort_keys=True, default=str, ensure_ascii=False)


def get_ie(cls):
    from yt_dlp.extractor.bet import BetIE
    from yt_dlp.extractor.mtv import MTVIE
    from yt_dlp.extractor.box import BoxIE
    from yt_dlp.extractor.brainpop import (BrainPOPIE, BrainPOPJrIE, BrainPOPELLIE,
                                           BrainPOPEspIE, BrainPOPFrIE, BrainPOPIlIE)
    from yt_dlp.extractor.abc import ABCIE, ABCIViewIE, ABCIViewShowSeriesIE
    from yt_dlp.extractor.adn import ADNIE, ADNSeasonIE
    from yt_dlp.extractor.clyp import ClypIE
    from yt_dlp.extractor.buzzfeed import BuzzFeedIE
    from yt_dlp.extractor.byutv import BYUtvIE
    from yt_dlp.extractor.canalalpha import CanalAlphaIE
    from yt_dlp.extractor.canalplus import CanalplusIE
    from yt_dlp.extractor.cloudycdn import CloudyCDNIE
    from yt_dlp.extractor.crowdbunker import CrowdBunkerIE, CrowdBunkerChannelIE
    from yt_dlp.extractor.chilloutzone import ChilloutzoneIE
    from yt_dlp.extractor.bundestag import BundestagIE
    from yt_dlp.extractor.ccc import CCCIE, CCCPlaylistIE
    from yt_dlp.extractor.cpac import CPACIE, CPACPlaylistIE
    from yt_dlp.extractor.brilliantpala import BrilliantpalaElearnIE
    from yt_dlp.extractor.caracoltv import CaracolTvPlayIE
    from yt_dlp.extractor.coub import CoubIE
    from yt_dlp.extractor.ccma import CCMAIE
    from yt_dlp.extractor.ctvnews import CTVNewsIE
    from yt_dlp.extractor.bibeltv import BibelTVVideoIE, BibelTVSeriesIE, BibelTVLiveIE
    from yt_dlp.extractor.curiositystream import (CuriosityStreamIE, CuriosityStreamCollectionsIE,
                                                  CuriosityStreamSeriesIE)
    from yt_dlp.extractor.cspan import CSpanIE, CSpanCongressIE
    from yt_dlp.extractor.cda import CDAIE, CDAFolderIE
    from yt_dlp.extractor.cliprs import ClipRsIE
    from yt_dlp.extractor.onet import OnetIE, OnetMVPIE
    return {
        'bet': (BetIE, 'https://www.bet.com/video-clips/w9mk7v'),
        'mtv': (MTVIE, 'https://www.mtv.com/video-clips/syolsj'),
        'box_fileid': (BoxIE, 'https://mlssoccer.app.box.com/s/0evd2o3e08l60lr4ygukepvnkord1o1x/file/510727257538'),
        'box_shared': (BoxIE, 'https://utexas.app.box.com/s/2x6vanv85fdl8j2eqlcxmv0gp1wvps6e'),
        'brainpop': (BrainPOPIE, 'https://www.brainpop.com/health/conflictresolution/martinlutherkingjr/movie?ref=null'),
        'brainpop_jr': (BrainPOPJrIE, 'https://jr.brainpop.com/health/feelingsandsel/emotions/'),
        'abc_audio': (ABCIE, 'https://www.abc.net.au/news/2015-10-23/nab-lifts-interest-rates-following-westpac-and-cba/6880080'),
        'abc_sources': (ABCIE, 'https://www.abc.net.au/btn/classroom/wwi-centenary/10527914'),
        'abc_youtube': (ABCIE, 'https://www.abc.net.au/btn/newsbreak/btn-newsbreak-20200814/12560476'),
        'abc_iview': (ABCIViewIE, 'https://iview.abc.net.au/show/utopia/series/1/video/CO1211V001S00'),
        'abc_showseries': (ABCIViewShowSeriesIE, 'https://iview.abc.net.au/show/upper-middle-bogan'),
        'adn': (ADNIE, 'https://animationdigitalnetwork.com/video/558-fruits-basket/9841-episode-1-a-ce-soir'),
        'adn_season': (ADNSeasonIE, 'https://animationdigitalnetwork.com/video/911-tokyo-mew-mew-new'),
        'clyp': (ClypIE, 'https://clyp.it/iynkjk4b'),
        'buzzfeed': (BuzzFeedIE, 'http://www.buzzfeed.com/abagg/this-angry-ram-destroys-a-punching-bag-like-a-boss?utm_term=4ldqpia'),
        'byutv': (BYUtvIE, 'http://www.byutv.org/watch/6587b9a3-89d2-42a6-a7f7-fd2f81840a7d/studio-c-season-5-episode-5'),
        'canalalpha': (CanalAlphaIE, 'https://www.canalalpha.ch/play/le-journal/episode/24520/jeudi-28-octobre-2021'),
        'canalplus': (CanalplusIE, 'https://www.mycanal.fr/d17-emissions/lolywood/p/1397061'),
        'cloudycdn': (CloudyCDNIE, 'https://embed.cloudycdn.services/ltv/media/46k_d23-6000-105?'),
        'crowdbunker': (CrowdBunkerIE, 'https://crowdbunker.com/v/0z4Kms8pi8I'),
        'crowdbunker_channel': (CrowdBunkerChannelIE, 'https://crowdbunker.com/@Milan_UHRIN'),
        'chilloutzone': (ChilloutzoneIE, 'https://www.chilloutzone.net/video/enemene-meck-alle-katzen-weg.html'),
        'chilloutzone_yt': (ChilloutzoneIE, 'https://www.chilloutzone.net/video/eine-sekunde-bevor.html'),
        'bundestag': (BundestagIE, 'https://dbtg.tv/cvid/7605304'),
        'ccc': (CCCIE, 'https://media.ccc.de/v/30C3_-_5443_-_en_-_saal_g_-_201312281830_-_introduction_to_processor_design_-_byterazor'),
        'ccc_playlist': (CCCPlaylistIE, 'https://media.ccc.de/c/30c3'),
        'cpac': (CPACIE, 'https://www.cpac.ca/episode?id=fc7edcae-4660-47e1-ba61-5b7f29a9db0f'),
        'cpac_playlist': (CPACPlaylistIE, 'https://www.cpac.ca/program?id=6'),
        'brilliantpala': (BrilliantpalaElearnIE, 'https://elearn.brilliantpala.org/courses/98/contents/36683/'),
        'caracoltv': (CaracolTvPlayIE, 'https://play.caracoltv.com/videoDetails/OTo4NGFmNjUwOWQ2ZmM0NTg2YWRiOWU0MGNhOWViOWJkYQ=='),
        'caracoltv_seasons': (CaracolTvPlayIE, 'https://play.caracoltv.com/videoDetails/OTo3OWM4ZTliYzQxMmM0MTMxYTk4Mjk2YjdjNGQ4NGRkOQ==/ella?season=0'),
        'coub': (CoubIE, 'http://coub.com/view/5u5n1'),
        'ccma': (CCMAIE, 'https://www.3cat.cat/3cat/lespot-de-la-marato-de-tv3/video/5630208/'),
        'ctvnews_clip': (CTVNewsIE, 'http://www.ctvnews.ca/video?clipId=901995'),
        'ctvnews_playlist': (CTVNewsIE, 'http://www.ctvnews.ca/video?playlistId=1.2966224'),
        'bibeltv_video': (BibelTVVideoIE, 'https://www.bibeltv.de/mediathek/videos/344436-alte-wege'),
        'bibeltv_series': (BibelTVSeriesIE, 'https://www.bibeltv.de/mediathek/serien/333485-ein-wunder-fuer-jeden-tag'),
        'bibeltv_live': (BibelTVLiveIE, 'https://www.bibeltv.de/livestreams/bibeltv/'),
        'curiositystream': (CuriosityStreamIE, 'http://app.curiositystream.com/video/2'),
        'curiositystream_collections': (CuriosityStreamCollectionsIE, 'https://curiositystream.com/collections/86'),
        'curiositystream_series': (CuriosityStreamSeriesIE, 'https://curiositystream.com/series/2'),
        'cspan': (CSpanIE, 'http://www.c-span.org/video/?c4486943/cspan-international-health-care-models'),
        'cspan_congress': (CSpanCongressIE, 'https://www.c-span.org/congress/?chamber=house&date=2017-12-13&t=1513208380'),
        'cda': (CDAIE, 'http://www.cda.pl/video/5749950c'),
        'cda_folder': (CDAFolderIE, 'https://www.cda.pl/domino264/folder/31188385'),
        'cliprs': (ClipRsIE, 'http://www.clip.rs/premijera-frajle-predstavljaju-novi-spot-za-pesmu-moli-me-moli/3732'),
        'onet': (OnetIE, 'http://onet.tv/k/openerfestival/open-er-festival-2016-najdziwniejsze-wymagania-gwiazd/qbpyqc'),
        'onetmvp': (OnetMVPIE, 'onetmvp:1488842.1399140381'),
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
