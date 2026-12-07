"""Oracle for the C++ group5 port: run Python yt-dlp's real extractors
on the same fixtures the C++ tests embed, and dump JSON.

Usage: python3 cpp/scripts/oracle_group5.py [case ...]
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
gs-low.m3u8
#EXT-X-STREAM-INF:BANDWIDTH=2500000,RESOLUTION=1280x720,CODECS="avc1.64001f,mp4a.40.2"
gs-high.m3u8
"""

SMIL = """<smil><head><meta base="https://cdn.example.com/"/></head><body><switch><video src="mag-720.mp4" system-bitrate="2500000" width="1280" height="720"/><video src="mag-360.mp4" system-bitrate="800000" width="640" height="360"/></switch></body></smil>"""

FILMARCHIV_PAGE = """<html><body><title-div>FilmArchiv Test Title</title-div><div class="border-base-content"><div class="prose">FilmArchiv desc</div></div></body></html>"""

AUDIOBOOM_PAGE = """<html><head><meta property="og:audio:title" content="Fallback Title"/><meta property="og:description" content="Fallback desc"/><meta property="og:audio:artist" content="Fallback Artist"/></head><body><div data-react-class="V5DetailPagePlayer" data-react-props="{&quot;clips&quot;: [{&quot;clipURLPriorToLoading&quot;: &quot;https://cdn.example.com/ab.mp3&quot;, &quot;title&quot;: &quot;AudioBoom Test&quot;, &quot;description&quot;: &quot;AB desc&quot;, &quot;formattedDescription&quot;: &quot;&lt;p&gt;AB formatted&lt;/p&gt;&quot;, &quot;duration&quot;: 4000.99, &quot;author&quot;: &quot;AB Author&quot;, &quot;author_url&quot;: &quot;https://audioboom.com/channel/ab&quot;}]}"></div><div class="avatar flex-shrink-0"><a href="https://audioboom.com/channel/avatar">x</a></div></body></html>"""

BIGO_JSON = {"code": 0, "msg": "ok", "data": {"alive": True, "roomId": "221338632", "roomTopic": "Bigo Live Test", "nick_name": "Bigo Host", "hls_src": "https://cdn.example.com/bigo.m3u8", "snapshot": "https://cdn.example.com/bigo.jpg"}}

NOBELPRIZE_PAGE = """<html><head><meta name="caption" content="Nobel Test Title"/><meta name="duration" content="12:34"/><script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "Nobel LD Title", "description": "Nobel LD desc", "thumbnailUrl": "https://cdn.example.com/nobel.jpg", "uploadDate": "2024-01-15T10:00:00", "duration": "PT12M34S"}</script></head><body><span itemprop="description">Nobel span desc</span></body></html>"""

TWEAKERS_JSON = {"items": [{"title": "Tweakers Test", "description": "TW desc", "poster": "https://cdn.example.com/tw.jpg", "duration": 300, "account": "tw-account", "locations": {"progressive": [{"label": "720p", "width": 1280, "height": 720, "sources": [{"src": "https://cdn.example.com/tw-720.mp4", "type": "video/mp4"}, {"src": "https://cdn.example.com/tw-720.webm", "type": "video/webm"}]}]}}]}

USATODAY_PAGE = """<html><body><div class="ui-video-data">{"id": 81729424, "title": "USA Today Test", "brightcove_id": "81729424", "thumbnail": "https://cdn.example.com/usa.jpg", "description": "USA desc", "length": "1:23", "asset_metadata": {"items": {"brightcoveaccount": "29906170001", "brightcoveid": "123456789"}}}</div></body></html>"""

ZEENEWS_PAGE = """<html><head><script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "Zee Test", "description": "Zee desc", "thumbnailUrl": "https://cdn.example.com/zee.jpg", "uploadDate": "2024-01-15T10:00:00", "duration": "PT5M30S", "embedUrl": "https://cdn.example.com/zee.m3u8"}</script></head><body></body></html>"""

AITUBE_PAGE = """<html><head><script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "Aitube LD Title", "description": "Aitube LD desc", "thumbnailUrl": "https://cdn.example.com/ai-ld.jpg", "uploadDate": "2024-01-15T10:00:00"}</script><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"videoInfo": {"title": "Aitube Test", "description": "AI desc", "viewCount": 1234, "likeCount": 56, "channelTitle": "AI Channel", "channelId": "ch123", "coverUrl": "https://cdn.example.com/ai.jpg", "commentCount": 7, "channelSubscriberCount": 890}}}}</script></head><body></body></html>"""

