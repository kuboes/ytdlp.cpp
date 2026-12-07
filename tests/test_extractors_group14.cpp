// Tests for src/extractors_group14.cpp (site extractors, group 14).
// The fetcher serves canned pages, so no real site is contacted.
// Fixtures are minimal pages containing exactly what each Python
// _real_extract reads (see yt-dlp-src/yt_dlp/extractor/*.py); expected
// values are from cpp/scripts/oracle_group14.py (fresh run).
#include "extractor_base.hpp"
#include "extractors_group14.hpp"
#include "utils_url.hpp"

#include <functional>
#include <memory>
#include <set>

#include "test_common.hpp"

using namespace ytdlp;

static const char* kM3u8Media = R"M3U8(#EXTM3U
#EXT-X-VERSION:3
#EXT-X-TARGETDURATION:10
#EXT-X-MEDIA-SEQUENCE:0
#EXTINF:10.0,
seg1.ts
#EXTINF:10.0,
seg2.ts
)M3U8";
static const char* kM3u8Master = R"M3U8(#EXTM3U
#EXT-X-VERSION:3
#EXT-X-STREAM-INF:BANDWIDTH=800000,RESOLUTION=640x360,CODECS="avc1.4d401e,mp4a.40.2"
low.m3u8
#EXT-X-STREAM-INF:BANDWIDTH=2500000,RESOLUTION=1280x720,CODECS="avc1.64001f,mp4a.40.2"
high.m3u8
)M3U8";
static const char* kMpd = R"MPD(<?xml version="1.0" encoding="UTF-8"?>
<MPD xmlns="urn:mpeg:dash:schema:mpd:2011" mediaPresentationDuration="PT60S" type="static">
  <Period id="p0" duration="PT60S">
    <AdaptationSet mimeType="video/mp4" contentType="video">
      <SegmentTemplate timescale="1" duration="6" media="seg-$Number$.m4s" initialization="init-$Bandwidth$.m4s"/>
      <Representation id="v720" bandwidth="2500000" width="1280" height="720" codecs="avc1.64001f" frameRate="30"/>
      <Representation id="v360" bandwidth="800000" width="640" height="360" codecs="avc1.4d401e"/>
    </AdaptationSet>
  </Period>
</MPD>)MPD";

static const char* kUdemyPage = R"PAGE(<html><head><title>Java Tutorial | Udemy</title></head><body>
<div ng-init='course={"id": 999, "title": "Java Tutorial"};'></div>
</body></html>)PAGE";
static const char* kUdemyLecture = R"PAGE({"title": "Introduction and Installation", "description": "Intro desc here",
"asset": {"id": 160614, "asset_type": "Video", "thumbnail_url": "https://cdn.example.com/udemy.jpg",
"data": {"duration": 579.29, "outputs": {"720": {"url": "https://cdn.example.com/udemy-720.mp4", "height": 720, "width": 1280}}},
"download_urls": {"Video": [{"label": "720", "file": "https://cdn.example.com/udemy-720.mp4", "type": "video/mp4"}]},
"stream_urls": {"Video": [{"label": "720", "file": "https://cdn.example.com/udemy/index.m3u8", "type": "application/x-mpegURL"}]},
"captions": [{"url": "https://cdn.example.com/udemy-en.vtt", "locale": {"locale": "en"}, "source": "user"}]}})PAGE";
static const char* kUdemyCurriculum = R"PAGE({"results": [
{"_class": "chapter", "object_index": 1, "title": "Getting Started"},
{"_class": "lecture", "id": 172757, "title": "Introduction and Installation", "asset": {"asset_type": "Video"}},
{"_class": "lecture", "id": 172758, "title": "Reading Notes", "asset": {"asset_type": "Article"}},
{"_class": "quiz", "id": 172759, "title": "Quiz One"},
{"_class": "lecture", "id": 172760, "title": "Installation on Mac", "asset": {"asset_type": "Video"}}
]})PAGE";

static const char* kUdnPage = R"PAGE(<html><body>
<script>var options = {"video": {"mp4": "https://api.example.com/udn/mp4", "m3u8": "https://api.example.com/udn/index.m3u8"}, "title": "UDN Title Here", "poster": "https://cdn.example.com/udn.jpg"};</script>
</body></html>)PAGE";

static const char* kUfcStream = R"PAGE({"playerUrlCallback": "https://example.com/dve/123.json"})PAGE";
static const char* kUfcDve = R"PAGE({"name": "UFC Fight Night", "hlsUrl": "https://cdn.example.com/ufc/index.m3u8", "dashUrl": "https://cdn.example.com/ufc/index.mpd", "thumbnailUrl": "https://cdn.example.com/ufc.jpg", "description": "UFC desc here", "duration": 3600, "tags": ["mma"], "subtitles": [{"url": "https://cdn.example.com/ufc-en.vtt", "lang": "en_US"}]})PAGE";

static const char* kUlizaPlayerPage = R"PAGE(<html><body><script>
var src = "https://vms-api.p.uliza.jp/v1/prog-index.m3u8?ss=88f3109a-f503-4d0f-a9f7-9f39ac745d84";
</script></body></html>)PAGE";
static const char* kUlizaDvrMaster = R"M3U8(#EXTM3U
#EXT-X-VERSION:3
#EXT-X-STREAM-INF:BANDWIDTH=800000,RESOLUTION=640x360
https://cdn.example.com/hls/dvr/low.m3u8
#EXT-X-STREAM-INF:BANDWIDTH=2500000,RESOLUTION=1280x720
https://cdn.example.com/hls/dvr/high.m3u8
)M3U8";
static const char* kUlizaPortalPage = R"PAGE(<html><head><title>プレゼンテーションプレイヤーのサンプル</title></head><body>
<script src="https://player-api.p.uliza.jp/v1/players/uliza_jp_gallery_normal/promotion/admin?type=presentation&name=cookings&targetid=player1"></script>
</body></html>)PAGE";

static const char* kUolDetail = R"PAGE({"item": {"mediaId": 15951931, "title": "Miss simpatia e encontrada morta", "revision": 2,
"description": "<p>UOL description here</p>", "duration": "10:23", "publishDate": "2016-08-05 10:31:00",
"viewsQtty": 12345, "tags": [{"description": "tag1"}, {"description": "tag2"}],
"thumbSmall": "https://cdn.example.com/uol-s.jpg", "thumbMedium": "https://cdn.example.com/uol-m.jpg",
"thumbWmedium": "https://cdn.example.com/uol-wm.jpg", "thumbLarge": "https://cdn.example.com/uol-l.jpg",
"thumbWlarge": "https://cdn.example.com/uol-wl.jpg", "thumbXlarge": "https://cdn.example.com/uol-xl.jpg"}})PAGE";
static const char* kUolFormats = R"PAGE({"HLS": {"url": "https://cdn.example.com/uol/index.m3u8", "token": "tok1", "sign": "sig1"},
"720p": {"url": "https://cdn.example.com/uol-720.mp4"},
"mobile": {"url": "https://cdn.example.com/uol-mobile.mp4"}})PAGE";

static const char* kUplynkAsset = R"PAGE({"asset": "e89eaf2ce9054aa89d92ddb2d817a52e", "desc": "030816-kgo-530pm-solar-eclipse-vid_web.mp4",
"default_poster_url": "https://cdn.example.com/uplynk.jpg", "duration": 530.2739166666679,
"owner": "4413701bf5a1488db55b767f8ae9d4fa"})PAGE";
static const char* kUplynkPreplay = R"PAGE({"sid": "abc123session"})PAGE";

static const char* kUrortJson = R"PAGE([{"BandId": 33124, "$id": "24", "Title": "The Bomb", "BandName": "Gerilja",
"Image": "gerilja.jpg", "Released": "2010-03-23T00:00:00",
"Files": [{"Quality": 192, "FileType": "mp3", "FileRef": "track1.mp3"},
{"Quality": 128, "FileType": "mp3", "FileRef": "track2.mp3"}]}])PAGE";

