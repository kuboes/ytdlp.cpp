"""Oracle for the C++ group26 port: run Python yt-dlp's real extractors
on the same fixtures the C++ tests embed, and dump JSON.

Usage: python3 cpp/scripts/oracle_group26.py [case ...]
"""
import base64
import io
import json
import os
import sys
import time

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


def _jwt(payload):
    def b64(b):
        return base64.urlsafe_b64encode(b).rstrip(b'=').decode()
    hdr = b64(b'{"alg":"HS256","typ":"JWT"}')
    pay = b64(json.dumps(payload).encode())
    return f'{hdr}.{pay}.fakesig'


# ---- MTV services (ComedyCentral / VH1 / Nick / SouthPark) ----
def mtv_video_detail(mgid='mgid:arc:video:cc.com:11111111-2222-3333-4444-555555555555',
                     auth=False, service='https://api.mtvnservices.com/video/cc123'):
    d = {
        'mgid': mgid,
        'title': 'Test Clip Title',
        'channel': {'name': 'Comedy Central'},
        'images': [{'url': 'https://images.paramount.tech/uri/mgid:arc:imageassetref:cc.com:abc123?width=640'}],
        'fullDescription': 'Full desc here',
        'description': 'Short desc',
        'parentEntity': {'title': 'South Park'},
        'seasonNumber': 24,
        'episodeAiringOrder': 2,
        'duration': {'milliseconds': 134552},
        'originalPublishDate': '2021-03-10T00:00:00Z',
        'publishDate': {'timestamp': 1615352400},
        'originalAirDate': '2021-03-10T05:00:00Z',
        'airDate': {'timestamp': 1615352400},
        'videoServiceUrl': service,
        'authRequired': auth,
    }
    return d


def mtv_page(detail, auth=False):
    children = [{'type': 'Player', 'props': {'videoDetail': detail}}]
    if auth:
        children.append({'type': 'AuthSuiteWrapper', 'props': {
            'videoConfig': {'videoId': 'vid123', 'other': 'x'}}})
    page = {'children': [{'type': 'MainContainer', 'children': [
        {'type': 'AviaWrapper', 'children': [
            {'type': 'FlexWrapper', 'children': children}]}]}]}
    if auth:
        page['props'] = {'authSuiteConfig': {
            'resourceId': 'res1', 'clientId': 'cid1', 'countryCode': 'US'}}
    return page


MTV_PAGE = mtv_page(mtv_video_detail())
MTV_PAGE_AUTH = mtv_page(mtv_video_detail(auth=True), auth=True)
MTV_SERVICE_HLS = {'stitchedstream': {
    'manifesttype': 'hls', 'source': 'https://cdn.example.com/mtv/master.m3u8'}}
MTV_SERVICE_DASH = {'stitchedstream': {
    'manifesttype': 'dash', 'source': 'https://cdn.example.com/mtv/manifest.mpd'}}
# ---- OnDemandChina ----
ODC_PAGE = """<html><head>
<meta property="og:title" content="EP 1 The Calling">
<meta property="og:description" content="OG desc">
<meta name="keywords" content="Social Humanities, Documentary, Medical, Social">
</head><body>odc</body></html>"""
ODC_EPISODE = {'id': 264394, 'title': 'EP 1 The Calling',
               'titleEn': 'EP 1 The Calling',
               'titleZhHans': '第1集 令出如山',
               'synopsisEn': 'English synopsis',
               'synopsis': '疫情严峻，党政军民学、东西南北中协同应考',
               'videoDuration': 3256880,
               'images': {'thumbnail': 'https://d2y2efdi5wgkcl.cloudfront.net/fit-in/256x256/media-io/2020/9/11/image.d9816e81.jpg'}}
ODC_PLAYBACK = {'sources': [
    {'type': 'hls', 'url': 'https://cdn.example.com/odc/master.m3u8'},
    {'type': 'dash', 'url': 'https://cdn.example.com/odc/manifest.mpd'}]}

# ---- PokerGo ----
POKERGO_VIDEO = {'data': {
    'source': 'aVLOxDzY', 'title': 'Poker After Dark | Season 12 (2020) | Cry Me a River | Episode 2',
    'description': 'PokerGo desc', 'duration': 2700.12,
    'images': [{'url': 'https://cdn.jwplayer.com/v2/media/aVLOxDzY/poster.jpg?width=720',
                'label': 'poster', 'width': 720, 'height': 405}],
    'show_tags': [{'video_id': '2a70ec4e-4a80-414b-97ec-725d9b72a7dc', 'season': 12,
                   'episode_number': 2, 'tag': {'name': 'poker after dark'}}]}}
POKERGO_COLLECTION = {'data': {'collection_video': [
    {'id': '2a70ec4e-4a80-414b-97ec-725d9b72a7dc'},
    {'id': '3b80ec4e-4a80-414b-97ec-725d9b72a7dd'}]}}

# ---- CBSSports ----
CBS_VIDEO = [{'id': 'b56c03a6-231a-4bbe-9c55-af3c8a8e9636',
              'title': 'Cover 3: Stanford Spring Gleaning',
              'description': 'The Cover 3 crew break down everything you need to know about the Stanford Cardinal this spring.',
              'dateCreated': {'epoch': 1617218398},
              'metaData': {'duration': 502, 'mpxOutletId': 123,
                           'files': [{'url': 'https://cdn.example.com/cbs/master.m3u8'}]},
              'image': {'path': 'https://cdn.example.com/cbs/thumb.jpg',
                        'width': 640, 'height': 360, 'size': 12345}}]
CBS_PAGE = """<html><body>
<iframe src="https://www.cbssports.com/player/embed/?args=player_id%3Db56c03a6-231a-4bbe-9c55-af3c8a8e9636%26ids%3Db56c03a6-231a-4bbe-9c55-af3c8a8e9636%26resizable%3D1"></iframe>
</body></html>"""
CBS_PAGE_247 = """<html><body>
<iframe data-src="https://www.cbssports.com/player/embed/?args=player_id%3D4f1265cb-c3b5-44a8-bb1d-1914119a0ccc%26ids%3D4f1265cb-c3b5-44a8-bb1d-1914119a0ccc%26resizable%3D1"></iframe>
</body></html>"""
CBS_VIDEO_247 = [{'id': '4f1265cb-c3b5-44a8-bb1d-1914119a0ccc',
                  'title': '2021 QB Jake Garcia senior highlights through five games',
                  'description': 'md5 desc', 'dateCreated': {'epoch': 1607114223},
                  'metaData': {'duration': 208, 'mpxOutletId': 124,
                               'files': [{'url': 'https://cdn.example.com/cbs/master.m3u8'}]},
                  'image': None}]

# ---- R7 ----
R7_VIDEO = {'title': 'Policiais humilham suspeito à beira da morte: "Morre com dignidade"',
            'media_url_hls': 'https://cdn.example.com/r7/master.m3u8',
            'media_url': 'https://cdn.example.com/r7/video.mp4',
            'description': 'R7 desc', 'thumb': 'https://cdn.example.com/r7/thumb.jpg',
            'media_duration': 98, 'likes': 12, 'views': 3456}
R7_VIDEO_MEDIA = dict(R7_VIDEO, media_url_hls='https://cdn.example.com/r7/media.m3u8')
R7_ARTICLE_PAGE = """<html><body>
<div id="player-54e7050b0cf2ff57e0279389">player</div>
</body></html>"""

# ---- Laracasts ----
LARACASTS_LESSON = {'vimeoId': '922040563', 'id': 456,
                    'path': '/series/30-days-to-learn-laravel-11/episodes/1',
                    'title': 'Hello, Laravel', 'chapter': 1, 'position': 1,
                    'body': 'Lesson desc',
                    'largeThumbnail': 'https://laracasts.s3.amazonaws.com/videos/thumbnails/youtube/30-days-to-learn-laravel-11-1.png',
                    'length': 519, 'dateSegments': {'published': '2024-03-12'}}
LARACASTS_LESSON_NOVIMEO = dict(LARACASTS_LESSON, vimeoId=None, title='Locked lesson')
LARACASTS_EP_PAGE = ('<html><body><div id="app" data-page=\''
                     + _j({'props': {'lesson': LARACASTS_LESSON}}) + '\'></div></body></html>')
