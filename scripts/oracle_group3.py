"""Oracle for the C++ group3 port: run Python yt-dlp's real extractors
on the same fixtures the C++ tests embed, and dump JSON.

Usage: python3 cpp/scripts/oracle_group3.py [case ...]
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

FREESPEECH_PAGE = """<html><body><div data-video-url="https://www.youtube.com/watch?v=waRk6IPqyWM"></div></body></html>"""

FUYIN_PAGE = """<html><head><meta name="description" content="Fuyin test description"/></head></html>"""
FUYIN_JSON = {"data": {"title": "第1集", "url": "https://cdn.example.com/fuyin.mp4"}}

KOMMUNE_JSON = {"stream": {"title": "Bystyremøte"},
                "playlist": [{"playlist": [{"file": "https://cdn.example.com/kommunetv.m3u8?token=x#frag"}]}]}

UNITY_PAGE = """<html><body><div data-video-id="jWuNtik0C8E"></div></body></html>"""

GRASPOP_JSON = {"name": "Thy Art Is Murder",
                "source": {"assetUri": "https://cdn.example.com/graspop.m3u8",
                           "poster": "https://cdn.example.com/graspop.jpg"}}

UN_PAGE = """<html><body><script>var x = {partnerId: 2503451}; const kentryID = "1_o7stmi6p";</script></body></html>"""

DISCOGS_JSON = {"title": "Stockholm", "videos": [
    {"uri": "https://www.youtube.com/watch?v=aaaaaaaaaaa", "title": "Video One"},
    {"uri": "https://www.youtube.com/watch?v=bbbbbbbbbbb", "title": "Video Two"},
    {"uri": "https://example.com/notyoutube", "title": "Nope"}]}

BFI_PAGE = """<html><body>
<div class="player" data-video-id="htNnhlZjE60C9VySkQEIBtU-cNV1Xx63" data-label="Computer Doctor"></div>
<div class="player" data-video-id="second123"></div>
</body></html>"""

SEN_JSON = {"data": {"nodes": [
    {"id": "player", "video": {"url": "https://cdn.example.com/sen.m3u8"}},
    {"id": "details", "content": {
        "title": {"text": "Hurricane Ian"},
        "descriptions": [{"text": "Florida, 28 Sep 2022"}],
        "badges": [{"text": "North America"}, {"text": "Storm"}, {"text": "Weather"}]}}]}}

COZY_JSON = {"title": "pokemon pt2", "user": "beardson", "date": "2021-11-19", "duration": 7981}

LIVESTREAMFAILS_JSON = {"sourceId": "ConcernedLitigiousSalmonPeteZaroll-O8yo9W2L8OZEKhV2",
                        "createdAt": "2022-06-26T16:59:45.000Z", "videoId": "139200.mp4",
                        "label": "Streamer jumps off a trampoline at full speed",
                        "streamer": {"label": "paradeev1ch"}, "imageId": "img123"}

MASTERS_JSON = {"title": "Sungjae Im: Thursday Interview 2022",
                "media": {"m3u8": "https://cdn.example.com/masters.m3u8"},
                "images": [{"thumb": "https://cdn.example.com/m-thumb.jpg",
                            "large": "https://cdn.example.com/m-large.jpg"}]}

MIR24_PAGE = """<html><head><meta property="og:title" content="Mir24 Test Title"/>
<meta property="og:image" content="https://images.mir24.tv/test.jpg"/></head>
<body><iframe src="https://mir24.tv/players/?source=https%3A%2F%2Fcdn.example.com%2Fmir24.m3u8"></iframe></body></html>"""

NOWCANAL_PAGE = """<html><body><script>videoHandler.addBrightcoveVideoWithJson([{"brightcoveVideoId": "6376598467112"}]);</script></body></html>"""

VODPLATFORM_PAGE = """<html><head><meta property="og:title" content="LBCi News Test"/>
<meta property="og:image" content="https://cdn.example.com/vod.jpg"/></head>
<body><form><input type="hidden" name="HiddenmyhHlsLink" value="https://cdn.example.com/vod.m3u8"/>
<input type="hidden" name="HiddenThumbnail" value="https://cdn.example.com/vod-thumb.jpg"/></form></body></html>"""

SENAL_PAGE = """<html><body><script type="application/json" data-drupal-selector="drupal-settings-json">{"envivosrc": "kaltura:123:abc456"}</script></body></html>"""

BEHINDKINK_PAGE = """<html><head><meta property="og:title" content="What are you passionate about - Marley Blaze"/>
<meta property="og:image" content="http://www.behindkink.com/wp-content/uploads/2014/12/blaze-1.jpg"/>
<meta property="og:description" content="BehindKink desc"/></head>
<body><video><source src="https://cdn.example.com/37127_720p.mp4"/></video></body></html>"""

LIVEJOURNAL_PAGE = """<html><body><script>Site.page = {"video": {"record": {"storageid": 1263729, "name": "video.mp4", "thumbnail": "https://cdn.example.com/lj.jpg", "timecreate": 1561406715}}};</script></body></html>"""

PREM_JSON = {"data": {"article": {
    "heroMedia": {"title": "Full Match: Harlequins v Newcastle Falcons",
                  "content": {"videoLink": "https://cdn.example.com/prem.m3u8",
                              "sourceSystemId": "0_mbkb7ldt",
                              "videoThumbnail": "https://cdn.example.com/prem.jpg",
                              "metadata": {"msDuration": 6093000}}},
    "tags": ["video"],
    "categories": [{"text": "Full Match"}, {"text": "Harlequins"}, {"text": "Newcastle Falcons"}, {"text": "gallaher premiership"}]}}}

ALIBABA_PAGE = """<html><body><script>window.detailData = {"globalData": {"product": {"subject": "Kids Entertainment Bouncer", "mediaItems": [{"type": "video", "videoId": 6000280444270, "duration": 30, "videoCoverUrl": "https://cdn.example.com/ali.jpg", "videoUrl": "https://cdn.example.com/ali.mp4", "definition": "HD", "bitrate": 1000, "width": 1280, "height": 720, "length": 123456}, {"type": "image", "videoId": 1}]}}};</script></body></html>"""

STUDYFLIX_PAGE = """<html><body><div class="video-player-host" up-data='{"video": {"stream_urls": ["https://cdn.example.com/study.m3u8"], "duration": "7:39", "poster_url": "https://cdn.example.com/study.jpg", "title": "Arbeit und Energie Übung"}}'></div></body></html>"""

THESUN_PAGE = """<html><head><meta property="og:title" content="Sun Test Title"/></head>
<body><video data-video-id-pending="111" data-account="5067014667001"></video><video data-video-id-pending="222"></video></body></html>"""

ROYA_TICKET_JSON = {"data": {"secured_url": "https://cdn.example.com/roya.m3u8"}}
ROYA_SCHEDULE_JSON = {"data": [
    {"channel": [{"id": 1, "title": "Roya TV 2026-12-07 10:00"},
                 {"id": 2, "title": "Roya News 2026-12-07 11:00"}]}]}

MATCHITV_PAGE = """<html><body><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"loadedMedia": {"courtDescription": "Court 2 at Stratford Padel Club", "startDateTime": "2024-07-13T18:32:24"}}}}</script></body></html>"""

HIGHWIRE_PAGE = """<html><body><div class="ark-video-embed" src="https://embed.example.com/ark123"></div>
<h2 class="section-header">THE DEPOSITION OF STANLEY PLOTKIN</h2>
<div class="episode-description__copy">Highwire desc</div></body></html>"""
HIGHWIRE_EMBED = """<html><body><video poster="https://cdn.example.com/hw.jpg"><source src="https://cdn.example.com/hw.mp4" type="video/mp4"/></video></body></html>"""

NONKTUBE_PAGE = """<html><head><meta property="og:title" content="Sensual Wife Test"/></head>
<body><video><source src="https://cdn.example.com/nonk.mp4" type="video/mp4"/></video></body></html>"""

LOVEHOME_XML = """<config><title>Stunning busty brunette test</title><mediaid>48483</mediaid><image>https://cdn.example.com/lhp.jpg</image><duration>238.47</duration><file>https://cdn.example.com/lhp-sd.mp4</file><filehd>https://cdn.example.com/lhp-hd.mp4</filehd></config>"""