static const char* kUrplayPage = R"PAGE(<html><head><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"productData": {
"title": "Om vetenskap, kritiskt tänkande och motstånd", "description": "UR description here",
"duration": 2269, "publishedAt": "2017-12-14T00:00:00Z",
"image": {"1_hd": "https://assets.ur.se/id/203704/images/1_hd.jpg"},
"series": {"seriesTitle": "UR Samtiden - Livet, universum och rymdens märkliga musik"},
"categories": ["Kultur & historia"], "keywords": ["Kritiskt tänkande", "Vetenskap"],
"episodeNumber": null, "ageRanges": [{"from": 15}],
"streamingInfo": {"sv": {"srt": {"language": "swe", "location": "https://cdn.example.com/ur-sv.srt"}}}
}}}}</script></head><body></body></html>)PAGE";
static const char* kUrplaySources = R"PAGE({"sources": {"hls": "https://cdn.example.com/ur/index.m3u8"}})PAGE";

static const char* kUsatodayPage = R"PAGE(<html><body>
<div class="ui-video-data">{"id": 81729424, "brightcove_id": "4799374959001",
"title": "US, France warn Syrian regime ahead of new peace talks",
"thumbnail": "https://cdn.example.com/usatoday.jpg",
"description": "USAToday description here", "length": "1:23",
"asset_metadata": {"items": {"brightcoveaccount": "29906170001", "brightcoveid": "4799374959001"}}}</div>
</body></html>)PAGE";

static const char* kUstreamApi = R"PAGE({"video": {"title": "Young Americans for Liberty February 7, 2012 2:28 AM",
"file_size": "123456", "media_urls": {"mp4": "https://cdn.example.com/ustream.mp4", "flv": null},
"description": "Ustream description here", "created_at": 1328577035, "length": 123.5, "views": 100,
"owner": {"username": "yaliberty", "id": "6780869"},
"thumbnail": {"small": "https://cdn.example.com/us-s.jpg", "large": "https://cdn.example.com/us-l.jpg"}}})PAGE";
static const char* kUstreamEmbedPage = R"PAGE(<html><body><script>
ustream.vars.offAirContentVideoIds=["111","222","333"];
</script></body></html>)PAGE";
static const char* kUstreamChannelPage = R"PAGE(<html><head>
<meta property="ustream:channel_id" content="10874166"/>
</head><body></body></html>)PAGE";
static const char* kUstreamChannelJson = R"PAGE({"data": "<div data-content-id=\"111\"></div>\n<div data-content-id=\"222\"></div>",
"nextUrl": null})PAGE";

static const char* kVbox7Options = R"PAGE({"options": {"src": "https://cdn.example.com/vb/0946fff23c_720.mp4",
"title": "Vbox7 Title Here", "uploader": "zdraveibulgaria", "duration": 2640,
"resolutions": [360, 720]}})PAGE";
static const char* kVbox7Page = R"PAGE(<html><head>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject",
"name": "Vbox7 LD Title", "description": "Vbox7 LD description",
"thumbnailUrl": "https://cdn.example.com/vbox7.jpg", "uploadDate": "2016-08-12T00:00:00Z"}</script>
</head><body></body></html>)PAGE";

static const char* kVevoToken = R"PAGE({"access_token": "tok123", "legacy_token": "tok123", "token_type": "Bearer"})PAGE";
static const char* kVevoVideo = R"PAGE({"artists": [{"name": "Hurts", "role": "Main"}],
"title": "Somebody to Die For", "genres": ["Pop"], "isExplicit": false,
"imageUrl": "https://cdn.example.com/vevo.jpg", "releaseDate": "2013-06-24T00:00:00Z",
"duration": 240, "views": {"total": 12345}})PAGE";
static const char* kVevoStreams = R"PAGE([{"version": 1, "url": "https://cdn.example.com/vevo/video_720p_1280x720_h264_2500_aac_128.mp4"},
{"version": 3, "url": "https://cdn.example.com/vevo/index.m3u8"}])PAGE";
static const char* kVevoPlaylistPage = R"PAGE(<html><body><script>window.__INITIAL_STORE__ = {"default": {"playlists": {"rock123": {"playlistId": "rock123", "name": "Rock Playlist", "description": "Rock desc", "isrcs": ["GB1101300280", "USUV71302923"]}}}};</script></body></html>)PAGE";

static const char* kVgtvApi = R"PAGE({"status": "active",
"streamUrls": {"hls": "https://cdn.example.com/vgtv/index.m3u8",
"mp4": "https://cdn.example.com/vgtv/640_360_800.mp4",
"pseudostreaming": ["https://cdn.example.com/vgtv/1280_720_2500.mp4"]},
"streamType": "vod", "title": "Hevnen er søt: Episode 10 - Abu",
"description": "VGTV description here", "images": {"main": "https://cdn.example.com/vgtv.jpg"},
"published": 1404626400, "duration": 648000, "displays": 12345})PAGE";
static const char* kBtarticlePage = R"PAGE(<html><body><video data-id="23199" src="https://cdn.example.com/bt.mp4"></video></body></html>)PAGE";

static const char* kViceVideos = R"PAGE({"data": {"videos": [{"body": "<p>Vice desc here</p>", "locked": false,
"rating": "TV-14", "thumbnail_url": "https://cdn.example.com/vice.jpg",
"title": "  Pet Cremator Title  "}]}})PAGE";
static const char* kVicePreplay = R"PAGE({"video": {"video_duration": 300, "created_at": 1489664942000,
"video_rating": "TV-14",
"episode": {"episode_number": 3, "id": "ep1"},
"channel": {"name": "vice", "id": "57a204088cb727dec794c67b"},
"season": {"season_number": 1, "id": "s1"},
"show": {"base": {"display_title": "Vice Show Title"}}},
"playURL": "https://cdn.example.com/vice/index.m3u8",
"subtitleURLs": [{"url": "https://cdn.example.com/vice-en.vtt", "languages": [{"language_code": "en"}]}]})PAGE";
static const char* kViceShows = R"PAGE({"data": {"shows": [{"dek": "Show desc here", "id": "57a2040c8cb727dec794c901",
"title": "F*ck, That’s Delicious"}]}})PAGE";
static const char* kViceShowPage1 = R"PAGE({"data": {"videos": [
{"body": "", "id": "v1", "url": "https://video.vice.com/en_us/video/a/58c69e38a55424f1227dc3f7"},
{"body": "", "id": "v2", "url": "https://video.vice.com/en_us/video/b/58c69e38a55424f1227dc3f8"}]}})PAGE";
static const char* kViceShowPage2 = R"PAGE({"data": {"videos": []}})PAGE";
static const char* kViceArticles = R"PAGE({"data": {"articles": [{"body": "article body text here",
"embed_code": "<div data-video-url=\"https://video.vice.com/en_us/video/x/58c69e38a55424f1227dc3f7\"></div>"}]}})PAGE";

static const char* kViddlerApi = R"PAGE({"video": {"title": "Video Made Easy", "description": "Viddler desc here",
"upload_time": 1335371429, "thumbnail_url": "//cdn.example.com/viddler.jpg",
"author": "viddler", "length": 100.89, "view_count": 1000, "comment_count": 5,
"tags": [{"text": "video content"}, {"text": "how to"}],
"files": [{"status": "ready", "profile_id": "720p", "profile_name": "720p",
"url": "//cdn.example.com/vid-720.mov", "width": 1280, "height": 720, "size": 12345, "ext": "mov",
"cdn_url": "//cdn2.example.com/vid-720.mov", "html5_video_source": "//cdn.example.com/vid-720.mp4"},
{"status": "encoding", "profile_id": "1080p", "profile_name": "1080p",
"url": "//cdn.example.com/vid-1080.mov", "width": 1920, "height": 1080, "size": 99999, "ext": "mov"}]}})PAGE";

