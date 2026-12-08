// Tests for src/extractors_group20.cpp (site extractors, group 20).
// The fetcher serves canned pages, so no real site is contacted.
// Fixtures are the same canned pages/JSON as in
// cpp/scripts/oracle_group20.py; expected values are from
// cpp/scripts/oracle_group20.out (fresh run).
#include "extractor_base.hpp"
#include "extractors_group20.hpp"
#include "utils_url.hpp"

#include <functional>
#include <memory>
#include <set>
#include <string>

#include "test_common.hpp"

using namespace ytdlp;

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

static const char* kDacastInfo = R"JSON({"contentInfo": {"title": "Adnexal mass characterisation", "duration": 1234.5, "thumbnailUrl": "https://universe-files.dacast.com/thumb123"}})JSON";
static const char* kDacastAccess = R"JSON({"hls": "https://cdn.example.com/dacast/index.m3u8"})JSON";
static const char* kDacastAccessAes = R"JSON({"hls": "https://cdn.example.com/dacast/uspaes/index.m3u8"})JSON";
static const char* kDacastPlayerJs = R"JSON(var USP_SIGNING_SECRET = "testsecret123";
)JSON";
static const char* kDacastPlaylist = R"JSON({"contentInfo": {"title": "Archive Sermons", "features": {"playlist": {"contents": [{"id": "943bb1ab3c03695ba85330d92d6d226e-vod-1c6143e3-5a06-371d-8695-19b96ea49090", "title": "Sermon One"}, {"id": "943bb1ab3c03695ba85330d92d6d226e-vod-348c5c84-b6af-4859-bb9d-1d01009c795b", "title": "Sermon Two"}]}}}})JSON";

static const char* kDwNextjs = R"JSON(<html><head><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"episodeData": {"episode": {"id": "ckzsl50xnqpy30850in3v4bu7", "title": "1. Fauci", "description": "DW desc", "createdBy": {"firstName": "Caroline", "lastName": "Roberts"}, "duration": 1500.5, "isLive": false, "thumbnail": {"image": "https://daily-wire-production.imgix.net/ep.jpg"}, "show": {"id": "ckzplm0a097fn0826r2vc3j7h", "name": "China: The Enemy Within"}, "segments": [{"videoUrl": "https://cdn.example.com/dw/video.mp4"}, {"videoUrl": "https://cdn.example.com/dw/index.m3u8"}], "video": {"audio": "https://cdn.example.com/dw/audio.mp3"}}}}}}</script></head><body></body></html>)JSON";
static const char* kDwPodcastNextjs = R"JSON(<html><head><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"episode": {"id": "cl4f01d0w8pbe0a98ydd0cfn1", "title": "Get Ready for Recession | 6.15.22", "description": "Podcast desc", "duration": 900.117667, "thumbnail": "https://daily-wire-production.imgix.net/pod.jpg", "audioMuxPlaybackId": "AbCdEfGh12345678"}}}}</script></head><body></body></html>)JSON";

static const char* kDctpVersion = R"JSON({"version_name": "v1"})JSON";
static const char* kDctpSlug = R"JSON({"object_id": 12345})JSON";
static const char* kDctpMedia = R"JSON({"uuid": "95eaa4f33dad413aa17b4ee613cccc6c", "title": "Videoinstallation fuer eine Kaufhausfassade", "subtitle": "Kurzfilm subtitle", "description": "Kurzfilm", "created": "2011-04-07T10:00:00Z", "duration_in_ms": 71240, "is_wide": false, "images": [{"url": "https://cdn.example.com/dctp/thumb.jpg", "width": 640, "height": 360}]})JSON";

static const char* kDvtvJson = R"JSON({"mediaid": "dc0768de855511e49e4b0025900fea04", "title": "Vondra o Ceskem stoleti", "description": "DVTV desc", "image": "https://cdn.example.com/dvtv/thumb.jpg", "duration": 1484, "tracks": {"hls": [{"src": "https://cdn.example.com/dvtv/index.m3u8", "type": "application/vnd.apple.mpegurl"}], "http": [{"src": "https://cdn.example.com/dvtv/video.mp4", "type": "video/mp4", "label": "720p"}]}})JSON";
static const char* kDvtvPage = R"JSON(<html><head><meta property="article:published_time" content="2014-12-17T10:00:00Z"><meta property="twitter:title" content="DVTV title"></head><body><script>BBXPlayer.setup({"mediaid": "dc0768de855511e49e4b0025900fea04", "title": "Vondra o Ceskem stoleti", "description": "DVTV desc", "image": "https://cdn.example.com/dvtv/thumb.jpg", "duration": 1484, "tracks": {"hls": [{"src": "https://cdn.example.com/dvtv/index.m3u8", "type": "application/vnd.apple.mpegurl"}], "http": [{"src": "https://cdn.example.com/dvtv/video.mp4", "type": "video/mp4", "label": "720p"}]}});</script></body></html>)JSON";
static const char* kDvtvPlaylistPage = R"JSON(<html><head><meta property="article:published_time" content="2014-12-16T10:00:00Z"><meta property="twitter:title" content="DVTV playlist"></head><body><script>playlist.push({"mediaid": "dc0768de855511e49e4b0025900fea04", "title": "Vondra o Ceskem stoleti", "description": "DVTV desc", "image": "https://cdn.example.com/dvtv/thumb.jpg", "duration": 1484, "tracks": {"hls": [{"src": "https://cdn.example.com/dvtv/index.m3u8", "type": "application/vnd.apple.mpegurl"}], "http": [{"src": "https://cdn.example.com/dvtv/video.mp4", "type": "video/mp4", "label": "720p"}]}});</script><script>playlist.push({"mediaid": "b0b40906854d11e4bdad0025900fea04", "title": "Second video", "description": "DVTV desc", "image": "https://cdn.example.com/dvtv/thumb.jpg", "duration": 1484, "tracks": {"hls": [{"src": "https://cdn.example.com/dvtv/index.m3u8", "type": "application/vnd.apple.mpegurl"}], "http": [{"src": "https://cdn.example.com/dvtv/video.mp4", "type": "video/mp4", "label": "720p"}]}});</script></body></html>)JSON";

