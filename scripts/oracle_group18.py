"""Oracle for the C++ group18 port: run Python yt-dlp's real extractors
on the same fixtures the C++ tests embed, and dump JSON.

Usage: python3 cpp/scripts/oracle_group18.py [case ...]
"""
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

ALLSTAR_CLIP = {"_id": "64482c2da9eec30008a67d1b", "clipImageSource": "/img/src.png",
                "clipImageThumb": "/img/thumb.jpg", "clipLink": "/clips/abc/file.mp4",
                "clipTitle": "4K on Inferno", "createdDate": 1682451501000,
                "shareId": "64482c2da9eec30008a67d1b",
                "user": {"_id": "62b8bdfc9021052f7905882d"}, "username": "chrk.",
                "views": 123, "clipLength": 20, "clipSizeBytes": 21199257}
ALLSTAR_CLIP2 = dict(ALLSTAR_CLIP, _id="64a1ec6b887f4c0008dc50b8",
                     clipTitle="AK-47 3K on Mirage", clipLength=16,
                     createdDate=1688333419000, shareId="8LJLY4JKB")
ALLSTAR_PROFILE = {"data": {"_id": "62b8bdfc9021052f7905882d",
                            "profile": {"username": "cherokee"}}}

BR_ARTICLE = {"article": {
    "title": "FSU Stat Projections", "author": {"name": "Team Stream Now "},
    "authorId": 3992341, "createdAt": "2015-06-15T20:16:52Z",
    "primaryPhoto": {"url": "https://cdn.example.com/br-photo.jpg", "width": 640, "height": 360},
    "commentsCount": 12, "hitCount": 3456,
    "video": {"type": "youtube.com", "id": "dQw4w9WgXcQ"}}}
BR_FEED = {"channel": {"item": {
    "guid": "8fd44c2f-3dc5-4821-9118-2c825a98c0e1", "title": "CMS title",
    "description": "CMS desc", "pubDate": "Thu, 23 Jul 2015 00:00:00 GMT",
    "media-group": {
        "media-content": [{"@attributes": {"url": "https://cdn.example.com/br-720.mp4",
                                           "type": "video/mp4", "bitrate": "2500",
                                           "fileSize": "1234567", "duration": "44"}}],
        "media-thumbnail": [{"@attributes": {"url": "https://cdn.example.com/br-thumb.jpg",
                                             "width": "640", "height": "360"}}]}}}}

ANT_WATCH_PAGE = """<html><head>
<meta property="og:description" content="Antenna description here">
</head><body>watch page</body></html>"""
ANT_API = {"url": "https://cdn.example.com/ant/index.m3u8", "title": "Antenna title",
           "thumb": "https://ant1media.azureedge.net/imgHandler/640/abc.jpg"}
ANT_API_MP4 = {"url": "https://cdn.example.com/ant-720.mp4", "title": "Embed title",
               "thumb": "https://ant1media.azureedge.net/imgHandler/640/def.jpg"}
ANT_ARTICLE_PAGE = """<html><head>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "NewsArticle", "headline": "Article headline", "datePublished": "2022-10-19T10:00:00+02:00"}</script>
</head><body>
<iframe src="https://www.antenna.gr/templates/pages/player?cid=3f_li_c_az_jw_y_u=&amp;w=670"></iframe>
</body></html>"""

BFMTV_PAGE = """<html><body>
<div class="video-block" data-video-id="6196747868001" data-account-id="876450610001" playerid="default">video</div>
</body></html>"""
BFMTV_ARTICLE_PAGE = """<html><head>
<meta property="og:title" content="BFMTV article title">
<meta property="og:description" content="BFMTV article desc">
</head><body>
<div data-video-id="6318445464112" data-account-id="876630703001" playerid="default">one</div>
<div data-video-id="6196747868001" data-account-id="876450610001" playerid="default">two</div>
</body></html>"""

BLERP_API = {"data": {"web": {"biteById": {
    "_id": "6320fe8745636cb4dd677a5a", "title": "Samsung Galaxy S8 Over the Horizon Ringtone 2016",
    "userKeywords": ["samsung", "galaxy", "s8"],
    "ownerObject": {"_id": "5fb81e51aa66ae000c395478", "username": "luminousaj"},
    "audio": {"mp3": {"url": "https://cdn.example.com/blerp.mp3"}}}}}}

