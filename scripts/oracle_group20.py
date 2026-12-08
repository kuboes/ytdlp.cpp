"""Oracle for the C++ group20 port: run Python yt-dlp's real extractors
on the same fixtures the C++ tests embed, and dump JSON.

Usage: python3 cpp/scripts/oracle_group20.py [case ...]
"""
import base64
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

# ---- Dacast ----
DACAST_INFO = {"contentInfo": {"title": "Adnexal mass characterisation",
                               "duration": 1234.5,
                               "thumbnailUrl": "https://universe-files.dacast.com/thumb123"}}
DACAST_ACCESS = {"hls": "https://cdn.example.com/dacast/index.m3u8"}
DACAST_ACCESS_AES = {"hls": "https://cdn.example.com/dacast/uspaes/index.m3u8"}
DACAST_PLAYER_JS = 'var USP_SIGNING_SECRET = "testsecret123";\n'
DACAST_PLAYLIST = {"contentInfo": {
    "title": "Archive Sermons",
    "features": {"playlist": {"contents": [
        {"id": "943bb1ab3c03695ba85330d92d6d226e-vod-1c6143e3-5a06-371d-8695-19b96ea49090",
         "title": "Sermon One"},
        {"id": "943bb1ab3c03695ba85330d92d6d226e-vod-348c5c84-b6af-4859-bb9d-1d01009c795b",
         "title": "Sermon Two"}]}}}}

# ---- DailyWire ----
DAILYWIRE_NEXTJS = """<html><head><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"episodeData": {"episode": {"id": "ckzsl50xnqpy30850in3v4bu7", "title": "1. Fauci", "description": "DW desc", "createdBy": {"firstName": "Caroline", "lastName": "Roberts"}, "duration": 1500.5, "isLive": false, "thumbnail": {"image": "https://daily-wire-production.imgix.net/ep.jpg"}, "show": {"id": "ckzplm0a097fn0826r2vc3j7h", "name": "China: The Enemy Within"}, "segments": [{"videoUrl": "https://cdn.example.com/dw/video.mp4"}, {"videoUrl": "https://cdn.example.com/dw/index.m3u8"}], "video": {"audio": "https://cdn.example.com/dw/audio.mp3"}}}}}}</script></head><body></body></html>"""
DAILYWIRE_PODCAST_NEXTJS = """<html><head><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"episode": {"id": "cl4f01d0w8pbe0a98ydd0cfn1", "title": "Get Ready for Recession | 6.15.22", "description": "Podcast desc", "duration": 900.117667, "thumbnail": "https://daily-wire-production.imgix.net/pod.jpg", "audioMuxPlaybackId": "AbCdEfGh12345678"}}}}</script></head><body></body></html>"""

# ---- DctpTv ----
DCTP_VERSION = {"version_name": "v1"}
DCTP_SLUG = {"object_id": 12345}
DCTP_MEDIA = {"uuid": "95eaa4f33dad413aa17b4ee613cccc6c", "title": "Videoinstallation fuer eine Kaufhausfassade",
              "subtitle": "Kurzfilm subtitle", "description": "Kurzfilm",
              "created": "2011-04-07T10:00:00Z", "duration_in_ms": 71240, "is_wide": False,
              "images": [{"url": "https://cdn.example.com/dctp/thumb.jpg", "width": 640, "height": 360}]}

# ---- DVTV ----
DVTV_JSON = {"mediaid": "dc0768de855511e49e4b0025900fea04", "title": "Vondra o Ceskem stoleti",
             "description": "DVTV desc", "image": "https://cdn.example.com/dvtv/thumb.jpg",
             "duration": 1484,
             "tracks": {"hls": [{"src": "https://cdn.example.com/dvtv/index.m3u8",
                                  "type": "application/vnd.apple.mpegurl"}],
                        "http": [{"src": "https://cdn.example.com/dvtv/video.mp4",
                                  "type": "video/mp4", "label": "720p"}]}}
