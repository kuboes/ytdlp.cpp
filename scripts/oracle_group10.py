"""Oracle for the C++ group10 port: run Python yt-dlp's real extractors
on the same fixtures the C++ tests embed, and dump JSON.

Usage: python3 cpp/scripts/oracle_group10.py [case ...]
"""
import base64
import io
import json
import os
import sys
from urllib.parse import parse_qs, urlparse

sys.path.insert(0, '/home/hatch/workspace/yt-dlp-cpp/yt-dlp-src')
sys.path.insert(0, '/home/hatch/workspace/yt-dlp-cpp/yt-dlp-src/test')
from test.helper import FakeYDL
from yt_dlp.extractor.common import InfoExtractor
from yt_dlp.utils import ExtractorError, jwt_encode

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

AMP_FEED = """{"channel": {"item": {"guid": "20411932", "title": "ABC Title", "description": "ABC description", "pubDate": "Sun, 29 Sep 2013 12:30:00 GMT", "media-group": {"media-content": {"@attributes": {"url": "https://cdn.example.com/abc.m3u8", "type": "application/x-mpegURL", "duration": "180"}}, "media-thumbnail": {"@attributes": {"url": "https://cdn.example.com/abc.jpg", "width": "640", "height": "360"}}}}}}"""

ABCNEWS_PAGE = """<html><head></head><body>
<script>window['__abcnews__'] = {"page": {"content": {"story": {"everscroll": [{"articleContents": {"headline": "Story Headline", "subHead": "Story subhead", "inlines": [{"type": "video", "id": "38897857", "imgSrc": "https://cdn.example.com/inline.jpg", "description": "Inline desc", "duration": "3:00"}, {"type": "iframe", "attrs": {"src": "https://www.youtube.com/embed/xyz123"}}]}, "featuredVideo": {"id": "38897857", "name": "Featured Name", "video": {"feed": "http://abcnews.go.com/video/embed?id=38897857"}, "images": "https://cdn.example.com/feat.jpg", "description": "Featured desc", "uploadDate": "2016-05-05T12:00:00Z", "duration": "180"}}]}}}};</script>
</body></html>"""

ABCOTVS_API = """{"data": {"featuredMedia": {"video": {"id": "472548", "title": "East Bay museum celebrates synthesized music", "linkText": "link text", "description": "ABCOTVS description here", "image": {"source": "https://cdn.example.com/abc7.jpg"}, "date": 1421118520, "length": 120, "m3u8": "https://cdn.example.com/abc7.m3u8?token=x", "mp4": "https://cdn.example.com/abc7.mp4"}}}}"""

ABCOTVS_CLIPS_API = """{"results": [{"title": "SpaceX launch pad explosion destroys rocket, satellite", "videoURL": "https://cdn.example.com/clips.m3u8?x=1", "description": "Clips description here", "thumbnailURL": "https://cdn.example.com/clips.jpg", "duration": 300, "pubDate": 1472756695}]}"""

ADOBETV_PAGE = """<html><body><script>var bridge = {"title": "New experience with Acrobat DC", "description": "New experience with Acrobat DC", "video": {"poster": "https://cdn.example.com/adobe.jpg"}, "sources": [{"format": "mp4", "src": "https://cdn.example.com/adobe-720.mp4", "duration": 248522, "kilobytes": 12345, "label": "720p", "height": 720, "bitrate": 1000, "width": 1280}, {"format": "hls", "src": "https://cdn.example.com/adobe.m3u8", "duration": 248522, "kilobytes": 0, "label": "hls", "height": 0, "bitrate": 0, "width": 0}], "translations": [{"language_w3c": "en", "vttPath": "https://cdn.example.com/adobe-en.vtt"}]};</script></body></html>"""

AEONCO_PAGE = """<html><head>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "embedUrl": "https://player.vimeo.com/video/1284717", "name": "Brilliant Noise"}</script>
</head><body></body></html>"""

def _b64u(b):
    return base64.urlsafe_b64encode(b).rstrip(b'=').decode()

_AG_TOKEN = _b64u(b'{"alg":"HS256","typ":"JWT"}') + '.' + _b64u(json.dumps({"exp": 9999999999}).encode()) + '.sig'
AGALEGA_TOKEN_API = json.dumps({"access": _AG_TOKEN})
AGALEGA_CONTENT_API = """{"name": "Roberto e Angel Martin", "description": "Agalega description here", "short_description": "Agalega short", "image": "https://cdn.example.com/ag.jpg"}"""
AGALEGA_RESOURCE_API = """{"results": [{"media_url": "https://cdn.example.com/ag.m3u8"}]}"""

ALJAZEERA_GRAPHQL = """{"data": {"article": {"video": {"id": "6280641530001", "accountId": "911432371001", "playerId": "csvTfAlKW"}}}}"""
ALJAZEERA_GRAPHQL_NULL = """{"data": {"article": {"video": null}}}"""
ALJAZEERA_FALLBACK_PAGE = """<html><body><iframe src="https://players.brightcove.net/12345/abc_default/index.html?videoId=999"></iframe></body></html>"""

