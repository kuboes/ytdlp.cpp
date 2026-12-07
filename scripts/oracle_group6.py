"""Oracle for the C++ group6 port: run Python yt-dlp's real extractors
on the same fixtures the C++ tests embed, and dump JSON.

Usage: python3 cpp/scripts/oracle_group6.py [case ...]
"""
import io
import json
import sys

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

F4M = """<?xml version="1.0" encoding="UTF-8"?>
<manifest xmlns="http://ns.adobe.com/f4m/1.0">
  <baseURL>https://cdn.example.com/vod/</baseURL>
  <mimeType>video/mp4</mimeType>
  <media bitrate="800" width="640" height="360" url="low.mp4"/>
  <media bitrate="2500" width="1280" height="720" url="https://other.example.com/high.mp4"/>
</manifest>"""

DAYSTAR_PAGE = """<html><head>
<meta property="og:title" content="The Dark World of COVID Pt. 1 | Aaron Siri"/>
<meta property="og:description" content="Daystar description here"/>
</head><body>
<iframe src="https://www.lightcast.com/embed/player.php?id=daystar1"></iframe>
</body></html>"""

DAYSTAR_CONFIG = """<html><body><script>
var player = {image: "https://cdn.example.com/daystar.jpg", sources: [{"file": "daystar-video.m3u8", "type": "m3u8"}, {"file": "daystar-video.mp4", "type": "mp4"}]};
</script></body></html>"""

NEWSY_PAGE = """<html><head>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "NFT Art Auctions Have A Piracy Problem", "description": "LD description of the NFT story", "thumbnailUrl": "https://cdn.newsy.com/images/videos/x/1620927824_xyrrP4.jpg", "uploadDate": "2021-05-18T12:00:00Z", "duration": "PT339630S"}</script>
</head><body>
<div data-video-player="{&quot;id&quot;: &quot;609d65125b086c24fb529312&quot;, &quot;stream&quot;: &quot;https://cdn.example.com/newsy.m3u8&quot;, &quot;headline&quot;: &quot;NFT Headline&quot;, &quot;duration&quot;: 339630, &quot;image&quot;: &quot;https://cdn.newsy.com/images/videos/x/1620927824_xyrrP4.jpg&quot;}"></div>
</body></html>"""

SLIDESHARE_PAGE = """<html><head><title>Keynote Presentation: Managing Scale and Complexity</title></head><body>
<p id="slideshow-description-paragraph">This was a keynote presentation at the NoSQL Now! 2013 Conference.</p>
<script>$.extend({}, slideshare_object, {"slideshow": {"id": 25665706, "title": "Managing Scale and Complexity", "type": "video", "pin_image_url": "https://cdn.example.com/ss.jpg"}, "doc": "keynote-presentation-managing-scale-and-complexity", "jsplayer": {"video_bucket": "https://cdn.example.com/bucket/", "video_extension": "mp4"}});</script>
</body></html>"""

SPIEGEL_PAGE = """<html><head>
<meta property="og:title" content="Vulkan Tungurahua in Ecuador ist wieder aktiv - DER SPIEGEL"/>
</head><body><script>var cfg = {"mediaId": "II0BUyxY", "other": 1};</script></body></html>"""

DFB_XML = """<?xml version="1.0"?>
<root><video><url>https://stream.example.com/dfb/access</url><title>U 19-EM: Stimmen zum Spiel gegen Russland</title><time_date>14.07.2015</time_date></video></root>"""

DFB_TOKEN_M3U8 = """<?xml version="1.0"?>
<root><token url="https://cdn.example.com/dfb.m3u8" auth="dfbtoken1"/></root>"""

DFB_TOKEN_F4M = """<?xml version="1.0"?>
<root><token url="https://cdn.example.com/dfb.f4m" auth="dfbtoken2"/></root>"""

PEERTV_PAGE = """<html><head>
<meta property="og:description" content="PeerTV description here"/>
<meta property="og:image" content="https://cdn.example.com/peer.jpg"/>
</head><body><h1>Die Brunnenburg</h1>
<script src="https://player.peer.tv/js/abc123XYZ/"></script>
</body></html>"""