ETTU_SETTINGS = {"title": "Ettu Test", "metaInformation": {"competition": "Ettu Competition"}, "image": "https://cdn.example.com/ettu.jpg", "date": "2024-01-15T10:00:00", "isLivestream": False, "streamAccess": "https://www.ettu.tv/api/v3/stream/1573849"}
ETTU_STREAM = {"data": {"stream": "https://cdn.example.com/ettu.m3u8"}}

GAMESTAR_PAGE = """<html><head><script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "GameStar Test - GameStar", "description": "GS desc", "thumbnailUrl": "https://cdn.example.com/gs.jpg", "uploadDate": "2024-01-15T10:00:00", "duration": "PT3M00S", "interactionCount": "9876"}</script></head><body><span>Kommentare</span> <span class="count"> ( 42 )</span></body></html>"""


_NASCAR_JSON = '{"props": {"pageProps": {"contentData": {"input": {"name": "Nascar Test", "description": "NASCAR desc", "thumbnail": "https://cdn.example.com/nas.jpg", "settings": {"tags": ["racing", "nascar"]}, "start_time": "2024-01-15T10:00:00Z", "src": "https://cdn.example.com/nas.m3u8"}, "overlay": {"data": {"timelines": [{"events": [{"timestamp": "10.5", "name": "Start"}, {"timestamp": "120", "name": "Finish"}, {"timestamp": null, "name": "NoTime"}]}]}}}}}}'
NASCAR_PAGE = '<html><head><script id="__NEXT_DATA__" type="application/json">' + _NASCAR_JSON + '</script></head><body></body></html>'
URORT_JSON = [{"BandId": 123, "$id": "abc", "Title": "Urort Song", "BandName": "Gerilja", "Image": "urort.jpg", "Released": "2022-07-07T00:00:00", "Files": [{"Quality": 192, "FileType": "mp3", "FileRef": "track.mp3"}, {"Quality": 320, "FileType": "flac", "FileRef": "track.flac"}]}]

WIMBLEDON_JSON = {"title": "Wimbledon Test", "description": "WIM desc", "metadata": {"duration": "1:23"}}

MAARIV_JSON = {"data": {"title": "Maariv Test", "upload_date": "2024-01-15 10:00:00", "video": {"url": "https://cdn.example.com/maariv.m3u8", "duration": 120, "stream_urls": [{"stream_url": "https://cdn.example.com/maariv-720.mp4"}]}}}

MAGENTA_PAGE = """<html><body><div data-js-element="o-video-player__config">{"assetId": "9208205928595409235"}</div></body></html>"""
MAGENTA_DETAILS = {"content": {"partnerInformation": [{"reference": "mag-video-1"}]}}
MAGENTA_PLAYER = {"content": {"feature": {"representations": [{"contentPackages": [{"media": {"href": "https://cdn.example.com/mag.smil"}}]}], "metadata": {"title": "Magenta Test", "originalTitle": "Magenta Orig", "longDescription": "MAG desc", "runtimeInSeconds": 3600, "countriesOfProduction": ["DE", "AT"], "yearOfProduction": 2023, "mainGenre": "Rock"}}}}

METACRITIC_PAGE = """<html><body><p><b>Description:</b>Meta desc here</p></body></html>"""
METACRITIC_XML = """<root><playList><clip><id>3698222</id><title>Metacritic Test</title><duration>90</duration><httpURI><videoFile><rate>720</rate><filePath>https://cdn.example.com/meta720.mp4</filePath></videoFile><videoFile><rate>360</rate><filePath>https://cdn.example.com/meta360.mp4</filePath></videoFile></httpURI></clip></playList></root>"""

SCREEN9_PAGE = """<html><body><script>var config = {"src": [{"type": "application/x-mpegURL", "src": "https://cdn.example.com/s9.m3u8"}, {"type": "video/mp4", "src": "https://cdn.example.com/s9.mp4"}], "plugins": {"title": {"title": "Screen9 Test", "description": "S9 desc"}, "googleAnalytics": {"title": "GA Title"}, "share": {"mediaTitle": "Share Title"}}, "poster": "https://cdn.example.com/s9.jpg"};</script></body></html>"""

