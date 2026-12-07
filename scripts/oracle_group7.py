"""Oracle for the C++ group7 port: run Python yt-dlp's real extractors
on the same fixtures the C++ tests embed, and dump JSON.

Usage: python3 cpp/scripts/oracle_group7.py [case ...]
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

TRUNEWS_API = """{"response": [{"_id": "5c5a21e65d3c196e1c0020cc"}]}"""

SKYNEWS_PAGE = """<html><head><title>Sky News AU Test</title></head><body>
<script>var cfg = {embedcode = "6277184925001-5348771529001"};</script>
</body></html>"""

SKYNEWS_API = """{"content": {"caption": "Incredible vision shows lava overflowing from Spain's La Palma volcano", "date": {"created": "2021-10-15T12:00:00Z"}}}"""

TFO_API = """{"success": 1, "data": {"llid": "tfo-llid-123", "title": "Video Game Hackathon", "description": "TFO description here", "collection": "TFO 24/7", "season": "1", "episode": "2", "duration": "1234"}}"""

INN_API = """{"Content2": [{"content": [{"attrs": {"src": "https://www.youtube.com/watch?v=jA84wQhVvg8"}}, {"attrs": {"src": "https://www.youtube.com/watch?v=dQw4w9WgXcQ"}}]}]}"""

RADIOZET_PAGE = """<html><body>
<div class="player" id="player" data-id="42154">player</div>
</body></html>"""

RADIOZET_API = """{"data": [{"title": "O przedmiotach szkolnych, ktore przydaja sie w zyciu", "program": {"desc": "RadioZet description here", "image": {"original": "https://cdn.example.com/rz.png"}, "title": "Nie Ma Za Co"}, "published_date": 1592985480, "player": {"stream": "https://cdn.example.com/rz.mp3", "duration": 83}, "presenter": [{"title": "Katarzyna Pakosinska"}]}]}"""

FOXSPORTS_PAGE = """<html><head>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "FoxSports LD Title", "description": "FoxSports LD description", "thumbnailUrl": "https://cdn.example.com/fox.jpg", "uploadDate": "2022-12-05T10:00:00Z", "duration": "PT31S"}</script>
</head><body></body></html>"""

FOXSPORTS_API = """{"url": "https://uplynk.example.com/preplay/abc123", "name": "FoxSports API Title", "description": "FoxSports API description", "durationInSeconds": 31.7317}"""

PROJECTVERITAS_API = """{"result": {"data": {"video": {"id": "51910aab-365a-5cf1-88f2-8eb1ca5fd3c6", "title": "Exclusive: Inside The New York and New Jersey Hospitals Battling Coronavirus", "date": "2020-03-27", "image": {"ogImage": {"src": "//images.example.com/pv.jpg"}}, "body": {"json": {"content": [{"data": {"target": {"fields": {"muxAsset": {"playbackId": "pvplay123", "en-US": {"playbackId": "pvplay123"}}}}}}]}}}}}}"""

AMC_PAGE = """<html><body><script>
window.initialData = JSON.parse(String.raw`{"initialData": {"properties": {"videoId": "6369261343112"}}, "config": {"brightcove": {"accountId": "6240731308001", "playerId": "player123"}}}`);
</script></body></html>"""

CINETECA_API = """{"success": true, "archive": {"title": "Il draghetto Grisu (4 episodi)", "description": "Cineteca description here", "duration": 188340, "updated_at": "2022-01-29 10:00:00", "created_at": "2020-05-20 09:00:00", "thumb": {"src": "/public/thumb.png"}, "drm": {"hls": "https://cdn.example.com/cine.m3u8"}}}"""

HNHH_PAGE = """<html><head>
<meta property="og:title" content="Freddie Gibbs - Lay It Down"/>
<meta property="og:image" content="https://cdn.example.com/hnhh.jpg"/>
</head><body><div data-path="aHR0cHM6Ly9jZG4uZXhhbXBsZS5jb20vaG5oaC5tcDM="></div></body></html>"""

HNHH_KEY = """{"mediaKey": "hnhh-key-1"}"""

MOCHA_API = """{"data": {"videoDetail": {"id": 18694039, "slug": "chuyen-meo-gia-su-tu-thong-diep-cuoc-song", "name": "Chuyen meo gia su tu", "description": "Mocha description", "durationS": 70, "total_view": 100, "total_like": 5, "total_unlike": 1, "image_path_thumb": "https://cdn.example.com/mocha.jpg", "publish_time": 1652254203000, "isLive": false, "channels": [{"name": "Mocha", "id": 1, "numfollow": 10}], "categories": [{"categoryname": "Kids"}], "total_comment": 3, "list_resolution": [{"video_path": "https://cdn.example.com/mocha.m3u8"}], "original_path": "https://cdn.example.com/mocha.mp4"}}}"""

GOTOSTAGE_META = """[{"product": "GoToStage", "contentType": "recording", "productRefKey": "ref1", "title": "What is GoToStage?", "thumbnail": {"location": "https://cdn.example.com/gts.jpg"}, "duration": 93.924711, "category": "Webinar"}]"""

GOTOSTAGE_REG = """{"registrationKey": "regkey1"}"""

GOTOSTAGE_ASSET = """{"cdnLocation": "https://cdn.example.com/gts.mp4"}"""

REUTERS_PAGE = """<html><body><script>
Reuters.yovideo.drawPlayer({"title": "San Francisco police chief resigns", "flv": "http://vod.reuters.com/xyz,/1234567?f=7654321&x=1", "thumb": "https://cdn.example.com/reuters.jpg", "seconds": "120"});
</script></body></html>"""

REUTERS_MAS = """[{"url": "https://cdn.example.com/reuters.m3u8", "method": "hls", "container": "mp4"}, {"url": "https://cdn.example.com/reuters.mp4", "method": "http", "container": "mp4"}, {"url": "https://cdn.example.com/reuters.3gp", "method": "mobile", "container": "3gp"}]"""

BEACON_PAGE = """<html><head></head><body><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"__APOLLO_STATE__": {"Content:welcome-to-beacon": {"slug": "welcome-to-beacon", "title": "Your home for Critical Role!", "description": "Beacon description here", "publishedAt": "2024-05-09T12:00:00Z", "contentType": "video", "contentVideo": {"video": {"videoData": "{\\"playlist\\": [{\\"title\\": \\"JW Beacon Title\\", \\"description\\": \\"JW Beacon desc\\", \\"image\\": \\"https://cdn.jwplayer.com/v2/media/I4CkkEvN/poster.jpg?width=720\\", \\"duration\\": 105.494, \\"sources\\": [{\\"file\\": \\"https://cdn.example.com/beacon.m3u8\\", \\"type\\": \\"hls\\"}]}]}"}}}}}}}</script></body></html>"""

ILPOST_PAGE = """<html><body><script>
var ilpostpodcast = {"post_id": "2972047", "podcast_id": "235598", "ajax_url": "https://www.ilpost.it/wp-admin/admin-ajax.php", "cookie": "cookie123"};
</script></body></html>"""

ILPOST_API = """{"data": {"postcastList": [{"id": 2972047, "title": "1. Avis akvasas ka", "description": "IlPost description", "podcast_raw_url": "https://www.ilpost.it/wp-content/uploads/2023/12/28/1703781217-l-invasione-pt1-v6.mp3", "image": "https://cdn.example.com/ilpost.jpg", "timestamp": 1703835014, "milliseconds": 2495000, "free": true}]}}"""

MELON_PLAYER = """{"mvInfo": {"MVTITLE": "Jessica 'Wonderland' MV Making Film"}, "artistList": [{"ARTISTNAMEWEBLIST": "Jessica"}, {"ARTISTNAMEWEBLIST": null}]}"""

MELON_STREAM = """{"staticDomain": "https://cdn.melon.com", "streamingInfo": {"encUrl": "https://cdn.example.com/melon.m3u8", "imgPath": "/img/melon.jpg", "playTime": 203, "mvSvcOpenDt": "20161212T00:00:00"}}"""

PEARVIDEO_PAGE = """<html><body>
<h1 class="video-tt">Pear Video Title Here</h1>
<div class="summary">Pear description here</div>
<div class="date">2017-05-08 10:28:00</div>
<script>var sdUrl="https://cdn.example.com/pear-sd.mp4"; var hdUrl='https://cdn.example.com/pear-hd.mp4';</script>
</body></html>"""

PEARVIDEO_PAGE_NOFMT = """<html><body>
<h1 class="video-tt">Pear Video Title Here</h1>
<div class="summary">Pear description here</div>
<div class="date">2017-05-08 10:28:00</div>
</body></html>"""

PEARVIDEO_STATUS = """{"systemTime": "1494275280000", "videoInfo": {"videos": {"srcUrl": "https://cdn.example.com/1494275280000-pear.mp4", "sdUrl": "https://cdn.example.com/pear-sd2.mp4", "hdUrl": ""}}}"""

BONGACAMS_API = """{"localData": {"videoServerUrl": "https://cdn.example.com/bonga"}, "performerData": {"username": "ClaireAshton", "displayName": "ClaireAshton", "loversCount": 1234}}"""

GOODGAME_API = """{"streamkey": "7998", "status": true, "title": "GoodGame Title", "channelkey": "JosephStalin", "id": 7998, "link": "https://goodgame.ru/TGW", "streamer": {"username": "TGW", "id": 2899}, "preview": "//hls.goodgame.ru/previews/7998_240.jpg", "viewers": 100, "followers": 500, "adult": true}"""

PYVIDEO_JSON = """{"id": 1234, "title": "Become a Logging Expert in 30 Minutes", "description": "Pyvideo description", "summary": "Pyvideo summary", "thumbnail_url": "https://cdn.example.com/pyvideo.jpg", "duration": 1800, "videos": [{"url": "https://www.youtube.com/watch?v=abc123def45", "type": "youtube"}, {"url": "https://cdn.example.com/pyvideo.mp4", "type": "mp4"}]}"""

BERUFE_META = """{"metadaten": [{"miId": "DvKC3DUpMKvUZ_6fEnfg3u", "titel": "Volkswirtschaftslehre", "beschreibung": "BerufeTV description", "thumbnail": "https://cdn.example.com/berufe.jpg", "kategorie": "Studienberuf", "themengebiete": ["Studienfilm"]}]}"""

BERUFE_VIDEO = """{"videoSources": {"html": {"auto": [{"source": "https://cdn.example.com/berufe.m3u8", "mimeType": "application/x-mpegURL"}], "720p": [{"source": "https://cdn.example.com/berufe-720.mp4", "mimeType": "video/mp4"}]}}, "videoMetaData": {"title": "Fallback Title"}, "duration": 602440, "videoTracks": [{"type": "SUBTITLES", "language": "de", "source": "https://cdn.example.com/berufe-de.vtt", "label": "Deutsch"}]}"""

HARPODEON_PAGE = """<html><head>
<meta name="description" content="Harpodeon description here"/>
</head><body>
<div class="videoInfo"><h2>The Smoking Out of Bella Butts</h2><p>(Vitagraph Company of America, 1915)</p></div>
<script>
var hpBase = hpBase("https://cdn.example.com/hp/");
hpInjectVideo("vid123","720");
</script></body></html>"""

PLAYERFM_JSON = """{"id": 478606546, "url": "https://cdn.example.com/playerfm.mp3?x=1", "title": "Movie Mindset 33 - Casino feat. Felix", "description": "<p>PlayerFm description here</p>", "duration": 6830, "image": {"url": "https://cdn.example.com/pf.jpg"}, "series": {"image": {"url": "https://cdn.example.com/pf-series.jpg"}, "author": "Chapo Trap House"}, "size": 123456, "publishedAt": 1745406000}"""

SCREENCASTIFY_API = """{"title": "Inserting and Aligning the Case Top and Bottom", "description": "Screencastify description", "userName": "Paul Gunn", "manifest": {"url": "https://cdn.example.com/sc.mpd", "hlsUrl": "https://cdn.example.com/sc.m3u8", "auth": {"query": "token=abc&sig=def"}}}"""

ZETLAND_PAGE = """<html><head>
<meta property="og:title" content="Zetland OG Title"/>
<meta property="og:description" content="Zetland OG description"/>
<meta property="og:image" content="https://zetland.imgix.net/og.jpg"/>
<meta name="author" content="Helle Fuusager"/>
<meta property="article:published_time" content="2024-01-16T10:00:00Z"/>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "AudioObject", "name": "Zetland LD Title", "description": "Zetland LD description", "uploadDate": "2024-01-16T10:00:00Z"}</script>
<script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"initialState": {"consume": {"story": {"story": {"story_content": {"content": {"title": "Afsnit 1: Zetland Title"}, "socialDescription": "Zetland social description", "meta": {"audioFiles": ["https://cdn.example.com/zetland.mp3"], "seriesId": "62d54630-e87b-4ab1-a255-8de58dbe1b14"}}, "sharer": {"name": "Helle Fuusager", "sharer_id": "a81VP3BY"}, "published_at": "2024-01-16T10:00:00Z", "revised_at": "2024-01-18T10:00:00Z"}}}}, "metaInfo": {"meta": {"title": "Zetland Meta Title", "description": "Zetland Meta description", "author": "Helle Fuusager"}, "ld": {"headline": "Zetland LD Headline", "description": "Zetland LD desc", "author": {"name": "Helle Fuusager", "url": "https://www.zetland.dk/skribent/a81VP3BY"}, "image": "https://zetland.imgix.net/2aafe500-b14e-11ee-bf83-65d5e1283a57/Zetland_Image_1.jpg", "dateModified": "2024-01-18T10:00:00Z", "datePublished": "2024-01-16T10:00:00Z", "dateCreated": "2024-01-16T09:00:00Z"}, "og": {"og:title": "Zetland OG2 Title", "og:description": "Zetland OG2 description", "og:image": "https://zetland.imgix.net/og2.jpg", "twitter:title": "Zetland TW Title", "twitter:description": "Zetland TW description", "twitter:image": "https://zetland.imgix.net/tw.jpg"}}}}}</script>
</head><body></body></html>"""

CAMSODA_PAGE = """<html><head>
<title>lizzhopf (lizzhopf) Nude on Cam. Free Live Sex Chat Room - CamSoda</title>
<meta name="description" content="Camsoda description here"/>
</head><body></body></html>"""

CAMSODA_API = """{"stream_name": "lizzhopf_stream", "token": "tok123", "edge_servers": ["edge1.example.com", "edge2.example.com"]}"""

CULTURE_API = """{"url": "https://cdn.example.com/culture.mp4", "title": "The Next, Best West", "synopsis": "Culture description here", "producer": "Coldstream Creative", "duration": 2203, "views": 1234, "small_thumb": "https://cdn.example.com/culture-small.jpg", "large_thumb": "https://cdn.example.com/culture-large.jpg"}"""

MAGELLAN_PAGE = """<html><head></head><body><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"reactContext": {"video": {"detail": {"title": "Incas: The New Story", "metadata": {"description": "Magellan description here"}, "duration": "51:00", "ratingCategory": "TV-14", "tags": ["Ancient History", "Archaeology", "Anthropology"], "manifests": [{"hls": "https://cdn.example.com/magellan.m3u8"}]}}, "series": {"currentEpisode": null}}}}}</script></body></html>"""

NINENEWS_PAGE = """<html><body><script>
var __INITIAL_STATE__ = {"videoIndex": {"currentVideo": {"brightcoveId": "6343717246112"}, "config": {"video": {"account": "664969388001"}}}, "article": []};
</script></body></html>"""

POPCORNTV_PAGE = """<html><head>
<meta property="og:title" content="Food Wars, Battaglie Culinarie | Episodio 01"/>
<meta property="og:image" content="https://cdn.example.com/popcorn.jpg"/>
<meta itemprop="uploadDate" content="2017-06-16T10:00:00Z"/>
<meta itemprop="duration" content="24"/>
<meta itemprop="interactionCount" content="5678"/>
</head><body>
<link itemprop="contentUrl" href="https://cdn.example.com/popcorn.m3u8"/>
<h1 itemprop="name">Food Wars, Battaglie Culinarie | Episodio 01</h1>
<article itemprop="description">PopcornTV description here</article>
</body></html>"""

PAGES = {
    'https://api.zype.com/videos?app_key=PUVKp9WgGUb3-JUw6EqafLx8tFVP6VKZTWbUOR-HOm__g4fNDt1bCsm_LgYf_k9H&per_page=1&active=true&friendly_title=will-democrats-stage-a-circus-during-president-trump-s-state-of-the-union-speech': TRUNEWS_API,
    'https://www.skynews.com.au/world-news/united-states/incredible-vision-shows-lava-overflowing-from-spains-la-palma-volcano/video/0f4c6243d6903502c01251f228b91a71': SKYNEWS_PAGE,
    'http://www.tfo.org/': '<html></html>',
    'http://www.tfo.org/api/web/video/get_infos': TFO_API,
    'https://www.israelnationalnews.com/Generic/NewAPI/Item?type=0&Item=354520': INN_API,
    'https://player.radiozet.pl/Podcasty/Nie-Ma-Za-Co/O-przedmiotach-szkolnych-ktore-przydaja-sie-w-zyciu': RADIOZET_PAGE,
    'https://player.radiozet.pl/api/podcasts/getPodcast/(node)/42154/(station)/radiozet': RADIOZET_API,
    'https://www.foxsports.com/watch/play-612168c6700004b': FOXSPORTS_PAGE,
    'https://api3.fox.com/v2.0/vodplayer/sportsclip/play-612168c6700004b': FOXSPORTS_API,
    'https://www.projectveritas.com/page-data/news/exclusive-inside-the-new-york-and-new-jersey-hospitals-battling-coronavirus/page-data.json': PROJECTVERITAS_API,
    'https://www.amc.com/shows/dark-winds/videos/dark-winds-a-look-at-season-3--1072027': AMC_PAGE,
    'https://www.cinetecamilano.it/api/catalogo/1942/?': CINETECA_API,
    'http://www.hotnewhiphop.com/freddie-gibbs-lay-it-down-song.1435540.html': HNHH_PAGE,
    'http://www.hotnewhiphop.com/ajax/media/getActions/': HNHH_KEY,
    'http://www.pearvideo.com/video_1076290': PEARVIDEO_PAGE,
    'http://www.pearvideo.com/video_1076291': PEARVIDEO_PAGE_NOFMT,
    'https://www.ilpost.it/episodes/1-avis-akvasas-ka/': ILPOST_PAGE,
    'https://www.ilpost.it/wp-admin/admin-ajax.php': ILPOST_API,
    'http://vod.melon.com/video/playerInfo.json?mvId=50158734': MELON_PLAYER,
    'http://vod.melon.com/delivery/streamingInfo.json?contsId=50158734&contsType=VIDEO': MELON_STREAM,
    'https://www.pearvideo.com/videoStatus.jsp?contId=1076290': PEARVIDEO_STATUS,
    'https://de.bongacams.net/tools/amf.php': BONGACAMS_API,
    'https://goodgame.ru/api/4/users/TGW/stream': GOODGAME_API,
    'https://raw.githubusercontent.com/pyvideo/data/master/pycon-us-2013/videos/become-a-logging-expert-in-30-minutes.json': PYVIDEO_JSON,
    'https://rest.arbeitsagentur.de/infosysbub/berufetv/pc/v1/film-metadata': BERUFE_META,
    'https://d.video-cdn.net/play/player/8YRzUk6pTzmBdrsLe9Y88W/video/DvKC3DUpMKvUZ_6fEnfg3u': BERUFE_VIDEO,
    'https://www.harpodeon.com/video/The_Smoking_Out_of_Bella_Butts/268068288': HARPODEON_PAGE,
    'https://player.fm/series/chapo-trap-house/movie-mindset-33-casino-feat-felix.json': PLAYERFM_JSON,
    'https://umbrella.svc.screencastify.com/api/umbrellaService/watch/sYVkZip3quLKhHw4Ybk8': SCREENCASTIFY_API,
    'https://www.zetland.dk/historie/sO9aq2MY-a81VP3BY-66e69': ZETLAND_PAGE,
    'https://www.camsoda.com/lizzhopf': CAMSODA_PAGE,
    'http://www.cultureunplugged.com/movie-data/cu-53662.json': CULTURE_API,
    'https://www.magellantv.com/watch/incas-the-new-story?type=v': MAGELLAN_PAGE,
    'https://www.9news.com.au/videos/national/fair-trading-pulls-dozens-of-toys-from-shelves/clqgc7dvj000y0jnvfism0w5m': NINENEWS_PAGE,
    'https://animemanga.popcorntv.it/guarda/food-wars-battaglie-culinarie-episodio-01/9183': POPCORNTV_PAGE,
}

REDIRECTS = {
    'https://uplynk.example.com/preplay/abc123': 'https://d1uplynk.example.com/preplay/abc123/index.m3u8?token=xyz',
    'https://cdn.example.com/hnhh.mp3': 'https://cdn.example.com/hnhh-final.mp3',
}

PREFIXES = {
    'https://content.api.news/v3/videos/brightcove/': SKYNEWS_API,
    'https://camsoda.com/api/v1/video/vtoken/': CAMSODA_API,
    'https://www.pearvideo.com/videoStatus.jsp': PEARVIDEO_STATUS,
    'http://apivideo.mocha.com.vn:8081/onMediaBackendBiz/mochavideo/getVideoDetail': MOCHA_API,
    'https://api.gotostage.com/contents?ids=': GOTOSTAGE_META,
    'https://api-registrations.logmeininc.com/registrations': GOTOSTAGE_REG,
    'https://api.gotostage.com/contents/60bb55548d434f21b9ce4f0e225c4895/asset': GOTOSTAGE_ASSET,
    'http://mas-e.cds1.yospace.com/mas/': REUTERS_MAS,
    'http://www.reuters.com/assets/iframe/yovideo?videoId=': REUTERS_PAGE,
    'https://beacon.tv/content/welcome-to-beacon': BEACON_PAGE,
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
        print('REQ:', repr(url), file=sys.stderr)
    if url in REDIRECTS:
        return FakeResponse('', REDIRECTS[url])
    if url in PAGES:
        return FakeResponse(PAGES[url], url)
    for prefix, text in PREFIXES.items():
        if url.startswith(prefix):
            return FakeResponse(text, url)
    if 'stream.mux.com' in url and url.endswith('.m3u8'):
        return FakeResponse(M3U8_MEDIA, url)
    if '.m3u8' in url:
        return FakeResponse(M3U8_MEDIA, url)
    if 'gs-master.m3u8' in url:
        return FakeResponse(M3U8_MASTER, url)
    if '.mpd' in url:
        return FakeResponse(MPD, url)
    if fatal:
        raise ExtractorError('no fixture: ' + url)
    return False


InfoExtractor._request_webpage = fake_request


class _Cookie:
    def __init__(self, value):
        self.value = value


def _fake_get_cookies(self, url):
    return {'tfo-session': _Cookie('sess123'), 'cnt-token': _Cookie('tok456')}


InfoExtractor._get_cookies = _fake_get_cookies


def dump(obj):
    return json.dumps(obj, indent=1, sort_keys=True, default=str, ensure_ascii=False)


def get_ie(cls):
    from yt_dlp.extractor.trunews import TruNewsIE
    from yt_dlp.extractor.skynewsau import SkyNewsAUIE
    from yt_dlp.extractor.tfo import TFOIE
    from yt_dlp.extractor.israelnationalnews import IsraelNationalNewsIE
    from yt_dlp.extractor.radiozet import RadioZetPodcastIE
    from yt_dlp.extractor.foxsports import FoxSportsIE
    from yt_dlp.extractor.projectveritas import ProjectVeritasIE
    from yt_dlp.extractor.amcnetworks import AMCNetworksIE
    from yt_dlp.extractor.cinetecamilano import CinetecaMilanoIE
    from yt_dlp.extractor.hotnewhiphop import HotNewHipHopIE
    from yt_dlp.extractor.mocha import MochaVideoIE
    from yt_dlp.extractor.gotostage import GoToStageIE
    from yt_dlp.extractor.reuters import ReutersIE
    from yt_dlp.extractor.beacon import BeaconTvIE
    from yt_dlp.extractor.ilpost import IlPostIE
    from yt_dlp.extractor.melonvod import MelonVODIE
    from yt_dlp.extractor.pearvideo import PearVideoIE
    from yt_dlp.extractor.bongacams import BongaCamsIE
    from yt_dlp.extractor.goodgame import GoodGameIE
    from yt_dlp.extractor.pyvideo import PyvideoIE
    from yt_dlp.extractor.berufetv import BerufeTVIE
    from yt_dlp.extractor.harpodeon import HarpodeonIE
    from yt_dlp.extractor.playerfm import PlayerFmIE
    from yt_dlp.extractor.screencastify import ScreencastifyIE
    from yt_dlp.extractor.zetland import ZetlandDKArticleIE
    from yt_dlp.extractor.camsoda import CamsodaIE
    from yt_dlp.extractor.cultureunplugged import CultureUnpluggedIE
    from yt_dlp.extractor.magellantv import MagellanTVIE
    from yt_dlp.extractor.ninenews import NineNewsIE
    from yt_dlp.extractor.popcorntv import PopcornTVIE
    return {
        'trunews': (TruNewsIE, 'https://www.trunews.com/stream/will-democrats-stage-a-circus-during-president-trump-s-state-of-the-union-speech'),
        'skynewsau': (SkyNewsAUIE, 'https://www.skynews.com.au/world-news/united-states/incredible-vision-shows-lava-overflowing-from-spains-la-palma-volcano/video/0f4c6243d6903502c01251f228b91a71'),
        'tfo': (TFOIE, 'http://www.tfo.org/en/universe/tfo-247/100463871/video-game-hackathon'),
        'israelnationalnews': (IsraelNationalNewsIE, 'https://www.israelnationalnews.com/news/354520'),
        'radiozet': (RadioZetPodcastIE, 'https://player.radiozet.pl/Podcasty/Nie-Ma-Za-Co/O-przedmiotach-szkolnych-ktore-przydaja-sie-w-zyciu'),
        'foxsports': (FoxSportsIE, 'https://www.foxsports.com/watch/play-612168c6700004b'),
        'projectveritas': (ProjectVeritasIE, 'https://www.projectveritas.com/news/exclusive-inside-the-new-york-and-new-jersey-hospitals-battling-coronavirus/'),
        'amcnetworks': (AMCNetworksIE, 'https://www.amc.com/shows/dark-winds/videos/dark-winds-a-look-at-season-3--1072027'),
        'cinetecamilano': (CinetecaMilanoIE, 'https://www.cinetecamilano.it/film/1942'),
        'hotnewhiphop': (HotNewHipHopIE, 'http://www.hotnewhiphop.com/freddie-gibbs-lay-it-down-song.1435540.html'),
        'mocha': (MochaVideoIE, 'http://video.mocha.com.vn/chuyen-meo-gia-su-tu-thong-diep-cuoc-song-v18694039'),
        'gotostage': (GoToStageIE, 'https://www.gotostage.com/channel/8901680603948959494/recording/60bb55548d434f21b9ce4f0e225c4895/watch'),
        'reuters': (ReutersIE, 'http://www.reuters.com/video/2016/05/20/san-francisco-police-chief-resigns?videoId=368575562'),
        'beacon': (BeaconTvIE, 'https://beacon.tv/content/welcome-to-beacon'),
        'ilpost': (IlPostIE, 'https://www.ilpost.it/episodes/1-avis-akvasas-ka/'),
        'melonvod': (MelonVODIE, 'http://vod.melon.com/video/detail2.htm?mvId=50158734'),
        'pearvideo': (PearVideoIE, 'http://www.pearvideo.com/video_1076290'),
        'bongacams': (BongaCamsIE, 'https://de.bongacams.net/claireashton'),
        'pearvideo_nofmt': (PearVideoIE, 'http://www.pearvideo.com/video_1076291'),
        'goodgame': (GoodGameIE, 'https://goodgame.ru/TGW#autoplay'),
        'pyvideo': (PyvideoIE, 'http://pyvideo.org/pycon-us-2013/become-a-logging-expert-in-30-minutes.html'),
        'berufetv': (BerufeTVIE, 'https://web.arbeitsagentur.de/berufetv/studienberufe/wirtschaftswissenschaften/wirtschaftswissenschaften-volkswirtschaft/film;filmId=DvKC3DUpMKvUZ_6fEnfg3u'),
        'harpodeon': (HarpodeonIE, 'https://www.harpodeon.com/video/The_Smoking_Out_of_Bella_Butts/268068288'),
        'playerfm': (PlayerFmIE, 'https://player.fm/series/chapo-trap-house/movie-mindset-33-casino-feat-felix'),
        'screencastify': (ScreencastifyIE, 'https://watch.screencastify.com/v/sYVkZip3quLKhHw4Ybk8'),
        'zetland': (ZetlandDKArticleIE, 'https://www.zetland.dk/historie/sO9aq2MY-a81VP3BY-66e69'),
        'camsoda': (CamsodaIE, 'https://www.camsoda.com/lizzhopf'),
        'cultureunplugged': (CultureUnpluggedIE, 'http://www.cultureunplugged.com/documentary/watch-online/play/53662/The-Next--Best-West'),
        'magellantv': (MagellanTVIE, 'https://www.magellantv.com/watch/incas-the-new-story?type=v'),
        'ninenews': (NineNewsIE, 'https://www.9news.com.au/videos/national/fair-trading-pulls-dozens-of-toys-from-shelves/clqgc7dvj000y0jnvfism0w5m'),
        'popcorntv': (PopcornTVIE, 'https://animemanga.popcorntv.it/guarda/food-wars-battaglie-culinarie-episodio-01/9183'),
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