LARACASTS_SERIES = {'title': '30 Days to Learn Laravel', 'id': 210,
                    'body': 'Series desc',
                    'large_thumbnail': 'https://laracasts.s3.amazonaws.com/series/thumbnails/social-cards/30-days-to-learn-laravel-11.png?v=2',
                    'runTime': '30600', 'taxonomy': {'name': 'Frameworks'},
                    'topics': [{'name': 'Laravel'}], 'lastUpdated': '2024-05-11',
                    'chapters': [{'episodes': [LARACASTS_LESSON, LARACASTS_LESSON_NOVIMEO]}]}
LARACASTS_SERIES_PAGE = ('<html><body><div id="app" data-page=\''
                         + _j({'props': {'series': LARACASTS_SERIES}}) + '\'></div></body></html>')

# ---- Joj ----
JOJ_PAGE = """<html><head>
<meta property="og:title" content="OG title">
<meta property="og:image" content="https://img.joj.sk/thumb.jpg">
</head><body><script>
videoTitle: "NOVÉ BÝVANIE",
bitrates = {"mp4": ["https://cdn.example.com/joj/720p.mp4", "https://cdn.example.com/joj/480p.mp4", "https://cdn.example.com/joj/pal.video.mp4"]};
videoDuration: 3118,
</script></body></html>"""
JOJ_PAGE_XML = """<html><head>
<meta property="og:title" content="OG title 2">
<meta property="og:image" content="https://img.joj.sk/thumb2.jpg">
</head><body><script>
videoTitle: "Second Title",
bitrates = {};
videoDuration: 100,
</script></body></html>"""
JOJ_XML = """<?xml version="1.0" encoding="UTF-8"?>
<playlist><files>
<file path="dat/abc123.mp4" id="720p"/>
<file path="dat/def456.mp4" label="480p"/>
</files></playlist>"""

# ---- NOSNL ----
def _nosnl_nextjs(data):
    return ('<html><head></head><body><script id="__NEXT_DATA__" type="application/json">'
            + _j({'props': {'pageProps': {'data': data}}}) + '</script></body></html>')
NOSNL_VIDEO_ITEM = {'type': 'video', 'id': 2440340, 'title': "'We hebben een huis vol met scheuren'",
                    'description': 'NOSNL desc', 'duration': '1:35',
                    'source': {'url': 'https://cdn.example.com/nosnl/master.m3u8'},
                    'imagesByRatio': [[{'url': 'https://cdn.nos.nl/image/2022/08/12/887149/3840x2160a.jpg',
                                        'width': 3840, 'height': 2160}]]}
NOSNL_AUDIO_ITEM = {'type': 'audio', 'id': 2440789, 'title': 'Wekdienst audio',
                    'media': {'src': 'https://cdn.example.com/nosnl/audio.mp3'}}
NOSNL_DATA_2 = {'id': 2440409, 'title': 'Vannacht sliepen weer enkele honderden asielzoekers in Ter Apel buiten',
                'description': 'NOSNL desc 2', 'keywords': ['aanmeldcentrum', 'COA'],
                'modifiedAt': '2022-08-14T10:00:00Z', 'publishedAt': '2022-08-13T10:00:00Z',
                'shareImageSrc': 'https://cdn.nos.nl/image/2022/07/18/880346/1024x576a.jpg',
                'categories': [{'label': 'Regionaal nieuws'}, {'label': 'Binnenland'}],
                'items': [NOSNL_VIDEO_ITEM, dict(NOSNL_VIDEO_ITEM, id=2440341, title='Second video')]}
NOSNL_DATA_VIDEO = {'id': 2452718, 'title': "Xi en Trudeau botsen voor de camera op G20-top: 'Je hebt gelekt'",
                    'description': 'NOSNL desc 3', 'keywords': ['Xi', 'Trudeau'],
                    'modifiedAt': '2022-11-17T10:00:00Z', 'publishedAt': '2022-11-17T10:00:00Z',
                    'shareImageSrc': 'https://cdn.nos.nl/image/2022/11/17/916155/1024x576a.jpg',
                    'categories': [{'label': 'Buitenland'}],
                    'video': NOSNL_VIDEO_ITEM}
NOSNL_DATA_AUDIO = {'id': 2440789, 'title': 'Wekdienst 16/8: Groningse acties',
                   'description': 'NOSNL desc 4', 'keywords': ['wekdienst'],
                   'modifiedAt': '2022-08-16T10:00:00Z', 'publishedAt': '2022-08-16T10:00:00Z',
                   'shareImageSrc': 'https://cdn.nos.nl/image/2022/08/16/888178/1024x576a.jpg',
                   'categories': [{'label': 'Binnenland'}, {'label': 'Buitenland'}],
                   'items': [NOSNL_VIDEO_ITEM, NOSNL_AUDIO_ITEM]}

# ---- SkyNewsArabia ----
SNA_VIDEO = {'id': 794902, 'headline': 'نصف مليون مصباح على شجرة كريسماس',
             'summary': 'SNA desc', 'date': '2015-11-28T12:00:00Z', 'runTime': '35:19',
             'tags': ['tag1', 'tag2'], 'topicTitle': 'Topic',
             'mediaAsset': {'imageUrl': '/{width}x{height}/img.jpg'},
             'videoUrl': [{'url': 'http://www.skynewsarabia.com/web/media/xyz/0123456789abcdef0123456789abcdef'}]}
SNA_ARTICLE_VIDEO = {'id': 794549, 'headline': 'بالفيديو.. ألعاب ذكية تحاكي واقع المنطقة',
                    'summary': 'SNA article desc', 'date': '2015-11-26T12:00:00Z',
                    'tags': ['tag3'], 'topicTitle': 'Topic 2',
                    'mediaAsset': {'type': 'VIDEO', 'imageUrl': '/{width}x{height}/img2.jpg',
                                   'videoUrl': [{'url': 'http://www.skynewsarabia.com/web/media/abc/fedcba9876543210fedcba9876543210'}]}}
SNA_ARTICLE_LIST = {'id': 794844, 'headline': 'إحباط تهريب أسلحة لميليشيات الحوثي وصالح بجنوب اليمن',
                    'summary': 'SNA list desc',
                    'mediaAsset': {'type': 'IMAGE'},
                    'inlineItems': [dict(SNA_VIDEO, type='VIDEO'), dict(SNA_VIDEO, id=794903, type='VIDEO'),
                                    {'type': 'IMAGE', 'id': 1}]}

# ---- Epicon ----
EPICON_PAGE = """<html><head>
<meta property="og:description" content="Epicon desc">
<meta property="og:image" content="https://cdn.example.com/epicon/thumb.jpg">
</head><body>
<div class="mylist-icon iconclick" id="12345">fav</div>
<script>setplaytitle="Air Battle of Srinagar"</script>
</body></html>"""
EPICON_AJAX = {'success': True,
               'url': {'video_url': 'https://cdn.example.com/epicon/master.m3u8'},
               'subtitles': [{'file': '//cdn.example.com/epicon/en.vtt', 'lang': 'English'},
                             {'file': 'https://cdn.example.com/epicon/hi.vtt', 'lang': 'Hindi'}]}
EPICON_SERIES_PAGE = """<html><body>
<a ct-tray-url="tv-shows/1-of-something/season-1/ep-1">Ep 1</a>
<a ct-tray-url="tv-shows/1-of-something/season-1/ep-2">Ep 2</a>
</body></html>"""

# ---- Noice ----
def _noice_nextjs(content):
    return ('<html><head></head><body><script id="__NEXT_DATA__" type="application/json">'
            + _j({'props': {'pageProps': {'contentDetails': content}}}) + '</script></body></html>')
