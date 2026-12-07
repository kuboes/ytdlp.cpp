"""Oracle for the C++ group11 port: run Python yt-dlp's real extractors
on the same fixtures the C++ tests embed, and dump JSON.

Usage: python3 cpp/scripts/oracle_group11.py [case ...]
"""
import io
import json
import os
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

EUSCREEN_ARGS = "screenid=123&foo=bar"
EUSCREEN_INFO = """setVideo({"sources": [{"src": "https://cdn.example.com/eu.mp4"}], "screenshot": "https://cdn.example.com/eu.jpg"})($end$)put
setData({"originalTitle": "L'effondrement du stade du Heysel", "title": "Collapse of the Heysel Stadium", "duration": "5:18", "summaryOriginal": "Orig summary", "summaryEnglish": "English summary", "series": "JA2 DERNIERE", "episodeNumber": "-", "provider": "INA /  France", "screenshot": "https://cdn.example.com/eu-meta.jpg"})($end$)"""

UKCOLUMN_PAGE = """<html><head><meta property="og:title" content="UK Column News - 28th April 2021"/></head><body>
<iframe src="/media/oembed?url=https%3A%2F%2Fwww.youtube.com%2Fwatch%3Fv%3DFzbnb9t7XAw"></iframe>
</body></html>"""
UKCOLUMN_OEMBED = """<html><body><iframe src="https://www.youtube.com/embed/Fzbnb9t7XAw"></iframe></body></html>"""

LOS_PAGE = """<html><head><title>Planet Earth</title></head><body>
<div id="programme-details"><h2>Planet Earth</h2><span class="broadcast-date">26 November 2006</span><span class="prog-running-time">1:00:00</span></div>
<video src="https://stream.learningonscreen.ac.uk/planet.mp4"></video>
</body></html>"""

JSTREAM_JSONP = """metaDataResult({"movie": {"title": "Test JStream Video", "duration": 672, "thumbnail_url": "https://cdn.example.com/js.jpg", "movie_list_hls": [{"text": "auto_hd", "url": "auto_hd.m3u8"}, {"text": "sd", "url": "sd.m3u8"}]}})"""

LAXARXA_API = """{"ContentUrl": "6339612436112", "Title": "Resum | UA Horta"}"""

PORNFLIP_PAGE = """<html><head><meta property="og:image" content="https://cdn.example.com/pf.jpg"/></head><body>
<p>&p[summary]=Flip description here &p</p>
<script>"duration": "7:56", "interactionCount": "12345", "uploadDate": "2021-04-08T00:00:00Z",</script>
<a id="mediaPlayerTitleLink" href="#">Flip Title Here</a>
<span class="title-chanel"><a href="#">Brazzers</a></span>
<button class="btn btn-up-rating"><i></i><span> 42 <</span></button>
<button class="btn btn-down-rating"><i></i><span> 7 <</span></button>
<script>"https://cdn.example.com/userscontent.net/dash/123/manifest.mpd"</script>
</body></html>"""

PERFORM_BOOTSTRAP = """{"config": {"dataSource": {"sourceItems": [{"videos": [{"uuid": "xgrwobuzumes1lwjxtcdpwgxd", "title": "Liga MX Title", "description": "Perform desc", "poster": "https://cdn.example.com/pf.jpg", "duration": 120, "publishedTime": 1511533477000}]}]}}}"""
PERFORM_VOD = """{"videos": {"video": [{"media": {"hls": {"url": "https://cdn.example.com/perf.m3u8"}, "content": [{"url": "https://cdn.example.com/perf-720.mp4", "bitrate": "2500", "width": 1280, "height": 720, "fileSize": 123456, "type": "h264", "videoFrameRate": 25, "videoRate": "2000", "audioRate": "128"}]}}]}}"""