static const char* kDwPage = R"JSON(<html><head><meta property="og:description" content="DW desc"></head><body>
<form><input type="hidden" name="media_title" value="Intelligent light">
<input type="hidden" name="media_id" value="19112290">
<input type="hidden" name="file_name" value="https://cdn.example.com/dw/video.mp4">
<input type="hidden" name="preview_image" value="https://cdn.example.com/dw/thumb.jpg">
<input type="hidden" name="file_duration" value="300">
<input type="hidden" name="display_date" value="2016-06-05">
</form></body></html>)JSON";
static const char* kDwPageSmil = R"JSON(<html><head></head><body>
<form><input type="hidden" name="media_title" value="SMIL video">
<input type="hidden" name="media_id" value="19111941">
<input type="hidden" name="display_date" value="2016-03-11">
</form></body></html>)JSON";
static const char* kDwSmil = R"JSON(<?xml version="1.0" encoding="UTF-8"?>
<smil><head><meta base="http://tv-download.dw.de/dwtv_video/flv/"/></head>
<body><switch>
<video src="http://cdn.example.com/dw/video.mp4" system-bitrate="1500"/>
</switch></body></smil>)JSON";
static const char* kDwArticlePage = R"JSON(<html><body><form>
<input type="hidden" name="media_id" value="19105868">
</form>
<a href="http://www.dw.com/en/worldlink/av-19105868" class="overlayLink">watch</a>
</body></html>)JSON";

static const char* kDamtomoPage = R"JSON(<html><body>
<div id="public_comment"><p>Damtomo description here</p></div>
<a href="https://www.clubdam.com/app/damtomo/member/info/Profile.do?damtomoId=ODk5NTQwMzQ">member</a>
<p class="user_name">Ｋドロンさん</p>
<p class="song_title">Get Wild</p>
<p class="song_artist">TM NETWORK(TMN)</p>
<p class="date">2020/12/26</p>
<p class="audience">123人</p>
<p class="nice">45</p>
</body></html>)JSON";
static const char* kDamtomoXml = R"JSON(<?xml version="1.0" encoding="Shift_JIS"?>
<response xmlns:d="https://www.clubdam.com/app/damtomo/karaokeMovie/GetStreamingDkmUrlXML">
<d:streamingUrl>https://cdn.example.com/damtomo/index.m3u8</d:streamingUrl>
</response>)JSON";
static const char* kDamtomoRecordPage = R"JSON(<html><body>
<div id="public_comment"><p>Record description</p></div>
<a href="https://www.clubdam.com/app/damtomo/member/info/Profile.do?damtomoId=MzAyMDExNTY">member</a>
<p class="user_name">ＮＡＮＡさん</p>
<p class="song_title">イカSUMMER [良音]</p>
<p class="song_artist">ORANGE RANGE</p>
<p class="date">2021/07/21</p>
<p class="audience">4人</p>
<p class="nice">1</p>
</body></html>)JSON";
static const char* kDamtomoRecordXml = R"JSON(<?xml version="1.0" encoding="Shift_JIS"?>
<response xmlns:d="https://www.clubdam.com/app/damtomo/karaokePost/GetStreamingKrkUrlXML">
<d:streamingUrl>https://cdn.example.com/damtomo/index.m3u8</d:streamingUrl>
</response>)JSON";

static const char* kDigiviewJson = R"JSON({"videoId": "aqz-KE-bpKQ", "debut": 5, "fin": 10, "description": "<p>Digiview desc</p>", "titre": "Big Buck Bunny", "vignette": "https://i.ytimg.com/vi/aqz-KE-bpKQ/hqdefault.jpg", "vues": 123456})JSON";

static const char* kDaumPlaylistJson = R"JSON({"clip_list": [{"vid": "clipvid1"}, {"vid": "clipvid2"}], "playlist_bean": {"name": "Woorissica Official"}, "has_more": false})JSON";
static const char* kDaumUserJson = R"JSON({"clip_list": [{"vid": "clipvid3"}], "potInfo": {"name": "My Little Television"}, "has_more": false})JSON";

static const char* kDrtuberPage = R"JSON(<html><head><title>hot perky blonde naked golf @ DrTuber</title>
<meta name="rating" content="RTA-5042-1996-1400-1577-RTA"></head><body>
<h1 class="title">hot perky blonde naked golf</h1>
<video poster="https://cdn.example.com/drtuber/thumb.jpg"></video>
<span class="rate_likes">1,234</span><span id="rate_dislikes">56</span>
<span id="comments_count">78</span>
<div class="categories_list"><a title="Babe">Babe</a><a title="Blonde">Blonde</a></div>
</body></html>)JSON";
static const char* kDrtuberConfig = R"JSON({"files": {"hq": "https://cdn.example.com/drtuber/hq.mp4", "lq": "https://cdn.example.com/drtuber/lq.mp4"}, "duration": 600, "duration_format": "10:00"})JSON";

static const char* kDropboxPage = R"JSON(<html><body><script>registerStreamedPrefetch("AAAA", "eApRaHR0cHM6Ly9jZG4uZXhhbXBsZS5jb20vZHJvcGJveC9pbmRleC5tM3U4CmFub255bW91czoJYW5vbnltb3VzCmh0dHBzOi8vd3d3LmRyb3Bib3guY29tL3RlbXBfdGh1bWJfZnJvbV90b2tlbi9hYmMxMjM/eD0x");</script></body></html>)JSON";

static const char* kDumpertJson = R"JSON({"items": [{"title": "Ik heb nieuws voor je", "description": "Niet schrikken hoor", "media": [{"mediatype": "VIDEO", "duration": 9, "variants": [{"uri": "https://cdn.example.com/dumpert/index.m3u8", "version": "720p"}, {"uri": "https://cdn.example.com/dumpert/mobile.mp4", "version": "mobile"}]}], "stills": {"thumb": "https://cdn.example.com/dumpert/thumb.jpg", "thumb-medium": "https://cdn.example.com/dumpert/thumb-m.jpg", "still": "https://cdn.example.com/dumpert/still.jpg"}, "stats": {"kudos_total": 42, "views_total": 1000}}]})JSON";

