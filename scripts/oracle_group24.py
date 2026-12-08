"""Oracle for the C++ group24 port: run Python yt-dlp's real extractors
on the same fixtures the C++ tests embed, and dump JSON.

Usage: python3 cpp/scripts/oracle_group24.py [case ...]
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


# ---- Spreaker ----
def spreaker_episode(ep_id, title):
    return {
        'episode_id': ep_id, 'title': title, 'description': 'Spreaker desc',
        'published_at': '2024-06-04T10:00:00Z',
        'author': {'fullname': 'Katie Brown 2'}, 'author_id': 17733249,
        'duration': 818830, 'download_url': 'https://cdn.example.com/sp/ep.mp3',
        'permalink': 'grunge-music-origins-the-raw-sound-that-',
        'image_original_url': 'https://cdn.example.com/sp/thumb.jpg',
        'image_medium_url': 'https://cdn.example.com/sp/thumb-m.jpg',
        'image_url': 'https://cdn.example.com/sp/thumb-s.jpg',
        'plays_count': 1234, 'likes_count': 56, 'messages_count': 7,
        'show': {'title': '90s Grunge'},
    }


SPREAKER_EPISODE = {'response': {'episode': spreaker_episode(60269615, 'Grunge Music Origins - The Raw Sound that Defined a Generation')}}
SPREAKER_SHOW_P1 = {'response': {'pager': {'results': [
    spreaker_episode(60269615, 'Ep one'), spreaker_episode(60269616, 'Ep two')], 'last_page': 2}}}
SPREAKER_SHOW_P2 = {'response': {'pager': {'results': [
    spreaker_episode(60269617, 'Ep three')], 'last_page': 2}}}

# ---- Audiomack ----
AM_SONG = {'id': 310086, 'artist': 'Roosh Williams', 'title': 'Extraordinary',
           'url': 'https://cdn.example.com/am/song.mp3'}
AM_ALBUM_T0 = {'id': 900001, 'artist': 'Fly Tunes', 'title': 'Track One',
               'url': 'https://cdn.example.com/am/t1.mp3',
               'album_id': 812251, 'album_title': 'Tha Tour: Part 2 (Official Mixtape)'}
AM_ALBUM_T1 = {'id': 900002, 'artist': 'Fly Tunes', 'title': 'Track Two',
               'url': 'https://cdn.example.com/am/t2.mp3',
               'album_id': 812251, 'album_title': 'Tha Tour: Part 2 (Official Mixtape)'}
AM_ALBUM_END = {'url': ''}

# ---- Art19 ----
ART19_PLAYER = {'episode': {
    'title': 'Why Did DeSantis Drop Out?', 'description_plain': 'Art19 player desc',
    'id': '5ba1413c-48b8-472b-9cc3-cfd952340bdb', 'episode_number': 582,
    'season_id': 'season-uuid-1', 'series_id': 'ed52a0ab-08b1-4def-8afc-549e4d93296d',
    'created_at': '2024-01-22T10:00:00Z', 'released_at': '2024-01-22T10:00:00Z',
    'updated_at': '2024-01-22T10:00:00Z'}}
ART19_RSS = {'content': {
    'episode_title': 'Why Did DeSantis Drop Out? (RSS)',
    'episode_description_plain': 'Art19 rss desc',
    'episode_id': '5ba1413c-48b8-472b-9cc3-cfd952340bdb', 'episode_number': 582,
    'season_title': 'Season 6', 'season_id': 'season-uuid-1', 'season_number': 6,
    'series_title': 'The Daily Briefing', 'series_id': 'ed52a0ab-08b1-4def-8afc-549e4d93296d',
    'cover_image': 'https://cdn.example.com/art19/cover.jpg', 'duration': 527.4,
    'media': {
        'mp3': {'url': 'https://cdn.example.com/art19/ep.mp3'},
        'ogg': {'url': 'https://cdn.example.com/art19/ep.ogg'},
        'waveform_bin': {'url': 'https://cdn.example.com/art19/wave.bin'}}}}
ART19_SERIES = {'series': {
    'id': 'd3c9b8ca-26b3-42f4-9bd8-21d1a9031e75', 'slug': 'scamfluencers',
    'title': 'Scamfluencers', 'description_plain': 'Scamfluencers desc',
    'created_at': '2022-03-15T10:00:00Z', 'updated_at': '2024-01-15T10:00:00Z',
    'episode_ids': ['8319b776-4153-4d22-8630-631f204a03dd',
                    'aaaaaaaa-1111-2222-3333-444444444444']},
    'tags': [{'name': 'true crime'}, {'name': 'podcast'}]}

# ---- AltCensored ----
ALTCENSORED_PAGE = """<html><head><title>AltCensored video</title></head><body>
<a href="/category/12">News &amp; Politics</a>
<p>YouTube Views: 1,234</p>
</body></html>"""
ALTCENSORED_CHANNEL = """<html><head>
<meta name="altcen_title" content="Virginie Vota">
</head><body>
<a href="/channel/UCFPTO55xxHqFqkzRZHu4kcw/page/2">2</a>
</body></html>"""
ALTCENSORED_CH_P1 = """<html><body>
<a href="/watch?v=aaaa1111bbbb">one</a>
<a href="/watch?v=cccc2222dddd">two</a>
<a href="/watch?v=eeee3333ffff">three</a>
</body></html>"""
ALTCENSORED_CH_P2 = """<html><body>
</body></html>"""

# ---- Jamendo ----
JAMENDO_TRACK = [{
    'id': 196219, 'name': 'Stories from Emona I', 'artistId': 12345, 'albumId': 29279,
    'duration': 210, 'description': 'Jamendo desc', 'dateCreated': 1217438117,
    'licenseCC': ['by', 'nc', 'nd'],
    'stats': {'listenedAll': 5000, 'favorited': 123, 'averageNote': 4},
    'tags': [{'name': 'piano'}, {'name': 'peaceful'}],
    'cover': {'album': {'size300': 'https://cdn.example.com/jam/cover300.jpg',
                        'size100': 'https://cdn.example.com/jam/cover100.jpg'}}}]
JAMENDO_ARTIST = [{'id': 12345, 'name': 'Maya Filipič'}]
JAMENDO_ALBUM = [{'id': 29279, 'name': 'Between two worlds'}]
JAMENDO_ALBUM_FULL = [{
    'id': 121486, 'name': 'Duck On Cover', 'description': {'en': 'Duck desc'},
    'tracks': [{'id': 1032333}, {'id': 1032330}]}]

# ---- Bandlab ----
BANDLAB_REVISION = {
    'revisionId': '02d7f906-fc96-ee11-b75e-000d3a428fff',
    'song': {'name': 'sweet black', 'picture': {'url': 'https://cdn.example.com/bl/thumb.jpg'}},
    'mixdown': {'file': 'https://cdn.example.com/bl/song.m4a', 'duration': 54.63},
    'description': 'composed by juanjn3737',
    'creator': {'name': 'ender milze', 'username': 'ender_milze'},
    'createdOn': '2023-12-10T10:00:00Z',
    'counters': {'plays': 100, 'likes': 5, 'comments': 2},
    'genres': [{'name': 'Lofi'}]}
BANDLAB_POST_REV = {'revisionId': '02d7f906-fc96-ee11-b75e-000d3a428fff',
                    'revision': BANDLAB_REVISION, 'type': 'Revision'}
BANDLAB_POST_VIDEO = {
    'id': '5cdf9036-3857-ef11-991a-6045bd36e0d9', 'type': 'Video',
    'caption': 'backing vocals',
    'video': {'url': 'https://cdn.example.com/bl/video.mp4', 'duration': 44.705,
              'picture': {'url': 'https://cdn.example.com/bl/vthumb.jpg'},
              'counters': {'plays': 50, 'likes': 3}},
    'counters': {'comments': 1},
    'creator': {'name': 'auraa', 'username': 'marliashya'}}
BANDLAB_POST_TRACK = {
    'id': '55767ac51789ea11a94c0003ffd1fc09_2f007b0a37b94ec7a69bc25ae15108a5',
    'type': 'Track',
    'track': {'name': 'insame', 'sample': {'audioUrl': 'https://cdn.example.com/bl/track.m4a', 'duration': 84.03},
              'picture': {'original': {'url': 'https://cdn.example.com/bl/tthumb.jpg'}}},
    'caption': 'insame caption',
    'counters': {'plays': 70, 'likes': 4, 'comments': 1},
    'creator': {'name': 'Sorakime', 'username': 'sorakime'},
    'createdOn': '2023-08-04T10:00:00Z'}
BANDLAB_ALBUM = {
    'name': 'Remnants', 'description': 'A collection of some feel good, rock hits.',
    'creator': {'name': 'David R Sparks', 'username': 'davesnothome69'},
    'createdOn': '2022-10-03T10:00:00Z', 'releaseDate': '2022-10-03',
    'picture': {'original': {'url': 'https://cdn.example.com/bl/album.jpg'}},
    'counters': {'likes': 10, 'comments': 3, 'plays': 200}, 'type': 'LP',
    'posts': [
        {'type': 'Revision', 'revision': BANDLAB_REVISION},
        {'type': 'Track', **BANDLAB_POST_TRACK},
        {'type': 'Video', **BANDLAB_POST_VIDEO}]}

# ---- IMDb ----
IMDB_NEXTJS = {'props': {'pageProps': {'videoPlaybackData': {'video': {
    'name': {'value': 'No. 2'},
    'description': {'value': 'IMDb video desc'},
    'thumbnail': {'url': 'https://cdn.example.com/imdb/thumb.jpg'},
    'runtime': {'value': 152},
    'playbackURLs': [
        {'url': 'https://cdn.example.com/imdb/720.mp4', 'mimeType': 'video/mp4',
         'displayName': {'value': '720p'}, 'definition': '720p'},
        {'url': 'https://cdn.example.com/imdb/480.mp4', 'mimeType': 'video/mp4',
         'displayName': {'value': '480p'}, 'definition': '480p'},
        {'url': 'https://cdn.example.com/imdb/index.m3u8', 'mimeType': 'application/x-mpegURL',
         'displayName': {'value': 'Auto'}, 'definition': 'Auto'}]}}}}}
IMDB_PAGE = ('<html><head><title>IMDb</title>'
             '<meta property="og:title" content="OG title"></head><body>'
             '<script id="__NEXT_DATA__" type="application/json">'
             + _j(IMDB_NEXTJS) + '</script></body></html>')
IMDB_NEXTJS_NOPLAY = {'props': {'pageProps': {'videoPlaybackData': {'video': {
    'name': {'value': 'Fallback title'},
    'description': {'value': 'Fallback desc'},
    'thumbnail': {'url': 'https://cdn.example.com/imdb/thumb2.jpg'},
    'runtime': {'value': 100}}}}}}
IMDB_PAGE_NOPLAY = ('<html><head><title>IMDb</title></head><body>'
                    '<script id="__NEXT_DATA__" type="application/json">'
                    + _j(IMDB_NEXTJS_NOPLAY) + '</script></body></html>')
IMDB_VE = [{'videoLegacyEncodings': [
    {'url': 'https://cdn.example.com/imdb/1080.mp4', 'mimeType': 'video/mp4',
     'displayName': {'value': '1080p'}, 'definition': '1080p'},
    {'url': 'https://cdn.example.com/imdb/360.mp4', 'mimeType': 'video/mp4',
     'displayName': {'value': 'SD'}, 'definition': 'SD'}]}]
IMDB_LIST_PAGE = """<html><head><title>IMDb list</title></head><body>
<h1 class="header">The Bourne Legacy</h1>
<div class="list-description"><p>A list of trailers, clips, and more.</p></div>
<a href="/list/ls009921623/videoplayer/vi260482329">one</a>
<a href="/list/ls009921623/videoplayer/vi260482330">two</a>
</body></html>"""

# ---- Khan Academy ----
KA_VIDEO = {
    'youtubeId': 'FlIG3TvQCBQ', 'id': '716378217',
    'translatedTitle': 'The one-time pad', 'description': 'The perfect cipher',
    'thumbnailUrls': [{'url': 'https://cdn.example.com/ka/thumb.jpg'}],
    'duration': 176, 'authorNames': ['Brit Cruise'],
    'dateAdded': '2012-04-11T10:00:00Z', 'kaUserLicense': 'cc-by-nc-sa'}
KA_CONTENT_VIDEO = {'data': {'contentRoute': {'listedPathData': {'content': KA_VIDEO}}}}
KA_UNIT_CHILD = {
    'relativeUrl': '/computing/computer-science/cryptography',
    'id': 'x48c910b6', 'translatedTitle': 'Cryptography',
    'translatedDescription': 'How have humans protected their secret messages through history?',
    'slug': 'cryptography',
    'allOrderedChildren': [
        {'curatedChildren': [
            {'contentKind': 'Video', 'canonicalUrl': '/computing/computer-science/cryptography/crypt/v/one-time-pad',
             'translatedTitle': 'The one-time pad'},
            {'contentKind': 'Article', 'canonicalUrl': '/computing/computer-science/cryptography/x/article',
             'translatedTitle': 'An article'}]},
        {'curatedChildren': [
            {'contentKind': 'Video', 'canonicalUrl': '/computing/computer-science/cryptography/crypt/v/ciphers',
             'translatedTitle': 'Ciphers'}]}]}
KA_COURSE = {'unitChildren': [KA_UNIT_CHILD,
                              {'relativeUrl': '/computing/computer-science/other',
                               'id': 'x0000000', 'translatedTitle': 'Other',
                               'translatedDescription': 'Other desc', 'slug': 'other',
                               'allOrderedChildren': []}]}
KA_CONTENT_UNIT = {'data': {'contentRoute': {'listedPathData': {'course': KA_COURSE}}}}

# ---- Genius ----
GENIUS_PAGE = """<html><head><title>Genius video</title></head><body>
<meta content="{&quot;video&quot;: {&quot;provider_id&quot;: &quot;6313303597112&quot;}}" itemprop="page_data">
<script>var APP_CONFIG = {"brightcove_account_id": "4863540648001", "brightcove_standard_web_player_id": "S1ZcmcOC1x"};</script>
</body></html>"""
GENIUS_LYRICS_PAGE = """<html><head><title>Genius lyrics</title></head><body>
<script>window.__PRELOADED_STATE__ = JSON.parse('{"songPage": {"song": "8454545", "trackingData": [{"key": "Title", "value": "Heyy"}, {"key": "Primary Artist", "value": "Lil Baby"}]}, "entities": {"songs": {"8454545": {"media": [{"type": "video", "provider": "youtube", "url": "https://www.youtube.com/watch?v=abc123"}, {"type": "audio", "provider": "spotify", "url": "https://open.spotify.com/track/xyz"}, {"type": "audio", "provider": "soundcloud", "url": "https://soundcloud.com/lilbaby/heyy"}]}}}}');</script>
</body></html>"""

# ---- Brightcove ----
import base64 as _b64
import struct as _struct
_BC_PUBKEY = 'AQ~~,AAAApYJi_Ck~,GxhXCegT1Dp39ilhXuxMJxasUhVNZiil'
# publisher id encoded in the playerKey's second field
_BC_PUB_ID = _struct.unpack('>Q', _b64.urlsafe_b64decode('AAAApYJi_Ck='.replace('~', '=')))[0]
BC_LEGACY_PLAYER_PAGE = ('<html><body><object class="BrightcoveExperience">'
                         '<param name="playerKey" value="' + _BC_PUBKEY + '">'
                         '</object></body></html>')
BC_CONFIG = {'video_cloud': {'policy_key': 'BCpkADawqM1BCpolicykey123'}}
BC_PLAYBACK = {
    'id': '4463358922001', 'name': 'Meet the man behind Popcorn Time',
    'description': 'BC desc', 'duration': 165768,
    'published_at': '2015-09-04T10:00:00Z', 'account_id': '929656772001',
    'poster': 'https://cdn.example.com/bc/poster_1280x720.jpg',
    'thumbnail': 'https://cdn.example.com/bc/thumb_1280x720.jpg',
    'tags': ['popcorn', 'time'],
    'sources': [
        {'container': 'MP4', 'type': 'video/mp4', 'src': 'https://cdn.example.com/bc/720.mp4',
         'avg_bitrate': 2500000, 'height': 720, 'width': 1280, 'codec': 'avc1.64001f', 'size': 123456},
        {'container': 'MP4', 'type': 'video/mp4', 'src': 'https://cdn.example.com/bc/360.mp4',
         'avg_bitrate': 800000, 'height': 360, 'width': 640, 'codec': 'avc1.4d401e', 'size': 65432},
        {'container': 'M2TS', 'type': 'application/x-mpegURL', 'src': 'https://cdn.example.com/bc/index.m3u8'},
        {'container': 'MPD', 'type': 'application/dash+xml', 'src': 'https://cdn.example.com/bc/index.mpd'}],
    'text_tracks': [
        {'kind': 'captions', 'src': 'https://cdn.example.com/bc/caps-en.vtt', 'srclang': 'en'},
        {'kind': 'captions', 'src': 'https://cdn.example.com/bc/caps-de.vtt', 'label': 'Deutsch'},
        {'kind': 'metadata', 'src': 'https://cdn.example.com/bc/meta.vtt', 'srclang': 'en'}]}
BC_PLAYBACK_V2 = {
    'id': '4463358922002', 'name': 'Second video', 'description': 'BC desc 2',
    'duration': 60000, 'published_at': '2015-09-05T10:00:00Z', 'account_id': '929656772001',
    'poster': 'https://cdn.example.com/bc/poster2_640x360.jpg',
    'sources': [
        {'container': 'MP4', 'type': 'video/mp4', 'src': 'https://cdn.example.com/bc/v2.mp4',
         'avg_bitrate': 1000000, 'height': 360, 'width': 640, 'codec': 'avc1.4d401e'}],
    'text_tracks': []}
BC_PLAYLIST = {'id': '5718313430001', 'name': 'No Audio Playlist',
               'description': 'BC playlist desc',
               'videos': [BC_PLAYBACK, BC_PLAYBACK_V2]}

# ---- ThePlatform ----
TP_SMIL = """<smil xmlns="http://www.w3.org/2005/SMIL21/Language">
<head><meta name="title" content="TP SMIL"/></head>
<body><switch>
<video src="https://cdn.example.com/tp/video.mp4" system-bitrate="2500000" width="1280" height="720"/>
<video src="https://cdn.example.com/tp/index.m3u8" system-bitrate="800000" width="640" height="360"/>
<video src="https://cdn.example.com/tp/video360.mp4" system-bitrate="800000" width="640" height="360"/>
</switch></body></smil>"""
TP_METADATA = {
    'title': "Blackberry's big, bold Z30",
    'description': 'The Z30 is the biggest device yet.',
    'defaultThumbnailUrl': 'https://cdn.example.com/tp/thumb.jpg',
    'duration': 247000, 'pubDate': 1383239700000, 'billingCode': 'CBSI-NEW',
    'author': 'TP Author',
    'categories': [{'label': 'category', 'name': 'Tech'}],
    'keywords': 'blackberry; z30',
    'ratings': [{'rating': 'TV-14'}],
    '$seasonNumber': 2, '$episodeNumber': 5, '$show': 'Tech Show',
    'captions': [{'src': 'https://cdn.example.com/tp/caps.vtt', 'lang': 'en', 'type': 'text/vtt'}]}
TP_GUID_PAGE = """<html><head><title>TP guid</title></head><body>
<link href="http://link.theplatform.com/s/NnzsPC/media/guid/2410887629/2928790" type="application/smil+xml">
<script src="https://cdn.example.com/tp/first.js"></script>
<script src="https://cdn.example.com/tp/feed.js"></script>
</body></html>"""
TP_FEED_SCRIPT = 'var x = 1;\ndefaultFeedId: "msnbc_video-p-test";\n'
TP_FEED = {'entries': [{
    'guid': 'n_hardball_5biden_140207',
    'plmedia$publicUrl': 'http://link.theplatform.com/s/7wvmTC/media/guid/2410887629/n_hardball_5biden_140207',
    'media$content': [
        {'plfile$url': 'http://link.theplatform.com/s/7wvmTC/media/guid/2410887629/n_hardball_5biden_140207?mbr=true',
         'plfile$duration': 467.0, 'plfile$assetTypes': ['video'], 'plfile$format': 'MPEG4'}],
    'media$thumbnails': [
        {'plfile$url': 'https://cdn.example.com/tp/feed-thumb.jpg', 'plfile$width': 640, 'plfile$height': 360}],
    'media$availableDate': 1391824260000,
    'media$categories': [{'media$name': 'MSNBC/Issues/Democrats'},
                          {'media$name': 'MSNBC/Issues/Elections/Election 2016'}]}]}

# ---- SpankBang ----
SB_PAGE = """<html><head>
<meta property="og:title" content="SB og title">
<meta property="og:image" content="https://cdn.example.com/sb/thumb.jpg">
<meta name="rating" content="RTA-5042-1996-1400-1577-RTA">
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "LD title", "description": "LD desc", "uploadDate": "2021-03-30T10:00:00Z", "thumbnailUrl": "https://cdn.example.com/sb/ld-thumb.jpg"}</script>
</head><body>
<h1 title="The Slut Maker HMV">The Slut Maker HMV</h1>
<div class="bottom"><p>first para</p><p>Girls getting converted into cock slaves.</p></div>
<div class="right_side"><span>11:34</span></div>
<p>1,234 plays</p>
<svg class="user">x</svg>Mindself
<a href="/profile/mindself">profile</a>
<script>
stream_url_480p = 'https://cdn.example.com/sb/480.mp4';
stream_url_720p = "https://cdn.example.com/sb/720.mp4";
stream_url_m3u8 = 'https://cdn.example.com/sb/index.m3u8';
</script>
</body></html>"""
SB_PAGE_KEY = """<html><head>
<meta property="og:title" content="SB key title">
<meta property="og:image" content="https://cdn.example.com/sb/thumb2.jpg">
</head><body>
<h1 title="Key video">Key video</h1>
<div class="bottom"><p>first para</p><p>Key desc.</p></div>
<div class="right_side"><span>5:00</span></div>
<p>99 plays</p>
<div data-streamkey="sb-stream-key-1"></div>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "LD key title", "uploadDate": "2022-01-01T10:00:00Z"}</script>
</body></html>"""
SB_STREAM_JSON = {
    '480p': ['https://cdn.example.com/sb/k480.mp4'],
    '720p': 'https://cdn.example.com/sb/k720.mp4',
    'm3u8': 'https://cdn.example.com/sb/k.m3u8'}
SB_PLAYLIST_PAGE = """<html><head><title>SB playlist</title></head><body>
<h1 data-testid="playlist-title">Big Ass Titties Playlist</h1>
<a href="/ug0k-abc123/playlist/big+ass+titties">one</a>
<a href="/ug0k-def456/playlist/big+ass+titties">two</a>
</body></html>"""

# ---- Txxx ----
def _b64c(s):
    return _b64.b64encode(s.encode()).decode()


TXXX_VIDEOFILE = [
    {'video_url': _b64c('https://cdn.example.com/tx/720.mp4'), 'format': '_720p'},
    {'video_url': _b64c('https://cdn.example.com/tx/360.mp4'), 'format': '_360p'},
    {'video_url': '', 'format': '_240p'}]
TXXX_VIDEOINFO = {'video': {
    'title': 'Digital Desire - Malena Morgan',
    'user': {'username': 'Lois Argentum'},
    'duration': '11:34',
    'statistics': {'viewed': 100000, 'likes': 500, 'dislikes': 10},
    'thumbsrc': 'https://tn.txxx.tube/contents/videos_sources/16574000/16574965/screenshots/1.jpg'}}
PT_PAGE = """<html><head><title>PornTop</title></head><body>
<script>var schemaJson = {"@context": "https://schema.org", "@type": "VideoObject", "name": "Triple Threat With Lia Lor, Malena Morgan And Dani Daniels", "description": "PT desc", "uploadDate": "2021-01-01T10:00:00Z", "thumbnailUrl": "https://tn.porntop.com/media/tn/sources/101569_1.jpg", "duration": "PT8M"};</script>
<script>window.initPlayer({"player": {"id": 1}}}, '""" + _b64c(_j(TXXX_VIDEOFILE)) + """');</script>
</body></html>"""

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
    # Spreaker
    if url.startswith('https://api.spreaker.com/v2/episodes/'):
        return FakeResponse(_j(SPREAKER_EPISODE), url)
    if url.startswith('https://api.spreaker.com/show/4652058/episodes'):
        if 'page=2' in url:
            return FakeResponse(_j(SPREAKER_SHOW_P2), url)
        return FakeResponse(_j(SPREAKER_SHOW_P1), url)
    # Audiomack
    if url.startswith('http://www.audiomack.com/api/music/url/song/'):
        return FakeResponse(_j(AM_SONG), url)
    if url.startswith('http://www.audiomack.com/api/music/url/album/'):
        if '/0?' in url:
            return FakeResponse(_j(AM_ALBUM_T0), url)
        if '/1?' in url:
            return FakeResponse(_j(AM_ALBUM_T1), url)
        return FakeResponse(_j(AM_ALBUM_END), url)
    # Art19
    if url.startswith('https://art19.com/episodes/'):
        return FakeResponse(_j(ART19_PLAYER), url)
    if url.startswith('https://rss.art19.com/episodes/'):
        return FakeResponse(_j(ART19_RSS), url)
    if url.startswith('https://art19.com/series/'):
        return FakeResponse(_j(ART19_SERIES), url)
    # AltCensored
    if url.startswith('https://altcensored.com/channel/') and '/page/1' in url:
        return FakeResponse(ALTCENSORED_CH_P1, url)
    if url.startswith('https://altcensored.com/channel/') and '/page/2' in url:
        return FakeResponse(ALTCENSORED_CH_P2, url)
    if url.startswith('https://www.altcensored.com/channel/'):
        return FakeResponse(ALTCENSORED_CHANNEL, url)
    if url.startswith('https://www.altcensored.com/watch'):
        return FakeResponse(ALTCENSORED_PAGE, url)
    # Jamendo
    if url.startswith('https://www.jamendo.com/api/tracks'):
        return FakeResponse(_j(JAMENDO_TRACK), url)
    if url.startswith('https://www.jamendo.com/api/artists'):
        return FakeResponse(_j(JAMENDO_ARTIST), url)
    if url.startswith('https://www.jamendo.com/api/albums'):
        if '121486' in url:
            return FakeResponse(_j(JAMENDO_ALBUM_FULL), url)
        return FakeResponse(_j(JAMENDO_ALBUM), url)
    if url.startswith('https://cdn.example.com/jam/cover'):
        return FakeResponse('', url)
    # Bandlab
    if url.startswith('https://www.bandlab.com/api/v1.3/posts/04b37e88dba24967b9dac8eb8567ff39_07d7f906fc96ee11b75e000d3a428fff'):
        return FakeResponse(_j(BANDLAB_POST_REV), url)
    if url.startswith('https://www.bandlab.com/api/v1.3/posts/5cdf9036-3857-ef11-991a-6045bd36e0d9'):
        return FakeResponse(_j(BANDLAB_POST_VIDEO), url)
    if url.startswith('https://www.bandlab.com/api/v1.3/posts/55767ac51789ea11a94c0003ffd1fc09_2f007b0a37b94ec7a69bc25ae15108a5'):
        return FakeResponse(_j(BANDLAB_POST_TRACK), url)
    if url.startswith('https://www.bandlab.com/api/v1.3/albums/89b79ea6-de42-ed11-b495-00224845aac7'):
        return FakeResponse(_j(BANDLAB_ALBUM), url)
    # IMDb
    if url.startswith('https://www.imdb.com/video/vi2524815897'):
        return FakeResponse(IMDB_PAGE, url)
    if url.startswith('https://www.imdb.com/video/vi9999999999'):
        return FakeResponse(IMDB_PAGE_NOPLAY, url)
    if url.startswith('https://www.imdb.com/ve/data/VIDEO_PLAYBACK_DATA'):
        return FakeResponse(_j(IMDB_VE), url)
    if url.startswith('https://www.imdb.com/list/ls009921623/'):
        return FakeResponse(IMDB_LIST_PAGE, url)
    # Khan Academy
    if url.startswith('https://www.khanacademy.org/api/internal/graphql/ContentForPath'):
        if 'one-time-pad' in url:
            return FakeResponse(_j(KA_CONTENT_VIDEO), url)
        return FakeResponse(_j(KA_CONTENT_UNIT), url)
    # Genius
    if url.startswith('https://genius.com/videos/'):
        return FakeResponse(GENIUS_PAGE, url)
    if url.startswith('https://genius.com/Lil-baby-heyy-lyrics'):
        return FakeResponse(GENIUS_LYRICS_PAGE, url)
    # Brightcove
    if url.startswith('https://link.brightcove.com/services/player/bcpid1654948606001'):
        return FakeResponse(BC_LEGACY_PLAYER_PAGE, url)
    if url.startswith('https://players.brightcove.net/') and url.endswith('/config.json'):
        return FakeResponse(_j(BC_CONFIG), url)
    if url.startswith('https://edge.api.brightcove.com/playback/v1/accounts/929656772001/videos/4463358922001'):
        return FakeResponse(_j(BC_PLAYBACK), url)
    if '/playlists/5718313430001' in url and 'edge.api.brightcove.com' in url:
        return FakeResponse(_j(BC_PLAYLIST), url)
    # ThePlatform
    if 'link.theplatform.com/s/dJ5BDC/e9I_cZgTgIPd' in url:
        if 'format=preview' in url:
            return FakeResponse(_j(TP_METADATA), url)
        return FakeResponse(TP_SMIL, url)
    if 'link.theplatform.com/s/7wvmTC/media/guid/2410887629/n_hardball_5biden_140207' in url:
        if 'format=preview' in url:
            return FakeResponse(_j(TP_METADATA), url)
        return FakeResponse(TP_SMIL, url)
    if 'link.theplatform.com/s/7wvmTC/n_hardball_5biden_140207' in url:
        if 'format=preview' in url:
            return FakeResponse(_j(TP_METADATA), url)
        return FakeResponse(TP_SMIL, url)
    if 'link.theplatform.com/s/NnzsPC/media/guid/2410887629/2928790' in url:
        if 'format=preview' in url:
            return FakeResponse(_j(TP_METADATA), url)
        return FakeResponse(TP_SMIL, url)
    if url.startswith('https://cdn.example.com/tp/first.js'):
        return FakeResponse('var first = 1;', url)
    if url.startswith('https://cdn.example.com/tp/feed.js'):
        return FakeResponse(TP_FEED_SCRIPT, url)
    if url.startswith('http://player.theplatform.com/p/NnzsPC/onsite_universal/select/media/guid/2410887629/2928790'):
        return FakeResponse(TP_GUID_PAGE, url)
    if 'feed.theplatform.com/f/7wvmTC/msnbc_video-p-test' in url:
        return FakeResponse(_j(TP_FEED), url)
    # SpankBang
    if url.startswith('https://spankbang.com/api/videos/stream'):
        return FakeResponse(_j(SB_STREAM_JSON), url)
    if url.startswith('https://spankbang.com/56b3d/video/'):
        return FakeResponse(SB_PAGE, url)
    if url.startswith('https://spankbang.com/9ab12/video/'):
        return FakeResponse(SB_PAGE_KEY, url)
    if url.startswith('https://spankbang.com/ug0k/playlist/'):
        return FakeResponse(SB_PLAYLIST_PAGE, url)
    # Txxx
    if url.startswith('https://txxx.com/api/videofile.php'):
        return FakeResponse(_j(TXXX_VIDEOFILE), url)
    if url.startswith('https://txxx.com/api/json/video/'):
        return FakeResponse(_j(TXXX_VIDEOINFO), url)
    if url.startswith('https://porntop.com/video/101569/'):
        return FakeResponse(PT_PAGE, url)
    # Generic cdn fallbacks
    if url.startswith('https://cdn.example.com/'):
        if url.endswith('.m3u8'):
            return FakeResponse(M3U8_MASTER, url)
        if url.endswith('.mpd'):
            return FakeResponse(MPD, url)
        if url.endswith(('.mp4', '.mp3', '.m4a', '.jpg')):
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


PAGES = {}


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
    from yt_dlp.extractor.spreaker import SpreakerIE, SpreakerShowIE
    from yt_dlp.extractor.audiomack import AudiomackIE, AudiomackAlbumIE
    from yt_dlp.extractor.art19 import Art19IE, Art19ShowIE
    from yt_dlp.extractor.altcensored import AltCensoredIE, AltCensoredChannelIE
    from yt_dlp.extractor.jamendo import JamendoIE, JamendoAlbumIE
    from yt_dlp.extractor.bandlab import BandlabIE, BandlabPlaylistIE
    from yt_dlp.extractor.imdb import ImdbIE, ImdbListIE
    from yt_dlp.extractor.khanacademy import KhanAcademyIE, KhanAcademyUnitIE
    from yt_dlp.extractor.genius import GeniusIE, GeniusLyricsIE
    from yt_dlp.extractor.brightcove import BrightcoveLegacyIE, BrightcoveNewIE
    from yt_dlp.extractor.theplatform import ThePlatformIE, ThePlatformFeedIE
    from yt_dlp.extractor.spankbang import SpankBangIE, SpankBangPlaylistIE
    from yt_dlp.extractor.txxx import TxxxIE, PornTopIE
    return {
        'spreaker': (SpreakerIE, 'https://www.spreaker.com/episode/grunge-music-origins-the-raw-sound-that-defined-a-generation--60269615'),
        'spreaker_show': (SpreakerShowIE, 'https://api.spreaker.com/show/4652058'),
        'audiomack': (AudiomackIE, 'http://www.audiomack.com/song/roosh-williams/extraordinary'),
        'audiomack_album': (AudiomackAlbumIE, 'http://www.audiomack.com/album/flytunezcom/tha-tour-part-2-mixtape'),
        'art19': (Art19IE, 'https://rss.art19.com/episodes/5ba1413c-48b8-472b-9cc3-cfd952340bdb.mp3'),
        'art19_show': (Art19ShowIE, 'https://www.art19.com/shows/scamfluencers'),
        'altcensored': (AltCensoredIE, 'https://www.altcensored.com/watch?v=k0srjLSkga8'),
        'altcensored_channel': (AltCensoredChannelIE, 'https://www.altcensored.com/channel/UCFPTO55xxHqFqkzRZHu4kcw'),
        'jamendo': (JamendoIE, 'https://www.jamendo.com/track/196219/stories-from-emona-i'),
        'jamendo_album': (JamendoAlbumIE, 'https://www.jamendo.com/album/121486/duck-on-cover'),
        'bandlab': (BandlabIE, 'https://www.bandlab.com/track/04b37e88dba24967b9dac8eb8567ff39_07d7f906fc96ee11b75e000d3a428fff'),
        'bandlab_video': (BandlabIE, 'https://www.bandlab.com/post/5cdf9036-3857-ef11-991a-6045bd36e0d9'),
        'bandlab_track': (BandlabIE, 'https://www.bandlab.com/track/55767ac51789ea11a94c0003ffd1fc09_2f007b0a37b94ec7a69bc25ae15108a5'),
        'bandlab_playlist': (BandlabPlaylistIE, 'https://www.bandlab.com/davesnothome69/albums/89b79ea6-de42-ed11-b495-00224845aac7'),
        'imdb': (ImdbIE, 'http://www.imdb.com/video/imdb/vi2524815897'),
        'imdb_fallback': (ImdbIE, 'http://www.imdb.com/video/imdb/vi9999999999'),
        'imdb_list': (ImdbListIE, 'https://www.imdb.com/list/ls009921623/'),
        'khanacademy': (KhanAcademyIE, 'https://www.khanacademy.org/computing/computer-science/cryptography/crypt/v/one-time-pad'),
        'khanacademy_unit': (KhanAcademyUnitIE, 'https://www.khanacademy.org/computing/computer-science/cryptography'),
        'genius': (GeniusIE, 'https://genius.com/videos/Vince-staples-breaks-down-the-meaning-of-when-sparks-fly'),
        'genius_lyrics': (GeniusLyricsIE, 'https://genius.com/Lil-baby-heyy-lyrics'),
        'brightcove_legacy': (BrightcoveLegacyIE, 'http://c.brightcove.com/services/viewer/htmlFederated?playerID=1654948606001&flashID=myExperience&%40videoPlayer=2371591881001'),
        'brightcove_legacy_pubid': (BrightcoveLegacyIE, 'http://c.brightcove.com/services/viewer/htmlFederated?playerID=1654948606001&publisherId=1589608506001&%40videoPlayer=2371591881001'),
        'brightcove_new': (BrightcoveNewIE, 'http://players.brightcove.net/929656772001/e41d32dc-ec74-459e-a845-6c69f7b724ea_default/index.html?videoId=4463358922001'),
        'brightcove_playlist': (BrightcoveNewIE, 'https://players.brightcove.net/1752604059001/S13cJdUBz_default/index.html?playlistId=5718313430001'),
        'theplatform': (ThePlatformIE, 'http://link.theplatform.com/s/dJ5BDC/e9I_cZgTgIPd'),
        'theplatform_guid': (ThePlatformIE, 'http://player.theplatform.com/p/NnzsPC/onsite_universal/select/media/guid/2410887629/2928790?fwsitesection=nbc_the_blacklist_video_library&autoPlay=true&carouselID=137781'),
        'theplatform_feed': (ThePlatformFeedIE, 'http://feed.theplatform.com/f/7wvmTC/msnbc_video-p-test?form=json&pretty=true&range=-40&byGuid=n_hardball_5biden_140207'),
        'spankbang': (SpankBangIE, 'https://spankbang.com/56b3d/video/the+slut+maker+hmv'),
        'spankbang_key': (SpankBangIE, 'https://spankbang.com/9ab12/video/key+video'),
        'spankbang_playlist': (SpankBangPlaylistIE, 'https://spankbang.com/ug0k/playlist/big+ass+titties'),
        'txxx': (TxxxIE, 'https://txxx.com/videos/16574965/digital-desire-malena-morgan/'),
        'porntop': (PornTopIE, 'https://porntop.com/video/101569/triple-threat-with-lia-lor-malena-morgan-and-dani-daniels/'),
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
