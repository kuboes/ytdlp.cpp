"""Oracle for the C++ group27 port (Wave 1): run Python yt-dlp's real
extractors on the same fixtures the C++ tests embed, and dump JSON.

Usage: python3 cpp/scripts/oracle_group27.py [case ...]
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


def _j(obj):
    return json.dumps(obj, ensure_ascii=False)


# ---- ebay ----
EBAY_PAGE = (
    '<html><head><title>Test Item Title | eBay</title></head><body>'
    '<script>"video": {"playlistMap": {"HLS": "https://cdn.example.com/ebay/master.m3u8", '
    '"DASH": "https://cdn.example.com/ebay/manifest.mpd"}}</script></body></html>')

EBAY_LIVE_RECORDED = {
    'LiveEvent:EV123': {
        'state': 'RECORDED',
        'title': 'Live Show',
        'description': 'Live description.',
        'watchedCount': 1234,
        'startTime': '2026-01-01T00:00:00Z',
        'vendorEventId': 'ev999',
        'replay': {'replayUrl': 'https://cdn.example.com/ebaylive/master.m3u8'},
        'hosts': [{'__ref': 'User:host1'}],
        'tags': [{'__ref': 'Tag:t1'}],
        'previewImage': {'__ref': 'Image:img1'},
    },
    'User:host1': {'userAccountName': 'Host Name'},
    'Tag:t1': {'name': 'TagName'},
    'Image:img1': {'url': 'https://cdn.example.com/ebaylive/thumb.jpg'},
}

EBAY_LIVE_UPCOMING = {
    'LiveEvent:EV124': {
        'state': 'UPCOMING',
        'title': 'Future Show',
        'startTime': '2026-06-01T12:00:00Z',
        'vendorEventId': 'ev998',
    },
}

EBAY_LIVE_LIVE = {
    'LiveEvent:EV125': {
        'state': 'LIVE',
        'title': 'Live Now Show',
        'description': 'On air.',
        'watchedCount': 55,
        'startTime': '2026-01-01T00:00:00Z',
        'vendorEventId': 'ev999',
        'hosts': [{'__ref': 'User:host1'}],
        'tags': [],
        'previewImage': {'__ref': 'Image:img1'},
    },
    'User:host1': {'userAccountName': 'Host Name'},
    'Tag:t1': {'name': 'TagName'},
    'Image:img1': {'url': 'https://cdn.example.com/ebaylive/thumb.jpg'},
}
EBAY_LIVE_APP_CONTEXT = {'shoplive': {'accessKey': 'key1'}}
EBAY_LIVE_SHOPLIVE = {'liveUrl': 'https://cdn.example.com/ebaylive/live-master.m3u8'}


def ebay_live_page(data, app_context=None):
    s = '<html><body><script>window.__APOLLO_DATA__ = ' + _j(data) + ';</script>'
    if app_context is not None:
        s += '<script>window.__APP_CONTEXT__ = ' + _j(app_context) + ';</script>'
    return s + '</body></html>'


# ---- wsj ----
WSJ_GUID = '11111111-2222-3333-4444-555555555555'
WSJ_JSON = {'items': [{
    'name': 'WSJ Video Title',
    'titletag': 'Alt Title',
    'author': 'Jane Doe',
    'editor': 'ed123',
    'duration': 120,
    'formattedCreationDate': '2026-01-02',
    'keywords': ['markets', 'stocks'],
    'hls': 'https://cdn.example.com/wsj/master.m3u8',
    'videoMP4List': [{'url': 'https://cdn.example.com/wsj/720.mp4', 'bitrate': 2500,
                      'width': 1280, 'height': 720, 'fps': 30}],
    'thumbnailList': [{'url': 'https://cdn.example.com/wsj/thumb.jpg', 'width': 640}],
}]}
WSJ_ARTICLE_PAGE = (
    '<html><body><iframe data-src="https://video-api.wsj.com/api-video/player/iframe.html?guid='
    + WSJ_GUID + '"></iframe></body></html>')

# ---- s4c ----
S4C_DETAILS = {'full_prog_details': [{
    'programme_title': 'S4C Programme',
    'series_title': 'S4C Series',
    'series_id': '99',
    'full_billing': '  Programme description.  ',
    'duration': '15',
    'clic_aired': '2026-01-03',
    'last_tx': '2026-01-04',
}]}
S4C_PLAYER_CONFIG = {
    'application': 's4chttpl',
    'filename': 'prog123',
    'poster': 'https://cdn.example.com/s4c/poster.jpg',
    'subtitles': [
        {'0': 'https://cdn.example.com/s4c/en.vtt', '1': 'English', '3': 'en'},
        {'0': 'https://cdn.example.com/s4c/cy.vtt', '1': 'Cymraeg', '3': 'cy'},
    ],
}
S4C_STREAMING = {'hls': 'https://cdn.example.com/s4c/master.m3u8'}
S4C_SERIES = {
    'full_prog_details': [{'series_title': 'S4C Series'}],
    'other_progs_in_series': [{'id': 111}, {'id': '222'}],
}

# ---- ruv ----
RUV_PAGE = (
    '<html><head>'
    '<meta property="og:title" content="Ruv Video Title">'
    '<meta property="og:description" content="Ruv description">'
    '<meta property="og:image" content="https://cdn.example.com/ruv/thumb.jpg">'
    '<meta property="article:published_time" content="2026-01-05T12:00:00Z">'
    '<link rel="canonical" href="https://www.ruv.is/node/12345">'
    '</head><body><script>video.src = "https://cdn.example.com/ruv/master.m3u8";'
    '</script></body></html>')
RUV_SPILA = {'data': {'Program': {
    'title': 'Program Title',
    'image': '',
    'description': 'Program desc',
    'short_description': 'Short',
    'episodes': [{
        'rating': 0,
        'title': '01.02.2022',
        'duration': 1800,
        'file': 'https://cdn.example.com/ruv/spila/master.m3u8',
        'image': 'https://cdn.example.com/ruv/$$IMAGESIZE$$/poster.jpg',
        'firstrun': '2022-02-01T10:05:00Z',
        'description': 'Episode desc',
        'clips': [{'time': '00:01:00', 'text': 'Chapter 1'},
                  {'time': '00:05:30', 'text': 'Chapter 2'}],
        'subtitles': [{'name': 'en', 'value': 'https://cdn.example.com/ruv/spila/en.vtt'}],
    }],
}}}

# ---- lastfm ----
LASTFM_TRACK_PAGE = (
    '<html><body><a class="header-new-playlink" '
    'href="https://www.youtube.com/watch?v=abc123xyz">Play</a></body></html>')
LASTFM_TAG_P1 = (
    '<html><body><div data-youtube-url="https://www.youtube.com/watch?v=aaa111"></div>'
    '<div data-youtube-url="https://www.youtube.com/watch?v=bbb222"></div></body></html>')
LASTFM_TAG_P2 = '<html><body><p>no videos here</p></body></html>'
LASTFM_USER_P1 = (
    '<html><body><div data-youtube-url="https://www.youtube.com/watch?v=ccc333"></div>'
    '</body></html>')

# ---- cnn ----
CNN_PAGE = (
    '<html><head><title>CNN Page</title></head><body>'
    '<script>window.env = {"TOP_AUTH_SERVICE_APP_ID": "app123"};</script>'
    '<div data-component-name="video-player" data-media-id="me111" '
    'data-headline="CNN Headline 1" data-description="CNN desc 1" data-duration="120" '
    'data-publish-date="2026-01-06T08:00:00Z" data-video-slug="slug-1" '
    'data-poster-image-override=\'{"big": {"uri": "https://cdn.example.com/cnn/poster.jpg"}}\' '
    'data-video-resource-parent-uri="stellar://abc"></div>'
    '<div data-component-name="video-player" data-media-id="me222" '
    'data-headline="CNN Headline 2" data-description="CNN desc 2" data-duration="45" '
    'data-publish-date="2026-01-06T09:00:00Z" data-video-slug="slug-2"></div>'
    '</body></html>')
CNN_PAGE_SINGLE = (
    '<html><head><title>CNN Single</title></head><body>'
    '<script>window.env = {"TOP_AUTH_SERVICE_APP_ID": "app123"};</script>'
    '<div data-component-name="video-player" data-media-id="me333" '
    'data-headline="Single Headline" data-description="Single desc" data-duration="60" '
    'data-publish-date="2026-01-06T10:00:00Z" data-video-slug="slug-3"></div>'
    '</body></html>')
CNN_FAVE = {
    'files': [
        {'fileUri': 'https://cdn.example.com/cnn/640x360_1000k.mp4'},
        {'fileUri': 'https://cdn.example.com/cnn/1280x720_2500k.mp4'},
    ],
    'closedCaptions': {'types': [{'lang': 'en', 'track': {
        'url': 'https://cdn.example.com/cnn/en.vtt', 'label': 'English'}}]},
    'dateCreated': {'uts': 1767676800000},
    'description': 'Video desc from API',
    'headline': 'API Headline',
    'lastModified': {'uts': 1767763200000},
    'trt': 125,
}
CNN_MEDIUM = {'media': {'desktop': {'unprotected': {'unencrypted': {
    'url': 'https://cdn.example.com/cnn/master.m3u8'}}}}}
CNN_MEDIUM_EMPTY = {'media': {}}
CNN_ID_PAGE = (
    '<html><head>'
    '<meta name="keywords" content="ekopedia, subsidi bbm, subsidi">'
    '<script type="application/ld+json">'
    '{"@context": "https://schema.org", "@type": "VideoObject", '
    '"name": "CNN Indonesia Title", "description": "CNN ID desc", '
    '"thumbnailUrl": "https://cdn.example.com/cnnid/thumb.jpg", '
    '"uploadDate": "2022-09-09T21:26:35+07:00", "duration": "PT120S", '
    '"embedUrl": "https://www.youtube.com/embed/xyz123", '
    '"author": {"@type": "Person", "name": "Asfahan Yahsyi"}}'
    '</script></head><body></body></html>')

# ---- europa ----
EUROPA_XML = """<?xml version="1.0" encoding="UTF-8"?>
<video>
  <info>
    <title><item><lg>en</lg><label>TRADE - Wikileaks on TTIP</label></item><item><lg>fr</lg><label>Titre FR</label></item></title>
    <description><item><lg>en</lg><label>NEW LIVE EC Midday press briefing</label></item></description>
    <thumburl>https://cdn.example.com/europa/thumb.jpg</thumburl>
    <date>2015-08-11</date>
    <duration>34</duration>
    <views>12345</views>
  </info>
  <files>
    <file><url>https://cdn.example.com/europa/en.mp4</url><lg>en</lg><lglabel>English</lglabel></file>
    <file><url>https://cdn.example.com/europa/fr.mp4</url><lg>fr</lg><lglabel>French</lglabel></file>
    <file><url>https://cdn.example.com/europa/int.mp4</url><lg>int</lg><lglabel>International</lglabel></file>
  </files>
