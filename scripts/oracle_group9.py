"""Oracle for the C++ group9 port: run Python yt-dlp's real extractors
on the same fixtures the C++ tests embed, and dump JSON.

Usage: python3 cpp/scripts/oracle_group9.py [case ...]
"""
import io
import json
import sys
from urllib.parse import parse_qs, urlparse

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

TOON_EPISODE_API = """{"objects": [{"episode_name": "Football", "episode_id": "217147", "entry_id": "0_abc123", "thumbnail_url": "https://cdn.example.com/tg.jpg", "description": "Bernard decides to play football in order to be better than Lloyd and tries to beat him no matter how, he even cheats.", "hms": "10:00", "show_name": "Bernard", "season_num": "2", "episode_num": "1", "categories": ["Animation"]}]}"""

TOON_SHOW_API = """{"show_name": "Om Nom Stories Around The World", "objects": [{"episode_name": "Episode One", "episode_id": "227760", "entry_id": "0_ep1", "thumbnail_url": "https://cdn.example.com/tg1.jpg", "description": "First episode", "hms": "5:00", "show_name": "Om Nom Stories Around The World", "season_num": "1", "episode_num": "1", "categories": ["Animation"]}, {"episode_name": "Episode Two", "episode_id": "227761", "entry_id": "0_ep2", "thumbnail_url": "https://cdn.example.com/tg2.jpg", "description": "Second episode", "hms": "6:30", "show_name": "Om Nom Stories Around The World", "season_num": "1", "episode_num": "2", "categories": ["Animation"]}]}"""

DEMOCRACY_PAGE = """<html><head><meta property="og:description" content="Democracy Now! description here"/></head><body>
<script type="text/json">{"title": "Daily Show for July 03, 2015", "file": "https://cdn.example.com/dn2015-0703-001.mp4", "audio": "https://cdn.example.com/dn2015-0703-001.mp3", "video": "", "high_res_video": "https://cdn.example.com/dn2015-0703-001-hi.mp4", "image": "https://cdn.example.com/dn.jpg", "caption_file": "https://cdn.example.com/dn.srt", "captions": [{"language": "es", "url": "https://cdn.example.com/dn-es.srt"}]}</script>
</body></html>"""

TRUTH_API = """{"id": "108779000807761862", "content": "<p>Truth post text here</p>", "created_at": "2022-08-07T01:30:27.000Z", "account": {"username": "realDonaldTrump", "display_name": "Donald J. Trump"}, "media_attachments": [{"url": "https://cdn.example.com/truth.mov", "type": "video"}], "reblogs_count": 5, "favourites_count": 10, "replies_count": 3}"""

TELEGRAAF_GRAPHQL = """{"data": {"article": {"videos": [{"videoId": "gaMItuoSeUg2"}]}}}"""

TELEGRAAF_PLAYLIST = """{"items": [{"title": "Historisch scheepswrak slaat na 100 jaar los", "description": "Telegraaf description here", "duration": 55, "poster": "https://cdn.example.com/tel.jpg", "datecreated": "2019-11-03 10:00:00", "locations": {"adaptive": [{"src": "https://cdn.example.com/tel.m3u8"}, {"src": "https://cdn.example.com/tel.mpd"}], "progressive": [{"sources": [{"src": "https://cdn.example.com/tel-720.mp4"}], "label": "720p", "width": 1280, "height": 720}]}}]}"""

TVI_TOKEN = "wmsauthtoken123"

TVI_PAGE1 = """<html><head>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "TVEpisode", "seasonNumber": 8, "name": "Jornal das 8"}</script>
<meta property="og:title" content="OG Jornal title"/>
</head><body>
<script>
var x = 1;
 opts = { video: [{"videoUrl": "https://cdn.example.com/tvi.m3u8", "title": "Jornal das 8 - 26 de dezembro de 2021", "cover": "https://img.iol.pt/image/id/61c8ee630cf2cc58e7d98d9f/", "duration": 4167, "episodeNum": 8}] };
</script></body></html>"""