PEERTV_JS = """var cfg = {'session_id': 'sess9876'};"""

PEERTV_JSC = """var player = {'playlist_url': "https://cdn.example.com/peer.m3u8"};"""

CRTVG_PAGE = """<html><head>
<meta property="og:title" content="Os caimáns do Tea | CRTVG"/>
<meta name="description" content="CRTVG description here"/>
<meta property="og:image" content="https://cdn.example.com/crtvg.jpg"/>
</head><body><script>var url = "https://cdn.example.com/crtvg/5839623";</script></body></html>"""

UMG_PAGE = """<html><head>
<meta name="umg-artist-screenname" content="Sido"/>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "Jedes Wort ist Gold wert", "description": "LD desc duplicates title", "thumbnailUrl": "https://images.universal-music.de/img/assets/umg.jpg", "uploadDate": "2017-12-18T10:00:00Z", "duration": "PT3M30S"}</script>
</head><body><div class="_3Y0Lj">UMG description text here</div></body></html>"""

EPOCH_PAGE = """<html><head><title>Epoch Test Title - The Epoch Times</title></head><body>
<div id="videobox" data-id="a3dd732c-4750-4bc8-8156-69180668bda1"></div>
</body></html>"""

ANGEL_PAGE = """<html><head>
<meta property="og:title" content="Tuttle Twins Season 1, Episode 1: When Laws Give You Lemons"/>
<meta property="og:description" content="Angel description here"/>
<meta property="og:image" content="https://images.angelstudios.com/image/upload/w_800,h_450/angel-app/tuttle.jpg"/>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "LD Angel Title", "description": "LD Angel desc", "thumbnailUrl": "https://images.angelstudios.com/image/upload/angel-app/tuttle-ld.jpg", "uploadDate": "2024-01-15T10:00:00Z", "duration": "PT22M39S", "contentUrl": "https://cdn.example.com/angel.m3u8"}</script>
</head><body></body></html>"""

KICKER_PAGE = """<html><head><title>Kicker Test Title</title></head><body>
<div data-dmprivateid="km04mrK0DrRAVxy2GcA"></div>
</body></html>"""

INC_PAGE = """<html><head><title>Inc Test Title</title></head><body>
<script>var _bizo_data_partner_id = "1034971";</script>
<div id="kaltura_player_1_wqig47aq"></div>
</body></html>"""

TVA_ARTICLE_PAGE = """<html><head>
<meta property="og:title" content="Des policiers qui ont la mèche un peu courte?"/>
<meta property="og:description" content="TVA article description here"/>
</head><body>
<div data-video-id="5117035533001"></div>
<div data-video-id='5117035533002'></div>
</body></html>"""

HYTALE_MEDIA_PAGE = """<html><head></head><body><script>
window.__INITIAL_COMPONENTS_STATE__ = [{"media": {"clips": [{"src": "ed51a2609d21bad6e14145c37c334999", "caption": "Avatar Personalization"}, {"src": "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "caption": "Second Clip"}]}}];
</script></body></html>"""

HYTALE_NEWS_PAGE = """<html><head>
<meta property="og:title" content="Summer 2021 Development Update"/>
</head><body>
<stream class="ql-video cf-stream" src="ed51a2609d21bad6e14145c37c334999"></stream>
<stream class="ql-video cf-stream" src="aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"></stream>
</body></html>"""

CLIPCHAMP_PAGE = """<html><head><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"video": {"storage_location": "cf_stream", "download_url": "cfs1234abcd", "creator": {"first_name": "Alexander", "last_name": "Schwartz"}, "project": {"project_name": "Untitled video"}, "created_at": "2023-04-06T10:00:00Z", "thumbnail_url": "https://cdn.example.com/cc.jpg"}}}}</script></head><body></body></html>"""

