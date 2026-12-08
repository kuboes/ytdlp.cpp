"""Oracle for the C++ group25 port: run Python yt-dlp's real extractors
on the same fixtures the C++ tests embed, and dump JSON.

Usage: python3 cpp/scripts/oracle_group25.py [case ...]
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

ISM = """<?xml version="1.0" encoding="utf-8"?>
<SmoothStreamingMedia MajorVersion="2" MinorVersion="0" Duration="7700000000" TimeScale="10000000">
  <StreamIndex Type="video" Url="QualityLevels({bitrate})/Fragments(video={start time})" QualityLevels="2" Chunks="2">
    <QualityLevel Index="0" Bitrate="800000" FourCC="H264" MaxWidth="640" MaxHeight="360" CodecPrivateData="000000016764001eacd9405005bb01100000300010000030014601831a80101000468ee3c80"/>
    <QualityLevel Index="1" Bitrate="2500000" FourCC="H264" MaxWidth="1280" MaxHeight="720" CodecPrivateData="000000016764001fadd9405005bb01100000300010000030014601831a80101000468ee3c80"/>
    <c d="20000000"/><c d="20000000"/>
  </StreamIndex>
  <StreamIndex Type="audio" Url="QualityLevels({bitrate})/Fragments(audio={start time})" QualityLevels="1" Chunks="2">
    <QualityLevel Index="0" Bitrate="128000" FourCC="AACL" CodecPrivateData="1210"/>
    <c d="20000000"/><c d="20000000"/>
  </StreamIndex>