TVI_PAGE2 = """<html><head></head><body>
<script>
 opts = { video: [{"videoUrl": "https://cdn.example.com/tvi2.m3u8", "title": "David e Mickael Carreira respondem", "cover": "https://img.iol.pt/image/id/62c416490cf2ea367d4433fd/", "duration": 148}] };
</script></body></html>"""

TVI_PAGE3 = """<html><head>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "TVEpisode", "seasonNumber": 1, "name": "Para Sempre"}</script>
</head><body>
<script>
 opts = { video: [{"videoUrl": "https://cdn.example.com/tvi3.m3u8", "title": "Quem denunciou Pedro?", "cover": "https://img.iol.pt/image/id/62eda30b0cf2ea367d48973b/", "duration": 1250, "episodeNum": 187}] };
</script></body></html>"""

DLIVE_VOD_API = """{"data": {"pastBroadcast": {"content": "DLive VOD description", "createdAt": 1562011015000, "length": 3600, "playbackUrl": "https://cdn.example.com/dlive.m3u8", "title": "Minecraft with james charles epic", "thumbnailUrl": "https://cdn.example.com/dlive.jpg", "viewCount": 42}}}"""

DLIVE_STREAM_API = """{"data": {"userByDisplayName": {"livestream": {"content": "Stream description", "createdAt": 1562011015000, "title": "Live stream title", "thumbnailUrl": "https://cdn.example.com/dlive-live.jpg", "watchingCount": 7}, "username": "pdp"}}}"""

JOVE_PAGE = """<html><head>
<meta name="citation_title" content="Electrode Positioning and Montage in Transcranial Direct Current Stimulation"/>
<meta name="citation_publication_date" content="2011/05/23"/>
<meta property="og:image" content="https://cdn.example.com/jove.png"/>
<meta name="num_comments" content="42 Comments"/>
</head><body>
<a href="/video-chapters?videoid=2744">chapters</a>
<div id="section_body_summary"><p class="jove_content">Jove description here</p></div>
</body></html>"""

JOVE_XML = """<chapters video="https://cdn.example.com/jove.mp4"/>"""

SCREENREC_PAGE_VARS = """<html><head><meta property="og:image" content="https://cdn.example.com/sr-og.jpg"/></head><body>
<script>var vars = {clip_id: "clip123", foo: 1};</script>
</body></html>"""

SCREENREC_PAGE_PARAMS = """<html><head><meta property="og:image" content="https://cdn.example.com/sr-og.jpg"/></head><body>
<script>var params = {live_id: "live456", foo: 1};</script>
</body></html>"""

SCREENREC_XML1 = """<response><info><url>https://cdn.example.com/sr.m3u8</url><meta><clip_image>https://cdn.example.com/sr.jpg</clip_image><clip_date_created>2026-11-19</clip_date_created><clip_long_descr>ScreenRec long description</clip_long_descr><clip_title>Settings Panel Overview Tour</clip_title></meta></info></response>"""

SCREENREC_XML2 = """<response><info><url>https://cdn.example.com/sr2.m3u8</url><meta><clip_image>https://cdn.example.com/sr2.jpg</clip_image><clip_date_created>2026-11-17</clip_date_created><clip_descr>ScreenRec short description</clip_descr><clip_title>Quick Tour of Analytics Panel</clip_title></meta></info></response>"""

NOODLE_PAGE = """<html><head>
<meta property="og:title" content="Aria alexander manojob"/>
<meta property="og:image" content="https://cdn.example.com/noodle.jpg"/>
<meta property="og:description" content="Aria alexander manojob watch online hight quality video"/>
<meta name="video:duration" content="15:03"/>
<meta name="video:tag" content="aria, alexander, manojob"/>
<meta name="ya:ovs:views_total" content="12345"/>
<meta name="ya:ovs:likes" content="42"/>
<meta name="ya:ovs:upload_date" content="2019-02-18"/>
</head><body>
<script>window.playlist = {"image": "https://cdn.example.com/noodle-pl.jpg", "sources": [{"file": "/videos/noodle-720.mp4", "label": "720", "type": "mp4"}, {"file": "/videos/noodle.m3u8", "label": "hls", "type": "hls"}]};</script>
</body></html>"""