CLIPCHAMP_IFRAME = """<html><body><div customer-domain-prefix="customer-abc123"></div></body></html>"""

ILTALEHTI_PAGE = """<html><head></head><body><script>
window.App = {"state": {"articles": {"a1": {"items": {"canonical_title": "Iltalehti Test Title", "main_media": {"properties": {"provider": "jwplayer", "id": "gYjjaf1L"}}}}, "a2": {"items": {"canonical_title": "Second Item", "body": [{"properties": {"provider": "jwplayer", "id": "18R6zkLi"}}]}}}}};
</script></body></html>"""

ONEFOOTBALL_PAGE = """<html><head>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "Highlights: FC Zürich 3-3 FC Basel", "description": "OneFootball LD desc", "thumbnailUrl": "https://cdn.jwplayer.com/v2/media/Y2VtcWAT/poster.jpg?width=720", "uploadDate": "2021-11-02T10:00:00Z", "duration": "PT6M15S", "url": "https://onefootball.com/en/video/highlights-fc-zuerich-3-3-fc-basel-34012334"}</script>
</head><body><script>var m3u8 = "https://cdn.jwplayer.com/manifests/Y2VtcWAT.m3u8";</script></body></html>"""

BLOGGER_PAGE = """<html><head></head><body><script>
var VIDEO_CONFIG = {"iframe_id": "BLOGGER-video-3c740e3a49197e16-796", "thumbnail": "https://i9.ytimg.com/vi_blogger/abc/hqdefault.jpg?a=1\\u0026b=2", "streams": [{"play_url": "https://cdn.example.com/blogger.mp4?mime=video%2Fmp4&dur=76.068&format_id=18", "format_id": 18}, {"play_url": "https://cdn.example.com/blogger-hd.mp4?mime=video%2Fmp4&dur=76.068&format_id=22", "format_id": 22}]}
</script></body></html>"""

AZMEDIEN_PAGE = """<html><head></head><body><script>
window.__APOLLO_STATE__ = {"KalturaData:1": {"__typename": "KalturaData", "kalturaId": "1_anruz3wy"}, "ROOT_QUERY": {"video": {"__ref": "KalturaData:1"}}};
</script></body></html>"""

UNISTRA_PAGE = """<html><head><title>UTV - M!ss Yella</title>
<meta name="Description" content="Unistra description here"/>
</head><body><script>
var player = {file: "/videos/154-SD.mp4", image: "https://cdn.example.com/unistra.jpg"};
var player2 = {file: "/videos/154-HD.mp4"};
</script></body></html>"""

GOLEM_XML = """<?xml version="1.0"?>
<video><title>iPhone 6 und 6 Plus - Test</title><playtime>300.44</playtime>
<high height="720" width="1280"><url>/videos/14095-high.mp4</url><filename>iphone6-high.mp4</filename><filesize>65309548</filesize></high>
<low height="360" width="640"><url>/videos/14095-low.mp4</url><filename>iphone6-low.mp4</filename><filesize>12345678</filesize></low>
<teaser width="640" height="360"><url>/teaser/14095.jpg</url></teaser>
</video>"""

BOSTONGLOBE_PAGE = """<html><head>
<meta property="og:title" content="A tree finally succumbs to disease, leaving a hole in a neighborhood"/>
</head><body>
<video data-brightcove-video-id="5320421710001" data-account="245991542" data-player="SJWAiyYWg" data-embed="default" class="video-js"></video>
</body></html>"""

CJSW_PAGE = """<html><head></head><body>
<h1 class="episode-header__title">Freshly Squeezed \u2013 Episode June 20, 2017</h1>
<button data-audio-src="https://cdn.example.com/audio/91d9f016-a2e7-46c5-8dcb-7cbcd7437c41.mp3" data-showname="Freshly Squeezed"></button>
<p>CJSW description here</p>
</body></html>"""

