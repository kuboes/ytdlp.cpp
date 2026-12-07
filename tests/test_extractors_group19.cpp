// Tests for src/extractors_group19.cpp (site extractors, group 19).
// The fetcher serves canned pages, so no real site is contacted.
// Fixtures are the same canned pages/JSON as in
// cpp/scripts/oracle_group19.py; expected values are from
// cpp/scripts/oracle_group19.out (fresh run).
#include "extractor_base.hpp"
#include "extractors_group19.hpp"
#include "utils_url.hpp"

#include <functional>
#include <memory>
#include <set>
#include <string>

#include "test_common.hpp"

using namespace ytdlp;

static const char* kAbcAudioPage = R"JSON(<html><head>
<meta property="og:title" content="NAB lifts interest rates, following Westpac and CBA - ABC listen">
<meta property="og:description" content="ABC audio description">
<meta property="og:image" content="https://live-production.example.com/thumb.jpg">
</head><body>
<a href="https://abcmedia.example.com/audio.mp3" data-duration="123" title="Download audio directly">dl</a>
</body></html>)JSON";

static const char* kAbcIview = R"JSON({"title": "Series 1 Ep 1 Wood For The Trees", "seriesTitle": "Utopia", "description": "Utopia episode desc", "thumbnail": "https://cdn.iview.abc.net.au/thumbs/i/co/CO1211V001S00_5ad8353f4df09_1280.jpg", "eventDuration": 1800, "pubDate": "2023-07-26 10:00:00", "episodeHouseNumber": "CO1211V001S00", "seriesHouseNumber": "CO1211V", "channel": "abc1", "playlist": [{"type": "program", "streams": {"hls": {"1080": "https://cdn.example.com/iview/1080.m3u8", "720": "https://cdn.example.com/iview/720.m3u8", "sd": "https://cdn.example.com/iview/sd.m3u8"}}, "captions": {"src-vtt": "https://cdn.example.com/iview/cap.vtt"}}]})JSON";

static const char* kAbcShowseriesPage = R"JSON(<html><head><title>Upper Middle Bogan</title></head><body>
<script>window.__INITIAL_STATE__ = '{"route": {"pageData": {"_embedded": {"highlightVideo": {"shareUrl": "https://iview.abc.net.au/show/upper-middle-bogan/series/1/video/CO1108V001S00"}, "selectedSeries": {"id": "124870-1", "title": "Series 1", "description": "Umb series desc", "showTitle": "Upper Middle Bogan", "thumbnail": {"images": [{"name": "seriesThumbnail", "url": "https://cdn.example.com/umb.jpg"}]}, "_embedded": {"videoEpisodes": {"items": [{"shareUrl": "https://iview.abc.net.au/show/upper-middle-bogan/series/1/video/CO1108V001S00"}, {"shareUrl": "https://iview.abc.net.au/show/upper-middle-bogan/series/1/video/CO1108V002S00"}]}}}}}}}';</script>
</body></html>)JSON";

static const char* kAbcSourcesPage = R"JSON(<html><head>
<meta property="og:title" content="WWI Centenary - Behind The News">
<meta property="og:description" content="ABC video description">
<meta property="og:image" content="https://live-production.example.com/thumb2.jpg">
</head><body>
<script>inlineVideoData.push({"url": "https://abcmedia.example.com/v_720.mp4", "height": 720, "width": 1280, "bitrate": 2500, "filesize": 123456, "contentType": "video/mp4", "label": "720"});</script>
</body></html>)JSON";

static const char* kAbcYtPage = R"JSON(<html><head>
<meta property="og:title" content="Fortnite Banned">
<meta property="og:description" content="ABC yt desc">
</head><body>
<a href="http://www.youtube.com/watch?v=tDL8Ld4dK_8"><span><strong>External Link:</strong></span></a>
</body></html>)JSON";

static const char* kAdnConfig = R"JSON({"player": {"image": "https://cdn.example.com/adn.jpg", "options": {"user": {"hasAccess": true, "refreshToken": "refreshtok", "refreshTokenUrl": "https://gw.api.animationdigitalnetwork.fr/player/refresh/token"}, "video": {"url": "https://gw.api.animationdigitalnetwork.fr/player/video/9841/link", "startDate": "2019-01-01T00:00:00Z"}}}})JSON";

static const char* kAdnLinks = R"JSON({"links": {"streaming": {"vf": {"1080p": "https://lb.example.com/adn/vf1080", "720p": "https://lb.example.com/adn/vf720"}, "vostfr": {"720p": "https://lb.example.com/adn/vost720"}}}, "metadata": {"title": "Fruits Basket - Episode 1", "subtitle": "A ce soir !", "summary": "ADN summary", "rating": 4.5}, "video": {"image": "https://cdn.example.com/adn-video.jpg", "duration": 1436}})JSON";

static const char* kAdnToken = R"JSON({"token": "adntoken123"})JSON";

static const char* kAdnVideo = R"JSON({"video": {"summary": "ADN video summary", "name": "Episode 1", "shortNumber": 1, "season": 1, "releaseDate": "2019-04-05", "rating": 4.5, "commentsCount": 12, "show": {"title": "Fruits Basket"}}})JSON";

static const char* kBibelLivePage = R"JSON(<html><body><script>var data = {\"video\": {\"src\": [\"https://cdn.example.com/bibel/live.m3u8\"], \"title\": \"Bibel TV live\", \"poster\": \"https://streampreview.bibeltv.de/bibeltv.webp\"}};</script></body></html>)JSON";

static const char* kBibelNextjs = R"JSON({"props": {"pageProps": {"videoPageData": {"videos": [{"crn": "344436", "id": "344436", "title": "Alte Wege", "description": "BibelTV desc", "duration": 150000, "schedulingStart": "2023-03-03T10:00:00Z", "seasonNumber": 1, "episodeNumber": 1, "viewCount": 100, "likeCount": 5, "images": [{"url": "https://bibeltv.imgix.net/thumb.jpg"}]}]}, "seriePageData": {"title": "Ein Wunder fuer jeden Tag", "description": "<p>Series desc</p>", "videos": [{"crn": "111", "slug": "vid-one", "title": "Vid One", "description": "d1", "duration": 60000, "schedulingStart": "2023-01-01T10:00:00Z", "images": []}, {"crn": "222", "slug": "vid-two", "title": "Vid Two", "description": "d2", "duration": 60000, "schedulingStart": "2023-01-02T10:00:00Z", "images": []}]}}}})JSON";

static const char* kBibelPage = R"JSON(<html><head><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"videoPageData": {"videos": [{"crn": "344436", "id": "344436", "title": "Alte Wege", "description": "BibelTV desc", "duration": 150000, "schedulingStart": "2023-03-03T10:00:00Z", "seasonNumber": 1, "episodeNumber": 1, "viewCount": 100, "likeCount": 5, "images": [{"url": "https://bibeltv.imgix.net/thumb.jpg"}]}]}, "seriePageData": {"title": "Ein Wunder fuer jeden Tag", "description": "<p>Series desc</p>", "videos": [{"crn": "111", "slug": "vid-one", "title": "Vid One", "description": "d1", "duration": 60000, "schedulingStart": "2023-01-01T10:00:00Z", "images": []}, {"crn": "222", "slug": "vid-two", "title": "Vid Two", "description": "d2", "duration": 60000, "schedulingStart": "2023-01-02T10:00:00Z", "images": []}]}}}}</script></head><body></body></html>)JSON";

static const char* kBibelVideoApi = R"JSON({"video": {"videoUrls": [{"src": "https://cdn.example.com/bibel/index.m3u8"}, {"src": "https://cdn.example.com/bibel/video.mp4"}]}})JSON";

static const char* kBoxFile = R"JSON({"name": "Garber   St. Louis will be 28th MLS team  +scarving.mp4", "description": "Box file desc", "created_at": "2019-08-20T10:00:00Z", "created_by": {"name": "", "id": "235196876"}, "representations": {"entries": [{"representation": "dash", "content": {"url_template": "https://dl.boxcloud.com/api/2.0/internal_files/510727257538/content/{+asset_path}"}}, {"representation": "mp4", "content": {"url_template": "https://dl.boxcloud.com/file.mp4"}}]}})JSON";

static const char* kBoxPage = R"JSON(<html><head><title>Box</title></head><body>
<script>Box.postStreamData = {"/app-api/enduserapp/shared-item": {"itemType": "file", "itemID": 510727257538}};</script>
<script>Box.config = {"requestToken": "reqtok123"};</script>
</body></html>)JSON";

static const char* kBoxPageFileid = R"JSON(<html><head><title>Box</title></head><body>
<script>Box.config = {"requestToken": "reqtok456"};</script>
</body></html>)JSON";

static const char* kBpalaContent = R"JSON({"title": "Physical World, Units and Measurements  - 1", "cover_image": "https://d1j3vi2u94ebt0.cloudfront.net/cover.png", "video": {"streams": [{"id": 23577, "url": "https://cdn.example.com/bpala/index.m3u8"}, {"id": 23578, "url": ""}]}})JSON";

static const char* kBpalaPage = R"JSON(<html><body><script>var user = {"username": "testuser"};</script></body></html>)JSON";

static const char* kBpJrPage = R"JSON(<html><body><script>
var content = {"category": {"unit": {"topic": {"EntryID": "347", "name": "Emotions",
"title": "Feelings", "synopsis": "Jr synopsis",
"movies": {"high": "health/feelingsandsel/emotions/high", "low": "health/feelingsandsel/emotions/low"}}}}};
</script><script>var player = {ec_token: 'jrtok99'};</script></body></html>)JSON";

static const char* kBpMovie = R"JSON({"data": {"access": {"allow": true, "reason": ""}, "topic": {"topic_id": "1f3259fa457292b4", "name": "Martin Luther King, Jr.", "synopsis": "BrainPOP movie synopsis"}, "feature": {"language": "en", "data": {"high_v2": "health/conflictresolution/martinlutherkingjr/high", "low_v2": "health/conflictresolution/martinlutherkingjr/low", "token": "tok123", "subtitles_en": "/subs/en.vtt"}, "localization": {}}}})JSON";

static const char* kBpTopic = R"JSON({"data": {"topic": {"topic_id": "1f3259fa457292b4", "name": "Martin Luther King, Jr.", "synopsis": "BrainPOP topic synopsis"}}})JSON";

static const char* kBtOverlay = R"JSON(<html><body><h3>145. Sitzung vom 15.12.2023, TOP 24 Barrierefreiheit</h3>
<p>Befragung der Bundesregierung</p></body></html>)JSON";

static const char* kBtShare = R"JSON({"status": {"code": 1, "message": "ok"}, "audio1": "https://cdn.example.com/bt/7605304_aac_stereo_128kb_de_1.mp3", "download1": "https://cdn.example.com/bt/7605304_h264_1280x720_1500kb_de_1.mp4"})JSON";

static const char* kBuzzfeedPage = R"JSON(<html><head>
<meta property="og:title" content="This Angry Ram Destroys A Punching Bag Like A Boss">
<meta property="og:description" content="Rambro!">
</head><body>
<div class="video-embed" data-x="1" rel:bf_bucket_data='{"video": {"url": "https://www.youtube.com/watch?v=aVCR29aE_OQ"}}'></div>
<iframe src="https://www.facebook.com/plugins/video.php?href=https%3A%2F%2Fwww.facebook.com%2Fvideo.php%3Fv%3D971793786185728"></iframe>
</body></html>)JSON";

static const char* kByutvApi = R"JSON({"hls": {"videoUrl": "https://cdn.example.com/byutv/index.m3u8", "title": "Season 5 Episode 5", "description": "BYUtv desc", "imageThumbnail": "https://cdn.example.com/byutv.jpg", "length": "24:46.486"}, "mp4": {"videoUrl": "https://cdn.example.com/byutv/video.mp4", "title": "Season 5 Episode 5", "description": "BYUtv desc", "imageThumbnail": "https://cdn.example.com/byutv.jpg", "length": "24:46.486"}})JSON";