YOUJIZZ_PAGE = """<html><head><title>Zeichentrick 1</title>
<meta name="rating" content="RTA-5042-1996-1400-1577-RTA"/>
</head><body>
<script>
Encodings = [{"filename": "https://cdn.example.com/yj-720.mp4", "name": "720p"}, {"filename": "https://cdn.example.com/yj.m3u8", "name": "hls"}];
</script>
<p><strong>Runtime:</strong>47:54</p>
<p><strong>Uploaded By: <a href="/user/x">uploadername</a></strong></p>
</body></html>"""

NOVAPLAY_PAGE = """<html><head>
<meta property="og:image" content="https://nbg-img.fite.tv/img/606627_460x260.jpg"/>
<meta property="og:description" content="29 сек"/>
</head><body>
<script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"video": {"title": "Събуди се - събота по NOVA (23.07.2022)", "slug": "ochakvaite/season-0/ochakvaite-2022-07-22-sybudi-se-sat", "duration": "29", "published_at": "2022-07-22T12:05:47Z", "view_count": 123}}}}</script>
</body></html>"""

NOVAPLAY_TOKEN = """{"accessToken": "novatoken123"}"""

NOVAPLAY_STREAMS = """[{"links": {"play": {"href": "https://cdn.example.com/nova.m3u8"}}}]"""

TWENTYMIN_API = """{"content": {"title": "85 000 Franken für 15 perfekte Minuten", "lead": "20min description here", "thumbnail": "https://cdn.example.com/20min.jpg", "communityobject": {"thumbs_up": 10, "thumbs_down": 2}}}"""

FIVETV_PAGE = """<html><head>
<meta property="og:title" content="Россияне выбрали имя для общенациональной платежной системы"/>
<meta property="og:description" content="FiveTV description here"/>
<meta property="og:image" content="https://cdn.example.com/five.jpg"/>
<meta property="og:video:duration" content="180"/>
</head><body>
<div class="player" data-href="https://cdn.example.com/five.mp4">play</div>
</body></html>"""

ROTTEN_PAGE = """<html><head></head><body>
<div class="scoreboard__title">Toy Story 3</div>
<script id="videos" type="application/json">[{"publicId": "VycaVoBKhGuk", "file": "https://cdn.example.com/rt.m3u8", "type": "hls", "title": "Toy Story 3: Trailer 2", "description": "Trailer description", "durationInSeconds": 149.941, "image": "https://cdn.example.com/rt.jpg"}, {"publicId": "other1", "file": "https://cdn.example.com/rt2.m3u8", "type": "hls", "title": "Toy Story 3: Trailer 1", "description": "Other trailer", "durationInSeconds": 100.5, "image": "https://cdn.example.com/rt2.jpg"}]</script>
</body></html>"""

OFTV_PAGE = """<html><head></head><body>
<script src="https://player.zype.com/embed/627d7d95b353db0001dadd1a.js?api_key=TESTKEY123"></script>
<a class="creator-name" href="/creators/x">This is Fire</a>
</body></html>"""

ZYPE_JSON = """{"response": {"body": {"outputs": [{"name": "m3u8", "url": "https://cdn.example.com/oftv.m3u8"}, {"name": "720p", "url": "https://cdn.example.com/oftv-720.mp4", "bitrate": 2500, "height": 720, "width": 1280}], "subtitles": [{"label": "English", "file": "https://cdn.example.com/oftv-en.vtt"}]}, "video": {"title": "E1: Jacky vs Eric", "friendly_title": "", "thumbnails": [{"url": "https://cdn.example.com/oftv.jpg", "width": 640, "height": 360}], "description": "OfTV description here", "published_at": "2022-05-12T21:35:00Z", "duration": 1423, "request_count": 0, "rating": 0}}}"""