LECTURE2GO_PAGE = """<html><head></head><body>
<em class="title">2 - Endliche Automaten und regul\u00e4re Sprachen</em>
<div id="description">Frank Heitmann</div>
<em>Duration:</em> <em>01:27:00</em>
<em>Views:</em> <em>1234</em>
<script>
var playerUri1 = "https://cdn.example.com/l2g.m3u8";
var playerUri2 = "https://cdn.example.com/l2g.f4m";
var playerUri3 = "https://cdn.example.com/l2g.mp4";
</script></body></html>"""

RDS_PAGE = """<html><head>
<meta property="og:title" content="Forum du 5 \u00e0 7 : Kotkaniemi de retour de Finlande"/>
<meta property="og:description" content="RDS description here"/>
<meta property="og:image" content="https://cdn.example.com/rds.jpg"/>
</head><body>
<span itemprop="uploadDate" content="2020-11-23T10:00:00Z"></span>
<span itemprop="duration" content="PT12M53S"></span>
<script>var itemToPush = {"id": 2083309, "title": "Forum du 5 \u00e0 7 : Kotkaniemi de retour de Finlande", "urlImageBig": "https://cdn.example.com/rds-big.jpg"};</script>
</body></html>"""

YFANEFA_PAGE = """<html><head>
<meta property="og:title" content="THE HALLAMSHIRE RIFLES LEAVING SHEFFIELD, 1914"/>
</head><body><script>
iwPlayer.options["player1"] = {"url": "https://cdn.example.com/yfa.m3u8", "preview": "https://media.yfanefa.com/storage/v1/file/yfa.jpg", "duration": 5239};
</script></body></html>"""

CANALC2_PAGE = """<html><head></head><body>
<div class="col_description"><h3>Terrasses du Num\u00e9rique</h3></div>
<span id="video_duree">02:02</span>
<script>var p = {file = 'https://cdn.example.com/canalc2.mp4'};</script>
</body></html>"""

KICKSTARTER_PAGE = """<html><head><title>Intersection: The Story of Josh Grant &mdash; Kickstarter</title>
<meta property="og:description" content="Kickstarter description here"/>
<meta property="og:image" content="https://cdn.example.com/ks.jpg"/>
</head><body><div data-video-url="https://cdn.example.com/ks.mp4"></div></body></html>"""

KICKSTARTER_NOVIDEO_PAGE = """<html><head><title>Pebble iOS Notifications &mdash; Kickstarter</title></head><body><p>No native video here</p></body></html>"""

CROOKS_PAGE = """<html><head></head><body><script>
var manifest = {"title": "Fox & Friends Says Protecting Atheists From Discrimination Is Anti-Christian!", "description": "Crooks description here", "poster": "//crooksandliars.com/files/crooks.jpg", "created": 1428207000, "author": "Heather", "duration": 236, "flavors": [{"url": "https://cdn.example.com/crooks-low.mp4", "type": "mp4_low", "mime": "video/mp4"}, {"url": "https://cdn.example.com/crooks-high.mp4", "type": "mp4_high", "mime": "video/mp4"}, {"url": "https://cdn.example.com/crooks-low.webm", "type": "webm_low", "mime": "video/webm"}]};
</script></body></html>"""

PRESSTV_PAGE = """<html><head>
<meta name="title" content="PressTV-Organic mattresses used to clean waste water"/>
<meta property="og:image" content="https://cdn.example.com/presstv.jpg"/>
<meta property="og:description" content="PressTV description here"/>
</head><body><form><input type="hidden" name="inpPlayback" value="/videos/459911_low.mp4"/></form></body></html>"""