static const char* kDrtvItem = R"JSON({"path": "/drtv/se/frank-and-kastaniegaarden_71769", "customId": "urn:dr:mu:programcard:00951930010", "title": "Frank & Kastaniegaarden", "contextualTitle": "Frank & Kastaniegaarden", "description": "DRTV desc", "images": {"wallpaper": "https://cdn.example.com/drtv/thumb.jpg"}, "customFields": {"AvailableFrom": "2019-01-03T10:00:00Z"}, "duration": 2577, "season": {"show": {"title": "Frank & Kastaniegaarden"}, "title": "Frank & Kastaniegaarden", "seasonNumber": 2019, "path": "/drtv/saeson/frank-and-kastaniegaarden_9008", "seasonId": "67125"}, "episodeName": "Frank & Kastaniegaarden", "episodeNumber": 1, "releaseYear": 2019})JSON";
static const char* kDrtvPage = R"JSON(<html><body><script>window.__data = {"cache": {"page": {"p1": {"entries": [{"item": {"path": "/drtv/se/frank-and-kastaniegaarden_71769", "customId": "urn:dr:mu:programcard:00951930010", "title": "Frank & Kastaniegaarden", "contextualTitle": "Frank & Kastaniegaarden", "description": "DRTV desc", "images": {"wallpaper": "https://cdn.example.com/drtv/thumb.jpg"}, "customFields": {"AvailableFrom": "2019-01-03T10:00:00Z"}, "duration": 2577, "season": {"show": {"title": "Frank & Kastaniegaarden"}, "title": "Frank & Kastaniegaarden", "seasonNumber": 2019, "path": "/drtv/saeson/frank-and-kastaniegaarden_9008", "seasonId": "67125"}, "episodeName": "Frank & Kastaniegaarden", "episodeNumber": 1, "releaseYear": 2019}}]}}}};</script></body></html>)JSON";
static const char* kDrtvPageNodata = R"JSON(<html><body>No data here</body></html>)JSON";
static const char* kDrtvToken = R"JSON({"some": {"type": "UserAccount", "value": "drtoken123"}})JSON";
static const char* kDrtvStreams = R"JSON({"s1": {"url": "https://cdn.example.com/drtv/index.m3u8", "format": "HLS", "accessService": "StandardVideo", "subtitles": [{"language": "DanishLanguageSubtitles", "link": "https://cdn.example.com/drtv/da.vtt", "format": "text/vtt"}]}})JSON";
static const char* kDrtvChannel = R"JSON({"Title": "DR1", "PrimaryImageUri": "https://cdn.example.com/drtv/dr1.jpg", "StreamingServers": [{"Server": "https://cdn.example.com/drtv", "LinkType": "HLS", "Qualities": [{"Streams": [{"Stream": "live/dr1.m3u8"}]}]}]})JSON";
static const char* kDrtvSeason = R"JSON({"entries": [{"item": {"title": "Frank & Kastaniegaarden", "contextualTitle": "Season 2008", "seasonNumber": 2008, "episodes": {"items": [{"path": "/se/ep1_1", "title": "Episode 1", "contextualTitle": "Ep 1", "episodeName": "Episode 1", "shortDescription": "Ep desc", "episodeNumber": 1}, {"path": "/se/ep2_2", "title": "Episode 2", "contextualTitle": "Ep 2", "episodeName": "Episode 2", "shortDescription": "Ep 2 desc", "episodeNumber": 2}]}}}]})JSON";
static const char* kDrtvSeries = R"JSON({"entries": [{"item": {"title": "Frank & Kastaniegaarden", "contextualTitle": "", "show": {"seasons": {"items": [{"path": "/saeson/frank-and-kastaniegaarden_9008", "title": "Season 2008", "contextualTitle": "Season 2008"}, {"path": "/saeson/frank-and-kastaniegaarden_8761", "title": "Season 2009", "contextualTitle": "Season 2009"}]}}}}]})JSON";

static const char* kDlfButton = R"JSON(<button alt="Anhören" data-audio-diraid="d9cc1856" data-audio-download-src="https://cdn.example.com/dlf/audio.mp3" data-audiotitle="Russische Athleten kehren zurueck" data-audioduration="291" data-audioimage="https://assets.deutschlandfunk.de/thumb.jpg" data-audio-producer="Deutschlandfunk" data-audio-series="Kommentare und Themen der Woche" data-audio-origin-site-name="deutschlandfunk" data-audio-download-tracking-path="https://www.deutschlandfunk.de/russische-athleten-100.html">play</button>)JSON";
static const char* kDlfButtonHls = R"JSON(<button alt="Anhören" data-audio-diraid="03a3eb19" data-audio-download-src="https://cdn.example.com/dlf/index.m3u8" data-audiotitle="Tanz der Saiteninstrumente" data-audioduration="3298" data-audioimage="https://assets.deutschlandfunk.de/thumb2.jpg" data-audio-producer="Deutschlandfunk" data-audio-series="On Stage" data-audio-origin-site-name="deutschlandfunk" data-audio-download-tracking-path="https://www.deutschlandfunk.de/tanz-100.html">play</button>)JSON";
static const char* kDlfPage = R"JSON(<html><body><button alt="Anhören" data-audio-diraid="d9cc1856" data-audio-download-src="https://cdn.example.com/dlf/audio.mp3" data-audiotitle="Russische Athleten kehren zurueck" data-audioduration="291" data-audioimage="https://assets.deutschlandfunk.de/thumb.jpg" data-audio-producer="Deutschlandfunk" data-audio-series="Kommentare und Themen der Woche" data-audio-origin-site-name="deutschlandfunk" data-audio-download-tracking-path="https://www.deutschlandfunk.de/russische-athleten-100.html">play</button></body></html>)JSON";
static const char* kDlfPageHls = R"JSON(<html><body><button alt="Anhören" data-audio-diraid="03a3eb19" data-audio-download-src="https://cdn.example.com/dlf/index.m3u8" data-audiotitle="Tanz der Saiteninstrumente" data-audioduration="3298" data-audioimage="https://assets.deutschlandfunk.de/thumb2.jpg" data-audio-producer="Deutschlandfunk" data-audio-series="On Stage" data-audio-origin-site-name="deutschlandfunk" data-audio-download-tracking-path="https://www.deutschlandfunk.de/tanz-100.html">play</button></body></html>)JSON";
static const char* kDlfCorpusPage = R"JSON(<html><head><meta name="description" content="Corpus desc"><meta property="og:title" content="Meinung - Kommentare und Themen der Woche"></head><body><button alt="Anhören" data-audio-diraid="1fc5d64a" data-audio-download-src="https://cdn.example.com/dlf/a1.mp3" data-audiotitle="First audio" data-audioduration="252" data-audioimage="https://cdn.example.com/dlf/t1.jpg" data-audio-producer="Deutschlandfunk" data-audio-series="Sport" data-audio-origin-site-name="deutschlandfunk" data-audio-download-tracking-path="https://example.com/a1">play</button><button alt="Anhören" data-audio-diraid="2ada145f" data-audio-download-src="https://cdn.example.com/dlf/a2.mp3" data-audiotitle="Second audio" data-audioduration="336" data-audioimage="https://cdn.example.com/dlf/t2.jpg" data-audio-producer="Deutschlandfunk" data-audio-series="Sport" data-audio-origin-site-name="deutschlandfunk-nova" data-audio-download-tracking-path="https://example.com/a2">play</button></body></html>)JSON";