static const char* kVideaXml = R"PAGE(<?xml version="1.0" encoding="UTF-8"?>
<root><video><title>Videa Title Here</title>
<poster_src>//cdn.example.com/videa.jpg</poster_src>
<duration>21</duration><is_adult_content>0</is_adult_content></video>
<video_sources>
<video_source name="720p" exp="1234567890" codecs="avc1.64001f, mp4a.40.2" mimetype="video/mp4" width="1280" height="720">https://cdn.example.com/videa-720.mp4</video_source>
<video_source name="360p" codecs="avc1.4d401e, mp4a.40.2" mimetype="video/mp4" width="640" height="360">https://cdn.example.com/videa-360.mp4</video_source>
</video_sources>
<hash_values><hash_value_720p>abc123hash</hash_value_720p></hash_values></root>)PAGE";
// Nonce page generated from VideaIE._STATIC_SECRET (one repeated secret
// char); spliced in from /tmp/videa_page.txt at build time.
static const char* kVideaPlayerPage = R"PAGE(<html><body><script>var _xt = "kkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkk0123456789abcdef0123456789abcdefxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx";</script></body></html>)PAGE";
static const char* kVideaVideoPage = R"PAGE(<html><body><iframe src="/player?v=8YfIAjxwWGwT8HVQ"></iframe></body></html>)PAGE";

static const char* kVideocampusPage = R"PAGE(<html><head>
<meta property="og:title" content="Was ist selbstgesteuertes Lernen?"/>
<meta property="og:description" content="Videocampus description here"/>
<meta property="og:image" content="https://videocampus.sachsen.de/cache/6f4a85096ba24cb398e6ce54446b57ae.jpg"/>
</head><body></body></html>)PAGE";
static const char* kVimpPage = R"PAGE(<html><head><title>Designtheorie 1 SoSe 2020 - Channels - ViMP OTH Regensburg</title></head><body></body></html>)PAGE";
static const char* kVimpAjax0 = R"PAGE("/video/Design-A/aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
"/video/Design-B/bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb")PAGE";
static const char* kVimpAjax1 = R"PAGE(no videos here)PAGE";

static const char* kVideopressApi = R"PAGE({"title": "VideoPress Demo", "description": "", "duration": 635000,
"file_url_base": {"https": "https://videos.files.wordpress.com/"},
"files": {"std": {"mp4": "std/video.mp4", "ogg": "std/video.ogg"}, "hd": {"mp4": "hd/video.mp4"}},
"original": "https://videos.files.wordpress.com/original/video.mp4",
"poster": "https://videos.files.wordpress.com/poster.jpg", "rating": "G",
"upload_date": "2015-06-22T08:38:55+00:00", "width": 1280, "height": 720})PAGE";

static const char* kVidflexPage = R"PAGE(<html><head>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject",
"name": "NWT: Mic’d up with Jamie Lee Rattray",
"description": "Vidflex description here", "uploadDate": "2021-10-15T00:00:00Z",
"duration": "PT115S", "thumbnailUrl": "https://wpmedia01-a.akamaihd.net/en/asset/public/image/vf.jpg",
"keywords": "English,2021,National Women's Team"}</script>
</head><body><script>var x = {content_api: "https://example.com/vidflex/content.json"};</script></body></html>)PAGE";
// Base64 config JSON ({"media": {"source": [...]}}); spliced from
// /tmp/vidflex_b64.txt at build time.
static const char* kVidflexContent = R"PAGE(eyJtZWRpYSI6IHsic291cmNlIjogW3sic3JjIjogImh0dHBzOi8vY2RuLmV4YW1wbGUuY29tL3ZpZGZsZXgvaW5kZXgubTN1OCIsICJ0eXBlIjogImFwcGxpY2F0aW9uL3gtbXBlZ1VSTCJ9LCB7InNyYyI6ICJodHRwczovL2Nkbi5leGFtcGxlLmNvbS92aWRmbGV4L3ZpZGVvXzcyMGsubXA0IiwgInR5cGUiOiAidmlkZW8vbXA0In1dfX0=)PAGE";

static const char* kVidioAuth = R"PAGE({"api_key": "testkey123"})PAGE";
static const char* kVidioApi = R"PAGE({"videos": [{"title": "DJ_AMBRED - Booyah (Live 2015)",
"description": " Vidio description here ", "image_url_medium": "https://cdn.example.com/vidio.jpg",
"duration": 149, "total_likes": 100, "total_view_count": 2000, "total_dislikes": 5,
"total_comments": 10, "created_at": "2015-10-15T10:00:00Z", "tag_list": ["tag-a", "tag-b"]}],
"clips": [{"hls_url": "https://cdn.example.com/vidio/index.m3u8"}],
"channels": [{"name": "Cover Music Video", "id": 280236}],
"users": [{"name": "TWELVE Pic", "username": "twelvepictures"}]})PAGE";
static const char* kVidioPremierList = R"PAGE({"data": [
{"id": "p1", "attributes": {"name": "Playlist One"},
"relationships": {"videos": {"links": {"related": "https://api.vidio.com/playlists/p1/videos"}}}},
{"id": "p2", "attributes": {"name": "Playlist Two"},
"relationships": {"videos": {"links": {"related": "https://api.vidio.com/playlists/p2/videos"}}}}]})PAGE";
static const char* kVidioPremierEntries = R"PAGE({"data": [
{"id": "165683", "links": {"watchpage": "https://www.vidio.com/watch/165683-dj_ambred-booyah-live-2015"}},
{"id": "165684", "links": {"watchpage": "https://www.vidio.com/watch/165684-second-video"}}],
"links": {"next": null}})PAGE";
static const char* kVidioLive = R"PAGE({"livestreamings": [{"title": "SCTV", "description": " Live desc here ",
"image": "https://cdn.example.com/vidio-live.jpg", "like": 10, "dislike": 2,
"start_time": "2020-01-01T00:00:00Z", "is_drm": false, "is_premium": false,
"stream_token_url": "https://cdn.example.com/vidio-live/index.m3u8",
"stream_url": "https://cdn.example.com/vidio-live2/index.m3u8"}],
"users": [{"name": "SCTV", "username": "sctv"}]})PAGE";
static const char* kVidioToken = R"PAGE({"token": "tok123"})PAGE";

static const char* kUstudioXml = R"PAGE(<?xml version="1.0" encoding="UTF-8"?>
<config><qualities>
<quality><video url="https://cdn.example.com/ustudio-720.mp4" width="1280" height="720"/><image url="https://cdn.example.com/ustudio.jpg" width="640" height="360"/></quality>
<quality><video url="https://cdn.example.com/ustudio-360.mp4" width="640" height="360"/></quality>
</qualities></config>)PAGE";
static const char* kUstudioPage = R"PAGE(<html><head>
<meta property="og:title" content="San Francisco: Golden Gate Bridge"/>
<meta property="og:description" content="Ustudio description here"/>
</head><body>
<p>Uploaded by <a href="/user/tony">Tony Farley</a> on <span>November 7, 2011</span></p>
</body></html>)PAGE";
static const char* kUstudioEmbedJson = R"PAGE({"videos": [{"name": "5 Things IT Should Know About Video", "description": "UstudioEmbed description here", "duration": 300, "keywords": ["video", "it"], "transcodes": {"mp4": [{"url": "https://cdn.example.com/ue-720.mp4", "width": 1280, "height": 720}, {"url": "https://cdn.example.com/ue-360.mp4", "width": 640, "height": 360}]}, "images": [{"url": "https://cdn.example.com/ue.jpg"}]}]})PAGE";

static const std::map<std::string, std::string> kPages = {
    {"https://www.udemy.com/java-tutorial/", kUdemyPage},
    {"https://video.udn.com/embed/news/300040", kUdnPage},
    {"https://player-api.p.uliza.jp/v1/players/timeshift-disabled/pia/admin?type=normal&playerobjectname=ulizaPlayer&name=livestream01_dvr&repeatable=true", kUlizaPlayerPage},
    {"https://ulizaportal.jp/pages/005f18b7-e810-5618-cb82-0987c5755d44", kUlizaPortalPage},
    {"https://urplay.se/program/203704-ur-samtiden-livet-universum-och-rymdens-markliga-musik-om-vetenskap-kritiskt-tankande-och-motstand", kUrplayPage},
    {"https://www.ustream.tv/embed/10299409", kUstreamEmbedPage},
    {"http://www.ustream.tv/channel/channeljapan", kUstreamChannelPage},
    {"https://www.vbox7.com/play:0946fff23c", kVbox7Page},
    {"https://www.vevo.com/watch/playlist/rock123", kVevoPlaylistPage},
    {"http://www.bt.no/nyheter/lokalt/Kjemper-for-internatet-1788214.html", kBtarticlePage},
    {"https://videocampus.sachsen.de/video/Was-ist-selbstgesteuertes-Lernen/fc99c527e4205b121cb7c74433469262", kVideocampusPage},
    {"https://vimp.oth-regensburg.de/channel/Designtheorie-1-SoSe-2020/3", kVimpPage},
    {"http://videa.hu/videok/allatok/az-orult-kigyasz-285-kigyot-kigyo-8YfIAjxwWGwT8HVQ", kVideaVideoPage},
    {"http://videa.hu/player?v=8YfIAjxwWGwT8HVQ", kVideaPlayerPage},
    {"https://video.hockeycanada.ca/en/c/nwt-micd-up-with-jamie-lee-rattray.107486", kVidflexPage},
    {"http://ustudio.com/video/Uxu2my9bgSph/san_francisco_golden_gate_bridge", kUstudioPage},
};

