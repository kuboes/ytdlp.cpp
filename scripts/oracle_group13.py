"""Oracle for the C++ group13 port: run Python yt-dlp's real extractors
on the same fixtures the C++ tests embed, and dump JSON.

Usage: python3 cpp/scripts/oracle_group13.py [case ...]
"""
import io
import json
import os
import sys
import urllib.parse

sys.path.insert(0, '/home/hatch/workspace/yt-dlp-cpp/yt-dlp-src')
sys.path.insert(0, '/home/hatch/workspace/yt-dlp-cpp/yt-dlp-src/test')
from test.helper import FakeYDL
from yt_dlp.extractor.common import InfoExtractor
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

TAGESSCHAU_PAGE = """<html><head>
<meta property="og:title" content="OG Tagesschau Title"/>
<meta property="og:description" content="Tagesschau OG description here"/>
<meta property="og:image" content="https://cdn.example.com/tag.jpg"/>
<meta name="date" content="2023-01-02T10:00:00+01:00"/>
</head><body>
<span class="headline">Regierungsumbildung in Athen: Neue Minister in Griechenland vereidigt</span>
<div data-config='{"mc": {"_title": "MC Title", "_duration": 138, "_mediaArray": [{"_mediaStreamArray": [{"_stream": "https://cdn.example.com/tag/master.m3u8"}]}]}}'></div>
</body></html>"""

TAGESSCHAU_AUDIO_PAGE = """<html><head>
<meta property="og:title" content="OG Tagesschau Audio Title"/>
<meta property="og:description" content="Tagesschau audio OG description"/>
<meta property="og:image" content="https://cdn.example.com/tag-audio.jpg"/>
<meta name="date" content="2023-03-22T10:00:00+01:00"/>
</head><body>
<span class="headline">EU-Gipfel: Im Verbrennerstreit hat Deutschland maximalen Schaden angerichtet</span>
<div data-config='{"mc": {"_title": "Audio MC Title", "_duration": 932, "_mediaArray": [{"_mediaStreamArray": [{"_stream": "https://cdn.example.com/tag/audio.mp3"}]}]}}'></div>
</body></html>"""

TEACHERTUBE_PAGE = """<html><head>
<meta name="title" content="Measures of dispersion from a frequency table - TeacherTube"/>
<meta name="description" content="Measures of dispersion from a frequency table"/>
<meta property="og:image" content="https://cdn.example.com/tt.jpg"/>
</head><body>
<div data-contenturl="https://cdn.example.com/tt.mp4"></div>
<script>var filePath = "https://cdn.example.com/tt-alt.mp4";</script>
</body></html>"""

TEACHERTUBE_USER_PAGE = """<html><body>
<div class="sidebar_thumb_time">1:23</div>
<a href="https://www.teachertube.com/video/some-title-123">Video 1</a>
<div class="sidebar_thumb_time">4:56</div>
<a href="https://www.teachertube.com/audio/some-audio-456">Audio 1</a>
<a href="/ajax-user/user-videos/rbhagwati2?page=2">2</a>
<a href="/ajax-user/user-videos/rbhagwati2?page=3">3</a>
</body></html>"""

TEACHERTUBE_USER_PAGE2 = """<html><body>
<div class="sidebar_thumb_time">7:89</div>
<a href="https://www.teachertube.com/video/other-title-789">Video 2</a>
</body></html>"""

TEAMTREEHOUSE_VIDEO_PAGE = """<html><head>
<meta property="og:title" content="Application Overview"/>
<meta name="description" content="TeamTreeHouse video description here"/>
</head><body>
<video data-duration="30000"><source src="https://cdn.example.com/tth.mp4" type="video/mp4"/></video>
</body></html>"""

TEAMTREEHOUSE_WORKSHOP_PAGE = """<html><head>
<meta property="og:title" content="Deploying a React App"/>
<meta name="description" content="TeamTreeHouse workshop description here"/>
</head><body>
<ul id="workshop-videos">
<li><a href="/library/introduction-to-react">Intro</a></li>
<li><a href="/library/deploying-react-app-2">Part 2</a></li>
</ul>
</body></html>"""

TELECARIBE_PAGE = """<html><head>
<meta property="og:title" content="Breicok | Telecaribe VOD"/>
</head><body>
<script>window.firstPageId = "abc123";</script>
<link href="https://example.com/telecaribe-props.json" id="features_abc123"/>
</body></html>"""

TELECARIBE_PROPS = """{"props": {"render": {"compProps": [{"url": "https://example.com/telecaribe-player"}, {"url": "https://example.com/telecaribe-player2"}]}}}"""

TELECARIBE_PLAYER = """<html><body>
<a href="https://cdn.example.com/tc1.mp4">Video 1</a>
<a href="https://cdn.example.com/tc2.mp4">Video 2</a>
</body></html>"""

TELECARIBE_LIVE_PLAYER = """<html><body><script>let source = 'https://cdn.example.com/tc-live.m3u8';</script></body></html>"""

TELEGRAM_EMBED = """<html><body>
<div class="tgme_widget_message_text">Some description text here</div>
<div class="tgme_widget_message_author">Europa Press</div>
<time datetime="2021-10-30T12:00:00+00:00">Oct 30, 2021</time>
<a class="tgme_widget_message_video_player" href="https://t.me/europa_press/613?single"><video src="https://cdn.example.com/tg.mp4"></video><i class="tgme_widget_message_video_thumb" style="background-image:url('https://cdn.example.com/tg.jpg')"></i><time duration>1:01</time></a>
</body></html>"""

