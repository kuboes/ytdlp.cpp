// Tests for src/extractors_group15.cpp (site extractors, group 15).
// The fetcher serves canned pages, so no real site is contacted.
// Fixtures are minimal pages containing exactly what each Python
// _real_extract reads (see yt-dlp-src/yt_dlp/extractor/*.py); expected
// values are from cpp/scripts/oracle_group15.py (fresh run).
#include "extractor_base.hpp"
#include "extractors_group15.hpp"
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

static const char* kVidliiPage = R"PAGE(<html><head><title>Vidlii is against me - VidLii</title>
<meta name="description" content="Vidlii description here">
<meta name="twitter:image" content="https://www.vidlii.com/usfi/thmp/tJluaH4BJ3v.jpg">
<meta itemprop="datePublished" content="2017-11-07">
<meta property="video:duration" content="212">
</head><body>
<h1>Vidlii is against me</h1>
<script>var player = {src: 'https://cdn.example.com/vidlii-720.mp4', img: 'https://cdn.example.com/vidlii-thumb.jpg', src: 'https://cdn.example.com/vidlii-360.mp4', duration: 212, rating: 4.5};</script>
<div class="wt_person"><a href="/user/APPle5auc31995">APPle5auc31995</a></div>
<div id="des_text">Vidlii description here</div>
<strong>1,234</strong> views
<span id="cmt_num">56</span>
<div>Category :</div><div><a href="/results?q=news">News &amp; Politics</a></div>
<a href="/results?q=Vidlii">Vidlii</a>
<a href="/results?q=Jan">Jan</a>
</body></html>)PAGE";


static const char* kViqeoPage = R"PAGE(<html><body><script>
SLOT_DATA = {"mediaFiles": [{"url": "https://cdn.example.com/viqeo-720.mp4", "type": "video/mp4", "quality": "720p", "width": 1280, "height": 720, "fps": 30}, {"url": "https://cdn.example.com/viqeo-thumb.jpg", "type": "image/jpeg", "quality": "thumb"}], "duration": 76};
</script></body></html>)PAGE";

static const char* kVisirPage = R"PAGE(<html><head><title>Visir video</title></head><body>
<div class="article-item__date">21. jan&uacute;ar 2026</div>
<div class="article-item press-ads"><div class="-large">Visir description here</div><span class="article-item__viewcount">1234</span></div>
<script>App.Player.Init({"File": "abc123/index.m3u8", "Title": "Sveppi og Siggi", "Categoryname": "island-i-dag", "MediaDuration": 792, "Image": "https://www.visir.is/thumb.jpg"});</script>
</body></html>)PAGE";


static const char* kVidyardPlayer = R"PAGE({"payload": {"playerUuid": "player-uuid-1", "name": "Homepage Video", "chapters": [{"facadeUuid": "oTDMPlUv--51Th455G5u7Q", "videoId": 50347, "name": "Homepage Video", "description": "Look I changed the description.", "milliseconds": 99000, "sources": {"hls": [{"profile": "auto", "url": "https://cdn.example.com/vidyard/index.m3u8"}], "mp4": [{"url": "https://cdn.example.com/vidyard-720.mp4", "mimeType": "video/mp4", "profile": "720p"}]}, "captions": [{"vttUrl": "https://cdn.example.com/vidyard-en.vtt", "language": "en", "name": "English"}], "thumbnailUrls": {"small": {"url": "https://cdn.vidyard.com/thumbnails/50347/small.jpg"}, "normal": {"url": "https://cdn.vidyard.com/thumbnails/50347/normal.jpg"}}, "tags": [{"name": "these"}, {"name": "are"}, {"name": "all"}, {"name": "tags"}]}]}})PAGE";
static const char* kVidyardMeta = R"PAGE({"name": "Homepage Video", "seconds": 99, "thumbnailUrl": "https://cdn.vidyard.com/thumbnails/50347/meta.jpg", "videoSections": [{"title": "Adding new chapters", "milliseconds": 0}, {"title": "Previewing", "milliseconds": 74000}]})PAGE";
static const char* kVidyardPlaylistPlayer = R"PAGE({"payload": {"playerUuid": "playlist-uuid-1", "name": "PLAYLIST - Palm Beach", "chapters": [{"facadeUuid": "chap1id12345678901234", "videoId": 41974005, "name": "Install Palm Beach (Video 1 of 6)", "milliseconds": 258666, "sources": {"mp4": [{"url": "https://cdn.example.com/vidyard-chap1.mp4", "mimeType": "video/mp4", "profile": "720p"}]}, "thumbnailUrls": {"small": {"url": "https://cdn.vidyard.com/thumbnails/41974005/small.jpg"}}}, {"facadeUuid": "chap2id12345678901234", "videoId": 5861113, "name": "Install Palm Beach (Video 2 of 6)", "milliseconds": 167858, "sources": {"mp4": [{"url": "https://cdn.example.com/vidyard-chap2.mp4", "mimeType": "video/mp4", "profile": "360p"}]}, "thumbnailUrls": {"small": {"url": "https://cdn.vidyard.com/thumbnails/5861113/small.jpg"}}} ]}})PAGE";

static const char* kViewliftStatus = R"PAGE({"video": {"gist": {"title": "#whilewewatch", "description": "While we watch desc", "videoImageUrl": "https://cdn.example.com/viewlift.jpg", "runtime": 3600, "publishDate": 1334350096000}, "streamingInfo": {"videoAssets": {"hls": "https://cdn.example.com/viewlift/index.m3u8", "mpeg": [{"url": "https://cdn.example.com/viewlift-480.mp4", "bitrate": 800, "renditionValue": "480p", "codec": "avc1"}]}}, "parentalRating": "TV-14", "contentDetails": {"closedCaptions": [{"url": "https://cdn.example.com/viewlift-en.vtt", "language": "en"}]}, "categories": [{"title": "Documentary"}], "tags": [{"title": "tag1"}]}})PAGE";
static const char* kViewliftModules = R"PAGE({"modules": [{"moduleType": "VideoDetailModule", "contentData": [{"gist": {"id": "74849a00-85a9-11e1-9660-123139220831"}}]}]})PAGE";

static const char* kViideaPage = R"PAGE(<html><body><script>
var x = {cfg: {"obj_id": 20171, "livepipe": "//videolectures.net", "videos": [1]}, onReady: function() {}};
</script></body></html>)PAGE";
static const char* kViideaLecture = R"PAGE({"lecture": [{"title": "Automatics, robotics and biocybernetics", "time": "2013-06-27T10:00:00", "description_wiki": "Viidea description here", "thumb": "https://cdn.example.com/viidea.jpg", "type": "lecture"}]})PAGE";
static const char* kViideaSmil = R"PAGE(<smil><head><meta name="title" content="Automatics, robotics and biocybernetics"/></head><body><switch dur="565"><video src="https://cdn.example.com/viidea-720.mp4" width="1280" height="720" system-bitrate="2500000"/><video src="https://cdn.example.com/viidea-360.mp4" width="640" height="360" system-bitrate="800000"/></switch></body></smil>)PAGE";