</video>"""
EUROPARL_PAGE = (
    '<html><body><script id="__NEXT_DATA__" type="application/json">'
    '{"props": {"pageProps": {"mediaItem": {"title": "Plenary session", '
    '"mediaSubType": "Video"}}}}</script></body></html>')
EUROPARL_JSON = {
    'id': '62388b15-d85b-4add-99aa-ba12ccf64f0d',
    'startDateTime': '2022-09-14T07:04:29Z',
    'meetingVideo': {'hlsUrl': 'https://cdn.example.com/europarl/master.m3u8'},
    'meetingVideos': [],
}



# ---- rumble (Wave 2) ----
RUMBLE_EMBED = {
    'title': 'Rumble Test Video',
    'pubDate': '2019-10-20T18:00:00Z',
    'duration': 234,
    'fps': 30,
    'live': 0,
    'author': {'name': 'WMAR', 'url': 'https://rumble.com/c/WMAR'},
    'i': 'https://cdn.example.com/rumble/thumb.jpg',
    't': [{'i': 'https://cdn.example.com/rumble/t1.jpg', 'w': 640, 'h': 360}],
    'cc': {'en': {'path': 'https://cdn.example.com/rumble/en.vtt', 'language': 'English'}},
    'ua': {
        'mp4': {
            '720': {'url': 'https://cdn.example.com/rumble/720.mp4',
                    'meta': {'h': 720, 'w': 1280, 'bitrate': 2500, 'size': 123456}},
            '360': {'url': 'https://cdn.example.com/rumble/360.mp4',
                    'meta': {'w': 640}},
        },
        'hls': [{'url': 'https://cdn.example.com/rumble/master.m3u8', 'meta': {}}],
        'tar': [{'url': 'https://cdn.example.com/rumble/video.tar', 'meta': {}}],
        'timeline': [{'url': 'https://cdn.example.com/rumble/timeline.mp4', 'meta': {'h': 360}}],
    },
}
RUMBLE_EMBED_LIVE = {
    'title': 'Rumble Live Video',
    'pubDate': '2022-08-26T10:00:00Z',
    'duration': 999,
    'live': 2,
    'author': {'name': 'Lofi Girl', 'url': 'https://rumble.com/c/LofiGirl'},
    'i': 'https://cdn.example.com/rumble/live-thumb.jpg',
    'ua': {
        'hls': [{'url': 'https://cdn.example.com/rumble/live-master.m3u8', 'meta': {}}],
    },
}
RUMBLE_PAGE = (
    '<html><head><title>Rumble Page</title></head><body>'
    '<script src="https://rumble.com/embed/vb0ofn"></script>'
    '<div class="media-description">Moose description here</div>'
    '<span data-js="rumbles_up_votes">1,234</span>'
    '<span data-js="rumbles_down_votes">56</span>'
    '<script type="application/ld+json">{"@type": "VideoObject", '
    '"userInteractionCount": 98765}</script>'
    'Streamed on: <time datetime="2021-02-07T10:00:00Z">Feb 7, 2021</time>'
    '</body></html>')
RUMBLE_CH_P1 = (
    '<html><body>'
    '<a class="videostream__link" href="/vabc123-test-video.html">V1</a>'
    '<a class="videostream__link" href="/vdef456-other.html">V2</a>'
    '</body></html>')
RUMBLE_CH_P2 = (
    '<html><body>'
    '<a class="videostream__link" href="/vghi789-third.html">V3</a>'
    '</body></html>')

# ---- twitcasting (Wave 2) ----
import base64 as _b64
_TC_B64_JSON = _j({'2': [{'thumbnailUrl': 'https://cdn.example.com/twitcasting/thumb2.jpg',
                          'duration': 60000,
                          'source': {'url': 'https://cdn.example.com/twitcasting/master2.m3u8'}}]})
TC_B64_DMP = _b64.b64encode(_TC_B64_JSON.encode()).decode()[::-1]
TC_PAGE = (
    '<html><head><title>TwitCasting</title></head><body>'
    '<div id="movietitle">Live #2357609</div>'
    '<div id="authorcomment">Singer description.</div>'
    '<div class="tw-player-duration-time">0:32</div>'
    'Total : Views 1,234'
    '<span data-toggle="true" datetime="2011-08-22T10:00:24Z"></span>'
    '<div data-movie-playlist=\'{"2": [{"thumbnailUrl": '
    '"https://cdn.example.com/twitcasting/thumb.jpg", "duration": 32000, '
    '"source": {"url": "https://cdn.example.com/twitcasting/master.m3u8"}}]}\'></div>'
    '</body></html>')
TC_PAGE_B64 = (
    '<html><head><title>TwitCasting</title></head><body>'
    '<div id="movietitle">Live #3689740</div>'
    '<div id="authorcomment">B64 description.</div>'
    '<div class="tw-player-duration-time">1:00</div>'
    'Total : Views 5,678'
    '<span data-toggle="true" datetime="2012-02-11T10:00:24Z"></span>'
    '<div data-movie-playlist=\'' + TC_B64_DMP + '\'></div>'
    '</body></html>')
TC_PAGE_PASSWORD = (
    '<html><body><form method="POST">'
    '<input type="password" name="password"></form></body></html>')
# Two sources in the playlist JSON: _real_extract returns multi_video.
TC_PAGE_MULTI = (
    '<html><head><title>TwitCasting</title></head><body>'
    '<div id="movietitle">Live #2357610</div>'
    '<div id="authorcomment">Multi description.</div>'
    '<div class="tw-player-duration-time">0:50</div>'
    'Total : Views 999'
    '<span data-toggle="true" datetime="2011-08-22T10:00:24Z"></span>'
    '<div data-movie-playlist=\'{"2": [{"thumbnailUrl": '
    '"https://cdn.example.com/twitcasting/t1.jpg", "duration": 30000, '
    '"source": {"url": "https://cdn.example.com/twitcasting/m1.m3u8"}}, '
    '{"thumbnailUrl": '
    '"https://cdn.example.com/twitcasting/t2.jpg", "duration": 20000, '
    '"source": {"url": "https://cdn.example.com/twitcasting/m2.m3u8"}}]}\'></div>'
    '</body></html>')
TC_LIVE_JSON = {'is_live': True}
TC_LIVE_OFFLINE_JSON = {'is_live': False}
TC_SHOW_PAGE = (
    '<html><body><a class="tw-movie-thumbnail2" href="/ivetesangalo/movie/9999999">Live</a>'
    '</body></html>')
TC_USER_P1 = (
    '<html><body>'
    '<a class="tw-movie-thumbnail2" href="/natsuiromatsuri/movie/1111111">A</a>'
    '<a class="tw-movie-thumbnail2" href="/natsuiromatsuri/movie/2222222">B</a>'
    '<a href="/natsuiromatsuri/show/1-12345">next</a>'
    '</body></html>')
TC_USER_P2 = (
    '<html><body>'
    '<a class="tw-movie-thumbnail2" href="/natsuiromatsuri/movie/3333333">C</a>'
    '</body></html>')

# ---- mixlr (Wave 2) ----
MIXLR_EVENT = {
    'data': {'attributes': {
        'title': 'SUNCITY Live',
        'description': 'Live desc',
        'starts_at': '2025-07-08T10:00:00Z',
        'started_at': '2025-07-08T10:00:09Z',
        'concurrent_view_count': 42,
        'heart_count': 100,
        'artwork_url': 'https://cdn.example.com/mixlr/thumb.png',
        'broadcaster_id': '12345',
    }},
    'included': [{'attributes': {
        'title': 'Included Title',
        'started_at': '2025-07-08T10:00:00Z',
        'concurrent_view_count': 10,
        'heart_count': 5,
        'live': True,
        'progressive_stream_url': 'https://cdn.example.com/mixlr/stream.mp3',
    }}],
}
MIXLR_EVENT_UPCOMING = {
    'data': {'attributes': {
        'title': 'Future Event',
        'starts_at': '2025-07-09T10:00:00Z',
    }},
    'included': [],
}
MIXLR_RECORDING = {
    'data': {'attributes': {
        'file_format': 'mp3',
        'url': 'https://cdn.example.com/mixlr/rec.mp3',
        'title': 'Recording Title',
        'description': 'Rec desc',
        'created_at': '2024-02-21T18:00:00Z',
        'duration': 10968,
        'artwork_url': 'https://cdn.example.com/mixlr/rec.jpg',
        'user_id': '8659190',
    }},
}

# ---- ninecninemedia (Wave 2) ----
F4M = """<?xml version="1.0" encoding="UTF-8"?>
<manifest xmlns="http://ns.adobe.com/f4m/1.0">
  <baseURL>https://cdn.example.com/9c9/</baseURL>
  <mimeType>video/mp4</mimeType>
  <media bitrate="800" width="640" height="360" url="low.mp4"/>
  <media bitrate="2500" width="1280" height="720" url="high.mp4"/>