BOXCAST_PAGE = """<html><head><title>BoxCast</title></head><body>
<script>var BOXCAST_PRELOAD = {"broadcast": {"data": {"id": "da1eqqgkacngd5djlqld", "name": "BoxCast title", "description": "BoxCast desc", "preview": "https://cdn.example.com/bc.jpg", "streamed_at": "2022-12-10T12:00:00Z", "account_name": "Children's Health Defense", "account_id": "re8w0v8hohhvpqtbskpe"}}, "view": {"data": {"status": "recorded", "playlist": "https://cdn.example.com/bc/index.m3u8"}}};
</script></body></html>"""

BPB_PAGE = """<html><head>
<script type="application/ld+json">{"@type": "VideoObject", "keywords": "Atomenergie,Endlager,Deutschland"}</script>
<meta name="author" content="Axel Schroeder">
<meta name="publisher" content="Bundeszentrale fuer politische Bildung">
<meta name="date" content="2020-09-21">
</head><body>
<h1 class="opening-header__title">Folge 1: Eine Einfuehrung<br>Series Name Here</h1>
<div class="opening-intro"><p>Intro paragraph one.</p></div>
<bpb-accordion-item><div class="text-content"><p>Accordion text.</p></div></bpb-accordion-item>
<bpb-player poster="/poster.jpg" :sources='[{"src": "https://cdn.example.com/bpb-high.mp4", "type": "video/mp4", "label": "1280x720"}, {"src": "https://cdn.example.com/bpb-low.mp4", "type": "video/mp4", "label": "640x360"}]'></bpb-player>
</body></html>"""

ACAST_EPISODE = {
    "id": "2a92b283-1a75-4ad8-8396-499c641de0d9", "episodeUrl": "2.raggarmordet-rosterurdetforflutna",
    "url": "https://cdn.example.com/acast/ep.mp3", "title": "2. Raggarmordet - Roster ur det forflutna",
    "description": "<p>Episode description</p>", "image": "https://cdn.example.com/acast.jpg",
    "publishDate": "2016-10-24T10:00:00Z", "duration": 2766, "contentLength": 123456,
    "season": 4, "episode": 2,
    "show": {"author": "Third Ear Studio", "title": "Spar"}}
ACAST_SHOW = {"id": "4efc5294-5385-4847-98bd-519799ce5786", "title": "Today in Focus",
              "description": "Show description", "author": "Guardian",
              "episodes": [dict(ACAST_EPISODE, show=None), dict(ACAST_EPISODE, id="ep2",
                                                                 title="Second episode")]}
ACAST_SHOW["episodes"][0].pop("show", None)

ACFUN_KSPLAY = {"adaptationSet": [{"representation": [
    {"url": "https://cdn.example.com/acf/index.m3u8", "frameRate": 30, "width": 1280,
     "height": 720, "avgBitrate": 2000000, "codecs": "avc1.64001f,mp4a.40.2"},
    {"url": "https://cdn.example.com/acf/index2.m3u8", "frameRate": 25, "width": 640,
     "height": 360, "avgBitrate": 800000, "codecs": "avc1.4d401e,mp4a.40.2"}]}]}
ACFUN_VIDEOINFO = {
    "title": "1 8 Sui Xian Zhuang", "coverUrl": "https://cdn.example.com/acf.jpg",
    "description": "AcFun description", "viewCount": 1000, "likeCountShow": 50,
    "commentCountShow": 7,
    "user": {"name": "chui zi game", "href": "51246077"},
    "tagList": [{"name": "tag1"}, {"name": "tag2"}],
    "videoList": [{"id": 111, "title": "Part 1"}, {"id": 222, "title": "Part 2"}],
    "currentVideoInfo": {"id": 222, "ksPlayJson": json.dumps(ACFUN_KSPLAY),
                         "durationMillis": 174208, "uploadTime": 1656403967000}}
ACFUN_PAGE = ("<html><body><script>window.videoInfo = " +
              json.dumps(ACFUN_VIDEOINFO, ensure_ascii=False) + ";</script></body></html>")