DVTV_PAGE = ('<html><head><meta property="article:published_time" content="2014-12-17T10:00:00Z">'
             '<meta property="twitter:title" content="DVTV title"></head><body>'
             '<script>BBXPlayer.setup(' + json.dumps(DVTV_JSON) + ');</script></body></html>')
DVTV_PLAYLIST_PAGE = ('<html><head><meta property="article:published_time" content="2014-12-16T10:00:00Z">'
                      '<meta property="twitter:title" content="DVTV playlist"></head><body>'
                      '<script>playlist.push(' + json.dumps(DVTV_JSON) + ');</script>'
                      '<script>playlist.push(' + json.dumps(dict(DVTV_JSON, mediaid="b0b40906854d11e4bdad0025900fea04", title="Second video")) + ');</script></body></html>')

# ---- DW ----
DW_PAGE = """<html><head><meta property="og:description" content="DW desc"></head><body>
<form><input type="hidden" name="media_title" value="Intelligent light">
<input type="hidden" name="media_id" value="19112290">
<input type="hidden" name="file_name" value="https://cdn.example.com/dw/video.mp4">
<input type="hidden" name="preview_image" value="https://cdn.example.com/dw/thumb.jpg">
<input type="hidden" name="file_duration" value="300">
<input type="hidden" name="display_date" value="2016-06-05">
</form></body></html>"""
DW_PAGE_SMIL = """<html><head></head><body>
<form><input type="hidden" name="media_title" value="SMIL video">
<input type="hidden" name="media_id" value="19111941">
<input type="hidden" name="display_date" value="2016-03-11">
</form></body></html>"""
DW_SMIL = """<?xml version="1.0" encoding="UTF-8"?>
<smil><head><meta base="http://tv-download.dw.de/dwtv_video/flv/"/></head>
<body><switch>
<video src="http://cdn.example.com/dw/video.mp4" system-bitrate="1500"/>
</switch></body></smil>"""
DW_ARTICLE_PAGE = """<html><body><form>
<input type="hidden" name="media_id" value="19105868">
</form>
<a href="http://www.dw.com/en/worldlink/av-19105868" class="overlayLink">watch</a>
</body></html>"""

# ---- Damtomo ----
DAMTOMO_PAGE = """<html><body>
<div id="public_comment"><p>Damtomo description here</p></div>
<a href="https://www.clubdam.com/app/damtomo/member/info/Profile.do?damtomoId=ODk5NTQwMzQ">member</a>
<p class="user_name">Ｋドロンさん</p>
<p class="song_title">Get Wild</p>
<p class="song_artist">TM NETWORK(TMN)</p>
<p class="date">2020/12/26</p>
<p class="audience">123人</p>
<p class="nice">45</p>
</body></html>"""
DAMTOMO_XML = """<?xml version="1.0" encoding="Shift_JIS"?>
<response xmlns:d="https://www.clubdam.com/app/damtomo/karaokeMovie/GetStreamingDkmUrlXML">
<d:streamingUrl>https://cdn.example.com/damtomo/index.m3u8</d:streamingUrl>
</response>"""
DAMTOMO_RECORD_PAGE = DAMTOMO_PAGE.replace('Get Wild', 'イカSUMMER [良音]').replace('Ｋドロンさん', 'ＮＡＮＡさん').replace(
    'TM NETWORK(TMN)', 'ORANGE RANGE').replace('2020/12/26', '2021/07/21').replace('123人', '4人').replace('45', '1')
DAMTOMO_RECORD_XML = DAMTOMO_XML.replace(
    'karaokeMovie/GetStreamingDkmUrlXML', 'karaokePost/GetStreamingKrkUrlXML')

# ---- Digiview ----
DIGIVIEW_JSON = {"videoId": "aqz-KE-bpKQ", "debut": 5, "fin": 10,
                 "description": "<p>Digiview desc</p>", "titre": "Big Buck Bunny",
                 "vignette": "https://i.ytimg.com/vi/aqz-KE-bpKQ/hqdefault.jpg", "vues": 123456}