</manifest>"""
NC9_CONTENT = {
    'Name': 'WATCH: Truck rips ATM',
    'Desc': 'Desc here',
    'BroadcastDateTime': '2021-11-22T10:00:00Z',
    'Episode': 5,
    'Season': {'Name': 'Season 0', 'Number': 0, 'Id': 57974},
    'Media': {'Name': 'CTV News Toronto'},
    'Tags': [{'Name': 'tag1'}, {'Name': 'tag2'}],
    'Genres': [{'Name': 'News'}],
    'Images': [{'Url': 'https://cdn.example.com/9c9/thumb.jpg', 'Width': 2000, 'Height': 1125}],
    'ContentPackages': [{'Id': 999, 'Duration': 26.86}],
}
NC9_PACKAGE = {'HasClosedCaptions': True, 'Duration': 26.86}
CP24_PAGE = (
    '<html><body><script>getAuthStates("2328005", "ctv");</script></body></html>')

# ---- mit (Wave 2) ----
MIT_PAGE = (
    '<html><head><title>MIT DNA and Protein Sets</title></head><body>'
    '<!-- a comment to strip -->'
    '<script>ipadUrl: \'https://d123.cloudfront.net/\', bitrates: '
    '[{"label": "720p", "url": "mp4:video/720.mp4", "width": 1280, "bitrate": 2500}, '
    '{"label": "360p", "url": "mp4:video/360.mp4", "width": 640, "bitrate": 800}]</script>'
    '<div id="edit-title">MIT DNA and Protein Sets</div>'
    '<div id="edit-description">MIT DNA description.</div>'
    '<script>playlist: [{url: \'https://cdn.example.com/mit/thumb.jpg\'}]</script>'
    '</body></html>')
OCW_PAGE = (
    '<html><head>'
    '<meta name="WT.cg_s" content="Lecture 7: Multiple Variables">'
    '<meta name="Description" content="In this lecture, the professor discussed multiple random variables.">'
    '</head><body><script>ocw_embed_chapter_media(\'container\', '
    '\'https://www.youtube.com/watch?v=EObHWIEKGjA\', \'youtube\')</script>'
    '</body></html>')

# ---- raywenderlich (Wave 2) ----
RW_LESSON_PAGE = (
    '<html><head>'
    '<meta property="og:image" content="https://cdn.example.com/rw/thumb.jpg">'
    '</head><body><div data-vimeo-id="248377018"></div></body></html>')
RW_LESSON_API_PAGE = (
    '<html><head>'
    '<meta property="og:image" content="https://cdn.example.com/rw/videos/777/thumb.jpg">'
    '</head><body><div data-collection="{&quot;groups&quot;: [{&quot;id&quot;: 1}], '
    '&quot;contents&quot;: [{&quot;ordinal&quot;: 2, &quot;identifier&quot;: 777}]}"></div>'
    '</body></html>')
RW_VIDEO_JSON = {'video': {
    'name': 'API Lesson Title',
    'description': 'API lesson description',
    'duration': 133,
    'created_at': '2017-12-22T10:00:00Z',
    'clips': [{'provider_id': 248377019}],
}}
RW_COURSE_PAGE = (
    '<html><head>'
    '<meta property="og:title" content="Testing in iOS">'
    '</head><body>'
    '<a href="/3530-testing-in-ios/lessons/1">L1</a>'
    '<a href="/3530-testing-in-ios/lessons/2">L2</a>'
    '<a href="/3530-testing-in-ios/lessons/1">L1 dup</a>'
    '</body></html>')

# ---- rbgtum (Wave 2) ----
RBG_PAGE = (
    '<html><head><title>TUM-Live | Concepts of C++ programming (IN2377)</title></head><body>'
    '<h1>Lecture: October 18. 2022</h1>'
    '<script>"https://cdn.example.com/rbg/master.m3u8?token=abc"</script>'
    '</body></html>')
RBG_COURSE_JSON = {
    'Name': 'Funktionale Programmierung und Verifikation (IN0003)',
    'Streams': [{'ID': 111}, {'ID': 222}],
}
RBG_COURSE_PAGE = (
    '<html><head><title>TUM-Live | Web Course Title</title></head><body>'
    '<a href="/w/fpv/111">L1</a><a href="/w/fpv/222">L2</a>'
    '</body></html>')


# ---- foxnews (Wave 3) ----
FOX_FEED = {
    'channel': {'item': {
        'guid': '6320653836112',
        'title': 'Tucker Carlson joins Gutfeld!',
        'description': 'Fox desc here.',
        'pubDate': 'Fri, 17 Feb 2023 10:00:00 GMT',
        'media-group': {
            'media-content': [
                {'@attributes': {'url': 'https://cdn.example.com/fox/master.m3u8',
                                 'type': 'application/x-mpegURL', 'duration': '404'}},
                {'@attributes': {'url': 'https://cdn.example.com/fox/720.mp4',
                                 'type': 'video/mp4', 'bitrate': '2500',
                                 'fileSize': '123456', 'duration': '404'}},
            ],
            'media-thumbnail': {'@attributes': {
                'url': 'https://cdn.example.com/fox/thumb.jpg', 'width': '1280', 'height': '720'}},
            'media-subTitle': {'@attributes': {
                'href': 'https://cdn.example.com/fox/en.vtt', 'lang': 'en', 'type': 'text/vtt'}},
        },
    }},
}
FOX_ARTICLE_PAGE = (
    '<html><body><div data-video-id="5116295019001"></div></body></html>')
FOX_ARTICLE_EMBED_PAGE = (
    '<html><body><iframe src="//video.foxnews.com/v/embed.js?video_id=5748266721001">'
    '</iframe></body></html>')

# ---- prankcast (Wave 3) ----
def _nextjs(page_props):
    return ('<html><head></head><body>'
            '<script id="__NEXT_DATA__" type="application/json">'
            + _j({'props': {'pageProps': page_props}}) + '</script></body></html>')
PC_SHOWREEL = _nextjs({'ssr_data_showreel': {
    'user_name': 'Devonanustart',
    'guests_json': _j([{'name': 'Phonelosers'}]),
    'start_date': '2022-08-25T10:00:00Z',
    'end_date': '2022-08-25T12:11:58Z',
    'broadcast_title': 'Beverly is back like a heart attack!',
    'broadcast_url': 'https://cdn.example.com/prankcast/audio/',
    'recording_hash': 'abc123',
    'user_id': 4,
    'broadcast_description': '',
    'broadcast_category': 'prank',
    'broadcast_tags': 'prank call,prank,live show',
}})
PC_POST = _nextjs({'ssr_data_posts': {
    'post_title': 'Happy National Rachel Day!',
    'post_body': '',
    'post_tags': 'prank, fun, ',
    'user_id': 4,
    'user_name': 'Devonanustart',
    'post_contents_json': _j([{
        'secure_url': 'https://cdn.example.com/prankcast/post.mp3',
        'start_date': '2024-01-04 10:00:00',
        'duration': 13175,
        'category': 'prank call',
        'guests_json': '[]',
    }]),
}})

# ---- seznamzpravy (Wave 3) ----
SZN_SDN = {
    'data': {'mp4': {
        '720p': {'url': 'video/720.mp4', 'resolution': [1280, 720],
                 'bandwidth': 2500000, 'codec': 'avc1.64001f,mp4a.40.2'},
        '360p': {'url': 'video/360.mp4', 'resolution': [640, 360],
                 'bandwidth': 800000, 'codec': 'avc1.4d401e,mp4a.40.2'},
    }},
    'pls': {'dash': {'url': 'manifest.mpd'}, 'hls': {'url': 'master.m3u8'}},
}
SZN_SDN_LOC = {'Location': 'https://live-a.sdn.szn.cz/v_39/59e468fe454f8472a96af9fa?fl=mdk,5c1e2840%7C'}
SZN_ARTICLE_PAGE = (
    '<html><head>'
    '<script type="application/ld+json">{"@context": "https://schema.org", '
    '"@type": "VideoObject", "name": "Article Title", '
    '"description": "Article description."}</script>'
    '</head><body>'
    '<iframe src="//www.seznamzpravy.cz/iframe/player?duration=241&src=https%3A%2F%2Fexample.com%2Fx"></iframe>'
    '<iframe src="//www.seznamzpravy.cz/iframe/player?duration=100&src=https%3A%2F%2Fexample.com%2Fy"></iframe>'
    '</body></html>')

from urllib.parse import urlencode as _ue
SZN_URL_1 = 'https://www.seznamzpravy.cz/iframe/player?' + _ue({
    'duration': '241', 'serviceSlug': 'zpravy',
    'src': 'https://v39-a.sdn.szn.cz/v_39/vmd/5999c902ea707c67d8e267a9?fl=mdk,432f65a0%7C',
    'itemType': 'video', 'autoPlay': 'false',
    'title': 'Svět bez obalu: Čeští vojáci na misích (krátká verze)',
    'series': 'Svět bez obalu', 'serviceName': 'Seznam Zprávy',
    'poster': '//d39-a.sdn.szn.cz/d_39/c_img_F_I/R5puJ.jpeg?fl=cro,0,0,1920,1080%7Cres,1200,,1%7Cjpg,80,,1',
    'contentId': '170889', 'splVersion': 'VOD',
})
SZN_URL_2 = 'https://www.seznamzpravy.cz/iframe/player?' + _ue({
    'duration': 'null', 'serviceSlug': 'zpravy',
    'src': 'https://v39-a.sdn.szn.cz/v_39/vmd/5999c902ea707c67d8e267b?fl=mdk,432f65a0%7C',
    'itemType': 'video', 'autoPlay': 'false',
    'title': 'Live Title', 'series': 'Live Series',
    'poster': '//d39-a.sdn.szn.cz/d_39/c_img_F_I/R5puJ.jpeg?fl=cro,0,0,1920,1080%7Cres,1200,,1%7Cjpg,80,,1',
    'contentId': '185688', 'splVersion': 'VOD',
})

# ---- senategov (Wave 3) ----
SENATE_ISVP_PAGE = '<html><head><title>ISVP</title></head><body>player</body></html>'
SENATE_GOV_PAGE = (
    '<html><head>'
    '<meta property="og:title" content="Vaccines: Saving Lives, Ensuring Confidence, and Protecting Public Health | U.S. Senate Committee on Health, Education, Labor and Pensions">'
    '<meta property="og:description" content="Full Committee Hearing on September 9, 2020 at 6:00 AM">'
    '<meta property="og:image" content="https://www.help.senate.gov/assets/images/video-poster.png">'
    '<title>Vaccines: Saving Lives | HELP</title>'
    '</head><body>'
    '<iframe src="https://www.senate.gov/isvp/?auto_play=false&comm=help&filename=help090920&poster=https://www.help.senate.gov/assets/images/video-poster.png&stt=950"></iframe>'
    '</body></html>')

# ---- nfb (Wave 3) ----
def _nfb_page(player, extra='', json_ld=None):
    s = '<html><head>'
    if json_ld:
        s += ('<script type="application/ld+json">' + _j(json_ld) + '</script>')
    s += '</head><body><script>window.PLAYER_OPTIONS["player-1"] = ' + _j(player) + ';</script>'
    s += extra + '</body></html>'
    return s
NFB_FILM_PLAYER = {
    'overlay': {'url': 'https://www.nfb.ca/film/trafficopter/'},
    'source': 'https://cdn.example.com/nfb/master.m3u8',
    'dvSource': 'https://cdn.example.com/nfb/dv.m3u8',
    'poster': 'https://cdn.example.com/nfb/thumb.jpg',
}
NFB_FILM_JSONLD = {
    '@context': 'https://schema.org', '@type': 'VideoObject',
    'name': 'Trafficopter', 'description': 'Film description.',
    'duration': 'PT600S', 'uploadDate': '1972-01-01',
    'thumbnailUrl': 'https://cdn.example.com/nfb/thumb.jpg',
}
NFB_FILM_EXTRA = (
    "<script>'nfb_version_title': 'Trafficopter', 'nfb_version_year': '1972'</script>"
    '<div id="tabSynopsis"><p>Film description.</p></div>'
    '<span itemprop="director">Barrie Howells</span>')
NFB_EP = {
    'embed_url': 'https://www.nfb.ca/film/true-north-episode9-true-north-finale-making-it/',
    'description': 'We catch up with each player in the midst of their journey.',
    'thumbnail_url': 'https://cdn.example.com/nfb/ep9.jpg',
    'data_layer': {
        'episodeMaker': 'Ryan Sidhoo', 'episodeYear': 2018,
        'episodeTitle': 'Finale: Making It', 'seasonTitle': 'Season 1',
        'seriesTitle': 'True North: Inside the Rise of Toronto Basketball',
    },
}
NFB_EP_PLAYER = {
    'overlay': {'url': 'https://www.nfb.ca/film/true-north-episode9-true-north-finale-making-it/'},
    'source': 'https://cdn.example.com/nfb/master.m3u8',
    'poster': 'https://cdn.example.com/nfb/ep9.jpg',
}
NFB_EP2 = dict(NFB_EP, **{
    'embed_url': 'https://www.nfb.ca/film/true-north-episode1-true-north-beginnings/',
    'description': 'Episode 1 description.',
    'thumbnail_url': 'https://cdn.example.com/nfb/ep1.jpg',
    'data_layer': dict(NFB_EP['data_layer'], episodeTitle='Beginnings'),
})
NFB_OTHER_EP = {
    'embed_url': 'https://example.com/other-video',
    'description': 'Not an NFB video.',
    'thumbnail_url': 'https://example.com/other.jpg',
    'data_layer': {'episodeMaker': 'Someone'},
}
NFB_NORTH_EP = {
    'embed_url': 'https://www.nfb.ca/film/north-star-episode-1-observation/',
    'description': 'North Star episode description.',
    'thumbnail_url': 'https://cdn.example.com/nfb/north1.jpg',
    'data_layer': {
        'episodeMaker': 'Patrick Bossé', 'episodeYear': 2023,
        'episodeTitle': 'Observation', 'seasonTitle': 'Season 1',
        'seriesTitle': 'North Star',
    },
}
NFB_NORTH_PLAYER = {
    'overlay': {'url': 'https://www.nfb.ca/film/north-star-episode-1-observation/'},
    'source': 'https://cdn.example.com/nfb/master.m3u8',
    'poster': 'https://cdn.example.com/nfb/north1.jpg',
}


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
    # ebay
    if url.startswith('https://www.ebay.com/itm/123456789012'):
        return FakeResponse(EBAY_PAGE, url)
    if url.startswith('https://www.ebay.com/ebaylive/events/EV123'):
        return FakeResponse(ebay_live_page(EBAY_LIVE_RECORDED), url)
    if url.startswith('https://www.ebay.com/ebaylive/events/EV124'):
        return FakeResponse(ebay_live_page(EBAY_LIVE_UPCOMING), url)
    if url.startswith('https://www.ebay.com/ebaylive/events/EV125'):
        return FakeResponse(ebay_live_page(EBAY_LIVE_LIVE, EBAY_LIVE_APP_CONTEXT), url)
    if url.startswith('https://config.shoplive.cloud/key1/ev999.json'):
        return FakeResponse(_j(EBAY_LIVE_SHOPLIVE), url)
    if url.startswith('https://cdn.example.com/ebay/master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/ebay/manifest.mpd'):
        return FakeResponse(MPD, url)
    if url.startswith('https://cdn.example.com/ebaylive/master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/ebaylive/live-master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    # wsj
    if url.startswith('http://video-api.wsj.com/api-video/find_all_videos.asp'):
        return FakeResponse(_j(WSJ_JSON), url)
    if url.startswith('https://www.wsj.com/articles/test-article'):
        return FakeResponse(WSJ_ARTICLE_PAGE, url)
    if url.startswith('https://cdn.example.com/wsj/master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    # s4c
    if url.startswith('https://www.s4c.cymru/df/full_prog_details'):
        return FakeResponse(_j(S4C_DETAILS), url)
    if url.startswith('https://player-api.s4c-cdn.co.uk/player-configuration/prod'):
        return FakeResponse(_j(S4C_PLAYER_CONFIG), url)
    if url.startswith('https://player-api.s4c-cdn.co.uk/streaming-urls/prod'):
        return FakeResponse(_j(S4C_STREAMING), url)
    if url.startswith('https://www.s4c.cymru/df/series_details'):
        return FakeResponse(_j(S4C_SERIES), url)
    if url.startswith('https://cdn.example.com/s4c/master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    # ruv
    if url.startswith('https://www.ruv.is/node/test123'):
        return FakeResponse(RUV_PAGE, url)
    if url.startswith('https://www.ruv.is/gql/'):
        return FakeResponse(_j(RUV_SPILA), url)
    if url.startswith('https://cdn.example.com/ruv/master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/ruv/spila/master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    # lastfm
    if url.startswith('https://www.last.fm/music/Artist/Album/TrackName'):
        return FakeResponse(LASTFM_TRACK_PAGE, url)
    if url.startswith('https://www.last.fm/tag/rock'):
        if 'page=2' in url:
            return FakeResponse(LASTFM_TAG_P2, url)
        return FakeResponse(LASTFM_TAG_P1, url)
    if url.startswith('https://www.last.fm/user/someuser/playlists/abc123'):
        if 'page=2' in url:
            return FakeResponse(LASTFM_TAG_P2, url)
        return FakeResponse(LASTFM_USER_P1, url)
    # cnn
    if url.startswith('https://edition.cnn.com/2024/06/11/politics/video/test-video-digvid'):
        return FakeResponse(CNN_PAGE, url)
    if url.startswith('https://edition.cnn.com/2026/01/06/media/single-video-digvid'):
        return FakeResponse(CNN_PAGE_SINGLE, url)
    if url.startswith('https://fave.api.cnn.io/v1/video'):
        return FakeResponse(_j(CNN_FAVE), url)
    if url.startswith('https://medium.ngtv.io/v2/media/me111/desktop'):
        return FakeResponse(_j(CNN_MEDIUM), url)
    if url.startswith('https://medium.ngtv.io/v2/media/me222/desktop'):
        return FakeResponse(_j(CNN_MEDIUM_EMPTY), url)
    if url.startswith('https://medium.ngtv.io/v2/media/me333/desktop'):
        return FakeResponse(_j(CNN_MEDIUM_EMPTY), url)
    if url.startswith('https://cdn.example.com/cnn/master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://www.cnnindonesia.com/ekonomi/20220909212635-89-845885/'):
        return FakeResponse(CNN_ID_PAGE, url)
    # europa
    if url.startswith('http://ec.europa.eu/avservices/video/player/playlist.cfm'):
        return FakeResponse(EUROPA_XML, url)
    if url.startswith('https://multimedia.europarl.europa.eu/en/webstreaming/plenary-session_20220914-0900-PLENARY'):
        return FakeResponse(EUROPARL_PAGE, url)
    if url.startswith('https://acs-api.europarl.connectedviews.eu/api/FullMeeting'):
        return FakeResponse(_j(EUROPARL_JSON), url)
    if url.startswith('https://cdn.example.com/europarl/master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    # rumble (Wave 2)
    if url.startswith('https://rumble.com/embedJS/u3/'):
        if 'v=v1essrt' in url:
            return FakeResponse(_j(RUMBLE_EMBED_LIVE), url)
        return FakeResponse(_j(RUMBLE_EMBED), url)
    if url.startswith('https://www.rumble.com/vdmum1-moose-the-dog.html'):
        return FakeResponse(RUMBLE_PAGE, url)
    if url.startswith('https://rumble.com/c/Styxhexenhammer666'):
        if 'page=2' in url:
            return FakeResponse(RUMBLE_CH_P2, url)
        if 'page=3' in url:
            # Emulate a real 404: RumbleChannelIE breaks only on an
            # ExtractorError whose cause is an HTTPError with status 404.
            from yt_dlp.networking.exceptions import HTTPError
            class _Resp:
                status = 404
                reason = 'Not Found'
            raise ExtractorError('HTTP Error 404: Not Found',
                                 cause=HTTPError(_Resp()))
        return FakeResponse(RUMBLE_CH_P1, url)
    if url.startswith('https://cdn.example.com/rumble/master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/rumble/live-master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    # twitcasting (Wave 2)
    if url.startswith('https://twitcasting.tv/ivetesangalo/movie/2357609'):
        return FakeResponse(TC_PAGE, url)
    if url.startswith('https://twitcasting.tv/ivetesangalo/movie/2357610'):
        return FakeResponse(TC_PAGE_MULTI, url)
    if url.startswith('https://twitcasting.tv/mttbernardini/movie/3689740'):
        return FakeResponse(TC_PAGE_B64, url)
    if url.startswith('https://twitcasting.tv/someone/movie/1'):
        return FakeResponse(TC_PAGE_PASSWORD, url)
    if url.startswith('https://frontendapi.twitcasting.tv/watch/user/ivetesangalo'):
        return FakeResponse(_j(TC_LIVE_JSON), url)
    if url.startswith('https://frontendapi.twitcasting.tv/watch/user/c:unusedlive'):
        return FakeResponse(_j(TC_LIVE_OFFLINE_JSON), url)
    if url.startswith('https://twitcasting.tv/ivetesangalo/show/'):
        return FakeResponse(TC_SHOW_PAGE, url)
    if url.startswith('https://twitcasting.tv/natsuiromatsuri/show/1-12345'):
        return FakeResponse(TC_USER_P2, url)
    if url.startswith('https://twitcasting.tv/natsuiromatsuri/show'):
        return FakeResponse(TC_USER_P1, url)
    if url.startswith('https://cdn.example.com/twitcasting/master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/twitcasting/master2.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/twitcasting/m1.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/twitcasting/m2.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    # mixlr (Wave 2)
    if url.startswith('https://cdn.example.com/mixlr/stream.mp3'):
        return FakeResponse('', url)
    if url.startswith('https://api.mixlr.com/v3/channels/suncity-104-9fm/events/4387115'):
        return FakeResponse(_j(MIXLR_EVENT), url)
    if url.startswith('https://api.mixlr.com/v3/channels/brcountdown/events/4395480'):
        return FakeResponse(_j(MIXLR_EVENT_UPCOMING), url)
    if url.startswith('https://api.mixlr.com/v3/channels/biblewayng/recordings/2375193'):
        return FakeResponse(_j(MIXLR_RECORDING), url)
    # ninecninemedia (Wave 2)
    if url.startswith('http://capi.9c9media.com/destinations/ctv/platforms/desktop/contents/2328005/contentpackages/999/manifest.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('http://capi.9c9media.com/destinations/ctv/platforms/desktop/contents/2328005/contentpackages/999/manifest.f4m'):
        return FakeResponse(F4M, url)
    if url.startswith('http://capi.9c9media.com/destinations/ctv/platforms/desktop/contents/2328005/contentpackages/999/manifest.mpd'):
        return FakeResponse(MPD, url)
    if url.startswith('http://capi.9c9media.com/destinations/ctv/platforms/desktop/contents/2328005/'):
        if 'contentpackages/999/' in url:
            return FakeResponse(_j(NC9_PACKAGE), url)
        return FakeResponse(_j(NC9_CONTENT), url)
    if url.startswith('https://www.cp24.com/news/video-shows-atm'):
        return FakeResponse(CP24_PAGE, url)
    # mit (Wave 2)
    if url.startswith('http://techtv.mit.edu/videos/25418'):
        return FakeResponse(MIT_PAGE, url)
    if url.startswith('http://ocw.mit.edu/courses/electrical-engineering-and-computer-science/6-041'):
        return FakeResponse(OCW_PAGE, url)
    # raywenderlich (Wave 2)
    if url.startswith('https://www.raywenderlich.com/3530-testing-in-ios/lessons/1'):
        return FakeResponse(RW_LESSON_PAGE, url)
    if url.startswith('https://www.raywenderlich.com/3530-testing-in-ios/lessons/2'):
        return FakeResponse(RW_LESSON_API_PAGE, url)
    if url.startswith('https://videos.raywenderlich.com/api/v1/videos/777.json'):
        return FakeResponse(_j(RW_VIDEO_JSON), url)
    if url.startswith('https://www.raywenderlich.com/3530-testing-in-ios'):
        return FakeResponse(RW_COURSE_PAGE, url)
    # rbgtum (Wave 2)
    if url.startswith('https://live.rbg.tum.de/w/cpp/22128'):
        return FakeResponse(RBG_PAGE, url)
    if url.startswith('https://live.rbg.tum.de/api/courses/fpv/'):
        return FakeResponse(_j(RBG_COURSE_JSON), url)
    if url.startswith('https://live.rbg.tum.de/old/course/2022/S/fpv'):
        return FakeResponse(RBG_COURSE_PAGE, url)
    if url.startswith('https://cdn.example.com/rbg/master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    # foxnews (Wave 3)
    if url.startswith('https://api.foxnews.com/v3/video-player/6320653836112'):
        return FakeResponse('uid_6320653836112(' + _j(FOX_FEED) + ')', url)
    if url.startswith('https://cdn.example.com/fox/master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://www.foxnews.com/politics/2016/09/08/buzz-about-bud'):
        return FakeResponse(FOX_ARTICLE_PAGE, url)
    if url.startswith('https://www.foxnews.com/us/2018/03/09/parkland-survivor'):
        return FakeResponse(FOX_ARTICLE_EMBED_PAGE, url)
    # prankcast (Wave 3)
    if url.startswith('https://prankcast.com/Devonanustart/showreel/1561-'):
        return FakeResponse(PC_SHOWREEL, url)
    if url.startswith('https://prankcast.com/devonanustart/posts/6214-'):
        return FakeResponse(PC_POST, url)
    # seznamzpravy (Wave 3)
    if url.startswith('https://v39-a.sdn.szn.cz/v_39/vmd/5999c902ea707c67d8e267a9'):
        return FakeResponse(_j(SZN_SDN), url)
    if url.startswith('https://v39-a.sdn.szn.cz/v_39/vmd/5999c902ea707c67d8e267b'):
        return FakeResponse(_j(SZN_SDN_LOC), url)
    if url.startswith('https://live-a.sdn.szn.cz/v_39/59e468fe454f8472a96af9fa'):
        return FakeResponse(_j(SZN_SDN), url)
    if url.startswith('https://v39-a.sdn.szn.cz/v_39/vmd/master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://live-a.sdn.szn.cz/v_39/master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/szn/master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://www.seznamzpravy.cz/clanek/jejich-svet'):
        return FakeResponse(SZN_ARTICLE_PAGE, url)
    # senategov (Wave 3)
    if url.startswith('http://www.senate.gov/isvp/?comm=judiciary'):
        return FakeResponse(SENATE_ISVP_PAGE, url)
    if url.startswith('https://www-senate-gov-msl3archive.akamaized.net/judiciary/judiciary031715_1/master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://www.help.senate.gov/hearings/vaccines-saving-lives'):
        return FakeResponse(SENATE_GOV_PAGE, url)
    if url.startswith('https://www.senate.gov/isvp/?auto_play=false&comm=help'):
        return FakeResponse(SENATE_ISVP_PAGE, url)
    if url.startswith('https://www-senate-gov-msl3archive.akamaized.net/help/help090920_1/master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    # nfb (Wave 3)
    if url.startswith('https://www.nfb.ca/film/trafficopter/'):
        return FakeResponse(_nfb_page(NFB_FILM_PLAYER, NFB_FILM_EXTRA, NFB_FILM_JSONLD), url)
    if url.startswith('https://www.nfb.ca/series/true-north-inside-the-rise-of-toronto-basketball/season1/episode9/'):
        return FakeResponse(_nfb_page(
            NFB_EP_PLAYER,
            '<script>episodesData: ' + _j({'ep9': NFB_EP}) + '</script>'), url)
    if url.startswith('https://www.nfb.ca/film/north-star-episode-1-observation/'):
        return FakeResponse(_nfb_page(
            NFB_NORTH_PLAYER,
            '<script>episodesData: ' + _j({'ep1': NFB_NORTH_EP}) + '</script>'),
            'https://www.nfb.ca/series/north-star/season1/episode1/')
    if url.startswith('https://www.nfb.ca/series/true-north-inside-the-rise-of-toronto-basketball/season1/episode1'):
        return FakeResponse(_nfb_page(
            NFB_EP_PLAYER,
            '<script>episodesData: ' + _j({'ep9': NFB_EP, 'ep1': NFB_EP2, 'other': NFB_OTHER_EP}) + '</script>'), url)
    if url.startswith('https://cdn.example.com/nfb/master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/nfb/dv.m3u8'):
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


def get_ie(key):
    from yt_dlp.extractor.ebay import EbayIE, EbayLiveIE
    from yt_dlp.extractor.wsj import WSJIE, WSJArticleIE
    from yt_dlp.extractor.s4c import S4CIE, S4CSeriesIE
    from yt_dlp.extractor.ruv import RuvIE, RuvSpilaIE
    from yt_dlp.extractor.lastfm import LastFMIE, LastFMPlaylistIE, LastFMUserIE
    from yt_dlp.extractor.cnn import CNNIE, CNNIndonesiaIE
    from yt_dlp.extractor.europa import EuropaIE, EuroParlWebstreamIE
    from yt_dlp.extractor.rumble import RumbleEmbedIE, RumbleIE, RumbleChannelIE
    from yt_dlp.extractor.twitcasting import TwitCastingIE, TwitCastingLiveIE, TwitCastingUserIE
    from yt_dlp.extractor.mixlr import MixlrIE, MixlrRecoringIE
    from yt_dlp.extractor.ninecninemedia import NineCNineMediaIE, CPTwentyFourIE
    from yt_dlp.extractor.mit import TechTVMITIE, OCWMITIE
    from yt_dlp.extractor.raywenderlich import RayWenderlichIE, RayWenderlichCourseIE
    from yt_dlp.extractor.rbgtum import RbgTumIE, RbgTumCourseIE, RbgTumNewCourseIE
    from yt_dlp.extractor.foxnews import FoxNewsIE, FoxNewsVideoIE, FoxNewsArticleIE
    from yt_dlp.extractor.prankcast import PrankCastIE, PrankCastPostIE
    from yt_dlp.extractor.seznamzpravy import SeznamZpravyIE, SeznamZpravyArticleIE
    from yt_dlp.extractor.senategov import SenateGovIE, SenateISVPIE
    from yt_dlp.extractor.nfb import NFBIE, NFBSeriesIE
    return {
        'ebay': (EbayIE, 'https://www.ebay.com/itm/123456789012'),
        'ebaylive-recorded': (EbayLiveIE, 'https://www.ebay.com/ebaylive/events/EV123'),
        'ebaylive-upcoming': (EbayLiveIE, 'https://www.ebay.com/ebaylive/events/EV124'),
        'ebaylive-live': (EbayLiveIE, 'https://www.ebay.com/ebaylive/events/EV125'),
        'wsj': (WSJIE, 'https://video-api.wsj.com/api-video/player/iframe.html?guid=' + WSJ_GUID),
        'wsj-article': (WSJArticleIE, 'https://www.wsj.com/articles/test-article'),
        's4c': (S4CIE, 'https://www.s4c.cymru/clic/programme/12345'),
        's4c-series': (S4CSeriesIE, 'https://www.s4c.cymru/clic/series/777'),
        'ruv': (RuvIE, 'https://www.ruv.is/node/test123'),
        'ruv-spila': (RuvSpilaIE, 'https://www.ruv.is/sjonvarp/spila/ithrottir/30657/9jcnd4'),
        'lastfm': (LastFMIE, 'https://www.last.fm/music/Artist/Album/TrackName'),
        'lastfm-playlist': (LastFMPlaylistIE, 'https://www.last.fm/tag/rock'),
        'lastfm-user': (LastFMUserIE, 'https://www.last.fm/user/someuser/playlists/abc123'),
        'cnn': (CNNIE, 'https://edition.cnn.com/2024/06/11/politics/video/test-video-digvid'),
        'cnn-single': (CNNIE, 'https://edition.cnn.com/2026/01/06/media/single-video-digvid'),
        'cnn-indonesia': (CNNIndonesiaIE, 'https://www.cnnindonesia.com/ekonomi/20220909212635-89-845885/alasan-harga-bbm'),
        'europa': (EuropaIE, 'http://ec.europa.eu/avservices/video/player.cfm?sitelang=fr&ref=I107758'),
        'europarl': (EuroParlWebstreamIE, 'https://multimedia.europarl.europa.eu/en/webstreaming/plenary-session_20220914-0900-PLENARY'),
        'rumble-embed': (RumbleEmbedIE, 'https://rumble.com/embed/v5pv5f'),
        'rumble-embed-live': (RumbleEmbedIE, 'https://rumble.com/embed/v1essrt'),
        'rumble': (RumbleIE, 'https://www.rumble.com/vdmum1-moose-the-dog.html'),
        'rumble-channel': (RumbleChannelIE, 'https://rumble.com/c/Styxhexenhammer666'),
        'twitcasting': (TwitCastingIE, 'https://twitcasting.tv/ivetesangalo/movie/2357609'),
        'twitcasting-multi': (TwitCastingIE, 'https://twitcasting.tv/ivetesangalo/movie/2357610'),
        'twitcasting-b64': (TwitCastingIE, 'https://twitcasting.tv/mttbernardini/movie/3689740'),
        'twitcasting-password': (TwitCastingIE, 'https://twitcasting.tv/someone/movie/1'),
        'twitcasting-live': (TwitCastingLiveIE, 'https://twitcasting.tv/ivetesangalo'),
        'twitcasting-live-offline': (TwitCastingLiveIE, 'https://twitcasting.tv/c:unusedlive'),
        'twitcasting-user': (TwitCastingUserIE, 'https://twitcasting.tv/natsuiromatsuri/show'),
        'mixlr': (MixlrIE, 'https://suncity-104-9fm.mixlr.com/events/4387115'),
        'mixlr-upcoming': (MixlrIE, 'https://brcountdown.mixlr.com/events/4395480'),
        'mixlr-recording': (MixlrRecoringIE, 'https://biblewayng.mixlr.com/recordings/2375193'),
        'ninecnine': (NineCNineMediaIE, '9c9media:ctv:2328005'),
        'cp24': (CPTwentyFourIE, 'https://www.cp24.com/news/video-shows-atm-being-ripped-out-of-business-by-pickup-truck-driver-in-mississauga-1.5676877'),
        'mit-techtv': (TechTVMITIE, 'http://techtv.mit.edu/videos/25418-mit-dna-learning-center-set'),
        'mit-ocw': (OCWMITIE, 'http://ocw.mit.edu/courses/electrical-engineering-and-computer-science/6-041-probabilistic-systems-analysis-and-applied-probability-fall-2010/video-lectures/lecture-7-multiple-variables-expectations-independence/'),
        'raywenderlich': (RayWenderlichIE, 'https://www.raywenderlich.com/3530-testing-in-ios/lessons/1'),
        'raywenderlich-api': (RayWenderlichIE, 'https://www.raywenderlich.com/3530-testing-in-ios/lessons/2'),
        'raywenderlich-course': (RayWenderlichCourseIE, 'https://www.raywenderlich.com/3530-testing-in-ios'),
        'rbg': (RbgTumIE, 'https://live.rbg.tum.de/w/cpp/22128'),
        'rbg-course': (RbgTumCourseIE, 'https://live.rbg.tum.de/old/course/2022/S/fpv'),
        'rbg-newcourse': (RbgTumNewCourseIE, 'https://live.rbg.tum.de/?year=2022&term=S&slug=fpv&view=3'),
        'foxnews': (FoxNewsIE, 'https://video.foxnews.com/v/6320653836112'),
        'foxnews-video': (FoxNewsVideoIE, 'https://www.foxnews.com/video/6328632286112'),
        'foxnews-article': (FoxNewsArticleIE, 'https://www.foxnews.com/politics/2016/09/08/buzz-about-bud'),
        'foxnews-article-embed': (FoxNewsArticleIE, 'https://www.foxnews.com/us/2018/03/09/parkland-survivor'),
        'prankcast': (PrankCastIE, 'https://prankcast.com/Devonanustart/showreel/1561-beverly-is-back-like-a-heart-attack'),
        'prankcast-post': (PrankCastPostIE, 'https://prankcast.com/devonanustart/posts/6214-happy-national-rachel-day'),
        'seznamzpravy': (SeznamZpravyIE, SZN_URL_1),
        'seznamzpravy-loc': (SeznamZpravyIE, SZN_URL_2),
        'seznamzpravy-article': (SeznamZpravyArticleIE, 'https://www.seznamzpravy.cz/clanek/jejich-svet-na-nas-utoci-je-lepsi-branit-se-na-jejich-pisecku-rika-reziser-a-major-v-zaloze-marhoul-35990'),
        'senate-isvp': (SenateISVPIE, 'http://www.senate.gov/isvp/?comm=judiciary&type=live&stt=&filename=judiciary031715&auto_play=false&wmode=transparent&poster=http%3A%2F%2Fwww.judiciary.senate.gov%2Fthemes%2Fjudiciary%2Fimages%2Fvideo-poster-flash-fit.png'),
        'senate-gov': (SenateGovIE, 'https://www.help.senate.gov/hearings/vaccines-saving-lives-ensuring-confidence-and-protecting-public-health'),
        'nfb': (NFBIE, 'https://www.nfb.ca/film/trafficopter/'),
        'nfb-episode': (NFBIE, 'https://www.nfb.ca/series/true-north-inside-the-rise-of-toronto-basketball/season1/episode9/'),
        'nfb-episode-redirect': (NFBIE, 'https://www.nfb.ca/film/north-star-episode-1-observation/'),
        'nfb-series': (NFBSeriesIE, 'https://www.nfb.ca/series/true-north-inside-the-rise-of-toronto-basketball/'),
    }[key]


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