ACFUN_BANGUMI = {
    "hlVideoInfo": {"id": 333, "title": "HL title", "ksPlayJson": json.dumps(ACFUN_KSPLAY),
                    "durationMillis": 92091, "uploadTime": 1600243813000},
    "currentVideoInfo": {"id": 444, "ksPlayJson": json.dumps(ACFUN_KSPLAY),
                         "durationMillis": 760000, "uploadTime": 1545552185000},
    "bangumiId": 5023171, "bangumiTitle": "Season Title", "showTitle": "Show Title",
    "title": "Episode 5", "image": "https://cdn.example.com/acf-b.jpg",
    "commentCount": 9,
    "relatedBangumis": [{"id": 5023171}, {"id": 6065485}]}
ACFUN_BANGUMI_LIST = {"items": [{"videoId": 111}, {"videoId": 444}, {"videoId": 555}]}
ACFUN_BANGUMI_PAGE = ("<html><body><script>window.bangumiData = " +
                      json.dumps(ACFUN_BANGUMI, ensure_ascii=False) + ";</script>"
                      "<script>window.bangumiList = " +
                      json.dumps(ACFUN_BANGUMI_LIST) + ";</script></body></html>")

WYBORCZA_VIDEO = {"redirector": "http://redir.example.com/", "basePath": "/base/",
                  "files": {"standard": "std/p720.mp4", "high": "high/p1080.mp4",
                            "dash": "manifest.mpd"},
                  "title": "Wyborcza title", "lead": "Wyborcza lead", "signature": "Dorota Roman",
                  "imageUrl": "https://cdn.example.com/wyb.jpg", "duration": 2474}
WYBORCZA_PODCAST = {"url": "https://cdn.example.com/pod.mp3",
                    "title": "Cyfrodziewczyny. Kim byly pionierki polskiej informatyki ",
                    "description": "Podcast description", "imageUrl": "https://cdn.example.com/pod.jpg",
                    "duration": "1:01:24", "author": "Michal Nogas ",
                    "publishedDate": "17 stycznia 2021"}
TOKFM_META = [{"podcast_name": "TokFM title", "series_name": "Analizy"}]
TOKFM_SONG = {"link_ssl": "https://cdn.example.com/tokfm.mp3"}
TOKFM_SERIES = [{"series_name": "Analizy"}]
TOKFM_PODCASTS_P1 = [{"podcast_sharing_url": "https://audycje.tokfm.pl/podcast/91275,-one",
                      "podcast_name": "Pod one", "podcast_description": "Desc one",
                      "podcast_timestamp": 1600000000},
                     {"podcast_sharing_url": "https://audycje.tokfm.pl/podcast/91276,-two",
                      "podcast_name": "Pod two", "podcast_description": "Desc two",
                      "podcast_timestamp": 1600001000}]

ASOBI_VOD_META = {"id": "1ypp48qd32p", "title": "Asobi VOD title", "body": "<p>Asobi desc</p>",
                  "contents": {"video_thumb": {"url": "https://cdn.example.com/asobi.jpg"},
                               "video_id": "c123", "video_type": ["VOD"]},
                  "channel": {"name": "Idolmaster", "id": "idolmaster"},
                  "publishedAt": "2023-10-12T10:00:00Z", "updatedAt": "2023-10-27T10:00:00Z"}
ASOBI_LIVE_META = dict(ASOBI_VOD_META, id="live123", title="Asobi live title",
                       contents={"video_thumb": {"url": "https://cdn.example.com/asobi-live.jpg"},
                                 "video_id": "ev1", "video_type": ["LIVE"]},
                       period={"start": "2023-10-14T12:00:00Z"})
ASOBI_VOD = {"ex_content": {"streaming_url": "https://cdn.example.com/asobi/index.m3u8"}}
ASOBI_EVENT = {"data": {"Player_type": "player",
                        "Channel": {"Custom_live_url": "https://cdn.example.com/asobi-live/index.m3u8"}}}
ASOBI_TAG_PAGE = """<html><head>
<script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"data": {"name": "Tag playlist title"}}}}</script>
</head><body>tag page</body></html>"""
ASOBI_TAG_MEDIA = {"contents": [
    dict(ASOBI_VOD_META, id="media1", title="Media one"),
    dict(ASOBI_VOD_META, id="media2", title="Media two")]}

AUDIUS_HOSTS = {"data": ["https://discoveryprovider.audius.co"]}
AUDIUS_TRACK = {"id": "KKdy2", "title": "RADAR", "description": "Track desc",
                "duration": 318, "genre": "Trance",
                "artwork": {"150x150": "https://cdn.example.com/aud-150.jpg",
                            "480x480": "https://cdn.example.com/aud-480.jpg",
                            "1000x1000": "https://cdn.example.com/aud-1000.jpg"},
                "user": {"name": "voltra"}, "play_count": 100, "favorite_count": 10,
                "repost_count": 5}