TELEGRAM_EMBED2 = """<html><body>
<div class="tgme_widget_message_text">Two video post description</div>
<div class="tgme_widget_message_author">Vorpost</div>
<time datetime="2022-10-21T12:00:00+00:00">Oct 21, 2022</time>
<a class="tgme_widget_message_video_player" href="https://t.me/vorposte/29342?single"><video src="https://cdn.example.com/tg1.mp4"></video><i class="tgme_widget_message_video_thumb" style="background-image:url('https://cdn.example.com/tg1.jpg')"></i><time duration>0:33</time></a>
<a class="tgme_widget_message_video_player" href="https://t.me/vorposte/29343?single"><video src="https://cdn.example.com/tg2.mp4"></video><i class="tgme_widget_message_video_thumb" style="background-image:url('https://cdn.example.com/tg2.jpg')"></i><time duration>0:35</time></a>
</body></html>"""

TELEWEBION_API = """{"data": {"queryEpisode": [{"title": "Telewebion Episode Title", "program": {"ProgramID": "0x1b2505c", "title": "Football Plus"}, "image": "YjFhM2MxMDBkMDNiZTU0MjE5YjQ3ZDY0Mjk1ZDE0ZmUwZWU3OTE3OWRmMDAyODNhNzNkNjdmMWMzMWIyM2NmMA", "view_count": 1234, "duration": 420, "started_at": "2015-03-05T07:00:14+00:00", "created_at": "2015-03-05T07:53:34+00:00", "channel": {"ChannelID": "0x1b1a761", "name": "Channel 3", "descriptor": "tv3"}, "tags": [{"name": "sports"}, {"name": "europe"}]}]}}"""

TF1_API = """{"data": {"videoBySlug": {"streamId": "13641379", "title": "TF1 Video Title Here", "tags": [{"label": "integral"}, {"label": "quotidien"}, {"label": "Replay"}], "decoration": {"image": {"sources": [{"url": "https://photos.tf1.fr/1280/720/tf1-thumb.jpg", "width": 1280}]}, "description": "TF1 video description here", "programLabel": "Quotidien avec Yann Barthes"}, "date": "2019-06-11T10:00:00Z", "publicPlayingInfos": {"duration": 1738}, "season": 3, "episode": 21}}}"""

THECHOSEN_API = """{"title": "Season 3 Episode 2: Two by Two", "description": "The Chosen description here", "duration": 4212, "details": {"video": [{"url": "https://cdn.example.com/chosen/index.m3u8"}, {"url": "https://cdn.example.com/chosen/index.mpd"}]}, "thumbs": {"small": "https://cdn.example.com/chosen-small.jpg", "large": "https://cdn.example.com/chosen-large.jpg"}}"""

GUARDIAN_PAGE = """<html><head>
<meta property="og:title" content="Guardian Podcast Title Here"/>
<meta property="og:description" content="Guardian podcast description here"/>
<meta name="author" content="Stephen Buranyi"/>
<meta property="article:published_time" content="2023-11-03T10:00:00Z"/>
<meta property="og:image" content="https://cdn.example.com/guardian.jpg"/>
</head><body>
<div class="podcast__player" data-source="https://cdn.example.com/guardian.mp3"></div>
</body></html>"""

GUARDIAN_LIST_PAGE = """<html><head>
<meta property="og:description" content="Guardian series description here"/>
</head><body>
<div class="index-page-header__title">The Guardian Women's Football Weekly</div>
<div class="fc-item--type-media" data-id="https://www.theguardian.com/football/audio/2023/nov/06/episode-one"></div>
<div class="fc-item--type-media" data-id="https://www.theguardian.com/football/audio/2023/oct/30/episode-two"></div>
</body></html>"""

THISOLDHOUSE_BC_PAGE = """<html><body>
<iframe src="https://players.brightcove.net/6314471934001/default_default/index.html?videoId=6325298523112"></iframe>
</body></html>"""

THISOLDHOUSE_ZYPE_PAGE = """<html><body>
<iframe src="https://www.thisoldhouse.com/videos/zype/0123456789abcdef01234567"></iframe>
</body></html>"""

THREEQSDN_CONFIG = """{"streamContent": "vod", "aspect": 1.77778, "title": "Video Ads", "poster": "https://cdn.example.com/3q.jpg", "description": "Video Ads Demo", "upload_date": "2017-07-17T00:00:03+00:00", "vlength": 888.032, "sources": {"hls": "https://cdn.example.com/3q/index.m3u8", "progressive": [{"src": "https://cdn.example.com/3q-720.mp4", "height": 720}, {"src": "https://cdn.example.com/3q-360.mp4", "height": 360}]}, "subtitles": [{"src": "https://cdn.example.com/3q-en.vtt", "label": "eng"}]}"""

THREEQSDN_EMBED_PAGE = """<html><body><iframe src="https://playout.3qsdn.com/7201c779-6b3c-11e7-a40e-002590c750be"></iframe></body></html>"""