# ---- Daum ----
DAUM_PLAYLIST_JSON = {"clip_list": [{"vid": "clipvid1"}, {"vid": "clipvid2"}],
                      "playlist_bean": {"name": "Woorissica Official"}, "has_more": False}
DAUM_USER_JSON = {"clip_list": [{"vid": "clipvid3"}],
                  "potInfo": {"name": "My Little Television"}, "has_more": False}

# ---- DrTuber ----
DRTUBER_PAGE = """<html><head><title>hot perky blonde naked golf @ DrTuber</title>
<meta name="rating" content="RTA-5042-1996-1400-1577-RTA"></head><body>
<h1 class="title">hot perky blonde naked golf</h1>
<video poster="https://cdn.example.com/drtuber/thumb.jpg"></video>
<span class="rate_likes">1,234</span><span id="rate_dislikes">56</span>
<span id="comments_count">78</span>
<div class="categories_list"><a title="Babe">Babe</a><a title="Blonde">Blonde</a></div>
</body></html>"""
DRTUBER_CONFIG = {"files": {"hq": "https://cdn.example.com/drtuber/hq.mp4",
                            "lq": "https://cdn.example.com/drtuber/lq.mp4"},
                  "duration": 600, "duration_format": "10:00"}

# ---- Dropbox ----
def _b64(s):
    return base64.b64encode(s.encode('utf-8')).decode('ascii')

DROPBOX_PART1 = ('x\nQhttps://cdn.example.com/dropbox/index.m3u8\n'
                 'anonymous:\tanonymous\n'
                 'https://www.dropbox.com/temp_thumb_from_token/abc123?x=1')
DROPBOX_PAGE = ('<html><body><script>'
                'registerStreamedPrefetch("AAAA", "' + _b64(DROPBOX_PART1) + '");'
                '</script></body></html>')

# ---- Dumpert ----
DUMPERT_JSON = {"items": [{"title": "Ik heb nieuws voor je", "description": "Niet schrikken hoor",
                           "media": [{"mediatype": "VIDEO", "duration": 9,
                                      "variants": [{"uri": "https://cdn.example.com/dumpert/index.m3u8", "version": "720p"},
                                                   {"uri": "https://cdn.example.com/dumpert/mobile.mp4", "version": "mobile"}]}],
                           "stills": {"thumb": "https://cdn.example.com/dumpert/thumb.jpg",
                                      "thumb-medium": "https://cdn.example.com/dumpert/thumb-m.jpg",
                                      "still": "https://cdn.example.com/dumpert/still.jpg"},
                           "stats": {"kudos_total": 42, "views_total": 1000}}]}

# ---- DRTV ----
DRTV_ITEM = {"path": "/drtv/se/frank-and-kastaniegaarden_71769",
             "customId": "urn:dr:mu:programcard:00951930010",
             "title": "Frank & Kastaniegaarden", "contextualTitle": "Frank & Kastaniegaarden",
             "description": "DRTV desc",
             "images": {"wallpaper": "https://cdn.example.com/drtv/thumb.jpg"},
             "customFields": {"AvailableFrom": "2019-01-03T10:00:00Z"},
             "duration": 2577,
             "season": {"show": {"title": "Frank & Kastaniegaarden"},
                        "title": "Frank & Kastaniegaarden", "seasonNumber": 2019,
                        "path": "/drtv/saeson/frank-and-kastaniegaarden_9008", "seasonId": "67125"},
             "episodeName": "Frank & Kastaniegaarden", "episodeNumber": 1, "releaseYear": 2019}
DRTV_PAGE = ('<html><body><script>window.__data = ' +
             json.dumps({"cache": {"page": {"p1": {"entries": [{"item": DRTV_ITEM}]}}}}) +
             ';</script></body></html>')