AUDIUS_PLAYLIST = {"id": "DNvjN", "playlist_name": "test playlist",
                   "description": "Test description"}
AUDIUS_PLAYLIST_TRACKS = [{"id": "t1"}, {"id": "t2"}]
AUDIUS_PROFILE = [{"id": "ezRo7", "bio": "TAMALE"}]

BANBYE_VIDEO = {"title": "BanBye title", "desc": "BanBye desc",
                "channel": {"name": "wRealu24"}, "channelId": "ch_wrealu24",
                "publishedAt": "2022-03-18T10:00:00Z", "duration": 1931,
                "tags": ["tag1", "tag2"], "likes": 10, "dislikes": 1, "views": 100,
                "commentCount": 3}
BANBYE_URL = {"src": {
    "hls": {"masterPlaylist": "https://cdn.example.com/bb/index.m3u8"},
    "mp4": {"levels": {"720": "https://cdn.example.com/bb-720.mp4",
                       "1080": "https://cdn.example.com/bb-1080.mp4"}}}}
BANBYE_PLAYLIST = {"videoIds": ["v_aaa", "v_bbb"], "name": "Krzysztof Karon"}
BANBYE_CHANNEL = {"videoCount": 2, "name": "wRealu24", "description": "Channel desc"}
BANBYE_CHANNEL_VIDEOS = {"items": [{"_id": "v_aaa"}, {"_id": "v_bbb"}]}

BSKY_AUTHOR = {"did": "did:plc:z72i7hdynmk6r22z27h6tvur", "handle": "bsky.app",
               "displayName": "Bluesky"}
BSKY_POST = {
    "uri": "at://did:plc:z72i7hdynmk6r22z27h6tvur/app.bsky.feed.post/3l3vgf77uco2g",
    "author": BSKY_AUTHOR,
    "record": {"text": "Bluesky now has video! Update your app to version 1.91 or refresh on the web to watch."},
    "indexedAt": "2024-09-11T10:00:00Z", "likeCount": 11, "repostCount": 22, "replyCount": 33,
    "labels": [{"val": "sexual"}],
    "embed": {"$type": "app.bsky.embed.video#view",
              "playlist": "https://cdn.example.com/bsky/index.m3u8",
              "cid": "bafkreicid1", "thumbnail": "https://cdn.example.com/bsky-thumb.jpg",
              "alt": "Bluesky video feature announcement",
              "aspectRatio": {"width": 1280, "height": 720}}}
BSKY_POST_EXTERNAL = {
    "uri": "at://did:plc:xxx/app.bsky.feed.post/3l7gqcfes742o",
    "author": {"did": "did:plc:yyy", "handle": "yunayuispink.bsky.social", "displayName": "yunayu"},
    "record": {"text": "external post"},
    "indexedAt": "2024-10-26T10:00:00Z", "likeCount": 1, "repostCount": 2, "replyCount": 3,
    "embed": {"external": {"uri": "https://www.youtube.com/watch?v=XxK3t_5V3ao"}}}
BSKY_POST_RECORD = {
    "uri": "at://did:plc:zzz/app.bsky.feed.post/3l7gv55dc2o2w",
    "author": {"did": "did:plc:zzz", "handle": "purpleicetea.bsky.social",
               "displayName": "Purple.Ice.Tea"},
    "record": {"text": "top level text"},
    "indexedAt": "2024-10-26T10:00:00Z", "likeCount": 1, "repostCount": 2, "replyCount": 3,
    "embed": {"record": {"record": {
        "value": {"text": "quoted video post"},
        "author": {"did": "did:plc:qqq", "handle": "thafnine.net", "displayName": "T9"},
        "embeds": [{"playlist": "https://cdn.example.com/bsky2/index.m3u8",
                    "cid": "bafkreicid2", "thumbnail": "https://cdn.example.com/bsky2-thumb.jpg",
                    "alt": "quoted alt"}]}}}}
BSKY_DID_DOC = {"service": [{"type": "AtprotoPersonalDataServer",
                             "serviceEndpoint": "https://pds.example.com"}]}