static const char* kDisneyVideo = R"JSON({"id": "545ed1857afee5a0ec239977", "title": "Moana - Trailer", "description": "A fun adventure for the entire Family!", "thumb": "https://cdn.example.com/disney/thumb.jpg", "duration_sec": 120, "publish_date": "2017-01-12", "flavors": [{"format": "mp4", "url": "https://cdn.example.com/disney/video.mp4", "bitrate": 2500, "width": 1280, "height": 720}, {"format": "applehttp", "url": "https://cdn.example.com/disney/index.m3u8", "bitrate": 99999, "width": 0, "height": 0}], "captions": [{"url": "https://cdn.example.com/disney/en.vtt", "format": "webvtt", "language": "en"}]})JSON";
static const char* kDisneyEmbedPage = R"JSON(<html><body><script>Disney.EmbedVideo = {"video": {"id": "545ed1857afee5a0ec239977", "title": "Moana - Trailer", "description": "A fun adventure for the entire Family!", "thumb": "https://cdn.example.com/disney/thumb.jpg", "duration_sec": 120, "publish_date": "2017-01-12", "flavors": [{"format": "mp4", "url": "https://cdn.example.com/disney/video.mp4", "bitrate": 2500, "width": 1280, "height": 720}, {"format": "applehttp", "url": "https://cdn.example.com/disney/index.m3u8", "bitrate": 99999, "width": 0, "height": 0}], "captions": [{"url": "https://cdn.example.com/disney/en.vtt", "format": "webvtt", "language": "en"}]}};</script></body></html>)JSON";
static const char* kDisneyGrillPage = R"JSON(<html><body><script>Grill.burger = {"stack": [{"type": "video", "data": [{"id": "545ed1857afee5a0ec239977", "title": "Moana - " + " Trailer", "description": "A fun adventure for the entire Family!", "thumb": "https://cdn.example.com/disney/thumb.jpg", "duration_sec": 120, "publish_date": "2017-01-12", "flavors": [{"format": "mp4", "url": "https://cdn.example.com/disney/video.mp4", "bitrate": 2500, "width": 1280, "height": 720}, {"format": "applehttp", "url": "https://cdn.example.com/disney/index.m3u8", "bitrate": 99999, "width": 0, "height": 0}], "captions": [{"url": "https://cdn.example.com/disney/en.vtt", "format": "webvtt", "language": "en"}]}]}]} : null;</script></body></html>)JSON";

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
        if (starts_with(url, "https://playback.dacast.com/content/info")) {
            if (url.find("playlist-b632eb053cac17a9c9a02bcfc827f2d8") != std::string::npos)
                return FetchResult{kDacastPlaylist, url};
            return FetchResult{kDacastInfo, url};
        }
        if (starts_with(url, "https://playback.dacast.com/content/access")) {
            if (url.find("348c5c84") != std::string::npos)
                return FetchResult{kDacastAccessAes, url};
            return FetchResult{kDacastAccess, url};
        }
        if (starts_with(url, "https://player.dacast.com/js/player.js"))
            return FetchResult{kDacastPlayerJs, url};
        if (starts_with(url, "http://dctp-ivms2-restapi.s3.amazonaws.com/version.json"))
            return FetchResult{kDctpVersion, url};
        if (starts_with(url, "http://dctp-ivms2-restapi.s3.amazonaws.com/v1/restapi/slugs/"))
            return FetchResult{kDctpSlug, url};
        if (starts_with(url, "http://dctp-ivms2-restapi.s3.amazonaws.com/v1/restapi/media/"))
            return FetchResult{kDctpMedia, url};
        if (starts_with(url, "http://video.aktualne.cz/dvtv/vondra"))
            return FetchResult{kDvtvPage, url};
        if (starts_with(url, "http://video.aktualne.cz/dvtv/dvtv-16-12-2014"))
            return FetchResult{kDvtvPlaylistPage, url};
        if (starts_with(url, "http://www.dw.com/en/intelligent-light/av-19112290"))
            return FetchResult{kDwPage, url};
        if (starts_with(url, "http://www.dw.com/en/worldlink-my-business/av-19111941"))
            return FetchResult{kDwPageSmil, url};
        if (starts_with(url, "http://www.dw.com/smil/v-19111941"))
            return FetchResult{kDwSmil, url};
        if (starts_with(url, "http://www.dw.com/en/no-hope-limited-options-for-refugees-in-idomeni/a-19111009"))
            return FetchResult{kDwArticlePage, url};
        if (starts_with(url, "https://www.clubdam.com/app/damtomo/karaokeMovie/StreamingDkm.do"))
            return FetchResult{kDamtomoPage, url};
        if (starts_with(url, "https://www.clubdam.com/app/damtomo/karaokeMovie/GetStreamingDkmUrlXML.do"))
            return FetchResult{kDamtomoXml, url};
        if (starts_with(url, "https://www.clubdam.com/app/damtomo/karaokePost/StreamingKrk.do"))
            return FetchResult{kDamtomoRecordPage, url};
        if (starts_with(url, "https://www.clubdam.com/app/damtomo/karaokePost/GetStreamingKrkUrlXML.do"))
            return FetchResult{kDamtomoRecordXml, url};
        if (starts_with(url, "https://ladigitale.dev/digiview/inc/recuperer_video.php"))
            return FetchResult{kDigiviewJson, url};
        if (starts_with(url, "http://tvpot.daum.net/mypot/json/GetClipInfo.do")) {
            if (url.find("playlistid=6213966") != std::string::npos)
                return FetchResult{kDaumPlaylistJson, url};
            return FetchResult{kDaumUserJson, url};
        }
        if (starts_with(url, "http://www.drtuber.com/video/1740434"))
            return FetchResult{kDrtuberPage, url};
        if (starts_with(url, "http://www.drtuber.com/player_config_json/"))
            return FetchResult{kDrtuberConfig, url};
        if (starts_with(url, "https://www.dropbox.com/s/nelirfsxnmcfbfh/"))
            return FetchResult{kDropboxPage, url};
        if (starts_with(url, "http://api-live.dumpert.nl/mobile_api/json/info/6646981_951bc60f"))
            return FetchResult{kDumpertJson, url};
        if (starts_with(url, "https://www.dr.dk/drtv/se/frank-and-kastaniegaarden_71769"))
            return FetchResult{kDrtvPage, url};
        if (starts_with(url, "https://www.dr.dk/drtv/se/nodata_71769"))
            return FetchResult{kDrtvPageNodata, url};
        if (starts_with(url, "https://isl.dr-massive.com/api/authorization/anonymous-sso"))
            return FetchResult{kDrtvToken, url};
        if (starts_with(url, "https://production-cdn.dr-massive.com/api/items/71769"))
            return FetchResult{kDrtvItem, url};
        if (starts_with(url, "https://production.dr-massive.com/api/account/items/71769/videos"))
            return FetchResult{kDrtvStreams, url};
        if (starts_with(url, "https://www.dr.dk/mu-online/api/1.0/channel/dr1"))
            return FetchResult{kDrtvChannel, url};
        if (starts_with(url, "https://production-cdn.dr-massive.com/api/page")) {
            if (url.find("path=/saeson/frank-and-kastaniegaarden_9008") != std::string::npos)
                return FetchResult{kDrtvSeason, url};
            return FetchResult{kDrtvSeries, url};
        }
        if (starts_with(url, "https://www.deutschlandfunk.de/russische-athleten-kehren-zurueck"))
            return FetchResult{kDlfPage, url};
        if (starts_with(url, "https://www.deutschlandfunk.de/tanz-der-saiteninstrumente"))
            return FetchResult{kDlfPageHls, url};
        if (starts_with(url, "https://www.deutschlandfunk.de/kommentare-und-themen-der-woche-100.html"))
            return FetchResult{kDlfCorpusPage, url};
        if (starts_with(url, "http://video.disney.com/embed/545ed1857afee5a0ec239977"))
            return FetchResult{kDisneyEmbedPage, url};
        if (starts_with(url, "http://www.starwars.com/video/rogue-one-a-star-wars-story-intro-featurette"))
            return FetchResult{kDisneyGrillPage, url};
        if (starts_with(url, "https://www.dailywire.com/episode/1-fauci"))
            return FetchResult{kDwNextjs, url};
        if (starts_with(url, "https://www.dailywire.com/podcasts/morning-wire/get-ready-for-recession-6-15-22"))
            return FetchResult{kDwPodcastNextjs, url};
        if (starts_with(url, "https://cdn.example.com/drtv/live/"))
            return FetchResult{kM3u8Media, url};
        if (url.find(".m3u8") != std::string::npos) return FetchResult{kM3u8Master, url};
        if (url.find(".mp4") != std::string::npos) return FetchResult{"", url};
        return std::nullopt;
    };
    return make_context(fetch);
}

