"""Oracle for the C++ group2 port: run Python yt-dlp's real extractors
on the same fixtures the C++ tests embed, and dump JSON.

Usage: python3 cpp/scripts/oracle_group2.py [case ...]
"""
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

MPD_TEMPLATE = """<?xml version="1.0" encoding="UTF-8"?>
<MPD xmlns="urn:mpeg:dash:schema:mpd:2011" mediaPresentationDuration="PT60S" type="static">
  <Period id="p0" duration="PT60S">
    <AdaptationSet mimeType="video/mp4" contentType="video">
      <SegmentTemplate timescale="1" duration="6" media="seg-$Number$.m4s" initialization="init-$Bandwidth$.m4s"/>
      <Representation id="v720" bandwidth="2500000" width="1280" height="720" codecs="avc1.64001f" frameRate="30"/>
      <Representation id="v360" bandwidth="800000" width="640" height="360" codecs="avc1.4d401e"/>
    </AdaptationSet>
    <AdaptationSet mimeType="audio/mp4" contentType="audio" lang="en">
      <SegmentTemplate timescale="1" duration="6" media="a-seg-$Number$.m4s" initialization="a-init-$Bandwidth$.m4s"/>
      <Representation id="a128" bandwidth="128000" codecs="mp4a.40.2" audioSamplingRate="48000"/>
    </AdaptationSet>
    <AdaptationSet mimeType="text/vtt" contentType="text" lang="en">
      <Representation id="sub-en" bandwidth="1000">
        <BaseURL>https://cdn.example.com/subs/en.vtt</BaseURL>
      </Representation>
    </AdaptationSet>
  </Period>
</MPD>"""

F4M_V1 = """<?xml version="1.0" encoding="UTF-8"?>
<manifest xmlns="http://ns.adobe.com/f4m/1.0">
  <baseURL>https://cdn.example.com/vod/</baseURL>
  <mimeType>video/mp4</mimeType>
  <media bitrate="800" width="640" height="360" url="low.mp4"/>
  <media bitrate="2500" width="1280" height="720" url="https://other.example.com/high.mp4"/>
</manifest>"""

SMIL_BASIC = """<?xml version="1.0" encoding="UTF-8"?>
<smil>
  <head>
    <meta name="title" content="Test Video"/>
    <meta name="description" content="A test description"/>
    <meta name="date" content="2024-03-05"/>
    <meta base="https://cdn.example.com/smil/"/>
  </head>
  <body>
    <video src="rtmp://example.com/vod/mp4:movie.mp4" system-bitrate="1500000" width="1280" height="720"/>
    <video src="movie.mp4" system-bitrate="800000" width="640" height="360"/>
    <video src="movie.m3u8" system-bitrate="2000000"/>
    <audio src="audio.mp3" system-bitrate="128000"/>
    <textstream src="subs-en.vtt" systemLanguage="en" type="text/vtt"/>
    <imagestream src="thumb.jpg" type="image/jpeg" width="160" height="90"/>
  </body>
</smil>"""

GOOGLE_PAGE1 = """<html><body>
<div class="dXiKIc"><a href="https://www.youtube.com/watch?v=aaa111">one</a></div>
<div class="dXiKIc"><a href="https://www.youtube.com/watch?v=bbb222">two</a></div>
<a id="pnnext" href="/search?q=test&amp;start=100">Next</a>
</body></html>"""

GOOGLE_PAGE2 = """<html><body>
<div class="dXiKIc"><a href="https://www.youtube.com/watch?v=ccc333">three</a></div>
</body></html>"""

BREITBART_PAGE = """<html><head><title>Watch - Clyburn Test</title>
<meta property="og:title" content="Watch - Clyburn Test Title"/>
<meta property="og:description" content="Breitbart description"/>
<meta property="og:image" content="https://cdn.jwplayer.com/thumbs/5cOz1yup-1920.jpg"/>
</head><body></body></html>"""