ALLOCINE_MODEL_PAGE = """<html><head>
<meta property="og:description" content="Allocine description here"/>
<meta property="og:image" content="https://cdn.example.com/allocine.jpg"/>
</head><body>
<div data-model="{&quot;videos&quot;: [{&quot;title&quot;: &quot;Allocine Title&quot;, &quot;sources&quot;: {&quot;ld&quot;: &quot;https://cdn.example.com/19546517_ld.mp4&quot;, &quot;hd&quot;: &quot;https://cdn.example.com/19546517_hd.mp4&quot;}, &quot;duration&quot;: 39, &quot;view_count&quot;: 123, &quot;added_at&quot;: {&quot;date&quot;: &quot;2014-07-02 12:00:00&quot;}}]}"></div>
</body></html>"""

ALLOCINE_API_PAGE = """<html><head>
<title>Allocine API Title - AlloCiné</title>
<meta property="og:description" content="Allocine API description here"/>
<meta property="og:image" content="https://cdn.example.com/allocine2.jpg"/>
</head><body></body></html>"""
ALLOCINE_WS_API = """{"video": {"ldPath": "https://cdn.example.com/allocine-ld.mp4", "hdPath": "https://cdn.example.com/allocine-hd.mp4", "other": "x"}}"""

ALTCENSORED_PAGE = """<html><body>
<a href="/category/12">News &amp; Politics</a>
<p>YouTube Views: 1,234</p>
</body></html>"""

ALTCENSORED_CHANNEL_PAGE = """<html><head>
<meta name="altcen_title" content="Virginie Vota"/>
</head><body>
<a href="/channel/UCFPTO55xxHqFqkzRZHu4kcw/page/2">2</a>
</body></html>"""
ALTCENSORED_CHANNEL_P1 = """<html><body>
<a href="/watch?v=aaa111">one</a>
<a href="/watch?v=bbb222">two</a>
</body></html>"""
ALTCENSORED_CHANNEL_P2 = """<html><body>
<a href="/watch?v=bbb222">two again</a>
<a href="/watch?v=ccc333">three</a>
</body></html>"""

ALURA_VIDEO_API = """[{"mp4": "https://cdn.example.com/alura.m3u8"}]"""
ALURA_MASTER = """#EXTM3U
#EXT-X-VERSION:3
#EXT-X-STREAM-INF:BANDWIDTH=2500000,RESOLUTION=1280x720,CODECS="avc1.64001f,mp4a.40.2"
alura-hd.mp4.m3u8
"""
ALURA_PAGE = """<html><body>
<span class="task-body-header-title-text">Referências, ref-set e alter</span>
</body></html>"""
ALURA_COURSE_PAGE = """<html><body>
<h1>Course <strong>Course Title Here</strong></h1>
<a class="courseSectionList-section" href="/course/clojure-mutabilidade-com-atoms-e-refs/section/1">Section 1</a>
</body></html>"""
ALURA_SECTION_PAGE = """<html><body>
<a class="task-menu-nav-item-link-VIDEO" href="/course/clojure-mutabilidade-com-atoms-e-refs/task/60095">Video 1</a>
<h3 class="task-menu-section-title-text">Chapter One</h3>
<span class="task-menu-section-title-number"><strong>1</strong></span>
</body></html>"""

AMADEUS_NUXT_PAGE = """<html><body>
<script>window.__NUXT__=(function(a){return {fetch:{"0":{"item":{"video":"5576678021301411311","title":"Amadeus Title","description":"Amadeus desc","date":"2023-09-18T12:00:00+08:00","view":42}}}}}(1))</script>
</body></html>"""
AMADEUS_API = """{"videoInfo": {"basicInfo": {"name": "Jieon Park - Test"}, "sourceVideo": {"floatDuration": 1264.8, "transcodeList": [{"url": "https://cdn.example.com/amadeus-720.mp4", "definition": 20, "width": 1280, "height": 720, "totalSize": 123456, "videoStreamList": [{"codec": "h264", "fps": 30}], "audioStreamList": [{"codec": "aac"}]}]}, "coverInfo": {"coverUrl": "https://cdn.example.com/amadeus.jpg"}}}"""

AMARA_API = """{"title": "Why jury trials are becoming less common", "all_urls": ["https://www.youtube.com/watch?v=h6ZuVdvYnfE"], "languages": [{"code": "en", "subtitles_uri": "https://amara.org/api/videos/jVx79ZKGK1ky/languages/en/subtitles/", "published": true}], "description": "Amara description here", "thumbnail": "https://cdn.example.com/amara.jpg", "duration": 300, "created": "2016-08-13T12:00:00Z"}"""

AOL_API = """{"response": {"statusText": "Ok", "data": {"title": "AOL Title", "duration": 300, "publishDate": 1395405060, "views": 1234, "description": "AOL description here", "videoOwner": "Newsy Studio", "videoMasterPlaylist": "https://cdn.example.com/aol.m3u8", "renditions": [{"url": "https://cdn.example.com/aol-640x360.mp4", "format": "mp4", "quality": "360p"}, {"url": "https://cdn.example.com/aol-hls.m3u8", "format": "m3u8", "quality": "hls"}]}}}"""