static const char* kVoicyArticleList = R"PAGE({"Status": 0, "Value": {"PlaylistId": 122754, "PlaylistName": "声日記プレイリスト", "SpeakerName": "ちょまど", "SpeakerId": 7339, "ChannelName": "ゆるふわ日常ラジオ", "ChannelId": 1253, "Published": "2021-01-21", "VoiceData": [{"ArticleId": 122754, "ArticleTitle": "1/21声日記", "MediaName": "Voice desc", "VoiceHlsFile": "https://cdn.example.com/voicy.m3u8", "VoiceFile": "https://cdn.example.com/voicy.mp3"}]}})PAGE";
static const char* kVoicyProgramPage1 = R"PAGE({"Status": 0, "Value": {"PlaylistData": [{"PlaylistId": 111, "PlaylistName": "P1", "SpeakerName": "ちょまど", "SpeakerId": 7339, "ChannelName": "ゆるふわ日常ラジオ", "ChannelId": 1253, "Published": "2021-01-21", "PlayCount": 5, "VoiceData": []}, {"PlaylistId": 222, "PlaylistName": "P2", "SpeakerName": "ちょまど", "SpeakerId": 7339, "ChannelName": "ゆるふわ日常ラジオ", "ChannelId": 1253, "Published": "2021-01-20", "PlayCount": 3, "VoiceData": []}]}})PAGE";
static const char* kVoicyProgramPage2 = R"PAGE({"Status": 0, "Value": {"PlaylistData": []}})PAGE";
static const char* kVolejMatch = R"PAGE({"videos": [{"qualities": [{"cloud_front_path": "https://cdn.example.com/volej-1080.mp4", "quality": 6000, "id": "q1080"}, {"cloud_front_path": "https://cdn.example.com/volej-720.mp4", "quality": 2400, "id": "q720"}]}], "competition_name": "ZLATÁ EVROPSKÁ VOLEJBALOVÁ LIGA", "season": "2023-2024", "match_time": "2024-06-16T12:00:00", "category": {"title": "ženy"}, "poster": "https://cdn.example.com/volej.jpg", "teams": [{"shortcut": "SWE"}, {"shortcut": "CZE"}]})PAGE";
static const char* kVolejTeam = R"PAGE({"title": "VK Jihostroj České Budějovice"})PAGE";
static const char* kVolejClubPage = R"PAGE({"meta": {"pageCount": 1}, "data": [{"id": 270579}, {"id": 270580}]})PAGE";
static const char* kVolejCategories = R"PAGE([{"slug": "chance-cesky-pohar", "id": 42, "title": "Chance Český pohár"}, {"slug": "other", "id": 43, "title": "Other"}])PAGE";
static const char* kVolejCatPage = R"PAGE({"meta": {"pageCount": 1}, "data": [{"id": 487520}]})PAGE";
static const char* kVoxVolumePage = R"PAGE(<html><body><script>
setup = {"player_setup": {"title": "Volume Title", "video": {"title_short": "Short", "description_long": "Volume description here", "formatted_metadata": {"thumbnail": "https://cdn.example.com/vox-thumb.jpg", "video_publish_date": "2015-09-15T00:00:00Z"}}}, "embed_assets": {"chorus": {"hls_url": "https://cdn.example.com/vox/index.m3u8", "mp4_url": "https://cdn.example.com/vox-1500k.mp4", "duration": 285}}};
</script></body></html>)PAGE";
static const char* kVoxPage = R"PAGE(<html><head><meta property="og:title" content="Vox page title"><meta property="og:description" content="Vox page desc"></head><body>
<script>Chorus.VideoContext.addVideo([{"provider_video_id": "22986359b", "provider_video_type": "volume", "title": "Mississippi laws", "description": "Mississippi desc"}]);</script>
<div data-volume-uuid="a1b2c3d4e"></div>
</body></html>)PAGE";

static const char* kVrSquarePage = R"PAGE(<html><head>
<meta property="og:title" content="そこ曲がったら、櫻坂？ ７年間お疲れ様！菅井友香の卒業を祝う会！前半 2022年11月6日放送分">
<meta name="description" content="VrSquare description here">
<meta property="og:image" content="https://media.livr.jp/vod/img/thumb.jpg">
</head><body>
<div class="layout-product-data-time">25:15</div>
<a class="search-tag">タグ1</a><a class="search-tag">タグ2</a>
</body></html>)PAGE";
static const char* kVrSquareStatus = R"PAGE({"result_code": "00000"})PAGE";
static const char* kVrSquarePlayUrl = R"PAGE({"urls": [{"url": "https://cdn.example.com/vrsquare/index.m3u8"}]})PAGE";
static const char* kVrSquareChannelPage = R"PAGE(<html><head><meta property="og:title" content="AKB48＋チャンネル"></head><body></body></html>)PAGE";
static const char* kVrSquareChannelPage1 = R"PAGE({"contents_render_list": ["<div class=\"video\" data-url=\"/contents/P470896661\"></div><div class=\"video\" data-url=\"/contents/P589523973\"></div>"], "has_next": true})PAGE";
static const char* kVrSquareChannelPage2 = R"PAGE({"contents_render_list": ["<div class=\"video\" data-url=\"/contents/P316939908\"></div>"], "has_next": false})PAGE";
static const char* kVrSquareSearchPage1 = R"PAGE({"contents_render_list": ["<div class=\"video\" data-url=\"/contents/P470896661\"></div>"], "has_next": false})PAGE";
static const char* kVrSquareSectionPage = R"PAGE(<html><head><meta property="og:title" content="そこ曲がったら、櫻坂？VR"></head><body>
<div class="video" data-url="/contents/P470896661"></div>
<div class="video" data-url="/contents/P589523973"></div>
</body></html>)PAGE";
static const char* kVTVGoPage = R"PAGE(<html><head><meta property="og:title" content="Bếp VTV | Vịt chao riềng | Số 24"><meta property="og:description" content="VTVGo description here"><meta property="og:image" content="https://vtvgo-images.vtvdigital.vn/images/20230201/thumb.jpg"></head><body>
<script>var link = "https://cdn.example.com/vtvgo/index.m3u8";</script>
</body></html>)PAGE";
static const char* kVTVPage = R"PAGE(<html><head><meta property="og:title" content="Thời sự 20h VTV1 - 12/6/2024 - Video đã phát trên VTV1 | VTV.VN"><meta property="og:description" content="VTV description here"><meta property="og:image" content="https://cdn-images.vtv.vn/thumb.jpg"></head><body>
<div class="video-highlight-box"><div class="VCSortableInPreviewMode" data-vid="vtv.mediacdn.vn/2024/06/12/video123"></div></div>
</body></html>)PAGE";
static const char* kWapoArticlePage = R"PAGE(<html><head><meta property="og:title" content="Sinkhole of bureaucracy"></head><body>
<div class="posttv-video-embed" data-uuid="fc433c38-b146-11e3-b8b3-44b1d1cd4c1f"></div>
<div class="posttv-video-embed" data-uuid="41255e28-b14a-11e3-b8b3-44b1d1cd4c1f"></div>
</body></html>)PAGE";
static const char* kWapoArticleNextjs = R"PAGE(<html><head><meta property="og:title" content="One airline figured out how to make sure its airplanes never disappear"></head><body>
<script id="__NEXT_DATA__" type="application/json">{"props":{"pageProps":{"globalContent":{"content_elements":[{"type":"video","_id":"0e4bb54c-9065-11e4-a66f-0ca5037a597d"},{"type":"text","content":"hi"}]}}}}</script>
</body></html>)PAGE";