EURO_PAGE = """<html><body>
<brightcove-player video-id="6123456789001"></brightcove-player>
<script>var cfg={"ACCOUNT_ID":"5136026580001"};</script>
</body></html>"""

MATCHTV_PAGE = """<html><body>
<div data-config="config=https://matchtv.example.com/feed/stream?token=abc"></div>
</body></html>"""

WSHH_PAGE = """<html><head><title>Test Video - WorldStarHipHop</title></head><body>
<div class="content-heading">
<h1>Test Video Title</h1></div>
<video poster="https://example.com/poster.jpg">
  <source src="https://cdn.example.com/v-720.mp4" label="720p" type="video/mp4"/>
  <source src="https://cdn.example.com/v-360.mp4" label="360p" type="video/mp4"/>
  <track kind="subtitles" srclang="en" src="https://cdn.example.com/subs.vtt"/>
</video>
</body></html>"""

RESTUDY_PAGE = """<html><head>
<meta property="og:title" content="Restudy Test Video"/>
<meta property="og:description" content="Restudy desc"/>
</head><body></body></html>"""

ONEPLACE_PAGE = """<html><body>
<div class="details" id="x">
<h2 class="t">Episode Title</h2></div>
<div class="foo epDesc">  Episode description  </div>
<a mp3-url="https://cdn.example.com/ep.mp3">listen</a>
</body></html>"""

OKTOBERFEST_PAGE = """<html><body>
<h1><strong>Oktoberfest TV</strong>Fest Highlights</h1>
<script>var cfg={clip: {url: 'movie.mp4'}, netConnectionUrl: 'rtmp://example.com/vod/', canvas: {backgroundImage: 'url(https://example.com/thumb.jpg)'}};</script>
</body></html>"""

KANKA_PAGE = """<html><head><script>var omsid = "98765"; g.title = "Kanka Test Video";</script></head></html>"""

KANKA_JSON = {"result": {"video": {
    "videourl": "https://cdn.example.com/kanka.mp4",
    "titlepic": "https://cdn.example.com/kanka.jpg",
}}}

SLUTLOAD_EMBED = """<html><head><title>Slutload Test Video</title></head><body>
<div data-video-url="https://cdn.example.com/slut.mp4" data-video-preview="https://cdn.example.com/slut.jpg"></div>
</body></html>"""

SLUTLOAD_PAGE = """<html><body>
<h1><strong>Slutload Fallback</strong></h1>
<video src="https://cdn.example.com/slut2.mp4"></video>
</body></html>"""

MUSESCORE_PAGE = """<html><head>
<meta property="og:url" content="https://musescore.com/user/123/scores/4567890"/>
<link rel="canonical" href="https://musescore.com/user/123/scores/4567890/test-score"/>
<meta property="og:title" content="Test Score"/>
<meta name="description" content="A test score"/>
<meta property="og:image" content="https://cdn.example.com/score.jpg"/>
<meta name="musescore:author" content="Test Author"/>
<meta name="musescore:composer" content="Test Composer"/>
</head></html>"""

MUSESCORE_JSON = {"info": {"url": "https://cdn.example.com/score.mp3"}}

TELEBRUXELLES_PAGE = """<html><body>
<article id="post-4242" class="post"><h1>TeleBruxelles Test</h1></article>
<script>jwplayer("p").setup({file: "rtmp://example.com/vod/mp4:" + "movie" + ".mp4"});</script>
</body></html>"""

GAMESPOT_PAGE = """<html><head>
<meta name="description" content="GameSpot desc"/>
<meta property="og:image" content="https://cdn.example.com/gs.jpg"/>
</head><body>
<div data-video='{"title":"Test%20Game","guid":"gs-123","videoStreams":{"adaptive_stream":"https://cdn.example.com/gs-master.m3u8","adaptive_dash":"https://cdn.example.com/manifest.mpd"}}'></div>
</body></html>"""

BLOOMBERG_PAGE = """<html><head>
<meta property="og:title" content="Bloomberg Test: Video"/>
<meta property="og:description" content="Bloomberg desc"/>
<meta property="og:image" content="https://cdn.example.com/bb.jpg"/>
</head><body>
<script>var cfg={"bmmrId":"bb-123"};</script>
</body></html>"""