APA_PAGE = """<html><body><script>var player = {"title": "APA Title", "description": "APA description here", "poster": "https://cdn.example.com/apa.jpg", "hls": "https://cdn.example.com/apa.m3u8", "progressive": "https://cdn.example.com/apa-720.mp4"};</script></body></html>"""
APA_JW_PAGE = """<html><body><script>var player = {mediaId: "abcd1234", title: "APA JW Title"};</script></body></html>"""

APARAT_PAGE = """<html><head>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "Aparat Title", "description": "Aparat description here", "uploadDate": "2013-12-18T12:00:00Z"}</script>
</head><body>
<script>options = {"multiSRC": [[{"src": "https://cdn.example.com/aparat-720.mp4", "type": "video/mp4", "label": "720p"}, {"src": "https://cdn.example.com/aparat.m3u8", "type": "application/vnd.apple.mpegurl", "label": "hls"}]], "poster": "https://cdn.example.com/aparat.jpg", "duration": 231};</script>
</body></html>"""

_APPLE_HEADER = jwt_encode({}, '', headers={'typ': 'JWT', 'alg': 'ES256', 'kid': 'WebPlayKid'}).split('.')[0]
_APPLE_TOKEN = _APPLE_HEADER + '.' + _b64u(json.dumps({"exp": 9999999999}).encode()) + '.sig'
APPLECONNECT_PAGE = """<html><head>
<meta property="og:image" content="https://cdn.example.com/apple.jpg"/>
<script src="/assets/index~abc123def456.js"></script>
</head><body></body></html>"""
APPLECONNECT_JS = 'var token = "' + _APPLE_TOKEN + '";\n'
APPLECONNECT_API = """{"data": [{"attributes": {"name": "Energy", "durationInMilliseconds": 177911, "uploadDate": "2015-07-10", "artistName": "Drake", "postUrl": "https://music.apple.com/us/post/1018290019", "assetTokens": {"sdVideo": "https://cdn.example.com/apple-sd.m4v", "720pHdVideo": "https://cdn.example.com/apple-720.m4v"}}}]}"""

APPLEPODCASTS_PAGE = """<html><head>
<meta property="og:image" content="https://cdn.example.com/pod-thumb.jpg"/>
</head><body>
<script id="serialized-server-data" type="application/json">{"data": [{"data": {"headerButtonItems": [{"$kind": "share", "modelType": "EpisodeLockup", "model": {"title": "URBANA PODCAST 724 BY DAVID PENN", "summary": "Podcast description here", "playAction": {"episodeOffer": {"streamUrl": "https://cdn.example.com/podcast.m4a"}}, "releaseDate": "2026-02-06T12:00:00Z", "duration": 3602, "episodeNumber": 724, "showTitle": "Urbana Radio Show"}}]}}]}</script>
</body></html>"""

ARC_API = """[{"headlines": {"basic": "Arc Title"}, "status": "published", "streams": [{"url": "https://cdn.example.com/arc.m3u8", "stream_type": "hls"}, {"url": "https://cdn.example.com/arc-720.mp4", "stream_type": "mp4", "bitrate": 2500, "width": 1280, "height": 720, "filesize": 123456}], "subtitles": {"urls": [{"url": "https://cdn.example.com/arc-en.vtt"}]}, "promo_image": {"url": "https://cdn.example.com/arc.jpg"}, "subheadlines": {"basic": "Arc description here"}, "duration": 201600, "created_date": "2025-07-18T12:00:00Z"}]"""
ARC_MASTER = """#EXTM3U
#EXT-X-VERSION:3
#EXT-X-STREAM-INF:BANDWIDTH=2500000,RESOLUTION=1280x720,CODECS="avc1.64001f,mp4a.40.2"
arc_720_2500.m3u8
"""

ARNES_API = """{"data": {"title": "Arnes Title", "media": [{"url": "/api/asset/abc/play.mp4", "format": "FORMAT_MP4", "formatTranslation": "MP4", "width": 1280, "height": 720}], "thumbnailUrl": "/thumb.jpg", "description": "Arnes description here", "license": "PRIVATE", "author": "Polona Oblak", "creationTime": "2020-03-24T12:00:00Z", "channel": {"name": "Polona Oblak", "url": "q6pc04hw24cj"}, "duration": 596750, "views": 100, "hashtags": ["linearna_algebra"]}}"""

ASOBI_PAGE = """<html><body>
<script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"eventCMSData": {"event_name": "315 Event Title", "event_thumbnail_image": "https://cdn.example.com/asobi.jpg"}}}}</script>
</body></html>"""
ASOBI_CHANNELS_API = """{"archives": [{"broadcast_slug": "frame", "channels": [{"chennel_vspf_id": "12345", "channel_name": "FRAME", "viewrights": [{"rights_type_id": 6}]}]}]}"""
ASOBI_CHANNEL_API = """{"ex_content": {"streaming_url": "https://cdn.example.com/asobi.m3u8", "title": "315passion_FRAME_only", "thumbnail": {"url": "https://cdn.example.com/asobi-ch.jpg"}}}"""