static const char* kWatJsonHls = R"PAGE({"media": {"title": "Burger Quiz - S03 EP21", "preview": "https://photos.tf1.fr/1280/720/burger-quiz.jpg", "duration": 2312}, "mediametrie": {"chapters": [{"estatS4": "2023-08-19"}]}, "delivery": {"format": "hls", "url": "https://cdn.example.com/wat/index.m3u8"}})PAGE";
static const char* kWatJsonDash = R"PAGE({"media": {"title": "Soupe de figues", "preview": "https://photos.tf1.fr/1280/720/soupe.jpg", "duration": 120}, "mediametrie": {"chapters": [{"estatS4": "2014-08-19"}]}, "delivery": {"format": "dash", "url": "https://das-q1.tf1.fr/wat/manifest.mpd"}})PAGE";
static const char* kWdrJsonp = R"PAGE(jsonpCallback({"mediaType": "vod", "trackerData": {"trackerClipTitle": "Biathlon-Staffel verpasst Podest", "trackerClipSubcategory": "Sportschau", "trackerClipId": "mdb-1557833", "trackerClipAirTime": "2018-01-12"}, "mediaResource": {"dflt": {"videoURL": "https://cdn.example.com/wdr/index.m3u8"}, "alt": {"videoURL": "https://cdn.example.com/wdr/video.mp4"}, "captionsHash": {"vtt": "https://cdn.example.com/wdr/subs.vtt"}, "captionURL": "https://cdn.example.com/wdr/caption.xml"}});)PAGE";
static const char* kWdrPageMedialink = R"PAGE(<html><body>
<a class="mediaLink" data-extension-ard='{"mediaObj": {"url": "https://deviceids-medp.wdr.de/ondemand/155/1557833.js", "ref": "mdb-1557833"}}'>Video</a>
</body></html>)PAGE";
static const char* kWdrPagePlaylist = R"PAGE(<html><body>
<a href="/mediathek/video/sendungen/aktuelle-stunde/aktuelle-stunde-121.html" data-extension="x">1</a>
<a href="/mediathek/video/sendungen/aktuelle-stunde/aktuelle-stunde-122.html" data-extension="y">2</a>
</body></html>)PAGE";
static const char* kWdrToc = R"PAGE({"elefantenkino_wippe": {"xmlPath": "data/wippe.xml"}})PAGE";
static const char* kWdrElefantXml = R"PAGE(<?xml version="1.0"?><root><movie><title>Wippe</title><zmdb_url>https://deviceids-medp.wdr.de/ondemand/119/1198320.js</zmdb_url></movie></root>)PAGE";
static const char* kWebcasterXml = R"PAGE(<?xml version="1.0" encoding="UTF-8"?>
<root><event_name>Сибирь - Нефтехимик. Лучшие моменты</event_name><image>https://cdn.example.com/webcaster.jpg</image><iphone><track title="720p">https://cdn.example.com/webcaster/index.m3u8</track><track_noise title="noise 720p">https://cdn.example.com/webcaster/noise-index.m3u8</track_noise></iphone></root>)PAGE";
static const char* kWebcasterFeedXml = R"PAGE(<?xml version="1.0"?><root><video_hd>http://bl.webcaster.pro/quote/start/free_c8cefd240aa593681c8d068cff59f407_hd/q393859/eb173f99dd5f558674dae55f4ba6806d/1480289104</video_hd></root>)PAGE";
static const char* kWosPage = R"PAGE(<html><head><meta property="og:title" content="The temperature of the sun"><meta name="description" content="Hans Bethe talks about calculating the temperature of the sun"><meta property="og:image" content="https://cdn.example.com/wos.jpg"></head><body>
<script>$("#embedCode").html(getEmbedCode('', 'hans.bethe', '4536', '238', 'regular', 'false', '', '', 'hans-bethe-sun', '1'))</script>
</body></html>)PAGE";
static const char* kWosPlaylistPage = R"PAGE(<html><body>
<div id="speakerName"> <span>Donald Knuth</span></div>
<span id="primaryField">Scientist</span>
<div id="td_4536"></div>
<div id="td_55908"></div>
</body></html>)PAGE";

static const char* kWevidiPage = R"PAGE(<html><head><meta property="og:image" content="https://cdn.example.com/wevidi-thumb.jpg"></head><body>
<div class="video_title">YouTube Alternative: WeVidi - customizable channels &amp; more</div>
<div class="descr_long">WeVidi description here</div>
<div class="username">eclecRC</div>
<script>WVPlayer({"srcVID": "abc", "srcUID": "def", "srcNAME": "ghi.mp4", "resolutions": [3, 5, 6], "duration": 932.098})</script>
</body></html>)PAGE";
static const char* kWhowatchArchive = R"PAGE({"comment_count": 42, "archive_play_count": 1000, "live": {"title": "森黒之 最後の放送", "live_status": "FINISHED", "running_time": 10802, "category": {"name": "雑談"}, "telop": "最後の見送り", "nice_info": {"total_count": 500}, "latest_thumbnail_url": "https://cdn.example.com/whowatch-thumb.jpg", "started_at": 1780615257000, "user": {"name": "Yossan", "account_name": "ふ:yossan", "user_path": "w:yossan"}}})PAGE";
static const char* kWhowatchPlayArchive = R"PAGE({"hls_url": "https://cdn.example.com/whowatch/index.m3u8"})PAGE";
static const char* kWhowatchLive = R"PAGE({"comment_count": 10, "live": {"title": "Live title", "live_status": "PUBLISHING", "view_count": 123, "total_view_count": 456, "category": {"name": "雑談"}, "telop": "母業", "nice_info": {"total_count": 7}, "latest_thumbnail_url": "https://cdn.example.com/whowatch-live.jpg", "started_at": 1784016434000, "user": {"name": "よるの⭐️ひかり", "account_name": "ふ:pikari", "user_path": "w:pikari"}}})PAGE";
static const char* kWhowatchWatchInfo = R"PAGE({"hls_url": "https://cdn.example.com/whowatch/live-index.m3u8"})PAGE";
static const char* kWikimediaApi = R"PAGE({"query": {"pages": {"83227919": {"pageid": 83227919, "videoinfo": [{"url": "https://upload.wikimedia.org/wikipedia/commons/source.webm", "width": 1280, "height": 720, "size": 12345678, "duration": 45.327, "timestamp": "2020-08-19T08:54:06Z", "user": "ZDF Terra X Redaktion", "derivatives": [{"src": "https://upload.wikimedia.org/wikipedia/commons/transcoded/720p.webm", "width": 1280, "height": 720, "bandwidth": 2500000, "type": "video/webm; codecs=\"vp9, opus\""}, {"src": "https://upload.wikimedia.org/wikipedia/commons/transcoded/360p.webm", "width": 640, "height": 360, "bandwidth": 800000, "type": "video/webm"}], "timedtext": [{"src": "https://upload.wikimedia.org/wikipedia/commons/timedtext/en.vtt", "srclang": "en", "type": "text/vtt"}, {"src": "https://upload.wikimedia.org/wikipedia/commons/timedtext/de.srt", "srclang": "de", "type": "text/srt"}], "extmetadata": {"ObjectName": {"value": "Die Temperaturkurve der Erde"}, "ImageDescription": {"value": "Climate change, Temperature in history of Earth, Video of Terra X."}, "UsageTerms": {"value": "Creative Commons Attribution 4.0"}, "Categories": {"value": "Climate change|Terra X|ZDF"}}}]}}}})PAGE";
static const char* kWimtvRestJs = R"PAGE(var x = 1; appAuth = "d2ltLWFwcC1hdXRoLXRva2Vu";)PAGE";
static const char* kWimtvEndpointJs = R"PAGE(PRODUCTION_HOSTNAME_THUMB = "https://thumb.wim.tv"; PRODUCTION_HOSTNAME_THUMB + "/thumbs";)PAGE";
static const char* kWimtvToken = R"PAGE({"access_token": "wim-token-123"})PAGE";
static const char* kWimtvPlay = R"PAGE({"srcs": [{"mimeType": "application/x-mpegurl", "uniqueStreamer": "https://cdn.example.com/wimtv/index.m3u8"}, {"mimeType": "video/flash", "uniqueStreamer": "rtmp://cdn.example.com/wimtv/stream"}], "resource": {"title": "AMA SUPERCROSS 2020 - R2 ST. LOUIS", "duration": "01:48:01", "thumbnailId": "thumb-uuid-1"}})PAGE";

static const std::map<std::string, std::string> kPages = {
    {"https://www.vidlii.com/watch?v=tJluaH4BJ3v", kVidliiPage},
    {"http://videolectures.net/promogram_igor_mekjavic_eng/", kViideaPage},
};

static bool starts_with(const std::string& s, const std::string& prefix) {
    return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
}