static const Value* getf(const Value& v, const char* key) { return v.find(key); }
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
static std::string fmt_url(const Value& info, size_t i) {
    const Value* f = getf(info, "formats");
    if (!f || !f->is_array() || i >= f->as_array().size()) return std::string("\x01");
    return strf(f->as_array()[i], "url");
}
static std::string fmt_str(const Value& info, size_t i, const char* key) {
    const Value* f = getf(info, "formats");
    if (!f || !f->is_array() || i >= f->as_array().size()) return std::string("\x01");
    return strf(f->as_array()[i], key);
}
static std::string entry_str(const Value& info, size_t i, const char* key) {
    const Value* e = getf(info, "entries");
    if (!e || !e->is_array() || i >= e->as_array().size()) return std::string("\x01");
    return strf(e->as_array()[i], key);
}
static bool starts_with_s(const std::string& s, const std::string& prefix) {
    return s.rfind(prefix, 0) == 0;
}

int main() {
    auto ctx = ctx_for();

    {
        auto info = extract_url("https://iframe.dacast.com/vod/f9823fc6-faba-b98f-0d00-4a7b50a58c5b/348c5c84-b6af-4859-bb9d-1d01009c795b", ctx);
        CHECK_EQ(strf(info, "id"), "348c5c84-b6af-4859-bb9d-1d01009c795b");
        CHECK_EQ(strf(info, "title"), "Adnexal mass characterisation");
        CHECK_NEAR(numf(info, "duration"), 1234.5, 0.01);
        CHECK_EQ(strf(info, "thumbnail"), "https://universe-files.dacast.com/thumb123");
        CHECK_EQ(strf(info, "uploader_id"), "f9823fc6-faba-b98f-0d00-4a7b50a58c5b");
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_id(info, 1), "hls-2500");
        CHECK_EQ(fmt_url(info, 1), "https://cdn.example.com/dacast/uspaes/high.m3u8");
        const Value* aes = getf(info, "hls_aes");
        CHECK(aes && aes->is_object());
        CHECK(starts_with_s(strf(*aes, "uri"), "https://keys.dacast.com/uspaes/348c5c84-b6af-4859-bb9d-1d01009c795b.key?s="));
        CHECK(strf(*aes, "uri").find("&ts=") != std::string::npos);
    }
    {
        auto info = extract_url("https://iframe.dacast.com/playlist/943bb1ab3c03695ba85330d92d6d226e/b632eb053cac17a9c9a02bcfc827f2d8", ctx);
        CHECK_EQ(strf(info, "id"), "b632eb053cac17a9c9a02bcfc827f2d8");
        CHECK_EQ(strf(info, "title"), "Archive Sermons");
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(arr_size(info, "entries"), 2u);
        CHECK_EQ(entry_str(info, 0, "ie_key"), "DacastVOD");
        CHECK_EQ(entry_str(info, 0, "id"), "943bb1ab3c03695ba85330d92d6d226e-vod-1c6143e3-5a06-371d-8695-19b96ea49090");
        CHECK_EQ(entry_str(info, 0, "url"), "https://iframe.dacast.com/vod/943bb1ab3c03695ba85330d92d6d226e/1c6143e3-5a06-371d-8695-19b96ea49090");
        CHECK_EQ(entry_str(info, 0, "title"), "Sermon One");
        CHECK_EQ(entry_str(info, 1, "title"), "Sermon Two");
    }
    {
        auto info = extract_url("https://www.dailywire.com/episode/1-fauci", ctx);
        CHECK_EQ(strf(info, "id"), "ckzsl50xnqpy30850in3v4bu7");
        CHECK_EQ(strf(info, "title"), "1. Fauci");
        CHECK_EQ(strf(info, "creator"), "Caroline Roberts");
        CHECK_EQ(strf(info, "series"), "China: The Enemy Within");
        CHECK_NEAR(numf(info, "duration"), 1500.5, 0.01);
        CHECK_EQ(arr_size(info, "formats"), 4u);
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/dw/video.mp4");
    }
    {
        auto info = extract_url("https://www.dailywire.com/podcasts/morning-wire/get-ready-for-recession-6-15-22", ctx);
        CHECK_EQ(strf(info, "id"), "cl4f01d0w8pbe0a98ydd0cfn1");
        CHECK_EQ(strf(info, "title"), "Get Ready for Recession | 6.15.22");
        CHECK_EQ(strf(info, "url"), "https://stream.media.dailywire.com/AbCdEfGh12345678/audio.m4a");
        CHECK_NEAR(numf(info, "duration"), 900.117667, 0.01);
    }
    {
        auto info = extract_url("https://www.dctp.tv/filme/videoinstallation-fuer-eine-kaufhausfassade/", ctx);
        CHECK_EQ(strf(info, "id"), "95eaa4f33dad413aa17b4ee613cccc6c");
        CHECK_EQ(strf(info, "display_id"), "videoinstallation-fuer-eine-kaufhausfassade");
        CHECK_EQ(strf(info, "title"), "Videoinstallation fuer eine Kaufhausfassade");
        CHECK_NEAR(numf(info, "duration"), 71.24, 0.01);
        CHECK_NEAR(numf(info, "timestamp"), 1302170400, 1);
        CHECK_EQ(arr_size(info, "formats"), 3u);
        CHECK_EQ(arr_size(info, "thumbnails"), 1u);
    }
    {
        auto info = extract_url("http://video.aktualne.cz/dvtv/vondra-o-ceskem-stoleti-pri-pohledu-na-havla-mi-bylo-trapne/r~e5efe9ca855511e4833a0025900fea04/", ctx);
        CHECK_EQ(strf(info, "id"), "dc0768de855511e49e4b0025900fea04");
        CHECK_EQ(strf(info, "title"), "Vondra o Ceskem stoleti");
        CHECK_NEAR(numf(info, "duration"), 1484, 1);
        CHECK_NEAR(numf(info, "timestamp"), 1418810400, 1);
        CHECK_EQ(arr_size(info, "formats"), 3u);
        CHECK_EQ(fmt_url(info, 2), "https://cdn.example.com/dvtv/video.mp4");
    }
    {
        auto info = extract_url("http://video.aktualne.cz/dvtv/dvtv-16-12-2014-utok-talibanu-boj-o-kliniku-uprchlici/r~973eb3bc854e11e498be002590604f2e/", ctx);
        CHECK_EQ(strf(info, "id"), "973eb3bc854e11e498be002590604f2e");
        CHECK_EQ(strf(info, "title"), "DVTV playlist");
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(arr_size(info, "entries"), 2u);
        CHECK_EQ(entry_str(info, 0, "title"), "Vondra o Ceskem stoleti");
        CHECK_EQ(entry_str(info, 1, "title"), "Second video");
    }
    {
        auto info = extract_url("http://www.dw.com/en/intelligent-light/av-19112290", ctx);
        CHECK_EQ(strf(info, "id"), "19112290");
        CHECK_EQ(strf(info, "title"), "Intelligent light");
        CHECK_EQ(strf(info, "upload_date"), "20160605");
        CHECK_NEAR(numf(info, "duration"), 300, 1);
        CHECK_EQ(arr_size(info, "formats"), 1u);
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/dw/video.mp4");
    }
    {
        auto info = extract_url("http://www.dw.com/en/worldlink-my-business/av-19111941", ctx);
        CHECK_EQ(strf(info, "id"), "19111941");
        CHECK_EQ(strf(info, "title"), "SMIL video");
        CHECK_EQ(arr_size(info, "formats"), 1u);
        CHECK_EQ(fmt_id(info, 0), "http-1");
        CHECK_EQ(fmt_url(info, 0), "http://cdn.example.com/dw/video.mp4");
        CHECK_NEAR([&]() {
            const Value* f = getf(info, "formats");
            if (!f || !f->is_array() || f->as_array().empty()) return -1.0;
            const Value* t = f->as_array()[0].find("tbr");
            return (t && t->is_number()) ? t->as_number() : -1.0;
        }(), 1.5, 0.01);
    }
    {
        auto info = extract_url("http://www.dw.com/en/no-hope-limited-options-for-refugees-in-idomeni/a-19111009", ctx);
        CHECK_EQ(strf(info, "_type"), "url");
        CHECK_EQ(strf(info, "ie_key"), "DW");
        CHECK_EQ(strf(info, "id"), "19105868");
        CHECK_EQ(strf(info, "url"), "http://www.dw.com/en/worldlink/av-19105868");
    }
    {
        auto info = extract_url("https://www.clubdam.com/app/damtomo/karaokeMovie/StreamingDkm.do?karaokeMovieId=2414316", ctx);
        CHECK_EQ(strf(info, "id"), "2414316");
        CHECK_EQ(strf(info, "title"), "Get Wild");
        CHECK_EQ(strf(info, "track"), "Get Wild");
        CHECK_EQ(strf(info, "artist"), "TM NETWORK(TMN)");
        CHECK_EQ(strf(info, "uploader"), "Ｋドロン");
        CHECK_EQ(strf(info, "upload_date"), "20201226");
        CHECK_NEAR(numf(info, "view_count"), 123, 1);
        CHECK_NEAR(numf(info, "like_count"), 45, 1);
        CHECK_EQ(strf(info, "description"), "Damtomo description here");
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "800");
        CHECK_EQ(fmt_id(info, 1), "2500");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/damtomo/low.m3u8");
        CHECK_EQ(fmt_url(info, 1), "https://cdn.example.com/damtomo/high.m3u8");
    }
    {
        auto info = extract_url("https://www.clubdam.com/app/damtomo/karaokePost/StreamingKrk.do?karaokeContributeId=27376862", ctx);
        CHECK_EQ(strf(info, "id"), "27376862");
        CHECK_EQ(strf(info, "title"), "イカSUMMER [良音]");
        CHECK_EQ(strf(info, "artist"), "ORANGE RANGE");
        CHECK_EQ(strf(info, "uploader"), "ＮＡＮＡ");
        CHECK_EQ(strf(info, "upload_date"), "20210721");
        CHECK_NEAR(numf(info, "view_count"), 4, 1);
        CHECK_NEAR(numf(info, "like_count"), 1, 1);
    }
    {
        auto info = extract_url("https://ladigitale.dev/digiview/#/v/67a8e50aee2ec", ctx);
        CHECK_EQ(strf(info, "_type"), "url_transparent");
        CHECK_EQ(strf(info, "ie_key"), "Youtube");
        CHECK_EQ(strf(info, "id"), "67a8e50aee2ec");
        CHECK_EQ(strf(info, "url"), "https://www.youtube.com/watch?v=aqz-KE-bpKQ");
        CHECK_EQ(strf(info, "title"), "Big Buck Bunny");
        CHECK_NEAR(numf(info, "section_start"), 5, 0.01);
        CHECK_NEAR(numf(info, "section_end"), 10, 0.01);
    }
    {
        auto info = extract_url("http://tvpot.daum.net/v/vab4dyeDBysyBssyukBUjBz", ctx);
        CHECK_EQ(strf(info, "_type"), "url");
        CHECK_EQ(strf(info, "ie_key"), "Kakao");
        CHECK_EQ(strf(info, "id"), "vab4dyeDBysyBssyukBUjBz@my");
    }
    {
        auto info = extract_url("http://tvpot.daum.net/clip/ClipView.do?clipid=52554690", ctx);
        CHECK_EQ(strf(info, "_type"), "url");
        CHECK_EQ(strf(info, "ie_key"), "Kakao");
        CHECK_EQ(strf(info, "id"), "52554690");
    }
    {
        auto info = extract_url("http://tvpot.daum.net/mypot/View.do?playlistid=6213966", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "6213966");
        CHECK_EQ(strf(info, "title"), "Woorissica Official");
        CHECK_EQ(arr_size(info, "entries"), 2u);
        CHECK_EQ(entry_str(info, 0, "url"), "http://tvpot.daum.net/v/clipvid1");
        CHECK_EQ(entry_str(info, 1, "url"), "http://tvpot.daum.net/v/clipvid2");
    }
    {
        auto info = extract_url("http://tvpot.daum.net/mypot/View.do?ownerid=o2scDLIVbHc0", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "o2scDLIVbHc0");
        CHECK_EQ(strf(info, "title"), "My Little Television");
        CHECK_EQ(arr_size(info, "entries"), 1u);
        CHECK_EQ(entry_str(info, 0, "url"), "http://tvpot.daum.net/v/clipvid3");
    }
    {
        auto info = extract_url("http://tvpot.daum.net/mypot/View.do?ownerid=o2scDLIVbHc0&playlistid=6196631", ctx);
        CHECK_EQ(strf(info, "_type"), "url");
        CHECK_EQ(strf(info, "ie_key"), "DaumPlaylist");
        CHECK_EQ(strf(info, "url"), "http://tvpot.daum.net/mypot/View.do?playlistid=6196631");
    }
    {
        auto info = extract_url("http://www.drtuber.com/video/1740434/hot-perky-blonde-naked-golf", ctx);
        CHECK_EQ(strf(info, "id"), "1740434");
        CHECK_EQ(strf(info, "display_id"), "hot-perky-blonde-naked-golf");
        CHECK_EQ(strf(info, "title"), "hot perky blonde naked golf");
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/drtuber/thumb.jpg");
        CHECK_NEAR(numf(info, "duration"), 600, 1);
        CHECK_NEAR(numf(info, "age_limit"), 18, 1);
        CHECK_NEAR(numf(info, "like_count"), 1234, 1);
        CHECK_NEAR(numf(info, "dislike_count"), 56, 1);
        CHECK_NEAR(numf(info, "comment_count"), 78, 1);
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/drtuber/hq.mp4");
        CHECK_EQ(arr_size(info, "categories"), 2u);
    }
    {
        auto info = extract_url("https://www.dropbox.com/s/nelirfsxnmcfbfh/youtube-dl%20test%20video%20%27%C3%A4%22BaW_jenozKc.mp4", ctx);
        CHECK_EQ(strf(info, "id"), "nelirfsxnmcfbfh");
        CHECK_EQ(strf(info, "title"), "youtube-dl test video 'ä\"BaW_jenozKc");
        CHECK_EQ(strf(info, "thumbnail"), "https://www.dropbox.com/temp_thumb_from_token/abc123?x=1");
        CHECK_EQ(arr_size(info, "formats"), 3u);
        CHECK_EQ(fmt_id(info, 2), "original");
        CHECK_EQ(fmt_url(info, 2), "https://www.dropbox.com/s/nelirfsxnmcfbfh/youtube-dl%20test%20video%20%27%C3%A4%22BaW_jenozKc.mp4?dl=1");
    }
    {
        auto info = extract_url("https://www.dumpert.nl/mediabase/6646981/951bc60f/ik_heb_nieuws_voor_je.html", ctx);
        CHECK_EQ(strf(info, "id"), "6646981/951bc60f");
        CHECK_EQ(strf(info, "title"), "Ik heb nieuws voor je");
        CHECK_EQ(strf(info, "description"), "Niet schrikken hoor");
        CHECK_NEAR(numf(info, "duration"), 9, 1);
        CHECK_NEAR(numf(info, "like_count"), 42, 1);
        CHECK_NEAR(numf(info, "view_count"), 1000, 1);
        CHECK_EQ(arr_size(info, "thumbnails"), 3u);
        CHECK_EQ(arr_size(info, "formats"), 3u);
        CHECK_EQ(fmt_url(info, 2), "https://cdn.example.com/dumpert/mobile.mp4");
    }
    {
        auto info = extract_url("https://www.dr.dk/drtv/se/frank-and-kastaniegaarden_71769", ctx);
        CHECK_EQ(strf(info, "id"), "00951930010");
        CHECK_EQ(strf(info, "title"), "Frank & Kastaniegaarden");
        CHECK_EQ(strf(info, "season"), "Frank & Kastaniegaarden");
        CHECK_EQ(strf(info, "episode"), "Frank & Kastaniegaarden");
        CHECK_EQ(strf(info, "series"), "Frank & Kastaniegaarden");
        CHECK_NEAR(numf(info, "timestamp"), 1546509600, 1);
        CHECK_NEAR(numf(info, "duration"), 2577, 1);
        CHECK_NEAR(numf(info, "release_year"), 2019, 1);
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/drtv/thumb.jpg");
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "HLS-800");
        CHECK_EQ(fmt_id(info, 1), "HLS-2500");
        const Value* subs = getf(info, "subtitles");
        CHECK(subs && subs->is_object());
        const Value* da = subs ? subs->find("da") : nullptr;
        CHECK(da && da->is_array() && da->as_array().size() == 1);
        CHECK(da && strf(da->as_array()[0], "url") == "https://cdn.example.com/drtv/da.vtt");
    }
    {
        auto info = extract_url("https://www.dr.dk/drtv/se/nodata_71769", ctx);
        CHECK_EQ(strf(info, "id"), "00951930010");
        CHECK_EQ(strf(info, "title"), "Frank & Kastaniegaarden");
        CHECK_EQ(arr_size(info, "formats"), 2u);
    }
    {
        auto info = extract_url("https://www.dr.dk/tv/live/dr1", ctx);
        CHECK_EQ(strf(info, "id"), "dr1");
        CHECK_EQ(strf(info, "title"), "DR1");
        CHECK([&]() {
            const Value* v = getf(info, "is_live");
            return v && v->is_bool() && v->as_bool();
        }());
        CHECK_EQ(arr_size(info, "formats"), 1u);
        CHECK_EQ(fmt_id(info, 0), "HLS");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/drtv/live/dr1.m3u8?b=");
    }
    {
        auto info = extract_url("https://www.dr.dk/drtv/saeson/frank-and-kastaniegaarden_9008", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "9008");
        CHECK_EQ(arr_size(info, "entries"), 2u);
        CHECK_EQ(entry_str(info, 0, "ie_key"), "DRTV");
        CHECK_EQ(entry_str(info, 0, "title"), "Episode 1");
        CHECK_EQ(entry_str(info, 1, "title"), "Episode 2");
    }
    {
        auto info = extract_url("https://www.dr.dk/drtv/serie/frank-and-kastaniegaarden_6954", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "6954");
        CHECK_EQ(strf(info, "title"), "Frank & Kastaniegaarden");
        CHECK_EQ(arr_size(info, "entries"), 2u);
        CHECK_EQ(entry_str(info, 0, "ie_key"), "DRTVSeason");
        CHECK_EQ(entry_str(info, 0, "title"), "Season 2008");
        CHECK_EQ(entry_str(info, 0, "url"), "https://www.dr.dk/drtv/saeson/frank-and-kastaniegaarden_9008");
        CHECK_EQ(entry_str(info, 1, "title"), "Season 2009");
        CHECK_EQ(entry_str(info, 1, "url"), "https://www.dr.dk/drtv/saeson/frank-and-kastaniegaarden_8761");
    }
    {
        auto info = extract_url("https://www.deutschlandfunk.de/russische-athleten-kehren-zurueck-auf-die-sportbuehne-ein-gefaehrlicher-tueroeffner-dlf-d9cc1856-100.html", ctx);
        CHECK_EQ(strf(info, "id"), "d9cc1856");
        CHECK_EQ(strf(info, "title"), "Russische Athleten kehren zurueck");
        CHECK_EQ(strf(info, "series"), "Kommentare und Themen der Woche");
        CHECK_EQ(strf(info, "uploader"), "Deutschlandfunk");
        CHECK_NEAR(numf(info, "duration"), 291, 1);
        CHECK_EQ(arr_size(info, "formats"), 1u);
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp3");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/dlf/audio.mp3");
        CHECK_EQ(strf(info, "thumbnail"), "https://assets.deutschlandfunk.de/thumb.jpg");
    }
    {
        auto info = extract_url("https://www.deutschlandfunk.de/tanz-der-saiteninstrumente-das-wild-strings-trio-aus-slowenien-dlf-03a3eb19-100.html", ctx);
        CHECK_EQ(strf(info, "id"), "03a3eb19");
        CHECK_EQ(strf(info, "title"), "Tanz der Saiteninstrumente");
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "800");
        CHECK_EQ(fmt_id(info, 1), "2500");
    }
    {
        auto info = extract_url("https://www.deutschlandfunk.de/kommentare-und-themen-der-woche-100.html", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "kommentare-und-themen-der-woche-100");
        CHECK_EQ(strf(info, "title"), "Meinung - Kommentare und Themen der Woche");
        CHECK_EQ(strf(info, "description"), "Corpus desc");
        CHECK_EQ(arr_size(info, "entries"), 2u);
        CHECK_EQ(entry_str(info, 0, "title"), "First audio");
        CHECK_EQ(entry_str(info, 1, "title"), "Second audio");
    }
    {
        auto info = extract_url("http://video.disney.com/embed/545ed1857afee5a0ec239977", ctx);
        CHECK_EQ(strf(info, "id"), "545ed1857afee5a0ec239977");
        CHECK_EQ(strf(info, "title"), "Moana - Trailer");
        CHECK_EQ(strf(info, "description"), "A fun adventure for the entire Family!");
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/disney/thumb.jpg");
        CHECK_NEAR(numf(info, "duration"), 120, 1);
        CHECK_EQ(strf(info, "upload_date"), "20170112");
        CHECK_EQ(arr_size(info, "formats"), 3u);
        CHECK_EQ(fmt_id(info, 0), "mp4-2500");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/disney/video.mp4");
        CHECK_EQ(fmt_id(info, 1), "applehttp-800");
        CHECK_EQ(fmt_id(info, 2), "applehttp-2500");
        const Value* subs = getf(info, "subtitles");
        CHECK(subs && subs->is_object());
        const Value* en = subs ? subs->find("en") : nullptr;
        CHECK(en && en->is_array() && en->as_array().size() == 1);
        CHECK(en && strf(en->as_array()[0], "url") == "https://cdn.example.com/disney/en.vtt");
    }
    {
        auto info = extract_url("http://www.starwars.com/video/rogue-one-a-star-wars-story-intro-featurette", ctx);
        CHECK_EQ(strf(info, "id"), "545ed1857afee5a0ec239977");
        CHECK_EQ(strf(info, "title"), "Moana -  Trailer");
        CHECK_EQ(arr_size(info, "formats"), 3u);
    }

    CHECK(find_extractor("https://iframe.dacast.com/vod/abc/123") != nullptr);
    CHECK(find_extractor("https://iframe.dacast.com/playlist/abc/123") != nullptr);
    CHECK(find_extractor("https://www.dailywire.com/episode/1-fauci") != nullptr);
    CHECK(find_extractor("https://www.dailywire.com/podcasts/morning-wire/get-ready-for-recession-6-15-22") != nullptr);
    CHECK(find_extractor("https://www.dctp.tv/filme/test/") != nullptr);
    CHECK(find_extractor("http://video.aktualne.cz/dvtv/test/r~e5efe9ca855511e4833a0025900fea04/") != nullptr);
    CHECK(find_extractor("https://www.dw.com/en/test/av-19112290") != nullptr);
    CHECK(find_extractor("https://www.dw.com/en/test/a-19111009") != nullptr);
    CHECK(find_extractor("https://www.clubdam.com/app/damtomo/karaokeMovie/StreamingDkm.do?karaokeMovieId=1") != nullptr);
    CHECK(find_extractor("https://www.clubdam.com/app/damtomo/karaokePost/StreamingKrk.do?karaokeContributeId=1") != nullptr);
    CHECK(find_extractor("https://ladigitale.dev/digiview/#/v/abc123") != nullptr);
    CHECK(find_extractor("http://tvpot.daum.net/v/123") != nullptr);
    CHECK(find_extractor("http://tvpot.daum.net/clip/ClipView.do?clipid=123") != nullptr);
    CHECK(find_extractor("http://tvpot.daum.net/mypot/View.do?playlistid=123") != nullptr);
    CHECK(find_extractor("http://tvpot.daum.net/mypot/View.do?ownerid=abc") != nullptr);
    CHECK(find_extractor("http://tvpot.daum.net/mypot/View.do?ownerid=abc&playlistid=123") != nullptr);
    CHECK(find_extractor("http://www.drtuber.com/video/123/slug") != nullptr);
    CHECK(find_extractor("https://www.dropbox.com/s/abc/file.mp4") != nullptr);
    CHECK(find_extractor("https://www.dumpert.nl/mediabase/123/abc/title.html") != nullptr);
    CHECK(find_extractor("https://www.dr.dk/drtv/se/test_123") != nullptr);
    CHECK(find_extractor("https://www.dr.dk/tv/live/dr1") != nullptr);
    CHECK(find_extractor("https://www.dr.dk/drtv/saeson/test_123") != nullptr);
    CHECK(find_extractor("https://www.dr.dk/drtv/serie/test_123") != nullptr);
    CHECK(find_extractor("https://www.deutschlandfunk.de/test-100.html") != nullptr);
    CHECK(find_extractor("http://video.disney.com/embed/abc") != nullptr);
    CHECK(find_extractor("http://www.starwars.com/video/test") != nullptr);

    return test_finish("extractors_group20");
}