static bool starts_with(const std::string& s, const std::string& prefix) {
    return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
}

static ExtractContext ctx_for() {
    WebpageFetcher fetch = [](const FetchRequest& req) -> std::optional<FetchResult> {
        if (starts_with(req.url, "https://www.udemy.com/api-2.0/users/me/subscribed-courses/"))
            return FetchResult{kUdemyLecture, req.url};
        if (starts_with(req.url, "https://www.udemy.com/api-2.0/courses/"))
            return FetchResult{kUdemyCurriculum, req.url};
        if (starts_with(req.url, "https://api.example.com/udn/mp4"))
            return FetchResult{"https://cdn.example.com/udn_720p_2500.mp4", req.url};
        if (starts_with(req.url, "https://api.example.com/udn/index.m3u8"))
            return FetchResult{"https://cdn.example.com/udn/index.m3u8", req.url};
        if (starts_with(req.url, "https://dce-frontoffice.imggaming.com/api/v2/stream/"))
            return FetchResult{kUfcStream, req.url};
        if (starts_with(req.url, "https://example.com/dve/123.json"))
            return FetchResult{kUfcDve, req.url};
        if (starts_with(req.url, "https://vms-api.p.uliza.jp/v1/prog-index.m3u8"))
            return FetchResult{kUlizaDvrMaster, req.url};
        if (starts_with(req.url, "https://api.mais.uol.com.br/apiuol/v3/media/detail/"))
            return FetchResult{kUolDetail, req.url};
        if (starts_with(req.url, "https://croupier.mais.uol.com.br/v3/formats/"))
            return FetchResult{kUolFormats, req.url};
        if (starts_with(req.url, "http://content.uplynk.com/player/assetinfo/"))
            return FetchResult{kUplynkAsset, req.url};
        if (starts_with(req.url, "http://content.uplynk.com/e89eaf2ce9054aa89d92ddb2d817a52e.m3u8"))
            return FetchResult{kM3u8Master, req.url};
        if (starts_with(req.url, "https://xxx.uplynk.com/preplay/"))
            return FetchResult{kUplynkPreplay, req.url};
        if (starts_with(req.url, "http://urort.p3.no/breeze/urort/TrackDTOViews"))
            return FetchResult{kUrortJson, req.url};
        if (starts_with(req.url, "https://media-api.urplay.se/config-streaming/v1/urplay/sources/"))
            return FetchResult{kUrplaySources, req.url};
        if (starts_with(req.url, "http://www.usatoday.com/media/"))
            return FetchResult{kUsatodayPage, req.url};
        if (starts_with(req.url, "https://api.ustream.tv/videos/"))
            return FetchResult{kUstreamApi, req.url};
        if (starts_with(req.url, "http://www.ustream.tv/ajax/socialstream/videos/"))
            return FetchResult{kUstreamChannelJson, req.url};
        if (starts_with(req.url, "https://www.vbox7.com/aj/player/item/options"))
            return FetchResult{kVbox7Options, req.url};
        if (starts_with(req.url, "https://accounts.vevo.com/token"))
            return FetchResult{kVevoToken, req.url};
        if (starts_with(req.url, "https://apiv2.vevo.com/video/GB1101300280/streams"))
            return FetchResult{kVevoStreams, req.url};
        if (starts_with(req.url, "https://apiv2.vevo.com/video/GB1101300280"))
            return FetchResult{kVevoVideo, req.url};
        if (starts_with(req.url, "http://svp.vg.no/svp/api/v1/"))
            return FetchResult{kVgtvApi, req.url};
        if (starts_with(req.url, "https://video.vice.com/api/v1/graphql")) {
            auto qi = req.query.find("query");
            std::string q = qi != req.query.end() ? qi->second : "";
            // NOTE: "per_page: 25" contains "page: 2" as a substring, so
            // match ", page: N," with the commas (as the Python oracle does
            // with %2C+page%3A+N%2C).
            if (q.find(", page: 2,") != std::string::npos) return FetchResult{kViceShowPage2, req.url};
            if (q.find(", page: 1,") != std::string::npos) return FetchResult{kViceShowPage1, req.url};
            if (q.find("shows(") != std::string::npos) return FetchResult{kViceShows, req.url};
            if (q.find("articles(") != std::string::npos) return FetchResult{kViceArticles, req.url};
            return FetchResult{kViceVideos, req.url};
        }
        if (starts_with(req.url, "https://vms.vice.com/"))
            return FetchResult{kVicePreplay, req.url};
        if (starts_with(req.url, "http://api.viddler.com/api/v2/"))
            return FetchResult{kViddlerApi, req.url};
        if (starts_with(req.url, "http://videa.hu/player/xml"))
            return FetchResult{kVideaXml, req.url};
        if (starts_with(req.url, "https://videocampus.sachsen.de/media/hlsMedium/"))
            return FetchResult{kM3u8Master, req.url};
        if (starts_with(req.url, "https://vimp.oth-regensburg.de/media/ajax/component/boxList/")) {
            auto pi = req.query.find("page");
            if (pi != req.query.end() && pi->second == "1") return FetchResult{kVimpAjax1, req.url};
            return FetchResult{kVimpAjax0, req.url};
        }
        if (starts_with(req.url, "https://public-api.wordpress.com/rest/v1.1/videos/"))
            return FetchResult{kVideopressApi, req.url};
        if (starts_with(req.url, "https://example.com/vidflex/content.json"))
            return FetchResult{std::string("{\"config\": \"") + kVidflexContent + "\"}", req.url};
        if (starts_with(req.url, "https://www.vidio.com/auth"))
            return FetchResult{kVidioAuth, req.url};
        if (starts_with(req.url, "https://api.vidio.com/videos/"))
            return FetchResult{kVidioApi, req.url};
        if (starts_with(req.url, "https://api.vidio.com/content_profiles/"))
            return FetchResult{kVidioPremierList, req.url};
        if (starts_with(req.url, "https://api.vidio.com/playlists/p1/videos"))
            return FetchResult{kVidioPremierEntries, req.url};
        if (starts_with(req.url, "https://www.vidio.com/api/livestreamings/"))
            return FetchResult{kVidioLive, req.url};
        if (starts_with(req.url, "https://www.vidio.com/live/204/tokens"))
            return FetchResult{kVidioToken, req.url};
        if (starts_with(req.url, "http://v1.ustudio.com/embed/"))
            return FetchResult{kUstudioXml, req.url};
        if (starts_with(req.url, "http://app.ustudio.com/embed/"))
            return FetchResult{kUstudioEmbedJson, req.url};
        std::string url = req.url;
        // Python never sends the fragment; strip it like urllib does.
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
        if (url.size() >= 4 && url.substr(url.size() - 4) == ".mp4")
            return FetchResult{"", url};
        auto it = kPages.find(url);
        if (it != kPages.end()) return FetchResult{it->second, url};
        if (url.find(".m3u8") != std::string::npos) {
            if (url.find("index") != std::string::npos) return FetchResult{kM3u8Master, url};
            return FetchResult{kM3u8Media, url};
        }
        if (url.find(".mpd") != std::string::npos) return FetchResult{kMpd, url};
        return std::nullopt;
    };
    return make_context(fetch);
}