ATRES_URL_API = """{"href": "https://api.atresplayer.com/metadata/123.json"}"""
ATRES_METADATA = """{"urlVideo": "https://api.atresplayer.com/video/123.json", "title": "Meta Title", "description": "Meta description here", "duration": 31, "tags": [{"title": "Tag1"}, {"title": "Tag2"}], "ageRating": "TP", "format": {"title": "El Objetivo"}, "currentSeason": {"title": "Temporada 12", "seasonNumber": 12}, "numberOfEpisode": 5, "publicationDate": 1743970079000, "channel": {"title": "laSexta"}}"""
ATRES_VIDEO = """{"titulo": "Video Title", "descripcion": "Video description here", "duration": 31, "imgPoster": "https://cdn.example.com/atres-poster-", "ageRating": "TP", "sources": [{"src": "https://cdn.example.com/atres.m3u8", "type": "application/vnd.apple.mpegurl"}, {"src": "https://cdn.example.com/atres.mpd", "type": "application/dash+xml"}]}"""

AUDIMEDIA_PAGE = """<html><body><div class="amtv-embed" id="amtve-v-1565-en"></div></body></html>"""
AUDIMEDIA_API = """{"results": {"title": "60 Seconds of Audi Sport", "subtitle": "Audi description here", "thumbnail_image": {"file": "https://cdn.example.com/audi.jpg"}, "publication_date": "2015-11-24T12:00:00Z", "duration": 74022, "view_count": 100, "stream_url_hls": "https://cdn.example.com/audi.m3u8", "video_versions": [{"download_url": "https://cdn.example.com/audi-720k.mp4", "width": 1280, "height": 720, "audio_bitrate": 128, "video_bitrate": 1000}]}}"""

AUDIOMACK_SONG_API = """{"id": 310086, "artist": "Roosh Williams", "title": "Extraordinary", "url": "https://cdn.example.com/audiomack.mp3"}"""
AUDIOMACK_ALBUM_API_0 = """{"id": 812251, "album_id": 812251, "album_title": "Tha Tour: Part 2", "artist": "Artist1", "title": "Song One", "url": "https://cdn.example.com/track1.mp3"}"""
AUDIOMACK_ALBUM_API_1 = """{"id": 812252, "album_id": 812251, "album_title": "Tha Tour: Part 2", "artist": "Artist2", "title": "Song Two", "url": "https://cdn.example.com/track2.mp3"}"""
AUDIOMACK_ALBUM_API_2 = """{"url": ""}"""

BANNED_GRAPHQL = """{"data": {"getVideo": {"streamUrl": "https://cdn.example.com/banned.m3u8", "directUrl": "https://cdn.example.com/banned.mp4", "unlisted": false, "live": false, "tags": [{"name": "tag1"}], "title": "Test Title!", "summary": "Banned description here", "playCount": 100, "largeImage": "https://cdn.example.com/banned.jpg", "videoDuration": 300.5, "channel": {"_id": "ch1", "title": "Channel One"}, "createdAt": "2020-03-24T12:00:00Z"}, "getVideoComments": [{"_id": "c1", "content": "Great video", "user": {"_id": "u1", "username": "user1"}, "voteCount": {"positive": 5}, "createdAt": "2020-03-25T12:00:00Z", "replyCount": 0}]}}"""

BEATPORT_PAGE = """<html><body><script>window.Playables = {"tracks": [{"id": 5379371, "slug": "synesthesia-original-mix", "name": "Synesthesia", "mix": "Original Mix", "artists": [{"name": "Froxic"}], "preview": {"mp4": {"url": "https://cdn.example.com/beatport.mp4"}, "mp3": {"url": ""}}, "images": {"small": {"url": "https://cdn.example.com/beatport-small.jpg", "height": 100, "width": 100}, "dynamic": {"url": "https://cdn.example.com/dyn.jpg"}}}]};</script></body></html>"""

BEEG_PAGE = """<html><head><meta name="rating" content="RTA-5042-1996-1400-1577-RTA"/></head><body></body></html>"""
BEEG_API = """{"fc_facts": [{"id": 2540839, "fc_created": "2022-01-31T12:00:00Z", "hls_resources": {"fl_cdn_720": "beeg720.m3u8"}}], "file": {"hls_resources": {"fl_cdn_720": "beeg720.m3u8", "fl_cdn_360": "beeg360.m3u8"}, "stuff": {"sf_name": "Beeg Title", "sf_story": "Beeg description here"}, "fl_duration": 927}, "tags": [{"tg_name": "tag1"}, {"tg_name": "tag2"}]}"""

BIOBIO_PAGE = """<html><head>
<meta property="og:title" content="Sobre Cámaras y camarillas parlamentarias - BioBioChile TV"/>
<meta property="og:image" content="https://cdn.example.com/biobio.jpg"/>
</head><body>
<iframe src="//rudo.video/vod/abc123XYZ"></iframe>
<a href="/lista/author/fernando-atria">Fernando Atria</a>
</body></html>"""

