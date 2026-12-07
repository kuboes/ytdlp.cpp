"""Oracle for the C++ group4 port: run Python yt-dlp's real extractors
on the same fixtures the C++ tests embed, and dump JSON.

Usage: python3 cpp/scripts/oracle_group4.py [case ...]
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

SHIEY_PAGE = """<html><body><div data-controller="VideoEmbed" data-config-embed-video="{&quot;oembedHtml&quot;: &quot;&lt;iframe src=\\&quot;https://player.vimeo.com/video/1103409448\\&quot;&gt;&lt;/iframe&gt;&quot;}"></div></body></html>"""

FOOTYROOM_PAGE = """<html><head><meta property="og:title" content="VIDEO Hull City 0 - 2 Chelsea"/></head><body><script>DataStore.media = [{"payload": "<iframe src=\\"https://streamable.com/dnd1\\"></iframe>"}, {"payload": "<iframe src=\\"https://streamable.com/moo\\"></iframe>"}];</script></body></html>"""

ALIEXPRESS_PAGE = """<html><body><script>runParams = {"title": "CASIMA7.22", "replyStreamUrl": "https://cdn.example.com/ali.m3u8", "coverUrl": "https://cdn.example.com/ali.jpg", "followBar": {"name": "CASIMA Official Store"}, "startTimeLong": 1500717600000}; var x = 1;</script></body></html>"""

HYPEM_PAGE = """<html><body><script type="application/json" id="displayList-data">{"tracks": [{"id": "1v6ga", "song": "Tame", "artist": "BODYWORK", "time": 200, "ts": 1371810457, "key": "abc123"}]}</script></body></html>"""
HYPEM_JSON = {"url": "https://cdn.example.com/hypem.mp3"}

HISTORIC_PAGE = """<html><head><meta property="og:title" content="Historic Films: GP-7"/><meta property="og:description" content="Historic desc"/><meta name="thumbnailUrl" content="https://cdn.example.com/hist.jpg"/><meta name="duration" content="34:56"/></head><body><div class="tapeId">4728</div></body></html>"""

REVERB_JSON = {"name": "MONA LISA", "url": "https://cdn.example.com/reverb.mp3",
               "artist": {"name": "ALKILADOS", "id": 216429},
               "thumbnail": "https://cdn.example.com/reverb-thumb.jpg",
               "image": "https://cdn.example.com/reverb-img.jpg"}

MEGAPHONE_PAGE = """<html><head><meta property="og:audio:title" content="Test Episode"/><meta property="og:audio:artist" content="Test Author"/><meta property="og:image" content="https://cdn.example.com/meg.jpg"/></head><body><script>var episode = {"mediaUrl": "//cdn.example.com/meg.mp3", "duration": 1234};</script></body></html>"""

FCZENIT_PAGE = """<html><body><script>config = {foo: 1, video_id: 'msi123'};</script></body></html>"""
FCZENIT_JSON = {"data": {"name": "Zenit Test", "preview": "https://cdn.example.com/zen.jpg",
                         "duration": 95.5, "date": 1700000000,
                         "qualities": [{"label": "720", "url": "https://cdn.example.com/zen720.mp4"},
                                       {"label": "360", "url": "https://cdn.example.com/zen360.mp4"},
                                       {"label": "no-url"}],
                         "tags": [{"label": "football"}, {"label": "zenit"}, {}]}}

TELETASK_PAGE = """<html><body><a itemprop="name">TeleTask Lecture</a><table><tr><td>Date:</td><td>15.01.2024</td></tr></table><video class="mp4"><source src="https://cdn.example.com/tt.mp4"></video><video class="webm"><source src="https://cdn.example.com/tt.webm"></video></body></html>"""

MOVINGIMAGE_PAGE = """<html><body><script>file: "https://cdn.example.com/mi.m3u8", image: 'https://cdn.example.com/mi.jpg'</script><span class="field_title">Title:</span> <span class="field_content">(Test Film)</span><span class="field_title">Description:</span> <span class="field_content">Moving desc</span><span class="field_title">Running time:</span> <span class="field_content">12:34</span></body></html>"""

GODTUBE_XML1 = """<config><file>https://cdn.example.com/god.mp4</file><author>Preacher</author><date>2024-01-15T10:00:00</date><duration>5:30</duration><image>https://cdn.example.com/god.jpg</image></config>"""
GODTUBE_XML2 = """<media><title>GodTube Sermon</title></media>"""

HUAJIAO_PAGE = """<html><head><meta name="description" content="Huajiao desc"/></head><body><script>var feed = {"feed": {"formated_title": "Huajiao Live", "duration": "01:02:03", "image": "https://cdn.example.com/hj.jpg", "m3u8": "https://cdn.example.com/hj.m3u8"}, "author": {"nickname": "Host", "uid": "789"}, "creatime": "2024-01-15 10:00:00"};</script></body></html>"""

CLUBIC_PAGE = """<html><body><script>
M6.Player.config = {"videoInfo": {"title": "Clubic Test", "description": "<p>Clubic desc</p>"}, "sources": [{"streamQuality": "sd", "src": "https://cdn.example.com/clubic-sd.mp4"}, {"streamQuality": "hq", "src": "https://cdn.example.com/clubic-hq.mp4"}], "poster": "https://cdn.example.com/clubic.jpg"};
</script></body></html>"""

QINGTING_PAGE = """<html><body><script>window.__initStores = {"ProgramStore": {"programInfo": {"title": "QT Program", "audioUrl": "https://cdn.example.com/qt.m4a"}, "channelInfo": {"title": "QT Channel"}, "podcasterInfo": {"podcaster": {"nickname": "QT Host"}}}};</script></body></html>"""

KRASVIEW_PAGE = """<html><head><meta property="og:title" content="KrasView Test"/><meta property="og:description" content="KV desc"/><meta property="og:video:width" content="640"/><meta property="og:video:height" content="360"/></head><body><script>video_Init({"url": "https://cdn.example.com/kv.mp4", "image": "https://cdn.example.com/kv.jpg", "duration": "300"})</script></body></html>"""

TONLINE_JSON = {"subtitle": "T-Online Test", "description": "TO desc", "duration": 120,
                "assets": [{"type": "mp4", "profile": "high", "source": "https://cdn.example.com/to-high.mp4"},
                           {"type": "mp4", "profile": "low", "source2": "https://cdn.example.com/to-low.mp4"},
                           {"type": "mp4"}],
                "images": [{"source": "https://cdn.example.com/to.jpg"}, {}]}

C56_SOHU_PAGE = """<html><body><script>var sohuVideoInfo = {"url": "https://cdn.example.com/sohu.mp4"};</script></body></html>"""
C56_PAGE = """<html><body><p>no sohu info here</p></body></html>"""
C56_JSON = {"info": {"vid": "v999", "Subject": "56 Test", "duration": "120000",
                     "rfiles": [{"type": "mp4", "filesize": "12345", "url": "https://cdn.example.com/56.mp4"}],
                     "bimg": "https://cdn.example.com/56.jpg"}}

TASS_PAGE = """<html><head><meta property="og:title" content="Tass Test"/><meta property="og:description" content="Tass desc"/><meta property="og:image" content="https://cdn.example.com/tass.jpg"/></head><body><script>sources: [{"file": "https://cdn.example.com/tass-hd.mp4", "label": "hd"}, {"file": "https://cdn.example.com/tass-sd.mp4", "label": "sd"}, {"file": "https://example.com/other.avi", "label": "sd"}]</script></body></html>"""

INTERCEPT_PAGE = """<html><body><script>initialStoreTree = {"resources": {"posts": {"1": {"slug": "test-video", "fov_videoid": "jw12345678", "ID": 999, "title": "Intercept Test", "excerpt": "IC desc", "date": "2024-01-15T10:00:00", "comments_number": 42}}}};</script></body></html>"""

BUSINESSINSIDER_PAGE = """<html><body><div data-media-id="AbCdEfGh"></div></body></html>"""

BAIDU_INFO = {"title": "Baidu Comic", "intro": "Baidu &amp; desc"}
BAIDU_EPS = {"videos": [{"url": "https://cdn.example.com/bd1.mp4", "title": "Ep 1"},
                        {"url": "https://cdn.example.com/bd2.mp4", "title": "Ep 2"}]}

TRT_PAGE = """<html><head><title>TRT Test Title</title></head><body><script>window.__NUXT__=(function(a){return {data:[{data:{"video":"https://cdn.example.com/trt.m3u8","id":123,"season":2,"publishedDate":"2024-01-15T10:00:00","show":[{"title":"TRT Show"}]}}]}}(0))</script></body></html>"""

CHARLIEROSE_PAGE = """<html><head><meta property="og:title" content="Charlie Rose Test - Charlie Rose"/><meta property="og:description" content="CR desc"/><meta property="og:image" content="https://cdn.example.com/cr.jpg"/></head><body><video><source src="https://cdn.example.com/cr.mp4" type="video/mp4"/></video></body></html>"""

FATHOM_PAGE = """<html><body><div id="app" data-page='{"props": {"call": {"id": 456, "video_url": "https://cdn.example.com/fathom.m3u8", "started_at": "2024-01-15T10:00:00Z"}, "head": {"title": "Fathom Test"}, "duration": 3600}}'></div></body></html>"""

DRBONANZA_PAGE = """<html><body><video><source src="https://cdn.example.com/dr.mp4" type="video/mp4"/></video><script>currentAsset = {"AssetId": "45678", "AssetTitle": "DR Bonanza Test", "AssetImageUrl": "https://cdn.example.com/dr.jpg"}</script><div class="a"><p>Programinfo:<p></div><div class="b"><p>DR desc</p></div><div class="a"><p>Tid:<p></div><div class="b"><p>45:00</p></div></body></html>"""

OFTV_PAGE = """<html><body><script>var remaining_videos = [{"discovery_url": "https://of.tv/video/abc123"}, {"discovery_url": "https://of.tv/video/def456"}];</script></body></html>"""

PORNOXO_PAGE = """<html><head><title>Striptease From Sexy Secretary! - PornoXO</title><meta name="description" content="Watch this video featuring cat1, cat2"/></head><body><p>Views: 1,234</p><script>jwplayer("player").setup({file: "https://cdn.example.com/px.flv", image: "https://cdn.example.com/px.jpg", title: "PX Test"});</script></body></html>"""

PAGES = {
    'https://www.shiey.com/videos/v/train-journey-to-edge-of-serbia-ep-2': SHIEY_PAGE,
    'http://footyroom.com/matches/79922154/hull-city-vs-chelsea/review': FOOTYROOM_PAGE,
    'https://live.aliexpress.com/live/2800002704436634': ALIEXPRESS_PAGE,
    'http://hypem.com/track/1v6ga/BODYWORK+-+TAME': HYPEM_PAGE,
    'http://hypem.com/serve/source/1v6ga/abc123': json.dumps(HYPEM_JSON),
    'http://www.historicfilms.com/tapes/4728': HISTORIC_PAGE,
    'https://api.reverbnation.com/song/16965047': json.dumps(REVERB_JSON),
    'https://player.megaphone.fm/ABC123': MEGAPHONE_PAGE,
    'https://www.fc-zenit.ru/video/12345': FCZENIT_PAGE,
    'http://player.fc-zenit.ru/msi/video?video=msi123': json.dumps(FCZENIT_JSON),
    'https://www.tele-task.de/archive/video/html5/1234': TELETASK_PAGE,
    'https://movingimage.nls.uk/film/12345': MOVINGIMAGE_PAGE,
    'http://www.godtube.com/resource/mediaplayer/abc123.xml': GODTUBE_XML1,
    'http://www.godtube.com/media/xml/?v=abc123': GODTUBE_XML2,
    'https://www.huajiao.com/l/123456': HUAJIAO_PAGE,
    'https://www.clubic.com/video/test/video-test-12345.html': CLUBIC_PAGE,
    'http://player.m6web.fr/v1/player/clubic/12345.html': CLUBIC_PAGE,    'https://m.qtfm.cn/vchannels/123/programs/456/': QINGTING_PAGE,
    'https://krasview.ru/video/789': KRASVIEW_PAGE,
    'http://www.t-online.de/tv/id_12345/tid_json_video': json.dumps(TONLINE_JSON),
    'https://www.56.com/v_sohu.html': C56_SOHU_PAGE,
    'https://www.56.com/v_12345.html': C56_PAGE,
    'http://vxml.56.com/json/12345/': json.dumps(C56_JSON),
    'https://tass.ru/test/12345': TASS_PAGE,
    'https://theintercept.com/fieldofvision/test-video': INTERCEPT_PAGE,
    'https://www.businessinsider.com/test-article': BUSINESSINSIDER_PAGE,
    'http://app.video.baidu.com/xqinfo/?worktype=adnativecomic&id=1069': json.dumps(BAIDU_INFO),
    'http://app.video.baidu.com/xqsingle/?worktype=adnativecomic&id=1069': json.dumps(BAIDU_EPS),
    'https://www.trtcocuk.net.tr/video/test-video-1': TRT_PAGE,
    'https://charlierose.com/video/player/12345': CHARLIEROSE_PAGE,
    'https://fathom.video/share/abc123': FATHOM_PAGE,
    'https://www.dr.dk/bonanza/serie/123/episode/45678/test-title': DRBONANZA_PAGE,
    'https://of.tv/creators/this-is-fire/': OFTV_PAGE,
    'http://www.pornoxo.com/videos/7564/striptease-from-sexy-secretary.html': PORNOXO_PAGE,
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
    url = url_or_request.get_full_url() if hasattr(url_or_request, 'get_full_url') else url_or_request
    if query:
        from urllib.parse import urlencode
        url = url + ('&' if '?' in url else '?') + urlencode(query, doseq=True)
    if url in PAGES:
        return FakeResponse(PAGES[url], url)
    if url.endswith('gs-master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.endswith('.m3u8'):
        return FakeResponse(M3U8_MEDIA, url)
    if fatal:
        raise ExtractorError('no fixture: ' + url)
    return False


InfoExtractor._request_webpage = fake_request


def dump(obj):
    return json.dumps(obj, indent=1, sort_keys=True, default=str, ensure_ascii=False)


def get_ie(cls):
    from yt_dlp.extractor.shiey import ShieyIE
    from yt_dlp.extractor.footyroom import FootyRoomIE
    from yt_dlp.extractor.aliexpress import AliExpressLiveIE
    from yt_dlp.extractor.hypem import HypemIE
    from yt_dlp.extractor.historicfilms import HistoricFilmsIE
    from yt_dlp.extractor.videoken import VideoKenPlayerIE
    from yt_dlp.extractor.reverbnation import ReverbNationIE
    from yt_dlp.extractor.megaphone import MegaphoneIE
    from yt_dlp.extractor.fczenit import FczenitIE
    from yt_dlp.extractor.teletask import TeleTaskIE
    from yt_dlp.extractor.movingimage import MovingImageIE
    from yt_dlp.extractor.godtube import GodTubeIE
    from yt_dlp.extractor.huajiao import HuajiaoIE
    from yt_dlp.extractor.clubic import ClubicIE
    from yt_dlp.extractor.qingting import QingTingIE
    from yt_dlp.extractor.krasview import KrasViewIE
    from yt_dlp.extractor.tonline import TOnlineIE
    from yt_dlp.extractor.c56 import C56IE
    from yt_dlp.extractor.tass import TassIE
    from yt_dlp.extractor.theintercept import TheInterceptIE
    from yt_dlp.extractor.businessinsider import BusinessInsiderIE
    from yt_dlp.extractor.pgatour import PGATourIE
    from yt_dlp.extractor.baidu import BaiduVideoIE
    from yt_dlp.extractor.trtcocuk import TrtCocukVideoIE
    from yt_dlp.extractor.charlierose import CharlieRoseIE
    from yt_dlp.extractor.fathom import FathomIE
    from yt_dlp.extractor.drbonanza import DRBonanzaIE
    from yt_dlp.extractor.oftv import OfTVPlaylistIE
    from yt_dlp.extractor.pornoxo import PornoXOIE
    from yt_dlp.extractor.commonmistakes import CommonMistakesIE, UnicodeBOMIE, BlobIE
    return {
        'ShieyIE': ShieyIE, 'FootyRoomIE': FootyRoomIE,
        'AliExpressLiveIE': AliExpressLiveIE, 'HypemIE': HypemIE,
        'HistoricFilmsIE': HistoricFilmsIE, 'VideoKenPlayerIE': VideoKenPlayerIE,
        'ReverbNationIE': ReverbNationIE, 'MegaphoneIE': MegaphoneIE,
        'FczenitIE': FczenitIE, 'TeleTaskIE': TeleTaskIE,
        'MovingImageIE': MovingImageIE, 'GodTubeIE': GodTubeIE,
        'HuajiaoIE': HuajiaoIE, 'ClubicIE': ClubicIE,
        'QingTingIE': QingTingIE, 'KrasViewIE': KrasViewIE,
        'TOnlineIE': TOnlineIE, 'C56IE': C56IE,
        'TassIE': TassIE, 'TheInterceptIE': TheInterceptIE,
        'BusinessInsiderIE': BusinessInsiderIE, 'PGATourIE': PGATourIE,
        'BaiduVideoIE': BaiduVideoIE, 'TrtCocukVideoIE': TrtCocukVideoIE,
        'CharlieRoseIE': CharlieRoseIE, 'FathomIE': FathomIE,
        'DRBonanzaIE': DRBonanzaIE, 'OfTVPlaylistIE': OfTVPlaylistIE,
        'PornoXOIE': PornoXOIE, 'CommonMistakesIE': CommonMistakesIE,
        'UnicodeBOMIE': UnicodeBOMIE, 'BlobIE': BlobIE,
    }[cls](FakeYDL())


CASES = {
    'shiey': ('ShieyIE', 'https://www.shiey.com/videos/v/train-journey-to-edge-of-serbia-ep-2'),
    'footyroom': ('FootyRoomIE', 'http://footyroom.com/matches/79922154/hull-city-vs-chelsea/review'),
    'aliexpress': ('AliExpressLiveIE', 'https://live.aliexpress.com/live/2800002704436634'),
    'hypem': ('HypemIE', 'http://hypem.com/track/1v6ga/BODYWORK+-+TAME'),
    'historicfilms': ('HistoricFilmsIE', 'http://www.historicfilms.com/tapes/4728'),
    'videoken': ('VideoKenPlayerIE', 'https://player.videoken.com/embed/slideslive-38968434'),
    'reverbnation': ('ReverbNationIE', 'http://www.reverbnation.com/alkilados/song/16965047-mona-lisa'),
    'megaphone': ('MegaphoneIE', 'https://player.megaphone.fm/ABC123'),
    'fczenit': ('FczenitIE', 'https://www.fc-zenit.ru/video/12345'),
    'teletask': ('TeleTaskIE', 'https://www.tele-task.de/archive/video/html5/1234'),
    'movingimage': ('MovingImageIE', 'https://movingimage.nls.uk/film/12345'),
    'godtube': ('GodTubeIE', 'https://www.godtube.com/watch/?v=abc123'),
    'huajiao': ('HuajiaoIE', 'https://www.huajiao.com/l/123456'),
    'clubic': ('ClubicIE', 'https://www.clubic.com/video/test/video-test-12345.html'),
    'qingting': ('QingTingIE', 'https://m.qtfm.cn/vchannels/123/programs/456/'),
    'krasview': ('KrasViewIE', 'https://krasview.ru/video/789'),
    'tonline': ('TOnlineIE', 'https://www.t-online.de/tv/id_12345'),
    'c56sohu': ('C56IE', 'https://www.56.com/v_sohu.html'),
    'c56': ('C56IE', 'https://www.56.com/v_12345.html'),
    'tass': ('TassIE', 'https://tass.ru/test/12345'),
    'theintercept': ('TheInterceptIE', 'https://theintercept.com/fieldofvision/test-video'),
    'businessinsider': ('BusinessInsiderIE', 'https://www.businessinsider.com/test-article'),
    'pgatour': ('PGATourIE', 'https://www.pgatour.com/video/test/1234567'),
    'pgatourtourcast': ('PGATourIE', 'https://www.pgatour.com/video/test/T7654321'),
    'baidu': ('BaiduVideoIE', 'http://v.baidu.com/comic/1069.htm'),
    'trtcocuk': ('TrtCocukVideoIE', 'https://www.trtcocuk.net.tr/video/test-video-1'),
    'charlierose': ('CharlieRoseIE', 'https://www.charlierose.com/video/player/12345'),
    'fathom': ('FathomIE', 'https://fathom.video/share/abc123'),
    'drbonanza': ('DRBonanzaIE', 'https://www.dr.dk/bonanza/serie/123/episode/45678/test-title'),
    'oftvplaylist': ('OfTVPlaylistIE', 'https://of.tv/creators/this-is-fire/'),
    'pornoxo': ('PornoXOIE', 'http://www.pornoxo.com/videos/7564/striptease-from-sexy-secretary.html'),
    'commonmistakes': ('CommonMistakesIE', 'url'),
    'unicodebom': ('UnicodeBOMIE', '\ufeffhttps://www.youtube.com/watch?v=YE7VzlLtp-4'),
    'blob': ('BlobIE', 'blob:https://www.youtube.com/4eb3d090-a761-46e6-8083-c32016a36e3b'),
}


def main():
    cases = sys.argv[1:] or ['all']
    for name, (cls, url) in CASES.items():
        if cases != ['all'] and name not in cases:
            continue
        print(f'===== {name} =====')
        try:
            ie = get_ie(cls)
            res = ie._real_extract(url)
            if isinstance(res, dict) and 'entries' in res and not isinstance(res.get('entries'), list):
                res = dict(res)
                res['entries'] = list(res['entries'])
            print(dump(res))
        except Exception as e:
            print(f'ERROR {type(e).__name__}: {e}')


if __name__ == '__main__':
    main()