CRAFTSY_PAGE = """<html><head>
<meta property="og:title" content="The Midnight Quilt Show Season 5"/>
<meta property="og:description" content="Craftsy class description"/>
</head><body>
<div class="class-video-player" wire:snapshot='{"data": {"userHasAccess": true, "accountId": "12345", "lessons": {"s1": [{"video": {"video_id": "111", "title": "Lesson One"}, "title": "Lesson One"}, {"video": {"video_id": "222", "title": "Lesson Two"}, "title": "Lesson Two"}]}}}'><video-js data-video-id="111" data-account="12345"></video-js></div>
</body></html>"""

FOLKETINGET_PAGE = """<html><head><meta property="og:title" content="Folketinget Title"/></head><body>
<div class="video-item-agenda">Folketinget description here <</div>
<embed src="http://ft.arkena.tv/flash/ftplayer.swf?xml=https%3A%2F%2Fcdn.example.com%2Ffolk.xml&amp;foo=1"/>
</body></html>"""
FOLKETINGET_XML = """<root><date>2014-11-20T12:30:00Z</date><duration>3960</duration><width>768</width><height>432</height><views>123</views><streams><stream bitrate="928000"><url>https://cdn.example.com/folk-928.mp4</url></stream><stream bitrate="512000"><url>https://cdn.example.com/folk-512.mp4</url></stream></streams></root>"""

INTERNAZIONALE_PAGE = """<html><head>
<meta property="og:image" content="https://cdn.example.com/int.jpg"/>
<meta property="og:description" content="Internazionale description"/>
<meta property="article:published_time" content="2015-02-19T12:00:00+01:00"/>
</head><body>
<div data-video-title="Richard Linklater racconta una scena di Boyhood" data-job-id="265968" data-video-path="2015/02/19" data-video-available_abroad="1"></div>
</body></html>"""

DEUXM_API = """{"response": {"News": {"titre": "Grand Angle Title", "url": "https://cdn.example.com/2m.mp4", "description": "2M description", "image": "https://cdn.example.com/2m.jpg"}}}"""
DEUXM_NEWS_API = """{"response": {"article": [{"id": "635c5d1233b83834e35b282e", "title": "Kan Ya Mkan Title", "image": ["https://cdn.example.com/2m-news.mp4"], "content": "2M news content", "cover": "https://cdn.example.com/2m-news.jpg"}]}}"""

FRANCAIS_PAGE = """<html><head><title>FrancaisFacile Title</title>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "LD Title", "description": "LD description here", "uploadDate": "2025-03-05T10:00:00Z", "thumbnailUrl": "https://cdn.example.com/ff.jpg"}</script>
</head><body>
<script data-media-id="x" type="application/json">{"mediaId": "WBMZ58952-FLE-FR-20250305", "title": "JSON Title", "sources": [{"url": "https://cdn.example.com/ff.mp3", "duration": 103.15}]}</script>
</body></html>"""

NTS_PAGE = """<html><body><script>
window._REACT_STATE_ = {"episode": {"audio_sources": [{"url": "https://cdn.example.com/nts.mp3"}], "name": "NTS Episode Title", "description": "NTS description", "genres": [{"value": "Deep House"}, {"value": "Jazz"}], "broadcast": "2024-04-02T00:00:00Z", "updated": "2024-04-08T00:00:00Z"}};
</script></body></html>"""

SNAPCHAT_PAGE = """<html><body><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"spotlightFeed": {"spotlightStories": [{"story": {"storyId": {"value": "W7_EDlXWTBiXAEEniNoMPwAAYYWtidGhudGZpAX1TKn0JAX1TKnXJAAAAAA"}}, "metadata": {"videoMetadata": {"name": "Views", "description": "Snap desc", "uploadDateMs": 1637777831369, "viewCount": 100, "shareCount": 5, "contentUrl": "https://cdn.example.com/snap.mp4", "width": 720, "height": 1280, "durationMs": 4665, "thumbnailUrl": "https://cdn.example.com/snap.jpg", "creator": {"personCreator": {"username": "shreypatel57", "url": "https://www.snapchat.com/add/shreypatel57"}}}, "description": "Snap desc 2", "hashtags": ["#dramaspotlight"], "engagementStats": {"viewCount": 101, "shareCount": 6}}}]}}}}</script></body></html>"""