_THREESPEAK_VIDEO = {"video": {"info": {"ipfs": "QmHash123456", "file": "video.mp4", "duration": 2703.867, "filesize": 1620054781}, "content": {"description": "ThreeSpeak video description here", "tags": ["sex", "covid", "comedy"]}}, "image": ["https://img.3speakcontent.co/wjgoxyfy/thumbnails/default.png"]}
_THREESPEAK_DATA = {"title": "Can People who took the Vax think Critically", "author": "dannyshine", "created": "2021-10-21T10:00:00Z", "root_title": "ThreeSpeak Root Title", "json_metadata": json.dumps(_THREESPEAK_VIDEO)}
_THREESPEAK_JS = json.dumps(_THREESPEAK_DATA).replace('\\', '\\\\').replace('"', '\\"')
THREESPEAK_PAGE = """<html><head>
<meta property="ogvideo" content="https://cdn.example.com/3s/index.m3u8">
</head><body>
<script>var x = JSON.parse('""" + _THREESPEAK_JS + """');</script>
</body></html>"""

THREESPEAK_USER_PAGE = """<html><body>
<div data-payout="dannyshine/wjgoxyfy">Video 1</div>
<div data-payout="dannyshine/abcdefg">Video 2</div>
</body></html>"""

TMZ_PAGE = """<html><head>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "TMZ Video Title Here", "description": "TMZ description here", "thumbnailUrl": "https://cdn.example.com/tmz.jpg", "uploadDate": "2016-07-06T10:00:00Z", "duration": "PT12M52S", "contentUrl": "https://cdn.example.com/tmz.mp4"}</script>
</head><body></body></html>"""

_TOUTIAO_VIDEO = {"title": "Toutiao Video Title Here", "commentCount": 5, "repinCount": 10, "publishTime": 1747483344, "poster": "https://cdn.example.com/toutiao-poster.jpg", "coverUrl": "https://cdn.example.com/toutiao-cover.jpg", "detailUrl": "https://www.toutiao.com/video/7505382061495176511/", "userInfo": {"name": "Toutiao Uploader", "userId": "MS4wLjABAAAAeateBb9Su8I3MJOZozmvyzWktmba5LMlliRDz1KffnM"}, "playCount": 100, "videoPlayInfo": {"video_duration": 9.753, "video_list": [{"main_url": "https://cdn.example.com/toutiao-720.mp4", "video_meta": {"audio_profile": "aac", "audio_sample_rate": 44100, "audio_channels": 2, "vtype": "mp4", "size": 12345, "definition": "720p", "fps": 30, "vheight": 720, "real_bitrate": 2500000, "codec_type": "h264", "vwidth": 1280}}]}}
TOUTIAO_PAGE = '<html><body><script id="RENDER_DATA">' + urllib.parse.quote(json.dumps({"data": {"initialVideo": _TOUTIAO_VIDEO}})) + '</script></body></html>'

TRTWORLD_PAGE = """<html><body><script>window.__NUXT__=(function(a){return {"data": [{"videoData": {"content": {"platforms": {"website": {"metadata": {"hls_url": "https://cdn.example.com/trt/index.m3u8"}, "fields": {"title": {"text": "Turkiye switches to sustainable tourism"}, "description": {"text": "TRT description here"}, "thumbnail": {"url": "https://cdn.example.com/trt.jpg"}}, "published": {"date": "2023-12-02T10:00:00Z"}}, "ott": {"metadata": {"hls_url": "https://cdn.example.com/trt-ott.m3u8"}, "fields": {"title": {"text": "OTT title"}, "description": {"text": "OTT desc"}, "thumbnail": {"url": "https://cdn.example.com/trt-ott.jpg"}}, "published": {"date": "2023-12-02T10:00:00Z"}}}}}}]};}(0))</script></body></html>"""

TRTWORLD_YT_PAGE = """<html><body><script>window.__NUXT__=(function(a){return {"data": [{"videoData": {"content": {"platforms": {"youtube": {"metadata": {"youtubeId": "zEns2dWl00w"}}}}}}]};}(0))</script></body></html>"""

TRUEID_PAGE = """<html><head><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"initialContentData": {"title": "Pengabdi Setan", "slug_title": "pengabdi-setan", "synopsis": "TrueID description here", "thumb_list": {"thumb1": "https://cdn.example.com/trueid.jpg"}, "article_category_details": [{"name": "Film Indonesia"}, {"name": "Horror"}], "create_date": "2020-09-16T10:00:00Z", "publish_date": "2020-06-30T10:00:00Z", "release_year": 1982, "rate": "PG", "actor": ["Actor One"], "director": ["Director One"], "count_views": 100, "count_likes": 5, "count_ratings": 4, "display_country": "ID"}}}}</script></head><body></body></html>"""

TRUEID_STREAM = """{"data": {"stream": {"stream_url": "https://cdn.example.com/trueid/index.m3u8"}}}"""

TUBE8_PAGE = """<html><head></head><body>
<h1>Kasia music video</h1>
<script>flashvars = {"video_title": "Kasia music video", "image_url": "https://cdn.example.com/tube8.jpg", "video_duration": 230, "video_url": "https://cdn.example.com/tube8.mp4", "quality_720p": "https://cdn.example.com/tube8-720.mp4", "encrypted": false};</script>
<dl><dt>Description:</dt><dd>hot teen Kasia grinding</dd>
<dt>Views:</dt><dd>1,234</dd>
<dt>Category:</dt><dd><a href="/teen/">Teen</a></dd>
<dt>Tags:</dt><dd><a href="#">dancing</a></dd></dl>
<span class="username">unknown</span>
<script>var rupVar = "10"; var rdownVar = "2";</script>
<span id="allCommentsCount">5</span>
</body></html>"""