OFTV_PLAYLIST_PAGE = """<html><head></head><body>
<script>var remaining_videos = [{"discovery_url": "https://of.tv/video/aaa111"}, {"discovery_url": "https://of.tv/video/bbb222"}];</script>
</body></html>"""

VARZESH3_PAGE = """<html><head>
<title>ویدیو ورزش 3 | دله علی؛ ستاره نوظهور لیگ برتر جزیره</title>
<meta property="og:image" content="https://cdn.example.com/varz.jpg"/>
</head><body>
<source src="https://cdn.example.com/varz.mp4" type="video/mp4"/>
<div class="matn">فوتبال 120</div>
<link rel='canonical' href='/?p=112785'/>
</body></html>"""

NETZKINO_PAGE = """<html><head></head><body>
<script id="__NEXT_DATA__" type="application/json">{"props": {"__dehydratedState": {"queries": [{"state": {"data": {"data": [{"__typename": "CmsMovie", "originalTitle": "Snow Beast", "fskRating": 12, "cast": {"nodes": [{"person": {"name": "Actor One"}}, {"person": {"name": "Actor Two"}}, {"person": {"name": "Actor Three"}}]}, "categories": {"nodes": [{"category": {"title": "Horror"}}, {"category": {"title": "Thriller"}}, {"category": {"title": "Action"}}, {"category": {"title": "Adventure"}}, {"category": {"title": "Drama"}}, {"category": {"title": "Sci-Fi"}}, {"category": {"title": "Fantasy"}}]}, "directors": {"nodes": [{"person": {"name": "Director One"}}]}, "writers": {"nodes": [{"person": {"name": "Writer One"}}]}, "longSynopsis": "Netzkino description here", "runtimeInSeconds": 5400, "productionCountry": "US", "productionYear": 2011, "coverImage": {"masterUrl": "https://cdn.example.com/netz.jpg"}, "videoSource": {"pmdUrl": "snow-beast/master.m3u8"}, "licenses": {"nodes": []}}]}}}]}}}</script>
</body></html>"""