BITCHUTE_MEDIA_API = """{"media_url": "https://cdn.example.com/bitchute.mp4"}"""
BITCHUTE_VIDEO_API = """{"video_name": "BitChute Title", "description": "BitChute description here", "thumbnail_url": "https://cdn.example.com/bc.jpg", "channel": {"channel_name": "BitChute", "channel_id": "1VBwRfyNcKdX", "channel_url": "bitchute"}, "profile_id": "I5NgtHZn9vPj", "date_published": "2017-01-03T12:00:00Z", "duration": "0:16", "hashtags": ["bitchute"], "view_count": 100, "state_id": "published"}"""
BITCHUTE_CHANNEL_API = """{"channel_name": "BitChute", "channel_id": "1VBwRfyNcKdX", "url_slug": "bitchute", "profile_name": "BitChute", "profile_id": "I5NgtHZn9vPj"}"""
BITCHUTE_CHANNEL_PAGE = """<html><head>
<title>BitChute - Channel Title</title>
<meta name="description" content="Channel description here"/>
</head><body><span>2 videos</span></body></html>"""
BITCHUTE_EXTEND_P0 = """{"success": true, "html": "<div class=\\"channel-videos-container\\"><a href=\\"/video/VID1\\"><div class=\\"channel-videos-title\\">Video One</div><div class=\\"channel-videos-text\\">Desc One</div><div class=\\"video-duration\\">1:23</div><div class=\\"video-views\\">1,234 views</div></a></div><div class=\\"channel-videos-container\\"><a href=\\"/video/VID2\\"><div class=\\"channel-videos-title\\">Video Two</div><div class=\\"channel-videos-text\\">Desc Two</div><div class=\\"video-duration\\">2:34</div><div class=\\"video-views\\">5,678 views</div></a></div>"}"""
BITCHUTE_EXTEND_P1 = """{"success": false, "html": ""}"""

BBC_DATA_API = """{"name": "HESI A2 Information Session - Thursday, May 6, 2021 - recording_1", "created": "2021-05-06T12:00:00Z", "duration": 1896000, "extStreams": [{"streamUrl": "https://cdn.example.com/bbc.mp4", "contentType": "video/mp4", "aspectRatio": 1.78}], "subtitles": [{"lang": "en", "label": "English", "url": "https://cdn.example.com/bbc-en.vtt"}], "chats": [{"url": "https://cdn.example.com/bbc-chat.vtt"}]}"""
BBC_EXTRA_API = """{"storageSize": 123456789}"""
BBC_LAUNCH_TOKEN = _b64u(b'{"alg":"HS256"}') + '.' + _b64u(json.dumps({"resourceAccessTicket": {"resourceId": "0a633b6a88824deb8c918f470b22b256"}}).encode()) + '.sig'
BBC_LAUNCH_URL = 'https://us.bbcollab.com/launch/' + BBC_LAUNCH_TOKEN
BBC_REDIRECT_URL = 'https://us-lti.bbcollab.com/collab/ui/session/playback/load/0a633b6a88824deb8c918f470b22b256'