static const char* kCanalalphaPage = R"JSON(<html><body><script>
window.__SERVER_STATE__ = {"1": {"data": {"data": {"title": "Jeudi 28 octobre 2021",
"longDesc": "<p>CanalAlpha desc</p>", "poster": "https://static.canalalpha.ch/poster/journal/journal_20211028.jpg",
"webPublishAt": "2021-10-28T10:00:00Z",
"video": {"duration": 1125, "manifests": {"hls": "https://cdn.example.com/ca/index.m3u8"},
"mp4": [{"$url": "https://cdn.example.com/ca/video.mp4", "res": {"width": 1280, "height": 720}}]}}}}};
</script></body></html>)JSON";

static const char* kCanalplusJson = R"JSON([{"ID": "1397061", "MEDIA": {"VIDEOS": {"HD": "https://cdn.example.com/cp/hd.mp4", "HLS": "https://cdn.example.com/cp/index.m3u8", "HDS": "https://cdn.example.com/cp/manifest.f4m"}, "images": {"thumb": "https://cdn.example.com/cp/thumb.jpg"}}, "INFOS": {"TITRAGE": {"TITRE": "Euro 2016 : Je prefere te prevenir", "SOUS_TITRE": "Lolywood - Episode 34"}, "PUBLICATION": {"DATE": "2016-06-02"}, "DESCRIPTION": "CanalPlus desc", "DURATION": 300, "NB_VUES": 100, "NB_LIKES": 5, "NB_COMMENTS": 2}}])JSON";

static const char* kCaracolConfig = R"JSON(<html><body><script>var mediation = {"live": {"key": "testkey", "secret": "testsecret"}};</script></body></html>)JSON";

static const char* kCaracolFeed = R"JSON({"items": [{"id": "series1", "name": "La teoria del promedio", "description": "Caracol desc", "stream_url": "https://cdn.example.com/caracol/index.m3u8", "extra_thumbs": [{"thumb_url": "https://cdn.example.com/caracol.jpg", "height": 720, "width": 1280}], "item_order": 1, "entry_type": 1}]})JSON";

static const char* kCaracolFeedSeasons = R"JSON({"items": [{"id": "series2", "name": "Ella", "description": "Ella desc", "seasons": [{"id": "s1", "order": 1}]}]})JSON";

static const char* kCaracolHome = R"JSON(<html><body><script src="https://play.caracoltv.com/coreConfig.js?v=1"></script></body></html>)JSON";

static const char* kCaracolSeasonFeed = R"JSON({"items": [{"id": "ep1", "name": "Ella Ep 1", "description": "Ep desc", "stream_url": "https://cdn.example.com/caracol/ep1.m3u8", "extra_thumbs": [], "item_order": 1, "entry_type": 1}]})JSON";

static const char* kCbChannelP1 = R"JSON({"items": [{"uid": "vid1"}, {"uid": "vid2"}], "last": "tok1"})JSON";

static const char* kCbChannelP2 = R"JSON({"items": [{"uid": "vid3"}], "last": null})JSON";

static const char* kCbDetails = R"JSON({"video": {"title": "117) Pass vax et solutions", "description": "CB desc", "viewCount": 1000, "duration": 5386, "publishedAt": "2021-12-18T10:00:00Z", "captions": [{"languageCode": "fr", "file": {"url": "https://cdn.example.com/cb/fr.vtt"}}], "dashManifest": {"url": "https://cdn.example.com/cb/manifest.mpd"}, "hlsManifest": {"url": "https://cdn.example.com/cb/index.m3u8"}, "thumbnails": [{"url": "https://scw.divulg.org/cb-medias4/images/0z4Kms8pi8I/maxres.jpg", "height": 720, "width": 1280}]}, "channel": {"name": "Jeremie Mercier", "id": "UCeN_qQV829NYf0pvPJhW5dQ"}, "likesCount": 42})JSON";

static const char* kCccConf = R"JSON({"title": "30C3", "events": [{"frontend_link": "https://media.ccc.de/v/30C3_-_5443_-_en_-_saal_g_-_201312281830_-_introduction_to_processor_design_-_byterazor"}, {"frontend_link": "https://media.ccc.de/v/32c3-7368-shopshifting"}]})JSON";

static const char* kCccEvent = R"JSON({"title": "Introduction to Processor Design", "description": "CCC desc", "thumb_url": "https://static.media.ccc.de/thumb.jpg", "date": "2013-12-28T18:30:00+01:00", "length": 3710, "view_count": 500, "tags": ["tag1"], "persons": ["byterazor"], "recordings": [{"recording_url": "https://cdn.example.com/ccc/video.mp4", "language": "en", "folder": "h264-hd", "width": 1280, "height": 720, "size": 3710}, {"recording_url": "https://cdn.example.com/ccc/audio.mp3", "language": "en", "folder": "mp3", "size": 100}]})JSON";

static const char* kCccPage = R"JSON(<html><body><div data-id="1839">event</div></body></html>)JSON";

static const char* kCcmaJson = R"JSON({"media": {"url": [{"file": "https://cdn.example.com/ccma/manifest.mpd", "label": "720p"}, {"file": "https://cdn.example.com/ccma/video.mp4", "label": "576p"}]}, "informacio": {"titol": "L'espot de La Marato 2016", "titol_complet": "Full title", "descripcio": "<p>CCMA desc</p>", "durada": {"milisegons": 79000}, "tematica": {"text": "Divulgacio"}, "data_emissio": {"utc": "2016-11-08T10:00:00Z"}, "codi_etic": {"id": "X_TP"}, "capitol": 5, "programa": "Dedicada"}, "subtitols": [{"url": "https://cdn.example.com/ccma/ca.vtt", "iso": "ca"}], "imatges": {"url": "https://img.3cat.cat/thumb.jpg", "amplada": 1280, "alcada": 720}})JSON";

static const char* kCdaFolderP1 = R"JSON(<html><body>
<a href="/video/5749950c">v1</a>
<a href="/video/57413289">v2</a>
</body></html>)JSON";

static const char* kCdaFolderPage = R"JSON(<html><head>
<meta property="og:title" content="SERIA DRUGA">
</head><body>
<a href="/video/5749950c">v1</a>
<a href="/video/57413289">v2</a>
</body></html>)JSON";

static const char* kCdaPage = R"JSON(<html><head>
<meta property="og:title" content="Oto dlaczego przed zakretem nalezy zwolnic.">
<meta property="og:description" content="CDA desc">
<meta property="og:image" content="https://cdn.example.com/cda.jpg">
</head><body>
<span itemprop="author"><span itemprop="name">crash404</span></span>
<span itemprop="ratingValue">4.5</span>
<script>player_data='{"video": {"file": "https://cdn.example.com/cda/video.mp4", "quality": "720p", "qualities": {"720p": "720p", "480p": "480p"}, "duration": "0:39", "ts": "ts1", "hash2": "h2"}}';</script>
</body></html>)JSON";

static const char* kCloudyJson = R"JSON({"name": "D23-6000-105_cetstud", "duration": 1442, "upload_date": "2023-11-21T10:00:00Z", "source": {"poster": "https://store.bstrm.net/tmsp00060/assets/media/660858/placeholder1700589200.jpg", "sources": [{"src": "https://cdn.example.com/cloudy/index.m3u8"}]}})JSON";

static const char* kClypMeta = R"JSON({"Title": "research", "Description": "#Research", "Duration": 51.278, "DateCreated": "2015-06-28T16:26:21.000Z", "OggUrl": "https://clyp.it/ogg/iynkjk4b.ogg", "Mp3Url": "https://clyp.it/mp3/iynkjk4b.mp3", "SecureOggUrl": "https://clyp.it/secure-ogg/iynkjk4b.ogg"})JSON";

static const char* kClypPage = R"JSON(<html><body><script>var wavStreamUrl = "https://clyp.it/wav/iynkjk4b.wav";</script></body></html>)JSON";

static const char* kCoubJson = R"JSON({"title": "The Matrix Moonwalk", "picture": "https://cdn.example.com/coub.jpg", "duration": 4.6, "published_at": "2015-04-08T10:00:00Z", "channel": {"title": "Artyom Loskutnikov", "permalink": "artyom.loskutnikov"}, "views_count": 1000, "likes_count": 50, "recoubs_count": 10, "age_restricted": false, "file_versions": {"html5": {"video": {"high": {"url": "https://cdn.example.com/coub/high.mp4", "size": 1000}, "med": {"url": "https://cdn.example.com/coub/med.mp4", "size": 500}}, "audio": {"high": {"url": "https://cdn.example.com/coub/high.mp3", "size": 100}}}, "iphone": {"url": "https://cdn.example.com/coub/iphone.mp4"}, "mobile": {"audio_url": "https://cdn.example.com/coub/mobile.mp3"}}})JSON";

static const char* kCozInfo = R"JSON({"mediaUrl": "https://cdn.example.com/coz/video.mp4", "title": "Enemene Meck - Alle Katzen weg", "description": "<p>Ist das der Umkehrschluss?</p>", "videoLength": 24, "videoWidth": 640, "videoHeight": 360})JSON";

static const char* kCozPage = R"JSON(<html><body><script>var cozVidData = "eyJtZWRpYVVybCI6ICJodHRwczovL2Nkbi5leGFtcGxlLmNvbS9jb3ovdmlkZW8ubXA0IiwgInRpdGxlIjogIkVuZW1lbmUgTWVjayAtIEFsbGUgS2F0emVuIHdlZyIsICJkZXNjcmlwdGlvbiI6ICI8cD5Jc3QgZGFzIGRlciBVbWtlaHJzY2hsdXNzPzwvcD4iLCAidmlkZW9MZW5ndGgiOiAyNCwgInZpZGVvV2lkdGgiOiA2NDAsICJ2aWRlb0hlaWdodCI6IDM2MH0=";</script></body></html>)JSON";

static const char* kCozYtInfo = R"JSON({"mediaUrl": "", "nativePlatform": "youtube", "nativeVideoId": "1YVQaAgHyRU", "sourcePriority": "native", "title": "YT title", "description": "YT desc", "videoLength": 100, "videoWidth": 1280, "videoHeight": 720})JSON";

static const char* kCozYtPage = R"JSON(<html><body><script>var cozVidData = "eyJtZWRpYVVybCI6ICIiLCAibmF0aXZlUGxhdGZvcm0iOiAieW91dHViZSIsICJuYXRpdmVWaWRlb0lkIjogIjFZVlFhQWdIeVJVIiwgInNvdXJjZVByaW9yaXR5IjogIm5hdGl2ZSIsICJ0aXRsZSI6ICJZVCB0aXRsZSIsICJkZXNjcmlwdGlvbiI6ICJZVCBkZXNjIiwgInZpZGVvTGVuZ3RoIjogMTAwLCAidmlkZW9XaWR0aCI6IDEyODAsICJ2aWRlb0hlaWdodCI6IDcyMH0=";</script></body></html>)JSON";

static const char* kCpacContent = R"JSON({"page": {"details": {"videoUrl": "https://cdn.example.com/cpac/index.m3u8", "title_en_t": "News Conference to Celebrate National Kindness Week", "description_en_t": "CPAC desc", "liveDateTime": "2022-02-15T10:00:00Z", "category_en_t": "Politics", "image_en_s": "/img/cpac.jpg", "type": "video"}}})JSON";

static const char* kCpacProg = R"JSON({"page": {"program": {"title_en_t": "Headline Politics", "description_en_t": "CPAC program desc"}, "itemList": {"totalPages": 2, "item": [{"url_en_s": "/episode?id=aaaaaaaa-1111-2222-3333-444444444444"}, {"url_en_s": "/episode?id=bbbbbbbb-1111-2222-3333-444444444444"}]}}})JSON";