TUBITV_PAGE = """<html><body><script>window.__data = {"video": {"byId": {"554628": {"title": "S01:E01 - Rise of the Snakes", "description": "TubiTv description here", "duration": 1376, "publisher_id": "2a9273e728c510d22aa5c57d0646810b", "year": 2011, "thumbnails": ["https://canvas-lb.tubitv.com/tubi.jpg"], "video_resources": [{"type": "hlsv3", "manifest": {"url": "https://cdn.example.com/tubi/index.m3u8"}}, {"type": "dash", "manifest": {"url": "https://cdn.example.com/tubi/index.mpd"}}], "subtitles": [{"lang": "English", "url": "https://cdn.example.com/tubi-en.vtt"}]}}}};</script></body></html>"""

TUBITV_SHOW_PAGE = """<html><body><script>window.__REACT_QUERY_STATE__ = {"queries": [{"state": {"data": {"seasons": [{"number": "1", "episodes": [{"id": "111", "num": 1}, {"id": "222", "num": 2}]}, {"number": "2", "episodes": [{"id": "333", "num": 1}]}]}}}]};</script></body></html>"""

TV2DK_PAGE = """<html><body><article>
<div x-data="video_player({'jwpMediaId': 'sPp5z21q'})"></div>
<div x-data="simple_player({'videoId': 'oD9cyq0m'})"></div>
</article></body></html>"""

TV2DK_BORNHOLM_API = """{"d": "title: 'Bornholm Title', sources: [{'src': 'https://cdn.example.com/born.m3u8', 'type': 'application/x-mpegurl'}],"}"""

TV2HU_SEARCH = """{"contentType": "video", "id": 249240, "playerId": "abc123", "seriesInfo": {"seasonNr": 1, "episodeNr": 213}, "title": "Mintaapak - 213. epizod", "seriesTitle": "Mintaapak", "length": 2164, "description": "TV2Hu description here", "thumbnailUrl": "/thumb.jpg", "uploadedAt": "2021.08.25"}"""

TV2HU_STREAM_URL = """{"url": "https://cdn.example.com/tv2hu/video.json"}"""

TV2HU_VIDEO_JSON = """{"bitrates": {"hls": "https://cdn.example.com/tv2hu/index.m3u8"}}"""

TV2HU_SERIES = """{"cards": [{"slug": "mintaapak/mintaapak_213_epizod_resz"}, {"slug": "taxi_2"}]}"""

TV4_ASSET = """{"metadata": {"title": "Kalla Fakta 5 (english subtitles)", "description": "2491650", "seriesTitle": "Kalla fakta", "duration": 1335, "image": "https://cdn.example.com/tv4.jpg", "broadcast_date_time": "2013-11-25T10:00:00Z", "isLive": false, "seasonNumber": 1, "episodeTitle": "Episode 5", "episodeNumber": 5}}"""

TV4_PLAY = """{"playbackItem": {"manifestUrl": "https://cdn.example.com/tv4/index.m3u8"}}"""

TV5MONDEPLUS_PAGE = """<html><head></head><body>
<h1 class="main-title">Baudouin, l'heritage d'un roi</h1>
<div class="ep-summary"><div class="text">TV5MondePlus summary description here</div></div>
<div class="video_player_loader" data-broadcast='[{"url": "https://cdn.example.com/tv5/index.m3u8", "format": "m3u8"}, {"url": "https://cdn.example.com/tv5/deferred-asset", "type": "application/deferred", "token": "tok123"}]' data-metadata='{"content": {"id": "65931", "title": "Baudouin Title", "series": "Baudouin Series", "publishDate_ts": 1706641242, "duration": 4842}}' data-image="https://cdn.example.com/tv5.jpg" data-captions='{"files": [{"file": "https://cdn.example.com/tv5-fr.vtt", "label": "fra"}]}' data-guid="12345678-1234-1234-1234-123456789012"></div>
</body></html>"""

TV5MONDEPLUS_DEFERRED = """[{"url": "https://cdn.example.com/tv5/materials/ABCDEFGHIJ_1234567/deferred.m3u8"}]"""

TV5UNIS_VIDEO_API = """{"data": {"productById": {"title": "Antigone", "summary": "TV5Unis video description here", "tags": ["drama"], "duration": 61, "seasonNumber": null, "episodeNumber": null, "collection": {"title": "Collection Title"}, "rating": {"name": "G"}, "videoElement": {"__typename": "Video", "mediaId": "56862325352147149dce0ae139afced6", "encodings": {"hls": {"url": "https://cdn.example.com/tv5unis/index.m3u8"}}}}}}"""

TV5UNIS_API = """{"data": {"productByRootProductSlug": {"title": "Watatatow Episode", "summary": "TV5Unis series description here", "tags": ["kids", "series"], "duration": 1440, "seasonNumber": 11, "episodeNumber": 1, "collection": {"title": "Watatatow"}, "rating": {"name": "8+"}, "videoElement": {"__typename": "Video", "mediaId": "2c06e4af20f0417b86c2536825287690", "encodings": {"hls": {"url": "https://cdn.example.com/tv5unis2/index.m3u8"}}}}}}"""

TVC_API = """{"title": "TVC Title Here", "picture": "https://cdn.example.com/tvc.jpg", "duration": 1122, "path": {"quality": [{"url": "https://cdn.example.com/cdnvideo/720p-abc/tvc-720.mp4", "width": 1280, "height": 720, "bitrate": 2500}, {"url": "https://cdn.example.com/cdnvideo/360p-def/tvc-360.mp4", "width": 640, "height": 360, "bitrate": 800}]}}"""