NOICE_CONTENT = {'id': '7694bb04-ff0f-40fa-a60b-5b39f29584b2',
                 'title': 'Eps 1. Belajar dari Wishnutama: Kreatif Bukan Followers! (bersama Wishnutama)',
                 'description': 'Noice desc', 'htmlDescription': '<p>HTML desc</p>',
                 'image': 'https://images.noiceid.cc/catalog/content-1668496302560',
                 'createdAt': '2022-11-15T10:00:00Z', 'publishedAt': '2022-11-15T10:00:00Z',
                 'updatedAt': '2022-11-21T10:00:00Z', 'duration': 3567,
                 'genres': [{'name': 'Bisnis dan Keuangan'}],
                 'seasonName': 'Season 1', 'seasonNumber': 1,
                 'catalog': {'title': 'Noice Space Talks', 'id': '9dab1024-5b92-4265-ae1c-63da87359832'},
                 'catalogId': '9dab1024-5b92-4265-ae1c-63da87359832',
                 'rawContentUrl': 'https://cdn.example.com/noice/audio.mp3',
                 'meta': {'aggregations': {'likes': 100, 'dislikes': 2, 'comments': 5, 'followers': 1000}}}
NOICE_CONTENT_M3U8 = dict(NOICE_CONTENT, rawContentUrl='https://cdn.example.com/noice/master.m3u8')
NOICE_CONTENT_URL = {k: v for k, v in NOICE_CONTENT.items() if k != 'rawContentUrl'}
NOICE_CONTENT_URL['url'] = 'https://cdn.example.com/noice/audio2.mp3'

# ---- Fptplay ----
FPT_PAGE = """<html><head>
<meta property="og:title" content="OG FPT title">
<meta property="og:description" content="OG FPT desc">
</head><body>
<h4 class="mb-1 text-2xl text-white">Nhân Duyên Đại Nhân Xin Dừng Bước</h4>
<p title="Tập 1A" class="epi-title active">Tập 1A</p>
<p class="overflow-hidden">FPT desc</p>
</body></html>"""
FPT_PAGE_3 = """<html><head>
<meta property="og:title" content="OG FPT title 3">
<meta property="og:description" content="OG FPT desc 3">
</head><body>
<h4 class="mb-1 text-2xl text-white">Má Tôi Là Đại Gia</h4>
<p title="Tập 3" class="epi-title active">Tập 3</p>
<p class="overflow-hidden">FPT desc 3</p>
</body></html>"""
FPT_PAGE_NOTITLE = """<html><head>
<meta property="og:title" content="OG FPT title 2">
<meta property="og:description" content="OG FPT desc 2">
</head><body>
<p class="overflow-hidden">FPT desc 2</p>
</body></html>"""
FPT_API = {'data': {'url': 'https://cdn.example.com/fpt/master.m3u8'}}

# ---- LiTV ----
def _litv_nextjs(page_props):
    return ('<html><head></head><body><script id="__NEXT_DATA__" type="application/json">'
            + _j({'props': {'pageProps': page_props}}) + '</script></body></html>')
LITV_PROGRAM = {'content_id': 'VOD00041610', 'series_id': 'S1', 'content_type': 'drama',
                'title': '花千骨', 'secondary_mark': '第1集', 'description': 'LiTV desc',
                'picture': 'litv/thumb.jpg',
                'genres': [{'name': '奇幻'}, {'name': '愛情'}], 'episode': 1,
                'assets': [{'asset_id': 'A123'}]}
LITV_SERIES_TREE = {'content_id': 'VOD00041606', 'title': '花千骨',
                    'seasons': [{'episodes': [{'content_id': 'VOD00041610'},
                                              {'content_id': 'VOD00041611'}]}]}
LITV_PROGRAM_LIVE = {'content_id': 'LIVE001', 'series_id': '', 'content_type': 'live',
                     'title': 'Live Channel', 'description': 'Live desc',
                     'picture': 'litv/live.jpg', 'genres': [], 'episode': 0}
LITV_API = {'result': {'AssetURLs': ['https://cdn.example.com/litv/master.m3u8']}}

# ---- Nest ----
NEST_CAMERAS = {'items': [{'uuid': 'uuid-123', 'live_stream_host': 'stream.example.com',
                           'nexus_api_nest_domain_host': 'thumb.example.com',
                           'title': 'Outside Front', 'name': 'Outside', 'where': 'Los Angeles',
                           'description': 'Nest desc', 'timezone': 'America/Los_Angeles',
                           'is_public': True}]}
NEST_CLIP = {'items': [{'title': 'Shootout at Veterans Boulevard at Fleur De Lis Drive',
                        'thumbnail_url': 'https://clips.dropcam.com/34e0432adc3c46a98529443d8ad5aa76.jpg',
                        'download_url': 'https://clips.dropcam.com/34e0432adc3c46a98529443d8ad5aa76.mp4',
                        'start_time': 1692262897.191}]}

MTV_ACCESS = {'applicationAccessToken': _jwt(
    {'exp': int(time.time()) + 3600, 'accessMethods': ['x']}),
    'deviceRefreshToken': _jwt({'exp': int(time.time()) + 7200})}
MTV_MEDIA = {'mediaToken': _jwt({'exp': int(time.time()) + 3600})}

# ---- Mirrativ ----
MIRRATIV_PAGE = ('<html><head><meta property="og:title" content="Mirrativ live title">'
                 '<title>Mirrativ live title - Mirrativ</title></head><body></body></html>')
MIRRATIV_PAGE_ARCHIVE = ('<html><head><title>Archive title - Mirrativ</title></head>'
                         '<body></body></html>')
MIRRATIV_LIVE = {'status': {}, 'is_live': True, 'is_archive': False,
                 'archive_url_hls': None,
                 'streaming_url_hls': 'https://cdn.example.com/mirrativ/master.m3u8',
                 'title': 'API live title', 'description': 'Mirrativ desc',
                 'image_url': 'https://cdn.example.com/mirrativ/thumb.jpg',
                 'owner': {'name': 'Test User', 'user_id': '118572165'},
                 'started_at': 1646229192, 'created_at': 1646229167,
                 'ended_at': None, 'total_viewer_num': 1241}
MIRRATIV_ARCHIVE = dict(MIRRATIV_LIVE, is_live=False, is_archive=True,
                        archive_url_hls='https://cdn.example.com/mirrativ/master.m3u8',
                        streaming_url_hls=None, started_at=1646229000,
                        ended_at=1646232600, title='Archive title')
MIRRATIV_USER_PROFILE = {'name': 'Test User', 'description': 'User desc'}
MIRRATIV_HISTORY_P1 = {'lives': [
    {'live_id': 'LIVEARCH1', 'title': 'Archive 1', 'is_archive': True, 'is_live': False},
    {'live_id': 'LIVELIVE1', 'title': 'Live 1', 'is_archive': False, 'is_live': True},
    {'live_id': 'LIVEGONE1', 'title': 'Gone 1', 'is_archive': False, 'is_live': False},
], 'next_page': 2}
MIRRATIV_HISTORY_P2 = {'lives': [
    {'live_id': 'LIVEARCH2', 'title': 'Archive 2', 'is_archive': True, 'is_live': False},
], 'next_page': None}
MIRRATIV_ERROR = {'status': {'error': 'Live not found'}}

# ---- HiDive ----
HIDIVE_SETTINGS = {
    'restrictionReason': 'None',
    'renditions': {
        'en_1080p_HD': {'bitrates': {'hls': 'https://cdn.example.com/hidive/master.m3u8'},
                        'ccFiles': [[0, 'English', 'https://cdn.example.com/hidive/en.vtt'],
                                    [1, 'English SDH', 'https://cdn.example.com/hidive/en-sdh.vtt']]},
        'en_720p_HD': {'bitrates': {'hls': 'https://cdn.example.com/hidive/master.m3u8'}},
        'ja_1080p_HD': {'bitrates': {'hls': 'https://cdn.example.com/hidive/master2.m3u8'}},
    },
}
HIDIVE_SETTINGS_GEO = {'restrictionReason': 'RegionRestricted', 'renditions': {}}
HIDIVE_SETTINGS_ERR = {'restrictionReason': 'SomeReason', 'renditions': {}}

# ---- NZHerald ----
NZH_PAGE_EMBED = ('<html><body><iframe src="http://players.brightcove.net/1308227299001/'
                  'S1BXZn8t_default/index.html?videoId=6261791733001"></iframe></body></html>')
NZH_PAGE_EMBEDURL = ('<html><body><script>var x = {"embedUrl": '
                     '"http://players.brightcove.net/1308227299001/S1BXZn8t_default/'
                     'index.html?videoId=6261791733002"};</script></body></html>')
