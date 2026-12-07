"""Oracle for the C++ group8 port: run Python yt-dlp's real extractors
on the same fixtures the C++ tests embed, and dump JSON.

Usage: python3 cpp/scripts/oracle_group8.py [case ...]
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

DHM_PAGE = """<html><head><title> &raquo;MARSHALL PLAN AT WORK IN WESTERN GERMANY, THE</title></head><body>
<script>var x = {file: 'http://example.com/playlist.xspf'};</script>
<p><strong>Description:</strong>DHM description here</p>
<em>Length </em> : </strong>11:00
</body></html>"""

DHM_XSPF = """<?xml version="1.0" encoding="UTF-8"?>
<playlist version="1" xmlns="http://xspf.org/ns/0/">
<trackList>
<track><title>DHM Track Title</title><annotation>DHM annotation here</annotation>
<image>https://cdn.example.com/dhm.jpg</image><duration>660000</duration>
<location>https://cdn.example.com/dhm.flv</location></track>
</trackList>
</playlist>"""

MUENCHEN_PAGE = """<html><head><title>münchen.tv-Livestream 2024-01-02 03:04</title>
<meta property="og:title" content="münchen.tv-Livestream 2024-01-02 03:04"/>
</head><body>
<script>
var player = {
playlist: [{"mediaid": "5334", "image": "https://cdn.example.com/mtv.jpg", "sources": [{"file": "https://cdn.example.com/mtv.m3u8", "label": "720"}, {"file": "https://cdn.example.com/mtv.smil", "label": "360"}]}],
};
</script>
</body></html>"""

LCI_PAGE = """<html><head></head><body><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"page": {"tms": {"videos": {"14113788": {"title": "24H Pujadas"}}}}}}}</script></body></html>"""

DRTALKS_PAGE = """<html><head></head><body><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"data": {"video": {"title": "Six Pillars of Resilience: Tools for Managing Stress and Flourishing", "videos": {"brightcoveVideoLink": "https://players.brightcove.net/6314452011001/default_default/index.html?videoId=6366193757112", "summury": "DrTalks description here"}, "featuredImage": {"node": {"sourceUrl": "https://drtalks.com/wp-content/uploads/2024/12/Episode-82-Eva-Selhub-DrTalks-Thumbs.jpg"}}}}}}}</script></body></html>"""

LCP_PAGE = """<html><head>
<meta property="og:title" content="Les volontaires"/>
<meta property="twitter:title" content="Les volontaires"/>
<meta name="description" content="LCP description here"/>
<meta name="twitter:description" content="LCP description here"/>
</head><body>
<iframe src="http://play.lcp.fr/embed/327336/131064/darkmatter/0"></iframe>
</body></html>"""

LCP_PAGE_NOFRAME = """<html><head>
<meta property="og:title" content="No frame page"/>
</head><body>No iframe here</body></html>"""

TELEMUNDO_PAGE = """<html><head></head><body><h1 class="title">Esta aplicación gratuita está ayudando a los latinos a encontrar trabajo en Estados Unidos</h1>
<script id="__NEXT_DATA__" type="application/json">{"props": {"initialState": {"video": {"associatedPlaylists": [{"videos": [{"videoAssets": [{"publicUrl": "https://cdn.example.com/x/y/video/NBCU_Telemundo/tmvo9829325.m3u8"}], "datePublished": "Wed May 19 2021 00:00:00 GMT"}]}]}}}}</script></body></html>"""

FREESOUND_PAGE = """<html><head>
<meta property="og:audio" content="https://cdn.example.com/194503-lq.mp3"/>
<meta property="og:audio:title" content="gulls in the city.wav"/>
<meta property="og:audio:artist" content="miklovan"/>
</head><body>
<div id="sound_description">the sounds of seagulls in the city</div>
<span class="duration">130233</span>
<span id="sound_date">15 July 2013</span>
<dl><dt>Channels</dt><dd>stereo</dd></dl>
<div class="tags"><a href="/browse/tags/gulls/">gulls</a><a href="/browse/tags/city/">city</a></div>
</body></html>"""

MONSTERSIREN_SONG = """{"code": 0, "data": {"name": "Flame Shadow", "artists": ["\\u585e\\u4e1f\\u5531\\u7247-MSR"], "lyricUrl": "https://cdn.example.com/flame.lrc", "sourceUrl": "https://cdn.example.com/flame.wav", "albumCid": "123"}}"""

MONSTERSIREN_ALBUM = """{"data": {"name": "Flame Shadow", "intro": "<p>Album intro here</p>", "coverUrl": "https://cdn.example.com/cover.jpg"}}"""

SUNPORNO_PAGE = """<html><head><title>SunPorno video title - SunPorno</title>
<meta name="description" content="SunPorno description here"/>
<meta name="rating" content="RTA-5042-1996-1400-1577-RTA"/>
</head><body>
<video poster="https://cdn.example.com/sun.jpg"><source src="https://cdn.example.com/sun.mp4" type="video/mp4"/><source src="https://cdn.example.com/sun.flv" type="video/flv"/></video>
<span itemprop="duration">05:02</span>
<span class="views">12345</span>
<span><b>42</b> Comments</span>
</body></html>"""

PODOMATIC_JSON = """{"downloadLink": "https://cdn.example.com/pod.mp3", "streamer": "rtmp://streamer.example.com/app", "mediaLocation": "pod.mp3", "podcast": "Science Teaching Tips", "title": "64.  When the Moon Hits Your Eye", "imageLocation": "https://cdn.example.com/pod.jpg", "length": 446000}"""

HELLPORNO_PAGE = """<html><head><title>Dixie is posing with naked ass very erotic - Hell Porno</title>
<meta name="keywords" content="dixie, erotic, posing"/>
<meta property="og:video:duration" content="240"/>
<meta property="og:video:release_date" content="2014-04-29T10:00:00Z"/>
<meta name="rating" content="RTA-5042-1996-1400-1577-RTA"/>
</head><body>
<video><source src="https://cdn.example.com/hell.mp4" type="video/mp4"/></video>
<script>var chs_object = "149116";</script>
<div class="desc_video_view_v2">HellPorno description here</div>
<span>Views 1234</span>
</body></html>"""

XXXYMOVIES_PAGE = """<html><head>
<meta name="keywords" content="orgasm, sofcore"/>
<meta name="rating" content="RTA-5042-1996-1400-1577-RTA"/>
</head><body>
<script>var x = {video_url: 'https://cdn.example.com/xxxy.mp4', preview_url: 'https://cdn.example.com/xxxy.jpg'};</script>
<div class="block_header"><h1>Ecstatic Orgasm Sofcore</h1></div>
<span>Duration:</span> 15:31
<div class="video_views"> 54321 </div>
<span> Likes <b>(100)</b></span>
<span> Dislike <b>(5)</b></span>
</body></html>"""

MASSEN_PAGE = """<html><head></head><body>
<script>MEDIA = [{"src": "https://cdn.example.com/mass.m3u8", "type": "application/x-mpegURL"}, {"src": "https://cdn.example.com/mass.mp4", "type": "video/mp4"}];</script>
<script>POSTER = "https://cdn.example.com/mass.jpg";</script>
<span id="clip-title">Fernsehkritik-TV #202</span>
<a href="https://cdn.example.com/mass-720.mp4"><strong>720p</strong><small>1280x720 (45 MiB)</small></a>
<a href="https://cdn.example.com/mass-audio.mp3"><strong>Audio</strong><small> (12 MiB)</small></a>
</body></html>"""

ALPHAPORNO_PAGE = """<html><head>
<meta itemprop="description" content="AlphaPorno description here"/>
<meta itemprop="thumbnail" content="https://cdn.example.com/alpha.jpg"/>
<meta itemprop="uploadDate" content="2014-12-16T10:00:00Z"/>
<meta itemprop="duration" content="PT6M27S"/>
<meta itemprop="contentSize" content="54120000"/>
<meta itemprop="bitrate" content="1145"/>
<meta name="keywords" content="sensual, striptease"/>
<meta name="rating" content="RTA-5042-1996-1400-1577-RTA"/>
</head><body>
<script>var x = {video_id: '258807', video_url: 'https://cdn.example.com/alpha.mp4'};</script>
<div class="title" itemprop="name">Sensual striptease porn with Samantha Alexandra</div>
<meta content="x" itemprop="description"/>
</body></html>"""

RADIOJAVAN_HOST = """{"host": "https://host1.rjmusicmedia.com"}"""

RADIOJAVAN_PAGE = """<html><head>
<meta property="og:title" content="Chaartaar - Ashoobam"/>
<meta property="og:image" content="https://cdn.example.com/rj.jpg"/>
</head><body>
<script>RJ.video720p = 'https://cdn.example.com/rj-720.mp4'; RJ.video480p = "https://cdn.example.com/rj-480.mp4";</script>
<span class="date_added">Date added: 15 February 2015</span>
<span class="views">Plays: 12,345</span>
<span class="rating">100 likes</span>
<span class="rating">5 dislikes</span>
</body></html>"""

OWNCLOUD_PAGE = """<html><head></head><body>
<form><input type="hidden" name="filename" value="CmvpJST.mp4"/>
<input type="hidden" name="downloadURL" value="https://sciebo.example.com/s/wWhqZzh9jTumVFN/download?path=%2FCmvpJST.mp4"/></form>
</body></html>"""

DTUBE_JSON = """{"result": {"title": "Lefty 3-Rings is Back Baby!! NCAA Picks", "created": "2019-01-07T05:40:54", "json_metadata": "{\\"video\\": {\\"content\\": {\\"video240hash\\": \\"Qm240\\", \\"video480hash\\": \\"Qm480\\", \\"video720hash\\": \\"Qm720\\", \\"description\\": \\"DTube description\\", \\"tags\\": [\\"ncaa\\", \\"picks\\"]}, \\"info\\": {\\"title\\": \\"Lefty 3-Rings is Back Baby!! NCAA Picks\\", \\"snaphash\\": \\"Qmsnap\\", \\"duration\\": 300}}}"}}"""

VEO_META = """{"title": "Akidemy u11s v Bradford Boys u11s (Game 3)", "thumbnail": "https://c.veocdn.com/thumb/thumbnail.jpg", "created": "2020-10-28T00:00:08Z", "view_count": 1234, "duration": 1916}"""

VEO_VIDEOS = """[{"mime_type": "video/mp4", "url": "https://cdn.example.com/veo-720.mp4", "height": 720, "width": 1280, "render_type": "normal", "bit_rate": 2500000}, {"mime_type": "video/mp2t", "url": "https://cdn.example.com/veo.ts", "height": 720, "render_type": "normal"}, {"mime_type": "application/x-mpegURL", "url": "https://cdn.example.com/veo-pano.m3u8", "height": 720, "width": 1280, "render_type": "panorama", "bit_rate": 1500000}]"""

WALLA_XML = """<?xml version="1.0" encoding="UTF-8"?>
<root><items><item>
<title>Walla title here</title><synopsis>Walla description here</synopsis>
<preview_pic>https://cdn.example.com/walla.jpg</preview_pic><duration>3600</duration>
<subtitles><subtitle><title>עברית</title><src>https://cdn.example.com/walla-heb.srt</src></subtitle></subtitles>
<qualities><quality><title>720P</title><src>mp4:walla720</src></quality><quality><title>360P</title><src>mp4:walla360</src></quality></qualities>
</item></items></root>"""

GODRESOURCE_API = """{"streamUrl": "https://cdn.example.com/god.m3u8", "isLive": true, "title": "GodResource video #A01mTKjyf6w", "thumbnail": "https://cdn-02.godresource.com/e42968ac-9e8b-4231-ab86-f4f9d775841f/thumbnail.jpg", "views": 42, "channelName": "Stedfast Baptist Church", "channelId": 5, "streamDateCreated": "2024-03-20T12:00:00Z", "streamDataModified": "2024-03-21T12:00:00Z"}"""

CAMMODELS_API = """{"formats": {"rtmp": {"videoCodec": "h264", "audioCodec": "aac", "encodings": [{"location": "rtmp://cdn.example.com/live/AutumnKnight", "videoWidth": 1280, "videoHeight": 720, "videoKbps": 2500, "audioKbps": 128, "fps": 30}]}, "hls": {"videoCodec": "h264", "audioCodec": "aac", "encodings": [{"location": "https://cdn.example.com/cam.m3u8", "videoWidth": 1280, "videoHeight": 720, "videoKbps": 2500, "audioKbps": 128, "fps": 30}]}, "jpeg": {"encodings": [{"location": "https://cdn.example.com/cam.jpg", "videoWidth": 640, "videoHeight": 360}]}, "bogus": "not-a-dict"}}"""

BTVPLUS_PAGE = """<html><head>
<meta property="og:title" content="bTV Репортерите - 12.07.2025 г."/>
<meta property="og:image" content="https://cdn.btv.bg/media/images/940x529/Jul2025/2113606319.jpg"/>
<meta property="og:description" content="BTVPlus description here"/>
</head><body>
<script>var videoUrl = '/api/player/67271';</script>
</body></html>"""

BTVPLUS_CONFIG = """{"config": "videojs(\\"#player\\", {\\"sources\\": [{\\"src\\": \\"https://cdn.example.com/btv.m3u8\\", \\"type\\": \\"application/x-mpegURL\\"}]});"}"""

DIGITEKA_API = """{"video": {"title": "Il est passionné de DS", "image": "https://cdn.example.com/dig.jpg", "duration": 89, "creationDate": 1760285363, "ownerId": "3pz33", "media_sources": {"hls": {"hls_auto": "https://cdn.example.com/dig.m3u8"}, "mp4": {"mp4_720": "https://cdn.example.com/dig-720.mp4", "mp4_360": "https://cdn.example.com/dig-360.mp4"}}}}"""

HOLLYWOOD_PAGE = """<html><head></head><body>
<a class="vlanding-video-card__link" data-video-showcase-trigger="zH4jZaR5" data-video-showcase-type="jwplayer" href="#">watch</a>
</body></html>"""

HOLLYWOOD_LIST1 = """<html><body><div class="video-playlist-river">
<a href="https://www.hollywoodreporter.com/video/vid-one/" class="c-title__link">One</a>
<a href="https://www.hollywoodreporter.com/video/vid-two/" class="c-title__link">Two</a>
</div></body></html>"""

HOLLYWOOD_LIST2 = """<html><body><div class="video-playlist-river"></div></body></html>"""

XNXX_PAGE = """<html><head>
<meta property="og:title" content="Skyrim Test Video"/>
<meta property="og:image" content="https://cdn.example.com/xnxx.jpg"/>
<meta property="og:duration" content="469"/>
</head><body>
<script>
setVideoTitle('Skyrim Test Video');
setVideoUrlLow('https://cdn.example.com/xnxx-low.mp4');
setVideoUrlHigh('https://cdn.example.com/xnxx-high.mp4');
setVideoHLS('https://cdn.example.com/xnxx.m3u8');
setThumbUrl('https://cdn.example.com/xnxx-thumb.jpg');
</script>
<span id="nb-views-number">1,234</span>
</body></html>"""

TELEMB_PAGE = """<html><head>
<meta property="og:title" content="TéléMB : Mons - Cook with Danielle : des cours de cuisine en anglais ! - Les reportages"/>
<meta property="og:description" content="TeleMB description here" />
<meta property="og:image" content="https://cdn.example.com/telemb.jpg"/>
</head><body>
<script>var player = {file: "https://cdn.example.com/telemb.mp4", file: "rtmp://stream.example.com/vod/mp4:telemb360"};</script>
</body></html>"""

XMINUS_PAGE = """<html><head></head><body>
<a href="/artist/123">Леонид Агутин</a>
<span class="minustrack-full-title">Песенка шофёра</span>
<span class="player-duration">2:36</span>
<div class="dw-info">320 кбит/c 5.90 мб</div>
<span><i class="icon-chart-bar"></i>1234</span>
<pre id="lyrics-original">XMinus lyrics here</pre>
<div id="player-bottom" data-k="abcdef"></div>
</body></html>"""

BITMOVIN_CONFIG = """{"sources": {"hls": "https://cdn.example.com/bit.m3u8"}, "title": "Developing Osteopathic Residents as Faculty", "poster": "https://streams.bitmovin.com/cqkl1t5giv3lrce7pjbg/poster"}"""

SOM_PAGE = """<html><head></head><body>
<video controls><source src="https://cdn.example.com/som.mp4" type="video/mp4"/></video>
<div class="overlayTitle">Welcome to 3-4 Philosophy @ DECV!</div>
<div class="overlayDescription">as the title says! also: some general info re 1) VCE philosophy and 2) distance learning.</div>
<div class="overlayPublished">Published: 16 December 2014</div>
<script>player.duration = function() { return 369; };</script>
</body></html>"""

FLEXTV_API = """{"sources": [{"format": "ivs", "url": "https://cdn.example.com/flex-ivs.m3u8"}, {"format": "other", "urlDetail": {"hls": {"resolution": {"720": {"url": "https://cdn.example.com/flex-720.m3u8", "suffixName": "720p"}, "480": {"url": "https://cdn.example.com/flex-480.m3u8", "suffixName": "480p"}}}, "flv": {"resolution": {"360": {"url": "https://cdn.example.com/flex-360.flv", "suffixName": "360p"}}}}}], "stream": {"title": "FlexTV title here", "createdAt": "2025-07-01T10:00:00Z"}, "thumbUrl": "https://cdn.example.com/flex.jpg", "owner": {"name": "Hi\\ubcc4", "id": 244396}}"""

GIANTBOMB_PAGE = """<html><head>
<meta property="og:title" content="Quick Look: Destiny: The Dark Below"/>
<meta property="og:description" content="GiantBomb description here"/>
<meta property="og:image" content="https://cdn.example.com/gb.jpg"/>
</head><body>
<div data-video="{&quot;lengthSeconds&quot;: 2399, &quot;videoStreams&quot;: {&quot;progressive_low&quot;: &quot;https://cdn.example.com/gb-low.mp4&quot;, &quot;progressive_high&quot;: &quot;https://cdn.example.com/gb-high.mp4&quot;, &quot;f4m_stream&quot;: &quot;https://cdn.example.com/gb.f4m&quot;}}"></div>
</body></html>"""

PAGES = {
    'http://www.dhm.de/filmarchiv/die-filme/the-marshallplan-at-work-in-west-germany/': DHM_PAGE,
    'http://example.com/playlist.xspf': DHM_XSPF,
    'http://www.muenchen.tv/livestream/': MUENCHEN_PAGE,
    'https://www.tf1info.fr/replay-lci/videos/video-24h-pujadas-du-vendredi-24-mai-6708-2300831.html': LCI_PAGE,
    'https://drtalks.com/videos/six-pillars-of-resilience-tools-for-managing-stress-and-flourishing/': DRTALKS_PAGE,
    'http://www.lcp.fr/emissions/277792-les-volontaires': LCP_PAGE,
    'http://www.lcp.fr/emissions/277792-no-frame': LCP_PAGE_NOFRAME,
    'https://www.telemundo.com/noticias/noticias-telemundo-en-la-noche/empleo/video/esta-aplicacion-gratuita-esta-ayudando-los-latinos-encontrar-trabajo-en-estados-unidos-tmvo9829325': TELEMUNDO_PAGE,
    'http://www.freesound.org/people/miklovan/sounds/194503/': FREESOUND_PAGE,
    'https://monster-siren.hypergryph.com/api/song/514562': MONSTERSIREN_SONG,
    'https://monster-siren.hypergryph.com/api/album/123/detail': MONSTERSIREN_ALBUM,
    'http://www.sunporno.com/videos/807778': SUNPORNO_PAGE,
    'http://scienceteachingtips.podomatic.com/entry/embed_params/2009-01-02T16_03_35-08_00?permalink=true&rtmp=0': PODOMATIC_JSON,
    'http://hellporno.com/videos/dixie-is-posing-with-naked-ass-very-erotic/': HELLPORNO_PAGE,
    'http://xxxymovies.com/videos/138669/ecstatic-orgasm-sofcore/': XXXYMOVIES_PAGE,
    'https://massengeschmack.tv/play/fktv202': MASSEN_PAGE,
    'http://www.alphaporno.com/videos/sensual-striptease-porn-with-samantha-alexandra/': ALPHAPORNO_PAGE,
    'https://www.radiojavan.com/videos/video_host': RADIOJAVAN_HOST,
    'http://www.radiojavan.com/videos/video/chaartaar-ashoobam': RADIOJAVAN_PAGE,
    'https://ruhr-uni-bochum.sciebo.de/s/wWhqZzh9jTumVFN': OWNCLOUD_PAGE,
    'https://api.steemit.com/': DTUBE_JSON,
    'https://app.veo.co/api/app/matches/20201027-last-period': VEO_META,
    'https://app.veo.co/api/app/matches/20201027-last-period/videos': VEO_VIDEOS,
    'http://video2.walla.co.il/?w=null/null/2642630/@@/video/flv_pl': WALLA_XML,
    'https://api.godresource.com/api/Streams/A01mTKjyf6w': GODRESOURCE_API,
    'https://manifest-server.naiadsystems.com/live/s:AutumnKnight.json': CAMMODELS_API,
    'https://btvplus.bg/produkt/predavaniya/67271/btv-reporterite/btv-reporterite-12-07-2025-g': BTVPLUS_PAGE,
    'https://btvplus.bg/api/player/67271': BTVPLUS_CONFIG,
    'https://www.ultimedia.com/player/getConf/01836272/1/3x5x55k': DIGITEKA_API,
    'https://www.hollywoodreporter.com/video/chris-pine-michelle-rodriguez-dungeons-dragons-cast-directors-on-what-it-took-to-make-film-sxsw-2023/': HOLLYWOOD_PAGE,
    'https://www.hollywoodreporter.com/vcategory/heat-vision-breakdown-57822/page/1/': HOLLYWOOD_LIST1,
    'https://www.hollywoodreporter.com/vcategory/heat-vision-breakdown-57822/page/2/': HOLLYWOOD_LIST2,
    'http://www.xnxx.com/video-55awb78/skyrim_test_video': XNXX_PAGE,
    'http://www.telemb.be/mons-cook-with-danielle-des-cours-de-cuisine-en-anglais-_d_13466.html': TELEMB_PAGE,
    'http://x-minus.org/track/4542/%D0%BF%D0%B5%D1%81%D0%B5%D0%BD%D0%BA%D0%B0-%D1%88%D0%BE%D1%84%D0%B5%D1%80%D0%B0.html': XMINUS_PAGE,
    'https://streams.bitmovin.com/cqkl1t5giv3lrce7pjbg/config': BITMOVIN_CONFIG,
    'https://screencast-o-matic.com/player/c2lD3BeOPl': SOM_PAGE,
    'https://api.ttinglive.com/api/channels/231638/stream?option=all': FLEXTV_API,
    'http://www.giantbomb.com/videos/quick-look-destiny-the-dark-below/2300-9782/': GIANTBOMB_PAGE,
}

REDIRECTS = {
    'https://cdn.example.com/x/y/video/NBCU_Telemundo/tmvo9829325.m3u8?format=redirect&manifest=m3u&format=redirect&Tracking=true&Embedded=true&formats=MPEG4': 'https://cdn.example.com/x/y/video/NBCU_Telemundo/tmvo9829325-final.m3u8',
}

PREFIXES = {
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
    if '.m3u8' in url:
        return FakeResponse(M3U8_MEDIA, url)
    if '.mpd' in url:
        return FakeResponse(MPD, url)
    if fatal:
        raise ExtractorError('no fixture: ' + url)
    return False


InfoExtractor._request_webpage = fake_request


def dump(obj):
    return json.dumps(obj, indent=1, sort_keys=True, default=str, ensure_ascii=False)


def get_ie(cls):
    from yt_dlp.extractor.dhm import DHMIE
    from yt_dlp.extractor.muenchentv import MuenchenTVIE
    from yt_dlp.extractor.lci import LCIIE
    from yt_dlp.extractor.drtalks import DrTalksIE
    from yt_dlp.extractor.lcp import LcpIE, LcpPlayIE
    from yt_dlp.extractor.telemundo import TelemundoIE
    from yt_dlp.extractor.freesound import FreesoundIE
    from yt_dlp.extractor.hypergryph import MonsterSirenHypergryphMusicIE
    from yt_dlp.extractor.sunporno import SunPornoIE
    from yt_dlp.extractor.podomatic import PodomaticIE
    from yt_dlp.extractor.hellporno import HellPornoIE
    from yt_dlp.extractor.xxxymovies import XXXYMoviesIE
    from yt_dlp.extractor.massengeschmacktv import MassengeschmackTVIE
    from yt_dlp.extractor.alphaporno import AlphaPornoIE
    from yt_dlp.extractor.radiojavan import RadioJavanIE
    from yt_dlp.extractor.owncloud import OwnCloudIE
    from yt_dlp.extractor.dtube import DTubeIE
    from yt_dlp.extractor.veo import VeoIE
    from yt_dlp.extractor.walla import WallaIE
    from yt_dlp.extractor.godresource import GodResourceIE
    from yt_dlp.extractor.cammodels import CamModelsIE
    from yt_dlp.extractor.btvplus import BTVPlusIE
    from yt_dlp.extractor.digiteka import DigitekaIE
    from yt_dlp.extractor.hollywoodreporter import HollywoodReporterIE, HollywoodReporterPlaylistIE
    from yt_dlp.extractor.xnxx import XNXXIE
    from yt_dlp.extractor.telemb import TeleMBIE
    from yt_dlp.extractor.xminus import XMinusIE
    from yt_dlp.extractor.bitmovin import BitmovinIE
    from yt_dlp.extractor.screencastomatic import ScreencastOMaticIE
    from yt_dlp.extractor.flextv import FlexTVIE
    from yt_dlp.extractor.giantbomb import GiantBombIE
    return {
        'dhm': (DHMIE, 'http://www.dhm.de/filmarchiv/die-filme/the-marshallplan-at-work-in-west-germany/'),
        'muenchentv': (MuenchenTVIE, 'http://www.muenchen.tv/livestream/'),
        'lci': (LCIIE, 'https://www.tf1info.fr/replay-lci/videos/video-24h-pujadas-du-vendredi-24-mai-6708-2300831.html'),
        'drtalks': (DrTalksIE, 'https://drtalks.com/videos/six-pillars-of-resilience-tools-for-managing-stress-and-flourishing/'),
        'lcp': (LcpIE, 'http://www.lcp.fr/emissions/277792-les-volontaires'),
        'lcp_noframe': (LcpIE, 'http://www.lcp.fr/emissions/277792-no-frame'),
        'lcpplay': (LcpPlayIE, 'http://play.lcp.fr/embed/327336/131064/darkmatter/0'),
        'telemundo': (TelemundoIE, 'https://www.telemundo.com/noticias/noticias-telemundo-en-la-noche/empleo/video/esta-aplicacion-gratuita-esta-ayudando-los-latinos-encontrar-trabajo-en-estados-unidos-tmvo9829325'),
        'freesound': (FreesoundIE, 'http://www.freesound.org/people/miklovan/sounds/194503/'),
        'monstersiren': (MonsterSirenHypergryphMusicIE, 'https://monster-siren.hypergryph.com/music/514562'),
        'sunporno': (SunPornoIE, 'http://www.sunporno.com/videos/807778/'),
        'podomatic': (PodomaticIE, 'http://scienceteachingtips.podomatic.com/entry/2009-01-02T16_03_35-08_00'),
        'hellporno': (HellPornoIE, 'http://hellporno.com/videos/dixie-is-posing-with-naked-ass-very-erotic/'),
        'xxxymovies': (XXXYMoviesIE, 'http://xxxymovies.com/videos/138669/ecstatic-orgasm-sofcore/'),
        'massengeschmacktv': (MassengeschmackTVIE, 'https://massengeschmack.tv/play/fktv202'),
        'alphaporno': (AlphaPornoIE, 'http://www.alphaporno.com/videos/sensual-striptease-porn-with-samantha-alexandra/'),
        'radiojavan': (RadioJavanIE, 'http://www.radiojavan.com/videos/video/chaartaar-ashoobam'),
        'owncloud': (OwnCloudIE, 'https://ruhr-uni-bochum.sciebo.de/s/wWhqZzh9jTumVFN'),
        'dtube': (DTubeIE, 'https://d.tube/#!/v/broncnutz/x380jtr1'),
        'veo': (VeoIE, 'https://app.veo.co/matches/20201027-last-period/'),
        'walla': (WallaIE, 'http://vod.walla.co.il/movie/2642630/one-direction-all-for-one'),
        'godresource': (GodResourceIE, 'https://new.godresource.com/video/A01mTKjyf6w'),
        'cammodels': (CamModelsIE, 'https://www.cammodels.com/cam/AutumnKnight/'),
        'btvplus': (BTVPlusIE, 'https://btvplus.bg/produkt/predavaniya/67271/btv-reporterite/btv-reporterite-12-07-2025-g'),
        'digiteka': (DigitekaIE, 'https://www.ultimedia.com/default/index/videogeneric/id/3x5x55k'),
        'hollywoodreporter': (HollywoodReporterIE, 'https://www.hollywoodreporter.com/video/chris-pine-michelle-rodriguez-dungeons-dragons-cast-directors-on-what-it-took-to-make-film-sxsw-2023/'),
        'hollywoodreporter_playlist': (HollywoodReporterPlaylistIE, 'https://www.hollywoodreporter.com/vcategory/heat-vision-breakdown-57822/'),
        'xnxx': (XNXXIE, 'http://www.xnxx.com/video-55awb78/skyrim_test_video'),
        'telemb': (TeleMBIE, 'http://www.telemb.be/mons-cook-with-danielle-des-cours-de-cuisine-en-anglais-_d_13466.html'),
        'xminus': (XMinusIE, 'http://x-minus.org/track/4542/%D0%BF%D0%B5%D1%81%D0%B5%D0%BD%D0%BA%D0%B0-%D1%88%D0%BE%D1%84%D0%B5%D1%80%D0%B0.html'),
        'bitmovin': (BitmovinIE, 'https://streams.bitmovin.com/cqkl1t5giv3lrce7pjbg/embed'),
        'screencastomatic': (ScreencastOMaticIE, 'http://screencast-o-matic.com/watch/c2lD3BeOPl'),
        'flextv': (FlexTVIE, 'https://www.flextv.co.kr/channels/231638/live'),
        'giantbomb': (GiantBombIE, 'http://www.giantbomb.com/videos/quick-look-destiny-the-dark-below/2300-9782/'),
    }[cls]


class _DummyResp:
    def close(self):
        pass


class _DummyOpener:
    def open(self, url, timeout=None):
        return _DummyResp()


def main():
    # DTube checks each format URL with the downloader opener; stub it so
    # no real network is touched.
    from yt_dlp.YoutubeDL import YoutubeDL
    YoutubeDL._opener = property(lambda self: _DummyOpener())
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