DRTV_PAGE_NODATA = '<html><body>No data here</body></html>'
DRTV_TOKEN = {"some": {"type": "UserAccount", "value": "drtoken123"}}
DRTV_STREAMS = {"s1": {"url": "https://cdn.example.com/drtv/index.m3u8", "format": "HLS",
                       "accessService": "StandardVideo",
                       "subtitles": [{"language": "DanishLanguageSubtitles",
                                      "link": "https://cdn.example.com/drtv/da.vtt",
                                      "format": "text/vtt"}]}}
DRTV_CHANNEL = {"Title": "DR1", "PrimaryImageUri": "https://cdn.example.com/drtv/dr1.jpg",
                "StreamingServers": [{"Server": "https://cdn.example.com/drtv",
                                      "LinkType": "HLS",
                                      "Qualities": [{"Streams": [{"Stream": "live/dr1.m3u8"}]}]}]}
DRTV_SEASON = {"entries": [{"item": {
    "title": "Frank & Kastaniegaarden", "contextualTitle": "Season 2008", "seasonNumber": 2008,
    "episodes": {"items": [
        {"path": "/se/ep1_1", "title": "Episode 1", "contextualTitle": "Ep 1",
         "episodeName": "Episode 1", "shortDescription": "Ep desc", "episodeNumber": 1},
        {"path": "/se/ep2_2", "title": "Episode 2", "contextualTitle": "Ep 2",
         "episodeName": "Episode 2", "shortDescription": "Ep 2 desc", "episodeNumber": 2}]}}}]}
DRTV_SERIES = {"entries": [{"item": {
    "title": "Frank & Kastaniegaarden", "contextualTitle": "",
    "show": {"seasons": {"items": [
        {"path": "/saeson/frank-and-kastaniegaarden_9008", "title": "Season 2008",
         "contextualTitle": "Season 2008"},
        {"path": "/saeson/frank-and-kastaniegaarden_8761", "title": "Season 2009",
         "contextualTitle": "Season 2009"}]}}}}]}

# ---- DLF ----
def dlf_button(audio_id, src, title, duration, image, producer, series, channel, path):
    return ('<button alt="Anh\u00f6ren" data-audio-diraid="%s" data-audio-download-src="%s" '
            'data-audiotitle="%s" data-audioduration="%s" data-audioimage="%s" '
            'data-audio-producer="%s" data-audio-series="%s" data-audio-origin-site-name="%s" '
            'data-audio-download-tracking-path="%s">play</button>') % (
                audio_id, src, title, duration, image, producer, series, channel, path)

DLF_PAGE = ('<html><body>' + dlf_button(
    'd9cc1856', 'https://cdn.example.com/dlf/audio.mp3', 'Russische Athleten kehren zurueck',
    '291', 'https://assets.deutschlandfunk.de/thumb.jpg', 'Deutschlandfunk',
    'Kommentare und Themen der Woche', 'deutschlandfunk',
    'https://www.deutschlandfunk.de/russische-athleten-100.html') + '</body></html>')
DLF_PAGE_HLS = ('<html><body>' + dlf_button(
    '03a3eb19', 'https://cdn.example.com/dlf/index.m3u8', 'Tanz der Saiteninstrumente',
    '3298', 'https://assets.deutschlandfunk.de/thumb2.jpg', 'Deutschlandfunk',
    'On Stage', 'deutschlandfunk',
    'https://www.deutschlandfunk.de/tanz-100.html') + '</body></html>')
DLF_CORPUS_PAGE = ('<html><head><meta name="description" content="Corpus desc">'
                   '<meta property="og:title" content="Meinung - Kommentare und Themen der Woche">'
                   '</head><body>' +
                   dlf_button('1fc5d64a', 'https://cdn.example.com/dlf/a1.mp3', 'First audio',
                              '252', 'https://cdn.example.com/dlf/t1.jpg', 'Deutschlandfunk',
                              'Sport', 'deutschlandfunk', 'https://example.com/a1') +
                   dlf_button('2ada145f', 'https://cdn.example.com/dlf/a2.mp3', 'Second audio',
                              '336', 'https://cdn.example.com/dlf/t2.jpg', 'Deutschlandfunk',
                              'Sport', 'deutschlandfunk-nova', 'https://example.com/a2') +
                   '</body></html>')