BOOSTY_POST = {
    "title": "Ban? A! Ban! (Phasmophobia)", "hasAccess": True,
    "user": {"name": "Kuplinov", "id": 7958701},
    "createdAt": 1655031975, "publishTime": 1655049000, "updatedAt": 1743328648,
    "tags": [{"title": "kuplinov"}, {"title": "phasmophobia"}],
    "count": {"likes": 42},
    "data": [{"type": "ok_video", "id": "d7473824-352e-48e2-ae53-d4aa39459968",
              "title": "Ban? A! Ban! (Phasmophobia)", "duration": 105, "viewsCounter": 1000,
              "preview": "https://cdn.example.com/boosty-preview.jpg",
              "playerUrls": {
                  "hls": {"url": "https://cdn.example.com/boosty/index.m3u8", "type": "hls"},
                  "dash": {"url": "https://cdn.example.com/boosty/manifest.mpd", "type": "dash"},
                  "high": {"url": "https://cdn.example.com/boosty-high.mp4", "type": "high"}}}]}
BOOSTY_POST_VIDEO = dict(BOOSTY_POST, data=[
    {"type": "video", "url": "https://www.youtube.com/watch?v=-37FW_YQ3B4"}])
BOOSTY_POST_MULTI = dict(BOOSTY_POST, data=[
    dict(BOOSTY_POST["data"][0], id="vid-one"),
    dict(BOOSTY_POST["data"][0], id="vid-two")])