BLOOMBERG_JSON = {"streams": [
    {"url": "https://cdn.example.com/master.m3u8", "muxing_format": "TS"},
    {"url": "https://cdn.example.com/manifest.f4m", "muxing_format": "F4M"},
]}

TOYPICS_PAGE = """<html><head><title>Chance-Bulge'd, 2 - Toypics</title></head><body>
<h1 class="view-video-title">Chance-Bulge'd, 2</h1>
<p>More videos from <strong>kidsune</strong></p>
<video src="https://cdn.example.com/toy.mp4"></video>
</body></html>"""

TOYPICS_USER_PROFILE = """<html><body><ul>
<li><a href="/Mikey/public/">Public Videos (10)</a></li>
</ul></body></html>"""

TOYPICS_USER_P1 = """<html><body>
<div class="preview"><a href="https://videos.toypics.net/view/123">v1</a></div>
<div class="preview"><a href="https://videos.toypics.net/view/456">v2</a></div>
</body></html>"""

TOYPICS_USER_P2 = """<html><body>
<div class="preview"><a href="https://videos.toypics.net/view/789">v3</a></div>
</body></html>"""

JWPLAYER_JSON = {"playlist": [{"mediaid": "abc123XYZ", "title": "JW Test Clip", "description": "JW desc",
    "image": "https://example.com/thumb.jpg",
    "sources": [{"file": "https://cdn.example.com/master.m3u8", "type": "hls"},
                {"file": "https://cdn.example.com/video.mp4", "type": "mp4"}],
    "tracks": [{"file": "https://cdn.example.com/subs.vtt", "kind": "captions",
                "label": "English"}]}]}

MEDIAITE_PAGE = """<html><body><div data-video-id="abc123XYZ"></div></body></html>"""

MLS_PAGE = """<html><body>
<div data-options="{&quot;videoList&quot;:[{&quot;accountId&quot;:123456,&quot;videoId&quot;:789012}]}"></div>
</body></html>"""

PAGES = {
    'https://www.breitbart.com/videos/v/5cOz1yup/': BREITBART_PAGE,
    'https://www.europeantour.com/dpworld-tour/news/video/the-best-shots-of-the-2021-seasons/': EURO_PAGE,
    'https://www.matchtv.ru/on-air': MATCHTV_PAGE,
    'https://video.matchtv.ru/iframe/channel/106': MATCHTV_PAGE,
    'https://www.worldstarhiphop.com/videos/video.php?v=abc1234': WSHH_PAGE,
    'https://www.restudy.dk/video/play/id/1637': RESTUDY_PAGE,
    'https://www.oneplace.com/ministries/a-daily-walk/listen/living-in-the-last-days-part-2-958461.html': ONEPLACE_PAGE,
    'http://www.oktoberfest-tv.de/de/kameras/video/hb-zelt': OKTOBERFEST_PAGE,
    'https://www.kankanews.com/a/2022-11-08/00310276054.shtml?appid=1088227': KANKA_PAGE,
    'http://www.slutload.com/embed_player/TD73btpBqSxc': SLUTLOAD_EMBED,
    'http://www.slutload.com/video/_/ZzZ999yYxWw/': SLUTLOAD_PAGE,
    'https://musescore.com/user/123/scores/4567890': MUSESCORE_PAGE,
    'http://bx1.be/news/que-risque-lauteur-dune-fausse-alerte-a-la-bombe/': TELEBRUXELLES_PAGE,
    'http://www.gamespot.com/videos/arma-3-community-guide-sitrep-i/2300-6410818/': GAMESPOT_PAGE,
    'https://www.bloomberg.com/news/videos/2021-09-14/apple-unveils-the-new-iphone-13-stock-doesn-t-move-much-video': BLOOMBERG_PAGE,
    'http://videos.toypics.net/view/514/chancebulged,-2-1/': TOYPICS_PAGE,
    'http://videos.toypics.net/Mikey': TOYPICS_USER_PROFILE,
    'http://videos.toypics.net/Mikey/public/1': TOYPICS_USER_P1,
    'http://videos.toypics.net/Mikey/public/2': TOYPICS_USER_P2,
    'https://www.mediaite.com/sports/bill-burr-test/': MEDIAITE_PAGE,
    'https://www.mlssoccer.com/video/test-video': MLS_PAGE,
    'https://cdn.portal.restudy.dk/dynamic/themes/front/awsmedia/SmilDirectory/video_1637.xml': SMIL_BASIC,
    'https://api-app.kankanews.com/kankan/pc/getvideo': json.dumps(KANKA_JSON),
    'https://musescore.com/api/jmuse': json.dumps(MUSESCORE_JSON),
    'http://www.bloomberg.com/multimedia/api/embed?id=bb-123': json.dumps(BLOOMBERG_JSON),
    'https://cdn.jwplayer.com/v2/media/abc123XYZ': json.dumps(JWPLAYER_JSON),
}
JSONS = {}