STARTREK_PAGE = '<html><body><script id="__NEXT_DATA__" type="application/json">' + json.dumps({"props": {"pageProps": {"video": {"data": {"title": [{"text": "Official Trailer | Star Trek"}], "subhead": [{"text": "Alt subhead"}], "category": {"data": {"category_name": "trailers"}}, "slices": [{"primary": {"content": [{"text": "Startrek description here"}]}}], "published": "2023-07-22T10:00:00Z", "series_and_movies": [{"series_or_movie": {"slug": "star-trek-lower-decks"}}], "poster_frame": {"url": "https://cdn.example.com/st.jpg?x=1"}, "legacy_video_url": "https://cdn.example.com/st.mp4", "legacy_subtitle_file": "https://cdn.example.com/st-en.vtt"}}, "queried": {"header": {"tab3": {"slices": [{"items": [{"link": {"slug": "star-trek-lower-decks"}, "link_copy": "Star Trek: Lower Decks"}]}]}}}}}}) + '</script></body></html>' 

TVA_PAGE = """<html><body><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"staticEntity": {"videoId": "6084352463001", "name": "Mon dernier jour", "longDescription": "TVA description", "durationMillis": 2625963, "knownEntities": {"channel": {"name": "TVA"}, "videoShow": {"name": "Alerte Amber"}}, "slug": "/tva/alerte-amber/saison-1/episode-01-1000036619", "episodeNumber": 1}}}}</script></body></html>"""

TWENTYTHREE_API = """{"photo": {"title": "Video Marketing Minute", "creation_date_epoch": 1513855354, "video_length": 300, "view_count": 42, "number_of_comments": 3, "user_id": "12258964", "display_name": "Rasmus Bysted", "audio_download": "/audio/123.mp3", "audio_size": 1111, "video_mobile_high_download": "/v/mobile.mp4", "video_mobile_high_width": 640, "video_mobile_high_height": 360, "video_mobile_high_size": 2222, "video_hd_download": "/v/hd.mp4", "video_hd_width": 1280, "video_hd_height": 720, "video_hd_size": 3333, "quad16_download": "/t/16.jpg", "quad16_width": 16, "quad16_height": 16, "quad16_size": 100, "small_download": "/t/small.jpg", "small_width": 100, "small_height": 100, "small_size": 200}}"""

NEWSPICKS_PAGE = """<html><body><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"fragment": {"series": {"title": "HORIE ONE"}, "movie": {"viewable": "FREE", "canWatch": true, "movieUrl": "https://cdn.example.com/np.m3u8", "title": "Newspicks Movie Title", "relatedUsers": [{"displayName": "User One"}, {"displayName": "User Two"}], "explanation": "<p>Newspicks description</p>", "onAirStartDate": "2022-01-17T10:00:00Z", "image": "https://cdn.example.com/np.jpg", "coverImageUrl": null, "published": "2022-01-17T10:00:20Z"}}}}}</script></body></html>"""

IVOOX_PAGE = """<html><head>
<meta property="og:image" content="https://cdn.example.com/iv.jpg"/>
<meta property="og:description" content="Ivoox OG description"/>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "AudioObject", "name": "LD Ivoox Title", "description": "LD ivoox desc", "uploadDate": "2025-03-23T00:00:00Z"}</script>
</head><body data-prm-author="Santiago Camacho" data-prm-pubdate="2025-03-23T00:00:00Z" data-prm-podname="DIAS EXTRAÑOS" data-prm-title="Ivoox HTML Title"></body></html>"""
IVOOX_DL = """{"data": {"downloadUrl": "/audios/143594959.mp3"}}"""

TV24UA_PAGE = """<html><head><title>TV24UA Title Here</title>
<meta property="og:description" content="TV24UA description"/>
<meta property="og:image" content="https://cdn.example.com/tv24.jpg"/>
</head><body><script>
var vPlayConfig = {"poster": "https://cdn.example.com/tv24-poster.jpg"};
vPlayConfig.sources = [{"src": "https://cdn.example.com/tv24.mp4", "type": "video/mp4"}, {"src": "https://cdn.example.com/tv24.m3u8", "type": "application/x-mpegURL"}];
</script></body></html>"""