PAGES = {
    'http://www.democracynow.org/shows/2015/7/3': DEMOCRACY_PAGE,
    'https://truthsocial.com/api/v1/statuses/108779000807761862': TRUTH_API,
    'https://content.tmgvideo.nl/playlist/item=gaMItuoSeUg2/playlist.json': TELEGRAAF_PLAYLIST,
    'https://services.iol.pt/matrix?userId=': TVI_TOKEN,
    'https://tviplayer.iol.pt/programa/jornal-das-8/53c6b3903004dc006243d0cf/video/61c8e8b90cf2c7ea0f0f71a9': TVI_PAGE1,
    'https://tviplayer.iol.pt/video/62c4131c0cf2f9a86eac06bb': TVI_PAGE2,
    'https://tviplayer.iol.pt/programa/para-sempre/61716c360cf2365a5ed894c4/episodio/t1e187': TVI_PAGE3,
    'http://www.jove.com/video/2744/electrode-positioning-montage-transcranial-direct-current': JOVE_PAGE,
    'http://www.jove.com/video-chapters?videoid=2744': JOVE_XML,
    'https://screenrec.com/share/lkmH0Zu5gM': SCREENREC_PAGE_VARS,
    'https://screenrec.com/share/deMq9rFaZz': SCREENREC_PAGE_PARAMS,
    'https://adult.noodlemagazine.com/watch/-67421364_456239604': NOODLE_PAGE,
    'http://www.youjizz.com/videos/zeichentrick-1-2189178.html': YOUJIZZ_PAGE,
    'https://play.nova.bg/video/ochakvaite/season-0/ochakvaite-2022-07-22-sybudi-se-sat/606627': NOVAPLAY_PAGE,
    'https://play.nova.bg/api/client': NOVAPLAY_TOKEN,
    'https://nbg-api.fite.tv/api/v2/videos/606627/streams': NOVAPLAY_STREAMS,
    'http://api.20min.ch/video/469148/show': TWENTYMIN_API,
    'http://5-tv.ru/news/96814/': FIVETV_PAGE,
    'http://www.rottentomatoes.com/m/toy_story_3/trailers/VycaVoBKhGuk': ROTTEN_PAGE,
    'http://www.rottentomatoes.com/m/toy_story_3': ROTTEN_PAGE,
    'https://of.tv/video/627d7d95b353db0001dadd1a': OFTV_PAGE,
    'https://player.zype.com/embed/627d7d95b353db0001dadd1a.json?api_key=TESTKEY123': ZYPE_JSON,
    'https://of.tv/creators/this-is-fire/': OFTV_PLAYLIST_PAGE,
    'http://video.varzesh3.com/video/112785/%D8%AF%D9%84%D9%87-%D8%B9%D9%84%DB%8C%D8%9B-%D8%B3%D8%AA%D8%A7%D8%B1%D9%87-%D9%86%D9%88%D8%B8%D9%87%D9%88%D8%B1-%D9%84%DB%8C%DA%AF-%D8%A8%D8%B1%D8%AA%D8%B1-%D8%AC%D8%B2%DB%8C%D8%B1%D9%87': VARZESH3_PAGE,
    'https://www.netzkino.de/details/snow-beast': NETZKINO_PAGE,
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
    import os
    if os.environ.get('ORACLE_DEBUG'):
        print('REQ:', repr(url), 'DATA:', repr(data)[:200], file=sys.stderr)
    # Query / POST dispatch (exact PAGES keys would be order-sensitive).
    if url.startswith('http://api.toongoggles.com/search'):
        return FakeResponse(TOON_EPISODE_API, url)
    if url.startswith('http://api.toongoggles.com/getepisodesbyshow'):
        return FakeResponse(TOON_SHOW_API, url)
    if url.startswith('https://app.telegraaf.nl/graphql'):
        return FakeResponse(TELEGRAAF_GRAPHQL, url)
    if url.startswith('https://graphigo.prd.dlive.tv/'):
        body = data.decode('utf-8') if isinstance(data, (bytes, bytearray)) else (data or '')
        if 'pastBroadcast' in body:
            return FakeResponse(DLIVE_VOD_API, url)
        return FakeResponse(DLIVE_STREAM_API, url)
    if url.startswith('https://service.webvideocore.net/'):
        qs = parse_qs(urlparse(url).query)
        if qs.get('clip_id') == ['live456']:
            return FakeResponse(SCREENREC_XML2, url)
        return FakeResponse(SCREENREC_XML1, url)
    if url in PAGES:
        return FakeResponse(PAGES[url], url)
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
    from yt_dlp.extractor.toongoggles import ToonGogglesIE
    from yt_dlp.extractor.democracynow import DemocracynowIE
    from yt_dlp.extractor.truth import TruthIE
    from yt_dlp.extractor.telegraaf import TelegraafIE
    from yt_dlp.extractor.tviplayer import TVIPlayerIE
    from yt_dlp.extractor.dlive import DLiveVODIE, DLiveStreamIE
    from yt_dlp.extractor.jove import JoveIE
    from yt_dlp.extractor.screenrec import ScreenRecIE
    from yt_dlp.extractor.noodlemagazine import NoodleMagazineIE
    from yt_dlp.extractor.youjizz import YouJizzIE
    from yt_dlp.extractor.novaplay import NovaPlayIE
    from yt_dlp.extractor.twentymin import TwentyMinutenIE
    from yt_dlp.extractor.fivetv import FiveTVIE
    from yt_dlp.extractor.rottentomatoes import RottenTomatoesIE
    from yt_dlp.extractor.oftv import OfTVIE, OfTVPlaylistIE
    from yt_dlp.extractor.varzesh3 import Varzesh3IE
    from yt_dlp.extractor.netzkino import NetzkinoIE
    return {
        'toongoggles_ep': (ToonGogglesIE, 'http://www.toongoggles.com/shows/217143/bernard-season-2/episodes/217147/football'),
        'toongoggles_show': (ToonGogglesIE, 'http://www.toongoggles.com/shows/227759/om-nom-stories-around-the-world'),
        'democracynow': (DemocracynowIE, 'http://www.democracynow.org/shows/2015/7/3'),
        'truth': (TruthIE, 'https://truthsocial.com/@realDonaldTrump/posts/108779000807761862'),
        'telegraaf': (TelegraafIE, 'https://www.telegraaf.nl/video/734366489/historisch-scheepswrak-slaat-na-100-jaar-los'),
        'tviplayer': (TVIPlayerIE, 'https://tviplayer.iol.pt/programa/jornal-das-8/53c6b3903004dc006243d0cf/video/61c8e8b90cf2c7ea0f0f71a9'),
        'tviplayer_noprograma': (TVIPlayerIE, 'https://tviplayer.iol.pt/video/62c4131c0cf2f9a86eac06bb'),
        'tviplayer_episodio': (TVIPlayerIE, 'https://tviplayer.iol.pt/programa/para-sempre/61716c360cf2365a5ed894c4/episodio/t1e187'),
        'dlive_vod': (DLiveVODIE, 'https://dlive.tv/p/pdp+3mTzOl4WR'),
        'dlive_stream': (DLiveStreamIE, 'https://dlive.tv/pdp'),
        'jove': (JoveIE, 'http://www.jove.com/video/2744/electrode-positioning-montage-transcranial-direct-current'),
        'screenrec_vars': (ScreenRecIE, 'https://screenrec.com/share/lkmH0Zu5gM'),
        'screenrec_params': (ScreenRecIE, 'https://screenrec.com/share/deMq9rFaZz'),
        'noodlemagazine': (NoodleMagazineIE, 'https://adult.noodlemagazine.com/watch/-67421364_456239604'),
        'youjizz': (YouJizzIE, 'http://www.youjizz.com/videos/zeichentrick-1-2189178.html'),
        'novaplay': (NovaPlayIE, 'https://play.nova.bg/video/ochakvaite/season-0/ochakvaite-2022-07-22-sybudi-se-sat/606627'),
        'twentyminuten': (TwentyMinutenIE, 'http://www.20min.ch/videotv/?vid=469148&cid=2'),
        'fivetv': (FiveTVIE, 'http://5-tv.ru/news/96814/'),
        'rottentomatoes_video': (RottenTomatoesIE, 'http://www.rottentomatoes.com/m/toy_story_3/trailers/VycaVoBKhGuk'),
        'rottentomatoes_playlist': (RottenTomatoesIE, 'http://www.rottentomatoes.com/m/toy_story_3'),
        'oftv': (OfTVIE, 'https://of.tv/video/627d7d95b353db0001dadd1a'),
        'oftv_playlist': (OfTVPlaylistIE, 'https://of.tv/creators/this-is-fire/'),
        'varzesh3': (Varzesh3IE, 'http://video.varzesh3.com/video/112785/%D8%AF%D9%84%D9%87-%D8%B9%D9%84%DB%8C%D8%9B-%D8%B3%D8%AA%D8%A7%D8%B1%D9%87-%D9%86%D9%88%D8%B8%D9%87%D9%88%D8%B1-%D9%84%DB%8C%DA%AF-%D8%A8%D8%B1%D8%AA%D8%B1-%D8%AC%D8%B2%DB%8C%D8%B1%D9%87'),
        'netzkino': (NetzkinoIE, 'https://www.netzkino.de/details/snow-beast'),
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