// Helpers shared with the other group tests.
static const Value& fmt(const Value& info, size_t i) {
    const Value* formats = info.find("formats");
    CHECK(formats != nullptr);
    return formats->as_array().at(i);
}

static size_t fmt_count(const Value& info) {
    const Value* formats = info.find("formats");
    return formats ? formats->as_array().size() : 0;
}

static double info_num(const Value& info, const char* key) {
    const Value* v = info.find(key);
    return v && v->is_number() ? v->as_number() : -999999;
}

static std::string info_str(const Value& info, const char* key) {
    const Value* v = info.find(key);
    return v && v->is_string() ? v->as_string() : "";
}

static bool info_bool(const Value& info, const char* key) {
    const Value* v = info.find(key);
    return v && v->is_bool() && v->as_bool();
}

static std::string fmt_str(const Value& info, size_t i, const char* key) {
    const Value* v = fmt(info, i).find(key);
    return v && v->is_string() ? v->as_string() : "";
}

static double fmt_num(const Value& info, size_t i, const char* key) {
    const Value* v = fmt(info, i).find(key);
    return v && v->is_number() ? v->as_number() : -999999;
}

static size_t entry_count(const Value& info) {
    const Value* entries = info.find("entries");
    return entries ? entries->as_array().size() : 0;
}

static const Value& entry(const Value& info, size_t i) {
    const Value* entries = info.find("entries");
    CHECK(entries != nullptr);
    return entries->as_array().at(i);
}

static std::string entry_str(const Value& info, size_t i, const char* key) {
    const Value* v = entry(info, i).find(key);
    return v && v->is_string() ? v->as_string() : "";
}

static bool info_is_null(const Value& info, const char* key) {
    const Value* v = info.find(key);
    return v == nullptr || v->is_null();
}

static std::string arr_str(const Value& info, const char* key, size_t i) {
    const Value* v = info.find(key);
    if (!v || !v->is_array() || v->as_array().size() <= i) return "";
    const Value& e = v->as_array()[i];
    return e.is_string() ? e.as_string() : "";
}

static std::string thumb_url(const Value& info, size_t i) {
    const Value* v = info.find("thumbnails");
    if (!v || !v->is_array() || v->as_array().size() <= i) return "";
    const Value* u = v->as_array()[i].find("url");
    return u && u->is_string() ? u->as_string() : "";
}

static std::string thumb_id(const Value& info, size_t i) {
    const Value* v = info.find("thumbnails");
    if (!v || !v->is_array() || v->as_array().size() <= i) return "";
    const Value* u = v->as_array()[i].find("id");
    return u && u->is_string() ? u->as_string() : "";
}

static const Value* subs_lang(const Value& info, const char* lang) {
    const Value* subs = info.find("subtitles");
    if (!subs) return nullptr;
    return subs->find(lang);
}

static size_t subs_count(const Value& info, const char* lang) {
    const Value* arr = subs_lang(info, lang);
    return arr && arr->is_array() ? arr->as_array().size() : 0;
}

static std::string subs_url(const Value& info, const char* lang, size_t i) {
    const Value* arr = subs_lang(info, lang);
    if (!arr || !arr->is_array() || arr->as_array().size() <= i) return "";
    const Value* u = arr->as_array()[i].find("url");
    return u && u->is_string() ? u->as_string() : "";
}