# ---- Disney ----
DISNEY_VIDEO = {"id": "545ed1857afee5a0ec239977", "title": "Moana - Trailer",
                "description": "A fun adventure for the entire Family!",
                "thumb": "https://cdn.example.com/disney/thumb.jpg",
                "duration_sec": 120, "publish_date": "2017-01-12",
                "flavors": [{"format": "mp4", "url": "https://cdn.example.com/disney/video.mp4",
                             "bitrate": 2500, "width": 1280, "height": 720},
                            {"format": "applehttp", "url": "https://cdn.example.com/disney/index.m3u8",
                             "bitrate": 99999, "width": 0, "height": 0}],
                "captions": [{"url": "https://cdn.example.com/disney/en.vtt", "format": "webvtt",
                              "language": "en"}]}
DISNEY_EMBED_PAGE = ('<html><body><script>Disney.EmbedVideo = ' +
                     json.dumps({"video": DISNEY_VIDEO}) + ';</script></body></html>')
DISNEY_GRILL_PAGE = ('<html><body><script>Grill.burger = ' +
                     json.dumps({"stack": [{"type": "video", "data": [dict(
                         DISNEY_VIDEO, title="Moana - " + '" + "' + " Trailer")]}]}) .replace(
                             '\\" + \\"', '" + "') +
                     ' : null;</script></body></html>')

PAGES = {
    'https://www.dailywire.com/episode/1-fauci': DAILYWIRE_NEXTJS,
    'https://www.dailywire.com/podcasts/morning-wire/get-ready-for-recession-6-15-22': DAILYWIRE_PODCAST_NEXTJS,
    'https://www.dr.dk/tv/se/boern/ultra/klassen-ultra/klassen-darlig-taber-10': DRTV_PAGE,
    'https://www.dr.dk/tv/se/frank-and-kastaniegaarden_71769': DRTV_PAGE,
    'https://www.dr.dk/drtv/se/frank-and-kastaniegaarden_71769': DRTV_PAGE,
    'https://www.dr.dk/drtv/se/nodata_71769': DRTV_PAGE_NODATA,
}


class FakeResponse:
    def __init__(self, text, url):
        self._io = io.BytesIO(text.encode('utf-8') if isinstance(text, str) else text)
        self.headers = {}
        self.url = url

    def read(self, n=-1):
        return self._io.read(n)

    def close(self):
        pass

    def geturl(self):
        return self.url