</SmoothStreamingMedia>"""


def _j(obj):
    return json.dumps(obj, ensure_ascii=False)


# ---- Nexx ----
def nexx_video(cdn, video_id='1701834'):
    general = {
        'ID': int(video_id), 'title': 'Mein Leben mit \'nem TikTok E-Boy',
        'subtitle': 'Mein Leben mit \'nem TikTok E-Boy',
        'description': 'Nexx desc', 'year': '2020', 'studio': 'funk',
        'runtime': '12:50', 'uploaded': '1595600027', 'hash': 'abc123hash',
    }
    streamdata = {'cdnType': cdn}
    if cdn == 'azure':
        streamdata.update({
            'azureLocator': 'loc123', 'azureAccount': 'nexxplayplus01',
            'azureFileDistribution': '1000:640x360,2000:1280x720',
        })
    elif cdn == 'free':
        streamdata.update({
            'originalDomain': 'cdn.example.com', 'applyFolderHierarchy': 1,
            'azureFileDistribution': '1000:640x360,2000:1280x720',
            'applyAzureStructure': 0, 'cdnProvider': 'ak',
            'cdnPathHLS': 'hls.example.com', 'cdnPathDASH': 'dash.example.com',
        })
    elif cdn == '3q':
        streamdata.update({
            'qAccount': 'qa1', 'qPrefix': 'qp', 'qLocator': 'ql',
            'qHash': 'qh1', 'qReferences': '720p:2000:ref720,360p:800:ref360',
            'azureFileDistribution': '1000:640x360,2000:1280x720',
        })
    elif cdn == 'free-ce':
        streamdata.update({
            'cdnType': 'free', 'originalDomain': 'cdn.example.com',
            'applyFolderHierarchy': 0,
            'azureFileDistribution': '1000:640x360,2000:1280x720',
            'applyAzureStructure': 1, 'cdnProvider': 'ce',
            'cdnPathHTTP': 'http.example.com', 'cdnPathDASH': 'dash.example.com',
            'cdnPathHLS': 'hls.example.com',
        })
    video = {
        'general': general,
        'streamdata': streamdata,
        'imagedata': {'thumb': 'https://cdn.example.com/nexx/thumb.jpg'},
        'protectiondata': {'key': 'protkey'} if cdn == '3q' else {},
        'captiondata': [{
            'language': 'de', 'language_long': 'Deutsch',
            'data': [{'fromms': 0, 'toms': 2000, 'caption': 'Hello'},
                     {'fromms': 2000, 'toms': 4000, 'caption': 'World'}],
        }, {
            'language': 'en', 'url': 'https://cdn.example.com/nexx/caps-en.vtt',
            'format': 'vtt',
        }],
        'episodedata': {'general': {'episode': 2, 'season': 2}},
        'connectedmedia': [{'title': 'Person One'}, {'title': 'Person Two'}],
    }
    return video


NEXX_ARC_AZURE = {'result': nexx_video('azure')}
NEXX_ARC_FREE = {'result': nexx_video('free')}
NEXX_ARC_3Q = {'result': nexx_video('3q')}
NEXX_ARC_EMPTY = {}
NEXX_SESSION = {'result': {
    'general': {'cid': 'cid123'},
    'device': {'domaintoken': '0123456789abcdefghijklmnopqrstuvwxyzABCD'},
}}
NEXX_BYID_FREE_CE = {'result': nexx_video('free-ce', '1269984')}
NEXX_EMBED_PAGE = """<html><head><title>Nexx embed</title></head><body>
<script src="//arc.nexx.cloud/741/sdk.js"></script>
<script>onPLAYReady(function(){ _play.init('player', '1701834'); });</script>
</body></html>"""

# ---- Vidyard (for Cellebrite) ----
VIDYARD_CHAPTER = {
    'facadeUuid': 'QV1U8a2yzcxigw7VFnqKyg', 'videoId': 29018255,
    'name': 'How to Lawfully Collect the Maximum Amount of Data From Android Devices',
    'description': 'Vidyard desc', 'milliseconds': 134315, 'seconds': 134,
    'thumbnailUrls': {
        'small': 'https://cdn.vidyard.com/thumbnails/29018255/small.jpg',
        'normal': 'https://cdn.vidyard.com/thumbnails/29018255/normal.jpg'},
    'tags': [{'name': 'tag1'}, {'name': 'tag2'}],
    'sources': {
        'hls': [{'profile': 'auto', 'url': 'https://cdn.example.com/vd/master.m3u8'}],
        'mp4': [{'profile': '720p', 'url': 'https://cdn.example.com/vd/720.mp4',
                 'mimeType': 'video/mp4'}]},
    'captions': [{'vttUrl': 'https://cdn.example.com/vd/caps-en.vtt',
                  'language': 'en', 'name': 'English'}],
}
VIDYARD_PLAYER = {'payload': {
    'chapters': [VIDYARD_CHAPTER], 'playerUuid': 'puuid-1',
    'name': 'Cellebrite player'}}
VIDYARD_META = {
    'name': 'Meta title', 'seconds': 134,
    'thumbnailUrl': 'https://cdn.example.com/vd/meta-thumb.jpg',
    'videoSections': [{'title': 'Intro', 'milliseconds': 0},
                      {'title': 'Main', 'milliseconds': 5000}]}
CELLEBRITE_PAGE = """<html><head>
<meta property="og:description" content="Cellebrite og desc">
<meta property="og:image" content="https://cellebrite.com/wp-content/uploads/2022/07/thumb.png">
</head><body>
<iframe src="//play.vidyard.com/QV1U8a2yzcxigw7VFnqKyg"></iframe>
</body></html>"""

# ---- RideHome ----
RIDEHOME_PAGE = """<html><body>
<div class="iframeContainer" data-src="https://rss.art19.com/episodes/540e5493-9fe6-4c14-a488-dc508d8794b2.mp3"></div>
<div class="iframeContainer" data-src="https://example.com/not-art19.mp3"></div>
</body></html>"""

# ---- OneNewsNZ ----
ONENEWS_PAGE = ('<html><head><title>1News</title></head><body>'
                '<script>Fusion.globalContent = '
                + _j({'headlines': {'basic': 'Cows painted green on Parliament lawn in climate protest'},
                      'content_elements': [
                          {'subtype': 'video', 'embed': {'config': {
                              'brightcoveAccount': '963482464001',
                              'brightcoveVideoId': '6312993358112'}}},
                          {'subtype': 'youtube', 'referent': {
                              'id': 'https://www.youtube.com/watch?v=s4wEB9neTfU'}},
                          {'subtype': 'text', 'content': 'plain text'}]})
                + ';</script></body></html>')

# ---- SampleFocus ----
SAMPLEFOCUS_PAGE = """<html><head>
<meta property="og:title" content="Lil Peep Sad Emo Guitar">
<meta property="og:image" content="https://cdn.example.com/sf/wave.png">
</head><body>
<h1>Lil Peep Sad Emo Guitar</h1>
<input type="hidden" id="sample_id" value="40316">
<input type="hidden" id="sample_mp3" value="https://cdn.example.com/sf/song.mp3">
<p class="comment-author"><a href="/users/alice">Alice</a></p><p class="comment-body">Great sample</p>
<p class="comment-author"><a href="/users/bob">Bob</a></p><p class="comment-body">Nice one</p>
<p>By <a href="/users/capsctrl">CapsCtrl</a></p>
<div typeof="BreadcrumbList"><span property="name">Samples</span><span property="name">Guitar</span><span property="name">Electric guitar</span></div>
<a href="/license">Standard License</a>
<span class="sample-40316-favorites-count">123</span>
<span class="comments-count">45</span>
</body></html>"""

# ---- RadioKapital ----
RK_EPISODE = {
    'title': '#5: It\u2019s okay to\u00a0be\u00a0immaterial',
    'content': '<p>Episode desc</p>', 'published': '20.05.2021',
    'mixcloud_url': 'https://www.mixcloud.com/radiokapital/ep5/',
    'tags': [{'name': 'tag1'}, {'name': 'tag2'}],
    'show': {'title': 'Tutaj s\u0105 smoki'}}
RK_EPISODE_2 = dict(RK_EPISODE, title='Episode two',
                    mixcloud_url='https://www.mixcloud.com/radiokapital/ep6/')
RK_EPISODE_3 = dict(RK_EPISODE, title='Episode three',
                    mixcloud_url='https://www.mixcloud.com/radiokapital/ep7/')
RK_SHOW = {'id': 100, 'title': 'W\u0118SZ', 'content': '<p>Show desc</p>'}
RK_LIST_P1 = {'items': [RK_EPISODE, RK_EPISODE_2], 'next': 'https://www.radiokapital.pl/wp-json/kapital/v1/episodes?show=wesz&page=2'}
RK_LIST_P2 = {'items': [RK_EPISODE_3], 'next': None}

# ---- HSE ----
HSE_REDUX = {'tvShowPage': {
    'tvShowVideo': {
        'sources': [{'mimetype': 'application/x-mpegURL',
                     'url': 'https://cdn.example.com/hse/index.m3u8'},
                    {'mimetype': 'video/mp4',
                     'url': 'https://cdn.example.com/hse/video.mp4'}],
        'poster': 'https://cdn.example.com/hse/poster.jpg'},
    'tvShow': {'title': 'Pfeffinger Mode & Accessoires', 'date': '2021-12-06',
               'hour': '10', 'actionFieldText': 'tvShow | HSE24_foo',
               'presenter': 'Arina Pirayesh'}}}
HSE_SHOW_PAGE = ('<html><body><script>window.__REDUX_DATA__ = '
                 + _j(HSE_REDUX) + ';</script></body></html>')
HSE_PRODUCT_REDUX = {'productContent': {'productContent': {'videos': [{
    'sources': [{'mimetype': 'application/x-mpegURL',
                 'url': 'https://cdn.example.com/hse/p-index.m3u8'}],
    'poster': 'https://cdn.example.com/hse/p-poster.jpg'}]}},
    'productDetail': {'product': {
        'name': {'short': 'Hose im Ponte-Mix'},
        'brand': {'brandName': 'Judith Williams'}}}}
HSE_PRODUCT_PAGE = ('<html><body><script>window.__REDUX_DATA__ = '
                    + _j(HSE_PRODUCT_REDUX) + ';</script></body></html>')

# ---- IHeart ----
IH_EPISODE = {'episode': {
    'title': 'Part One: Alexander Lukashenko: The Dictator of Belarus',
    'mediaUrl': 'https://cdn.example.com/ih/ep.mp3?x=1',
    'imageUrl': 'https://cdn.example.com/ih/thumb.jpg',
    'description': '<p>IHeart desc</p>',
    'startDate': 1597741200000, 'duration': 3600}}
IH_PODCAST_EPS = {'data': [
    {'id': 111, 'title': 'Ep one', 'mediaUrl': 'https://cdn.example.com/ih/e1.mp3',
     'imageUrl': 'https://cdn.example.com/ih/e1.jpg', 'description': '<p>E1 desc</p>',
     'startDate': 1597741200000, 'duration': 100},
    {'id': 222, 'title': 'Ep two', 'mediaUrl': 'https://cdn.example.com/ih/e2.mp3',
     'imageUrl': 'https://cdn.example.com/ih/e2.jpg', 'description': '<p>E2 desc</p>',
     'startDate': 1597827600000, 'duration': 200},
    {'title': 'No id episode'}]}
IH_PODCAST = {'title': 'It Could Happen Here', 'description': 'Podcast desc'}

# ---- Audiodraft ----
AD_PAGE = """<html><body><script>playAudio('player_entry_9485');</script></body></html>"""
AD_JSON = {'entry_id': 9485, 'entry_title': 'Hula Hula Calls',
           'path': 'https://cdn.example.com/ad/song.mp3',
           'designer_name': 'unclemaki', 'designer_id': '13512',
           'entry_url': 'http://nokiatune.audiodraft.com/entry/5874',
           'entry_likes': '42', 'entry_rating': '5'}
AD_JSON_GENERIC = {'entry_id': 30138, 'entry_title': 'DROP in sound_V2',
                   'path': 'https://cdn.example.com/ad/song2.mp3',
                   'designer_name': 'TiagoSilva', 'designer_id': '19452',
                   'entry_url': 'https://www.audiodraft.com/contests/570#entries&eid=30138',
                   'entry_likes': '7', 'entry_rating': '4'}

# ---- RinseFM ----
RINSE_ENTRY = {
    'id': 1536535, 'title': 'Club Glow - 15/12/2023 - 20:00',
    'fileUrl': 'https://cdn.example.com/rinse/ep.mp3',
    'episodeDate': '2023-12-15T20:00:00Z',
    'featuredImage': [{'filename': 'img.jpg'}],
    'slug': 'club-glow-15-12-2023-2000'}
RINSE_ENTRY_2 = dict(RINSE_ENTRY, id=1536536, title='Second ep',
                     fileUrl='https://cdn.example.com/rinse/ep2.mp3',
                     slug='second-ep')
RINSE_ENTRY_JPG = dict(RINSE_ENTRY, id=1536537, title='Jpg only',
                       fileUrl='https://cdn.example.com/rinse/ep3.jpg',
                       slug='jpg-ep')
RINSE_SHOW = {'entry': {'title': '[re]sources', 'description': 'Show desc'},
              'episodes': [RINSE_ENTRY, RINSE_ENTRY_2, RINSE_ENTRY_JPG]}

# ---- Gronkh ----
GRONKH_INFO = {
    'title': 'H.O.R.D.E. - DAS ZWEiTE ZEiTALTER Session 1', 'views': 1234,
    'preview_url': 'https://01.cdn.vod.farm/preview/9e2555d3a23bf4e5c5b7c6b3b70a9d84.jpg',
    'created_at': '2022-11-11T10:00:00Z', 'source_length': 31463,
    'vtt_url': 'https://cdn.example.com/gr/caps.vtt',
    'chapters': [{'title': 'Ch1', 'offset': 0}, {'title': 'Ch2', 'offset': 100.5},
                 {'title': 'NoOffset'}]}
GRONKH_PLAYLIST = {'playlist_url': 'https://cdn.example.com/gr/index.m3u8'}
GRONKH_FEED_RECENT = {'discovery': [{'episode': 657, 'title': 'T1'},
                                    {'episode': 536, 'title': 'T2'}]}
GRONKH_FEED_VIEWS = {'discovery': [{'episode': 546, 'title': 'T3'}]}
GRONKH_VODS_P1 = {'results': {'videos': [{'episode': 657, 'title': 'V1'},
                                          {'episode': 536, 'title': 'V2'}]}}
GRONKH_VODS_P2 = {'results': {'videos': []}}

# ---- Markiza ----
MARKIZA_JW = {
    'details': {'name': 'Oteckovia 109', 'duration': '46:00'},
    'playlist': [{
        'mediaid': '139078', 'title': 'Oteckovia 109', 'description': 'Markiza desc',
        'image': 'https://cdn.example.com/mk/thumb.jpg',
        'sources': [{'file': 'https://cdn.example.com/mk/720.mp4', 'type': 'mp4',
                     'label': '720p'},
                    {'file': 'https://cdn.example.com/mk/index.m3u8', 'type': 'hls'}],
        'tracks': [{'kind': 'captions', 'file': 'https://cdn.example.com/mk/caps.vtt',
                    'label': 'Slovak'}]}]}
MARKIZA_PAGE = """<html><body>
<script>initPlayer_139355();</script>
<div data-entity="139356"></div>
<div id="player_139357"></div>
<div id="player_139355"></div>
</body></html>"""

# ---- Nate ----
NATE_CLIP = {
    'clipTitle': 'LCK final opening', 'synopsis': 'Nate desc',
    'contentImg': 'https://cdn.example.com/nate/thumb.jpg',
    'broadDate': '2018-09-08', 'regDate': '2018-09-08', 'targetAge': 15,
    'playTime': 73,
    'smcUriList': ['https://cdn.example.com/nate/v_31',
                   'https://cdn.example.com/nate/v_34'],
    'programTitle': '2018 LCK', 'programSeq': 3606, 'hashTag': 'a,b,c'}
NATE_PROG_P1 = {'content': [{'clipSeq': 111}, {'clipSeq': 222}], 'last': False}
NATE_PROG_P2 = {'content': [{'clipSeq': 333}], 'last': True}

# ---- PalcoMP3 ----
PALCO_SONG = {'data': {'artist': {'music': {
    'musicID': 3162927, 'title': 'Nossas Composicoes - CUIDA BEM DELA',
    'duration': 210, 'plays': 123,
    'hls': 'https://cdn.example.com/palco/hls.m3u8',
    'mp3File': 'https://cdn.example.com/palco/song.mp3'}}}}
PALCO_ARTIST = {'data': {'artist': {
    'artistID': 358396, 'name': 'Conde do Forro',
    'musics': {'nodes': [
        {'musicID': 1, 'title': 'Song one', 'duration': 100, 'plays': 10,
         'hls': None, 'mp3File': 'https://cdn.example.com/palco/s1.mp3'},
        {'musicID': 2, 'title': 'Song two', 'duration': 200, 'plays': 20,
         'hls': 'https://cdn.example.com/palco/s2.m3u8', 'mp3File': None}]}}}}
PALCO_VIDEO = {'data': {'artist': {'music': {'youtubeID': '_pD1nR2qqPg'}}}}

# ---- Parti ----
PARTI_VIDEO = {
    'livestream_recording': 'rec/66284.mp4', 'event_title': 'NOW LIVE ',
    'user_name': 'ItZTMGG', 'event_file': 'https://media.parti.com/thumb.png',
    'category_name': 'Gaming', 'event_start_ts': 1743044379}
PARTI_USER = {'user_id': 'u123'}
PARTI_LIVE = {'channel_info': {
    'channel': {'is_live': True,
                'playback_url': 'https://cdn.example.com/parti/live.m3u8'},
    'livestream_event_info': {
        'event_name': 'Live event', 'event_description': 'Live desc',
        'livestream_preview_file': 'https://cdn.example.com/parti/preview.png'},
    'stream': {'start_time': '2025-03-27T10:00:00Z', 'viewer_count': 42}}}

# ---- WWE ----
WWE_LANDING = {'WWEVideoLanding': {
    'initialVideoId': '40048199',
    'initialVideo': {'playlist': [{
        'nid': 40048199, 'title': 'Daniel Bryan vs. Andrade',
        'description': 'WWE desc', 'file': 'https://cdn.example.com/wwe/index.m3u8',
        'image': '/images/thumb.jpg', 'show_name': 'SmackDown', 'episode_name': 'Ep1',
        'tracks': [{'kind': 'captions',
                    'file': 'https://cdn.example.com/wwe/caps.vtt',
                    'label': 'English'},
                   {'kind': 'subtitles',
                    'file': 'https://cdn.example.com/wwe/caps-de.vtt',
                    'label': 'Deutsch'}]}]}}}
WWE_PAGE = ('<html><body><script>Drupal.settings, '
            + _j(WWE_LANDING) + ');</script></body></html>')
WWE_ENTRY_1 = {'playlist': [{'nid': 111, 'title': 'T1', 'description': 'd1',
               'file': 'https://cdn.example.com/wwe/a.m3u8', 'image': '/i1.jpg'}]}
WWE_ENTRY_2 = {'playlist': [{'nid': 222, 'title': 'T2', 'description': 'd2',
               'file': 'https://cdn.example.com/wwe/b.m3u8', 'image': '/i2.jpg',
               'show_name': 'Raw', 'episode_name': 'Ep2',
               'tracks': [{'kind': 'captions',
                           'file': 'https://cdn.example.com/wwe/c2.vtt',
                           'label': 'English'}]}]}
WWE_PLAYLIST_PAGE = ('<html><body>'
                     '<div data-video=\'' + _j(WWE_ENTRY_1) + '\'></div>'
                     '<div data-video=\'' + _j(WWE_ENTRY_2) + '\'></div>'
                     '<div data-video=\'not json\'></div>'
                     '</body></html>')


class FakeResponse:
    def __init__(self, text, url):
        from email.message import Message
        self._io = io.BytesIO(text.encode('utf-8') if isinstance(text, str) else text)
        self.headers = Message()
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
        url += ('&' if '?' in url else '?') + urlencode(query, doseq=True)
    body = ''
    if data is not None:
        body = data.decode() if isinstance(data, bytes) else str(data)
    # Nexx
    if url.startswith('https://arc.nexx.cloud/api/video/1701834.json'):
        return FakeResponse(_j(NEXX_ARC_AZURE), url)
    if url.startswith('https://arc.nexx.cloud/api/video/1701835.json'):
        return FakeResponse(_j(NEXX_ARC_FREE), url)
    if url.startswith('https://arc.nexx.cloud/api/video/1701836.json'):
        return FakeResponse(_j(NEXX_ARC_3Q), url)
    if url.startswith('https://arc.nexx.cloud/api/video/1269984.json'):
        return FakeResponse(_j(NEXX_ARC_EMPTY), url)
    if url.startswith('https://api.nexx.cloud/v3/741/session/init'):
        return FakeResponse(_j(NEXX_SESSION), url)
    if url.startswith('https://api.nexx.cloud/v3/741/videos/byid/1269984'):
        return FakeResponse(_j(NEXX_BYID_FREE_CE), url)
    if url.startswith('http://embed.nexx.cloud/748/'):
        return FakeResponse(NEXX_EMBED_PAGE, url)
    if 'cdn.example.com/nexx/' in url and url.endswith('.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if '.mp4.csmil/master.' in url:
        return FakeResponse(M3U8_MASTER, url)
    if 'format=m3u8-aapl' in url:
        return FakeResponse(M3U8_MASTER, url)
    if 'format=mpd-time-csf' in url:
        return FakeResponse(MPD, url)
    if url.endswith('/Manifest') or '/Manifest?' in url:
        return FakeResponse(ISM, url)
    if 'cdnPathDASH' in url or 'dash.example.com' in url:
        return FakeResponse(MPD, url)
    # Vidyard / Cellebrite
    if url.startswith('https://cellebrite.com/'):
        return FakeResponse(CELLEBRITE_PAGE, url)
    if url.startswith('https://play.vidyard.com/player/QV1U8a2yzcxigw7VFnqKyg.json'):
        return FakeResponse(_j(VIDYARD_PLAYER), url)
    if url.startswith('https://play.vidyard.com/video/QV1U8a2yzcxigw7VFnqKyg'):
        return FakeResponse(_j(VIDYARD_META), url)
    if url.startswith('https://cdn.example.com/vd/master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    # RideHome
    if url.startswith('https://www.ridehome.info/show/'):
        return FakeResponse(RIDEHOME_PAGE, url)
    # OneNewsNZ
    if '1news.co.nz' in url or 'onenews.co.nz' in url:
        return FakeResponse(ONENEWS_PAGE, url)
    # SampleFocus
    if url.startswith('https://samplefocus.com/samples/'):
        return FakeResponse(SAMPLEFOCUS_PAGE, url)
    # RadioKapital
    if url.startswith('https://www.radiokapital.pl/wp-json/kapital/v1/episodes/5-its-okay-to-be-immaterial'):
        return FakeResponse(_j(RK_EPISODE), url)
    if url.startswith('https://www.radiokapital.pl/wp-json/kapital/v1/shows/wesz'):
        return FakeResponse(_j(RK_SHOW), url)
    if url.startswith('https://www.radiokapital.pl/wp-json/kapital/v1/episodes'):
        if 'page=2' in url:
            return FakeResponse(_j(RK_LIST_P2), url)
        return FakeResponse(_j(RK_LIST_P1), url)
    # HSE
    if url.startswith('https://www.hse.de/dpl/c/tv-shows/'):
        return FakeResponse(HSE_SHOW_PAGE, url)
    if url.startswith('https://www.hse.de/dpl/p/product/'):
        return FakeResponse(HSE_PRODUCT_PAGE, url)
    if url.startswith('https://cdn.example.com/hse/') and url.endswith('.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    # IHeart
    if url.startswith('https://api.iheart.com/api/v3/podcast/episodes/70346499'):
        return FakeResponse(_j(IH_EPISODE), url)
    if url.startswith('https://api.iheart.com/api/v3/podcast/podcasts/30717896/episodes'):
        return FakeResponse(_j(IH_PODCAST_EPS), url)
    if url.startswith('https://api.iheart.com/api/v3/podcast/podcasts/30717896'):
        return FakeResponse(_j(IH_PODCAST), url)
    # Audiodraft
    if url.startswith('http://nokiatune.audiodraft.com/entry/'):
        return FakeResponse(AD_PAGE, url)
    if url.startswith('https://www.audiodraft.com/scripts/general/player/getPlayerInfoNew.php'):
        if 'player_entry_30138' in body:
            return FakeResponse(_j(AD_JSON_GENERIC), url)
        return FakeResponse(_j(AD_JSON), url)
    # RinseFM
    if url.startswith('https://rinse.fm/api/query/v1/episodes/'):
        return FakeResponse(_j({'entry': RINSE_ENTRY}), url)
    if url.startswith('https://rinse.fm/api/query/v1/shows/'):
        return FakeResponse(_j(RINSE_SHOW), url)
    # Gronkh
    if url.startswith('https://api.gronkh.tv/v1/video/info?episode=657'):
        return FakeResponse(_j(GRONKH_INFO), url)
    if url.startswith('https://api.gronkh.tv/v1/video/playlist?episode=657'):
        return FakeResponse(_j(GRONKH_PLAYLIST), url)
    if url.startswith('https://api.gronkh.tv/v1/video/discovery/recent'):
        return FakeResponse(_j(GRONKH_FEED_RECENT), url)
    if url.startswith('https://api.gronkh.tv/v1/video/discovery/views'):
        return FakeResponse(_j(GRONKH_FEED_VIEWS), url)
    if url.startswith('https://api.gronkh.tv/v1/search'):
        if 'offset=25' in url:
            return FakeResponse(_j(GRONKH_VODS_P2), url)
        return FakeResponse(_j(GRONKH_VODS_P1), url)
    if url.startswith('https://cdn.example.com/gr/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    # Markiza
    if url.startswith('http://videoarchiv.markiza.sk/json/video_jwplayer7.json'):
        return FakeResponse(_j(MARKIZA_JW), url)
    if 'markiza.sk' in url or 'tvnoviny.sk' in url:
        return FakeResponse(MARKIZA_PAGE, url)
    if url.startswith('https://cdn.example.com/mk/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    # Nate
    if url.startswith('https://tv.nate.com/api/v1/clip/1848976'):
        return FakeResponse(_j(NATE_CLIP), url)
    if url.startswith('https://tv.nate.com/api/v1/program/27987/clip/ranking'):
        if 'page=2' in url:
            return FakeResponse(_j(NATE_PROG_P2), url)
        return FakeResponse(_j(NATE_PROG_P1), url)
    # PalcoMP3
    if url.startswith('https://www.palcomp3.com.br/graphql/'):
        if 'maiaraemaraisaoficial' in url:
            if 'youtubeID' in url:
                return FakeResponse(_j(PALCO_VIDEO), url)
            return FakeResponse(_j(PALCO_SONG), url)
        return FakeResponse(_j(PALCO_ARTIST), url)
    # Parti
    if url.startswith('https://prod-api.parti.com/parti_v2/profile/get_livestream_channel_info/recent/66284'):
        return FakeResponse(_j(PARTI_VIDEO), url)
    if url.startswith('https://prod-api.parti.com/parti_v2/profile/user_id_from_name/247CryptoTracker'):
        return FakeResponse(_j(PARTI_USER), url)
    if url.startswith('https://prod-api.parti.com/parti_v2/profile/get_livestream_channel_info/u123'):
        return FakeResponse(_j(PARTI_LIVE), url)
    if url.startswith('https://media.parti.com/rec/'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/parti/live.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    # WWE
    if url.startswith('https://www.wwe.com/videos/daniel-bryan'):
        return FakeResponse(WWE_PAGE, url)
    if url.startswith('https://www.wwe.com/shows/raw/2018-11-12'):
        return FakeResponse(WWE_PLAYLIST_PAGE, url)
    if url.startswith('https://cdn.example.com/wwe/') and url.endswith('.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    # Generic cdn fallbacks
    if url.startswith('https://cdn.example.com/'):
        if url.endswith('.m3u8'):
            return FakeResponse(M3U8_MASTER, url)
        if url.endswith('.mpd'):
            return FakeResponse(MPD, url)
        if url.endswith(('.mp4', '.mp3', '.m4a', '.jpg')):
            return FakeResponse('', url)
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
    from yt_dlp.extractor.nexx import NexxIE, NexxEmbedIE
    from yt_dlp.extractor.cellebrite import CellebriteIE
    from yt_dlp.extractor.ridehome import RideHomeIE
    from yt_dlp.extractor.onenewsnz import OneNewsNZIE
    from yt_dlp.extractor.samplefocus import SampleFocusIE
    from yt_dlp.extractor.radiokapital import RadioKapitalIE, RadioKapitalShowIE
    from yt_dlp.extractor.hse import HSEShowIE, HSEProductIE
    from yt_dlp.extractor.iheart import IHeartRadioIE, IHeartRadioPodcastIE
    from yt_dlp.extractor.audiodraft import AudiodraftCustomIE, AudiodraftGenericIE
    from yt_dlp.extractor.rinsefm import RinseFMIE, RinseFMArtistPlaylistIE
    from yt_dlp.extractor.gronkh import GronkhIE, GronkhFeedIE, GronkhVodsIE
    from yt_dlp.extractor.markiza import MarkizaIE, MarkizaPageIE
    from yt_dlp.extractor.nate import NateIE, NateProgramIE
    from yt_dlp.extractor.palcomp3 import PalcoMP3IE, PalcoMP3ArtistIE, PalcoMP3VideoIE
    from yt_dlp.extractor.parti import PartiVideoIE, PartiLivestreamIE
    from yt_dlp.extractor.wwe import WWEIE, WWEPlaylistIE
    return {
        'nexx_azure': (NexxIE, 'https://api.nexx.cloud/v3/748/videos/byid/1701834'),
        'nexx_free': (NexxIE, 'https://api.nexx.cloud/v3/748/videos/byid/1701835'),
        'nexx_3q': (NexxIE, 'https://api.nexx.cloud/v3/748/videos/byid/1701836'),
        'nexx_session': (NexxIE, 'nexx:741:1269984'),
        'nexx_embed': (NexxEmbedIE, 'http://embed.nexx.cloud/748/KC1614647Z27Y7T?autoplay=1'),
        'cellebrite': (CellebriteIE, 'https://cellebrite.com/en/how-to-lawfully-collect-the-maximum-amount-of-data-from-android-devices/'),
        'ridehome': (RideHomeIE, 'https://www.ridehome.info/show/techmeme-ride-home/thu-1228-will-2024-be-the-year-apple-gets-serious-about-gaming-on-macs/'),
        'onenewsnz': (OneNewsNZIE, 'https://www.1news.co.nz/2022/09/29/cows-painted-green-on-parliament-lawn-in-climate-protest/'),
        'samplefocus': (SampleFocusIE, 'https://samplefocus.com/samples/lil-peep-sad-emo-guitar'),
        'radiokapital': (RadioKapitalIE, 'https://radiokapital.pl/shows/tutaj-sa-smoki/5-its-okay-to-be-immaterial'),
        'radiokapital_show': (RadioKapitalShowIE, 'https://radiokapital.pl/shows/wesz'),
        'hse_show': (HSEShowIE, 'https://www.hse.de/dpl/c/tv-shows/505350'),
        'hse_product': (HSEProductIE, 'https://www.hse.de/dpl/p/product/408630'),
        'iheart': (IHeartRadioIE, 'https://www.iheart.com/podcast/105-behind-the-bastards-29236323/episode/part-one-alexander-lukashenko-the-dictator-70346499/?embed=true'),
        'iheart_podcast': (IHeartRadioPodcastIE, 'https://www.iheart.com/podcast/1119-it-could-happen-here-30717896/'),
        'audiodraft_custom': (AudiodraftCustomIE, 'http://nokiatune.audiodraft.com/entry/5874'),
        'audiodraft_generic': (AudiodraftGenericIE, 'https://www.audiodraft.com/contests/570-Score-A-Video-Surprise-Us#entries&eid=30138'),
        'rinsefm': (RinseFMIE, 'https://rinse.fm/episodes/club-glow-15-12-2023-2000/'),
        'rinsefm_show': (RinseFMArtistPlaylistIE, 'https://rinse.fm/shows/resources/'),
        'gronkh': (GronkhIE, 'https://gronkh.tv/streams/657'),
        'gronkh_feed': (GronkhFeedIE, 'https://gronkh.tv/feed'),
        'gronkh_vods': (GronkhVodsIE, 'https://gronkh.tv/vods/streams'),
        'markiza': (MarkizaIE, 'http://videoarchiv.markiza.sk/video/oteckovia/84723_oteckovia-109'),
        'markiza_page': (MarkizaPageIE, 'http://www.markiza.sk/soubiz/zahranicny/1923705_oteckovia-maju-svoj-den-ti-slavni-nie-su-o-nic-menej-rozkosni'),
        'nate': (NateIE, 'https://tv.nate.com/clip/1848976'),
        'nate_program': (NateProgramIE, 'https://tv.nate.com/program/clips/27987'),
        'palcomp3': (PalcoMP3IE, 'https://www.palcomp3.com/maiaraemaraisaoficial/nossas-composicoes-cuida-bem-dela/'),
        'palcomp3_artist': (PalcoMP3ArtistIE, 'https://www.palcomp3.com.br/condedoforro/'),
        'palcomp3_video': (PalcoMP3VideoIE, 'https://www.palcomp3.com/maiaraemaraisaoficial/maiara-e-maraisa-voce-faz-falta-aqui-ao-vivo-em-vicosa-mg/#clipe'),
        'parti_video': (PartiVideoIE, 'https://parti.com/video/66284'),
        'parti_live': (PartiLivestreamIE, 'https://parti.com/247CryptoTracker'),
        'wwe': (WWEIE, 'https://www.wwe.com/videos/daniel-bryan-vs-andrade-cien-almas-smackdown-live-sept-4-2018'),
        'wwe_playlist': (WWEPlaylistIE, 'https://www.wwe.com/shows/raw/2018-11-12'),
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