NZH_PAGE_FUSION_VIDEO = ('<html><body><script>Fusion.globalContent = '
                         '{"video": {"brightcoveId": "6312191736112"}};</script></body></html>')
NZH_PAGE_FUSION_CUSTOM = ('<html><body><script>Fusion.globalContent = '
                          '{"customVideo": {"embed": {"id": "CUST123"}}};</script></body></html>')
NZH_PAGE_FUSION_NOVIDEO = ('<html><body><script>Fusion.globalContent = '
                           '{"customVideo": {"embed": {"id": "CUST999"}}};</script></body></html>')
NZH_API_CUSTOM = {'brightcoveId': '6315123873112'}

# ---- Gaia ----
GAIA_PATHINFO = {'id': 12345}
GAIA_NODE = {
    'title': 'Connecting with Universal Consciousness',
    'created': 1447707266,
    'feature': {'nid': 89356, 'duration': 936},
    'preview': {'nid': 89351, 'duration': 53},
    'fields': {
        'body': [{'value': 'Gaia desc'}],
        'teaser': [{'value': 'Gaia teaser'}],
        'season': [{'value': '2'}],
        'series_nid': [{'nid': '777'}],
        'episode': [{'value': '5'}],
    },
    'fivestar': {'up_count': {'value': 10}, 'down_count': {'value': 3}},
    'comment_count': 7,
    'series': {'title': 'Gaia Series'},
}
GAIA_MEDIA = {'mediaUrls': {'bcHLS': 'https://cdn.example.com/gaia/master.m3u8'},
              'textTracks': {'captions': {'en': 'https://cdn.example.com/gaia/en.vtt'},
                             'subtitles': {'es': 'https://cdn.example.com/gaia/es.vtt'}}}
GAIA_PATHINFO_TEASER = {'id': 12346}
GAIA_NODE_TEASER = {'title': 'Teaser Video', 'created': 1447707300,
                    'feature': {'nid': 89360, 'duration': 120},
                    'fields': {'teaser': [{'value': 'Teaser only desc'}]},
                    'comment_count': 0}
GAIA_MEDIA_TEASER = {'mediaUrls': {'bcHLS': 'https://cdn.example.com/gaia/master.m3u8'},
                     'textTracks': {}}

# ---- Mojevideo ----
MOJE_PAGE = '''<html><head>
<meta property="og:title" content="Chlapci dobetónovali sme, máme hotovo!">
<meta property="og:description" content="Moje desc">
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "Chlapci dobetónovali sme, máme hotovo!", "description": "Moje desc", "thumbnailUrl": "https://fs5.mojevideo.sk/imgfb/250236.jpg", "duration": "PT21S", "uploadDate": "2023-09-19T12:00:00Z", "author": {"@type": "Person", "name": "Moje User"}, "interactionStatistic": [{"@type": "InteractionCounter", "interactionType": "https://schema.org/LikeAction", "userInteractionCount": "123"}, {"@type": "InteractionCounter", "interactionType": "https://schema.org/DislikeAction", "userInteractionCount": "4"}, {"@type": "InteractionCounter", "interactionType": "https://schema.org/WatchAction", "userInteractionCount": "5678"}, {"@type": "InteractionCounter", "interactionType": "https://schema.org/CommentAction", "userInteractionCount": "9"}]}</script>
</head><body><script>
var vId = 123456;
var vEx = "1699999999";
var vHash = ['hash1', 'hash2', 'hash3', 'hash4', 'hash5'];
</script></body></html>'''
MOJE_PAGE_HEX = '''<html><head>
<meta property="og:title" content="BAND-MAID - onset (Instrumental) Live - Zepp Tokyo (Full HD)">
<meta property="og:description" content="Band desc">
</head><body><script>
var vEx = "1699999999";
var vHash = ['h1', 'h2'];
</script></body></html>'''

# ---- EroProfile ----
ERO_PAGE = '''<html><head><title>sexy babe softcore - EroProfile</title></head><body>
<h1>sexy babe softcore</h1>
<script>glbUpdViews('','3733775');</script>
<video poster="https://cdn.example.com/ero/thumb.jpg" controls>
<source src="https://cdn.example.com/ero/video.m4v" type="video/mp4">
</video>
</body></html>'''
ERO_PAGE_LOGIN = '''<html><body><p>You must be logged in to view this video.</p></body></html>'''
ERO_ALBUM_P1 = '''<html><head><title>Album: BBW 2 - EroProfile</title></head><body>
<a href="/m/videos/view/video-one">Video One</a>
<a href="/m/videos/view/video-two">Video Two</a>
<a href="/m/videos/album/BBW-2-893?pnum=2">2</a>
<a href="/m/videos/album/BBW-2-893?pnum=3">3</a>
</body></html>'''
ERO_ALBUM_P2 = '''<html><body>
<a href="/m/videos/view/video-three">Video Three</a>
<a href="/m/videos/album/BBW-2-893?pnum=2">2</a>
<a href="/m/videos/album/BBW-2-893?pnum=3">3</a>
</body></html>'''
ERO_ALBUM_P3 = '''<html><body>
<a href="/m/videos/view/video-four">Video Four</a>
<a href="/m/videos/album/BBW-2-893?pnum=2">2</a>
<a href="/m/videos/album/BBW-2-893?pnum=3">3</a>
</body></html>'''

# ---- StreamCZ ----
STREAM_GQL = {'data': {'episode': {
    'id': '57953890', 'spl': 'https://cdn.example.com/stream/abc/', 'urlName': '57953890',
    'name': 'Bůh', 'perex': 'Stream desc', 'duration': 1369.6, 'views': 12345}}}
STREAM_GQL2 = {'data': {'episode': {
    'id': '64087937', 'spl': 'https://cdn.example.com/stream/def/', 'urlName': '64087937',
    'name': 'Kdo to mluví?', 'perex': 'Stream desc 2', 'duration': 50.2, 'views': 999}}}
STREAM_SPL = {'data': {
    'http_stream': {'qualities': {
        '360p': {'url': 'https://cdn.example.com/stream/360p.ts', 'bandwidth': 800000,
                 'duration': 1369600, 'resolution': [640, 360], 'codec': 'avc1.4d401e,mp4a.40.2'}}},
    'mp4': {'720p': {'url': 'videos/720p.mp4', 'bandwidth': 2500000, 'duration': 1369600,
                     'resolution': [1280, 720], 'codec': 'avc1.64001f,mp4a.40.2'}},
    'subtitles': {'en': {'language': 'en', 'urls': {'srt': 'subtitles/en.srt'}}}}}
STREAM_SPL_REDIRECT = {'Location': 'https://cdn.example.com/stream/def/spl2,3b'}

# ---- NHL ----
def _nhl_video(video_id='43663503', title='Anisimov cleans up mess'):
    return {'type': 'video', 'id': int(video_id), 'title': title, 'description': 'NHL desc',
            'date': '2016-04-22T01:30:00Z', 'duration': 'PT2M30S',
            'playbacks': [
                {'name': 'http-720p', 'url': 'https://cdn.example.com/nhl/video_2500k.mp4',
                 'width': 1280, 'height': 720},
                {'name': 'hls', 'url': 'https://cdn.example.com/nhl/master.m3u8'}],
            'image': {'cuts': {
                'a': {'src': 'https://cdn.example.com/nhl/thumb1.jpg', 'width': 640, 'height': 360},
                'b': {'src': 'https://cdn.example.com/nhl/thumb2.jpg', 'width': 1280, 'height': 720}}}}
NHL_VIDEO = _nhl_video()
NHL_ARTICLE = {'type': 'article', 'id': 278258934, 'title': 'Article title',
               'media': {'video': _nhl_video('40784403', 'Wideman suspended by NHL')}}
NHL_VIDEOS = {'type': 'article', 'id': 278258935, 'title': 'Videos article',
              'media': {'videos': [_nhl_video('40784404', 'First video'),
                                   _nhl_video('40784405', 'Second video')]}}
NHL_WCH = _nhl_video('44983703', 'WCH video')