PAGES = {
    'https://www.antenna.gr/watch/1643812/oi-prodotes-epeisodio-01': ANT_WATCH_PAGE,
    'https://www.ant1news.gr/afieromata/article/549468/x': ANT_ARTICLE_PAGE,
    'https://www.bfmtv.com/politique/emmanuel-macron-x_VN-202010020146.html': BFMTV_PAGE,
    'https://www.bfmtv.com/en-direct/': BFMTV_PAGE,
    'https://www.bfmtv.com/sante/x_AV-202101060198.html': BFMTV_ARTICLE_PAGE,
    'https://boxcast.tv/view-embed/ozmq5eclj50ujl4bmpwx': BOXCAST_PAGE,
    'http://www.bpb.de/mediathek/297/x': BPB_PAGE,
    'https://www.acfun.cn/v/ac35457073': ACFUN_PAGE,
    'https://www.acfun.cn/bangumi/aa6002917_36188_1745457?ac=2': ACFUN_BANGUMI_PAGE,
    'https://www.acfun.cn/bangumi/aa5023171_36188_1750645': ACFUN_BANGUMI_PAGE,
    'https://asobichannel.asobistore.jp/tag/bjhh-nbcja': ASOBI_TAG_PAGE,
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
        print('REQ:', repr(url), 'DATA:', repr(data)[:400], file=sys.stderr)
    url = url.split('#', 1)[0]
    body = ''
    if isinstance(data, (bytes, bytearray)):
        body = data.decode('utf-8', 'replace')
    elif isinstance(data, str):
        body = data
    if url.startswith('https://a1.allstar.gg/graphql'):
        if 'getMontage' in body:
            return FakeResponse(_j({'data': {'video': ALLSTAR_CLIP2}}), url)
        if '"page": 2' in body or '"page":2' in body:
            return FakeResponse(_j({'data': {'videos': {'data': []}}}), url)
        if 'clips(' in body or 'montages(' in body:
            return FakeResponse(_j({'data': {'videos': {'data': [ALLSTAR_CLIP, ALLSTAR_CLIP2]}}}), url)
        return FakeResponse(_j({'data': {'video': ALLSTAR_CLIP}}), url)
    if url.startswith('https://api.allstar.gg/v1/users/profile/'):
        return FakeResponse(_j(ALLSTAR_PROFILE), url)
    if url.startswith('http://api.bleacherreport.com/api/v1/articles/'):
        return FakeResponse(_j(BR_ARTICLE), url)
    if url.startswith('http://vid.bleacherreport.com/videos/'):
        return FakeResponse(_j(BR_FEED), url)
    if url.startswith('https://www.antenna.gr/templates/data/player'):
        return FakeResponse(_j(ANT_API), url)
    if url.startswith('https://www.antenna.gr/templates/data/jsonPlayer'):
        return FakeResponse(_j(ANT_API_MP4), url)
    if url.startswith('https://www.antenna.gr/templates/pages/player'):
        return FakeResponse('', url)
    if url.startswith('https://api.blerp.com/graphql'):
        return FakeResponse(_j(BLERP_API), url)
    if url.startswith('https://feeder.acast.com/api/v1/shows/sparpodcast/episodes/'):
        return FakeResponse(_j(ACAST_EPISODE), url)
    if url.startswith('https://feeder.acast.com/api/v1/shows/todayinfocus'):
        return FakeResponse(_j(ACAST_SHOW), url)
    if url.startswith('https://wyborcza.pl/api-video/'):
        return FakeResponse(_j(WYBORCZA_VIDEO), url)
    if url.startswith('https://wyborcza.pl/api/podcast'):
        return FakeResponse(_j(WYBORCZA_PODCAST), url)
    if url.startswith('https://audycje.tokfm.pl/getp/'):
        return FakeResponse(_j(TOKFM_META), url)
    if url.startswith('https://api.podcast.radioagora.pl/api4/getSongUrl'):
        return FakeResponse(_j(TOKFM_SONG), url)
    if url.startswith('https://api.podcast.radioagora.pl/api4/getSeries'):
        return FakeResponse(_j(TOKFM_SERIES), url)
    if url.startswith('https://api.podcast.radioagora.pl/api4/getPodcasts'):
        if 'offset=30' in url:
            return FakeResponse('[]', url)
        return FakeResponse(_j(TOKFM_PODCASTS_P1), url)
    if url.startswith('https://channel.microcms.io/api/v1/media/1ypp48qd32p'):
        return FakeResponse(_j(ASOBI_VOD_META), url)
    if url.startswith('https://channel.microcms.io/api/v1/media/live123'):
        return FakeResponse(_j(ASOBI_LIVE_META), url)
    if url.startswith('https://channel.microcms.io/api/v1/media?'):
        return FakeResponse(_j(ASOBI_TAG_MEDIA), url)
    if url.startswith('https://asobichannel-api.asobistore.jp/api/v1/vspf/token'):
        return FakeResponse('"tok123"', url)
    if url.startswith('https://survapi.channel.or.jp/proxy/v1/contents/c123/get_by_cuid'):
        return FakeResponse(_j(ASOBI_VOD), url)
    if url.startswith('https://survapi.channel.or.jp/ex/events/ev1'):
        return FakeResponse(_j(ASOBI_EVENT), url)
    if url.startswith('https://api.audius.co/'):
        return FakeResponse(_j(AUDIUS_HOSTS), url)
    if url.startswith('https://discoveryprovider.audius.co/v1/resolve'):
        if 'playlist' in url:
            return FakeResponse(_j({'data': [AUDIUS_PLAYLIST]}), url)
        return FakeResponse(_j({'data': AUDIUS_TRACK}), url)
    if url.startswith('https://discoveryprovider.audius.co/v1/tracks/9RWlo'):
        return FakeResponse(_j({'data': AUDIUS_TRACK}), url)
    if url.startswith('https://discoveryprovider.audius.co/v1/playlists/DNvjN/tracks'):
        return FakeResponse(_j({'data': AUDIUS_PLAYLIST_TRACKS}), url)
    if url.startswith('https://discoveryprovider.audius.co/v1/full/users/handle/pzl/tracks'):
        return FakeResponse(_j({'data': AUDIUS_PLAYLIST_TRACKS}), url)
    if url.startswith('https://discoveryprovider.audius.co/v1/full/users/handle/pzl'):
        return FakeResponse(_j({'data': AUDIUS_PROFILE}), url)
    if url.startswith('https://api.banbye.com/videos/v_ytfmvkVYLE8T/url'):
        return FakeResponse(_j(BANBYE_URL), url)
    if url.startswith('https://api.banbye.com/videos/v_ytfmvkVYLE8T'):
        return FakeResponse(_j(BANBYE_VIDEO), url)
    if url.startswith('https://api.banbye.com/playlists/p_Ld82N6gBw_OJ'):
        return FakeResponse(_j(BANBYE_PLAYLIST), url)
    if url.startswith('https://api.banbye.com/channels/ch_wrealu24'):
        return FakeResponse(_j(BANBYE_CHANNEL), url)
    if url.startswith('https://api.banbye.com/videos?') or url.startswith('https://api.banbye.com/videos'):
        if 'channelId=ch_wrealu24' in url:
            return FakeResponse(_j(BANBYE_CHANNEL_VIDEOS), url)
    if url.startswith('https://public.api.bsky.app/xrpc/app.bsky.feed.getPostThread'):
        if '3l7gqcfes742o' in url:
            return FakeResponse(_j({'thread': {'post': BSKY_POST_EXTERNAL}}), url)
        if '3l7gv55dc2o2w' in url:
            return FakeResponse(_j({'thread': {'post': BSKY_POST_RECORD}}), url)
        return FakeResponse(_j({'thread': {'post': BSKY_POST}}), url)
    if url.startswith('https://plc.directory/did:plc:z72i7hdynmk6r22z27h6tvur'):
        return FakeResponse(_j(BSKY_DID_DOC), url)
    if url.startswith('https://plc.directory/'):
        return FakeResponse(_j({}), url)
    if url.startswith('https://api.boosty.to/v1/blog/kuplinov/post/e55d050c'):
        return FakeResponse(_j(BOOSTY_POST), url)
    if url.startswith('https://api.boosty.to/v1/blog/futuremusicproduction/post/32a8cae2'):
        return FakeResponse(_j(BOOSTY_POST_VIDEO), url)
    if url.startswith('https://api.boosty.to/v1/blog/maddyson/post/0c652798'):
        return FakeResponse(_j(BOOSTY_POST_MULTI), url)
    if url.startswith('https://cdn.example.com/bb/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/bsky/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/bsky2/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/bc/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/asobi/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/asobi-live/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/boosty/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/ant/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/acf/index.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/acf/index2.m3u8'):
        return FakeResponse(M3U8_MASTER, url)
    if url.startswith('https://cdn.example.com/boosty/manifest.mpd'):
        return FakeResponse(MPD, url)
    if url.startswith('https://redir.example.com/base/manifest.mpd'):
        return FakeResponse(MPD, url)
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
    return json.dumps(materialize(obj), indent=1, sort_keys=True, default=str, ensure_ascii=False)


def get_ie(cls):
    from yt_dlp.extractor.allstar import AllstarIE, AllstarProfileIE
    from yt_dlp.extractor.amp import AMPIE
    from yt_dlp.extractor.bleacherreport import BleacherReportIE, BleacherReportCMSIE
    from yt_dlp.extractor.antenna import AntennaGrWatchIE, Ant1NewsGrArticleIE, Ant1NewsGrEmbedIE
    from yt_dlp.extractor.bfmtv import BFMTVIE, BFMTVLiveIE, BFMTVArticleIE
    from yt_dlp.extractor.blerp import BlerpIE
    from yt_dlp.extractor.boxcast import BoxCastVideoIE
    from yt_dlp.extractor.bpb import BpbIE
    from yt_dlp.extractor.acast import ACastIE, ACastChannelIE
    from yt_dlp.extractor.acfun import AcFunVideoIE, AcFunBangumiIE
    from yt_dlp.extractor.agora import (WyborczaVideoIE, WyborczaPodcastIE,
                                        TokFMPodcastIE, TokFMAuditionIE)
    from yt_dlp.extractor.asobichannel import AsobiChannelIE, AsobiChannelTagURLIE
    from yt_dlp.extractor.audius import AudiusIE, AudiusTrackIE, AudiusPlaylistIE, AudiusProfileIE
    from yt_dlp.extractor.banbye import BanByeIE, BanByeChannelIE
    from yt_dlp.extractor.bluesky import BlueskyIE
    from yt_dlp.extractor.boosty import BoostyIE
    return {
        'allstar_clip': (AllstarIE, 'https://allstar.gg/clip?clip=64482c2da9eec30008a67d1b'),
        'allstar_profile': (AllstarProfileIE, 'https://allstar.gg/profile?user=62b8bdfc9021052f7905882d'),
        'bleacherreport': (BleacherReportIE, 'http://bleacherreport.com/articles/2496438-fsu-stat-projections'),
        'bleacherreport_cms': (BleacherReportCMSIE, 'http://bleacherreport.com/video_embed?id=8fd44c2f-3dc5-4821-9118-2c825a98c0e1'),
        'antenna_watch': (AntennaGrWatchIE, 'https://www.antenna.gr/watch/1643812/oi-prodotes-epeisodio-01'),
        'antenna_article': (Ant1NewsGrArticleIE, 'https://www.ant1news.gr/afieromata/article/549468/x'),
        'antenna_embed': (Ant1NewsGrEmbedIE, 'https://www.antenna.gr/templates/pages/player?cid=3f_li_c_az_jw_y_u=&w=670&h=377'),
        'bfmtv': (BFMTVIE, 'https://www.bfmtv.com/politique/emmanuel-macron-x_VN-202010020146.html'),
        'bfmtv_live': (BFMTVLiveIE, 'https://www.bfmtv.com/en-direct/'),
        'bfmtv_article': (BFMTVArticleIE, 'https://www.bfmtv.com/sante/x_AV-202101060198.html'),
        'blerp': (BlerpIE, 'https://blerp.com/soundbites/6320fe8745636cb4dd677a5a'),
        'boxcast': (BoxCastVideoIE, 'https://boxcast.tv/view-embed/ozmq5eclj50ujl4bmpwx'),
        'bpb': (BpbIE, 'http://www.bpb.de/mediathek/297/x'),
        'acast': (ACastIE, 'https://shows.acast.com/sparpodcast/episodes/2.raggarmordet-rosterurdetforflutna'),
        'acast_channel': (ACastChannelIE, 'https://www.acast.com/todayinfocus'),
        'acfun': (AcFunVideoIE, 'https://www.acfun.cn/v/ac35457073'),
        'acfun_bangumi': (AcFunBangumiIE, 'https://www.acfun.cn/bangumi/aa6002917_36188_1745457?ac=2'),
        'acfun_bangumi2': (AcFunBangumiIE, 'https://www.acfun.cn/bangumi/aa5023171_36188_1750645'),
        'wyborcza_video': (WyborczaVideoIE, 'https://wyborcza.pl/video/26207634'),
        'wyborcza_podcast': (WyborczaPodcastIE, 'https://wyborcza.pl/podcast/0,172673.html?podcast=100720'),
        'wyborcza_podcast_playlist': (WyborczaPodcastIE, 'https://wyborcza.pl/podcast'),
        'tokfm_podcast': (TokFMPodcastIE, 'https://audycje.tokfm.pl/podcast/91275,-x'),
        'tokfm_audition': (TokFMAuditionIE, 'https://audycje.tokfm.pl/audycja/218,Analizy'),
        'asobi_vod': (AsobiChannelIE, 'https://asobichannel.asobistore.jp/watch/1ypp48qd32p'),
        'asobi_live': (AsobiChannelIE, 'https://asobichannel.asobistore.jp/watch/live123'),
        'asobi_tag': (AsobiChannelTagURLIE, 'https://asobichannel.asobistore.jp/tag/bjhh-nbcja'),
        'audius_track': (AudiusIE, 'https://audius.co/voltra/radar-103692'),
        'audius_track_id': (AudiusTrackIE, 'audius:9RWlo'),
        'audius_playlist': (AudiusPlaylistIE, 'https://audius.co/test_acc/playlist/test-playlist-22910'),
        'audius_profile': (AudiusProfileIE, 'https://audius.co/pzl/'),
        'banbye': (BanByeIE, 'https://banbye.com/watch/v_ytfmvkVYLE8T'),
        'banbye_playlist': (BanByeIE, 'https://banbye.com/watch/v_2JjQtqjKUE_F?playlistId=p_Ld82N6gBw_OJ'),
        'banbye_channel': (BanByeChannelIE, 'https://banbye.com/channel/ch_wrealu24'),
        'bluesky': (BlueskyIE, 'https://bsky.app/profile/bsky.app/post/3l3vgf77uco2g'),
        'bluesky_external': (BlueskyIE, 'https://bsky.app/profile/yunayuispink.bsky.social/post/3l7gqcfes742o'),
        'bluesky_record': (BlueskyIE, 'https://bsky.app/profile/purpleicetea.bsky.social/post/3l7gv55dc2o2w'),
        'boosty': (BoostyIE, 'https://boosty.to/kuplinov/posts/e55d050c-e3bb-4873-a7db-ac7a49b40c38'),
        'boosty_video': (BoostyIE, 'https://boosty.to/futuremusicproduction/posts/32a8cae2-3252-49da-b285-0e014bc6e565'),
        'boosty_multi': (BoostyIE, 'https://boosty.to/maddyson/posts/0c652798-3b35-471f-8b48-a76a0b28736f'),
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