PAGES = {
    'http://abcnews.go.com/video/itemfeed?id=20411932': AMP_FEED,
    'https://abcnews.go.com/Entertainment/peter-billingsley-child-actor-christmas-story-hollywood-power/story?id=51286501': ABCNEWS_PAGE,
    'https://clips.abcotvs.com/vogo/video/getByIds?ids=214814': ABCOTVS_CLIPS_API,
    'https://video.tv.adobe.com/v/2456': ADOBETV_PAGE,
    'https://aeon.co/videos/raw-solar-storm-footage-is-the-punk-rock-antidote-to-sleek-james-webb-imagery': AEONCO_PAGE,
    'https://www.agalega.gal/api/fetch-api/jwt/token': AGALEGA_TOKEN_API,
    'https://www.aljazeera.com/videos/2021/11/6/fallback-video': ALJAZEERA_FALLBACK_PAGE,
    'http://www.allocine.fr/ws/AcVisiondataV5.ashx?media=19540403': ALLOCINE_WS_API,
    'https://www.altcensored.com/watch?v=k0srjLSkga8': ALTCENSORED_PAGE,
    'https://www.altcensored.com/channel/UCFPTO55xxHqFqkzRZHu4kcw': ALTCENSORED_CHANNEL_PAGE,
    'https://altcensored.com/channel/UCFPTO55xxHqFqkzRZHu4kcw/page/1': ALTCENSORED_CHANNEL_P1,
    'https://altcensored.com/channel/UCFPTO55xxHqFqkzRZHu4kcw/page/2': ALTCENSORED_CHANNEL_P2,
    'https://cursos.alura.com.br/course/clojure-mutabilidade-com-atoms-e-refs/task/60095/video': ALURA_VIDEO_API,
    'https://cursos.alura.com.br/course/clojure-mutabilidade-com-atoms-e-refs/task/60095': ALURA_PAGE,
    'https://cursos.alura.com.br/course/clojure-mutabilidade-com-atoms-e-refs': ALURA_COURSE_PAGE,
    'https://cursos.alura.com.br/course/clojure-mutabilidade-com-atoms-e-refs/section/1': ALURA_SECTION_PAGE,
    'http://www.amadeus.tv/library/65091a87ff85af59d9fc54c3': AMADEUS_NUXT_PAGE,
    'https://amara.org/api/videos/jVx79ZKGK1ky/': AMARA_API,
    'http://uvp.apa.at/player/293f6d17-692a-44e3-9fd5-7b178f3a1029': APA_PAGE,
    'https://www.audi-mediacenter.com/en/audimediatv/60-seconds-of-audi-sport-104-2015-wec-bahrain-rookie-test-1467': AUDIMEDIA_PAGE,
    'http://www.aparat.com/v/wP8On': APARAT_PAGE,
    'https://music.apple.com/us/post/1018290019': APPLECONNECT_PAGE,
    'https://music.apple.com/assets/index~abc123def456.js': APPLECONNECT_JS,
    'https://podcasts.apple.com/us/podcast/urbana-podcast-724-by-david-penn/id1531349107?i=1000748574256': APPLEPODCASTS_PAGE,
    'https://video.arnes.si/watch/a1qrWTOQfVoU?t=10': None,  # fetched via API only; page not needed
    'https://asobistage-api.asobistore.jp/api/v1/vspf/token': '{"token": "testtoken123"}',
    'https://asobistage.asobistore.jp/event/315passionhour_2022summer/archive/frame': ASOBI_PAGE,
    'https://asobistage.asobistore.jp/cdn/v101/events/315passionhour_2022summer/archives.json': ASOBI_CHANNELS_API,
    'https://survapi.channel.or.jp/proxy/v1/contents/12345/get_by_cuid': ASOBI_CHANNEL_API,
    'https://api.atresplayer.com/metadata/123.json': ATRES_METADATA,
    'https://api.atresplayer.com/video/123.json': ATRES_VIDEO,
    'https://www.banned.video/watch?id=5e7a859644e02200c6ef5f11': None,
    'https://beatport.com/track/synesthesia-original-mix/5379371': BEATPORT_PAGE,
    'https://beeg.com/-0983946056129650': BEEG_PAGE,
    'http://tv.biobiochile.cl/notas/2015/10/21/sobre-camaras-y-camarillas-parlamentarias.shtml': BIOBIO_PAGE,
    'https://old.bitchute.com/channel/bitchute/': BITCHUTE_CHANNEL_PAGE,
    'https://us.bbcollab.com/collab/ui/session/playback/load/0a633b6a88824deb8c918f470b22b256': None,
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
    body = data.decode('utf-8') if isinstance(data, (bytes, bytearray)) else (data or '')
    # Prefix / POST-body dispatch.
    if url.startswith('https://amara.org/api/videos/'):
        return FakeResponse(AMARA_API, url)
    if url.startswith('https://api.abcotvs.com/v2/content'):
        return FakeResponse(ABCOTVS_API, url)
    if url.startswith('http://playvideo.qcloud.com/getplayinfo'):
        return FakeResponse(AMADEUS_API, url)
    if url.startswith('https://api-agalega.interactvty.com/api/2.0/contents/content/288664/'):
        return FakeResponse(AGALEGA_CONTENT_API, url)
    if url.startswith('https://api-agalega.interactvty.com/api/2.0/contents/content_resources/288664/'):
        return FakeResponse(AGALEGA_RESOURCE_API, url)
    if url.startswith('https://balkans.aljazeera.net/graphql'):
        return FakeResponse(ALJAZEERA_GRAPHQL, url)
    if url.startswith('https://www.aljazeera.com/graphql'):
        return FakeResponse(ALJAZEERA_GRAPHQL_NULL, url)
    if url.startswith('https://feedapi.b2c.on.aol.com/'):
        return FakeResponse(AOL_API, url)
    if url.startswith('https://amp-api.music.apple.com/'):
        return FakeResponse(APPLECONNECT_API, url)
    if url.startswith('https://amp-api.podcasts.apple.com/'):
        return FakeResponse('{}', url)
    if url.startswith('https://api.atresplayer.com/client/v1/url'):
        return FakeResponse(ATRES_URL_API, url)
    if url.startswith('https://www.audimedia.tv/api/video/v1/videos/'):
        return FakeResponse(AUDIMEDIA_API, url)
    if url.startswith('http://www.audiomack.com/api/music/url/song/'):
        return FakeResponse(AUDIOMACK_SONG_API, url)
    if url.startswith('http://www.audiomack.com/api/music/url/album/flytunezcom/tha-tour-part-2-mixtape/0'):
        return FakeResponse(AUDIOMACK_ALBUM_API_0, url)
    if url.startswith('http://www.audiomack.com/api/music/url/album/flytunezcom/tha-tour-part-2-mixtape/1'):
        return FakeResponse(AUDIOMACK_ALBUM_API_1, url)
    if url.startswith('http://www.audiomack.com/api/music/url/album/flytunezcom/tha-tour-part-2-mixtape/2'):
        return FakeResponse(AUDIOMACK_ALBUM_API_2, url)
    if url.startswith('https://api.infowarsmedia.com/graphql'):
        return FakeResponse(BANNED_GRAPHQL, url)
    if url.startswith('https://store.externulls.com/facts/file/'):
        return FakeResponse(BEEG_API, url)
    if url.startswith('https://api.bitchute.com/api/beta/video/media'):
        return FakeResponse(BITCHUTE_MEDIA_API, url)
    if url.startswith('https://api.bitchute.com/api/beta/video') and not url.startswith('https://api.bitchute.com/api/beta/video/media'):
        return FakeResponse(BITCHUTE_VIDEO_API, url)
    if url.startswith('https://api.bitchute.com/api/beta/channel'):
        return FakeResponse(BITCHUTE_CHANNEL_API, url)
    if url.startswith('https://old.bitchute.com/channel/bitchute/extend/'):
        if 'offset=25' in body:
            return FakeResponse(BITCHUTE_EXTEND_P1, url)
        return FakeResponse(BITCHUTE_EXTEND_P0, url)
    if url.startswith('https://video.arnes.si/api/public/video/'):
        return FakeResponse(ARNES_API, url)
    if url.startswith('https://us.bbcollab.com/collab/api/csa/recordings/0a633b6a88824deb8c918f470b22b256/data/secure'):
        return False
    if url.startswith('https://us.bbcollab.com/collab/api/csa/recordings/0a633b6a88824deb8c918f470b22b256/data'):
        return FakeResponse(BBC_DATA_API, url)
    if url.startswith('https://us.bbcollab.com/collab/api/csa/recordings/0a633b6a88824deb8c918f470b22b256'):
        return FakeResponse(BBC_EXTRA_API, url)
    if url == 'https://cdn.example.com/alura.m3u8':
        return FakeResponse(ALURA_MASTER, url)
    if url == 'https://cdn.example.com/arc.m3u8':
        return FakeResponse(ARC_MASTER, url)
    if url.startswith('https://video-api-cdn.adn.arcpublishing.com/'):
        return FakeResponse(ARC_API, url)
    if url in PAGES and PAGES[url] is not None:
        return FakeResponse(PAGES[url], url)
    if url == BBC_LAUNCH_URL:
        resp = FakeResponse('', url)
        resp.url = BBC_REDIRECT_URL
        return resp
    if '.m3u8' in url:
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
    from yt_dlp.extractor.abcnews import AbcNewsVideoIE, AbcNewsIE
    from yt_dlp.extractor.abcotvs import ABCOTVSIE, ABCOTVSClipsIE
    from yt_dlp.extractor.adobetv import AdobeTVVideoIE
    from yt_dlp.extractor.aeonco import AeonCoIE
    from yt_dlp.extractor.agalega import AGalegaIE
    from yt_dlp.extractor.aljazeera import AlJazeeraIE
    from yt_dlp.extractor.allocine import AllocineIE
    from yt_dlp.extractor.altcensored import AltCensoredIE, AltCensoredChannelIE
    from yt_dlp.extractor.alura import AluraIE, AluraCourseIE
    from yt_dlp.extractor.amadeustv import AmadeusTVIE
    from yt_dlp.extractor.amara import AmaraIE
    from yt_dlp.extractor.aol import AolIE
    from yt_dlp.extractor.apa import APAIE
    from yt_dlp.extractor.aparat import AparatIE
    from yt_dlp.extractor.appleconnect import AppleConnectIE
    from yt_dlp.extractor.applepodcasts import ApplePodcastsIE
    from yt_dlp.extractor.arcpublishing import ArcPublishingIE
    from yt_dlp.extractor.arnes import ArnesIE
    from yt_dlp.extractor.asobistage import AsobiStageIE
    from yt_dlp.extractor.atresplayer import AtresPlayerIE
    from yt_dlp.extractor.audimedia import AudiMediaIE
    from yt_dlp.extractor.audiomack import AudiomackIE, AudiomackAlbumIE
    from yt_dlp.extractor.bannedvideo import BannedVideoIE
    from yt_dlp.extractor.beatport import BeatportIE
    from yt_dlp.extractor.beeg import BeegIE
    from yt_dlp.extractor.biobiochiletv import BioBioChileTVIE
    from yt_dlp.extractor.bitchute import BitChuteIE, BitChuteChannelIE
    from yt_dlp.extractor.blackboardcollaborate import BlackboardCollaborateIE, BlackboardCollaborateLaunchIE
    return {
        'abcnews_video': (AbcNewsVideoIE, 'http://abcnews.go.com/ThisWeek/video/week-exclusive-irans-foreign-minister-zarif-20411932'),
        'abcnews': (AbcNewsIE, 'https://abcnews.go.com/Entertainment/peter-billingsley-child-actor-christmas-story-hollywood-power/story?id=51286501'),
        'abcotvs': (ABCOTVSIE, 'http://abc7news.com/entertainment/east-bay-museum-celebrates-vintage-synthesizers/472581/'),
        'abcotvs_clips': (ABCOTVSClipsIE, 'https://clips.abcotvs.com/kabc/video/214814'),
        'adobetv': (AdobeTVVideoIE, 'https://video.tv.adobe.com/v/2456'),
        'aeonco': (AeonCoIE, 'https://aeon.co/videos/raw-solar-storm-footage-is-the-punk-rock-antidote-to-sleek-james-webb-imagery'),
        'agalega': (AGalegaIE, 'https://www.agalega.gal/videos/288664-lr-ninguencheconta'),
        'aljazeera': (AlJazeeraIE, 'https://balkans.aljazeera.net/videos/2021/11/6/pojedini-domovi-u-sarajevu-jos-pod-vodom-mjestanima-se-dostavlja-hrana'),
        'aljazeera_fallback': (AlJazeeraIE, 'https://www.aljazeera.com/videos/2021/11/6/fallback-video'),
        'allocine_model': (AllocineIE, 'http://www.allocine.fr/article/fichearticle_gen_carticle=18635087.html'),
        'allocine_api': (AllocineIE, 'http://www.allocine.fr/video/player_gen_cmedia=19540403&cfilm=222257.html'),
        'altcensored': (AltCensoredIE, 'https://www.altcensored.com/watch?v=k0srjLSkga8'),
        'altcensored_channel': (AltCensoredChannelIE, 'https://www.altcensored.com/channel/UCFPTO55xxHqFqkzRZHu4kcw'),
        'alura': (AluraIE, 'https://cursos.alura.com.br/course/clojure-mutabilidade-com-atoms-e-refs/task/60095'),
        'alura_course': (AluraCourseIE, 'https://cursos.alura.com.br/course/clojure-mutabilidade-com-atoms-e-refs'),
        'amadeustv': (AmadeusTVIE, 'http://www.amadeus.tv/library/65091a87ff85af59d9fc54c3'),
        'amara': (AmaraIE, 'https://amara.org/en/videos/jVx79ZKGK1ky/info/why-jury-trials-are-becoming-less-common/?tab=video'),
        'aol': (AolIE, 'https://www.aol.com/video/view/u-s--official-warns-of-largest-ever-irs-phone-scam/518167793/'),
        'apa': (APAIE, 'http://uvp.apa.at/embed/293f6d17-692a-44e3-9fd5-7b178f3a1029'),
        'apa_jw': (APAIE, 'http://uvp.apa.at/embed/293f6d17-692a-44e3-9fd5-7b178f3a1029'),
        'aparat': (AparatIE, 'http://www.aparat.com/v/wP8On'),
        'appleconnect': (AppleConnectIE, 'https://music.apple.com/us/post/1018290019'),
        'applepodcasts': (ApplePodcastsIE, 'https://podcasts.apple.com/us/podcast/urbana-podcast-724-by-david-penn/id1531349107?i=1000748574256'),
        'arcpublishing': (ArcPublishingIE, 'arcpublishing:adn:8c99cb6e-b29c-4bc9-9173-7bf9979225ab'),
        'arnes': (ArnesIE, 'https://video.arnes.si/watch/a1qrWTOQfVoU?t=10'),
        'asobistage': (AsobiStageIE, 'https://asobistage.asobistore.jp/event/315passionhour_2022summer/archive/frame'),
        'atresplayer': (AtresPlayerIE, 'https://www.atresplayer.com/lasexta/programas/el-objetivo/clips/mbappe-describe-como-entrenador-a-carlo-ancelotti-sabe-cuando-tiene-que-ser-padre-jefe-amigo-entrenador_67f2dfb2fb6ab0e4c7203849/'),
        'audimedia': (AudiMediaIE, 'https://www.audi-mediacenter.com/en/audimediatv/60-seconds-of-audi-sport-104-2015-wec-bahrain-rookie-test-1467'),
        'audiomack': (AudiomackIE, 'http://www.audiomack.com/song/roosh-williams/extraordinary'),
        'audiomack_album': (AudiomackAlbumIE, 'http://www.audiomack.com/album/flytunezcom/tha-tour-part-2-mixtape'),
        'bannedvideo': (BannedVideoIE, 'https://banned.video/watch?id=5e7a859644e02200c6ef5f11'),
        'beatport': (BeatportIE, 'https://beatport.com/track/synesthesia-original-mix/5379371'),
        'beeg': (BeegIE, 'https://beeg.com/-0983946056129650'),
        'biobio': (BioBioChileTVIE, 'http://tv.biobiochile.cl/notas/2015/10/21/sobre-camaras-y-camarillas-parlamentarias.shtml'),
        'bitchute': (BitChuteIE, 'https://www.bitchute.com/video/UGlrF9o9b-Q/'),
        'bitchute_channel': (BitChuteChannelIE, 'https://www.bitchute.com/channel/bitchute/'),
        'blackboard': (BlackboardCollaborateIE, 'https://us-lti.bbcollab.com/collab/ui/session/playback/load/0a633b6a88824deb8c918f470b22b256'),
        'blackboard_launch': (BlackboardCollaborateLaunchIE, BBC_LAUNCH_URL),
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
        # apa_jw uses the JW fixture page instead of the plain one.
        if key == 'apa_jw':
            PAGES['http://uvp.apa.at/player/293f6d17-692a-44e3-9fd5-7b178f3a1029'] = APA_JW_PAGE
        if key == 'allocine_api':
            PAGES['http://www.allocine.fr/video/player_gen_cmedia=19540403&cfilm=222257.html'] = ALLOCINE_API_PAGE
        if key == 'allocine_model':
            PAGES['http://www.allocine.fr/article/fichearticle_gen_carticle=18635087.html'] = ALLOCINE_MODEL_PAGE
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
    import os
    main()