TVC_ARTICLE_PAGE = """<html><head>
<meta property="og:title" content="TVC Article Title Here"/>
<meta property="og:description" content="TVC article description here"/>
<meta property="og:image" content="https://cdn.example.com/tvc-article.jpg"/>
<meta property="og:video:url" content="http://www.tvc.ru/video/iframe/id/74622/isPlay/false/id_stat/channel/?acc_video_id=/channel/brand/id/17/show/episodes/episode_id/39702"/>
</head><body></body></html>"""

TVIGLE_PAGE = """<html><body><div class="player" id="1848932"></div></body></html>"""

TVIGLE_API = """{"playlist": {"items": [{"title": "Tvigle Title Here", "description": "Tvigle description here", "thumbnail": "https://cdn.example.com/tvigle.jpg", "durationMilliseconds": 6586000, "ageRestrictions": "12+", "videos": {"hls": "https://cdn.example.com/tvigle/index.m3u8", "dash": "https://cdn.example.com/tvigle/index.mpd", "mp4": {"720p": "https://cdn.example.com/tvigle-720.mp4", "360p": "https://cdn.example.com/tvigle-360.mp4"}}, "video_files_size": {"mp4": {"720p": 123456, "360p": 65432}}}]}}"""

TVN24_PAGE = """<html><head>
<meta property="og:title" content="TVN24 Title Here"/>
<meta property="og:description" content="TVN24 description here"/>
<meta property="og:image" content="https://cdn.example.com/tvn24.jpg"/>
</head><body>
<div data-quality='{"720p": "https://cdn.example.com/tvn24-720.mp4", "480p": "https://cdn.example.com/tvn24-480.mp4"}'></div>
<div data-share-params='{"id": "1584444"}'></div>
<div data-poster="https://cdn.example.com/tvn24-poster.jpg"></div>
</body></html>"""

TVO_API = """{"data": {"getTVOOrgVideo": {"contentCategory": "Documentaries", "description": "TVO description here", "length": "58:51", "program": {"nodeUrl": "/programs/tvo-at-amo", "title": "TVO at AMO"}, "programOrder": 1, "publishedAt": "2025-09-04T10:00:00Z", "season": 1, "tags": ["ontario", "trade"], "thumbnail": "https://cdn.example.com/tvo.jpg", "title": "How Can Ontario Survive the Trade War?", "videoSource": {"brightcoveRefId": "6377531034112"}}}}"""

TVOPENGR_WATCH_PAGE = """<html><head>
<meta property="og:url" content="https://www.tvopen.gr/watch/101009/nikoskaprabelosdenexoymekanenanasthenhsemethmethmetallaxhomikron"/>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "TVOpenGr Title Here", "description": "TVOpenGr JSON-LD description", "thumbnailUrl": "https://opentv-static.siliconweb.com/imgHandler/1920/d573ba71-ec5f-43c6-b4cb-d181f327d3a8.jpg", "uploadDate": "2022-01-09T10:00:00Z", "duration": "PT4M6S", "contentUrl": "https://cdn.example.com/tvopen.mp4"}</script>
</head><body>
<div class="description"><span>TVOpenGr page description here</span></div>
</body></html>"""

TVOPENGR_PLAYER = """{"stream": "https://cdn.example.com/tvopen/index.m3u8", "httpstream": "https://cdn.example.com/tvopen-http.mp4", "mpegdash": "https://cdn.example.com/tvopen/index.mpd"}"""

TVOPENGR_EMBED_PAGE = """<html><head>
<meta property="og:url" content="https://www.tvopen.gr/watch/100963/koronoiosapotoysdieythyntestonsxoleionselftestgiaosoysdenbrhkan"/>
<meta property="og:title" content="TVOpenGr Embed Title Here"/>
</head><body></body></html>"""

TELECARIBE_LIVE_PAGE = """<html><head>
<meta property="og:title" content="Senal en vivo | Telecaribe VOD"/>
</head><body>
<script>window.firstPageId = "live99";</script>
<link href="https://example.com/telecaribe-props-live.json" id="features_live99"/>
</body></html>"""

TELECARIBE_PROPS_LIVE = """{"props": {"render": {"compProps": [{"url": "https://example.com/telecaribe-player-live"}]}}}"""