static ExtractContext ctx_for() {
    WebpageFetcher fetch = [](const FetchRequest& req) -> std::optional<FetchResult> {
                                if (starts_with(req.url, "https://cdn.viqeo.tv/embed/?vid="))
            return FetchResult{kViqeoPage, req.url};
        if (starts_with(req.url, "https://play.vidyard.com/player/oTDMPlUv--51Th455G5u7Q.json"))
            return FetchResult{kVidyardPlayer, req.url};
        if (starts_with(req.url, "https://play.vidyard.com/player/pwu7pCYWSwAnPxs8nDoFrE.json"))
            return FetchResult{kVidyardPlaylistPlayer, req.url};
        if (starts_with(req.url, "https://play.vidyard.com/video/"))
            return FetchResult{kVidyardMeta, req.url};
        if (starts_with(req.url, "https://prod-api.viewlift.com/entitlement/video/status"))
            return FetchResult{kViewliftStatus, req.url};
        if (starts_with(req.url, "https://prod-api-cached-2.viewlift.com/content/pages"))
            return FetchResult{kViewliftModules, req.url};
        if (starts_with(req.url, "http://videolectures.net/site/api/lecture/20171"))
            return FetchResult{kViideaLecture, req.url};
        if (starts_with(req.url, "http://videolectures.net/promogram_igor_mekjavic_eng/video/1/smil.xml"))
            return FetchResult{kViideaSmil, req.url};
        if (starts_with(req.url, "https://www.visir.is/k/"))
            return FetchResult{kVisirPage, req.url};
        if (starts_with(req.url, "https://vod.visir.is/abc123/index.m3u8"))
            return FetchResult{kM3u8Master, req.url};
        if (starts_with(req.url, "https://vmw.api.voicy.jp/articles_list"))
            return FetchResult{kVoicyArticleList, req.url};
        if (starts_with(req.url, "https://vmw.api.voicy.jp/program_list/all"))
            return FetchResult{req.url.find("pid=") == std::string::npos ? kVoicyProgramPage1 : kVoicyProgramPage2, req.url};
        if (starts_with(req.url, "https://api-volejtv-prod.apps.okd4.devopsie.cloud/api/match/270579"))
            return FetchResult{kVolejMatch, req.url};
        if (starts_with(req.url, "https://api-volejtv-prod.apps.okd4.devopsie.cloud/api/team/show/1173"))
            return FetchResult{kVolejTeam, req.url};
        if (starts_with(req.url, "https://api-volejtv-prod.apps.okd4.devopsie.cloud/api/match/by-team-id-paginated/1173"))
            return FetchResult{kVolejClubPage, req.url};
        if (starts_with(req.url, "https://api-volejtv-prod.apps.okd4.devopsie.cloud/api/category"))
            return FetchResult{kVolejCategories, req.url};
        if (starts_with(req.url, "https://api-volejtv-prod.apps.okd4.devopsie.cloud/api/match/by-category-id-paginated/42"))
            return FetchResult{kVolejCatPage, req.url};
        if (starts_with(req.url, "https://volume.vox-cdn.com/embed/22986359b"))
            return FetchResult{kVoxVolumePage, req.url};
        if (starts_with(req.url, "http://www.theverge.com/2016/3/31/"))
            return FetchResult{kVoxPage, req.url};
        if (starts_with(req.url, "https://livr.jp/contents/P470896661"))
            return FetchResult{kVrSquarePage, req.url};
        if (starts_with(req.url, "https://livr.jp/webApi/contentsStatus/P470896661"))
            return FetchResult{kVrSquareStatus, req.url};
        if (starts_with(req.url, "https://livr.jp/webApi/play/url/P470896661"))
            return FetchResult{kVrSquarePlayUrl, req.url};
        if (starts_with(req.url, "https://livr.jp/channel/H372648599"))
            return FetchResult{kVrSquareChannelPage, req.url};
        if (starts_with(req.url, "https://livr.jp/ajax/channel/H372648599")) {
            auto it = req.query.find("p");
            return FetchResult{(it != req.query.end() && it->second == "2") ? kVrSquareChannelPage2 : kVrSquareChannelPage1, req.url};
        }
        if (starts_with(req.url, "https://livr.jp/ajax/web-search"))
            return FetchResult{kVrSquareSearchPage1, req.url};
        if (starts_with(req.url, "https://livr.jp/category/C133936275"))
            return FetchResult{kVrSquareSectionPage, req.url};
        if (starts_with(req.url, "https://vtvgo.vn/kho-video/bep-vtv-vit-chao-rieng-so-24-888456.html"))
            return FetchResult{kVTVGoPage, req.url};
        if (starts_with(req.url, "https://vtv.vn/video/thoi-su-20h-vtv1-12-6-2024-680411.htm"))
            return FetchResult{kVTVPage, req.url};
        if (starts_with(req.url, "http://www.washingtonpost.com/sf/national/2014/03/22/sinkhole-of-bureaucracy/"))
            return FetchResult{kWapoArticlePage, req.url};
        if (starts_with(req.url, "http://www.washingtonpost.com/blogs/wonkblog/wp/2014/12/31/one-airline-figured-out-how-to-make-sure-its-airplanes-never-disappear/"))
            return FetchResult{kWapoArticleNextjs, req.url};
        if (starts_with(req.url, "https://mediainfo.tf1.fr/mediainfocombo/14010600"))
            return FetchResult{kWatJsonHls, req.url};
        if (starts_with(req.url, "https://mediainfo.tf1.fr/mediainfocombo/11713067"))
            return FetchResult{kWatJsonDash, req.url};
        if (req.url.find("deviceids-medp.wdr.de/ondemand/155/1557833.js") != std::string::npos)
            return FetchResult{kWdrJsonp, req.url};
        if (starts_with(req.url, "http://www1.wdr.de/mediathek/video/sendungen/doku-am-freitag/video-geheimnis-aachener-dom-100.html"))
            return FetchResult{kWdrPageMedialink, req.url};
        if (starts_with(req.url, "http://www1.wdr.de/mediathek/video/sendungen/aktuelle-stunde/aktuelle-stunde-120.html"))
            return FetchResult{kWdrPagePlaylist, req.url};
        if (starts_with(req.url, "https://www.wdrmaus.de/elefantenseite/data/tableOfContentsJS.php5"))
            return FetchResult{kWdrToc, req.url};
        if (starts_with(req.url, "https://www.wdrmaus.de/elefantenseite/data/wippe.xml"))
            return FetchResult{kWdrElefantXml, req.url};
        if (starts_with(req.url, "http://bl.webcaster.pro/quote/start/free_c8cefd240aa593681c8d068cff59f407_hd"))
            return FetchResult{kWebcasterXml, req.url};
        if (starts_with(req.url, "http://bl.webcaster.pro/feed/start/free_c8cefd240aa593681c8d068cff59f407_hd"))
            return FetchResult{kWebcasterFeedXml, req.url};
        if (starts_with(req.url, "http://www.webofstories.com/play/hans.bethe/71"))
            return FetchResult{kWosPage, req.url};
        if (starts_with(req.url, "http://www.webofstories.com/playAll/donald.knuth"))
            return FetchResult{kWosPlaylistPage, req.url};
        if (starts_with(req.url, "https://wevidi.net/watch/2th7UO5F4KV"))
            return FetchResult{kWevidiPage, req.url};
        if (starts_with(req.url, "https://api.whowatch.tv/lives/73287032/play_archive"))
            return FetchResult{kWhowatchPlayArchive, req.url};
        if (starts_with(req.url, "https://api.whowatch.tv/lives/73287032"))
            return FetchResult{kWhowatchArchive, req.url};
        if (starts_with(req.url, "https://api.whowatch.tv/lives/74386035/watch_info"))
            return FetchResult{kWhowatchWatchInfo, req.url};
        if (starts_with(req.url, "https://api.whowatch.tv/lives/74386035"))
            return FetchResult{kWhowatchLive, req.url};
        if (starts_with(req.url, "https://commons.wikimedia.org/w/api.php"))
            return FetchResult{kWikimediaApi, req.url};
        if (starts_with(req.url, "https://platform.wim.tv/common/libs/player/wimtv/wim-rest.js"))
            return FetchResult{kWimtvRestJs, req.url};
        if (starts_with(req.url, "https://platform.wim.tv/common/config/endpointconfig.js"))
            return FetchResult{kWimtvEndpointJs, req.url};
        if (starts_with(req.url, "https://platform.wim.tv/wimtv-server/oauth/token"))
            return FetchResult{kWimtvToken, req.url};
        if (starts_with(req.url, "https://platform.wim.tv/wimtv-server/api/public/vod/db29fb32-bade-47b6-a3a6-cb69fe80267a/play"))
            return FetchResult{kWimtvPlay, req.url};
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
        auto info = extract_url("https://www.vidlii.com/watch?v=tJluaH4BJ3v", ctx);
        CHECK_EQ(info_str(info, "id"), "tJluaH4BJ3v");
        CHECK_EQ(info_str(info, "title"), "Vidlii is against me");
        CHECK_EQ(info_str(info, "description"), "Vidlii description here");
        CHECK_EQ(info_str(info, "thumbnail"), "https://www.vidlii.com/usfi/thmp/tJluaH4BJ3v.jpg");
        CHECK_EQ(info_str(info, "uploader"), "APPle5auc31995");
        CHECK_EQ(info_str(info, "uploader_url"), "https://www.vidlii.com/user/APPle5auc31995");
        CHECK_EQ(info_str(info, "upload_date"), "20171107");
        CHECK_NEAR(info_num(info, "duration"), 212, 0.001);
        CHECK_NEAR(info_num(info, "view_count"), 1234, 0.001);
        CHECK_NEAR(info_num(info, "comment_count"), 56, 0.001);
        CHECK_NEAR(info_num(info, "average_rating"), 4.5, 0.001);
        CHECK_EQ(arr_str(info, "categories", 0), "News & Politics");
        CHECK_EQ(arr_str(info, "tags", 0), "News &amp; Politics");
        CHECK_EQ(arr_str(info, "tags", 1), "Vidlii");
        CHECK_EQ(arr_str(info, "tags", 2), "Jan");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "720p");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/vidlii-720.mp4");
        CHECK_NEAR(fmt_num(info, 0, "height"), 720, 0.001);
        CHECK_EQ(fmt_str(info, 1, "format_id"), "360p");
    }
    {
        auto info = extract_url("https://cdn.viqeo.tv/embed/?vid=cde96f09d25f39bee837", ctx);
        CHECK_EQ(info_str(info, "id"), "cde96f09d25f39bee837");
        CHECK_EQ(info_str(info, "title"), "cde96f09d25f39bee837");
        CHECK_NEAR(info_num(info, "duration"), 76, 0.001);
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "720p");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/viqeo-720.mp4");
        CHECK_NEAR(fmt_num(info, 0, "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "fps"), 30, 0.001);
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/viqeo-thumb.jpg");
        CHECK_EQ(thumb_id(info, 0), "thumb");
    }
    {
        auto info = extract_url("https://www.visir.is/k/eabb8f7f-ad87-46fb-9469-a0f1dc0fc4bc-1769022963988", ctx);
        CHECK_EQ(info_str(info, "id"), "eabb8f7f-ad87-46fb-9469-a0f1dc0fc4bc-1769022963988");
        CHECK_EQ(info_str(info, "title"), "Sveppi og Siggi");
        CHECK_EQ(info_str(info, "description"), "Visir description here");
        CHECK_EQ(info_str(info, "upload_date"), "20260121");
        CHECK_NEAR(info_num(info, "view_count"), 1234, 0.001);
        CHECK_NEAR(info_num(info, "duration"), 792, 0.001);
        CHECK_EQ(arr_str(info, "categories", 0), "island-i-dag");
        CHECK_EQ(info_str(info, "thumbnail"), "https://www.visir.is/thumb.jpg");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "800");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://vod.visir.is/abc123/low.m3u8");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "2500");
    }

    {
        auto info = extract_url("https://share.vidyard.com/watch/oTDMPlUv--51Th455G5u7Q", ctx);
        CHECK_EQ(info_str(info, "id"), "oTDMPlUv--51Th455G5u7Q");
        CHECK_EQ(info_str(info, "display_id"), "50347");
        CHECK_EQ(info_str(info, "title"), "Homepage Video");
        CHECK_EQ(info_str(info, "description"), "Look I changed the description.");
        CHECK_NEAR(info_num(info, "duration"), 99, 0.001);
        CHECK_EQ(arr_str(info, "tags", 0), "these");
        CHECK_EQ(arr_str(info, "tags", 3), "tags");
        CHECK_EQ(thumb_url(info, 0), "https://cdn.vidyard.com/thumbnails/50347/meta.jpg");
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/vidyard/low.m3u8");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "hls-2500");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "http-mp4-720p");
        CHECK_EQ(fmt_str(info, 2, "url"), "https://cdn.example.com/vidyard-720.mp4");
        CHECK_NEAR(fmt_num(info, 2, "height"), 720, 0.001);
        CHECK_EQ(subs_count(info, "en"), 1u);
        CHECK_EQ(subs_url(info, "en", 0), "https://cdn.example.com/vidyard-en.vtt");
        const Value* chapters = info.find("chapters");
        CHECK(chapters != nullptr && chapters->is_array() && chapters->as_array().size() == 2);
        if (chapters && chapters->is_array() && chapters->as_array().size() == 2) {
            CHECK_NEAR(chapters->as_array()[0].find("start_time")->as_number(), 0, 0.001);
            CHECK_EQ(chapters->as_array()[0].find("title")->as_string(), "Adding new chapters");
            CHECK_NEAR(chapters->as_array()[1].find("start_time")->as_number(), 74, 0.001);
        }
    }
    {
        auto info = extract_url("https://thelink.hubs.vidyard.com/watch/pwu7pCYWSwAnPxs8nDoFrE", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "playlist-uuid-1");
        CHECK_EQ(info_str(info, "title"), "PLAYLIST - Palm Beach");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "id"), "chap1id12345678901234");
        CHECK_EQ(entry_str(info, 0, "display_id"), "41974005");
        CHECK_EQ(entry_str(info, 0, "title"), "Install Palm Beach (Video 1 of 6)");
        CHECK_NEAR(entry(info, 0).find("duration")->as_number(), 258.666, 0.001);
        CHECK_EQ(entry_str(info, 1, "id"), "chap2id12345678901234");
        CHECK_EQ(entry_str(info, 1, "title"), "Install Palm Beach (Video 2 of 6)");
    }
    {
        auto info = extract_url("http://www.snagfilms.com/embed/player?filmId=74849a00-85a9-11e1-9660-123139220831&w=500", ctx);
        CHECK_EQ(info_str(info, "id"), "74849a00-85a9-11e1-9660-123139220831");
        CHECK_EQ(info_str(info, "title"), "#whilewewatch");
        CHECK_EQ(info_str(info, "description"), "While we watch desc");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/viewlift.jpg");
        CHECK_NEAR(info_num(info, "duration"), 3600, 0.001);
        CHECK_NEAR(info_num(info, "age_limit"), 14, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1334350096, 0.001);
        CHECK_EQ(arr_str(info, "categories", 0), "Documentary");
        CHECK_EQ(arr_str(info, "tags", 0), "tag1");
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/viewlift/low.m3u8");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "hls-2500");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "http-800");
        CHECK_EQ(fmt_str(info, 2, "url"), "https://cdn.example.com/viewlift-480.mp4");
        CHECK_NEAR(fmt_num(info, 2, "height"), 480, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "tbr"), 800, 0.001);
        CHECK_EQ(subs_count(info, "en"), 1u);
        CHECK_EQ(subs_url(info, "en", 0), "https://cdn.example.com/viewlift-en.vtt");
    }
    {
        auto info = extract_url("http://www.snagfilms.com/films/title/lost_for_life", ctx);
        CHECK_EQ(info_str(info, "_type"), "url_transparent");
        CHECK_EQ(info_str(info, "id"), "74849a00-85a9-11e1-9660-123139220831");
        CHECK_EQ(info_str(info, "display_id"), "lost_for_life");
        CHECK_EQ(info_str(info, "ie_key"), "ViewLiftEmbed");
        CHECK_EQ(info_str(info, "url"), "http://snagfilms.com/embed/player?filmId=74849a00-85a9-11e1-9660-123139220831");
    }
    {
        auto info = extract_url("http://videolectures.net/promogram_igor_mekjavic_eng/", ctx);
        CHECK_EQ(info_str(info, "id"), "20171");
        CHECK_EQ(info_str(info, "display_id"), "promogram_igor_mekjavic_eng");
        CHECK_EQ(info_str(info, "title"), "Automatics, robotics and biocybernetics");
        CHECK(info_is_null(info, "description"));
        CHECK_NEAR(info_num(info, "duration"), 565, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1372327200, 0.001);
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/viidea.jpg");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "http-2500");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/viidea-720.mp4");
        CHECK_NEAR(fmt_num(info, 0, "height"), 720, 0.001);
        CHECK_EQ(fmt_str(info, 1, "format_id"), "http-800");
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/viidea-360.mp4");
    }

    {
        auto info = extract_url("https://voicy.jp/channel/1253/122754", ctx);
        CHECK_EQ(info_str(info, "_type"), "multi_video");
        CHECK_EQ(info_str(info, "id"), "122754");
        CHECK_EQ(info_str(info, "title"), "声日記プレイリスト");
        CHECK_EQ(info_str(info, "upload_date"), "20210121");
        CHECK_EQ(info_str(info, "uploader"), "ちょまど");
        CHECK_EQ(info_str(info, "uploader_id"), "7339");
        CHECK_EQ(info_str(info, "channel"), "ゆるふわ日常ラジオ");
        CHECK_EQ(info_str(info, "channel_id"), "1253");
        CHECK_EQ(entry_count(info), 1u);
        CHECK_EQ(entry_str(info, 0, "id"), "122754");
        CHECK_EQ(entry_str(info, 0, "title"), "1/21声日記");
        CHECK_EQ(entry_str(info, 0, "description"), "Voice desc");
        const Value* ef = entry(info, 0).find("formats");
        CHECK(ef != nullptr && ef->is_array() && ef->as_array().size() == 2);
        if (ef && ef->is_array() && ef->as_array().size() == 2) {
            CHECK_EQ(ef->as_array()[0].find("format_id")->as_string(), "hls");
            CHECK_EQ(ef->as_array()[0].find("url")->as_string(), "https://cdn.example.com/voicy.m3u8");
            CHECK_EQ(ef->as_array()[1].find("format_id")->as_string(), "mp3");
            CHECK_EQ(ef->as_array()[1].find("url")->as_string(), "https://cdn.example.com/voicy.mp3");
        }
    }
    {
        auto info = extract_url("https://voicy.jp/channel/1253/", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "1253");
        CHECK_EQ(info_str(info, "title"), "ゆるふわ日常ラジオ");
        CHECK_EQ(info_str(info, "channel"), "ちょまど");
        CHECK_EQ(info_str(info, "channel_id"), "1253");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "ie_key"), "Voicy");
        CHECK(entry_str(info, 0, "url").find("https://voicy.jp/channel/1253/111") == 0);
        CHECK(entry_str(info, 0, "url").find("__youtubedl_smuggle=") != std::string::npos);
        CHECK(entry_str(info, 1, "url").find("https://voicy.jp/channel/1253/222") == 0);
    }
    {
        auto info = extract_url("https://volej.tv/match/270579", ctx);
        CHECK_EQ(info_str(info, "id"), "270579");
        CHECK_EQ(info_str(info, "title"), "SWE-CZE (2024-06-16)");
        CHECK_EQ(info_str(info, "series"), "ZLATÁ EVROPSKÁ VOLEJBALOVÁ LIGA");
        CHECK_EQ(info_str(info, "season"), "2023-2024");
        CHECK_NEAR(info_num(info, "timestamp"), 1718539200, 0.001);
        CHECK_EQ(arr_str(info, "categories", 0), "ženy");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/volej.jpg");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "q1080");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/volej-1080.mp4");
        CHECK_NEAR(fmt_num(info, 0, "tbr"), 6000, 0.001);
        // Upstream quirk: height is always dropped (int key vs str map).
        CHECK_NEAR(fmt_num(info, 0, "height"), -999999, 0.001);
        CHECK_EQ(fmt_str(info, 1, "format_id"), "q720");
        CHECK_NEAR(fmt_num(info, 1, "tbr"), 2400, 0.001);
    }
    {
        auto info = extract_url("https://volej.tv/klub/1173", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "1173");
        CHECK_EQ(info_str(info, "title"), "VK Jihostroj České Budějovice");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "url"), "https://volej.tv/match/270579");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "VolejTV");
        CHECK_EQ(entry_str(info, 1, "url"), "https://volej.tv/match/270580");
    }
    {
        auto info = extract_url("https://volej.tv/kategorie/chance-cesky-pohar", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "chance-cesky-pohar");
        CHECK_EQ(info_str(info, "title"), "Chance Český pohár");
        CHECK_EQ(entry_count(info), 1u);
        CHECK_EQ(entry_str(info, 0, "url"), "https://volej.tv/match/487520");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "VolejTV");
    }
    {
        auto info = extract_url("https://volume.vox-cdn.com/embed/22986359b", ctx);
        CHECK_EQ(info_str(info, "id"), "22986359b");
        CHECK_EQ(info_str(info, "title"), "Volume Title");
        CHECK_EQ(info_str(info, "description"), "Volume description here");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/vox-thumb.jpg");
        CHECK_NEAR(info_num(info, "timestamp"), 1442275200, 0.001);
        CHECK_NEAR(info_num(info, "duration"), 285, 0.001);
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/vox/low.m3u8");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "hls-2500");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "http-1500");
        CHECK_EQ(fmt_str(info, 2, "url"), "https://cdn.example.com/vox-1500k.mp4");
        CHECK_NEAR(fmt_num(info, 2, "tbr"), 1500, 0.001);
    }
    {
        auto info = extract_url("http://www.theverge.com/2016/3/31/11336640/mississippi-lgbt-religious-freedom-bill", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "mississippi-lgbt-religious-freedom-bill");
        CHECK_EQ(info_str(info, "title"), "Vox page title");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "_type"), "url_transparent");
        CHECK_EQ(entry_str(info, 0, "url"), "http://volume.vox-cdn.com/embed/22986359b");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "VoxMediaVolume");
        CHECK_EQ(entry_str(info, 0, "title"), "Mississippi laws");
        CHECK_EQ(entry_str(info, 0, "description"), "Mississippi desc");
        CHECK_EQ(entry_str(info, 1, "url"), "http://volume.vox-cdn.com/embed/a1b2c3d4e");
        CHECK_EQ(entry_str(info, 1, "title"), "Vox page title");
    }

    {
        auto info = extract_url("https://livr.jp/contents/P470896661", ctx);
        CHECK_EQ(info_str(info, "id"), "P470896661");
        CHECK_EQ(info_str(info, "title"), "そこ曲がったら、櫻坂？ ７年間お疲れ様！菅井友香の卒業を祝う会！前半 2022年11月6日放送分");
        CHECK_EQ(info_str(info, "description"), "VrSquare description here");
        CHECK_EQ(info_str(info, "thumbnail"), "https://media.livr.jp/vod/img/thumb.jpg");
        CHECK_NEAR(info_num(info, "duration"), 1515, 0.001);
        CHECK_EQ(arr_str(info, "tags", 0), "タグ1");
        CHECK_EQ(arr_str(info, "tags", 1), "タグ2");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "800");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/vrsquare/low.m3u8");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "2500");
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/vrsquare/high.m3u8");
    }
    {
        auto info = extract_url("https://livr.jp/channel/H372648599", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "H372648599");
        CHECK_EQ(info_str(info, "title"), "AKB48＋チャンネル");
        CHECK_EQ(entry_count(info), 3u);
        CHECK_EQ(entry_str(info, 0, "url"), "https://livr.jp/contents/P470896661");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "VrSquare");
        CHECK_EQ(entry_str(info, 1, "url"), "https://livr.jp/contents/P589523973");
        CHECK_EQ(entry_str(info, 2, "url"), "https://livr.jp/contents/P316939908");
    }
    {
        auto info = extract_url("https://livr.jp/web-search?w=%23%E5%B0%8F%E6%A0%97%E6%9C%89%E4%BB%A5", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "#小栗有以");
        CHECK_EQ(entry_count(info), 1u);
        CHECK_EQ(entry_str(info, 0, "url"), "https://livr.jp/contents/P470896661");
    }
    {
        auto info = extract_url("https://livr.jp/category/C133936275", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "C133936275");
        CHECK_EQ(info_str(info, "title"), "そこ曲がったら、櫻坂？VR");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "url"), "https://livr.jp/contents/P470896661");
        CHECK_EQ(entry_str(info, 1, "url"), "https://livr.jp/contents/P589523973");
    }
    {
        auto info = extract_url("https://vtvgo.vn/kho-video/bep-vtv-vit-chao-rieng-so-24-888456.html", ctx);
        CHECK_EQ(info_str(info, "id"), "888456");
        CHECK_EQ(info_str(info, "title"), "Bếp VTV | Vịt chao riềng | Số 24");
        CHECK_EQ(info_str(info, "description"), "VTVGo description here");
        CHECK_EQ(info_str(info, "thumbnail"), "https://vtvgo-images.vtvdigital.vn/images/20230201/thumb.jpg");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "800");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/vtvgo/low.m3u8");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "2500");
    }
    {
        auto info = extract_url("https://vtv.vn/video/thoi-su-20h-vtv1-12-6-2024-680411.htm", ctx);
        CHECK_EQ(info_str(info, "id"), "680411");
        CHECK_EQ(info_str(info, "title"), "Thời sự 20h VTV1 - 12/6/2024 - Video đã phát trên VTV1 | VTV.VN");
        CHECK_EQ(info_str(info, "description"), "VTV description here");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn-images.vtv.vn/thumb.jpg");
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn-videos.vtv.vn/2024/06/12/video123/master.m3u8");
    }
    {
        auto info = extract_url("https://www.washingtonpost.com/video/c/video/480ba4ee-1ec7-11e6-82c2-a7dcb313287d", ctx);
        CHECK_EQ(info_str(info, "_type"), "url");
        CHECK_EQ(info_str(info, "id"), "480ba4ee-1ec7-11e6-82c2-a7dcb313287d");
        CHECK_EQ(info_str(info, "ie_key"), "ArcPublishing");
        CHECK_EQ(info_str(info, "url"), "arcpublishing:wapo:480ba4ee-1ec7-11e6-82c2-a7dcb313287d");
    }
    {
        auto info = extract_url("http://www.washingtonpost.com/sf/national/2014/03/22/sinkhole-of-bureaucracy/", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "sinkhole-of-bureaucracy");
        CHECK_EQ(info_str(info, "title"), "Sinkhole of bureaucracy");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "id"), "fc433c38-b146-11e3-b8b3-44b1d1cd4c1f");
        CHECK_EQ(entry_str(info, 0, "url"), "washingtonpost:fc433c38-b146-11e3-b8b3-44b1d1cd4c1f");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "WashingtonPost");
        CHECK_EQ(entry_str(info, 1, "id"), "41255e28-b14a-11e3-b8b3-44b1d1cd4c1f");
    }
    {
        auto info = extract_url("http://www.washingtonpost.com/blogs/wonkblog/wp/2014/12/31/one-airline-figured-out-how-to-make-sure-its-airplanes-never-disappear/", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "one-airline-figured-out-how-to-make-sure-its-airplanes-never-disappear");
        CHECK_EQ(info_str(info, "title"), "One airline figured out how to make sure its airplanes never disappear");
        CHECK_EQ(entry_count(info), 1u);
        CHECK_EQ(entry_str(info, 0, "id"), "0e4bb54c-9065-11e4-a66f-0ca5037a597d");
        CHECK_EQ(entry_str(info, 0, "url"), "washingtonpost:0e4bb54c-9065-11e4-a66f-0ca5037a597d");
    }

    {
        auto info = extract_url("wat:14010600", ctx);
        CHECK_EQ(info_str(info, "id"), "14010600");
        CHECK_EQ(info_str(info, "title"), "Burger Quiz - S03 EP21");
        CHECK_EQ(info_str(info, "thumbnail"), "https://photos.tf1.fr/1280/720/burger-quiz.jpg");
        CHECK_EQ(info_str(info, "upload_date"), "20230819");
        CHECK_NEAR(info_num(info, "duration"), 2312, 0.001);
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/wat/low.m3u8");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "hls-2500");
        CHECK_EQ(subs_count(info, "en"), 0u);
    }
    {
        auto info = extract_url("http://www.wat.tv/video/soupe-figues-l-orange-aux-epices-6z1uz_2hvf7_.html", ctx);
        CHECK_EQ(info_str(info, "id"), "11713067");
        CHECK_EQ(info_str(info, "title"), "Soupe de figues");
        CHECK_EQ(info_str(info, "upload_date"), "20140819");
        CHECK_NEAR(info_num(info, "duration"), 120, 0.001);
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "dash-v720");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://das-q1-ssl.tf1.fr/wat/manifest.mpd");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "dash-v360");
    }
    {
        auto info = extract_url("http://deviceids-medp.wdr.de/ondemand/155/1557833.js", ctx);
        CHECK_EQ(info_str(info, "id"), "mdb-1557833");
        CHECK_EQ(info_str(info, "title"), "Biathlon-Staffel verpasst Podest");
        CHECK_EQ(info_str(info, "alt_title"), "Sportschau");
        CHECK_EQ(info_str(info, "upload_date"), "20180112");
        CHECK(!info_bool(info, "is_live"));
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/wdr/low.m3u8");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "hls-2500");
        CHECK_EQ(fmt_str(info, 2, "url"), "https://cdn.example.com/wdr/video.mp4");
        CHECK_EQ(subs_count(info, "de"), 2u);
        CHECK_EQ(subs_url(info, "de", 0), "https://cdn.example.com/wdr/caption.xml");
        CHECK_EQ(subs_url(info, "de", 1), "https://cdn.example.com/wdr/subs.vtt");
    }
    {
        auto info = extract_url("http://www1.wdr.de/mediathek/video/sendungen/doku-am-freitag/video-geheimnis-aachener-dom-100.html", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "video-geheimnis-aachener-dom-100");
        CHECK_EQ(entry_count(info), 1u);
        CHECK_EQ(entry_str(info, 0, "url"), "https://deviceids-medp.wdr.de/ondemand/155/1557833.js");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "WDR");
    }
    {
        auto info = extract_url("http://www1.wdr.de/mediathek/video/sendungen/aktuelle-stunde/aktuelle-stunde-120.html", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "aktuelle-stunde-120");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "url"), "http://www1.wdr.de/mediathek/video/sendungen/aktuelle-stunde/aktuelle-stunde-121.html");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "WDRPage");
        CHECK_EQ(entry_str(info, 1, "url"), "http://www1.wdr.de/mediathek/video/sendungen/aktuelle-stunde/aktuelle-stunde-122.html");
    }
    {
        auto info = extract_url("http://www.wdrmaus.de/elefantenseite/#elefantenkino_wippe", ctx);
        CHECK_EQ(info_str(info, "_type"), "url");
        CHECK_EQ(info_str(info, "ie_key"), "WDR");
        CHECK_EQ(info_str(info, "url"), "https://deviceids-medp.wdr.de/ondemand/119/1198320.js");
    }
    {
        auto info = extract_url("http://bl.webcaster.pro/quote/start/free_c8cefd240aa593681c8d068cff59f407_hd/q393859/eb173f99dd5f558674dae55f4ba6806d/1480289104?sr%3D105%26fa%3D1%26type_id%3D18", ctx);
        CHECK_EQ(info_str(info, "id"), "c8cefd240aa593681c8d068cff59f407_hd");
        CHECK_EQ(info_str(info, "title"), "Сибирь - Нефтехимик. Лучшие моменты");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/webcaster.jpg");
        CHECK_EQ(fmt_count(info), 4u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/webcaster/low.m3u8");
        CHECK_NEAR(fmt_num(info, 0, "source_preference"), 1, 0.001);
        CHECK_EQ(fmt_str(info, 0, "format_note"), "720p");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "hls-2500");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "hls-noise-800");
        CHECK_NEAR(fmt_num(info, 2, "source_preference"), 0, 0.001);
        CHECK_EQ(fmt_str(info, 2, "format_note"), "noise 720p");
        CHECK_EQ(fmt_str(info, 3, "format_id"), "hls-noise-2500");
    }
    {
        auto info = extract_url("http://bl.webcaster.pro/feed/start/free_c8cefd240aa593681c8d068cff59f407_hd/q393859/eb173f99dd5f558674dae55f4ba6806d/1480289104", ctx);
        CHECK_EQ(info_str(info, "_type"), "url");
        CHECK_EQ(info_str(info, "ie_key"), "Webcaster");
        CHECK_EQ(info_str(info, "url"), "http://bl.webcaster.pro/quote/start/free_c8cefd240aa593681c8d068cff59f407_hd/q393859/eb173f99dd5f558674dae55f4ba6806d/1480289104");
    }
    {
        auto info = extract_url("http://www.webofstories.com/play/hans.bethe/71", ctx);
        CHECK_EQ(info_str(info, "id"), "4536");
        CHECK_EQ(info_str(info, "title"), "The temperature of the sun");
        CHECK_EQ(info_str(info, "description"), "Hans Bethe talks about calculating the temperature of the sun");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/wos.jpg");
        CHECK_NEAR(info_num(info, "duration"), 238, 0.001);
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "mp4_sd");
        CHECK_EQ(fmt_str(info, 0, "url"), "http://eu-mobile.webofstories.com/hans.bethe/hans-bethe-sun.mp4");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "rtmp_sd");
        CHECK_EQ(fmt_str(info, 1, "url"), "rtmp://eu-users.webofstories.com/cfx/st/");
        CHECK_EQ(fmt_str(info, 1, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 1, "play_path"), "mp4:hans.bethe/hans-bethe-sun.mp4");
    }
    {
        auto info = extract_url("http://www.webofstories.com/playAll/donald.knuth", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "donald.knuth");
        CHECK_EQ(info_str(info, "title"), "Donald Knuth (Scientist)");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "id"), "4536");
        CHECK_EQ(entry_str(info, 0, "url"), "http://www.webofstories.com/play/4536");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "WebOfStories");
        CHECK_EQ(entry_str(info, 1, "id"), "55908");
    }

    {
        auto info = extract_url("https://wevidi.net/watch/2th7UO5F4KV", ctx);
        CHECK_EQ(info_str(info, "id"), "2th7UO5F4KV");
        CHECK_EQ(info_str(info, "title"), "YouTube Alternative: WeVidi - customizable channels & more");
        CHECK_EQ(info_str(info, "description"), "WeVidi description here");
        CHECK_EQ(info_str(info, "uploader"), "eclecRC");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/wevidi-thumb.jpg");
        CHECK_NEAR(info_num(info, "duration"), 932.098, 0.001);
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "1");
        CHECK_NEAR(fmt_num(info, 0, "height"), 360, 0.001);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://www.wevidi.net/videoplayback/abc/def/ghi.mp4/1");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "2");
        CHECK_NEAR(fmt_num(info, 1, "height"), 720, 0.001);
        CHECK_EQ(fmt_str(info, 2, "format_id"), "2");
        CHECK_NEAR(fmt_num(info, 2, "height"), 1080, 0.001);
    }
    {
        auto info = extract_url("https://whowatch.tv/archives/73287032", ctx);
        CHECK_EQ(info_str(info, "id"), "73287032");
        CHECK_EQ(info_str(info, "title"), "森黒之 最後の放送");
        CHECK_EQ(info_str(info, "live_status"), "was_live");
        CHECK_NEAR(info_num(info, "duration"), 10802, 0.001);
        CHECK_NEAR(info_num(info, "view_count"), 1000, 0.001);
        CHECK_NEAR(info_num(info, "comment_count"), 42, 0.001);
        CHECK_NEAR(info_num(info, "like_count"), 500, 0.001);
        CHECK_EQ(info_str(info, "description"), "最後の見送り");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/whowatch-thumb.jpg");
        CHECK_NEAR(info_num(info, "timestamp"), 1780615257, 0.001);
        CHECK_EQ(info_str(info, "uploader"), "Yossan");
        CHECK_EQ(info_str(info, "uploader_id"), "ふ:yossan");
        CHECK_EQ(info_str(info, "uploader_url"), "https://whowatch.tv/profile/w:yossan");
        CHECK_EQ(arr_str(info, "categories", 0), "雑談");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "800");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/whowatch/low.m3u8");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "2500");
    }
    {
        auto info = extract_url("https://whowatch.tv/viewer/74386035", ctx);
        CHECK_EQ(info_str(info, "id"), "74386035");
        CHECK_EQ(info_str(info, "title"), "Live title");
        CHECK_EQ(info_str(info, "live_status"), "is_live");
        CHECK_NEAR(info_num(info, "concurrent_view_count"), 123, 0.001);
        CHECK_NEAR(info_num(info, "view_count"), 456, 0.001);
        CHECK_NEAR(info_num(info, "comment_count"), 10, 0.001);
        CHECK_NEAR(info_num(info, "like_count"), 7, 0.001);
        CHECK_EQ(info_str(info, "description"), "母業");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/whowatch-live.jpg");
        CHECK_NEAR(info_num(info, "timestamp"), 1784016434, 0.001);
        CHECK_EQ(info_str(info, "uploader"), "よるの⭐️ひかり");
        CHECK_EQ(info_str(info, "uploader_id"), "ふ:pikari");
        CHECK_EQ(info_str(info, "uploader_url"), "https://whowatch.tv/profile/w:pikari");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "800");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "2500");
    }
    {
        auto info = extract_url("https://commons.wikimedia.org/wiki/File:Die_Temperaturkurve_der_Erde_(ZDF,_Terra_X)_720p_HD_50FPS.webm", ctx);
        CHECK_EQ(info_str(info, "id"), "83227919");
        CHECK_EQ(info_str(info, "display_id"), "Die_Temperaturkurve_der_Erde_(ZDF,_Terra_X)_720p_HD_50FPS.webm");
        CHECK_EQ(info_str(info, "title"), "Die Temperaturkurve der Erde");
        CHECK_EQ(info_str(info, "description"), "Climate change, Temperature in history of Earth, Video of Terra X.");
        CHECK_EQ(info_str(info, "uploader"), "ZDF Terra X Redaktion");
        CHECK_NEAR(info_num(info, "duration"), 45.327, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1597827246, 0.001);
        CHECK_EQ(info_str(info, "license"), "Creative Commons Attribution 4.0");
        CHECK_EQ(arr_str(info, "categories", 0), "Climate change");
        CHECK_EQ(arr_str(info, "categories", 1), "Terra X");
        CHECK_EQ(arr_str(info, "categories", 2), "ZDF");
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "source");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://upload.wikimedia.org/wikipedia/commons/source.webm");
        CHECK_NEAR(fmt_num(info, 0, "quality"), 10, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "filesize"), 12345678, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "height"), 720, 0.001);
        CHECK_EQ(fmt_str(info, 1, "url"), "https://upload.wikimedia.org/wikipedia/commons/transcoded/720p.webm");
        CHECK_EQ(fmt_str(info, 1, "ext"), "webm");
        CHECK_EQ(fmt_str(info, 1, "vcodec"), "vp9");
        CHECK_EQ(fmt_str(info, 1, "acodec"), "opus");
        CHECK_NEAR(fmt_num(info, 1, "tbr"), 2500, 0.001);
        CHECK_EQ(fmt_str(info, 2, "url"), "https://upload.wikimedia.org/wikipedia/commons/transcoded/360p.webm");
        CHECK_NEAR(fmt_num(info, 2, "tbr"), 800, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "height"), 360, 0.001);
        CHECK_EQ(subs_count(info, "en"), 1u);
        CHECK_EQ(subs_url(info, "en", 0), "https://upload.wikimedia.org/wikipedia/commons/timedtext/en.vtt");
        CHECK_EQ(subs_count(info, "de"), 1u);
        CHECK_EQ(subs_url(info, "de", 0), "https://upload.wikimedia.org/wikipedia/commons/timedtext/de.srt");
    }
    {
        auto info = extract_url("https://platform.wim.tv/embed/?vod=db29fb32-bade-47b6-a3a6-cb69fe80267a", ctx);
        CHECK_EQ(info_str(info, "id"), "db29fb32-bade-47b6-a3a6-cb69fe80267a");
        CHECK_EQ(info_str(info, "title"), "AMA SUPERCROSS 2020 - R2 ST. LOUIS");
        CHECK_NEAR(info_num(info, "duration"), 6481, 0.001);
        CHECK_EQ(info_str(info, "thumbnail"), "https://thumb.wim.tv/thumbs/asset/thumbnail/thumb-uuid-1/720");
        CHECK(!info_bool(info, "is_live"));
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "800");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/wimtv/low.m3u8");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "2500");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "rtmp");
        CHECK_EQ(fmt_str(info, 2, "url"), "rtmp://cdn.example.com/wimtv/stream");
        CHECK_EQ(fmt_str(info, 2, "ext"), "flv");
        const Value* rtmp_live = fmt(info, 2).find("rtmp_live");
        CHECK(rtmp_live != nullptr && rtmp_live->is_bool() && !rtmp_live->as_bool());
    }

    return test_finish("test_extractors_group15");
}