static const char* kCpacProgP2 = R"JSON({"page": {"program": {"title_en_t": "Headline Politics", "description_en_t": "CPAC program desc"}, "itemList": {"totalPages": 2, "item": [{"url_en_s": "/episode?id=cccccccc-1111-2222-3333-444444444444"}]}}})JSON";

static const char* kCspanCongressPage = R"JSON(<html><head>
<meta property="og:title" content="Congressional Chronicle - Members of Congress, Hearings and More">
<meta property="og:description" content="Congress desc">
</head><body>
<script>
jwsetup = {"title": "Congress title", "file": "https://cdn.example.com/cspan/congress.m3u8"};
</script>
</body></html>)JSON";

static const char* kCspanPage = R"JSON(<html><head>
<meta property="og:title" content="CSPAN - International Health Care Models">
<meta property="og:description" content="CSpan desc">
</head><body>
<h1 class="video-page-title">CSPAN - International Health Care Models</h1>
<script>
jwsetup = {"title": "JW title", "file": "https://cdn.example.com/cspan/index.m3u8", "image": "https://cdn.example.com/cspan.jpg", "description": "JW desc"};
jwsetup.seclength = 3600;
</script>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "LD title", "description": "LD desc"}</script>
</body></html>)JSON";

static const char* kCsCollection = R"JSON({"title": "Staff Picks", "description": "CS collection desc", "media": [{"id": 2, "is_collection": false}, {"id": 3, "is_collection": true}]})JSON";

static const char* kCsMedia = R"JSON({"title": "How Did You Develop The Internet?", "description": "CS desc", "image_large": "https://img.curiositystream.com/big.jpg", "duration": 158, "tags": ["tag1"], "producer": "Curiosity Stream", "primary_category": "Technology", "type": "Interview", "rating_percentage": 90, "collection_id": 2, "encodings": [{"master_playlist_url": "https://cdn.example.com/cs/index.m3u8", "url": "https://cdn.example.com/cs/video.mp4", "width": 1280, "height": 720, "video_bitrate": 2500, "audio_bitrate": 128, "size_in_bytes": 100000, "video_codec": "h264", "audio_codec": "aac", "container_type": "mp4"}], "closed_captions": [{"file": "https://cdn.example.com/cs/en.vtt", "code": "en"}]})JSON";

static const char* kCtvPlaylistPage = R"JSON(<html><body><script>
clip.id = 901995;
clip.id = 901996;
</script></body></html>)JSON";

static const char* kM3u8Master = R"JSON(#EXTM3U
#EXT-X-VERSION:3
#EXT-X-STREAM-INF:BANDWIDTH=800000,RESOLUTION=640x360,CODECS="avc1.4d401e,mp4a.40.2"
low.m3u8
#EXT-X-STREAM-INF:BANDWIDTH=2500000,RESOLUTION=1280x720,CODECS="avc1.64001f,mp4a.40.2"
high.m3u8
)JSON";

static const char* kM3u8Media = R"JSON(#EXTM3U
#EXT-X-VERSION:3
#EXT-X-TARGETDURATION:10
#EXT-X-MEDIA-SEQUENCE:0
#EXTINF:10.0,
seg1.ts
#EXTINF:10.0,
seg2.ts
)JSON";

static const char* kMpd = R"JSON(<?xml version="1.0" encoding="UTF-8"?>
<MPD xmlns="urn:mpeg:dash:schema:mpd:2011" mediaPresentationDuration="PT60S" type="static">
  <Period id="p0" duration="PT60S">
    <AdaptationSet mimeType="video/mp4" contentType="video">
      <SegmentTemplate timescale="1" duration="6" media="seg-$Number$.m4s" initialization="init-$Bandwidth$.m4s"/>
      <Representation id="v720" bandwidth="2500000" width="1280" height="720" codecs="avc1.64001f" frameRate="30"/>
      <Representation id="v360" bandwidth="800000" width="640" height="360" codecs="avc1.4d401e"/>
    </AdaptationSet>
  </Period>
</MPD>)JSON";

static const char* kMtvPage = R"JSON({"children": [{"type": "MainContainer", "children": [{"type": "AviaWrapper", "children": [{"type": "FlexWrapper", "children": [{"type": "Player", "props": {"videoDetail": {"mgid": "mgid:arc:video:bet.com:3022d121-d191-43fd-b5fb-b2c26f335497", "title": "New Normal", "description": "Bet clip description", "channel": {"name": "BET"}, "parentEntity": {"title": "Tyler Perry's Sistas"}, "seasonNumber": 0, "episodeAiringOrder": 0, "duration": {"milliseconds": 30080}, "originalPublishDate": "2025-08-15T00:00:00Z", "originalAirDate": "2025-08-14T00:00:00Z", "videoServiceUrl": "https://api.example.com/mtv/service/3022d121", "images": [{"url": "https://images.example.com/bet-thumb.jpg"}], "authRequired": false}}}]}]}]}]})JSON";

static const char* kMtvService = R"JSON({"stitchedstream": {"manifesttype": "hls", "source": "https://cdn.example.com/mtv/index.m3u8"}})JSON";

static const char* kMtvServiceDash = R"JSON({"stitchedstream": {"manifesttype": "dash", "source": "https://cdn.example.com/mtv/manifest.mpd"}})JSON";

static const char* kOnetApi = R"JSON({"result": {"0": {"formats": {"video": {"hls": [{"url": "https://cdn.example.com/onet/index.m3u8"}], "mp4": [{"url": "https://cdn.example.com/onet/video.mp4", "vertical_resolution": 720, "horizontal_resolution": 1280, "video_bitrate": 2500, "audio_bitrate": 128}]}}, "meta": {"title": "PREMIJERA Frajle", "description": "Onet meta desc", "length": 229, "addDate": "2016-04-05 10:00:00"}}}})JSON";

static const char* kOnetPage = R"JSON(<html><head>
<meta property="og:title" content="PREMIJERA Frajle predstavljaju novi spot">
<meta property="og:description" content="Onet desc">
</head><body>
<div id="mvp:1488842.1399140381">x</div>
</body></html>)JSON";