CROATIAN_API = """{"video": {"vimeoURL": "https://player.vimeo.com/videos/1078340774"}}"""

MYVIDEOGE_PAGE = """<html><head><meta property="og:title" content="The best prikol"/>
<meta property="og:description" content="MyVideoGe description"/>
<meta property="og:image" content="https://cdn.example.com/mv.jpg"/>
</head><body>
<span class="my_video_title">Fallback Title</span>
<script>jwplayer('mvplayer').setup({sources: [{"file": "https://cdn.example.com/mv-sd.mp4", "label": "SD"}, {"file": "https://cdn.example.com/mv-hd.mp4", "label": "HD"}]});</script>
<div id="long_desc_holder">Long description here</div>
<a class="mv_user_name" href="#">chixa33</a>
<span class="mv_vid_upl_date">11 ივნისი 2020</span>
<span class="mv_vid_views">1234</span>
<span id="likes_count">56</span><span id="dislikes_count">7</span>
</body></html>"""

FIFA_PAGE = """<html><head><link rel="preconnect" href="https://cdn.example.com/fifa-api"/></head><body></body></html>"""
FIFA_DETAILS = """{"title": "Italy v France | Final", "description": "FIFA match description", "duration": 8165, "dateOfRelease": "2006-07-09T00:00:00Z", "videoCategory": "FIFA Tournaments", "videoSubcategory": null, "backgroundImage": {"src": "https://cdn.example.com/fifa.jpg"}}"""
FIFA_PREPLAY = """{"preplayParameters": {"contentId": "abc123", "queryStr": "a=1", "signature": "sig456"}}"""
FIFA_CONTENT = """{"playURL": "https://cdn.example.com/fifa.m3u8"}"""

GAB_API = """{"account": {"display_name": "L", "username": "SomeBitchIKnow", "id": "946600", "url": "https://gab.com/SomeBitchIKnow"}, "created_at": "2021-10-25T12:00:00Z", "content": "<p>Gab post content</p>", "favourites_count": 10, "replies_count": 2, "reblogs_count": 3, "media_attachments": [{"type": "video", "url": "https://cdn.example.com/gab.mp4", "source_mp4": "https://cdn.example.com/gab-play.mp4", "meta": {"original": {"width": 640, "height": 360, "bitrate": 1000000}, "playable": {"width": 640, "height": 360, "bitrate": 500000}, "audio_encode": "mp4a.40.2", "audio_bitrate": "128 kbps", "fps": 30, "duration": 60}}, {"type": "image", "url": "https://cdn.example.com/gab.jpg", "meta": {}}]}"""

PORNOTUBE_TOKEN = """{"tokenKey": "tok-abc-123"}"""
PORNOTUBE_DELIVERY = """{"mediaUrl": "https://cdn.example.com/pt.mp4"}"""
PORNOTUBE_META = """{"title": "Weird Hot and Wet Science", "description": "Pornotube description", "startSecond": 10, "endSecond": 370, "publishDate": 1417582800000, "studios": [{"name": "Alpha Blue Archives"}], "categories": [{"name": "Adult Humor"}, {"name": "Blondes"}], "movieId": "M123", "primaryImageNumber": 5}"""

TOGGO_API = """{"data": {"id": "VEP2977", "title": "Ein Geschenk für zwei", "language": "de", "images": {"thumb": "https://cdn.example.com/toggo.jpg?width=640"}, "description": "Toggo description", "earliest_start_date": 1637259179, "series_title": "Weihnachtsmann & Co. KG", "season_title": "Weihnachtsmann & Co. KG", "season_no": 1, "season_id": "VST118", "episode_no": 7, "custom_fields": [{"key": "video-cloud-id", "value": "6084352463001"}]}}"""