PAGES = {
    'http://www.tagesschau.de/multimedia/video/video-102143.html': TAGESSCHAU_PAGE,
    'http://www.tagesschau.de/multimedia/audio/audio-29417.html': TAGESSCHAU_AUDIO_PAGE,
    'http://www.teachertube.com/viewVideo.php?video_id=339997': TEACHERTUBE_PAGE,
    'http://www.teachertube.com/user/profile/rbhagwati2': TEACHERTUBE_USER_PAGE,
    'http://www.teachertube.com/ajax-user/user-videos/rbhagwati2?page=2': TEACHERTUBE_USER_PAGE2,
    'https://teamtreehouse.com/library/application-overview-2': TEAMTREEHOUSE_VIDEO_PAGE,
    'https://teamtreehouse.com/library/deploying-a-react-app': TEAMTREEHOUSE_WORKSHOP_PAGE,
    'https://www.play.telecaribe.co/breicok': TELECARIBE_PAGE,
    'https://example.com/telecaribe-props.json': TELECARIBE_PROPS,
    'https://example.com/telecaribe-player2': TELECARIBE_PLAYER,
    'https://www.play.telecaribe.co/live': TELECARIBE_LIVE_PAGE,
    'https://example.com/telecaribe-props-live.json': TELECARIBE_PROPS_LIVE,
    'https://example.com/telecaribe-player-live': TELECARIBE_LIVE_PLAYER,
    'https://t.me/europa_press/613?embed=1': TELEGRAM_EMBED,
    'https://t.me/vorposte/29342?embed=1': TELEGRAM_EMBED2,
    'http://www.telewebion.ir/episode/0x1b3139c/': None,
    'https://www.tf1.fr/tmc/quotidien-avec-yann-barthes/videos/quotidien-premiere-partie-11-juin-2019.html': None,
    'https://www.theguardian.com/news/audio/2023/nov/03/we-are-just-getting-started-the-plastic-eating-bacteria-that-could-change-the-world-podcast': GUARDIAN_PAGE,
    'https://www.theguardian.com/football/series/theguardianswomensfootballweekly': GUARDIAN_LIST_PAGE,
    'https://www.theguardian.com/football/series/theguardianswomensfootballweekly?page=1': GUARDIAN_LIST_PAGE,
    'https://www.thisoldhouse.com/furniture/21017078/how-to-build-a-storage-bench': THISOLDHOUSE_BC_PAGE,
    'https://www.thisoldhouse.com/21083431/seaside-transformation-the-westerly-project': THISOLDHOUSE_ZYPE_PAGE,
    'https://3speak.tv/watch?v=dannyshine/wjgoxyfy': THREESPEAK_PAGE,
    'https://3speak.tv/user/theycallmedan': THREESPEAK_USER_PAGE,
    'http://www.tmz.com/videos/0-cegprt2p/': TMZ_PAGE,
    'https://www.toutiao.com/video/7505382061495176511/': TOUTIAO_PAGE,
    'https://www.trtworld.com/video/news/turkiye-switches-to-sustainable-tourism-16067690': TRTWORLD_PAGE,
    'https://www.trtworld.com/video/africa-matters/locals-learning-to-cope-with-rising-tides-of-kenyas-great-lakes-16059545': TRTWORLD_YT_PAGE,
    'https://trueid.id/movie/XYNlDOZZJzL6/pengabdi-setan/': TRUEID_PAGE,
    'http://www.tube8.com/teen/kasia-music-video/229795/': TUBE8_PAGE,
    'https://tubitv.com/tv-shows/554628/': TUBITV_PAGE,
    'https://tubitv.com/series/300000435/the-saddle-club/season-1': TUBITV_SHOW_PAGE,
    'https://www.tvsyd.dk/nyheder/28-10-2019/1930/1930-28-okt-2019?autoplay=1': TV2DK_PAGE,
    'https://tv2play.hu/mintaapak/mintaapak_213_epizod_resz': None,
    'https://tv2play.hu/szalag/59?rendezes=nepszeruseg': None,
    'http://www.tv4.se/kalla-fakta/klipp/kalla-fakta-5-english-subtitles-2491650': None,
    'https://www.tv5monde.com/tv/video/65931-baudouin-l-heritage-d-un-roi-baudouin-l-heritage-d-un-roi': TV5MONDEPLUS_PAGE,
    'https://www.tv5unis.ca/videos/bande-annonces/144041': None,
    'https://www.tv5unis.ca/videos/watatatow/saisons/11/episodes/1': None,
    'http://www.tvc.ru/channel/brand/id/29/show/episodes/episode_id/39702/': TVC_ARTICLE_PAGE,
    'http://www.tvigle.ru/video/sokrat/': TVIGLE_PAGE,
    'http://www.tvn24.pl/wiadomosci-z-kraju,3/oredzie-artura-andrusa,702428.html': TVN24_PAGE,
    'https://www.tvo.org/video/how-can-ontario-survive-the-trade-war': None,
    'https://www.tvopen.gr/watch/101009/nikoskaprabelosdenexoymekanenanasthenhsemethmethmetallaxhomikron': TVOPENGR_WATCH_PAGE,
    'https://cdn.ethnos.gr/embed/100963': TVOPENGR_EMBED_PAGE,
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
    # urllib never sends the fragment.
    url = url.split('#', 1)[0]
    if url.startswith('https://graph.telewebion.ir/graphql'):
        return FakeResponse(TELEWEBION_API, url)
    if url.startswith('https://www.tf1.fr/graphql/web'):
        return FakeResponse(TF1_API, url)
    if url.startswith('https://api.watch.thechosen.tv/v1/videos/'):
        return FakeResponse(THECHOSEN_API, url)
    if url.startswith('https://playout.3qsdn.com/config/'):
        return FakeResponse(THREEQSDN_CONFIG, url)
    if url.startswith('https://trueid.id/cmsPostProxy/') or url.startswith('https://vn.trueid.net/cmsPostProxy/') or url.startswith('https://trueid.ph/cmsPostProxy/'):
        return FakeResponse(TRUEID_STREAM, url)
    if url.startswith('https://hmy0rc1bo2.execute-api.ca-central-1.amazonaws.com/graphql'):
        return FakeResponse(TVO_API, url)
    if url.startswith('https://play.tv2bornholm.dk/controls/AJAX.aspx/specifikVideo'):
        return FakeResponse(TV2DK_BORNHOLM_API, url)
    if url.startswith('https://tv2play.hu/api/search/'):
        return FakeResponse(TV2HU_SEARCH, url)
    if url.startswith('https://tv2play.hu/api/streaming-url'):
        return FakeResponse(TV2HU_STREAM_URL, url)
    if url.startswith('https://cdn.example.com/tv2hu/video.json'):
        return FakeResponse(TV2HU_VIDEO_JSON, url)
    if url.startswith('https://tv2play.hu/api/ribbons/'):
        return FakeResponse(TV2HU_SERIES, url)
    if url.startswith('https://playback2.a2d.tv/asset/'):
        return FakeResponse(TV4_ASSET, url)
    if url.startswith('https://playback2.a2d.tv/play/'):
        return FakeResponse(TV4_PLAY, url)
    if url.startswith('https://api.tv5monde.com/player/asset/'):
        return FakeResponse(TV5MONDEPLUS_DEFERRED, url)
    if url.startswith('https://api.tv5unis.ca/graphql'):
        if 'productById' in url:
            return FakeResponse(TV5UNIS_VIDEO_API, url)
        return FakeResponse(TV5UNIS_API, url)
    if url.startswith('http://www.tvc.ru/video/json/id/'):
        return FakeResponse(TVC_API, url)
    if url.startswith('http://cloud.tvigle.ru/api/play/video/'):
        return FakeResponse(TVIGLE_API, url)
    if url.startswith('https://www.tvopen.gr/templates/data/player'):
        return FakeResponse(TVOPENGR_PLAYER, url)
    if url.startswith('https://www.theguardian.com/football/series/theguardianswomensfootballweekly?page=2'):
        return FakeResponse('', 'https://www.theguardian.com/football/series/theguardianswomensfootballweekly')
    if url.startswith('https://www.thisoldhouse.com/videos/zype/'):
        return FakeResponse('', url)
    if url.endswith('.mp4'):
        # HEAD probes (_is_valid_url) for direct media URLs.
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
    from yt_dlp.extractor.tagesschau import TagesschauIE
    from yt_dlp.extractor.teachertube import TeacherTubeIE, TeacherTubeUserIE
    from yt_dlp.extractor.teamtreehouse import TeamTreeHouseIE
    from yt_dlp.extractor.telecaribe import TelecaribePlayIE
    from yt_dlp.extractor.telegram import TelegramEmbedIE
    from yt_dlp.extractor.telewebion import TelewebionIE
    from yt_dlp.extractor.testurl import TestURLIE
    from yt_dlp.extractor.tf1 import TF1IE
    from yt_dlp.extractor.thechosen import TheChosenIE
    from yt_dlp.extractor.theguardian import TheGuardianPodcastIE, TheGuardianPodcastPlaylistIE
    from yt_dlp.extractor.thisoldhouse import ThisOldHouseIE
    from yt_dlp.extractor.threeqsdn import ThreeQSDNIE
    from yt_dlp.extractor.threespeak import ThreeSpeakIE, ThreeSpeakUserIE
    from yt_dlp.extractor.tmz import TMZIE
    from yt_dlp.extractor.toutiao import ToutiaoIE
    from yt_dlp.extractor.trtworld import TrtWorldIE
    from yt_dlp.extractor.trueid import TrueIDIE
    from yt_dlp.extractor.tube8 import Tube8IE
    from yt_dlp.extractor.tubitv import TubiTvIE, TubiTvShowIE
    from yt_dlp.extractor.tv2dk import TV2DKIE, TV2DKBornholmPlayIE
    from yt_dlp.extractor.tv2hu import TV2HuIE, TV2HuSeriesIE
    from yt_dlp.extractor.tv4 import TV4IE
    from yt_dlp.extractor.tv5mondeplus import TV5MondePlusIE
    from yt_dlp.extractor.tv5unis import TV5UnisVideoIE, TV5UnisIE
    from yt_dlp.extractor.tvc import TVCIE, TVCArticleIE
    from yt_dlp.extractor.tvigle import TvigleIE
    from yt_dlp.extractor.tvn24 import TVN24IE
    from yt_dlp.extractor.tvo import TvoIE
    from yt_dlp.extractor.tvopengr import TVOpenGrWatchIE, TVOpenGrEmbedIE
    return {
        'tagesschau': (TagesschauIE, 'http://www.tagesschau.de/multimedia/video/video-102143.html'),
        'tagesschau_audio': (TagesschauIE, 'http://www.tagesschau.de/multimedia/audio/audio-29417.html'),
        'teachertube': (TeacherTubeIE, 'http://www.teachertube.com/viewVideo.php?video_id=339997'),
        'teachertube_user': (TeacherTubeUserIE, 'http://www.teachertube.com/user/profile/rbhagwati2'),
        'teamtreehouse_video': (TeamTreeHouseIE, 'https://teamtreehouse.com/library/application-overview-2'),
        'teamtreehouse_workshop': (TeamTreeHouseIE, 'https://teamtreehouse.com/library/deploying-a-react-app'),
        'telecaribe': (TelecaribePlayIE, 'https://www.play.telecaribe.co/breicok'),
        'telecaribe_live': (TelecaribePlayIE, 'https://www.play.telecaribe.co/live'),
        'telegram': (TelegramEmbedIE, 'https://t.me/europa_press/613'),
        'telegram_playlist': (TelegramEmbedIE, 'https://t.me/vorposte/29342'),
        'telewebion': (TelewebionIE, 'http://www.telewebion.ir/episode/0x1b3139c/'),
        'testurl': (TestURLIE, 'test:'),
        'tf1': (TF1IE, 'https://www.tf1.fr/tmc/quotidien-avec-yann-barthes/videos/quotidien-premiere-partie-11-juin-2019.html'),
        'thechosen': (TheChosenIE, 'https://watch.thechosen.tv/video/184683594325'),
        'guardian': (TheGuardianPodcastIE, 'https://www.theguardian.com/news/audio/2023/nov/03/we-are-just-getting-started-the-plastic-eating-bacteria-that-could-change-the-world-podcast'),
        'guardian_playlist': (TheGuardianPodcastPlaylistIE, 'https://www.theguardian.com/football/series/theguardianswomensfootballweekly'),
        'thisoldhouse_bc': (ThisOldHouseIE, 'https://www.thisoldhouse.com/furniture/21017078/how-to-build-a-storage-bench'),
        'thisoldhouse_zype': (ThisOldHouseIE, 'https://www.thisoldhouse.com/21083431/seaside-transformation-the-westerly-project'),
        'threeqsdn': (ThreeQSDNIE, 'https://playout.3qsdn.com/7201c779-6b3c-11e7-a40e-002590c750be'),
        'threeqsdn_embed': (ThreeQSDNIE, 'https://example.com/threeqsdn-page'),
        'threespeak': (ThreeSpeakIE, 'https://3speak.tv/watch?v=dannyshine/wjgoxyfy'),
        'threespeak_user': (ThreeSpeakUserIE, 'https://3speak.tv/user/theycallmedan'),
        'tmz': (TMZIE, 'http://www.tmz.com/videos/0-cegprt2p/'),
        'toutiao': (ToutiaoIE, 'https://www.toutiao.com/video/7505382061495176511/'),
        'trtworld': (TrtWorldIE, 'https://www.trtworld.com/video/news/turkiye-switches-to-sustainable-tourism-16067690'),
        'trtworld_yt': (TrtWorldIE, 'https://www.trtworld.com/video/africa-matters/locals-learning-to-cope-with-rising-tides-of-kenyas-great-lakes-16059545'),
        'trueid': (TrueIDIE, 'https://trueid.id/movie/XYNlDOZZJzL6/pengabdi-setan/'),
        'tube8': (Tube8IE, 'http://www.tube8.com/teen/kasia-music-video/229795/'),
        'tubitv': (TubiTvIE, 'https://tubitv.com/tv-shows/554628/s01-e01-rise-of-the-snakes'),
        'tubitv_show': (TubiTvShowIE, 'https://tubitv.com/series/300000435/the-saddle-club/season-1'),
        'tv2dk': (TV2DKIE, 'https://www.tvsyd.dk/nyheder/28-10-2019/1930/1930-28-okt-2019?autoplay=1#player'),
        'tv2dk_bornholm': (TV2DKBornholmPlayIE, 'http://play.tv2bornholm.dk/?area=specifikTV&id=781021'),
        'tv2hu': (TV2HuIE, 'https://tv2play.hu/mintaapak/mintaapak_213_epizod_resz'),
        'tv2hu_series': (TV2HuSeriesIE, 'https://tv2play.hu/szalag/59?rendezes=nepszeruseg'),
        'tv4': (TV4IE, 'http://www.tv4.se/kalla-fakta/klipp/kalla-fakta-5-english-subtitles-2491650'),
        'tv5mondeplus': (TV5MondePlusIE, 'https://www.tv5monde.com/tv/video/65931-baudouin-l-heritage-d-un-roi-baudouin-l-heritage-d-un-roi'),
        'tv5unis_video': (TV5UnisVideoIE, 'https://www.tv5unis.ca/videos/bande-annonces/144041'),
        'tv5unis': (TV5UnisIE, 'https://www.tv5unis.ca/videos/watatatow/saisons/11/episodes/1'),
        'tvc': (TVCIE, 'http://www.tvc.ru/video/iframe/id/74622/isPlay/false/id_stat/channel/?acc_video_id=/channel/brand/id/17/show/episodes/episode_id/39702'),
        'tvc_article': (TVCArticleIE, 'http://www.tvc.ru/channel/brand/id/29/show/episodes/episode_id/39702/'),
        'tvigle': (TvigleIE, 'http://www.tvigle.ru/video/sokrat/'),
        'tvn24': (TVN24IE, 'http://www.tvn24.pl/wiadomosci-z-kraju,3/oredzie-artura-andrusa,702428.html'),
        'tvo': (TvoIE, 'https://www.tvo.org/video/how-can-ontario-survive-the-trade-war'),
        'tvopengr_watch': (TVOpenGrWatchIE, 'https://www.tvopen.gr/watch/101009/nikoskaprabelosdenexoymekanenanasthenhsemethmethmetallaxhomikron'),
        'tvopengr_embed': (TVOpenGrEmbedIE, 'https://cdn.ethnos.gr/embed/100963'),
    }[cls]

EMBED_PAGES = {
    'threeqsdn_embed': THREEQSDN_EMBED_PAGE,
}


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
        if key == 'toutiao':
            # C++ has no cookie jar, so the ttwid bootstrap in
            # _real_initialize is not ported; _real_extract only.
            cls._real_initialize = lambda self: None
        ie = cls(ydl)
        try:
            if key in EMBED_PAGES:
                info = ie._extract_from_webpage(url, EMBED_PAGES[key])
            else:
                info = ie.extract(url)
        except Exception as e:
            print(f'=== {key}: ERROR {type(e).__name__}: {e}')
            continue
        print(f'=== {key} ===')
        print(dump(info))


if __name__ == '__main__':
    main()