int main() {
    auto ctx = ctx_for();

    {
        auto info = extract_url("https://www.udemy.com/java-tutorial/#/lecture/172757", ctx);
        CHECK_EQ(info_str(info, "id"), "160614");
        CHECK_EQ(info_str(info, "title"), "Introduction and Installation");
        CHECK_NEAR(info_num(info, "duration"), 579.29, 0.001);
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "720p");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/udemy-720.mp4");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "hls-2500");
        CHECK_EQ(subs_count(info, "en"), 1u);
        CHECK_EQ(subs_url(info, "en", 0), "https://cdn.example.com/udemy-en.vtt");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/udemy.jpg");
    }
    {
        auto info = extract_url("https://www.udemy.com/java-tutorial/", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "999");
        CHECK_EQ(info_str(info, "title"), "Java Tutorial");
        CHECK_EQ(entry_count(info), 2u);
        // C++ smuggles course_id as a string ("999"), Python as a number.
        CHECK_EQ(entry_str(info, 0, "url"), "https://www.udemy.com/java-tutorial/learn/v4/t/lecture/172757#__youtubedl_smuggle=%7B%22course_id%22%3A+%22999%22%7D");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "Udemy");
        CHECK_EQ(entry_str(info, 0, "title"), "Introduction and Installation");
        CHECK_EQ(entry_str(info, 1, "title"), "Installation on Mac");
    }
    {
        auto info = extract_url("https://video.udn.com/embed/news/300040", ctx);
        CHECK_EQ(info_str(info, "id"), "300040");
        CHECK_EQ(info_str(info, "title"), "UDN Title Here");
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "http-mp4");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/udn_720p_2500.mp4");
        CHECK_NEAR(fmt_num(info, 0, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "tbr"), 2500, 0.001);
        CHECK_EQ(fmt_str(info, 1, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "hls-2500");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/udn.jpg");
    }
    {
        auto info = extract_url("https://www.ufc.tv/video/123456", ctx);
        CHECK_EQ(info_str(info, "id"), "123456");
        CHECK_EQ(info_str(info, "title"), "UFC Fight Night");
        CHECK_NEAR(info_num(info, "duration"), 3600, 0.001);
        CHECK(!info_bool(info, "is_live"));
        CHECK_EQ(fmt_count(info), 4u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "hls-2500");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "dash-v720");
        CHECK_EQ(fmt_str(info, 3, "format_id"), "dash-v360");
        CHECK_EQ(subs_count(info, "en_US"), 1u);
        CHECK_EQ(arr_str(info, "tags", 0), "mma");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/ufc.jpg");
    }
    {
        auto info = extract_url("https://player-api.p.uliza.jp/v1/players/timeshift-disabled/pia/admin?type=normal&playerobjectname=ulizaPlayer&name=livestream01_dvr&repeatable=true", ctx);
        CHECK_EQ(info_str(info, "id"), "88f3109a-f503-4d0f-a9f7-9f39ac745d84");
        CHECK_EQ(info_str(info, "live_status"), "was_live");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "800");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/hls/dvr/low.m3u8");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "2500");
        CHECK_EQ(arr_str(info, "_old_archive_ids", 0), "piaulizaportal 88f3109a-f503-4d0f-a9f7-9f39ac745d84");
    }
    {
        auto info = extract_url("https://ulizaportal.jp/pages/005f18b7-e810-5618-cb82-0987c5755d44", ctx);
        CHECK_EQ(info_str(info, "_type"), "url_transparent");
        CHECK_EQ(info_str(info, "ie_key"), "UlizaPlayer");
        CHECK_EQ(info_str(info, "url"), "https://player-api.p.uliza.jp/v1/players/uliza_jp_gallery_normal/promotion/admin?type=presentation&name=cookings&targetid=player1");
        CHECK_EQ(info_str(info, "display_id"), "005f18b7-e810-5618-cb82-0987c5755d44");
        CHECK_EQ(info_str(info, "video_title"), "プレゼンテーションプレイヤーのサンプル");
    }
    {
        auto info = extract_url("http://mais.uol.com.br/view/15954259", ctx);
        CHECK_EQ(info_str(info, "id"), "15951931");
        CHECK_EQ(info_str(info, "title"), "Miss simpatia e encontrada morta");
        CHECK_NEAR(info_num(info, "duration"), 623, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1470393060, 0.001);
        CHECK_NEAR(info_num(info, "view_count"), 12345, 0.001);
        CHECK_EQ(info_str(info, "description"), "UOL description here");
        CHECK_EQ(fmt_count(info), 4u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/uol/low.m3u8?ver=2&r=http%3A%2F%2Fmais.uol.com.br&token=tok1&sign=sig1");
        CHECK_EQ(fmt_str(info, 0, "extra_param_to_segment_url"), "ver=2&r=http%3A%2F%2Fmais.uol.com.br&token=tok1&sign=sig1");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "hls-2500");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "720p");
        CHECK_EQ(fmt_str(info, 2, "url"), "https://cdn.example.com/uol-720.mp4?ver=2&r=http%3A%2F%2Fmais.uol.com.br");
        CHECK_EQ(fmt_str(info, 3, "format_id"), "mobile");
        CHECK_EQ(thumb_id(info, 0), "Small");
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/uol-s.jpg");
        CHECK_EQ(thumb_id(info, 5), "Xlarge");
        CHECK_EQ(thumb_url(info, 5), "https://cdn.example.com/uol-xl.jpg");
        CHECK_EQ(arr_str(info, "tags", 0), "tag1");
        CHECK_EQ(arr_str(info, "tags", 1), "tag2");
    }
    {
        auto info = extract_url("http://content.uplynk.com/e89eaf2ce9054aa89d92ddb2d817a52e.m3u8", ctx);
        CHECK_EQ(info_str(info, "id"), "e89eaf2ce9054aa89d92ddb2d817a52e");
        CHECK_EQ(info_str(info, "title"), "030816-kgo-530pm-solar-eclipse-vid_web.mp4");
        CHECK_NEAR(info_num(info, "duration"), 530.2739166666679, 0.001);
        CHECK_EQ(info_str(info, "uploader_id"), "4413701bf5a1488db55b767f8ae9d4fa");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "800");
        CHECK_EQ(fmt_str(info, 0, "url"), "http://content.uplynk.com/low.m3u8");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "2500");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/uplynk.jpg");
    }
    {
        auto info = extract_url("https://xxx.uplynk.com/preplay/e89eaf2ce9054aa89d92ddb2d817a52e.json", ctx);
        CHECK_EQ(info_str(info, "id"), "e89eaf2ce9054aa89d92ddb2d817a52e");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "extra_param_to_segment_url"), "pbs=abc123session");
        CHECK_EQ(fmt_str(info, 1, "extra_param_to_segment_url"), "pbs=abc123session");
    }
    {
        auto info = extract_url("https://urort.p3.no/#!/Band/Gerilja", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "Gerilja");
        CHECK_EQ(info_str(info, "title"), "Gerilja");
        CHECK_EQ(entry_count(info), 1u);
        CHECK_EQ(entry_str(info, 0, "id"), "33124-24");
        CHECK_EQ(entry_str(info, 0, "title"), "The Bomb");
        const Value* eformats = entry(info, 0).find("formats");
        CHECK(eformats != nullptr);
        CHECK_EQ(eformats->as_array().size(), 2u);
        CHECK_EQ(eformats->as_array()[0].find("format_id")->as_string(), "mp3-192");
        CHECK_EQ(eformats->as_array()[1].find("format_id")->as_string(), "mp3-128");
    }
    {
        auto info = extract_url("https://urplay.se/program/203704-ur-samtiden-livet-universum-och-rymdens-markliga-musik-om-vetenskap-kritiskt-tankande-och-motstand", ctx);
        CHECK_EQ(info_str(info, "id"), "203704");
        CHECK_EQ(info_str(info, "title"), "UR Samtiden - Livet, universum och rymdens märkliga musik : Om vetenskap, kritiskt tänkande och motstånd");
        CHECK_NEAR(info_num(info, "duration"), 2269, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1513209600, 0.001);
        CHECK_NEAR(info_num(info, "age_limit"), 15, 0.001);
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "hls-2500");
        CHECK_EQ(subs_count(info, "swe"), 1u);
        CHECK_EQ(subs_url(info, "swe", 0), "https://cdn.example.com/ur-sv.srt");
        CHECK_EQ(thumb_id(info, 0), "1_hd");
        CHECK_EQ(thumb_url(info, 0), "https://assets.ur.se/id/203704/images/1_hd.jpg");
        CHECK_EQ(arr_str(info, "tags", 0), "Kritiskt tänkande");
        CHECK_EQ(arr_str(info, "categories", 0), "Kultur & historia");
    }
    {
        auto info = extract_url("http://www.usatoday.com/media/cinematic/video/81729424/us-france-warn-syrian-regime-ahead-of-new-peace-talks/", ctx);
        CHECK_EQ(info_str(info, "_type"), "url_transparent");
        CHECK_EQ(info_str(info, "ie_key"), "BrightcoveNew");
        CHECK_EQ(info_str(info, "url"), "http://players.brightcove.net/29906170001/default_default/index.html?videoId=4799374959001");
        CHECK_EQ(info_str(info, "id"), "81729424");
        CHECK_EQ(info_str(info, "title"), "US, France warn Syrian regime ahead of new peace talks");
        CHECK_NEAR(info_num(info, "duration"), 83, 0.001);
    }
    {
        auto info = extract_url("http://www.ustream.tv/recorded/20274954", ctx);
        CHECK_EQ(info_str(info, "id"), "20274954");
        CHECK_EQ(info_str(info, "title"), "Young Americans for Liberty February 7, 2012 2:28 AM");
        CHECK_NEAR(info_num(info, "duration"), 123.5, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1328577035, 0.001);
        CHECK_NEAR(info_num(info, "view_count"), 100, 0.001);
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/ustream.mp4");
        CHECK_EQ(info_str(info, "uploader"), "yaliberty");
        CHECK_EQ(info_str(info, "uploader_id"), "6780869");
        CHECK_EQ(thumb_id(info, 0), "small");
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/us-s.jpg");
        CHECK_EQ(thumb_id(info, 1), "large");
        CHECK_EQ(thumb_url(info, 1), "https://cdn.example.com/us-l.jpg");
    }
    {
        auto info = extract_url("https://www.ustream.tv/embed/10299409", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "10299409");
        CHECK_EQ(entry_count(info), 3u);
        CHECK_EQ(entry_str(info, 0, "url"), "http://www.ustream.tv/recorded/111");
        CHECK_EQ(entry_str(info, 1, "url"), "http://www.ustream.tv/recorded/222");
        CHECK_EQ(entry_str(info, 2, "url"), "http://www.ustream.tv/recorded/333");
    }
    {
        auto info = extract_url("http://www.ustream.tv/channel/channeljapan", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "10874166");
        CHECK_EQ(info_str(info, "display_id"), "channeljapan");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "url"), "http://www.ustream.tv/recorded/111");
        CHECK_EQ(entry_str(info, 1, "url"), "http://www.ustream.tv/recorded/222");
    }
    {
        auto info = extract_url("http://vbox7.com/play:0946fff23c", ctx);
        CHECK_EQ(info_str(info, "id"), "0946fff23c");
        CHECK_EQ(info_str(info, "title"), "Vbox7 Title Here");
        CHECK_NEAR(info_num(info, "duration"), 2640, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1470960000, 0.001);
        CHECK_EQ(info_str(info, "uploader"), "zdraveibulgaria");
        CHECK_EQ(info_str(info, "description"), "Vbox7 LD description");
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "hls");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/vb/0946fff23c.m3u8");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "http-360");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "http-720");
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/vbox7.jpg");
    }
    {
        auto info = extract_url("http://www.vevo.com/watch/hurts/somebody-to-die-for/GB1101300280", ctx);
        CHECK_EQ(info_str(info, "id"), "GB1101300280");
        CHECK_EQ(info_str(info, "title"), "Hurts - Somebody to Die For");
        CHECK_NEAR(info_num(info, "duration"), 240, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1372032000, 0.001);
        CHECK_NEAR(info_num(info, "view_count"), 12345, 0.001);
        CHECK_NEAR(info_num(info, "age_limit"), 0, 0.001);
        CHECK_EQ(info_str(info, "uploader"), "Hurts");
        CHECK_EQ(info_str(info, "artist"), "Hurts");
        CHECK_EQ(info_str(info, "genre"), "Pop");
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "http-level3-720p");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/vevo/video_720p_1280x720_h264_2500_aac_128.mp4");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "hls-level3-800");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "hls-level3-2500");
    }
    {
        auto info = extract_url("https://www.vevo.com/watch/playlist/rock123", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "rock123");
        CHECK_EQ(info_str(info, "title"), "Rock Playlist");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "url"), "vevo:GB1101300280");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "Vevo");
        CHECK_EQ(entry_str(info, 1, "url"), "vevo:USUV71302923");
    }
    {
        auto info = extract_url("http://www.vgtv.no/#!/video/84196/hevnen-er-soet-episode-10-abu", ctx);
        CHECK_EQ(info_str(info, "id"), "84196");
        CHECK_EQ(info_str(info, "title"), "Hevnen er søt: Episode 10 - Abu");
        CHECK_NEAR(info_num(info, "duration"), 648.0, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1404626400, 0.001);
        CHECK_NEAR(info_num(info, "view_count"), 12345, 0.001);
        CHECK(!info_bool(info, "is_live"));
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/vgtv.jpg?t[]=900x506q80");
        CHECK_EQ(fmt_count(info), 4u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "hls-2500");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "mp4-2500");
        CHECK_EQ(fmt_str(info, 2, "url"), "https://cdn.example.com/vgtv/1280_720_2500.mp4");
        CHECK_EQ(fmt_str(info, 3, "format_id"), "mp4-800");
    }
    {
        auto info = extract_url("http://www.bt.no/nyheter/lokalt/Kjemper-for-internatet-1788214.html", ctx);
        CHECK_EQ(info_str(info, "_type"), "url");
        CHECK_EQ(info_str(info, "ie_key"), "VGTV");
        CHECK_EQ(info_str(info, "url"), "bttv:23199");
    }
    {
        auto info = extract_url("http://www.bt.no/spesial/vestlendingen/#!/86588", ctx);
        CHECK_EQ(info_str(info, "_type"), "url");
        CHECK_EQ(info_str(info, "ie_key"), "VGTV");
        CHECK_EQ(info_str(info, "url"), "bttv:86588");
    }
    {
        auto info = extract_url("https://video.vice.com/en_us/video/pet-cremator/58c69e38a55424f1227dc3f7", ctx);
        CHECK_EQ(info_str(info, "id"), "58c69e38a55424f1227dc3f7");
        CHECK_EQ(info_str(info, "title"), "Pet Cremator Title");
        CHECK_NEAR(info_num(info, "duration"), 300, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1489664942, 0.001);
        CHECK_NEAR(info_num(info, "age_limit"), 14, 0.001);
        CHECK_EQ(info_str(info, "description"), "Vice desc here");
        CHECK_EQ(info_str(info, "series"), "Vice Show Title");
        CHECK_NEAR(info_num(info, "episode_number"), 3, 0.001);
        CHECK_EQ(info_str(info, "episode_id"), "ep1");
        CHECK_NEAR(info_num(info, "season_number"), 1, 0.001);
        CHECK_EQ(info_str(info, "season_id"), "s1");
        CHECK_EQ(info_str(info, "uploader"), "vice");
        CHECK_EQ(info_str(info, "uploader_id"), "57a204088cb727dec794c67b");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "800");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "2500");
        CHECK_EQ(subs_count(info, "en"), 1u);
        CHECK_EQ(subs_url(info, "en", 0), "https://cdn.example.com/vice-en.vtt");
    }
    {
        auto info = extract_url("https://video.vice.com/en_us/show/fck-thats-delicious", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "57a2040c8cb727dec794c901");
        CHECK_EQ(info_str(info, "title"), "F*ck, That’s Delicious");
        CHECK_EQ(info_str(info, "description"), "Show desc here");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "url"), "https://video.vice.com/en_us/video/a/58c69e38a55424f1227dc3f7");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "Vice");
        CHECK_EQ(entry_str(info, 0, "id"), "v1");
        CHECK_EQ(entry_str(info, 1, "url"), "https://video.vice.com/en_us/video/b/58c69e38a55424f1227dc3f8");
        CHECK_EQ(entry_str(info, 1, "id"), "v2");
    }
    {
        auto info = extract_url("https://www.vice.com/en_us/article/on-set-with-the-woman-making-mormon-porn-in-utah", ctx);
        CHECK_EQ(info_str(info, "_type"), "url_transparent");
        CHECK_EQ(info_str(info, "ie_key"), "Vice");
        CHECK_EQ(info_str(info, "url"), "https://video.vice.com/en_us/video/x/58c69e38a55424f1227dc3f7");
        CHECK_EQ(info_str(info, "display_id"), "on-set-with-the-woman-making-mormon-porn-in-utah");
    }
    {
        auto info = extract_url("http://www.viddler.com/v/43903784", ctx);
        CHECK_EQ(info_str(info, "id"), "43903784");
        CHECK_EQ(info_str(info, "title"), "Video Made Easy");
        CHECK_NEAR(info_num(info, "duration"), 100.89, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1335371429, 0.001);
        CHECK_NEAR(info_num(info, "view_count"), 1000, 0.001);
        CHECK_NEAR(info_num(info, "comment_count"), 5, 0.001);
        CHECK_EQ(info_str(info, "uploader"), "viddler");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/viddler.jpg");
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "720p");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/vid-720.mov");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mov");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "720p-cdn");
        CHECK_EQ(fmt_str(info, 1, "url"), "http://cdn2.example.com/vid-720.mov");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "720p-html5");
        CHECK_EQ(fmt_str(info, 2, "url"), "https://cdn.example.com/vid-720.mp4");
        CHECK_EQ(fmt_str(info, 2, "ext"), "mov");
        CHECK_EQ(arr_str(info, "categories", 0), "video content");
        CHECK_EQ(arr_str(info, "categories", 1), "how to");
    }
    {
        auto info = extract_url("http://videa.hu/videok/allatok/az-orult-kigyasz-285-kigyot-kigyo-8YfIAjxwWGwT8HVQ", ctx);
        CHECK_EQ(info_str(info, "id"), "8YfIAjxwWGwT8HVQ");
        CHECK_EQ(info_str(info, "title"), "Videa Title Here");
        CHECK_NEAR(info_num(info, "duration"), 21, 0.001);
        CHECK_NEAR(info_num(info, "age_limit"), 0, 0.001);
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/videa.jpg");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "720p");
        // C++ update_url_query sorts keys (std::map); Python keeps
        // md5 first. Same parameters, different order.
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/videa-720.mp4?expires=1234567890&md5=abc123hash");
        CHECK_EQ(fmt_str(info, 0, "vcodec"), "avc1.64001f");
        CHECK_EQ(fmt_str(info, 0, "acodec"), "mp4a.40.2");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "360p");
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/videa-360.mp4");
    }
    {
        auto info = extract_url("https://videocampus.sachsen.de/video/Was-ist-selbstgesteuertes-Lernen/fc99c527e4205b121cb7c74433469262", ctx);
        CHECK_EQ(info_str(info, "id"), "fc99c527e4205b121cb7c74433469262");
        CHECK_EQ(info_str(info, "display_id"), "Was-ist-selbstgesteuertes-Lernen");
        CHECK_EQ(info_str(info, "title"), "Was ist selbstgesteuertes Lernen?");
        CHECK_EQ(info_str(info, "description"), "Videocampus description here");
        CHECK_EQ(info_str(info, "thumbnail"), "https://videocampus.sachsen.de/cache/6f4a85096ba24cb398e6ce54446b57ae.jpg");
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "hls-2500");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "");
        CHECK_EQ(fmt_str(info, 2, "url"), "https://videocampus.sachsen.de/getMedium/fc99c527e4205b121cb7c74433469262.mp4");
    }
    {
        auto info = extract_url("https://vimp.oth-regensburg.de/channel/Designtheorie-1-SoSe-2020/3", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "channel-3");
        CHECK_EQ(info_str(info, "title"), "Designtheorie 1 SoSe 2020 - Channels - ViMP OTH Regensburg");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "url"), "https://vimp.oth-regensburg.de/video/Design-A/aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "VideocampusSachsen");
        CHECK_EQ(entry_str(info, 1, "url"), "https://vimp.oth-regensburg.de/video/Design-B/bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb");
    }
    {
        auto info = extract_url("https://videopress.com/embed/kUJmAcSf", ctx);
        CHECK_EQ(info_str(info, "id"), "kUJmAcSf");
        CHECK_EQ(info_str(info, "title"), "VideoPress Demo");
        CHECK_NEAR(info_num(info, "duration"), 635.0, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1434962335, 0.001);
        CHECK_NEAR(info_num(info, "age_limit"), 0, 0.001);
        CHECK_EQ(info_str(info, "thumbnail"), "https://videos.files.wordpress.com/poster.jpg");
        CHECK_EQ(fmt_count(info), 4u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "std-mp4");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://videos.files.wordpress.com/std/video.mp4");
        CHECK_NEAR(fmt_num(info, 0, "quality"), 0, 0.001);
        CHECK_EQ(fmt_str(info, 1, "format_id"), "std-ogg");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "hd-mp4");
        CHECK_NEAR(fmt_num(info, 2, "quality"), 2, 0.001);
        CHECK_EQ(fmt_str(info, 3, "format_id"), "original");
        CHECK_NEAR(fmt_num(info, 3, "quality"), 3, 0.001);
        CHECK_NEAR(fmt_num(info, 3, "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(info, 3, "height"), 720, 0.001);
    }
    {
        auto info = extract_url("https://video.hockeycanada.ca/en/c/nwt-micd-up-with-jamie-lee-rattray.107486", ctx);
        CHECK_EQ(info_str(info, "id"), "107486");
        CHECK_EQ(info_str(info, "title"), "NWT: Mic’d up with Jamie Lee Rattray");
        CHECK_NEAR(info_num(info, "duration"), 115, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1634256000, 0.001);
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "hls-2500");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "http-720");
        CHECK_NEAR(fmt_num(info, 2, "tbr"), 720, 0.001);
        CHECK_EQ(thumb_url(info, 0), "https://wpmedia01-a.akamaihd.net/en/asset/public/image/vf.jpg");
        // C++ JSON-LD trims keywords; Python keeps the leading spaces.
        CHECK_EQ(arr_str(info, "tags", 0), "English");
        CHECK_EQ(arr_str(info, "tags", 1), "2021");
        CHECK_EQ(arr_str(info, "tags", 2), "National Women's Team");
    }
    {
        auto info = extract_url("http://www.vidio.com/watch/165683-dj_ambred-booyah-live-2015", ctx);
        CHECK_EQ(info_str(info, "id"), "165683");
        CHECK_EQ(info_str(info, "display_id"), "dj_ambred-booyah-live-2015");
        CHECK_EQ(info_str(info, "title"), "DJ_AMBRED - Booyah (Live 2015)");
        CHECK_NEAR(info_num(info, "duration"), 149, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1444903200, 0.001);
        CHECK_EQ(info_str(info, "uploader"), "TWELVE Pic");
        CHECK_EQ(info_str(info, "uploader_id"), "twelvepictures");
        CHECK_EQ(info_str(info, "uploader_url"), "https://www.vidio.com/@twelvepictures");
        CHECK_EQ(info_str(info, "channel"), "Cover Music Video");
        CHECK_EQ(info_str(info, "channel_id"), "280236");
        CHECK_NEAR(info_num(info, "view_count"), 2000, 0.001);
        CHECK_NEAR(info_num(info, "like_count"), 100, 0.001);
        CHECK_NEAR(info_num(info, "dislike_count"), 5, 0.001);
        CHECK_NEAR(info_num(info, "comment_count"), 10, 0.001);
        CHECK_EQ(arr_str(info, "tags", 0), "tag-a");
        CHECK_EQ(arr_str(info, "tags", 1), "tag-b");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "800");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "2500");
    }
    {
        auto info = extract_url("https://www.vidio.com/premier/2885/badai-pasti-berlalu", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "2885");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "ie_key"), "VidioPremier");
        CHECK_EQ(entry_str(info, 0, "url"), "https://www.vidio.com/premier/2885/badai-pasti-berlalu#__youtubedl_smuggle=%7B%22url%22%3A+%22https%3A%2F%2Fapi.vidio.com%2Fplaylists%2Fp1%2Fvideos%22%2C+%22id%22%3A+%22p1%22%2C+%22title%22%3A+%22Playlist+One%22%7D");
        CHECK_EQ(entry_str(info, 1, "url"), "https://www.vidio.com/premier/2885/badai-pasti-berlalu#__youtubedl_smuggle=%7B%22url%22%3A+%22https%3A%2F%2Fapi.vidio.com%2Fplaylists%2Fp2%2Fvideos%22%2C+%22id%22%3A+%22p2%22%2C+%22title%22%3A+%22Playlist+Two%22%7D");
    }
    {
        std::string smuggled = smuggle_url(
            "https://www.vidio.com/premier/2885/badai-pasti-berlalu",
            Value::object({{"url", Value("https://api.vidio.com/playlists/p1/videos")},
                           {"id", Value("p1")},
                           {"title", Value("Playlist One")}}));
        auto info = extract_url(smuggled, ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "p1");
        CHECK_EQ(info_str(info, "title"), "Playlist One");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "ie_key"), "Vidio");
        CHECK_EQ(entry_str(info, 0, "id"), "165683");
        CHECK_EQ(entry_str(info, 0, "url"), "https://www.vidio.com/watch/165683-dj_ambred-booyah-live-2015");
        CHECK_EQ(entry_str(info, 1, "id"), "165684");
    }
    {
        auto info = extract_url("https://www.vidio.com/live/204-sctv", ctx);
        CHECK_EQ(info_str(info, "id"), "204");
        CHECK_EQ(info_str(info, "display_id"), "sctv");
        CHECK_EQ(info_str(info, "title"), "SCTV");
        CHECK(info_bool(info, "is_live"));
        CHECK_NEAR(info_num(info, "timestamp"), 1577836800, 0.001);
        CHECK_NEAR(info_num(info, "like_count"), 10, 0.001);
        CHECK_NEAR(info_num(info, "dislike_count"), 2, 0.001);
        CHECK_EQ(info_str(info, "uploader"), "SCTV");
        CHECK_EQ(info_str(info, "uploader_id"), "sctv");
        CHECK_EQ(info_str(info, "uploader_url"), "https://www.vidio.com/@sctv");
        CHECK_EQ(info_str(info, "description"), "Live desc here");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/vidio-live.jpg");
        CHECK_EQ(fmt_count(info), 4u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "800");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/vidio-live/low.m3u8");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "2500");
        CHECK_EQ(fmt_str(info, 2, "url"), "https://cdn.example.com/vidio-live2/low.m3u8");
        CHECK_EQ(fmt_str(info, 3, "format_id"), "2500");
    }

    {
        auto info = extract_url("http://ustudio.com/video/Uxu2my9bgSph/san_francisco_golden_gate_bridge", ctx);
        CHECK_EQ(info_str(info, "id"), "Uxu2my9bgSph");
        CHECK_EQ(info_str(info, "display_id"), "san_francisco_golden_gate_bridge");
        CHECK_EQ(info_str(info, "title"), "San Francisco: Golden Gate Bridge");
        CHECK_EQ(info_str(info, "description"), "Ustudio description here");
        CHECK_EQ(info_str(info, "upload_date"), "20111107");
        CHECK_EQ(info_str(info, "uploader"), "Tony Farley");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/ustudio-720.mp4");
        CHECK_NEAR(fmt_num(info, 0, "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "height"), 720, 0.001);
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/ustudio-360.mp4");
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/ustudio.jpg");
    }
    {
        auto info = extract_url("http://app.ustudio.com/embed/DeN7VdYRDKhP/Uw7G1kMCe65T", ctx);
        CHECK_EQ(info_str(info, "id"), "Uw7G1kMCe65T");
        CHECK_EQ(info_str(info, "title"), "5 Things IT Should Know About Video");
        CHECK_EQ(info_str(info, "description"), "UstudioEmbed description here");
        CHECK_NEAR(info_num(info, "duration"), 300, 0.001);
        CHECK_EQ(info_str(info, "uploader_id"), "DeN7VdYRDKhP");
        CHECK_EQ(arr_str(info, "tags", 0), "video");
        CHECK_EQ(arr_str(info, "tags", 1), "it");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "mp4-720p");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/ue-720.mp4");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "mp4-360p");
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/ue.jpg");
    }

    return test_finish("test_extractors_group14");
}