import io


# _extract_m3u8_formats (and _download_xml/_download_json) go through
# _request_webpage, so the stub must return a response-like object.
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
    if 'google.com/search' in url:
        start = str((query or {}).get('start', '0'))
        return FakeResponse(GOOGLE_PAGE1 if start == '0' else GOOGLE_PAGE2, url)
    if url in PAGES:
        return FakeResponse(PAGES[url], url)
    if url.endswith('gs-master.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.endswith('.m3u8'):
        return FakeResponse(M3U8_MEDIA, url)
    if url.endswith('.mpd'):
        return FakeResponse(MPD_TEMPLATE, url)
    if url.endswith('.f4m'):
        return FakeResponse(F4M_V1, url)
    if url.endswith('.smil'):
        return FakeResponse(SMIL_BASIC, url)
    if fatal:
        raise ExtractorError('no fixture: ' + url)
    return False


InfoExtractor._request_webpage = fake_request


def dump(obj):
    return json.dumps(obj, indent=1, sort_keys=True, default=str, ensure_ascii=False)


def get_ie(cls):
    from yt_dlp.extractor.googlesearch import GoogleSearchIE
    from yt_dlp.extractor.breitbart import BreitBartIE
    from yt_dlp.extractor.europeantour import EuropeanTourIE
    from yt_dlp.extractor.matchtv import MatchTVIE
    from yt_dlp.extractor.worldstarhiphop import WorldStarHipHopIE
    from yt_dlp.extractor.restudy import RestudyIE
    from yt_dlp.extractor.oneplace import OnePlacePodcastIE
    from yt_dlp.extractor.oktoberfesttv import OktoberfestTVIE
    from yt_dlp.extractor.kankanews import KankaNewsIE
    from yt_dlp.extractor.slutload import SlutloadIE
    from yt_dlp.extractor.musescore import MuseScoreIE
    from yt_dlp.extractor.telebruxelles import TeleBruxellesIE
    from yt_dlp.extractor.gamespot import GameSpotIE
    from yt_dlp.extractor.bloomberg import BloombergIE
    from yt_dlp.extractor.toypics import ToypicsIE, ToypicsUserIE
    from yt_dlp.extractor.cloudflarestream import CloudflareStreamIE
    from yt_dlp.extractor.mediaite import MediaiteIE
    from yt_dlp.extractor.mlssoccer import MLSSoccerIE
    return {
        'GoogleSearchIE': GoogleSearchIE, 'BreitBartIE': BreitBartIE,
        'EuropeanTourIE': EuropeanTourIE, 'MatchTVIE': MatchTVIE,
        'WorldStarHipHopIE': WorldStarHipHopIE, 'RestudyIE': RestudyIE,
        'OnePlacePodcastIE': OnePlacePodcastIE, 'OktoberfestTVIE': OktoberfestTVIE,
        'KankaNewsIE': KankaNewsIE, 'SlutloadIE': SlutloadIE,
        'MuseScoreIE': MuseScoreIE, 'TeleBruxellesIE': TeleBruxellesIE,
        'GameSpotIE': GameSpotIE, 'BloombergIE': BloombergIE,
        'ToypicsIE': ToypicsIE, 'ToypicsUserIE': ToypicsUserIE,
        'CloudflareStreamIE': CloudflareStreamIE, 'MediaiteIE': MediaiteIE,
        'MLSSoccerIE': MLSSoccerIE,
    }[cls](FakeYDL())


CASES = {
    'googlesearch': ('GoogleSearchIE', 'gvsearch3:test query'),
    'googlesearch_all': ('GoogleSearchIE', 'gvsearchall:test query'),
    'breitbart': ('BreitBartIE', 'https://www.breitbart.com/videos/v/5cOz1yup/'),
    'europeantour': ('EuropeanTourIE', 'https://www.europeantour.com/dpworld-tour/news/video/the-best-shots-of-the-2021-seasons/'),
    'matchtv': ('MatchTVIE', 'https://www.matchtv.ru/on-air'),
    'worldstarhiphop': ('WorldStarHipHopIE', 'https://www.worldstarhiphop.com/videos/video.php?v=abc1234'),
    'restudy': ('RestudyIE', 'https://www.restudy.dk/video/play/id/1637'),
    'oneplace': ('OnePlacePodcastIE', 'https://www.oneplace.com/ministries/a-daily-walk/listen/living-in-the-last-days-part-2-958461.html'),
    'oktoberfesttv': ('OktoberfestTVIE', 'http://www.oktoberfest-tv.de/de/kameras/video/hb-zelt'),
    'kankanews': ('KankaNewsIE', 'https://www.kankanews.com/a/2022-11-08/00310276054.shtml?appid=1088227'),
    'slutload_embed': ('SlutloadIE', 'http://www.slutload.com/embed_player/TD73btpBqSxc/'),
    'slutload_page': ('SlutloadIE', 'http://www.slutload.com/video/virginie-baisee-en-cam/ZzZ999yYxWw/'),
    'musescore': ('MuseScoreIE', 'https://musescore.com/user/123/scores/4567890'),
    'telebruxelles': ('TeleBruxellesIE', 'http://bx1.be/news/que-risque-lauteur-dune-fausse-alerte-a-la-bombe/'),
    'gamespot': ('GameSpotIE', 'http://www.gamespot.com/videos/arma-3-community-guide-sitrep-i/2300-6410818/'),
    'bloomberg': ('BloombergIE', 'https://www.bloomberg.com/news/videos/2021-09-14/apple-unveils-the-new-iphone-13-stock-doesn-t-move-much-video'),
    'toypics': ('ToypicsIE', 'http://videos.toypics.net/view/514/chancebulged,-2-1/'),
    'toypicsuser': ('ToypicsUserIE', 'http://videos.toypics.net/Mikey'),
    'cloudflarestream': ('CloudflareStreamIE', 'https://cloudflarestream.com/0123456789abcdef0123456789abcdef'),
    'cloudflarestream_jwt': ('CloudflareStreamIE', 'https://cloudflarestream.com/eyJhbGciOiJIUzI1NiJ9.eyJzdWIiOiIwMTIzNDU2Nzg5YWJjZGVmMDEyMzQ1Njc4OWFiY2RlZiJ9.sig'),
    'mediaite': ('MediaiteIE', 'https://www.mediaite.com/sports/bill-burr-test/'),
    'mlssoccer': ('MLSSoccerIE', 'https://www.mlssoccer.com/video/test-video'),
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
            # GoogleSearch returns a lazy islice of entries.
            if isinstance(res, dict) and 'entries' in res and not isinstance(res.get('entries'), list):
                res = dict(res)
                res['entries'] = list(res['entries'])
            print(dump(res))
        except Exception as e:
            print(f'ERROR {type(e).__name__}: {e}')


if __name__ == '__main__':
    main()