TVNOE_PAGE = """<html><head></head><body>
<h1>Outdoor Films s MUDr. Tomášem Kempným</h1>
<h2>Pomáhat potřebným nejen u nás</h2>
<p class="">TVNoe description here</p>
<p>Premiéra: 31.5.2025</p>
<div id="player-live" poster="https://www.tvnoe.cz/poster.jpg"></div>
<script>var INIT_PLAYER = {tracks: [{hls: {src: "https://cdn.example.com/tvnoe.m3u8", type: "application/x-mpegURL"}, dash: {src: "https://cdn.example.com/tvnoe.mpd", type: "application/dash+xml"}}]};</script>
</body></html>"""

GMANETWORK_PAGE = """<html><body><script>var YOUTUBE_VIDEO = '28BqW0AXPe0';</script></body></html>"""

IXIGUA_PAGE = """<html><body><script id="SSR_HYDRATED_DATA">window._SSR_HYDRATED_DATA={"anyVideo": {"gidInformation": {"packerData": {"video": {"title": "Ixigua Title Here", "video_abstract": "Ixigua description", "videoResource": {"video_list": [{"main_url": "aHR0cHM6Ly9jZG4uZXhhbXBsZS5jb20vaXhpZ3VhLm1wNA==", "vwidth": 1280, "vheight": 720, "fps": 30, "codec_type": "h264", "quality_type": "720p", "size": 99999}]}, "video_like_count": 11, "duration": 1030, "tag": "video_car", "user_info": {"user_id": "6480145787", "name": "Ixigua Uploader"}, "video_watch_count": 222, "video_unlike_count": 3, "video_publish_time": 1629088414}}}}}</script></body></html>"""

NTVDE_PAGE = """<html><body><script>
article: {"headline": "Schnee und Glaette Title", "intro": "NTV description here", "kicker": "Winterchaos", "publishedDateAsUnixTimeStamp": 1422892797}
</script><script>
$("#playerwrapper").data("player", {setup: {source: {progressive: "https://cdn.example.com/ntv.mp4", hls: "https://cdn.example.com/ntv.m3u8", dash: "https://cdn.example.com/ntv.mpd", poster: "https://cdn.example.com/ntv.jpg", length: 67}}, ivw: "junk"});
</script></body></html>"""