static const std::map<std::string, std::string> kPages = {
    {R"JSON(https://jr.brainpop.com/health/feelingsandsel/emotions/)JSON", R"JSON(<html><body><script>
var content = {"category": {"unit": {"topic": {"EntryID": "347", "name": "Emotions",
"title": "Feelings", "synopsis": "Jr synopsis",
"movies": {"high": "health/feelingsandsel/emotions/high", "low": "health/feelingsandsel/emotions/low"}}}}};
</script><script>var player = {ec_token: 'jrtok99'};</script></body></html>)JSON"},
    {R"JSON(https://www.abc.net.au/news/2015-10-23/nab-lifts-interest-rates-following-westpac-and-cba/6880080)JSON", R"JSON(<html><head>
<meta property="og:title" content="NAB lifts interest rates, following Westpac and CBA - ABC listen">
<meta property="og:description" content="ABC audio description">
<meta property="og:image" content="https://live-production.example.com/thumb.jpg">
</head><body>
<a href="https://abcmedia.example.com/audio.mp3" data-duration="123" title="Download audio directly">dl</a>
</body></html>)JSON"},
    {R"JSON(https://www.abc.net.au/btn/classroom/wwi-centenary/10527914)JSON", R"JSON(<html><head>
<meta property="og:title" content="WWI Centenary - Behind The News">
<meta property="og:description" content="ABC video description">
<meta property="og:image" content="https://live-production.example.com/thumb2.jpg">
</head><body>
<script>inlineVideoData.push({"url": "https://abcmedia.example.com/v_720.mp4", "height": 720, "width": 1280, "bitrate": 2500, "filesize": 123456, "contentType": "video/mp4", "label": "720"});</script>
</body></html>)JSON"},
    {R"JSON(https://www.abc.net.au/btn/newsbreak/btn-newsbreak-20200814/12560476)JSON", R"JSON(<html><head>
<meta property="og:title" content="Fortnite Banned">
<meta property="og:description" content="ABC yt desc">
</head><body>
<a href="http://www.youtube.com/watch?v=tDL8Ld4dK_8"><span><strong>External Link:</strong></span></a>
</body></html>)JSON"},
    {R"JSON(https://iview.abc.net.au/show/upper-middle-bogan)JSON", R"JSON(<html><head><title>Upper Middle Bogan</title></head><body>
<script>window.__INITIAL_STATE__ = '{"route": {"pageData": {"_embedded": {"highlightVideo": {"shareUrl": "https://iview.abc.net.au/show/upper-middle-bogan/series/1/video/CO1108V001S00"}, "selectedSeries": {"id": "124870-1", "title": "Series 1", "description": "Umb series desc", "showTitle": "Upper Middle Bogan", "thumbnail": {"images": [{"name": "seriesThumbnail", "url": "https://cdn.example.com/umb.jpg"}]}, "_embedded": {"videoEpisodes": {"items": [{"shareUrl": "https://iview.abc.net.au/show/upper-middle-bogan/series/1/video/CO1108V001S00"}, {"shareUrl": "https://iview.abc.net.au/show/upper-middle-bogan/series/1/video/CO1108V002S00"}]}}}}}}}';</script>
</body></html>)JSON"},
    {R"JSON(https://clyp.it/iynkjk4b)JSON", R"JSON(<html><body><script>var wavStreamUrl = "https://clyp.it/wav/iynkjk4b.wav";</script></body></html>)JSON"},
    {R"JSON(http://www.buzzfeed.com/abagg/this-angry-ram-destroys-a-punching-bag-like-a-boss?utm_term=4ldqpia)JSON", R"JSON(<html><head>
<meta property="og:title" content="This Angry Ram Destroys A Punching Bag Like A Boss">
<meta property="og:description" content="Rambro!">
</head><body>
<div class="video-embed" data-x="1" rel:bf_bucket_data='{"video": {"url": "https://www.youtube.com/watch?v=aVCR29aE_OQ"}}'></div>
<iframe src="https://www.facebook.com/plugins/video.php?href=https%3A%2F%2Fwww.facebook.com%2Fvideo.php%3Fv%3D971793786185728"></iframe>
</body></html>)JSON"},
    {R"JSON(https://www.canalalpha.ch/play/le-journal/episode/24520/jeudi-28-octobre-2021)JSON", R"JSON(<html><body><script>
window.__SERVER_STATE__ = {"1": {"data": {"data": {"title": "Jeudi 28 octobre 2021",
"longDesc": "<p>CanalAlpha desc</p>", "poster": "https://static.canalalpha.ch/poster/journal/journal_20211028.jpg",
"webPublishAt": "2021-10-28T10:00:00Z",
"video": {"duration": 1125, "manifests": {"hls": "https://cdn.example.com/ca/index.m3u8"},
"mp4": [{"$url": "https://cdn.example.com/ca/video.mp4", "res": {"width": 1280, "height": 720}}]}}}}};
</script></body></html>)JSON"},
    {R"JSON(https://www.chilloutzone.net/video/enemene-meck-alle-katzen-weg.html)JSON", R"JSON(<html><body><script>var cozVidData = "eyJtZWRpYVVybCI6ICJodHRwczovL2Nkbi5leGFtcGxlLmNvbS9jb3ovdmlkZW8ubXA0IiwgInRpdGxlIjogIkVuZW1lbmUgTWVjayAtIEFsbGUgS2F0emVuIHdlZyIsICJkZXNjcmlwdGlvbiI6ICI8cD5Jc3QgZGFzIGRlciBVbWtlaHJzY2hsdXNzPzwvcD4iLCAidmlkZW9MZW5ndGgiOiAyNCwgInZpZGVvV2lkdGgiOiA2NDAsICJ2aWRlb0hlaWdodCI6IDM2MH0=";</script></body></html>)JSON"},
    {R"JSON(https://www.chilloutzone.net/video/eine-sekunde-bevor.html)JSON", R"JSON(<html><body><script>var cozVidData = "eyJtZWRpYVVybCI6ICIiLCAibmF0aXZlUGxhdGZvcm0iOiAieW91dHViZSIsICJuYXRpdmVWaWRlb0lkIjogIjFZVlFhQWdIeVJVIiwgInNvdXJjZVByaW9yaXR5IjogIm5hdGl2ZSIsICJ0aXRsZSI6ICJZVCB0aXRsZSIsICJkZXNjcmlwdGlvbiI6ICJZVCBkZXNjIiwgInZpZGVvTGVuZ3RoIjogMTAwLCAidmlkZW9XaWR0aCI6IDEyODAsICJ2aWRlb0hlaWdodCI6IDcyMH0=";</script></body></html>)JSON"},
    {R"JSON(https://www.bundestag.de/mediathekoverlay?videoid=7605304&view=main)JSON", R"JSON(<html><body><h3>145. Sitzung vom 15.12.2023, TOP 24 Barrierefreiheit</h3>
<p>Befragung der Bundesregierung</p></body></html>)JSON"},
    {R"JSON(https://media.ccc.de/v/30C3_-_5443_-_en_-_saal_g_-_201312281830_-_introduction_to_processor_design_-_byterazor)JSON", R"JSON(<html><body><div data-id="1839">event</div></body></html>)JSON"},
    {R"JSON(https://media.ccc.de/c/30c3)JSON", R"JSON(<html><body><div data-id="1839">event</div></body></html>)JSON"},
    {R"JSON(https://elearn.brilliantpala.org/courses/98/contents/36683/)JSON", R"JSON(<html><body><script>var user = {"username": "testuser"};</script></body></html>)JSON"},
    {R"JSON(https://play.caracoltv.com/)JSON", R"JSON(<html><body><script src="https://play.caracoltv.com/coreConfig.js?v=1"></script></body></html>)JSON"},
    {R"JSON(https://www.ctvnews.ca/1.2966224?ot=example.AjaxPageLayout.ot&maxItemsPerPage=1000000)JSON", R"JSON(<html><body><script>
clip.id = 901995;
clip.id = 901996;
</script></body></html>)JSON"},
    {R"JSON(https://www.bibeltv.de/mediathek/videos/344436-alte-wege)JSON", R"JSON(<html><head><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"videoPageData": {"videos": [{"crn": "344436", "id": "344436", "title": "Alte Wege", "description": "BibelTV desc", "duration": 150000, "schedulingStart": "2023-03-03T10:00:00Z", "seasonNumber": 1, "episodeNumber": 1, "viewCount": 100, "likeCount": 5, "images": [{"url": "https://bibeltv.imgix.net/thumb.jpg"}]}]}, "seriePageData": {"title": "Ein Wunder fuer jeden Tag", "description": "<p>Series desc</p>", "videos": [{"crn": "111", "slug": "vid-one", "title": "Vid One", "description": "d1", "duration": 60000, "schedulingStart": "2023-01-01T10:00:00Z", "images": []}, {"crn": "222", "slug": "vid-two", "title": "Vid Two", "description": "d2", "duration": 60000, "schedulingStart": "2023-01-02T10:00:00Z", "images": []}]}}}}</script></head><body></body></html>)JSON"},
    {R"JSON(https://www.bibeltv.de/mediathek/serien/333485-ein-wunder-fuer-jeden-tag)JSON", R"JSON(<html><head><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"videoPageData": {"videos": [{"crn": "344436", "id": "344436", "title": "Alte Wege", "description": "BibelTV desc", "duration": 150000, "schedulingStart": "2023-03-03T10:00:00Z", "seasonNumber": 1, "episodeNumber": 1, "viewCount": 100, "likeCount": 5, "images": [{"url": "https://bibeltv.imgix.net/thumb.jpg"}]}]}, "seriePageData": {"title": "Ein Wunder fuer jeden Tag", "description": "<p>Series desc</p>", "videos": [{"crn": "111", "slug": "vid-one", "title": "Vid One", "description": "d1", "duration": 60000, "schedulingStart": "2023-01-01T10:00:00Z", "images": []}, {"crn": "222", "slug": "vid-two", "title": "Vid Two", "description": "d2", "duration": 60000, "schedulingStart": "2023-01-02T10:00:00Z", "images": []}]}}}}</script></head><body></body></html>)JSON"},
    {R"JSON(https://www.bibeltv.de/livestreams/bibeltv/)JSON", R"JSON(<html><body><script>var data = {\"video\": {\"src\": [\"https://cdn.example.com/bibel/live.m3u8\"], \"title\": \"Bibel TV live\", \"poster\": \"https://streampreview.bibeltv.de/bibeltv.webp\"}};</script></body></html>)JSON"},
    {R"JSON(http://www.c-span.org/video/?c4486943/cspan-international-health-care-models)JSON", R"JSON(<html><head>
<meta property="og:title" content="CSPAN - International Health Care Models">
<meta property="og:description" content="CSpan desc">
</head><body>
<h1 class="video-page-title">CSPAN - International Health Care Models</h1>
<script>
jwsetup = {"title": "JW title", "file": "https://cdn.example.com/cspan/index.m3u8", "image": "https://cdn.example.com/cspan.jpg", "description": "JW desc"};
jwsetup.seclength = 3600;
</script>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "LD title", "description": "LD desc"}</script>
</body></html>)JSON"},
    {R"JSON(https://www.c-span.org/congress/?chamber=house&date=2017-12-13&t=1513208380)JSON", R"JSON(<html><head>
<meta property="og:title" content="Congressional Chronicle - Members of Congress, Hearings and More">
<meta property="og:description" content="Congress desc">
</head><body>
<script>
jwsetup = {"title": "Congress title", "file": "https://cdn.example.com/cspan/congress.m3u8"};
</script>
</body></html>)JSON"},
    {R"JSON(https://www.cda.pl/video/5749950c/vfilm)JSON", R"JSON(<html><head>
<meta property="og:title" content="Oto dlaczego przed zakretem nalezy zwolnic.">
<meta property="og:description" content="CDA desc">
<meta property="og:image" content="https://cdn.example.com/cda.jpg">
</head><body>
<span itemprop="author"><span itemprop="name">crash404</span></span>
<span itemprop="ratingValue">4.5</span>
<script>player_data='{"video": {"file": "https://cdn.example.com/cda/video.mp4", "quality": "720p", "qualities": {"720p": "720p", "480p": "480p"}, "duration": "0:39", "ts": "ts1", "hash2": "h2"}}';</script>
</body></html>)JSON"},
    {R"JSON(https://www.cda.pl/domino264/folder/31188385)JSON", R"JSON(<html><head>
<meta property="og:title" content="SERIA DRUGA">
</head><body>
<a href="/video/5749950c">v1</a>
<a href="/video/57413289">v2</a>
</body></html>)JSON"},
    {R"JSON(https://www.cda.pl/domino264/folder/31188385/vfilm/1)JSON", R"JSON(<html><body>
<a href="/video/5749950c">v1</a>
<a href="/video/57413289">v2</a>
</body></html>)JSON"},
    {R"JSON(https://www.cda.pl/domino264/folder/31188385/vfilm/2)JSON", R"JSON()JSON"},
    {R"JSON(http://www.clip.rs/premijera-frajle-predstavljaju-novi-spot-za-pesmu-moli-me-moli/3732)JSON", R"JSON(<html><head>
<meta property="og:title" content="PREMIJERA Frajle predstavljaju novi spot">
<meta property="og:description" content="Onet desc">
</head><body>
<div id="mvp:1488842.1399140381">x</div>
</body></html>)JSON"},
    {R"JSON(http://onet.tv/k/openerfestival/open-er-festival-2016-najdziwniejsze-wymagania-gwiazd/qbpyqc)JSON", R"JSON(<html><head>
<meta property="og:title" content="PREMIJERA Frajle predstavljaju novi spot">
<meta property="og:description" content="Onet desc">
</head><body>
<div id="mvp:1488842.1399140381">x</div>
</body></html>)JSON"},
};

static bool starts_with(const std::string& s, const std::string& prefix) {
    return s.rfind(prefix, 0) == 0;
}

static ExtractContext ctx_for() {
    WebpageFetcher fetch = [](const FetchRequest& req) -> std::optional<FetchResult> {
        std::string url = req.url;
        if (auto h = url.find('#'); h != std::string::npos) url = url.substr(0, h);
        if (!req.query.empty()) {
            url += (url.find('?') == std::string::npos) ? "?" : "&";
            bool first = true;
            for (const auto& [k, v] : req.query) {
                if (!first) url += "&";
                first = false;
                url += k + "=" + v;
            }
        }
        std::string body = req.data.value_or("");
        (void)body;
        if (starts_with(url, R"JSON(https://www.bet.com/video-clips/w9mk7v)JSON")) return FetchResult{kMtvPage, url};
        if (starts_with(url, R"JSON(https://www.mtv.com/video-clips/syolsj)JSON")) return FetchResult{kMtvPage, url};
        if (starts_with(url, R"JSON(https://api.example.com/mtv/service/)JSON")) return FetchResult{kMtvService, url};
        if (starts_with(url, R"JSON(https://cdn.example.com/mtv/index.m3u8)JSON")) return FetchResult{kM3u8Master, url};
        if (starts_with(url, R"JSON(https://mlssoccer.app.box.com/s/0evd2o3e08l60lr4ygukepvnkord1o1x/file/510727257538)JSON")) return FetchResult{kBoxPageFileid, url};
        if (starts_with(url, R"JSON(https://utexas.app.box.com/s/2x6vanv85fdl8j2eqlcxmv0gp1wvps6e)JSON")) return FetchResult{kBoxPage, url};
        if (starts_with(url, R"JSON(https://api.box.com/2.0/files/510727257538)JSON")) return FetchResult{kBoxFile, url};
        if (starts_with(url, R"JSON(https://dl.boxcloud.com/api/2.0/internal_files/510727257538/content/manifest.mpd)JSON")) return FetchResult{kMpd, url};
        if (starts_with(url, R"JSON(https://dl.boxcloud.com/api/2.0/internal_files/787379022466/content/manifest.mpd)JSON")) return FetchResult{kMpd, url};
        if (starts_with(url, R"JSON(https://api.brainpop.com/api/content/published/bp/en/health/conflictresolution/martinlutherkingjr/movie)JSON")) return FetchResult{kBpMovie, url};
        if (starts_with(url, R"JSON(https://api.brainpop.com/api/content/published/bp/en/health/conflictresolution/martinlutherkingjr?)JSON")) return FetchResult{kBpTopic, url};
        if (starts_with(url, R"JSON(https://hls.brainpop.com/health/conflictresolution/martinlutherkingjr/high.m3u8)JSON")) return FetchResult{kM3u8Master, url};
        if (starts_with(url, R"JSON(https://hls.brainpop.com/health/conflictresolution/martinlutherkingjr/low.m3u8)JSON")) return FetchResult{kM3u8Master, url};
        if (starts_with(url, R"JSON(https://hls-jr.brainpop.com/health/feelingsandsel/emotions/high.m3u8)JSON")) return FetchResult{kM3u8Master, url};
        if (starts_with(url, R"JSON(https://hls-jr.brainpop.com/health/feelingsandsel/emotions/low.m3u8)JSON")) return FetchResult{kM3u8Master, url};
        if (starts_with(url, R"JSON(https://iview.abc.net.au/api/programs/CO1211V001S00)JSON")) return FetchResult{kAbcIview, url};
        if (starts_with(url, R"JSON(http://iview.abc.net.au/auth/hls/sign)JSON")) return FetchResult{"hdnea-token-xyz", url};
        if (starts_with(url, R"JSON(https://cdn.example.com/iview/1080.m3u8)JSON")) return FetchResult{kM3u8Master, url};
        if (starts_with(url, R"JSON(https://gw.api.animationdigitalnetwork.fr/player/video/9841/configuration)JSON")) return FetchResult{kAdnConfig, url};
        if (starts_with(url, R"JSON(https://gw.api.animationdigitalnetwork.fr/player/refresh/token)JSON")) return FetchResult{kAdnToken, url};
        if (starts_with(url, R"JSON(https://gw.api.animationdigitalnetwork.fr/player/video/9841/link)JSON")) return FetchResult{kAdnLinks, url};
        if (starts_with(url, R"JSON(https://gw.api.animationdigitalnetwork.fr/video/9841)JSON")) return FetchResult{kAdnVideo, url};
        if (starts_with(url, R"JSON(https://animationdigitalnetwork.com/video/911-tokyo-mew-mew-new)JSON")) return FetchResult{"", url};
        if (starts_with(url, R"JSON(https://gw.api.animationdigitalnetwork.fr/show/911/)JSON")) return FetchResult{"{\"show\": {\"id\": 911, \"title\": \"Tokyo Mew Mew New\"}}", url};
        if (starts_with(url, R"JSON(https://gw.api.animationdigitalnetwork.fr/video/show/911)JSON")) return FetchResult{"{\"videos\": [{\"id\": 101}, {\"id\": 102}]}", url};
        if (starts_with(url, R"JSON(https://api.clyp.it/iynkjk4b)JSON")) return FetchResult{kClypMeta, url};
        if (starts_with(url, R"JSON(https://api.byutv.org/api3/catalog/getvideosforcontent)JSON")) return FetchResult{kByutvApi, url};
        if (starts_with(url, R"JSON(https://cdn.example.com/byutv/index.m3u8)JSON")) return FetchResult{kM3u8Master, url};
        if (starts_with(url, R"JSON(http://service.canal-plus.com/video/rest/getVideosLiees/cplus/1397061)JSON")) return FetchResult{kCanalplusJson, url};
        if (starts_with(url, R"JSON(https://cdn.example.com/cp/index.m3u8)JSON")) return FetchResult{kM3u8Master, url};
        if (starts_with(url, R"JSON(https://player.cloudycdn.services/player/ltv/media/46k_d23-6000-105/)JSON")) return FetchResult{kCloudyJson, url};
        if (starts_with(url, R"JSON(https://cdn.example.com/cloudy/index.m3u8)JSON")) return FetchResult{kM3u8Master, url};
        if (starts_with(url, R"JSON(https://api.divulg.org/post/0z4Kms8pi8I/details)JSON")) return FetchResult{kCbDetails, url};
        if (starts_with(url, R"JSON(https://cdn.example.com/cb/manifest.mpd)JSON")) return FetchResult{kMpd, url};
        if (starts_with(url, R"JSON(https://cdn.example.com/cb/index.m3u8)JSON")) return FetchResult{kM3u8Master, url};
        if (starts_with(url, R"JSON(https://cldf-wzw-od.r53.cdn.tv1.eu/13014bundestagod/_definst_/13014bundestag/ondemand/3777parlamentsfernsehen/archiv/app144277506/145293313/7605304/7605304_playlist.smil/playlist.m3u8)JSON")) return FetchResult{kM3u8Master, url};
        if (starts_with(url, R"JSON(https://webtv.bundestag.de/player/macros/_x_s-144277506/shareData.json?contentId=7605304)JSON")) return FetchResult{kBtShare, url};
        if (starts_with(url, R"JSON(https://media.ccc.de/public/events/1839)JSON")) return FetchResult{kCccEvent, url};
        if (starts_with(url, R"JSON(https://media.ccc.de/public/conferences/30c3)JSON")) return FetchResult{kCccConf, url};
        if (starts_with(url, R"JSON(https://cdn.example.com/cpac/index.m3u8)JSON")) return FetchResult{kM3u8Master, url};
        if (starts_with(url, R"JSON(https://elearn.brilliantpala.org/api/v2.4/contents/36683/)JSON")) return FetchResult{kBpalaContent, url};
        if (starts_with(url, R"JSON(https://cdn.example.com/bpala/index.m3u8)JSON")) return FetchResult{kM3u8Master, url};
        if (starts_with(url, R"JSON(https://play.caracoltv.com/coreConfig.js)JSON")) return FetchResult{kCaracolConfig, url};
        if (starts_with(url, R"JSON(https://eu-gateway.inmobly.com/applications/oauth)JSON")) return FetchResult{"{\"token\": \"bearertok\"}", url};
        if (starts_with(url, R"JSON(https://eu-gateway.inmobly.com/user/login)JSON")) return FetchResult{"{\"user_token\": \"usertok123\"}", url};
        if (starts_with(url, R"JSON(https://cdn.example.com/caracol/index.m3u8)JSON")) return FetchResult{kM3u8Master, url};
        if (starts_with(url, R"JSON(https://cdn.example.com/caracol/ep1.m3u8)JSON")) return FetchResult{kM3u8Master, url};
        if (starts_with(url, R"JSON(http://coub.com/api/v2/coubs/5u5n1.json)JSON")) return FetchResult{kCoubJson, url};
        if (starts_with(url, R"JSON(http://api-media.3cat.cat/pvideo/media.jsp)JSON")) return FetchResult{kCcmaJson, url};
        if (starts_with(url, R"JSON(https://cdn.example.com/ccma/manifest.mpd)JSON")) return FetchResult{kMpd, url};
        if (starts_with(url, R"JSON(https://www.bibeltv.de/mediathek/api/video/344436)JSON")) return FetchResult{kBibelVideoApi, url};
        if (starts_with(url, R"JSON(https://cdn.example.com/bibel/index.m3u8)JSON")) return FetchResult{kM3u8Master, url};
        if (starts_with(url, R"JSON(https://cdn.example.com/bibel/live.m3u8)JSON")) return FetchResult{kM3u8Master, url};
        if (starts_with(url, R"JSON(https://cdn.example.com/cs/index.m3u8)JSON")) return FetchResult{kM3u8Master, url};
        if (starts_with(url, R"JSON(https://cdn.example.com/cspan/index.m3u8)JSON")) return FetchResult{kM3u8Master, url};
        if (starts_with(url, R"JSON(https://cdn.example.com/cspan/congress.m3u8)JSON")) return FetchResult{kM3u8Master, url};
        if (starts_with(url, R"JSON(http://qi.ckm.onetapi.pl/)JSON")) return FetchResult{kOnetApi, url};
        if (starts_with(url, R"JSON(https://cdn.example.com/onet/index.m3u8)JSON")) return FetchResult{kM3u8Master, url};
        if (starts_with(url, "https://app.box.com/app-api/enduserapp/elements/tokens"))
            return FetchResult{"{\"510727257538\": {\"read\": \"boxtoken1\"}, \"787379022466\": {\"read\": \"boxtoken2\"}}", url};
        if (starts_with(url, "https://ent.box.com/app-api/enduserapp/elements/tokens"))
            return FetchResult{"{\"510727257538\": {\"read\": \"boxtoken1\"}}", url};
        if (starts_with(url, "https://api.box.com/2.0/files/787379022466")) {
            std::string f = kBoxFile;
            return FetchResult{std::string("{\"name\": \"Webinar recording: Take the Leap!.mp4\", \"created_at\": \"2021-03-15T10:00:00Z\", \"created_by\": {\"name\": \"Patricia Mosele\", \"id\": \"239068974\"}, \"id\": \"787379022466\"}"), url};
        }
        if (starts_with(url, "https://lb.example.com/adn/"))
            return FetchResult{"{\"location\": \"https://cdn.example.com/adn/index.m3u8\"}", url};
        if (starts_with(url, "https://api.divulg.org/organization/Milan_UHRIN/posts")) {
            if (url.find("after=tok1") != std::string::npos) return FetchResult{kCbChannelP2, url};
            return FetchResult{kCbChannelP1, url};
        }
        if (starts_with(url, "https://www.cpac.ca/api/1/services/contentModel.json")) {
            if (url.find("/episode/") != std::string::npos) return FetchResult{kCpacContent, url};
            if (url.find("page=2") != std::string::npos) return FetchResult{kCpacProgP2, url};
            return FetchResult{kCpacProg, url};
        }
        if (starts_with(url, "https://eu-gateway.inmobly.com/feed")) {
            if (url.find("include_ids=OTo4NGFm") != std::string::npos) return FetchResult{kCaracolFeed, url};
            if (url.find("include_ids=OTo3OWM4") != std::string::npos) return FetchResult{kCaracolFeedSeasons, url};
            if (url.find("season_id=s1") != std::string::npos) return FetchResult{kCaracolSeasonFeed, url};
            return FetchResult{"{\"items\": []}", url};
        }
        if (starts_with(url, "https://api.curiositystream.com/v1/media/2"))
            return FetchResult{std::string("{\"data\": ") + kCsMedia + "}", url};
        if (starts_with(url, "https://api.curiositystream.com/v2/collections/86"))
            return FetchResult{std::string("{\"data\": ") + kCsCollection + "}", url};
        if (starts_with(url, "https://api.curiositystream.com/v2/series/2"))
            return FetchResult{std::string("{\"data\": ") + kCsCollection + "}", url};
        if (url.size() >= 4 && url.substr(url.size() - 4) == ".mp4")
            return FetchResult{"", url};
        if (starts_with(url, "https://www.ctvnews.ca/1.2966224")) {
            auto it2 = kPages.find("https://www.ctvnews.ca/1.2966224?ot=example.AjaxPageLayout.ot&maxItemsPerPage=1000000");
            if (it2 != kPages.end()) return FetchResult{it2->second, url};
        }
        auto it = kPages.find(url);
        if (it != kPages.end()) return FetchResult{it->second, url};
        if (url.find(".m3u8") != std::string::npos) {
            if (url.find("index") != std::string::npos) return FetchResult{kM3u8Master, url};
            return FetchResult{kM3u8Media, url};
        }
        if (url.find(".mpd") != std::string::npos) return FetchResult{kMpd, url};
        if (url.find(".f4m") != std::string::npos)
            return FetchResult{"<manifest xmlns=\"http://ns.adobe.com/f4m/1.0\"></manifest>", url};
        return std::nullopt;
    };
    return make_context(fetch);
}

static const Value* getf(const Value& v, const char* key) {
    return v.find(key);
}
static std::string strf(const Value& v, const char* key) {
    const Value* f = v.find(key);
    return (f && f->is_string()) ? f->as_string() : std::string();
}
static double numf(const Value& v, const char* key) {
    const Value* f = v.find(key);
    return (f && f->is_number()) ? f->as_number() : -1;
}
static size_t arr_size(const Value& v, const char* key) {
    const Value* f = v.find(key);
    return (f && f->is_array()) ? f->as_array().size() : 0;
}


static std::string fmt_id(const Value& info, size_t i) {
    const Value* f = getf(info, "formats");
    if (!f || !f->is_array() || i >= f->as_array().size()) return std::string("\x01");
    return strf(f->as_array()[i], "format_id");
}
static std::string entry_str(const Value& info, size_t i, const char* key) {
    const Value* e = getf(info, "entries");
    if (!e || !e->is_array() || i >= e->as_array().size()) return std::string("\x01");
    return strf(e->as_array()[i], key);
}
static std::string fmt_url(const Value& info, size_t i) {
    const Value* f = getf(info, "formats");
    if (!f || !f->is_array() || i >= f->as_array().size()) return std::string("\x01");
    return strf(f->as_array()[i], "url");
}

int main() {
    auto ctx = ctx_for();

    {
        auto info = extract_url("https://www.bet.com/video-clips/w9mk7v", ctx);
        CHECK_EQ(strf(info, "id"), "3022d121-d191-43fd-b5fb-b2c26f335497");
        CHECK_EQ(strf(info, "title"), "New Normal");
        CHECK_EQ(strf(info, "display_id"), "w9mk7v");
        CHECK_NEAR(numf(info, "duration"), 30.08, 0.01);
        CHECK_NEAR(numf(info, "timestamp"), 1755216000, 1);
        CHECK_EQ(strf(info, "channel"), "BET");
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_id(info, 1), "hls-2500");
    }
    {
        auto info = extract_url("https://www.mtv.com/video-clips/syolsj", ctx);
        CHECK_EQ(strf(info, "id"), "3022d121-d191-43fd-b5fb-b2c26f335497");
        CHECK_EQ(strf(info, "title"), "New Normal");
        CHECK_EQ(strf(info, "display_id"), "syolsj");
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
    }
    {
        auto info = extract_url("https://mlssoccer.app.box.com/s/0evd2o3e08l60lr4ygukepvnkord1o1x/file/510727257538", ctx);
        CHECK_EQ(strf(info, "id"), "510727257538");
        CHECK_EQ(strf(info, "title"), "Garber   St. Louis will be 28th MLS team  +scarving.mp4");
        CHECK_NEAR(numf(info, "timestamp"), 1566295200, 1);
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "v720");
        CHECK_EQ(fmt_id(info, 1), "v360");
    }
    {
        auto info = extract_url("https://utexas.app.box.com/s/2x6vanv85fdl8j2eqlcxmv0gp1wvps6e", ctx);
        CHECK_EQ(strf(info, "id"), "510727257538");
        CHECK_EQ(strf(info, "title"), "Garber   St. Louis will be 28th MLS team  +scarving.mp4");
        CHECK_EQ(arr_size(info, "formats"), 2u);
    }
    {
        auto info = extract_url("https://www.brainpop.com/health/conflictresolution/martinlutherkingjr/movie?ref=null", ctx);
        CHECK_EQ(strf(info, "id"), "1f3259fa457292b4");
        CHECK_EQ(strf(info, "title"), "Martin Luther King, Jr.");
        CHECK_EQ(arr_size(info, "formats"), 6u);
        CHECK_EQ(fmt_id(info, 0), "high_v2-hls-800");
        CHECK_EQ(fmt_id(info, 1), "high_v2-hls-2500");
        CHECK_EQ(fmt_id(info, 2), "high_v2");
        CHECK_EQ(fmt_id(info, 3), "low_v2-hls-800");
        CHECK_EQ(fmt_id(info, 5), "low_v2");
    }
    {
        auto info = extract_url("https://jr.brainpop.com/health/feelingsandsel/emotions/", ctx);
        CHECK_EQ(strf(info, "id"), "347");
        CHECK_EQ(strf(info, "title"), "Emotions");
        CHECK_EQ(arr_size(info, "formats"), 6u);
        CHECK_EQ(fmt_id(info, 0), "high-hls-800");
        CHECK_EQ(fmt_id(info, 2), "high");
        CHECK_EQ(fmt_id(info, 5), "low");
    }
    {
        auto info = extract_url("https://www.abc.net.au/news/2015-10-23/nab-lifts-interest-rates-following-westpac-and-cba/6880080", ctx);
        CHECK_EQ(strf(info, "id"), "6880080");
        CHECK_EQ(strf(info, "title"), "NAB lifts interest rates, following Westpac and CBA - ABC listen");
        CHECK_EQ(arr_size(info, "formats"), 1u);
        CHECK_EQ(fmt_id(info, 0), "");
    }
    {
        auto info = extract_url("https://www.abc.net.au/btn/classroom/wwi-centenary/10527914", ctx);
        CHECK_EQ(strf(info, "id"), "10527914");
        CHECK_EQ(strf(info, "title"), "WWI Centenary - Behind The News");
        CHECK_EQ(arr_size(info, "formats"), 1u);
    }
    {
        auto info = extract_url("https://www.abc.net.au/btn/newsbreak/btn-newsbreak-20200814/12560476", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(arr_size(info, "entries"), 1u);
        CHECK_EQ(entry_str(info, 0, "url"), "http://www.youtube.com/watch?v=tDL8Ld4dK_8");
    }
    {
        auto info = extract_url("https://iview.abc.net.au/show/utopia/series/1/video/CO1211V001S00", ctx);
        CHECK_EQ(strf(info, "id"), "CO1211V001S00");
        CHECK_EQ(strf(info, "title"), "Series 1 Ep 1 Wood For The Trees");
        CHECK_NEAR(numf(info, "duration"), 1800, 1);
        CHECK_NEAR(numf(info, "timestamp"), 1690365600, 1);
        CHECK_EQ(numf(info, "season_number"), 1);
        CHECK_EQ(numf(info, "episode_number"), 1);
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_id(info, 1), "hls-2500");
    }
    {
        auto info = extract_url("https://iview.abc.net.au/show/upper-middle-bogan", ctx);
        CHECK_EQ(strf(info, "id"), "124870-1");
        CHECK_EQ(strf(info, "title"), "Series 1");
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(arr_size(info, "entries"), 2u);
        CHECK_EQ(entry_str(info, 0, "url"), "https://iview.abc.net.au/show/upper-middle-bogan/series/1/video/CO1108V001S00");
        CHECK_EQ(entry_str(info, 1, "url"), "https://iview.abc.net.au/show/upper-middle-bogan/series/1/video/CO1108V002S00");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "ABCIView");
    }
    {
        auto info = extract_url("https://animationdigitalnetwork.com/video/558-fruits-basket/9841-episode-1-a-ce-soir", ctx);
        CHECK_EQ(strf(info, "id"), "9841");
        CHECK_EQ(strf(info, "title"), "Fruits Basket - Episode 1");
        CHECK_NEAR(numf(info, "duration"), 1436, 1);
        CHECK_EQ(arr_size(info, "formats"), 6u);
        CHECK_EQ(fmt_id(info, 0), "vf-800");
        CHECK_EQ(fmt_id(info, 1), "vf-2500");
        CHECK_EQ(fmt_id(info, 2), "vf-800");
        CHECK_EQ(fmt_id(info, 4), "vostfr-800");
        CHECK_EQ(fmt_id(info, 5), "vostfr-2500");
    }
    {
        auto info = extract_url("https://animationdigitalnetwork.com/video/911-tokyo-mew-mew-new", ctx);
        CHECK_EQ(strf(info, "id"), "911");
        CHECK_EQ(strf(info, "title"), "Tokyo Mew Mew New");
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(arr_size(info, "entries"), 2u);
        CHECK_EQ(entry_str(info, 0, "id"), "101");
        CHECK_EQ(entry_str(info, 0, "url"), "https://animationdigitalnetwork.com/video/911/101");
        CHECK_EQ(entry_str(info, 1, "id"), "102");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "ADN");
    }
    {
        auto info = extract_url("https://clyp.it/iynkjk4b", ctx);
        CHECK_EQ(strf(info, "id"), "iynkjk4b");
        CHECK_EQ(strf(info, "title"), "research");
        CHECK_NEAR(numf(info, "duration"), 51.278, 0.01);
        CHECK_NEAR(numf(info, "timestamp"), 1435508781, 1);
        CHECK_EQ(arr_size(info, "formats"), 4u);
        CHECK_EQ(fmt_id(info, 0), "Ogg");
        CHECK_EQ(fmt_id(info, 1), "Mp3");
        CHECK_EQ(fmt_id(info, 2), "SecureOgg");
        CHECK_EQ(fmt_id(info, 3), "wavStreamUrl");
    }
    {
        auto info = extract_url("http://www.buzzfeed.com/abagg/this-angry-ram-destroys-a-punching-bag-like-a-boss?utm_term=4ldqpia", ctx);
        CHECK_EQ(strf(info, "id"), "this-angry-ram-destroys-a-punching-bag-like-a-boss");
        CHECK_EQ(strf(info, "title"), "This Angry Ram Destroys A Punching Bag Like A Boss");
        CHECK_EQ(strf(info, "description"), "Rambro!");
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(arr_size(info, "entries"), 1u);
        CHECK_EQ(entry_str(info, 0, "url"), "https://www.youtube.com/watch?v=aVCR29aE_OQ");
    }
    {
        auto info = extract_url("http://www.byutv.org/watch/6587b9a3-89d2-42a6-a7f7-fd2f81840a7d/studio-c-season-5-episode-5", ctx);
        CHECK_EQ(strf(info, "id"), "6587b9a3-89d2-42a6-a7f7-fd2f81840a7d");
        CHECK_EQ(strf(info, "title"), "Season 5 Episode 5");
        CHECK_EQ(strf(info, "display_id"), "studio-c-season-5-episode-5");
        CHECK_NEAR(numf(info, "duration"), 1486.486, 0.01);
        CHECK_EQ(arr_size(info, "formats"), 3u);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_id(info, 1), "hls-2500");
        CHECK_EQ(fmt_id(info, 2), "mp4");
    }
    {
        auto info = extract_url("https://www.canalalpha.ch/play/le-journal/episode/24520/jeudi-28-octobre-2021", ctx);
        CHECK_EQ(strf(info, "id"), "24520");
        CHECK_EQ(strf(info, "title"), "Jeudi 28 octobre 2021");
        CHECK_NEAR(numf(info, "duration"), 1125, 1);
        CHECK_EQ(arr_size(info, "formats"), 3u);
        CHECK_EQ(fmt_id(info, 0), "");
        CHECK_EQ(fmt_id(info, 1), "hls-800");
        CHECK_EQ(fmt_id(info, 2), "hls-2500");
    }
    {
        auto info = extract_url("https://www.mycanal.fr/d17-emissions/lolywood/p/1397061", ctx);
        CHECK_EQ(strf(info, "id"), "1397061");
        CHECK_EQ(strf(info, "title"), "Euro 2016 : Je prefere te prevenir - Lolywood - Episode 34");
        CHECK_EQ(strf(info, "display_id"), "lolywood");
        CHECK_NEAR(numf(info, "duration"), 300, 1);
        CHECK_EQ(numf(info, "view_count"), 100);
        CHECK_EQ(numf(info, "like_count"), 5);
        CHECK_EQ(arr_size(info, "formats"), 3u);
        CHECK_EQ(fmt_id(info, 0), "HD");
        CHECK_EQ(fmt_id(info, 1), "HLS-800");
        CHECK_EQ(fmt_id(info, 2), "HLS-2500");
    }
    {
        auto info = extract_url("https://embed.cloudycdn.services/ltv/media/46k_d23-6000-105?", ctx);
        CHECK_EQ(strf(info, "id"), "46k_d23-6000-105");
        CHECK_EQ(strf(info, "title"), "D23-6000-105_cetstud");
        CHECK_NEAR(numf(info, "duration"), 1442, 1);
        CHECK_NEAR(numf(info, "timestamp"), 1700560800, 1);
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "800");
        CHECK_EQ(fmt_id(info, 1), "2500");
    }
    {
        auto info = extract_url("https://crowdbunker.com/v/0z4Kms8pi8I", ctx);
        CHECK_EQ(strf(info, "id"), "0z4Kms8pi8I");
        CHECK_EQ(strf(info, "title"), "117) Pass vax et solutions");
        CHECK_NEAR(numf(info, "duration"), 5386, 1);
        CHECK_EQ(strf(info, "uploader"), "Jeremie Mercier");
        CHECK_EQ(strf(info, "uploader_id"), "UCeN_qQV829NYf0pvPJhW5dQ");
        CHECK_EQ(numf(info, "view_count"), 1000);
        CHECK_EQ(numf(info, "like_count"), 42);
        CHECK_EQ(arr_size(info, "formats"), 4u);
        CHECK_EQ(fmt_id(info, 0), "dash-v720");
        CHECK_EQ(fmt_id(info, 1), "dash-v360");
        CHECK_EQ(fmt_id(info, 2), "hls-800");
        CHECK_EQ(fmt_id(info, 3), "hls-2500");
    }
    {
        auto info = extract_url("https://crowdbunker.com/@Milan_UHRIN", ctx);
        CHECK_EQ(strf(info, "id"), "Milan_UHRIN");
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(arr_size(info, "entries"), 3u);
        CHECK_EQ(entry_str(info, 0, "id"), "vid1");
        CHECK_EQ(entry_str(info, 1, "id"), "vid2");
        CHECK_EQ(entry_str(info, 2, "id"), "vid3");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "CrowdBunker");
    }
    {
        auto info = extract_url("https://www.chilloutzone.net/video/enemene-meck-alle-katzen-weg.html", ctx);
        CHECK_EQ(strf(info, "id"), "enemene-meck-alle-katzen-weg");
        CHECK_EQ(strf(info, "title"), "Enemene Meck - Alle Katzen weg");
        CHECK_NEAR(numf(info, "duration"), 24, 1);
        CHECK_EQ(strf(info, "description"), "Ist das der Umkehrschluss?");
        CHECK_EQ(strf(info, "url"), "https://cdn.example.com/coz/video.mp4");
    }
    {
        auto info = extract_url("https://www.chilloutzone.net/video/eine-sekunde-bevor.html", ctx);
        CHECK_EQ(strf(info, "_type"), "url");
        CHECK_EQ(strf(info, "url"), "1YVQaAgHyRU");
        CHECK_EQ(strf(info, "ie_key"), "Youtube");
    }
    {
        auto info = extract_url("https://dbtg.tv/cvid/7605304", ctx);
        CHECK_EQ(strf(info, "id"), "7605304");
        CHECK_EQ(strf(info, "title"), "145. Sitzung vom 15.12.2023, TOP 24 Barrierefreiheit");
        CHECK_EQ(strf(info, "description"), "Befragung der Bundesregierung");
        CHECK_EQ(arr_size(info, "formats"), 4u);
        CHECK_EQ(fmt_id(info, 0), "instance-800");
        CHECK_EQ(fmt_id(info, 1), "instance-2500");
        CHECK_EQ(fmt_id(info, 2), "audio1");
        CHECK_EQ(fmt_id(info, 3), "download1");
    }
    {
        auto info = extract_url("https://media.ccc.de/v/30C3_-_5443_-_en_-_saal_g_-_201312281830_-_introduction_to_processor_design_-_byterazor", ctx);
        CHECK_EQ(strf(info, "id"), "1839");
        CHECK_EQ(strf(info, "title"), "Introduction to Processor Design");
        CHECK_EQ(strf(info, "display_id"), "30C3_-_5443_-_en_-_saal_g_-_201312281830_-_introduction_to_processor_design_-_byterazor");
        CHECK_NEAR(numf(info, "duration"), 3710, 1);
        CHECK_NEAR(numf(info, "timestamp"), 1388251800, 1);
        CHECK_EQ(numf(info, "view_count"), 500);
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "en-h264-hd");
        CHECK_EQ(fmt_id(info, 1), "en-mp3");
    }
    {
        auto info = extract_url("https://media.ccc.de/c/30c3", ctx);
        CHECK_EQ(strf(info, "id"), "30c3");
        CHECK_EQ(strf(info, "title"), "30C3");
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(arr_size(info, "entries"), 2u);
        CHECK_EQ(entry_str(info, 0, "url"), "https://media.ccc.de/v/30C3_-_5443_-_en_-_saal_g_-_201312281830_-_introduction_to_processor_design_-_byterazor");
        CHECK_EQ(entry_str(info, 1, "url"), "https://media.ccc.de/v/32c3-7368-shopshifting");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "CCC");
    }
    {
        auto info = extract_url("https://www.cpac.ca/episode?id=fc7edcae-4660-47e1-ba61-5b7f29a9db0f", ctx);
        CHECK_EQ(strf(info, "id"), "fc7edcae-4660-47e1-ba61-5b7f29a9db0f");
        CHECK_EQ(strf(info, "title"), "News Conference to Celebrate National Kindness Week");
        CHECK_NEAR(numf(info, "timestamp"), 1644919200, 1);
        CHECK(getf(info, "is_live") && !getf(info, "is_live")->as_bool());
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_id(info, 1), "hls-2500");
    }
    {
        auto info = extract_url("https://www.cpac.ca/program?id=6", ctx);
        CHECK_EQ(strf(info, "id"), "id=6");
        CHECK_EQ(strf(info, "title"), "Headline Politics");
        CHECK_EQ(strf(info, "description"), "CPAC program desc");
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(arr_size(info, "entries"), 3u);
        CHECK_EQ(entry_str(info, 0, "url"), "https://www.cpac.ca/episode?id=aaaaaaaa-1111-2222-3333-444444444444");
        CHECK_EQ(entry_str(info, 1, "url"), "https://www.cpac.ca/episode?id=bbbbbbbb-1111-2222-3333-444444444444");
        CHECK_EQ(entry_str(info, 2, "url"), "https://www.cpac.ca/episode?id=cccccccc-1111-2222-3333-444444444444");
    }
    {
        auto info = extract_url("https://elearn.brilliantpala.org/courses/98/contents/36683/", ctx);
        CHECK_EQ(strf(info, "id"), "98-36683");
        CHECK_EQ(strf(info, "title"), "Physical World, Units and Measurements  - 1");
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(arr_size(info, "entries"), 1u);
        CHECK_EQ(entry_str(info, 0, "id"), "23577");
        const Value* entries = getf(info, "entries");
        const Value& entry = entries->as_array()[0];
        CHECK_EQ(arr_size(entry, "formats"), 2u);
        CHECK_EQ(fmt_id(entry, 0), "800");
        CHECK_EQ(fmt_id(entry, 1), "2500");
    }
    {
        auto info = extract_url("https://play.caracoltv.com/videoDetails/OTo4NGFmNjUwOWQ2ZmM0NTg2YWRiOWU0MGNhOWViOWJkYQ==", ctx);
        CHECK_EQ(strf(info, "id"), "series1");
        CHECK_EQ(strf(info, "title"), "La teoria del promedio");
        CHECK_EQ(strf(info, "description"), "Caracol desc");
        CHECK_EQ(numf(info, "episode_number"), 1);
        CHECK(getf(info, "is_live") && !getf(info, "is_live")->as_bool());
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "800");
        CHECK_EQ(fmt_id(info, 1), "2500");
    }
    {
        auto info = extract_url("https://play.caracoltv.com/videoDetails/OTo3OWM4ZTliYzQxMmM0MTMxYTk4Mjk2YjdjNGQ4NGRkOQ==/ella?season=0", ctx);
        CHECK_EQ(strf(info, "id"), "OTo3OWM4ZTliYzQxMmM0MTMxYTk4Mjk2YjdjNGQ4NGRkOQ==");
        CHECK_EQ(strf(info, "title"), "Ella");
        CHECK_EQ(strf(info, "description"), "Ella desc");
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(arr_size(info, "entries"), 1u);
        CHECK_EQ(entry_str(info, 0, "id"), "ep1");
        const Value* entries = getf(info, "entries");
        const Value& entry = entries->as_array()[0];
        CHECK_EQ(arr_size(entry, "formats"), 2u);
        CHECK_EQ(fmt_id(entry, 0), "800");
        CHECK_EQ(fmt_id(entry, 1), "2500");
    }
    {
        auto info = extract_url("http://coub.com/view/5u5n1", ctx);
        CHECK_EQ(strf(info, "id"), "5u5n1");
        CHECK_EQ(strf(info, "title"), "The Matrix Moonwalk");
        CHECK_NEAR(numf(info, "duration"), 4.6, 0.01);
        CHECK_NEAR(numf(info, "timestamp"), 1428487200, 1);
        CHECK_EQ(strf(info, "uploader"), "Artyom Loskutnikov");
        CHECK_EQ(strf(info, "uploader_id"), "artyom.loskutnikov");
        CHECK_EQ(numf(info, "age_limit"), 0);
        CHECK_EQ(numf(info, "view_count"), 1000);
        CHECK_EQ(numf(info, "like_count"), 50);
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/coub.jpg");
        CHECK_EQ(arr_size(info, "formats"), 5u);
        CHECK_EQ(fmt_id(info, 0), "html5-video-high");
        CHECK_EQ(fmt_id(info, 1), "html5-video-med");
        CHECK_EQ(fmt_id(info, 2), "html5-audio-high");
        CHECK_EQ(fmt_id(info, 3), "iphone");
        CHECK_EQ(fmt_id(info, 4), "mobile-audio");
    }
    {
        auto info = extract_url("https://www.3cat.cat/3cat/lespot-de-la-marato-de-tv3/video/5630208/", ctx);
        CHECK_EQ(strf(info, "id"), "5630208");
        CHECK_EQ(strf(info, "title"), "L'espot de La Marato 2016");
        CHECK_NEAR(numf(info, "duration"), 79, 1);
        CHECK_NEAR(numf(info, "timestamp"), 1478599200, 1);
        CHECK_EQ(numf(info, "age_limit"), 0);
        CHECK_EQ(numf(info, "episode_number"), 5);
        CHECK_EQ(arr_size(info, "formats"), 3u);
        CHECK_EQ(fmt_id(info, 0), "dash-v720");
        CHECK_EQ(fmt_id(info, 1), "dash-v360");
        CHECK_EQ(fmt_id(info, 2), "576p");
    }
    {
        auto info = extract_url("http://www.ctvnews.ca/video?clipId=901995", ctx);
        CHECK_EQ(strf(info, "_type"), "url");
        CHECK_EQ(strf(info, "id"), "901995");
        CHECK_EQ(strf(info, "url"), "9c9media:ctvnews_web:901995");
        CHECK_EQ(strf(info, "ie_key"), "NineCNineMedia");
    }
    {
        auto info = extract_url("http://www.ctvnews.ca/video?playlistId=1.2966224", ctx);
        CHECK_EQ(strf(info, "id"), "1.2966224");
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(arr_size(info, "entries"), 2u);
        CHECK_EQ(entry_str(info, 0, "id"), "901995");
        CHECK_EQ(entry_str(info, 1, "id"), "901996");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "NineCNineMedia");
    }
    {
        auto info = extract_url("https://www.bibeltv.de/mediathek/videos/344436-alte-wege", ctx);
        CHECK_EQ(strf(info, "id"), "344436");
        CHECK_EQ(strf(info, "title"), "Alte Wege");
        CHECK_EQ(strf(info, "_type"), "video");
        CHECK_NEAR(numf(info, "duration"), 150, 1);
        CHECK_NEAR(numf(info, "timestamp"), 1677837600, 1);
        CHECK_EQ(numf(info, "view_count"), 100);
        CHECK_EQ(numf(info, "like_count"), 5);
        CHECK_EQ(numf(info, "season_number"), 1);
        CHECK_EQ(numf(info, "episode_number"), 1);
        CHECK_EQ(arr_size(info, "formats"), 3u);
        CHECK_EQ(fmt_id(info, 0), "800");
        CHECK_EQ(fmt_id(info, 1), "2500");
        CHECK_EQ(fmt_id(info, 2), "");
    }
    {
        auto info = extract_url("https://www.bibeltv.de/mediathek/serien/333485-ein-wunder-fuer-jeden-tag", ctx);
        CHECK_EQ(strf(info, "id"), "333485");
        CHECK_EQ(strf(info, "title"), "Ein Wunder fuer jeden Tag");
        CHECK_EQ(strf(info, "description"), "Series desc");
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(arr_size(info, "entries"), 2u);
        CHECK_EQ(entry_str(info, 0, "id"), "111");
        CHECK_EQ(entry_str(info, 0, "title"), "Vid One");
        CHECK_EQ(entry_str(info, 0, "url"), "https://www.bibeltv.de/mediathek/videos/vid-one");
        CHECK_EQ(entry_str(info, 1, "id"), "222");
        CHECK_EQ(entry_str(info, 1, "url"), "https://www.bibeltv.de/mediathek/videos/vid-two");
    }
    {
        auto info = extract_url("https://www.bibeltv.de/livestreams/bibeltv/", ctx);
        CHECK_EQ(strf(info, "id"), "bibeltv");
        CHECK_EQ(strf(info, "title"), "Bibel TV live");
        CHECK(getf(info, "is_live") && getf(info, "is_live")->as_bool());
        CHECK_EQ(strf(info, "thumbnail"), "https://streampreview.bibeltv.de/bibeltv.webp");
        CHECK_EQ(arr_size(info, "formats"), 0u);
    }
    {
        auto info = extract_url("http://app.curiositystream.com/video/2", ctx);
        CHECK_EQ(strf(info, "id"), "2");
        CHECK_EQ(strf(info, "title"), "How Did You Develop The Internet?");
        CHECK_NEAR(numf(info, "duration"), 158, 1);
        CHECK_EQ(strf(info, "series_id"), "2");
        CHECK_EQ(strf(info, "channel"), "Curiosity Stream");
        CHECK_EQ(strf(info, "thumbnail"), "https://img.curiositystream.com/big.jpg");
        CHECK_EQ(arr_size(info, "formats"), 4u);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_id(info, 1), "hls-2500");
        CHECK_EQ(fmt_id(info, 2), "http");
        CHECK_EQ(fmt_id(info, 3), "http");
    }
    {
        auto info = extract_url("https://curiositystream.com/collections/86", ctx);
        CHECK_EQ(strf(info, "id"), "86");
        CHECK_EQ(strf(info, "title"), "Staff Picks");
        CHECK_EQ(strf(info, "description"), "CS collection desc");
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(arr_size(info, "entries"), 2u);
        CHECK_EQ(entry_str(info, 0, "id"), "2");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "CuriosityStream");
        CHECK_EQ(entry_str(info, 1, "id"), "3");
        CHECK_EQ(entry_str(info, 1, "ie_key"), "CuriosityStreamSeries");
    }
    {
        auto info = extract_url("https://curiositystream.com/series/2", ctx);
        CHECK_EQ(strf(info, "id"), "2");
        CHECK_EQ(strf(info, "title"), "Staff Picks");
        CHECK_EQ(arr_size(info, "entries"), 2u);
        CHECK_EQ(entry_str(info, 0, "id"), "2");
        CHECK_EQ(entry_str(info, 1, "id"), "3");
    }
    {
        auto info = extract_url("http://www.c-span.org/video/?c4486943/cspan-international-health-care-models", ctx);
        CHECK_EQ(strf(info, "id"), "c4486943");
        CHECK_EQ(strf(info, "title"), "JW title");
        CHECK_EQ(strf(info, "description"), "JW desc");
        CHECK_NEAR(numf(info, "duration"), 3600, 1);
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/cspan.jpg");
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_id(info, 1), "hls-2500");
        const Value* fmts = getf(info, "formats");
        const Value& f0 = fmts->as_array()[0];
        const Value* headers = getf(f0, "http_headers");
        CHECK(headers && strf(*headers, "Referer") == "http://www.c-span.org/video/?c4486943/cspan-international-health-care-models");
    }
    {
        auto info = extract_url("https://www.c-span.org/congress/?chamber=house&date=2017-12-13&t=1513208380", ctx);
        CHECK_EQ(strf(info, "id"), "house_2017-12-13");
        CHECK_EQ(strf(info, "title"), "Congressional Chronicle - Members of Congress, Hearings and More");
        CHECK_EQ(strf(info, "description"), "Congress desc");
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "800");
        CHECK_EQ(fmt_id(info, 1), "2500");
        const Value* headers = getf(info, "http_headers");
        CHECK(headers && strf(*headers, "Referer") == "https://www.c-span.org/");
    }
    {
        auto info = extract_url("http://www.cda.pl/video/5749950c", ctx);
        CHECK_EQ(strf(info, "id"), "5749950c");
        CHECK_EQ(strf(info, "title"), "Oto dlaczego przed zakretem nalezy zwolnic.");
        CHECK_NEAR(numf(info, "duration"), 39, 1);
        CHECK_EQ(strf(info, "uploader"), "crash404");
        CHECK_EQ(numf(info, "age_limit"), 0);
        CHECK_NEAR(numf(info, "average_rating"), 4.5, 0.01);
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/cda.jpg");
        CHECK_EQ(arr_size(info, "formats"), 1u);
        CHECK_EQ(fmt_id(info, 0), "720p");
    }
    {
        auto info = extract_url("https://www.cda.pl/domino264/folder/31188385", ctx);
        CHECK_EQ(strf(info, "id"), "31188385");
        CHECK_EQ(strf(info, "title"), "SERIA DRUGA");
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(arr_size(info, "entries"), 2u);
        CHECK_EQ(entry_str(info, 0, "id"), "5749950c");
        CHECK_EQ(entry_str(info, 1, "id"), "57413289");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "CDA");
    }
    {
        auto info = extract_url("http://www.clip.rs/premijera-frajle-predstavljaju-novi-spot-za-pesmu-moli-me-moli/3732", ctx);
        CHECK_EQ(strf(info, "id"), "1488842.1399140381");
        CHECK_EQ(strf(info, "title"), "PREMIJERA Frajle predstavljaju novi spot");
        CHECK_EQ(strf(info, "display_id"), "premijera-frajle-predstavljaju-novi-spot-za-pesmu-moli-me-moli");
        CHECK_NEAR(numf(info, "duration"), 229, 1);
        CHECK_NEAR(numf(info, "timestamp"), 1459850400, 1);
        CHECK_EQ(arr_size(info, "formats"), 3u);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_id(info, 2), "mp4");
    }
    {
        auto info = extract_url("http://onet.tv/k/openerfestival/open-er-festival-2016-najdziwniejsze-wymagania-gwiazd/qbpyqc", ctx);
        CHECK_EQ(strf(info, "id"), "qbpyqc");
        CHECK_EQ(strf(info, "display_id"), "open-er-festival-2016-najdziwniejsze-wymagania-gwiazd");
        CHECK_EQ(strf(info, "title"), "PREMIJERA Frajle predstavljaju novi spot");
        CHECK_NEAR(numf(info, "duration"), 229, 1);
        CHECK_NEAR(numf(info, "timestamp"), 1459850400, 1);
        CHECK_EQ(arr_size(info, "formats"), 3u);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_id(info, 2), "mp4");
    }
    {
        auto info = extract_url("onetmvp:1488842.1399140381", ctx);
        CHECK_EQ(strf(info, "id"), "1488842.1399140381");
        CHECK_EQ(strf(info, "title"), "PREMIJERA Frajle");
        CHECK_EQ(strf(info, "description"), "Onet meta desc");
        CHECK_NEAR(numf(info, "duration"), 229, 1);
        CHECK_NEAR(numf(info, "timestamp"), 1459850400, 1);
        CHECK_EQ(arr_size(info, "formats"), 3u);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_id(info, 2), "mp4");
    }

    // URL matching smoke checks (find_extractor over the full registry).
    CHECK(find_extractor("https://www.bet.com/video-clips/w9mk7v") != nullptr);
    CHECK(find_extractor("https://www.mtv.com/video-clips/syolsj") != nullptr);
    CHECK(find_extractor("https://mlssoccer.app.box.com/s/0evd2o3e08l60lr4ygukepvnkord1o1x/file/510727257538") != nullptr);
    CHECK(find_extractor("https://www.brainpop.com/health/conflictresolution/martinlutherkingjr/movie") != nullptr);
    CHECK(find_extractor("https://jr.brainpop.com/health/feelingsandsel/emotions/") != nullptr);
    CHECK(find_extractor("https://www.abc.net.au/news/2015-10-23/nab-lifts-interest-rates-following-westpac-and-cba/6880080") != nullptr);
    CHECK(find_extractor("https://iview.abc.net.au/show/utopia/series/1/video/CO1211V001S00") != nullptr);
    CHECK(find_extractor("https://iview.abc.net.au/show/upper-middle-bogan") != nullptr);
    CHECK(find_extractor("https://animationdigitalnetwork.com/video/558-fruits-basket/9841-episode-1-a-ce-soir") != nullptr);
    CHECK(find_extractor("https://animationdigitalnetwork.com/video/911-tokyo-mew-mew-new") != nullptr);
    CHECK(find_extractor("https://clyp.it/iynkjk4b") != nullptr);
    CHECK(find_extractor("http://www.buzzfeed.com/abagg/this-angry-ram-destroys-a-punching-bag-like-a-boss") != nullptr);
    CHECK(find_extractor("http://www.byutv.org/watch/6587b9a3-89d2-42a6-a7f7-fd2f81840a7d/studio-c-season-5-episode-5") != nullptr);
    CHECK(find_extractor("https://www.canalalpha.ch/play/le-journal/episode/24520/jeudi-28-octobre-2021") != nullptr);
    CHECK(find_extractor("https://www.mycanal.fr/d17-emissions/lolywood/p/1397061") != nullptr);
    CHECK(find_extractor("https://embed.cloudycdn.services/ltv/media/46k_d23-6000-105") != nullptr);
    CHECK(find_extractor("https://crowdbunker.com/v/0z4Kms8pi8I") != nullptr);
    CHECK(find_extractor("https://crowdbunker.com/@Milan_UHRIN") != nullptr);
    CHECK(find_extractor("https://www.chilloutzone.net/video/enemene-meck-alle-katzen-weg.html") != nullptr);
    CHECK(find_extractor("https://dbtg.tv/cvid/7605304") != nullptr);
    CHECK(find_extractor("https://media.ccc.de/v/30C3_-_5443_-_en_-_saal_g_-_201312281830_-_introduction_to_processor_design_-_byterazor") != nullptr);
    CHECK(find_extractor("https://media.ccc.de/c/30c3") != nullptr);
    CHECK(find_extractor("https://www.cpac.ca/episode?id=fc7edcae-4660-47e1-ba61-5b7f29a9db0f") != nullptr);
    CHECK(find_extractor("https://www.cpac.ca/program?id=6") != nullptr);
    CHECK(find_extractor("https://elearn.brilliantpala.org/courses/98/contents/36683/") != nullptr);
    CHECK(find_extractor("https://play.caracoltv.com/videoDetails/OTo4NGFmNjUwOWQ2ZmM0NTg2YWRiOWU0MGNhOWViOWJkYQ==") != nullptr);
    CHECK(find_extractor("http://coub.com/view/5u5n1") != nullptr);
    CHECK(find_extractor("https://www.3cat.cat/3cat/lespot-de-la-marato-de-tv3/video/5630208/") != nullptr);
    CHECK(find_extractor("http://www.ctvnews.ca/video?clipId=901995") != nullptr);
    CHECK(find_extractor("https://www.bibeltv.de/mediathek/videos/344436-alte-wege") != nullptr);
    CHECK(find_extractor("https://www.bibeltv.de/mediathek/serien/333485-ein-wunder-fuer-jeden-tag") != nullptr);
    CHECK(find_extractor("https://www.bibeltv.de/livestreams/bibeltv/") != nullptr);
    CHECK(find_extractor("http://app.curiositystream.com/video/2") != nullptr);
    CHECK(find_extractor("https://curiositystream.com/collections/86") != nullptr);
    CHECK(find_extractor("https://curiositystream.com/series/2") != nullptr);
    CHECK(find_extractor("http://www.c-span.org/video/?c4486943/cspan-international-health-care-models") != nullptr);
    CHECK(find_extractor("https://www.c-span.org/congress/?chamber=house&date=2017-12-13") != nullptr);
    CHECK(find_extractor("http://www.cda.pl/video/5749950c") != nullptr);
    CHECK(find_extractor("https://www.cda.pl/domino264/folder/31188385") != nullptr);
    CHECK(find_extractor("http://www.clip.rs/premijera-frajle-predstavljaju-novi-spot-za-pesmu-moli-me-moli/3732") != nullptr);
    CHECK(find_extractor("http://onet.tv/k/openerfestival/open-er-festival-2016-najdziwniejsze-wymagania-gwiazd/qbpyqc") != nullptr);
    CHECK(find_extractor("onetmvp:1488842.1399140381") != nullptr);
    return test_finish("extractors_group19");
}