XBOX_PAGE = """<html><head><meta property="og:title" content="Xbox Test Clip"/></head><body><video><source src="https://cdn.example.com/xbox.mp4" type="video/mp4"/></video><p>Recorded: 15-Jan-2024</p><p>Size: 12 MB</p><p>Duration: 30 Seconds</p><p>Views: 1234</p></body></html>"""

BILD_JSON = {"title": "Bild &amp; Title", "description": "Bild &amp; desc", "poster": "https://cdn.example.com/bild.jpg", "durationSec": 120, "clipList": [{"srces": [{"type": "application/x-mpegURL", "src": "https://cdn.example.com/bild.m3u8"}, {"type": "video/mp4", "src": "https://cdn.example.com/bild.mp4"}, {"type": "video/webm", "src": "https://cdn.example.com/bild.webm"}]}]}

EROCAST_PAGE = """<html><body><script> var song_data_9787 = {"file_url": "https://cdn.example.com/ero.m3u8", "title": "Erocast Test", "description": "Ero desc", "created_at": "2024-01-15T10:00:00Z", "updated_at": "2024-01-16T10:00:00Z", "user": {"name": "Ero User", "id": 42, "permalink_url": "https://erocast.me/user/42"}, "artwork_url": "https://cdn.example.com/ero.jpg", "duration": 300, "plays": 999, "comment_count": 11, "permalink_url": "https://erocast.me/track/9787/f"} </script></body></html>"""

KINOPOISK_PAGE = """<html><body><script type="application/json">{"models": {"filmStatus": {"title": "KP Test", "originalTitle": "KP Orig", "descriptscription": "KP desc", "coverUrl": "https://cdn.example.com/kp.jpg", "duration": 5400, "restrictionAge": 12}, "playlistEntity": {"uri": "https://cdn.example.com/kp.m3u8"}}}</script></body></html>"""

PARLVIEW_JSON = {"videoDetails": {"parlViewTitle": "Parlview Test", "parlViewDescription": "Parl desc", "recordingFrom": "2024-01-15T10:00:00", "thumbUrl": "https://cdn.example.com/parl.jpg", "files": {"file": {"url": "https://cdn.example.com/parl.m3u8", "duration": "01:02:03:00"}}}}

STRIPCHAT_PAGE = """<html><head><meta property="og:description" content="Strip desc"/></head><body><script> window.__PRELOADED_STATE__ = {"viewCam": {"model": {"id": "12345", "isLive": true}}, "config": {"data": {"features": {"hlsFallback": {"fallbackDomains": {"hlsStreamHost": "hls1.example.com"}}}}}};</script></body></html>"""

ELONET_PAGE = """<html><head><meta property="og:title" content="Elonet Test"/><meta property="og:description" content="Elo desc"/><meta property="og:image" content="https://cdn.example.com/elo.jpg"/></head><body><div id='video-data' data-video-sources="[{&quot;src&quot;: &quot;https://cdn.example.com/elo.m3u8&quot;}]"></div></body></html>"""

LIPUTAN6_PAGE = """<html><body><script>window.kmklabs.gtm = {"videos": {"video_1": {"video_id": "7082543"}}};</script></body></html>"""

CGTN_PAGE = """<html><head><meta property="og:title" content="CGTN Test"/><meta property="og:description" content="CGTN desc"/><meta property="og:image" content="https://cdn.example.com/cgtn.jpg"/></head><body><div data-video ="https://cdn.example.com/cgtn.m3u8"></div><span class="date"> 2024-01-15 10:00:00 </span><span class="section"> World </span><div class="news-author-name"> CGTN Author </div></body></html>"""

HITRECORD_JSON = {"title": "HitRecord Test", "source_url": {"mp4_url": "https://cdn.example.com/hr.mp4"}, "body": "<p>HR desc</p>", "duration": 123456, "created_at_i": 1700000000, "user": {"username": "hruser", "id": 777}, "total_views_count": 1000, "hearts_count": 50, "comments_count": 5, "tags": [{"text": "tag1"}, {"text": "tag2"}, {}]}