PAGES = {
    'https://euscreen.eu/lou/LouServlet/domain/euscreenxl/html5application/euscreenxlitem?actionlist=itempage&id=EUS_0EBCBF356BFC4E12A014023BA41BD98C': None,
    'https://www.ukcolumn.org/ukcolumn-news/uk-column-news-28th-april-2021': UKCOLUMN_PAGE,
    'https://www.ukcolumn.org/media/oembed?url=https%3A%2F%2Fwww.youtube.com%2Fwatch%3Fv%3DFzbnb9t7XAw': UKCOLUMN_OEMBED,
    'https://learningonscreen.ac.uk/ondemand/index.php/prog/005D81B2?bcast=22757013': LOS_PAGE,
    'https://eqd638pvwx.eq.webcdn.stream.ne.jp/www50/eqd638pvwx/jmc_pub/eq_meta/v1/752.jsonp': JSTREAM_JSONP,
    'https://www.pornflip.com/sv/dzv9Mtw1qj2': PORNFLIP_PAGE,
    'https://www.craftsy.com/class/the-midnight-quilt-show-season-5/': CRAFTSY_PAGE,
    'http://www.ft.dk/webtv/video/20141/eru/td.1165642.aspx?as=1': FOLKETINGET_PAGE,
    'https://www.internazionale.it/video/2015/02/19/richard-linklater-racconta-una-scena-di-boyhood': INTERNAZIONALE_PAGE,
    'https://francaisfacile.rfi.fr/fr/actualit%C3%A9/20250305-r%C3%A9concilier-les-jeunes-avec-la-lecture-gr%C3%A2ce-aux-r%C3%A9seaux-sociaux': FRANCAIS_PAGE,
    'https://www.nts.live/shows/yu-su/episodes/yu-su-2nd-april-2024': NTS_PAGE,
    'https://www.snapchat.com/spotlight/W7_EDlXWTBiXAEEniNoMPwAAYYWtidGhudGZpAX1TKn0JAX1TKnXJAAAAAA': SNAPCHAT_PAGE,
    'https://www.startrek.com/en-un/videos/official-trailer-star-trek-lower-decks-season-4': STARTREK_PAGE,
    'https://www.tvaplus.ca/tva/alerte-amber/saison-1/episode-01-1000036619': TVA_PAGE,
    'https://newspicks.com/movie-series/11/?movieId=1813': NEWSPICKS_PAGE,
    'https://www.ivoox.com/dex-08x30-rostros-del-mal-los-asesinos-en-audios-mp3_rf_143594959_1.html': IVOOX_PAGE,
    'https://24tv.ua/news/showPlayer.do?objectId=2074790&videoUrl=2022/07/2074790&w=640&h=360': TV24UA_PAGE,
    'https://www.myvideo.ge/v/3941048': MYVIDEOGE_PAGE,
    'https://www.fifa.com/fifaplus/en/watch/7on10qPcnyLajDDU3ntg6y': FIFA_PAGE,
    'https://www.toggo.de/weihnachtsmann--co-kg/folge/ein-geschenk-fuer-zwei': None,
    'https://www.tvnoe.cz/porad/43216-outdoor-films-s-mudr-tomasem-kempnym-pomahat-potrebnym-nejen-u-nas': TVNOE_PAGE,
    'https://www.gmanetwork.com/fullepisodes/home/running_man_philippines/168677/running-man-philippines-catch-the-thief-full-chapter-2/video?section=home': GMANETWORK_PAGE,
    'https://www.ixigua.com/6996881461559165471/': IXIGUA_PAGE,
    'http://www.n-tv.de/mediathek/videos/panorama/Schnee-und-Glaette-fuehren-zu-zahlreichen-Unfaellen-und-Staus-article14438086.html': NTVDE_PAGE,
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
    if url.startswith('https://euscreen.eu/lou/LouServlet/'):
        if body.startswith('screenId='):
            return FakeResponse(EUSCREEN_INFO, url)
        return FakeResponse(EUSCREEN_ARGS, url)
    if url.startswith('https://2m.ma/api/watchDetail/'):
        return FakeResponse(DEUXM_API, url)
    if url.startswith('https://2m.ma/api/articlesByUrl'):
        return FakeResponse(DEUXM_NEWS_API, url)
    if url.startswith('https://api.laxarxames.cat/Media/GetMediaPlayInfo'):
        return FakeResponse(LAXARXA_API, url)
    if url.startswith('http://ep3.performfeeds.com/epbootstrap/'):
        return FakeResponse(PERFORM_BOOTSTRAP, url)
    if url.startswith('http://ep3.performfeeds.com/epvod/'):
        return FakeResponse(PERFORM_VOD, url)
    if url.startswith('https://api.aebn.net/auth/'):
        return FakeResponse(PORNOTUBE_TOKEN, url)
    if url.startswith('https://api.aebn.net/delivery/'):
        return FakeResponse(PORNOTUBE_DELIVERY, url)
    if url.startswith('https://api.aebn.net/content/'):
        return FakeResponse(PORNOTUBE_META, url)
    if url.startswith('https://production-n.toggo.de/api/assetstore/'):
        return FakeResponse(TOGGO_API, url)
    if url.startswith('https://gab.com/api/v1/statuses/'):
        return FakeResponse(GAB_API, url)
    if url.startswith('https://api.croatian.film/api/videos/'):
        return FakeResponse(CROATIAN_API, url)
    if url.startswith('https://vcore-web.ivoox.com/'):
        return FakeResponse(IVOOX_DL, url)
    if url.startswith('https://video.twentythree.net/api/photo/list'):
        return FakeResponse(TWENTYTHREE_API, url)
    if url.startswith('https://cdn.example.com/fifa-api/sections/videoDetails/'):
        return FakeResponse(FIFA_DETAILS, url)
    if url.startswith('https://cdn.example.com/fifa-api/videoPlayerData/'):
        return FakeResponse(FIFA_PREPLAY, url)
    if url.startswith('https://content.uplynk.com/preplay/'):
        return FakeResponse(FIFA_CONTENT, url)
    if url == 'https://cdn.example.com/folk.xml':
        return FakeResponse(FOLKETINGET_XML, url)
    if url in PAGES and PAGES[url] is not None:
        return FakeResponse(PAGES[url], url)
    if '.m3u8' in url:
        if 'high.m3u8' in url or url.endswith('.m3u8'):
            return FakeResponse(M3U8_MASTER if 'index' in url or 'auto_hd' in url or 'perf' in url or 'fifa' in url or 'np.m3u8' in url or 'tvnoe' in url or 'ntv.m3u8' in url else M3U8_MEDIA, url)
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
    from yt_dlp.extractor.euscreen import EUScreenIE
    from yt_dlp.extractor.ukcolumn import UkColumnIE
    from yt_dlp.extractor.learningonscreen import LearningOnScreenIE
    from yt_dlp.extractor.jstream import JStreamIE
    from yt_dlp.extractor.laxarxames import LaXarxaMesIE
    from yt_dlp.extractor.pornflip import PornFlipIE
    from yt_dlp.extractor.performgroup import PerformGroupIE
    from yt_dlp.extractor.craftsy import CraftsyIE
    from yt_dlp.extractor.folketinget import FolketingetIE
    from yt_dlp.extractor.internazionale import InternazionaleIE
    from yt_dlp.extractor.deuxm import DeuxMIE, DeuxMNewsIE
    from yt_dlp.extractor.francaisfacile import FrancaisFacileIE
    from yt_dlp.extractor.nts import NTSLiveIE
    from yt_dlp.extractor.snapchat import SnapchatSpotlightIE
    from yt_dlp.extractor.startrek import StarTrekIE
    from yt_dlp.extractor.tva import TVAIE
    from yt_dlp.extractor.twentythreevideo import TwentyThreeVideoIE
    from yt_dlp.extractor.newspicks import NewsPicksIE
    from yt_dlp.extractor.ivoox import IvooxIE
    from yt_dlp.extractor.tv24ua import TV24UAVideoIE
    from yt_dlp.extractor.croatianfilm import CroatianFilmIE
    from yt_dlp.extractor.myvideoge import MyVideoGeIE
    from yt_dlp.extractor.fifa import FifaIE
    from yt_dlp.extractor.gab import GabIE
    from yt_dlp.extractor.pornotube import PornotubeIE
    from yt_dlp.extractor.toggo import ToggoIE
    from yt_dlp.extractor.tvnoe import TVNoeIE
    from yt_dlp.extractor.gmanetwork import GMANetworkVideoIE
    from yt_dlp.extractor.ixigua import IxiguaIE
    from yt_dlp.extractor.ntvde import NTVDeIE
    return {
        'euscreen': (EUScreenIE, 'https://euscreen.eu/item.html?id=EUS_0EBCBF356BFC4E12A014023BA41BD98C'),
        'ukcolumn': (UkColumnIE, 'https://www.ukcolumn.org/ukcolumn-news/uk-column-news-28th-april-2021'),
        'learningonscreen': (LearningOnScreenIE, 'https://learningonscreen.ac.uk/ondemand/index.php/prog/005D81B2?bcast=22757013'),
        'jstream': (JStreamIE, 'jstream:www50:eqd638pvwx:752'),
        'laxarxames': (LaXarxaMesIE, 'https://www.laxarxames.cat/player/3459421'),
        'pornflip': (PornFlipIE, 'https://www.pornflip.com/dzv9Mtw1qj2/sv/brazzers-double-dare-two-couples-fucked-jenna-reid-maya-bijou'),
        'performgroup': (PerformGroupIE, 'http://player.performgroup.com/eplayer/eplayer.html#d478c41c5d192f56b9aa859de8.1w4crrej5w14e1ed4s1ce4ykab'),
        'craftsy': (CraftsyIE, 'https://www.craftsy.com/class/the-midnight-quilt-show-season-5/'),
        'folketinget': (FolketingetIE, 'http://www.ft.dk/webtv/video/20141/eru/td.1165642.aspx?as=1#player'),
        'internazionale': (InternazionaleIE, 'https://www.internazionale.it/video/2015/02/19/richard-linklater-racconta-una-scena-di-boyhood'),
        'deuxm': (DeuxMIE, 'https://2m.ma/fr/replay/single/6351d439b15e1a613b3debe8'),
        'deuxm_news': (DeuxMNewsIE, 'https://2m.ma/fr/news/Kan-Ya-Mkan-d%C3%A9poussi%C3%A8re-l-histoire-du-phare-du-Cap-Beddouza-20221028'),
        'francaisfacile': (FrancaisFacileIE, 'https://francaisfacile.rfi.fr/fr/actualit%C3%A9/20250305-r%C3%A9concilier-les-jeunes-avec-la-lecture-gr%C3%A2ce-aux-r%C3%A9seaux-sociaux'),
        'nts': (NTSLiveIE, 'https://www.nts.live/shows/yu-su/episodes/yu-su-2nd-april-2024'),
        'snapchat': (SnapchatSpotlightIE, 'https://www.snapchat.com/spotlight/W7_EDlXWTBiXAEEniNoMPwAAYYWtidGhudGZpAX1TKn0JAX1TKnXJAAAAAA'),
        'startrek': (StarTrekIE, 'https://www.startrek.com/en-un/videos/official-trailer-star-trek-lower-decks-season-4'),
        'tva': (TVAIE, 'https://www.tvaplus.ca/tva/alerte-amber/saison-1/episode-01-1000036619'),
        'twentythreevideo': (TwentyThreeVideoIE, 'https://video.twentythree.net/v.ihtml/player.html?showDescriptions=0&source=site&photo%5fid=20448876&autoPlay=1'),
        'newspicks': (NewsPicksIE, 'https://newspicks.com/movie-series/11/?movieId=1813'),
        'ivoox': (IvooxIE, 'https://www.ivoox.com/dex-08x30-rostros-del-mal-los-asesinos-en-audios-mp3_rf_143594959_1.html'),
        'tv24ua': (TV24UAVideoIE, 'https://24tv.ua/news/showPlayer.do?objectId=2074790&videoUrl=2022/07/2074790&w=640&h=360'),
        'croatianfilm': (CroatianFilmIE, 'https://www.croatian.film/hr/films/72472'),
        'myvideoge': (MyVideoGeIE, 'https://www.myvideo.ge/v/3941048'),
        'fifa': (FifaIE, 'https://www.fifa.com/fifaplus/en/watch/7on10qPcnyLajDDU3ntg6y'),
        'gab': (GabIE, 'https://gab.com/SomeBitchIKnow/posts/107163961867310434'),
        'pornotube': (PornotubeIE, 'http://www.pornotube.com/orientation/straight/video/4964/title/weird-hot-and-wet-science'),
        'toggo': (ToggoIE, 'https://www.toggo.de/weihnachtsmann--co-kg/folge/ein-geschenk-fuer-zwei'),
        'tvnoe': (TVNoeIE, 'https://www.tvnoe.cz/porad/43216-outdoor-films-s-mudr-tomasem-kempnym-pomahat-potrebnym-nejen-u-nas'),
        'gmanetwork': (GMANetworkVideoIE, 'https://www.gmanetwork.com/fullepisodes/home/running_man_philippines/168677/running-man-philippines-catch-the-thief-full-chapter-2/video?section=home'),
        'ixigua': (IxiguaIE, "https://www.ixigua.com/6996881461559165471/"),
        'ntvde': (NTVDeIE, 'http://www.n-tv.de/mediathek/videos/panorama/Schnee-und-Glaette-fuehren-zu-zahlreichen-Unfaellen-und-Staus-article14438086.html'),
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
        if key == 'laxarxames':
            cls._TOKEN = 'testtoken123'
        if key == 'learningonscreen':
            cls._real_initialize = lambda self: None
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