PAGES = {
    'https://player.daystar.tv/0MTO2ITM': DAYSTAR_PAGE,
    'https://www.lightcast.com/embed/config2.php?id=daystar1': DAYSTAR_CONFIG,
    'https://www.newsy.com/stories/nft-trend-leads-to-fraudulent-art-auctions/': NEWSY_PAGE,
    'http://www.slideshare.net/Dataversity/keynote-presentation-managing-scale-and-complexity': SLIDESHARE_PAGE,
    'http://www.spiegel.de/video/vulkan-tungurahua-in-ecuador-ist-wieder-aktiv-video-1259285.html': SPIEGEL_PAGE,
    'http://tv.dfb.de/server/hd_video.php?play=11633': DFB_XML,
    'https://stream.example.com/dfb/access': DFB_TOKEN_M3U8,
    'https://stream.example.com/dfb/access&area=&format=iphone': DFB_TOKEN_F4M,
    'https://www.peer.tv/de/841': PEERTV_PAGE,
    'https://player.peer.tv/js/abc123XYZ/': PEERTV_JS,
    'https://player.peer.tv/jsc/abc123XYZ/sess9876?jsr=aHR0cHM6Ly93d3cucGVlci50di9kZS84NDE=&cs=UTF-8&mq=2&ua=0&webm=p&mp4=p&hls=1': PEERTV_JSC,
    'https://www.crtvg.es/tvg/a-carta/os-caimans-do-tea-5839623': CRTVG_PAGE,
    'https://www.universal-music.de/sido/videos/jedes-wort-ist-gold-wert-457803': UMG_PAGE,
    'https://www.theepochtimes.com/they-can-do-audio-video-physical-surveillance-on-you-24h-365d-a-year-rex-lee-on-intrusive-apps_4661688.html': EPOCH_PAGE,
    'https://www.angel.com/watch/tuttle-twins/episode/2f3d0382-ea82-4cdc-958e-84fbadadc710/season-1/episode-1/when-laws-give-you-lemons': ANGEL_PAGE,
    'https://www.kicker.de/pogba-dembel-co-die-top-11-der-abloesefreien-spieler-905049/video': KICKER_PAGE,
    'http://www.inc.com/tip-sheet/bill-gates-says-these-5-books-will-make-you-smarter.html': INC_PAGE,
    'http://www.tvanouvelles.ca/2016/11/17/des-policiers-qui-ont-la-meche-un-peu-courte': TVA_ARTICLE_PAGE,
    'https://hytale.com/media': HYTALE_MEDIA_PAGE,
    'https://hytale.com/news/2021/07/summer-2021-development-update': HYTALE_NEWS_PAGE,
    'https://clipchamp.com/watch/gRXZ4ZhdDaU': CLIPCHAMP_PAGE,
    'https://iframe.cloudflarestream.com/cfs1234abcd': CLIPCHAMP_IFRAME,
    'https://www.iltalehti.fi/ulkomaat/a/9fbd067f-94e4-46cd-8748-9d958eb4dae2': ILTALEHTI_PAGE,
    'https://onefootball.com/en/video/highlights-fc-zuerich-3-3-fc-basel-34012334': ONEFOOTBALL_PAGE,
    'https://www.blogger.com/video.g?token=<redacted>': BLOGGER_PAGE,
    'https://tv.telezueri.ch/sonntalk/bundesrats-vakanzen-eu-rahmenabkommen-133214569': AZMEDIEN_PAGE,
    'http://utv.unistra.fr/video.php?id_video=154': UNISTRA_PAGE,
    'https://video.golem.de/xml/14095.xml': GOLEM_XML,
    'http://www.bostonglobe.com/metro/2017/02/11/tree-finally-succumbs-disease-leaving-hole-neighborhood/h1b4lviqzMTIn9sVy8F3gP/story.html': BOSTONGLOBE_PAGE,
    'http://cjsw.com/program/freshly-squeezed/episode/20170620': CJSW_PAGE,
    'https://lecture2go.uni-hamburg.de/veranstaltungen/-/v/17473': LECTURE2GO_PAGE,
    'https://www.rds.ca/videos/Hockey/NationalHockeyLeague/teams/9/forum-du-5-a-7-jesperi-kotkaniemi-de-retour-de-finlande-3.1377606': RDS_PAGE,
    'https://www.yfanefa.com/record/2717': YFANEFA_PAGE,
    'http://www.canalc2.tv/video/12163': CANALC2_PAGE,
    'https://www.kickstarter.com/projects/1404461844/intersection-the-story-of-josh-grant/description': KICKSTARTER_PAGE,
    'https://www.kickstarter.com/projects/597507018/pebble-e-paper-watch-for-iphone-and-android/posts/659178': KICKSTARTER_NOVIDEO_PAGE,
    'http://embed.crooksandliars.com/embed/8RUoRhRi': CROOKS_PAGE,
    'http://www.presstv.ir/Detail/2016/04/09/459911/Australian-sewerage-treatment-facility-/': PRESSTV_PAGE,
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
    if url in PAGES:
        return FakeResponse(PAGES[url], url)
    if 'universal-music.de/get' in url:
        return FakeResponse(M3U8_MEDIA, url)
    if '.m3u8' in url:
        return FakeResponse(M3U8_MEDIA, url)
    if 'gs-master.m3u8' in url:
        return FakeResponse(M3U8_MASTER, url)
    if '.mpd' in url:
        return FakeResponse(MPD, url)
    if '.f4m' in url:
        return FakeResponse(F4M, url)
    if fatal:
        raise ExtractorError('no fixture: ' + url)
    return False


InfoExtractor._request_webpage = fake_request


def dump(obj):
    return json.dumps(obj, indent=1, sort_keys=True, default=str, ensure_ascii=False)


def get_ie(cls):
    from yt_dlp.extractor.daystar import DaystarClipIE
    from yt_dlp.extractor.newsy import NewsyIE
    from yt_dlp.extractor.slideshare import SlideshareIE
    from yt_dlp.extractor.spiegel import SpiegelIE
    from yt_dlp.extractor.dfb import DFBIE
    from yt_dlp.extractor.peertv import PeerTVIE
    from yt_dlp.extractor.crtvg import CrtvgIE
    from yt_dlp.extractor.umg import UMGDeIE
    from yt_dlp.extractor.epoch import EpochIE
    from yt_dlp.extractor.angel import AngelIE
    from yt_dlp.extractor.kicker import KickerIE
    from yt_dlp.extractor.inc import IncIE
    from yt_dlp.extractor.tvanouvelles import TVANouvellesIE, TVANouvellesArticleIE
    from yt_dlp.extractor.hytale import HytaleIE
    from yt_dlp.extractor.clipchamp import ClipchampIE
    from yt_dlp.extractor.iltalehti import IltalehtiIE
    from yt_dlp.extractor.onefootball import OneFootballIE
    from yt_dlp.extractor.blogger import BloggerIE
    from yt_dlp.extractor.azmedien import AZMedienIE
    from yt_dlp.extractor.unistra import UnistraIE
    from yt_dlp.extractor.golem import GolemIE
    from yt_dlp.extractor.bostonglobe import BostonGlobeIE
    from yt_dlp.extractor.cjsw import CJSWIE
    from yt_dlp.extractor.lecture2go import Lecture2GoIE
    from yt_dlp.extractor.rds import RDSIE
    from yt_dlp.extractor.yfanefa import YfanefaIE
    from yt_dlp.extractor.canalc2 import Canalc2IE
    from yt_dlp.extractor.kickstarter import KickStarterIE
    from yt_dlp.extractor.crooksandliars import CrooksAndLiarsIE
    from yt_dlp.extractor.presstv import PressTVIE
    return {
        'daystar': (DaystarClipIE, 'https://player.daystar.tv/0MTO2ITM'),
        'newsy': (NewsyIE, 'https://www.newsy.com/stories/nft-trend-leads-to-fraudulent-art-auctions/'),
        'slideshare': (SlideshareIE, 'http://www.slideshare.net/Dataversity/keynote-presentation-managing-scale-and-complexity'),
        'spiegel': (SpiegelIE, 'http://www.spiegel.de/video/vulkan-tungurahua-in-ecuador-ist-wieder-aktiv-video-1259285.html'),
        'dfb': (DFBIE, 'http://tv.dfb.de/video/u-19-em-stimmen-zum-spiel-gegen-russland/11633/'),
        'peertv': (PeerTVIE, 'https://www.peer.tv/de/841'),
        'crtvg': (CrtvgIE, 'https://www.crtvg.es/tvg/a-carta/os-caimans-do-tea-5839623'),
        'umg': (UMGDeIE, 'https://www.universal-music.de/sido/videos/jedes-wort-ist-gold-wert-457803'),
        'epoch': (EpochIE, 'https://www.theepochtimes.com/they-can-do-audio-video-physical-surveillance-on-you-24h-365d-a-year-rex-lee-on-intrusive-apps_4661688.html'),
        'angel': (AngelIE, 'https://www.angel.com/watch/tuttle-twins/episode/2f3d0382-ea82-4cdc-958e-84fbadadc710/season-1/episode-1/when-laws-give-you-lemons'),
        'kicker': (KickerIE, 'https://www.kicker.de/pogba-dembel-co-die-top-11-der-abloesefreien-spieler-905049/video'),
        'inc': (IncIE, 'http://www.inc.com/tip-sheet/bill-gates-says-these-5-books-will-make-you-smarter.html'),
        'tvanouvelles': (TVANouvellesIE, 'http://www.tvanouvelles.ca/videos/5117035533001'),
        'tvanouvellesarticle': (TVANouvellesArticleIE, 'http://www.tvanouvelles.ca/2016/11/17/des-policiers-qui-ont-la-meche-un-peu-courte'),
        'hytale': (HytaleIE, 'https://hytale.com/news/2021/07/summer-2021-development-update'),
        'clipchamp': (ClipchampIE, 'https://clipchamp.com/watch/gRXZ4ZhdDaU'),
        'iltalehti': (IltalehtiIE, 'https://www.iltalehti.fi/ulkomaat/a/9fbd067f-94e4-46cd-8748-9d958eb4dae2'),
        'onefootball': (OneFootballIE, 'https://onefootball.com/en/video/highlights-fc-zuerich-3-3-fc-basel-34012334'),
        'blogger': (BloggerIE, 'https://www.blogger.com/video.g?token=<redacted>'),
        'azmedien': (AZMedienIE, 'https://tv.telezueri.ch/sonntalk/bundesrats-vakanzen-eu-rahmenabkommen-133214569'),
        'unistra': (UnistraIE, 'http://utv.unistra.fr/video.php?id_video=154'),
        'golem': (GolemIE, 'http://video.golem.de/handy/14095/iphone-6-und-6-plus-test.html'),
        'bostonglobe': (BostonGlobeIE, 'http://www.bostonglobe.com/metro/2017/02/11/tree-finally-succumbs-disease-leaving-hole-neighborhood/h1b4lviqzMTIn9sVy8F3gP/story.html'),
        'cjsw': (CJSWIE, 'http://cjsw.com/program/freshly-squeezed/episode/20170620'),
        'lecture2go': (Lecture2GoIE, 'https://lecture2go.uni-hamburg.de/veranstaltungen/-/v/17473'),
        'rds': (RDSIE, 'https://www.rds.ca/videos/Hockey/NationalHockeyLeague/teams/9/forum-du-5-a-7-jesperi-kotkaniemi-de-retour-de-finlande-3.1377606'),
        'yfanefa': (YfanefaIE, 'https://www.yfanefa.com/record/2717'),
        'canalc2': (Canalc2IE, 'http://www.canalc2.tv/video/12163'),
        'kickstarter': (KickStarterIE, 'https://www.kickstarter.com/projects/1404461844/intersection-the-story-of-josh-grant/description'),
        'kickstarternovideo': (KickStarterIE, 'https://www.kickstarter.com/projects/597507018/pebble-e-paper-watch-for-iphone-and-android/posts/659178'),
        'crooksandliars': (CrooksAndLiarsIE, 'https://embed.crooksandliars.com/embed/8RUoRhRi'),
        'presstv': (PressTVIE, 'http://www.presstv.ir/Detail/2016/04/09/459911/Australian-sewerage-treatment-facility-/'),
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