# ---- Rule34Video ----
R34_PAGE = '''<html><head><title>Shot It-(mmd hmv)</title>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "JSON-LD title", "description": "https://discord.gg/aBqPrHSHvv", "thumbnailUrl": "https://rule34video.com/contents/videos_screenshots/3065000/3065157/preview.jpg", "duration": "PT5M47S", "uploadDate": "2021-12-19T00:00:00Z", "author": {"@type": "Person", "name": "Sweet HMV"}, "interactionStatistic": [{"@type": "InteractionCounter", "interactionType": "https://schema.org/WatchAction", "userInteractionCount": "12345"}, {"@type": "InteractionCounter", "interactionType": "https://schema.org/LikeAction", "userInteractionCount": "678"}]}</script>
</head><body>
<a href="https://cdn.rule34video.com/videos/3065157/3065157-720p.mp4?download=true&x=1" class="dl">MP4 720p</a>
<a href="https://cdn.rule34video.com/videos/3065157/3065157-360p.mp4?download=true&x=1" class="dl">MP4 360p</a>
<script>var preview_url: 'https://rule34video.com/contents/videos_screenshots/3065000/3065157/preview.jpg';</script>
<div><i class="icon-clock"></i> <span>5:47</span></div>
<div><i class="icon-eye"></i> <span>12 345</span></div>
<div class="voters count">678</div>
<a href="#tab_comments">Comments (42)</a>
<div class="col"><div class="label">Categories:</div><div class="item">3D</div><div class="item">MMD</div><div class="item">iwara</div></div>
<div class="col"><div class="label">Artist:</div><div class="item">WildeerStudio</div></div>
<div class="col"><div class="label">Uploaded By:</div><a class="name" href="https://rule34video.com/members/22119/">Sweet HMV</a></div>
<a class="tag_item" href="https://rule34video.com/tags/123/">mmd</a>
<a class="tag_item" href="https://rule34video.com/tags/456/">hmv</a>
</body></html>'''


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
    # MTV services
    if url.startswith('https://www.cc.com/video-clips/abc123'):
        return FakeResponse(_j(MTV_PAGE), url)
    if url.startswith('https://www.cc.com/video-clips/auth99'):
        return FakeResponse(_j(MTV_PAGE_AUTH), url)
    if url.startswith('https://www.vh1.com/video-clips/def456'):
        return FakeResponse(_j(MTV_PAGE), url)
    if url.startswith('https://www.nick.com/episodes/ghi789'):
        return FakeResponse(_j(MTV_PAGE), url)
    if url.startswith('https://southpark.cc.com/video-clips/d7wr06'):
        return FakeResponse(_j(MTV_PAGE), url)
    if url.startswith('https://southpark.cc.com/es/episodios/er4a32'):
        return FakeResponse(_j(MTV_PAGE), url)
    if url.startswith('https://www.southpark.de/en/video-clips/ct46op'):
        return FakeResponse(_j(MTV_PAGE), url)
    if url.startswith('https://www.southpark.lat/en/video-clips/ct46op'):
        return FakeResponse(_j(MTV_PAGE), url)
    if url.startswith('https://www.southparkstudios.nu/episodes/y3uvvc'):
        return FakeResponse(_j(MTV_PAGE), url)
    if url.startswith('https://www.southparkstudios.com.br/video-clips/3vifo0'):
        return FakeResponse(_j(MTV_PAGE), url)
    if url.startswith('https://www.southparkstudios.co.uk/video-clips/8kabfr'):
        return FakeResponse(_j(MTV_PAGE), url)
    if url.startswith('https://api.mtvnservices.com/video/cc123'):
        return FakeResponse(_j(MTV_SERVICE_HLS), url)
    if url.startswith('https://api.mtvnservices.com/video/dash1'):
        return FakeResponse(_j(MTV_SERVICE_DASH), url)
    if url.startswith('https://auth.mtvnservices.com/accessToken'):
        return FakeResponse(_j(MTV_ACCESS), url)
    if url.startswith('https://auth.mtvnservices.com/mediaToken'):
        return FakeResponse(_j(MTV_MEDIA), url)
    if url.startswith('https://cdn.example.com/mtv/master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/mtv/manifest.mpd'):
        return FakeResponse(MPD, url)
    # OnDemandChina
    if url.startswith('https://www.ondemandchina.com/en/watch/together-against-covid-19/ep-1'):
        return FakeResponse(ODC_PAGE, url)
    if url.startswith('https://odc-graphql.odkmedia.io/graphql'):
        return FakeResponse(_j({'data': {'episode': ODC_EPISODE}}), url)
    if url.startswith('https://odkmedia.io/odc/api/v2/playback/264394/'):
        return FakeResponse(_j(ODC_PLAYBACK), url)
    if url.startswith('https://cdn.example.com/odc/master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    # PokerGo
    if url.startswith('https://api.pokergo.com/v2/properties/1dfb3940-7d53-4980-b0b0-f28b369a000d/videos/2a70ec4e'):
        return FakeResponse(_j(POKERGO_VIDEO), url)
    if url.startswith('https://api.pokergo.com/v2/properties/1dfb3940-7d53-4980-b0b0-f28b369a000d/collections/19ffe481'):
        return FakeResponse(_j(POKERGO_COLLECTION), url)
    # CBSSports
    if url.startswith('https://www.cbssports.com/api/content/video/'):
        if '4f1265cb' in url:
            return FakeResponse(_j(CBS_VIDEO_247), url)
        return FakeResponse(_j(CBS_VIDEO), url)
    if url.startswith('https://www.cbssports.com/college-football/video/cover-3'):
        return FakeResponse(CBS_PAGE, url)
    if url.startswith('https://247sports.com/Video/2021-QB-Jake-Garcia'):
        return FakeResponse(CBS_PAGE_247, url)
    if url.startswith('https://cdn.example.com/cbs/master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    # R7
    if url.startswith('http://player-api.r7.com/video/i/54e7050b0cf2ff57e0279389'):
        return FakeResponse(_j(R7_VIDEO), url)
    if url.startswith('http://player-api.r7.com/video/i/54e7050b0cf2ff57e027938a'):
        return FakeResponse(_j(R7_VIDEO_MEDIA), url)
    if url.startswith('http://tv.r7.com/record-play/balanco-geral/videos/'):
        return FakeResponse(R7_ARTICLE_PAGE, url)
    if url.startswith('https://cdn.example.com/r7/master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/r7/media.m3u8'):
        return FakeResponse(M3U8_MEDIA, url)
    # Laracasts
    if url.startswith('https://laracasts.com/series/30-days-to-learn-laravel-11/episodes/1'):
        return FakeResponse(LARACASTS_EP_PAGE, url)
    if url.startswith('https://laracasts.com/series/30-days-to-learn-laravel-11'):
        return FakeResponse(LARACASTS_SERIES_PAGE, url)
    # Joj
    if url.startswith('https://media.joj.sk/embed/a388ec4c-6019-4a4a-9312-b1bee194e932'):
        return FakeResponse(JOJ_PAGE, url)
    if url.startswith('https://media.joj.sk/embed/b388ec4c-6019-4a4a-9312-b1bee194e933'):
        return FakeResponse(JOJ_PAGE_XML, url)
    if url.startswith('https://media.joj.sk/services/Video.php?clip=b388ec4c'):
        return FakeResponse(JOJ_XML, url)
    # NOSNL
    if url.startswith('https://nos.nl/artikel/2440409-'):
        return FakeResponse(_nosnl_nextjs(NOSNL_DATA_2), url)
    if url.startswith('https://nos.nl/video/2452718-'):
        return FakeResponse(_nosnl_nextjs(NOSNL_DATA_VIDEO), url)
    if url.startswith('https://nos.nl/artikel/2440789-'):
        return FakeResponse(_nosnl_nextjs(NOSNL_DATA_AUDIO), url)
    if url.startswith('https://cdn.example.com/nosnl/master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    # SkyNewsArabia
    if url.startswith('http://api.skynewsarabia.com/web/rest/v2/video/794902.json'):
        return FakeResponse(_j(SNA_VIDEO), url)
    if url.startswith('http://api.skynewsarabia.com/web/rest/v2/article/794549.json'):
        return FakeResponse(_j(SNA_ARTICLE_VIDEO), url)
    if url.startswith('http://api.skynewsarabia.com/web/rest/v2/article/794844.json'):
        return FakeResponse(_j(SNA_ARTICLE_LIST), url)
    # Epicon
    if url.startswith('https://www.epicon.in/documentaries/air-battle-of-srinagar'):
        return FakeResponse(EPICON_PAGE, url)
    if url.startswith('https://www.epicon.in/ajaxplayer/'):
        return FakeResponse(_j(EPICON_AJAX), url)
    if url.startswith('https://www.epicon.in/tv-shows/1-of-something'):
        return FakeResponse(EPICON_SERIES_PAGE, url)
    if url.startswith('https://cdn.example.com/epicon/master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    # Noice
    if url.startswith('https://open.noice.id/content/7694bb04'):
        return FakeResponse(_noice_nextjs(NOICE_CONTENT), url)
    if url.startswith('https://open.noice.id/content/8694bb04'):
        return FakeResponse(_noice_nextjs(NOICE_CONTENT_M3U8), url)
    if url.startswith('https://open.noice.id/content/9694bb04'):
        return FakeResponse(_noice_nextjs(NOICE_CONTENT_URL), url)
    if url.startswith('https://cdn.example.com/noice/master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    # Fptplay
    if url.startswith('https://fptplay.vn/xem-video/nhan-duyen-dai-nhan-xin-dung-buoc-621a123016f369ebbde55945'):
        return FakeResponse(FPT_PAGE, url)
    if url.startswith('https://fptplay.vn/xem-video/ma-toi-la-dai-gia-61f3aa8a6b3b1d2e73c60eb5/tap-3'):
        return FakeResponse(FPT_PAGE_3, url)
    if url.startswith('https://fptplay.vn/xem-video/no-title-61f3aa8a6b3b1d2e73c60ec/tap-4'):
        return FakeResponse(FPT_PAGE_NOTITLE, url)
    if url.startswith('https://api.fptplay.net/api/v6.2_w/stream/vod/'):
        return FakeResponse(_j(FPT_API), url)
    if url.startswith('https://cdn.example.com/fpt/master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    # LiTV
    if url.startswith('https://www.litv.tv/drama/watch/VOD00041610'):
        return FakeResponse(_litv_nextjs({'programInformation': LITV_PROGRAM}), url)
    if url.startswith('https://www.litv.tv/drama/watch/VOD00041606'):
        return FakeResponse(_litv_nextjs({'programInformation': LITV_PROGRAM,
                                          'seriesTree': LITV_SERIES_TREE}), url)
    if url.startswith('https://www.litv.tv/live/watch/LIVE001'):
        return FakeResponse(_litv_nextjs({'programInformation': LITV_PROGRAM_LIVE}), url)
    if url.startswith('https://www.litv.tv/api/get-urls-no-auth'):
        return FakeResponse(_j(LITV_API), url)
    if url.startswith('https://cdn.example.com/litv/master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    # Nest
    if url.startswith('https://video.nest.com/api/dropcam/cameras.get_by_public_token'):
        return FakeResponse(_j(NEST_CAMERAS), url)
    if url.startswith('https://video.nest.com/api/dropcam/videos.get_by_filename'):
        return FakeResponse(_j(NEST_CLIP), url)
    if url.startswith('https://stream.example.com/nexus_aac/uuid-123/playlist.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    # Mirrativ
    if url.startswith('https://www.mirrativ.com/live/UQomuS7EMgHoxRHjEhNiHw'):
        return FakeResponse(MIRRATIV_PAGE, url)
    if url.startswith('https://www.mirrativ.com/live/POxyuG1KmW2982lqlDTuPw'):
        return FakeResponse(MIRRATIV_PAGE_ARCHIVE, url)
    if url.startswith('https://www.mirrativ.com/live/ERRLIVE123'):
        return FakeResponse(MIRRATIV_PAGE, url)
    if url.startswith('https://www.mirrativ.com/api/live/live?live_id=ERRLIVE123'):
        return FakeResponse(_j(MIRRATIV_ERROR), url)
    if url.startswith('https://www.mirrativ.com/api/live/live?live_id=UQomuS7EMgHoxRHjEhNiHw'):
        return FakeResponse(_j(MIRRATIV_LIVE), url)
    if url.startswith('https://www.mirrativ.com/api/live/live?live_id=POxyuG1KmW2982lqlDTuPw'):
        return FakeResponse(_j(MIRRATIV_ARCHIVE), url)
    if url.startswith('https://www.mirrativ.com/api/user/profile?user_id=110943130'):
        return FakeResponse(_j(MIRRATIV_USER_PROFILE), url)
    if url.startswith('https://www.mirrativ.com/api/live/live_history?user_id=110943130&page=1'):
        return FakeResponse(_j(MIRRATIV_HISTORY_P1), url)
    if url.startswith('https://www.mirrativ.com/api/live/live_history?user_id=110943130&page=2'):
        return FakeResponse(_j(MIRRATIV_HISTORY_P2), url)
    if url.startswith('https://cdn.example.com/mirrativ/master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    # HiDive
    if url.startswith('https://www.hidive.com/play/settings'):
        if 'geo-show' in body:
            return FakeResponse(_j(HIDIVE_SETTINGS_GEO), url)
        if 'err-show' in body:
            return FakeResponse(_j(HIDIVE_SETTINGS_ERR), url)
        return FakeResponse(_j(HIDIVE_SETTINGS), url)
    if url.startswith('https://cdn.example.com/hidive/master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/hidive/master2.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    # NZHerald
    if url.startswith('https://www.nzherald.co.nz/travel/pencarrow-coastal-trail/HDVTPJEPP46HJ2UEMK4EGD2DFI/'):
        return FakeResponse(NZH_PAGE_EMBED, url)
    if url.startswith('https://www.nzherald.co.nz/travel/other-trail/HDVTPJEPP46HJ2UEMK4EGD2DFJ/'):
        return FakeResponse(NZH_PAGE_EMBEDURL, url)
    if url.startswith('https://www.nzherald.co.nz/nz/queen-elizabeth-death-nz-public-holiday-announced-for-september-26/CEOPBSXO2JDCLNK3H7E3BIE2FA/'):
        return FakeResponse(NZH_PAGE_FUSION_VIDEO, url)
    if url.startswith('https://www.nzherald.co.nz/nz/politics/reserve-bank-rejects-political-criticisms-stands-by-review/2JO5Q4WLZRCBBNWTLACZMOP4RA/'):
        return FakeResponse(NZH_PAGE_FUSION_CUSTOM, url)
    if url.startswith('https://www.nzherald.co.nz/nz/no-video-here/AAAAAAAAAAAAAAAAAAAAAAAA/'):
        return FakeResponse(NZH_PAGE_FUSION_NOVIDEO, url)
    if url.startswith('https://www.nzherald.co.nz/pf/api/v3/content/fetch/full-content-by-id'):
        if 'CUST999' in url:
            return FakeResponse(_j({}), url)
        return FakeResponse(_j(NZH_API_CUSTOM), url)
    # Gaia
    if url.startswith('https://brooklyn.gaia.com/pathinfo?path=video%2Fconnecting-universal-consciousness'):
        return FakeResponse(_j(GAIA_PATHINFO), url)
    if url.startswith('https://brooklyn.gaia.com/pathinfo?path=video%2Fteaser-video'):
        return FakeResponse(_j(GAIA_PATHINFO_TEASER), url)
    if url.startswith('https://brooklyn.gaia.com/node/12345'):
        return FakeResponse(_j(GAIA_NODE), url)
    if url.startswith('https://brooklyn.gaia.com/node/12346'):
        return FakeResponse(_j(GAIA_NODE_TEASER), url)
    if url.startswith('https://brooklyn.gaia.com/media/89356'):
        return FakeResponse(_j(GAIA_MEDIA), url)
    if url.startswith('https://brooklyn.gaia.com/media/89351'):
        return FakeResponse(_j(GAIA_MEDIA), url)
    if url.startswith('https://brooklyn.gaia.com/media/89360'):
        return FakeResponse(_j(GAIA_MEDIA_TEASER), url)
    if url.startswith('https://cdn.example.com/gaia/master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    # Mojevideo
    if url.startswith('https://www.mojevideo.sk/video/3d17c/chlapci_dobetonovali_sme_mame_hotovo.html'):
        return FakeResponse(MOJE_PAGE, url)
    if url.startswith('https://www.mojevideo.sk/video/2feb2/band_maid_onset_'):
        return FakeResponse(MOJE_PAGE_HEX, url)
    # EroProfile
    if url.startswith('http://www.eroprofile.com/m/videos/view/sexy-babe-softcore'):
        return FakeResponse(ERO_PAGE, url)
    if url.startswith('http://www.eroprofile.com/m/videos/view/login-required-video'):
        return FakeResponse(ERO_PAGE_LOGIN, url)
    if url.startswith('https://www.eroprofile.com/m/videos/album/BBW-2-893?pnum=2'):
        return FakeResponse(ERO_ALBUM_P2, url)
    if url.startswith('https://www.eroprofile.com/m/videos/album/BBW-2-893?pnum=3'):
        return FakeResponse(ERO_ALBUM_P3, url)
    if url.startswith('https://www.eroprofile.com/m/videos/album/BBW-2-893'):
        return FakeResponse(ERO_ALBUM_P1, url)
    # StreamCZ
    if url.startswith('https://www.televizeseznam.cz/api/graphql'):
        if '64087937' in body:
            return FakeResponse(_j(STREAM_GQL2), url)
        return FakeResponse(_j(STREAM_GQL), url)
    if url.startswith('https://cdn.example.com/stream/abc/spl2,3'):
        return FakeResponse(_j(STREAM_SPL), url)
    if url.startswith('https://cdn.example.com/stream/def/spl2,3b'):
        return FakeResponse(_j(STREAM_SPL), url)
    if url.startswith('https://cdn.example.com/stream/def/spl2,3'):
        return FakeResponse(_j(STREAM_SPL_REDIRECT), url)
    # NHL
    if url.startswith('https://nhl.bamcontent.com/nhl/id/v1/43663503/details/web-v1.json'):
        return FakeResponse(_j(NHL_VIDEO), url)
    if url.startswith('https://nhl.bamcontent.com/nhl/id/v1/278258934/details/web-v1.json'):
        return FakeResponse(_j(NHL_ARTICLE), url)
    if url.startswith('https://nhl.bamcontent.com/nhl/id/v1/278258935/details/web-v1.json'):
        return FakeResponse(_j(NHL_VIDEOS), url)
    if url.startswith('https://nhl.bamcontent.com/wch/id/v1/44983703/details/web-v1.json'):
        return FakeResponse(_j(NHL_WCH), url)
    if url.startswith('https://cdn.example.com/nhl/master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    # Rule34Video
    if url.startswith('https://rule34video.com/video/3065157/shot-it-mmd-hmv/'):
        return FakeResponse(R34_PAGE, url)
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
    from yt_dlp.extractor.comedycentral import ComedyCentralIE
    from yt_dlp.extractor.vh1 import VH1IE
    from yt_dlp.extractor.nick import NickIE
    from yt_dlp.extractor.southpark import (
        SouthParkIE, SouthParkEsIE, SouthParkDeIE, SouthParkLatIE,
        SouthParkDkIE, SouthParkComBrIE, SouthParkCoUkIE)
    from yt_dlp.extractor.odkmedia import OnDemandChinaEpisodeIE
    from yt_dlp.extractor.pokergo import PokerGoIE, PokerGoCollectionIE
    from yt_dlp.extractor.cbssports import CBSSportsEmbedIE, CBSSportsIE, TwentyFourSevenSportsIE
    from yt_dlp.extractor.r7 import R7IE, R7ArticleIE
    from yt_dlp.extractor.laracasts import LaracastsIE, LaracastsPlaylistIE
    from yt_dlp.extractor.joj import JojIE
    from yt_dlp.extractor.nosnl import NOSNLArticleIE
    from yt_dlp.extractor.skynewsarabia import SkyNewsArabiaIE, SkyNewsArabiaArticleIE
    from yt_dlp.extractor.epicon import EpiconIE, EpiconSeriesIE
    from yt_dlp.extractor.noice import NoicePodcastIE
    from yt_dlp.extractor.fptplay import FptplayIE
    from yt_dlp.extractor.litv import LiTVIE
    from yt_dlp.extractor.nest import NestIE, NestClipIE
    from yt_dlp.extractor.mirrativ import MirrativIE, MirrativUserIE
    from yt_dlp.extractor.hidive import HiDiveIE
    from yt_dlp.extractor.nzherald import NZHeraldIE
    from yt_dlp.extractor.gaia import GaiaIE
    from yt_dlp.extractor.mojevideo import MojevideoIE
    from yt_dlp.extractor.eroprofile import EroProfileIE, EroProfileAlbumIE
    from yt_dlp.extractor.streamcz import StreamCZIE
    from yt_dlp.extractor.nhl import NHLIE
    from yt_dlp.extractor.rule34video import Rule34VideoIE
    return {
        'comedycentral': (ComedyCentralIE, 'https://www.cc.com/video-clips/abc123'),
        'comedycentral_auth': (ComedyCentralIE, 'https://www.cc.com/video-clips/auth99'),
        'vh1': (VH1IE, 'https://www.vh1.com/video-clips/def456'),
        'nick': (NickIE, 'https://www.nick.com/episodes/ghi789'),
        'southpark': (SouthParkIE, 'https://southpark.cc.com/video-clips/d7wr06/south-park-you-all-agreed-to-counseling'),
        'southpark_es': (SouthParkEsIE, 'https://southpark.cc.com/es/episodios/er4a32/south-park-aumento-de-peso-4000-temporada-1-ep-2'),
        'southpark_de': (SouthParkDeIE, 'https://www.southpark.de/en/video-clips/ct46op/south-park-tooth-fairy-cartman'),
        'southpark_lat': (SouthParkLatIE, 'https://www.southpark.lat/en/video-clips/ct46op/south-park-tooth-fairy-cartman'),
        'southpark_dk': (SouthParkDkIE, 'https://www.southparkstudios.nu/episodes/y3uvvc/south-park-grounded-vindaloop-season-18-ep-7'),
        'southpark_br': (SouthParkComBrIE, 'https://www.southparkstudios.com.br/video-clips/3vifo0/south-park-welcome-to-mar-a-lago7'),
        'southpark_uk': (SouthParkCoUkIE, 'https://www.southparkstudios.co.uk/video-clips/8kabfr/south-park-respectclydesauthority'),
        'odc': (OnDemandChinaEpisodeIE, 'https://www.ondemandchina.com/en/watch/together-against-covid-19/ep-1'),
        'pokergo': (PokerGoIE, 'https://www.pokergo.com/videos/2a70ec4e-4a80-414b-97ec-725d9b72a7dc'),
        'pokergo_collection': (PokerGoCollectionIE, 'https://www.pokergo.com/collections/19ffe481-5dae-481a-8869-75cc0e3c4700'),
        'cbssports_embed': (CBSSportsEmbedIE, 'https://www.cbssports.com/player/embed/?args=player_id%3Db56c03a6-231a-4bbe-9c55-af3c8a8e9636%26ids%3Db56c03a6-231a-4bbe-9c55-af3c8a8e9636%26resizable%3D1%26autoplay%3Dtrue%26domain%3Dcbssports.com%26comp_ads_enabled%3Dfalse%26watchAndRead%3D0%26startTime%3D0%26env%3Dprod'),
        'cbssports': (CBSSportsIE, 'https://www.cbssports.com/college-football/video/cover-3-stanford-spring-gleaning/'),
        '247sports': (TwentyFourSevenSportsIE, 'https://247sports.com/Video/2021-QB-Jake-Garcia-senior-highlights-through-five-games-10084854/'),
        'r7': (R7IE, 'http://videos.r7.com/policiais-humilham-suspeito-a-beira-da-morte-morre-com-dignidade-/idmedia/54e7050b0cf2ff57e0279389.html'),
        'r7_media': (R7IE, 'http://videos.r7.com/policiais-humilham-suspeito-a-beira-da-morte-morre-com-dignidade-/idmedia/54e7050b0cf2ff57e027938a.html'),
        'r7_article': (R7ArticleIE, 'http://tv.r7.com/record-play/balanco-geral/videos/policiais-humilham-suspeito-a-beira-da-morte-morre-com-dignidade-16102015'),
        'laracasts': (LaracastsIE, 'https://laracasts.com/series/30-days-to-learn-laravel-11/episodes/1'),
        'laracasts_playlist': (LaracastsPlaylistIE, 'https://laracasts.com/series/30-days-to-learn-laravel-11'),
        'joj': (JojIE, 'https://media.joj.sk/embed/a388ec4c-6019-4a4a-9312-b1bee194e932'),
        'joj_xml': (JojIE, 'https://media.joj.sk/embed/b388ec4c-6019-4a4a-9312-b1bee194e933'),
        'nosnl_2': (NOSNLArticleIE, 'https://nos.nl/artikel/2440409-vannacht-sliepen-weer-enkele-honderden-asielzoekers-in-ter-apel-buiten'),
        'nosnl_video': (NOSNLArticleIE, 'https://nos.nl/video/2452718-xi-en-trudeau-botsen-voor-de-camera-op-g20-top-je-hebt-gelekt'),
        'nosnl_audio': (NOSNLArticleIE, 'https://nos.nl/artikel/2440789-wekdienst-16-8-groningse-acties-tien-jaar-na-zware-aardbeving-femke-bol-in-actie-op-ek-atletiek'),
        'skynewsarabia': (SkyNewsArabiaIE, 'http://www.skynewsarabia.com/web/video/794902/xxx'),
        'skynewsarabia_article': (SkyNewsArabiaArticleIE, 'http://www.skynewsarabia.com/web/article/794549/xxx'),
        'skynewsarabia_article_playlist': (SkyNewsArabiaArticleIE, 'http://www.skynewsarabia.com/web/article/794844/xxx'),
        'epicon': (EpiconIE, 'https://www.epicon.in/documentaries/air-battle-of-srinagar'),
        'epicon_series': (EpiconSeriesIE, 'https://www.epicon.in/tv-shows/1-of-something'),
        'noice': (NoicePodcastIE, 'https://open.noice.id/content/7694bb04-ff0f-40fa-a60b-5b39f29584b2'),
        'noice_m3u8': (NoicePodcastIE, 'https://open.noice.id/content/8694bb04-ff0f-40fa-a60b-5b39f29584b2'),
        'noice_url': (NoicePodcastIE, 'https://open.noice.id/content/9694bb04-ff0f-40fa-a60b-5b39f29584b2'),
        'fptplay': (FptplayIE, 'https://fptplay.vn/xem-video/nhan-duyen-dai-nhan-xin-dung-buoc-621a123016f369ebbde55945'),
        'fptplay_tap3': (FptplayIE, 'https://fptplay.vn/xem-video/ma-toi-la-dai-gia-61f3aa8a6b3b1d2e73c60eb5/tap-3'),
        'fptplay_notitle': (FptplayIE, 'https://fptplay.vn/xem-video/no-title-61f3aa8a6b3b1d2e73c60ec/tap-4'),
        'litv': (LiTVIE, 'https://www.litv.tv/drama/watch/VOD00041610'),
        'litv_playlist': (LiTVIE, 'https://www.litv.tv/drama/watch/VOD00041606'),
        'litv_live': (LiTVIE, 'https://www.litv.tv/live/watch/LIVE001'),
        'nest': (NestIE, 'https://video.nest.com/embedded/live/4fvYdSo8AX?autoplay=0'),
        'nest_clip': (NestClipIE, 'https://video.nest.com/clip/34e0432adc3c46a98529443d8ad5aa76'),
        'mirrativ': (MirrativIE, 'https://mirrativ.com/live/UQomuS7EMgHoxRHjEhNiHw'),
        'mirrativ_archive': (MirrativIE, 'https://mirrativ.com/live/POxyuG1KmW2982lqlDTuPw'),
        'mirrativ_user': (MirrativUserIE, 'https://www.mirrativ.com/user/110943130'),
        'mirrativ_error': (MirrativIE, 'https://mirrativ.com/live/ERRLIVE123'),
        'hidive': (HiDiveIE, 'https://www.hidive.com/stream/the-comic-artist-and-his-assistants/s01e001'),
        'hidive_geo': (HiDiveIE, 'https://www.hidive.com/stream/geo-show/s02e003'),
        'hidive_error': (HiDiveIE, 'https://www.hidive.com/stream/err-show/s01e001'),
        'nzherald_embed': (NZHeraldIE, 'https://www.nzherald.co.nz/travel/pencarrow-coastal-trail/HDVTPJEPP46HJ2UEMK4EGD2DFI/'),
        'nzherald_embedurl': (NZHeraldIE, 'https://www.nzherald.co.nz/travel/other-trail/HDVTPJEPP46HJ2UEMK4EGD2DFJ/'),
        'nzherald_fusion': (NZHeraldIE, 'https://www.nzherald.co.nz/nz/queen-elizabeth-death-nz-public-holiday-announced-for-september-26/CEOPBSXO2JDCLNK3H7E3BIE2FA/'),
        'nzherald_custom': (NZHeraldIE, 'https://www.nzherald.co.nz/nz/politics/reserve-bank-rejects-political-criticisms-stands-by-review/2JO5Q4WLZRCBBNWTLACZMOP4RA/'),
        'nzherald_novideo': (NZHeraldIE, 'https://www.nzherald.co.nz/nz/no-video-here/AAAAAAAAAAAAAAAAAAAAAAAA/'),
        'gaia_feature': (GaiaIE, 'https://www.gaia.com/video/connecting-universal-consciousness?fullplayer=feature'),
        'gaia_preview': (GaiaIE, 'https://www.gaia.com/video/connecting-universal-consciousness?fullplayer=preview'),
        'gaia_teaser': (GaiaIE, 'https://www.gaia.com/video/teaser-video?fullplayer=feature'),
        'mojevideo': (MojevideoIE, 'https://www.mojevideo.sk/video/3d17c/chlapci_dobetonovali_sme_mame_hotovo.html'),
        'mojevideo_hex': (MojevideoIE, 'https://www.mojevideo.sk/video/2feb2/band_maid_onset_(instrumental)_live_zepp_tokyo_(full_hd).html'),
        'eroprofile': (EroProfileIE, 'http://www.eroprofile.com/m/videos/view/sexy-babe-softcore'),
        'eroprofile_login': (EroProfileIE, 'http://www.eroprofile.com/m/videos/view/login-required-video'),
        'eroprofile_album': (EroProfileAlbumIE, 'https://www.eroprofile.com/m/videos/album/BBW-2-893'),
        'streamcz': (StreamCZIE, 'https://www.televizeseznam.cz/video/lajna/buh-57953890'),
        'streamcz_redirect': (StreamCZIE, 'https://www.stream.cz/kdo-to-mluvi/kdo-to-mluvi-velke-odhaleni-prinasi-novy-porad-uz-od-25-srpna-64087937'),
        'nhl': (NHLIE, 'https://www.nhl.com/video/anisimov-cleans-up-mess/t-277752844/c-43663503'),
        'nhl_article': (NHLIE, 'https://www.nhl.com/news/dennis-wideman-suspended/c-278258934'),
        'nhl_videos': (NHLIE, 'https://www.nhl.com/news/some-news/c-278258935'),
        'nhl_wch': (NHLIE, 'https://www.wch2016.com/video/caneur-best-of-game-2-micd-up/t-281230378/c-44983703'),
        'rule34video': (Rule34VideoIE, 'https://rule34video.com/video/3065157/shot-it-mmd-hmv/'),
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
        if key.startswith('pokergo'):
            # The C++ port skips the login gate (no credential flow); the
            # oracle does the same so the API path is exercised.
            cls._real_initialize = lambda self: None
        if key == 'epicon':
            # Upstream bug in this yt-dlp version: EpiconIE calls
            # _parse_json(_download_json(...)) but _download_json already
            # returns a dict, so json.loads raises TypeError. The C++
            # port implements the intended behavior (use the JSON as-is).
            orig_parse_json = cls._parse_json
            cls._parse_json = lambda self, s, video_id, **kw: (
                s if isinstance(s, dict) else orig_parse_json(self, s, video_id, **kw))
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