def _j(obj):
    return json.dumps(obj, ensure_ascii=False)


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
    url = url.split('#', 1)[0]
    body = ''
    if isinstance(data, (bytes, bytearray)):
        body = data.decode('utf-8', 'replace')
    elif isinstance(data, str):
        body = data
    if url.startswith('https://playback.dacast.com/content/info'):
        if 'contentId=943bb1ab3c03695ba85330d92d6d226e-playlist-b632eb053cac17a9c9a02bcfc827f2d8' in url:
            return FakeResponse(_j(DACAST_PLAYLIST), url)
        return FakeResponse(_j(DACAST_INFO), url)
    if url.startswith('https://playback.dacast.com/content/access'):
        if 'uspaes' in url or '348c5c84' in url:
            return FakeResponse(_j(DACAST_ACCESS_AES), url)
        return FakeResponse(_j(DACAST_ACCESS), url)
    if url.startswith('https://player.dacast.com/js/player.js'):
        return FakeResponse(DACAST_PLAYER_JS, url)
    if url.startswith('http://dctp-ivms2-restapi.s3.amazonaws.com/version.json'):
        return FakeResponse(_j(DCTP_VERSION), url)
    if url.startswith('http://dctp-ivms2-restapi.s3.amazonaws.com/v1/restapi/slugs/'):
        return FakeResponse(_j(DCTP_SLUG), url)
    if url.startswith('http://dctp-ivms2-restapi.s3.amazonaws.com/v1/restapi/media/'):
        return FakeResponse(_j(DCTP_MEDIA), url)
    if url.startswith('http://video.aktualne.cz/dvtv/vondra'):
        return FakeResponse(DVTV_PAGE, url)
    if url.startswith('http://video.aktualne.cz/dvtv/dvtv-16-12-2014'):
        return FakeResponse(DVTV_PLAYLIST_PAGE, url)
    if url.startswith('http://www.dw.com/en/intelligent-light/av-19112290'):
        return FakeResponse(DW_PAGE, url)
    if url.startswith('http://www.dw.com/en/worldlink-my-business/av-19111941'):
        return FakeResponse(DW_PAGE_SMIL, url)
    if url.startswith('http://www.dw.com/smil/v-19111941'):
        return FakeResponse(DW_SMIL, url)
    if url.startswith('http://www.dw.com/en/no-hope-limited-options-for-refugees-in-idomeni/a-19111009'):
        return FakeResponse(DW_ARTICLE_PAGE, url)
    if url.startswith('https://www.clubdam.com/app/damtomo/karaokeMovie/StreamingDkm.do'):
        return FakeResponse(DAMTOMO_PAGE, url)
    if url.startswith('https://www.clubdam.com/app/damtomo/karaokeMovie/GetStreamingDkmUrlXML.do'):
        return FakeResponse(DAMTOMO_XML, url)
    if url.startswith('https://www.clubdam.com/app/damtomo/karaokePost/StreamingKrk.do'):
        return FakeResponse(DAMTOMO_RECORD_PAGE, url)
    if url.startswith('https://www.clubdam.com/app/damtomo/karaokePost/GetStreamingKrkUrlXML.do'):
        return FakeResponse(DAMTOMO_RECORD_XML, url)
    if url.startswith('https://ladigitale.dev/digiview/inc/recuperer_video.php'):
        return FakeResponse(_j(DIGIVIEW_JSON), url)
    if url.startswith('http://tvpot.daum.net/mypot/json/GetClipInfo.do'):
        if 'playlistid=6213966' in url:
            return FakeResponse(_j(DAUM_PLAYLIST_JSON), url)
        return FakeResponse(_j(DAUM_USER_JSON), url)
    if url.startswith('http://www.drtuber.com/video/1740434'):
        return FakeResponse(DRTUBER_PAGE, url)
    if url.startswith('http://www.drtuber.com/player_config_json/'):
        return FakeResponse(_j(DRTUBER_CONFIG), url)
    if url.startswith('https://www.dropbox.com/s/nelirfsxnmcfbfh/'):
        return FakeResponse(DROPBOX_PAGE, url)
    if url.startswith('http://api-live.dumpert.nl/mobile_api/json/info/6646981_951bc60f'):
        return FakeResponse(_j(DUMPERT_JSON), url)
    if url.startswith('https://isl.dr-massive.com/api/authorization/anonymous-sso'):
        return FakeResponse(_j(DRTV_TOKEN), url)
    if url.startswith('https://production-cdn.dr-massive.com/api/items/71769'):
        return FakeResponse(_j(DRTV_ITEM), url)
    if url.startswith('https://production.dr-massive.com/api/account/items/71769/videos'):
        return FakeResponse(_j(DRTV_STREAMS), url)
    if url.startswith('https://www.dr.dk/mu-online/api/1.0/channel/dr1'):
        return FakeResponse(_j(DRTV_CHANNEL), url)
    if url.startswith('https://production-cdn.dr-massive.com/api/page'):
        if 'path=/saeson/frank-and-kastaniegaarden_9008' in url:
            return FakeResponse(_j(DRTV_SEASON), url)
        return FakeResponse(_j(DRTV_SERIES), url)
    if url.startswith('https://www.deutschlandfunk.de/russische-athleten-kehren-zurueck'):
        return FakeResponse(DLF_PAGE, url)
    if url.startswith('https://www.deutschlandfunk.de/tanz-der-saiteninstrumente'):
        return FakeResponse(DLF_PAGE_HLS, url)
    if url.startswith('https://www.deutschlandfunk.de/kommentare-und-themen-der-woche-100.html'):
        return FakeResponse(DLF_CORPUS_PAGE, url)
    if url.startswith('http://video.disney.com/embed/545ed1857afee5a0ec239977'):
        return FakeResponse(DISNEY_EMBED_PAGE, url)
    if url.startswith('http://www.starwars.com/video/rogue-one-a-star-wars-story-intro-featurette'):
        return FakeResponse(DISNEY_GRILL_PAGE, url)
    if url.startswith('https://cdn.example.com/dacast/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/dacast/uspaes/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/dw/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/dvtv/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/damtomo/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/dumpert/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/drtv/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/dlf/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/disney/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.endswith('.mp4'):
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
    if isinstance(obj, PagedList):
        return [materialize(x) for x in obj]
    if isinstance(obj, types.GeneratorType):
        return [materialize(x) for x in obj]
    if isinstance(obj, dict):
        return {k: materialize(v) for k, v in obj.items()}
    if isinstance(obj, (list, tuple)):
        return [materialize(x) for x in obj]
    return obj


def dump(obj):
    return json.dumps(materialize(obj), indent=1, sort_keys=True,
                      ensure_ascii=False, default=str)


def get_ie(cls):
    from yt_dlp.extractor.dacast import DacastVODIE, DacastPlaylistIE
    from yt_dlp.extractor.dailywire import DailyWireIE, DailyWirePodcastIE
    from yt_dlp.extractor.dctp import DctpTvIE
    from yt_dlp.extractor.dvtv import DVTVIE
    from yt_dlp.extractor.dw import DWIE, DWArticleIE
    from yt_dlp.extractor.damtomo import DamtomoVideoIE, DamtomoRecordIE
    from yt_dlp.extractor.digiview import DigiviewIE
    from yt_dlp.extractor.daum import DaumIE, DaumClipIE, DaumPlaylistIE, DaumUserIE
    from yt_dlp.extractor.drtuber import DrTuberIE
    from yt_dlp.extractor.dropbox import DropboxIE
    from yt_dlp.extractor.dumpert import DumpertIE
    from yt_dlp.extractor.drtv import DRTVIE, DRTVLiveIE, DRTVSeasonIE, DRTVSeriesIE
    from yt_dlp.extractor.dlf import DLFIE, DLFCorpusIE
    from yt_dlp.extractor.disney import DisneyIE
    return {
        'dacast_vod': (DacastVODIE, 'https://iframe.dacast.com/vod/acae82153ef4d7a7344ae4eaa86af534/1c6143e3-5a06-371d-8695-19b96ea49090'),
        'dacast_vod_aes': (DacastVODIE, 'https://iframe.dacast.com/vod/f9823fc6-faba-b98f-0d00-4a7b50a58c5b/348c5c84-b6af-4859-bb9d-1d01009c795b'),
        'dacast_playlist': (DacastPlaylistIE, 'https://iframe.dacast.com/playlist/943bb1ab3c03695ba85330d92d6d226e/b632eb053cac17a9c9a02bcfc827f2d8'),
        'dailywire_episode': (DailyWireIE, 'https://www.dailywire.com/episode/1-fauci'),
        'dailywire_podcast': (DailyWirePodcastIE, 'https://www.dailywire.com/podcasts/morning-wire/get-ready-for-recession-6-15-22'),
        'dctptv': (DctpTvIE, 'http://www.dctp.tv/filme/videoinstallation-fuer-eine-kaufhausfassade/'),
        'dvtv': (DVTVIE, 'http://video.aktualne.cz/dvtv/vondra-o-ceskem-stoleti-pri-pohledu-na-havla-mi-bylo-trapne/r~e5efe9ca855511e4833a0025900fea04/'),
        'dvtv_playlist': (DVTVIE, 'http://video.aktualne.cz/dvtv/dvtv-16-12-2014-utok-talibanu-boj-o-kliniku-uprchlici/r~973eb3bc854e11e498be002590604f2e/'),
        'dw': (DWIE, 'http://www.dw.com/en/intelligent-light/av-19112290'),
        'dw_smil': (DWIE, 'http://www.dw.com/en/worldlink-my-business/av-19111941'),
        'dw_article': (DWArticleIE, 'http://www.dw.com/en/no-hope-limited-options-for-refugees-in-idomeni/a-19111009'),
        'damtomo_video': (DamtomoVideoIE, 'https://www.clubdam.com/app/damtomo/karaokeMovie/StreamingDkm.do?karaokeMovieId=2414316'),
        'damtomo_record': (DamtomoRecordIE, 'https://www.clubdam.com/app/damtomo/karaokePost/StreamingKrk.do?karaokeContributeId=27376862'),
        'digiview': (DigiviewIE, 'https://ladigitale.dev/digiview/#/v/67a8e50aee2ec'),
        'daum': (DaumIE, 'http://tvpot.daum.net/v/vab4dyeDBysyBssyukBUjBz'),
        'daum_clip': (DaumClipIE, 'http://tvpot.daum.net/clip/ClipView.do?clipid=52554690'),
        'daum_playlist': (DaumPlaylistIE, 'http://tvpot.daum.net/mypot/View.do?playlistid=6213966&clipid=73806844'),
        'daum_user': (DaumUserIE, 'http://tvpot.daum.net/mypot/View.do?ownerid=o2scDLIVbHc0'),
        'daum_user_playlist': (DaumUserIE, 'http://tvpot.daum.net/mypot/View.do?ownerid=o2scDLIVbHc0&playlistid=6196631'),
        'drtuber': (DrTuberIE, 'http://www.drtuber.com/video/1740434/hot-perky-blonde-naked-golf'),
        'dropbox': (DropboxIE, 'https://www.dropbox.com/s/nelirfsxnmcfbfh/youtube-dl%20test%20video%20%27%C3%A4%22BaW_jenozKc.mp4?dl=0'),
        'dumpert': (DumpertIE, 'https://www.dumpert.nl/item/6646981_951bc60f'),
        'drtv': (DRTVIE, 'https://www.dr.dk/drtv/se/frank-and-kastaniegaarden_71769'),
        'drtv_backup': (DRTVIE, 'https://www.dr.dk/drtv/se/nodata_71769'),
        'drtv_live': (DRTVLiveIE, 'https://www.dr.dk/tv/live/dr1'),
        'drtv_season': (DRTVSeasonIE, 'https://www.dr.dk/drtv/saeson/frank-and-kastaniegaarden_9008'),
        'drtv_series': (DRTVSeriesIE, 'https://www.dr.dk/drtv/serie/frank-and-kastaniegaarden_6954'),
        'dlf': (DLFIE, 'https://www.deutschlandfunk.de/russische-athleten-kehren-zurueck-auf-die-sportbuehne-ein-gefaehrlicher-tueroeffner-dlf-d9cc1856-100.html'),
        'dlf_hls': (DLFIE, 'https://www.deutschlandfunk.de/tanz-der-saiteninstrumente-das-wild-strings-trio-aus-slowenien-dlf-03a3eb19-100.html'),
        'dlf_corpus': (DLFCorpusIE, 'https://www.deutschlandfunk.de/kommentare-und-themen-der-woche-100.html'),
        'disney_embed': (DisneyIE, 'http://video.disney.com/watch/moana-trailer-545ed1857afee5a0ec239977'),
        'disney_grill': (DisneyIE, 'http://www.starwars.com/video/rogue-one-a-star-wars-story-intro-featurette'),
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