PAGES = {
    'http://www.freespeech.org/stories/fcc-announces-net-neutrality-rollback-whats-stake/': FREESPEECH_PAGE,
    'https://www.fuyin.tv/html/2733/44129.html': FUYIN_PAGE,
    'https://www.fuyin.tv/api/api/tv.movie/url?urlid=44129': json.dumps(FUYIN_JSON),
    'https://oslo.kommunetv.no/api/streams?streamType=1&id=921': json.dumps(KOMMUNE_JSON),
    'https://unity3d.com/learn/tutorials/topics/animation/animate-anything-mecanim': UNITY_PAGE,
    'https://tv.proximus.be/MWC/videocenter/festivals/101556/stream': json.dumps(GRASPOP_JSON),
    'https://webtv.un.org/en/asset/k1o/k1o7stmi6p': UN_PAGE,
    'https://api.discogs.com/releases/1': json.dumps(DISCOGS_JSON),
    'https://player.bfi.org.uk/free/film/watch-computer-doctor-1974-online': BFI_PAGE,
    'https://api.sen.com/content/public/video/eef46eb1-4d79-4e28-be9d-bd937767f8c4': json.dumps(SEN_JSON),
    'https://api.cozy.tv/cache/beardson/replay/2021-11-19_1': json.dumps(COZY_JSON),
    'https://api.livestreamfails.com/clip/139200': json.dumps(LIVESTREAMFAILS_JSON),
    'https://www.masters.com/relatedcontent/rest/v2/masters_v1/en/content/masters_v1_16493755593805191_en': json.dumps(MASTERS_JSON),
    'https://mir24.tv/news/16635210/test-news': MIR24_PAGE,
    'https://www.nowcanal.pt/ultimas/detalhe/pedro-sousa-hjulmand-pode-ter-uma-saida-limpa-do-sporting-daqui-a-um-ano': NOWCANAL_PAGE,
    'http://vod-platform.net/embed/RufMcytHDolTH1MuKHY9Fw': VODPLATFORM_PAGE,
    'https://www.senalcolombia.tv/senal-en-vivo': SENAL_PAGE,
    'http://www.behindkink.com/2014/12/05/what-are-you-passionate-about-marley-blaze/': BEHINDKINK_PAGE,
    'https://andrei-bt.livejournal.com/video/album/407/?mode=view&id=51272': LIVEJOURNAL_PAGE,
    'https://article-cms-api.incrowdsports.com/v2/articles/slug/full-match-harlequins-v-newcastle-falcons?clientId=PRL': json.dumps(PREM_JSON),
    'https://www.alibaba.com/product-detail/Kids-Entertainment-Bouncer-Bouncy-Castle-Waterslide_1601271126969.html': ALIBABA_PAGE,
    'https://studyflix.de/ingenieurwissenschaften/arbeit-und-energie-ii-371': STUDYFLIX_PAGE,
    'https://www.thesun.co.uk/tvandshowbiz/2261604/test/': THESUN_PAGE,
    'https://ticket.roya-tv.com/api/v5/fastchannel/1': json.dumps(ROYA_TICKET_JSON),
    'https://backend.roya.tv/api/v01/channels/schedule-pagination': json.dumps(ROYA_SCHEDULE_JSON),
    'https://matchi.tv/watch?s=0euhjzrxsjm': MATCHITV_PAGE,
    'https://thehighwire.com/ark-videos/the-deposition-of-stanley-plotkin/': HIGHWIRE_PAGE,
    'https://embed.example.com/ark123': HIGHWIRE_EMBED,
    'https://www.nonktube.com/video/118636/test': NONKTUBE_PAGE,
    'http://lovehomeporn.com/media/nuevo/config.php?key=48483': LOVEHOME_XML,
    'https://cdn.example.com/lhp-sd.mp4': 'sd-bytes',
    'https://cdn.example.com/lhp-hd.mp4': 'hd-bytes',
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
    from yt_dlp.extractor.kth import KTHIE
    from yt_dlp.extractor.freespeech import FreespeechIE
    from yt_dlp.extractor.fuyintv import FuyinTVIE
    from yt_dlp.extractor.kommunetv import KommunetvIE
    from yt_dlp.extractor.unity import UnityIE
    from yt_dlp.extractor.graspop import GraspopIE
    from yt_dlp.extractor.bundesliga import BundesligaIE
    from yt_dlp.extractor.unitednations import UnitedNationsWebTvIE
    from yt_dlp.extractor.discogs import DiscogsReleasePlaylistIE
    from yt_dlp.extractor.bfi import BFIPlayerIE
    from yt_dlp.extractor.sen import SenIE
    from yt_dlp.extractor.cozytv import CozyTVIE
    from yt_dlp.extractor.livestreamfails import LivestreamfailsIE
    from yt_dlp.extractor.masters import MastersIE
    from yt_dlp.extractor.mir24tv import Mir24TvIE
    from yt_dlp.extractor.nowcanal import NowCanalIE
    from yt_dlp.extractor.vodplatform import VODPlatformIE
    from yt_dlp.extractor.senalcolombia import SenalColombiaLiveIE
    from yt_dlp.extractor.funk import FunkIE
    from yt_dlp.extractor.behindkink import BehindKinkIE
    from yt_dlp.extractor.livejournal import LiveJournalIE
    from yt_dlp.extractor.premiershiprugby import PremiershipRugbyIE
    from yt_dlp.extractor.alibaba import AlibabaIE
    from yt_dlp.extractor.studyflix import StudyflixIE
    from yt_dlp.extractor.thesun import TheSunIE
    from yt_dlp.extractor.roya import RoyaLiveIE
    from yt_dlp.extractor.matchitv import MatchiTVIE
    from yt_dlp.extractor.thehighwire import TheHighWireIE
    from yt_dlp.extractor.nonktube import NonkTubeIE
    from yt_dlp.extractor.lovehomeporn import LoveHomePornIE
    return {
        'KTHIE': KTHIE, 'FreespeechIE': FreespeechIE, 'FuyinTVIE': FuyinTVIE,
        'KommunetvIE': KommunetvIE, 'UnityIE': UnityIE, 'GraspopIE': GraspopIE,
        'BundesligaIE': BundesligaIE, 'UnitedNationsWebTvIE': UnitedNationsWebTvIE,
        'DiscogsReleasePlaylistIE': DiscogsReleasePlaylistIE, 'BFIPlayerIE': BFIPlayerIE,
        'SenIE': SenIE, 'CozyTVIE': CozyTVIE, 'LivestreamfailsIE': LivestreamfailsIE,
        'MastersIE': MastersIE, 'Mir24TvIE': Mir24TvIE, 'NowCanalIE': NowCanalIE,
        'VODPlatformIE': VODPlatformIE, 'SenalColombiaLiveIE': SenalColombiaLiveIE,
        'FunkIE': FunkIE, 'BehindKinkIE': BehindKinkIE, 'LiveJournalIE': LiveJournalIE,
        'PremiershipRugbyIE': PremiershipRugbyIE, 'AlibabaIE': AlibabaIE,
        'StudyflixIE': StudyflixIE, 'TheSunIE': TheSunIE, 'RoyaLiveIE': RoyaLiveIE,
        'MatchiTVIE': MatchiTVIE, 'TheHighWireIE': TheHighWireIE,
        'NonkTubeIE': NonkTubeIE, 'LoveHomePornIE': LoveHomePornIE,
    }[cls](FakeYDL())


CASES = {
    'kth': ('KTHIE', 'https://play.kth.se/media/Lunch+breakA+De+nya+aff%C3%A4rerna+inom+Fordonsdalen/0_uoop6oz9'),
    'freespeech': ('FreespeechIE', 'http://www.freespeech.org/stories/fcc-announces-net-neutrality-rollback-whats-stake/'),
    'fuyintv': ('FuyinTVIE', 'https://www.fuyin.tv/html/2733/44129.html'),
    'kommunetv': ('KommunetvIE', 'https://oslo.kommunetv.no/archive/921'),
    'unity': ('UnityIE', 'https://unity3d.com/learn/tutorials/topics/animation/animate-anything-mecanim'),
    'graspop': ('GraspopIE', 'https://vod.graspop.be/fr/101556/thy-art-is-murder-concert/'),
    'bundesliga': ('BundesligaIE', 'https://www.bundesliga.com/en/bundesliga/videos?vid=bhhHkKyN'),
    'unitednations': ('UnitedNationsWebTvIE', 'https://webtv.un.org/en/asset/k1o/k1o7stmi6p'),
    'discogs': ('DiscogsReleasePlaylistIE', 'https://www.discogs.com/release/1-The-Persuader-Stockholm'),
    'bfi': ('BFIPlayerIE', 'https://player.bfi.org.uk/free/film/watch-computer-doctor-1974-online'),
    'sen': ('SenIE', 'https://www.sen.com/video/eef46eb1-4d79-4e28-be9d-bd937767f8c4'),
    'cozytv': ('CozyTVIE', 'https://cozy.tv/beardson/replays/2021-11-19_1'),
    'livestreamfails': ('LivestreamfailsIE', 'https://livestreamfails.com/clip/139200'),
    'masters': ('MastersIE', 'https://www.masters.com/en_US/watch/2022-04-07/16493755593805191/sungjae_im_thursday_interview_2022.html'),
    'mir24tv': ('Mir24TvIE', 'https://mir24.tv/news/16635210/test-news'),
    'nowcanal': ('NowCanalIE', 'https://www.nowcanal.pt/ultimas/detalhe/pedro-sousa-hjulmand-pode-ter-uma-saida-limpa-do-sporting-daqui-a-um-ano'),
    'vodplatform': ('VODPlatformIE', 'http://vod-platform.net/embed/RufMcytHDolTH1MuKHY9Fw'),
    'senalcolombia': ('SenalColombiaLiveIE', 'https://www.senalcolombia.tv/senal-en-vivo'),
    'funk': ('FunkIE', 'https://www.funk.net/channel/ba-793/die-lustigsten-instrumente-aus-dem-internet-teil-2-1155821'),
    'behindkink': ('BehindKinkIE', 'http://www.behindkink.com/2014/12/05/what-are-you-passionate-about-marley-blaze/'),
    'livejournal': ('LiveJournalIE', 'https://andrei-bt.livejournal.com/video/album/407/?mode=view&id=51272'),
    'premiershiprugby': ('PremiershipRugbyIE', 'https://www.premiershiprugby.com/watch/full-match-harlequins-v-newcastle-falcons'),
    'alibaba': ('AlibabaIE', 'https://www.alibaba.com/product-detail/Kids-Entertainment-Bouncer-Bouncy-Castle-Waterslide_1601271126969.html'),
    'studyflix': ('StudyflixIE', 'https://studyflix.de/ingenieurwissenschaften/arbeit-und-energie-ii-371'),
    'thesun': ('TheSunIE', 'https://www.thesun.co.uk/tvandshowbiz/2261604/test/'),
    'roya': ('RoyaLiveIE', 'https://en.roya.tv/live-stream/1'),
    'matchitv': ('MatchiTVIE', 'https://matchi.tv/watch?s=0euhjzrxsjm'),
    'thehighwire': ('TheHighWireIE', 'https://thehighwire.com/ark-videos/the-deposition-of-stanley-plotkin/'),
    'nonktube': ('NonkTubeIE', 'https://www.nonktube.com/video/118636/test'),
    'lovehomeporn': ('LoveHomePornIE', 'http://lovehomeporn.com/video/48483/test-title'),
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