ZHIHU_JSON = {"title": "Zhihu Test", "video": {"playlist": {"hd": {"url": "https://cdn.example.com/zhihu-hd.mp4", "sample_rate": 44100, "size": 12345, "fps": 30, "height": 720, "bitrate": 2000.5, "width": 1280}}, "thumbnail": "https://cdn.example.com/zhihu.jpg", "duration": 60.5}, "image_url": "https://cdn.example.com/zhihu-img.jpg", "author": {"name": "ZH Author", "id": "zh123", "url_token": "zhtoken"}, "published_at": 1700000000, "play_count": 5000, "liked_count": 300, "comment_count": 20}

ROCKSTAR_JSON = {"video": {"title": "Rockstar Test", "description": "RS desc", "screencap": "//cdn.example.com/rs.jpg", "created": "2024-01-15T10:00:00Z", "files_processed": {"video/mp4": [{"src": "//cdn.example.com/rs-720.mp4", "resolution": "720p"}, {"src": "//cdn.example.com/rs-1080.mp4", "resolution": "1080p"}]}}}

PAGES = {
    'https://www.filmarchiv.at/de/filmarchiv-on/video/f_0305p7xKrXUPBwoNE9x6mh': FILMARCHIV_PAGE,
    'https://audioboom.com/posts/7398103': AUDIOBOOM_PAGE,
    'https://ta.bigo.tv/official_website/studio/getInternalStudioInfo': json.dumps(BIGO_JSON),
    'https://mediaplayer.nobelprize.org/mediaplayer/?id=2636': NOBELPRIZE_PAGE,
    'https://tweakers.net/video/s1playlist/9926/1920/1080/playlist.json': json.dumps(TWEAKERS_JSON),
    'http://www.usatoday.com/media/cinematic/video/81729424/us-france-warn-syrian-regime-ahead-of-new-peace-talks/?ajax=true': USATODAY_PAGE,
    'https://zeenews.india.com/hindi/india/delhi-ncr-haryana/delhi-ncr/video/greater-noida-video-viral-on-social-media-attackers-beat-businessman-and-his-son-oppose-market-closed-atdnh/1402138': ZEENEWS_PAGE,
    'https://aitube.kz/video?id=9291d29b-c038-49a1-ad42-3da2051d353c&playlistId=d55b1f5f-ef2a-4f23-b646-2a86275b86b7&season=1': AITUBE_PAGE,
    'https://www.ettu.tv/api/v3/contents/1573849/player-settings?language=en&showTitle=true&device=desktop': json.dumps(ETTU_SETTINGS),
    'https://www.ettu.tv/api/v3/stream/1573849': json.dumps(ETTU_STREAM),
    'http://www.gamestar.de/videos/trailer,3/hobbit-3-die-schlacht-der-fuenf-heere,76110.html': GAMESTAR_PAGE,
    'https://classics.nascar.com/video/Ka5qGuxzZ~SIvJii7uAC~wszPshklHN': NASCAR_PAGE,
    'http://urort.p3.no/breeze/urort/TrackDTOViews?$filter=InternalBandUrl%20eq%20%27Gerilja%27&$orderby=Released%20desc&$expand=Tags%2CFiles': json.dumps(URORT_JSON),
    'https://www.wimbledon.com/relatedcontent/rest/v2/wim_v1/en/content/wim_v1_6330247525112_en': json.dumps(WIMBLEDON_JSON),
    'https://dal.walla.co.il/media/3611585?origin=player.maariv.co.il': json.dumps(MAARIV_JSON),
    'https://www.magentamusik.de/marty-friedman-woa-2023-9208205928595409235': MAGENTA_PAGE,
    'https://wcps.t-online.de/cvss/magentamusic/vodclient/v2/assetdetails/58938/9208205928595409235': json.dumps(MAGENTA_DETAILS),
    'https://wcps.t-online.de/cvss/magentamusic/vodclient/v2/player/58935/mag-video-1/Main%20Movie': json.dumps(MAGENTA_PLAYER),
    'http://www.metacritic.com/game/playstation-4/infamous-second-son/trailers/3698222': METACRITIC_PAGE,
    'http://www.metacritic.com/video_data?video=3698222': METACRITIC_XML,
    'https://api.screen9.com/embed/8kTNEjvoXGM33dmWwF0uDA': SCREEN9_PAGE,
    'https://gameclips.io/Iabdulelah/074a69a9-5faf-46aa-b93b-9909c1720325': XBOX_PAGE,
    'http://www.bild.de/video/clip/apple-ipad-air/das-koennen-die-neuen-ipads-38184146,view=json.bild.html': json.dumps(BILD_JSON),
    'https://erocast.me/track/9787/f': EROCAST_PAGE,
    'https://ott-widget.kinopoisk.ru/v1/kp/?kpId=81041': KINOPOISK_PAGE,
    'https://vodapi.aph.gov.au/api/search/parlview/3406614': json.dumps(PARLVIEW_JSON),
    'https://stripchat.com/Joselin_Flower': STRIPCHAT_PAGE,
    'https://media1.vocaroo.com/mp3/1de8yA3LNe77': '',
    'https://elonet.finna.fi/Record/kavi.elonet_elokuva_107867': ELONET_PAGE,
    'https://www.liputan6.com/news/read/5007510/video-duh-perawat-rs-di-medan-diduga-salah-berikan-obat-ke-pasien': LIPUTAN6_PAGE,
    'https://news.cgtn.com/news/2021-03-09/Up-and-Out-of-Poverty-Ep-1-A-solemn-promise-YuOUaOzGQU/index.html': CGTN_PAGE,
    'https://hitrecord.org/api/web/records/2954362': json.dumps(HITRECORD_JSON),
    'https://www.zhihu.com/api/v4/zvideos/1342930761977176064': json.dumps(ZHIHU_JSON),
    'https://www.rockstargames.com/videoplayer/videos/get-video.json?id=11544&locale=en_us': json.dumps(ROCKSTAR_JSON),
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
    if url.endswith('gs-master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.endswith('.m3u8'):
        return FakeResponse(M3U8_MEDIA, url)
    if 'aitube.kz' in url and url.endswith('/video'):
        return FakeResponse(M3U8_MEDIA, url)
    if url.endswith('.smil'):
        return FakeResponse(SMIL, url)
    if fatal:
        raise ExtractorError('no fixture: ' + url)
    return False


InfoExtractor._request_webpage = fake_request


def dump(obj):
    return json.dumps(obj, indent=1, sort_keys=True, default=str, ensure_ascii=False)


def get_ie(cls):
    from yt_dlp.extractor.filmarchiv import FilmArchivIE
    from yt_dlp.extractor.audioboom import AudioBoomIE
    from yt_dlp.extractor.bigo import BigoIE
    from yt_dlp.extractor.nobelprize import NobelPrizeIE
    from yt_dlp.extractor.tweakers import TweakersIE
    from yt_dlp.extractor.usatoday import USATodayIE
    from yt_dlp.extractor.zeenews import ZeeNewsIE
    from yt_dlp.extractor.aitube import AitubeKZVideoIE
    from yt_dlp.extractor.ettutv import EttuTvIE
    from yt_dlp.extractor.gamestar import GameStarIE
    from yt_dlp.extractor.nascar import NascarClassicsIE
    from yt_dlp.extractor.urort import UrortIE
    from yt_dlp.extractor.wimbledon import WimbledonIE
    from yt_dlp.extractor.maariv import MaarivIE
    from yt_dlp.extractor.magentamusik import MagentaMusikIE
    from yt_dlp.extractor.metacritic import MetacriticIE
    from yt_dlp.extractor.screen9 import Screen9IE
    from yt_dlp.extractor.xboxclips import XboxClipsIE
    from yt_dlp.extractor.bild import BildIE
    from yt_dlp.extractor.erocast import ErocastIE
    from yt_dlp.extractor.kinopoisk import KinoPoiskIE
    from yt_dlp.extractor.parlview import ParlviewIE
    from yt_dlp.extractor.stripchat import StripchatIE
    from yt_dlp.extractor.vocaroo import VocarooIE
    from yt_dlp.extractor.elonet import ElonetIE
    from yt_dlp.extractor.liputan6 import Liputan6IE
    from yt_dlp.extractor.cgtn import CGTNIE
    from yt_dlp.extractor.hitrecord import HitRecordIE
    from yt_dlp.extractor.zhihu import ZhihuIE
    from yt_dlp.extractor.rockstargames import RockstarGamesIE
    return {
        'filmarchiv': (FilmArchivIE, 'https://www.filmarchiv.at/de/filmarchiv-on/video/f_0305p7xKrXUPBwoNE9x6mh'),
        'audioboom': (AudioBoomIE, 'https://audioboom.com/posts/7398103-asim-chaudhry'),
        'bigo': (BigoIE, 'https://www.bigo.tv/ja/221338632'),
        'nobelprize': (NobelPrizeIE, 'https://www.nobelprize.org/mediaplayer/?id=2636'),
        'tweakers': (TweakersIE, 'https://tweakers.net/video/9926/new-nintendo-3ds-xl-op-alle-fronten-beter.html'),
        'usatoday': (USATodayIE, 'http://www.usatoday.com/media/cinematic/video/81729424/us-france-warn-syrian-regime-ahead-of-new-peace-talks/'),
        'zeenews': (ZeeNewsIE, 'https://zeenews.india.com/hindi/india/delhi-ncr-haryana/delhi-ncr/video/greater-noida-video-viral-on-social-media-attackers-beat-businessman-and-his-son-oppose-market-closed-atdnh/1402138'),
        'aitube': (AitubeKZVideoIE, 'https://aitube.kz/video?id=9291d29b-c038-49a1-ad42-3da2051d353c&playlistId=d55b1f5f-ef2a-4f23-b646-2a86275b86b7&season=1'),
        'ettu': (EttuTvIE, 'https://www.ettu.tv/en-int/playerpage/1573849'),
        'gamestar': (GameStarIE, 'http://www.gamestar.de/videos/trailer,3/hobbit-3-die-schlacht-der-fuenf-heere,76110.html'),
        'nascar': (NascarClassicsIE, 'https://classics.nascar.com/video/Ka5qGuxzZ~SIvJii7uAC~wszPshklHN'),
        'urort': (UrortIE, 'https://urort.p3.no/#!/Band/Gerilja'),
        'wimbledon': (WimbledonIE, 'https://www.wimbledon.com/en_GB/video/media/6330247525112.html'),
        'maariv': (MaarivIE, 'https://player.maariv.co.il/public/player.html?player=maariv-desktop&media=3611585'),
        'magentamusik': (MagentaMusikIE, 'https://www.magentamusik.de/marty-friedman-woa-2023-9208205928595409235'),
        'metacritic': (MetacriticIE, 'http://www.metacritic.com/game/playstation-4/infamous-second-son/trailers/3698222'),
        'screen9': (Screen9IE, 'https://api.screen9.com/embed/8kTNEjvoXGM33dmWwF0uDA'),
        'xboxclips': (XboxClipsIE, 'http://xboxclips.com/video.php?uid=2533274823424419&gamertag=Iabdulelah&vid=074a69a9-5faf-46aa-b93b-9909c1720325'),
        'bild': (BildIE, 'http://www.bild.de/video/clip/apple-ipad-air/das-koennen-die-neuen-ipads-38184146.bild.html'),
        'erocast': (ErocastIE, 'https://erocast.me/track/9787/f'),
        'kinopoisk': (KinoPoiskIE, 'https://www.kinopoisk.ru/film/81041/watch/'),
        'parlview': (ParlviewIE, 'https://www.aph.gov.au/News_and_Events/Watch_Read_Listen/ParlView/video/3406614'),
        'stripchat': (StripchatIE, 'https://stripchat.com/Joselin_Flower'),
        'vocaroo': (VocarooIE, 'https://vocaroo.com/1de8yA3LNe77'),
        'elonet': (ElonetIE, 'https://elonet.finna.fi/Record/kavi.elonet_elokuva_107867'),
        'liputan6': (Liputan6IE, 'https://www.liputan6.com/news/read/5007510/video-duh-perawat-rs-di-medan-diduga-salah-berikan-obat-ke-pasien'),
        'cgtn': (CGTNIE, 'https://news.cgtn.com/news/2021-03-09/Up-and-Out-of-Poverty-Ep-1-A-solemn-promise-YuOUaOzGQU/index.html'),
        'hitrecord': (HitRecordIE, 'https://hitrecord.org/records/2954362'),
        'zhihu': (ZhihuIE, 'https://www.zhihu.com/zvideo/1342930761977176064'),
        'rockstargames': (RockstarGamesIE, 'https://www.rockstargames.com/videos/video/11544/'),
    }[cls]


def main():
    cases = sys.argv[1:] or None
    mapping = {}
    # build full case list by probing get_ie keys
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
