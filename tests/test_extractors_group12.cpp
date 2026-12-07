// Tests for src/extractors_group12.cpp (site extractors, group 12).
// The fetcher serves canned pages, so no real site is contacted.
// Fixtures are minimal pages containing exactly what each Python
// _real_extract reads (see yt-dlp-src/yt_dlp/extractor/*.py); expected
// values are from cpp/scripts/oracle_group12.py (fresh run).
// Fixture constants below are generated from oracle_group12.py, not
// hand-transcribed, so the C++ and Python oracles share one source.
#include "extractor_base.hpp"
#include "extractors_group12.hpp"

#include <functional>
#include <memory>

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

static const char* kSibnetPage = R"PAGE(<html><body><iframe src="//video.sibnet.ru/shell.php?videoid=1887072"></iframe></body></html>)PAGE";
static const char* kViouslyPage = R"PAGE(<html><body><div class="viously-player" id="F_xQzS2jwb3"></div></body></html>)PAGE";
static const char* kViouslyJson = R"PAGE(sxC7vTMeixB3BAnbuYe9iYQbHbVbRARxXf1yZAQyFUorFUdrFcVwGOV3BLCeifL8iAKyRAujifurBUFbEOVbZYRzX6CjoAMji75bHbVbRARxXf1yZYRzX6CjoAMji75yvYRxZNBnBOCduWCauYeribB3BUF6FPXnBOCjo70lZYL9ZNB3BOBxFUBzEPVzEPB5RUVtHcVtHcVtBbtyBfGauYRgi6C4BchysxCqXT8eBchyBf8ruY0xoxC0lW9=)PAGE";
static const char* kCamtasiaPage = R"PAGE(<html><head><meta name="DC.title" content="Fenn-AA_PA_Radar_Course_Lecture_1c_Final"/></head><body>
<script>fo.addVariable("csConfigFile", "config.xml");</script></body></html>)PAGE";
static const char* kCamtasiaXml = R"PAGE(<root><playlist><array><fileset><video1><uri>video1.flv</uri><duration>2235.90</duration></video1><pip><uri>video1_pip.flv</uri><duration>2235.93</duration></pip></fileset></array></playlist></root>)PAGE";
static const char* kElementorPage = R"PAGE(<html><body>
<div class="elementor-widget-video" data-settings="{&quot;youtube_url&quot;: &quot;https://www.youtube.com/watch?v=KgzuxwuQwM4&quot;}"></div>
<div class="elementor-widget-video-playlist" data-settings="{&quot;tabs&quot;: [{&quot;_id&quot;: &quot;tab1&quot;, &quot;title&quot;: &quot;Tab One&quot;, &quot;youtube_url&quot;: &quot;https://www.youtube.com/watch?v=AAAAAAAAAAA&quot;, &quot;vimeo_url&quot;: &quot;https://vimeo.com/123456789&quot;, &quot;hosted_url&quot;: {&quot;url&quot;: &quot;https://cdn.example.com/el-hosted.mp4&quot;}}]}"></div>
</body></html>)PAGE";
static const char* kIvideonPage = R"PAGE(<html><head><meta name="name" content="Meta Camera Name"/></head><body>
<script>var config = {"ivTvAppOptions": {"currentCameraInfo": {"camera_name": "Kassa 2024-01-02 03:04", "misc": {"description": "Cashier camera description"}}}};</script></body></html>)PAGE";
static const char* kSaitosanSid = R"PAGE(96:0{"sid":"S1abc"})PAGE";
static const char* kSaitosanOk = R"PAGE(42{"ok": true})PAGE";
static const char* kSaitosanData = R"PAGE(42{"url": "https://cdn.example.com/sai/av.m3u8", "name": "Test Saitosan", "broadcast_user": {"name": "Test Saitosan"}})PAGE";
static const char* kNetappDetail = R"PAGE({"sections": [{"type": "Player", "video": "1843620950167202073"}, {"type": "VideoDetail", "name": "Seamless storage for modern Kubernetes deployments", "description": "NetApp video description", "createdAt": "2025-09-18T10:00:00Z"}]})PAGE";
static const char* kNetappCollection = R"PAGE({"name": "Featured sessions", "items": [{"brightcoveVideoId": "111", "name": "Collection Video One", "description": "First video", "createdAt": "2025-09-18T10:00:00Z"}, {"brightcoveVideoId": "222", "name": "Collection Video Two", "description": "Second video", "createdAt": "2025-09-19T10:00:00Z"}]})PAGE";
static const char* kFunkerPage = R"PAGE(<html><body><iframe src="https://rumble.com/embed/v5pv5f"></iframe>
<div class="video-desc-paragraph"><p>Funker description here</p>About the Author</div></body></html>)PAGE";
static const char* kIslamPage = R"PAGE(<html><head>
<meta property="og:title" content="Omar - Young Omar"/>
<meta property="og:description" content="Islam description here"/>
<meta property="og:image" content="https://cdn.example.com/islam.jpg"/>
</head><body><div data-poster="https://cdn.example.com/islam-poster.jpg?x=1" data-token="tok123" data-expiry="9999999999" data-key="key123"></div></body></html>)PAGE";
static const char* kIslamStream = R"PAGE({"response": {"tokenization": {"url": "https://cdn.example.com/islam/token.json"}}})PAGE";
static const char* kIslamToken = R"PAGE({"Streams": {"Adaptive": "https://cdn.example.com/islam/index.m3u8"}})PAGE";
static const char* kKelbyPage = R"PAGE(<html><body><script>var x = {"playlist":"https:\/\/content.jwplatform.com\/feeds\/kelby.json"};</script></body></html>)PAGE";
static const char* kKelbyJson = R"PAGE({"title": "Mastering Selections in Photoshop", "description": "Kelby course description", "playlist": [{"mediaid": "MkiOnLqK", "title": "Trailer - Mastering Selections in Photoshop", "description": "Kelby trailer description", "image": "https://cdn.example.com/kelby.jpg", "pubdate": 1601568639, "duration": 90, "images": [{"src": "https://cdn.example.com/kelby-thumb.jpg", "width": 720}], "sources": [{"file": "https://cdn.example.com/kelby.m3u8", "type": "application/vnd.apple.mpegurl"}, {"file": "https://cdn.example.com/kelby-720.mp4", "type": "video/mp4", "label": "720p", "height": 720, "width": 1280}, {"file": "https://cdn.example.com/kelby-audio.mp4", "type": "audio/mp4", "label": "Audio"}], "tracks": [{"kind": "captions", "file": "https://cdn.example.com/kelby-en.vtt"}]}]})PAGE";
static const char* kMangomoloPage = R"PAGE(<html><body><form><input type="hidden" name="userid" value="168"/><input type="hidden" name="duration" value="300"/></form>
<script>var player = {file: "https://cdn.example.com/mango/playlist.m3u8"};</script></body></html>)PAGE";
static const char* kMangomoloEmbedPage = R"PAGE(<html><body><iframe src="https://player.mangomolo.com/v1/video?id=29431242&user_id=168"></iframe></body></html>)PAGE";
static const char* kPandaMeta = R"PAGE({"PlayList": {"hls": [{"url": "https://cdn.example.com/panda/index.m3u8"}]}, "media": {"title": "Panda Live Title", "startTime": "2024-01-02 03:04:05", "ivsThumbnail": "https://cdn.example.com/panda.jpg", "userNick": "PandaUser", "user": 1234, "likeCnt": 56}})PAGE";
static const char* kVidlyEmbed = R"PAGE(initCallback({"player": "vidlyplayer", "config": {"type": "video/mp4", "source": "https://cdn.example.com/vidly-sd.mp4", "source_hd": "https://cdn.example.com/vidly-hd.mp4"}}))PAGE";
static const char* kWhypPage = R"PAGE(<html><body><script id="__NUXT_DATA__" type="application/json">[{"pinia": 1}, {"track": 2, "user": 18}, {"data": 3}, {"18337": 4}, {"id": 5, "title": 6, "slug": 7, "description": 8, "duration": 9, "created_at": 10, "artwork_url": 11, "audio_url": 12, "audio_size": 13, "lossy_url": 14, "lossy_size": 15, "lossless_url": 16, "lossless_size": 17}, 18337, "Example Track", "example-track", "Whyp track description", 135.63, "2022-01-26T10:00:00Z", "https://cdn.example.com/whyp.jpg", "https://cdn.example.com/whyp-audio.flac", 12345, "https://cdn.example.com/whyp-lossy.mp3", 111, "https://cdn.example.com/whyp-lossless.flac", 222, {"data": 19}, {"1": 20}, {"username": 21, "id": 22}, "Brad", 1]</script></body></html>)PAGE";
static const char* kCanalToken = R"PAGE({"access": "eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9.eyJleHAiOiA5OTk5OTk5OTk5fQ.sig"})PAGE";
static const char* kCanalContent = R"PAGE({"name": "Lora del Rio (Sevilla)", "description": "Canal description here", "image": "https://cdn.example.com/canal.jpg", "duration": 123.4, "created_at": "2022-03-24T10:00:00Z", "tags": ["sevilla", "lora"]})PAGE";
static const char* kCanalResources = R"PAGE({"results": [{"media_url": "https://cdn.example.com/canal/index.m3u8"}, {"media_url": "https://cdn.example.com/canal-direct.mp4"}]})PAGE";
static const char* kCtsPage = R"PAGE(<html><head>
<meta name="description" content="CTS description here"/>
<meta name="title" content="CTS News Title"/>
<meta name="image" content="https://cdn.example.com/cts.jpg"/>
</head><body><form><input type="hidden" name="get_id" value="201501291578109"/></form>
<p>2015/01/29 12:00</p></body></html>)PAGE";
static const char* kCtsFeed = R"PAGE({"source_url": "https://cdn.example.com/cts.mp4"})PAGE";
static const char* kCtsYtPage = R"PAGE(<html><head><meta name="title" content="CTS YT Title"/></head><body>
<iframe src="https://www.youtube.com/embed/OVbfO7d0_hQ"></iframe></body></html>)PAGE";
static const char* kDailymailPage = R"PAGE(<html><body><div data-opts='{"title": "DM Title Here", "descr": "DM description here", "poster": "https://cdn.example.com/dm.jpg", "plugins": {"sources": {"url": "https://cdn.example.com/dm-sources.json"}}}'></div></body></html>)PAGE";
static const char* kDailymailSources = R"PAGE({"renditions": [{"url": "https://cdn.example.com/dm-720.mp4", "encodingRate": 2500, "videoContainer": "MP4", "frameWidth": 1280, "frameHeight": 720, "videoCodec": "h264"}, {"url": "https://cdn.example.com/dm-hls.m3u8", "encodingRate": 1000, "videoContainer": "M2TS", "frameWidth": 640, "frameHeight": 360, "videoCodec": "h264"}]})PAGE";
static const char* kInaPage = R"PAGE(<html><body><div asset-details-url="https://api.ina.fr/assets/I12055569"></div></body></html>)PAGE";
static const char* kInaApi = R"PAGE({"resourceUrl": "https://cdn.example.com/ina.mp4", "type": "video", "title": "Ina Title Here", "description": "Ina description here", "dateOfBroadcast": "2007-07-12", "duration": 123, "resourceThumbnail": "https://cdn.example.com/ina.jpg"})PAGE";
static const char* kListennotesPage = R"PAGE(<html><head>
<meta property="og:description" content="36:55 - ListenNotes OG description here"/>
<meta property="og:title" content="OG ListenNotes Title"/>
</head><body><h1>H1 ListenNotes Title</h1>
<script id="original-content" type="application/json">{"audio": "https://cdn.example.com/ln.mp3", "data-title": "Tim O'Reilly on noticing", "nlp_entities": [{"name": "Tim O'Reilly"}, {"name": "Ross Dawson"}], "channel_url": "https://www.listennotes.com/podcasts/amplifying-cognition-ross-dawson-ed84wITivxF/", "channel_short_uuid": "ed84wITivxF", "uuid": "e1312583fa7b4e24acfbb5131050be00"}</script>
<div id="episode-play-button-toolbar" data-image="https://cdn.example.com/ln.jpg" data-channel-title="Amplifying Cognition" data-episode-uuid="e1312583fa7b4e24acfbb5131050be00"></div>
<div class="ln-text-p"><p>ListenNotes description here</p></div>
</body></html>)PAGE";
static const char* kNozPage = R"PAGE(<html><head><meta property="og:description" content="Noz description here"/></head><body>
<script src="https://cdn.example.com/videojs_123.js"></script></body></html>)PAGE";
static const char* kNozEdge = R"PAGE(so.addVariable("config_url","http://example.com/x,https%3A%2F%2Fcdn.example.com%2Fnoz-config.xml");)PAGE";
static const char* kNozXml = R"PAGE(<root><title>Noz Title Here</title><article><thumbnail><url>https://cdn.example.com/noz.jpg</url></thumbnail><movie><file><duration>215</duration><qualities><qual><name>HD</name><id>1</id><height>720</height><width>1280</width><bitrate>2500000</bitrate><html_urls><video_url format="video/mp4">https://cdn.example.com/noz-720.mp4</video_url></html_urls></qual><qual><name>SD</name><id>2</id><height>360</height><width>640</width><bitrate>800000</bitrate><html_urls><video_url format="application/vnd.apple.mpegurl">https://cdn.example.com/noz.m3u8</video_url></html_urls></qual></qualities></file></movie></article></root>)PAGE";
static const char* kTele13Page = R"PAGE(<html><head><meta name="description" content="Tele13 description here"/></head><body>
<script>jwplayer('player-vivo').setup({sources: [{file: "https://cdn.example.com/t13-sd.mp4", label: "SD"}, {file: "https://cdn.example.com/t13.m3u8", label: "HD"}], title: "Tele13 Title Here", image: "https://cdn.example.com/t13.jpg"})</script></body></html>)PAGE";
static const char* kCamfmShowPage = R"PAGE(<html><body><h1>Soul Mining</h1>
<img class="thumb-expand" src="/images/soul.jpg"/>
<div class="small-12 medium-8 cell"><p>CamFM show description here</p></div>
<a href="javascript:popup('/player/43336', 'listen')">Listen 1</a>
<a href="javascript:popup('/player/43337', 'listen')">Listen 2</a>
</body></html>)PAGE";
static const char* kCamfmEpPage = R"PAGE(<html><body>
<audio src="https://audio.camfm.co.uk/ep43336.mp3" type="audio/mpeg"></audio>
<div class="caption">AITAA: Am I the Agony Aunt?<span class="x"><i>y</i></span></div>
<div class="card-section"><b>Show</b><br/>Episode description here &gt;Aired at 19:00 Tue 16/05/2023&lt; <span class="label">Entertainment</span></div>
<div class="cover-art" style="background-image:url('https://cdn.example.com/camfm.jpg')"></div>
</body></html>)PAGE";
static const char* kPolsatPreplay = R"PAGE({"result": {"mediaItem": {"displayInfo": {"title": "Polsat Title Here", "ageGroup": "12"}, "playback": {"mediaSources": [{"id": "src1", "quality": "720p"}]}}}})PAGE";
static const char* kPolsatDrm = R"PAGE({"result": {"url": "https://cdn.example.com/polsat-720.mp4"}})PAGE";
static const char* kSport5Page = R"PAGE(<html><body><script>var x = "clipId=abc-123";</script></body></html>)PAGE";
static const char* kSport5Xml = R"PAGE(<root><Title>Sport5 Title Here</Title><Description>Sport5 description here</Description><Duration>228</Duration><PosterLinks><PosterIMG width="640" height="360">https://cdn.example.com/sport5.jpg</PosterIMG></PosterLinks><Categories><Category name="Sports"/><Category name="Football"/></Categories><PlaybackLinks><FileURL bitrate="2500" width="1280" height="720">https://cdn.example.com/sport5-720.mp4</FileURL></PlaybackLinks></root>)PAGE";
static const char* kLnkApi = R"PAGE({"videoInfo": {"videoUrl": "https://cdn.example.com/lnk/index.m3u8", "videoFairplayUrl": null, "drm": false, "title": "LNK Title Here", "description": "LNK description here", "viewsCount": 1234, "duration": 233, "airDate": "2019-11-23", "posterImage": "poster.jpg", "episodeNumber": 13431, "programTitle": "Naujausi ziniu reportazai"}})PAGE";
static const char* kCrackedPage = R"PAGE(<html><head>
<meta property="og:title" content="Cracked Title Here"/>
<meta name="description" content="Cracked description here"/>
</head><body><script>var CK_vidSrc = "https://cdn.example.com/cracked_1280X720.mp4";</script>
<script type="application/ld+json">{"date": "2014-07-10T00:00:00-04:00"}</script>
<span class="views" id="viewCounts">1,234 Views</span><span id="commentCounts">56</span></body></html>)PAGE";
static const char* kCrackedYtPage = R"PAGE(<html><head><meta property="og:title" content="Cracked YT Title"/></head><body>
<iframe src="https://www.youtube.com/embed/EjI00A3rZD0"></iframe></body></html>)PAGE";
static const char* kHrfPage = R"PAGE(<html><head>
<meta property="og:title" content="HRF Title Here"/>
<meta name="description" content="HRF description here"/>
</head><body><time datetime="2020-08-26T10:00:00">26.08.2020</time>
<div data-hr-mediaplayer-loader='{"mediaCollection": {"streams": [{"media": [{"dummy": 1}, {"maxHResolutionPx": 720, "url": "https://cdn.example.com/hrf-720x480-25p-1000kbit.mp4"}, {"maxHResolutionPx": 1080, "url": "https://cdn.example.com/hrf-1080x720-25p-2500kbit.mp4"}]} ], "subTitles": [{"sources": [{"url": "https://cdn.example.com/hrf-de.vtt"}]}]}, "playerConfig": {"pluginData": {"trackingAti@all": {"richMedia": {"duration": 1654}}}}}'></div>
<script>var t = {"thumbnailUrl": "https://cdn.example.com/hrf.jpg"};</script></body></html>)PAGE";
static const char* kFazPage = R"PAGE(<html><head>
<meta property="og:title" content="FAZ Title Here"/>
<meta property="og:description" content="FAZ description here"/>
</head><body><div data-videojs-media='&lt;root&gt;&lt;ENCODINGS&gt;&lt;LOW&gt;&lt;FILENAME&gt;https://cdn.example.com/faz-low_640x360_500.mp4&lt;/FILENAME&gt;&lt;AVERAGEBITRATE&gt;500&lt;/AVERAGEBITRATE&gt;&lt;CODEC&gt;h264&lt;/CODEC&gt;&lt;/LOW&gt;&lt;HIGH&gt;&lt;FILENAME&gt;https://cdn.example.com/faz-high_1280x720_1500.mp4&lt;/FILENAME&gt;&lt;AVERAGEBITRATE&gt;1500&lt;/AVERAGEBITRATE&gt;&lt;CODEC&gt;h264&lt;/CODEC&gt;&lt;/HIGH&gt;&lt;/ENCODINGS&gt;&lt;STILL&gt;&lt;STILL_BIG&gt;https://cdn.example.com/faz.jpg&lt;/STILL_BIG&gt;&lt;/STILL&gt;&lt;DURATION&gt;123&lt;/DURATION&gt;&lt;/root&gt;'></div></body></html>)PAGE";
static const char* kMbnPage = R"PAGE(<html><body><script>var u = "https://www.mbn.co.kr/player/?content_cls_cd=20&content_id=1276155";</script></body></html>)PAGE";
static const char* kMbnApi = R"PAGE({"movie_list": [{"url": "https://cdn.example.com/mbn/playlist_pd1.m3u8"}], "movie_title": "MBN Title Here", "play_sec": 3891, "bcast_date": "2021.07.03", "movie_start_Img": "https://cdn.example.com/mbn.jpg", "prog_nm": "MBN Series Name", "ad_contentnumber": 19})PAGE";
static const char* kParlerApi = R"PAGE({"data": {"title": "Parler Title Here", "video": {"videoSrc": "https://cdn.example.com/parler.mp4", "thumbnailUrl": "https://cdn.example.com/parler.jpg"}, "body": "<p>Parler description here</p>", "date_created": "2022-08-06T10:00:00Z", "user": {"name": "Tulsi Gabbard", "username": "TulsiGabbard"}, "views": 100, "total_comments": 5, "echos": 2}})PAGE";
static const char* kParlerLinkApi = R"PAGE({"data": {"link": "https://www.youtube.com/watch?v=r5vkSaz8PxQ"}})PAGE";
static const char* kLumniPage = R"PAGE(<html><body><div data-factoryid="d2b9a4e5-a526-495b-866c-ab72737e3645"></div></body></html>)PAGE";
static const char* kHuffpostApi = R"PAGE({"data": {"title": "HuffPost Title Here", "running_time": "25:49", "schedule": {"starts_at": "2014-01-24T10:00:00Z"}, "description": "HuffPost description here", "images": {"small": "https://cdn.example.com/hp-320x180.jpg", "large": "https://cdn.example.com/hp-640x360.jpg", "bad": "https://cdn.example.com/hp.jpg"}, "sources": {"live": {"hls": "https://cdn.example.com/hp/index.m3u8", "mp4": "https://cdn.example.com/hp.mp4"}, "live_again": {}}}})PAGE";
static const char* kRtvsPage = R"PAGE(<html><body><iframe id="player_rtvs_63118" src="https://www.stvr.sk/embed/63118"></iframe></body></html>)PAGE";
static const char* kRtvsIframe = R"PAGE(<html><body><script>var url = "//www.stvr.sk/json/63118?" + ruurl;</script></body></html>)PAGE";
static const char* kRtvsJson = R"PAGE({"playlist": [{"title": "RTVS Title Here", "description": "RTVS description here", "length": "1:23:06", "image": "https://cdn.example.com/rtvs.jpg", "datetime_create": "2015-04-09T10:00:00Z", "sources": [{"type": "application/x-mpegURL", "src": "https://cdn.example.com/rtvs/index.m3u8"}]}]})PAGE";
static const char* kStvPage = R"PAGE(<html><body><script id="__NEXT_DATA__" type="application/json">{"props": {"initialReduxState": {"playerApiCache": {"/episodes/4125": {"results": {"video": {"id": 5333973339001, "length": 123456}, "summary": "STV description here", "views": 42, "programme": {"name": "Programme Name", "shortName": "Prog"}, "_subtitles": {"webvtt": "https://cdn.example.com/stv-en.vtt"}}}}}, "pageProps": {}}}</script></body></html>)PAGE";

static const std::map<std::string, std::string> kPages = {
    {"https://example.com/sibnet-page", kSibnetPage},
    {"https://example.com/viously-page", kViouslyPage},
    {"https://example.com/camtasia-page", kCamtasiaPage},
    {"https://example.com/config.xml", kCamtasiaXml},
    {"https://example.com/elementor-page", kElementorPage},
    {"https://www.ivideon.com/tv/camera/100-916ca13b5c4ad9f564266424a026386d/0/", kIvideonPage},
    {"https://funker530.com/video/azov-patrol-caught-in-open-under-automatic-grenade-launcher-fire/", kFunkerPage},
    {"https://watch.islamchannel.tv/watch/38604310", kIslamPage},
    {"https://members.kelbyone.com/course/glyn-dewis-mastering-selections/", kKelbyPage},
    {"https://example.com/mangomolo-embed", kMangomoloEmbedPage},
    {"https://www.whyp.it/tracks/18337/home-page-example-track-b4kq7", kWhypPage},
    {"http://news.cts.com.tw/cts/international/201501/201501291578109.html", kCtsPage},
    {"http://news.cts.com.tw/cts/money/201501/201501291578003.html", kCtsYtPage},
    {"http://www.dailymail.co.uk/video/tvshowbiz/video-1295863/test.html", kDailymailPage},
    {"https://www.ina.fr/video/I12055569/francois-hollande-je-crois-que-c-est-clair-video.html", kInaPage},
    {"https://www.listennotes.com/podcasts/thriving-on-overload/tim-oreilly-on-noticing-KrDgvNb_u1n/", kListennotesPage},
    {"http://www.noz.de/video/25151/32-test", kNozPage},
    {"https://cdn.example.com/videojs_123.js", kNozEdge},
    {"http://www.t13.cl/videos/actualidad/el-circulo-de-hierro-de-michelle-bachelet-en-su-regreso-a-la-moneda", kTele13Page},
    {"https://camfm.co.uk/shows/soul-mining/", kCamfmShowPage},
    {"https://camfm.co.uk/player/43336", kCamfmEpPage},
    {"https://www.cracked.com/video_19070_if-animal-actors-got-e21-true-hollywood-stories.html", kCrackedPage},
    {"https://www.cracked.com/video_19006_4-plot-holes-you-didnt-notice-in-your-favorite-movies.html", kCrackedYtPage},
    {"https://www.hessenschau.de/tv-sendung/hessenschau-vom-26082020,video-130546.html", kHrfPage},
    {"http://www.faz.net/multimedia/videos/stockholm-chemie-nobelpreis-fuer-drei-amerikanische-forscher-12610585.html", kFazPage},
    {"https://www.mbn.co.kr/vod/programContents/previewlist/861/5433/1276155", kMbnPage},
    {"https://www.lumni.fr/video/l-homme-et-son-environnement-dans-la-revolution-industrielle", kLumniPage},
    {"https://www.stvr.sk/televizia/archiv/8249/63118", kRtvsPage},
    {"https://www.stvr.sk/embed/63118", kRtvsIframe},
    {"https://player.stv.tv/episode/4125/jennifer-saunders-memory-lane", kStvPage},
};

static bool starts_with(const std::string& s, const std::string& p) {
    return s.rfind(p, 0) == 0;
}

static ExtractContext ctx_for() {
    auto sai_count = std::make_shared<int>(0);
    WebpageFetcher fetch = [sai_count](const FetchRequest& req) -> std::optional<FetchResult> {
        if (starts_with(req.url, "http://hankachi.saitosan-api.net:8002/socket.io/")) {
            if (req.url.find("sid=") == std::string::npos)
                return FetchResult{kSaitosanSid, req.url};
            int n = ++(*sai_count);
            if (n == 3) return FetchResult{kSaitosanOk, req.url};
            if (n == 5) return FetchResult{kSaitosanData, req.url};
            return FetchResult{"", req.url};
        }
        if (starts_with(req.url, "https://www.viously.com/export/json/"))
            return FetchResult{kViouslyJson, req.url};
        if (starts_with(req.url, "https://api.media.netapp.com/client/detail/"))
            return FetchResult{kNetappDetail, req.url};
        if (starts_with(req.url, "https://api.media.netapp.com/client/collection/"))
            return FetchResult{kNetappCollection, req.url};
        if (starts_with(req.url, "https://v2-streams-elb.simplestreamcdn.com/api/show/stream/"))
            return FetchResult{kIslamStream, req.url};
        if (starts_with(req.url, "https://cdn.example.com/islam/token.json"))
            return FetchResult{kIslamToken, req.url};
        if (starts_with(req.url, "https://content.jwplatform.com/feeds/kelby.json"))
            return FetchResult{kKelbyJson, req.url};
        if (starts_with(req.url, "https://api.pandalive.co.kr/v1/live/play"))
            return FetchResult{kPandaMeta, req.url};
        if (starts_with(req.url, "https://vid.ly/2i3o9j/embed"))
            return FetchResult{kVidlyEmbed, req.url};
        if (starts_with(req.url, "https://api-rtva.interactvty.com/jwt/token/"))
            return FetchResult{kCanalToken, req.url};
        if (starts_with(req.url, "https://api-rtva.interactvty.com/api/2.0/contents/content/"))
            return FetchResult{kCanalContent, req.url};
        if (starts_with(req.url, "https://api-rtva.interactvty.com/api/2.0/contents/content_resources/"))
            return FetchResult{kCanalResources, req.url};
        if (starts_with(req.url, "http://news.cts.com.tw/action/test_mp4feed.php"))
            return FetchResult{kCtsFeed, req.url};
        if (starts_with(req.url, "https://cdn.example.com/dm-sources.json"))
            return FetchResult{kDailymailSources, req.url};
        if (starts_with(req.url, "https://api.ina.fr/assets/I12055569.json"))
            return FetchResult{kInaApi, req.url};
        if (starts_with(req.url, "https://cdn.example.com/noz-config.xml"))
            return FetchResult{kNozXml, req.url};
        if (starts_with(req.url, "https://b2c-mobile.redefine.pl/rpc/navigation/"))
            return FetchResult{kPolsatPreplay, req.url};
        if (starts_with(req.url, "https://b2c-mobile.redefine.pl/rpc/drm/"))
            return FetchResult{kPolsatDrm, req.url};
        if (starts_with(req.url, "http://sport5-metadata-rr-d.nsacdn.com/vod/vod/abc-123/HDS/metadata.xml"))
            return FetchResult{kSport5Xml, req.url};
        if (starts_with(req.url, "https://lnk.lt/api/video/video-config/"))
            return FetchResult{kLnkApi, req.url};
        if (starts_with(req.url, "http://embed.live.huffingtonpost.com/api/segments/"))
            return FetchResult{kHuffpostApi, req.url};
        if (starts_with(req.url, "https://www.stvr.sk/json/63118"))
            return FetchResult{kRtvsJson, req.url};
        if (starts_with(req.url, "https://www.mbn.co.kr/player/mbnVodPlayer_2020.mbn"))
            return FetchResult{kMbnApi, req.url};
        if (starts_with(req.url, "https://api.parler.com/v0/public/parleys/df79fdba-07cc-48fe-b085-3293897520d7"))
            return FetchResult{kParlerApi, req.url};
        if (starts_with(req.url, "https://api.parler.com/v0/public/parleys/aaaaaaaa-1111-2222-3333-444444444444"))
            return FetchResult{kParlerLinkApi, req.url};
        if (starts_with(req.url, "https://player.mangomolo.com/v1/"))
            return FetchResult{kMangomoloPage, req.url};
        if (starts_with(req.url, "http://vod.sport5.co.il/"))
            return FetchResult{kSport5Page, req.url};
        if (starts_with(req.url, "https://www.mbn.co.kr/player/mbnStreamAuth_new_vod.mbn"))
            return FetchResult{"https://cdn.example.com/mbn/manifest.m3u8", req.url};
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

static std::string arr_str(const Value& info, const char* key, size_t i) {
    const Value* v = info.find(key);
    if (!v || !v->is_array() || v->as_array().size() <= i) return "";
    const Value& e = v->as_array()[i];
    return e.is_string() ? e.as_string() : "";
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

static bool info_is_null(const Value& info, const char* key) {
    const Value* v = info.find(key);
    return v == nullptr || v->is_null();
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

static std::string thumb_url(const Value& info, size_t i) {
    const Value* v = info.find("thumbnails");
    if (!v || !v->is_array() || v->as_array().size() <= i) return "";
    const Value* u = v->as_array()[i].find("url");
    return u && u->is_string() ? u->as_string() : "";
}

int main() {
    auto ctx = ctx_for();
    // sibnet (embed-only hook).
    {
        auto res = sibnet_extract_from_webpage(ctx, "https://example.com/sibnet-page", kSibnetPage);
        CHECK_EQ(res.size(), 1u);
        CHECK_EQ(res[0].get_string("_type"), "url");
        CHECK_EQ(res[0].get_string("url"), "https://video.sibnet.ru/shell.php?videoid=1887072");
    }
    // viously (embed-only hook).
    {
        auto res = viously_extract_from_webpage(ctx, "https://example.com/viously-page", kViouslyPage);
        CHECK_EQ(res.size(), 1u);
        CHECK_EQ(res[0].get_string("id"), "F_xQzS2jwb3");
        CHECK_EQ(res[0].get_string("title"), "Turbo du 07/09/2014 : Renault Twingo 3");
        CHECK_EQ(res[0].get_string("description"), "Turbo description here");
        CHECK_EQ(info_num(res[0], "duration"), 3716);
        CHECK_EQ(info_num(res[0], "timestamp"), 1679961600);
        CHECK_EQ(arr_str(res[0], "categories", 0), "motors");
        CHECK_EQ(fmt_count(res[0]), 2u);
        CHECK_EQ(fmt(res[0], 0).get_string("format_id"), "800");
        CHECK_EQ(fmt(res[0], 0).get_string("url"), "https://www.viously.com/video/hls/F_xQzS2jwb3/low.m3u8");
        CHECK_EQ(info_num(fmt(res[0], 0), "height"), 360);
        CHECK_EQ(fmt(res[0], 1).get_string("format_id"), "2500");
        CHECK_EQ(info_num(fmt(res[0], 1), "height"), 720);
    }
    // camtasia (embed-only hook; Python itself errors here on 3.12
    // because upstream uses the removed Element.getchildren()).
    {
        auto res = camtasia_extract_from_webpage(ctx, "https://example.com/camtasia-page", kCamtasiaPage);
        CHECK_EQ(res.size(), 1u);
        CHECK_EQ(res[0].get_string("_type"), "playlist");
        CHECK_EQ(res[0].get_string("title"), "Fenn-AA_PA_Radar_Course_Lecture_1c_Final");
        CHECK_EQ(entry_count(res[0]), 2u);
        CHECK_EQ(entry(res[0], 0).get_string("id"), "video1");
        CHECK_EQ(entry(res[0], 0).get_string("title"), "Fenn-AA_PA_Radar_Course_Lecture_1c_Final - video1");
        CHECK_EQ(entry(res[0], 0).get_string("url"), "https://example.com/video1.flv");
        CHECK_EQ(info_num(entry(res[0], 0), "duration"), 2235.9);
        CHECK_EQ(entry(res[0], 1).get_string("id"), "video1_pip");
        CHECK_EQ(entry(res[0], 1).get_string("title"), "Fenn-AA_PA_Radar_Course_Lecture_1c_Final - pip");
        CHECK_EQ(entry(res[0], 1).get_string("url"), "https://example.com/video1_pip.flv");
        CHECK_EQ(info_num(entry(res[0], 1), "duration"), 2235.93);
    }
    // elementor (embed-only hook).
    {
        auto res = elementor_extract_from_webpage(ctx, "https://example.com/elementor-page", kElementorPage);
        CHECK_EQ(res.size(), 4u);
        CHECK_EQ(res[0].get_string("ie_key"), "Youtube");
        CHECK_EQ(res[0].get_string("url"), "https://www.youtube.com/watch?v=KgzuxwuQwM4");
        CHECK_EQ(res[1].get_string("ie_key"), "Youtube");
        CHECK_EQ(res[1].get_string("url"), "https://www.youtube.com/watch?v=AAAAAAAAAAA");
        CHECK_EQ(res[2].get_string("ie_key"), "Vimeo");
        CHECK_EQ(res[2].get_string("url"), "https://vimeo.com/123456789");
        CHECK_EQ(res[3].get_string("id"), "tab1");
        CHECK_EQ(res[3].get_string("title"), "Tab One");
        CHECK_EQ(res[3].get_string("url"), "https://cdn.example.com/el-hosted.mp4");
    }
    // ivideon.
    {
        auto info = extract_url("https://www.ivideon.com/tv/camera/100-916ca13b5c4ad9f564266424a026386d/0/", ctx);
        CHECK_EQ(info.get_string("id"), "100-916ca13b5c4ad9f564266424a026386d");
        CHECK_EQ(info.get_string("title"), "Kassa 2024-01-02 03:04");
        CHECK_EQ(info.get_string("description"), "Cashier camera description");
        CHECK(info.find("is_live") && info.find("is_live")->as_bool());
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "low");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://streaming.ivideon.com/flv/live?server=100-916ca13b5c4ad9f564266424a026386d&camera=0&sessionId=demo&q=0");
        CHECK_EQ(info_num(fmt(info, 0), "quality"), 0);
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "mid");
        CHECK_EQ(info_num(fmt(info, 1), "quality"), 1);
        CHECK_EQ(fmt(info, 2).get_string("format_id"), "hi");
        CHECK_EQ(info_num(fmt(info, 2), "quality"), 2);
    }
    // saitosan.
    {
        auto info = extract_url("http://www.saitosan.net/bview.html?id=10031846", ctx);
        CHECK_EQ(info.get_string("id"), "10031846");
        CHECK_EQ(info.get_string("title"), "Test Saitosan");
        CHECK_EQ(info.get_string("uploader"), "Test Saitosan");
        CHECK(info.find("is_live") && info.find("is_live")->as_bool());
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/sai/thumb");
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "");
        CHECK_EQ(fmt(info, 0).get_string("ext"), "mp4");
        CHECK_EQ(fmt(info, 0).get_string("protocol"), "m3u8_native");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/sai/av.m3u8");
    }
    // netapp_video.
    {
        auto info = extract_url("https://media.netapp.com/video-detail/da25fc01-82ad-5284-95bc-26920200a222/seamless-storage-for-modern-kubernetes-deployments", ctx);
        CHECK_EQ(info.get_string("_type"), "url_transparent");
        CHECK_EQ(info.get_string("ie_key"), "BrightcoveNew");
        CHECK_EQ(info.get_string("id"), "1843620950167202073");
        CHECK_EQ(info.get_string("title"), "Seamless storage for modern Kubernetes deployments");
        CHECK_EQ(info.get_string("description"), "NetApp video description");
        CHECK_EQ(info_num(info, "timestamp"), 1758189600);
        CHECK_EQ(info.get_string("url"), "https://players.brightcove.net/6255154784001/default_default/index.html?videoId=1843620950167202073");
    }
    // netapp_collection.
    {
        auto info = extract_url("https://media.netapp.com/collection/9820e190-f2a6-47ac-9c0a-98e5e64234a4", ctx);
        CHECK_EQ(info.get_string("_type"), "playlist");
        CHECK_EQ(info.get_string("id"), "9820e190-f2a6-47ac-9c0a-98e5e64234a4");
        CHECK_EQ(info.get_string("title"), "Featured sessions");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry(info, 0).get_string("ie_key"), "BrightcoveNew");
        CHECK_EQ(entry(info, 0).get_string("id"), "111");
        CHECK_EQ(entry(info, 0).get_string("title"), "Collection Video One");
        CHECK_EQ(entry(info, 0).get_string("description"), "First video");
        CHECK_EQ(info_num(entry(info, 0), "timestamp"), 1758189600);
        CHECK_EQ(entry(info, 1).get_string("id"), "222");
        CHECK_EQ(entry(info, 1).get_string("title"), "Collection Video Two");
        CHECK_EQ(info_num(entry(info, 1), "timestamp"), 1758276000);
    }
    // funker530.
    {
        auto info = extract_url("https://funker530.com/video/azov-patrol-caught-in-open-under-automatic-grenade-launcher-fire/", ctx);
        CHECK_EQ(info.get_string("_type"), "url_transparent");
        CHECK_EQ(info.get_string("ie_key"), "RumbleEmbed");
        CHECK_EQ(info.get_string("url"), "https://rumble.com/embed/v5pv5f");
        CHECK_EQ(info.get_string("description"), "Funker description here");
    }
    // islamchannel.
    {
        auto info = extract_url("https://watch.islamchannel.tv/watch/38604310", ctx);
        CHECK_EQ(info.get_string("id"), "38604310");
        CHECK_EQ(info.get_string("title"), "Omar - Young Omar");
        CHECK_EQ(info.get_string("description"), "Islam description here");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "800");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/islam/low.m3u8");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "2500");
        CHECK_EQ(fmt(info, 1).get_string("url"), "https://cdn.example.com/islam/high.m3u8");
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/islam-poster.jpg");
        CHECK_EQ(info_num(info.find("thumbnails")->as_array()[0], "preference"), 2);
        CHECK_EQ(thumb_url(info, 1), "https://cdn.example.com/islam-poster.jpg?x=1");
        CHECK_EQ(info_num(info.find("thumbnails")->as_array()[1], "preference"), 1);
        CHECK(info.find("subtitles") && info.find("subtitles")->is_object() &&
              info.find("subtitles")->as_object().empty());
    }
    // kelbyone.
    {
        auto info = extract_url("https://members.kelbyone.com/course/glyn-dewis-mastering-selections/", ctx);
        CHECK_EQ(info.get_string("_type"), "playlist");
        CHECK_EQ(info.get_string("id"), "glyn-dewis-mastering-selections");
        CHECK_EQ(info.get_string("title"), "Mastering Selections in Photoshop");
        CHECK_EQ(info.get_string("description"), "Kelby course description");
        CHECK_EQ(entry_count(info), 1u);
        const Value& e0 = entry(info, 0);
        CHECK_EQ(e0.get_string("id"), "MkiOnLqK");
        CHECK_EQ(e0.get_string("title"), "Trailer - Mastering Selections in Photoshop");
        CHECK_EQ(e0.get_string("description"), "Kelby trailer description");
        CHECK_EQ(info_num(e0, "duration"), 90);
        CHECK_EQ(info_num(e0, "timestamp"), 1601568639);
        CHECK_EQ(e0.get_string("thumbnail"), "https://cdn.example.com/kelby.jpg");
        CHECK_EQ(fmt_count(e0), 3u);
        CHECK_EQ(fmt(e0, 0).get_string("format_id"), "");
        CHECK(info_is_null(fmt(e0, 0), "ext"));
        CHECK_EQ(fmt(e0, 0).get_string("url"), "https://cdn.example.com/kelby.m3u8");
        CHECK_EQ(fmt(e0, 1).get_string("format_id"), "720p");
        CHECK_EQ(info_num(fmt(e0, 1), "width"), 1280);
        CHECK_EQ(info_num(fmt(e0, 1), "height"), 720);
        CHECK_EQ(fmt(e0, 1).get_string("url"), "https://cdn.example.com/kelby-720.mp4");
        CHECK_EQ(fmt(e0, 2).get_string("format_id"), "Audio");
        CHECK_EQ(fmt(e0, 2).get_string("vcodec"), "none");
        CHECK_EQ(subs_count(e0, "en"), 1u);
        CHECK_EQ(subs_lang(e0, "en")->as_array()[0].get_string("url"), "https://cdn.example.com/kelby-en.vtt");
        CHECK_EQ(thumb_url(e0, 0), "https://cdn.example.com/kelby-thumb.jpg");
        CHECK_EQ(info_num(e0.find("thumbnails")->as_array()[0], "width"), 720);
    }
    // mangomolo_video.
    {
        auto info = extract_url("https://player.mangomolo.com/v1/video?id=29431242&user_id=168&signature=x", ctx);
        CHECK_EQ(info.get_string("id"), "29431242");
        CHECK_EQ(info.get_string("title"), "29431242");
        CHECK_EQ(info_num(info, "duration"), 300);
        CHECK_EQ(info.get_string("uploader_id"), "168");
        CHECK(info.find("is_live") && !info.find("is_live")->as_bool());
        CHECK_EQ(fmt_count(info), 4u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hls");
        CHECK_EQ(fmt(info, 0).get_string("protocol"), "m3u8_native");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/mango/playlist.m3u8");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "dash-v720");
        CHECK_EQ(fmt(info, 2).get_string("format_id"), "dash-v360");
        CHECK_EQ(fmt(info, 3).get_string("format_id"), "rtmp");
        CHECK_EQ(fmt(info, 3).get_string("protocol"), "rtmp");
        CHECK_EQ(fmt(info, 3).get_string("url"), "rtmp://cdn.example.com/mango");
    }
    // mangomolo_live.
    {
        auto info = extract_url("https://player.mangomolo.com/v1/live?channelid=MTIzNDU%3D", ctx);
        CHECK_EQ(info.get_string("id"), "12345");
        CHECK_EQ(info.get_string("title"), "12345");
        CHECK_EQ(info_num(info, "duration"), 300);
        CHECK_EQ(info.get_string("uploader_id"), "168");
        CHECK(info.find("is_live") && info.find("is_live")->as_bool());
        CHECK_EQ(fmt_count(info), 4u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hls");
        CHECK_EQ(fmt(info, 0).get_string("protocol"), "m3u8");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/mango/playlist.m3u8");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "dash-v720");
        CHECK_EQ(fmt(info, 2).get_string("format_id"), "dash-v360");
        CHECK_EQ(fmt(info, 3).get_string("format_id"), "rtmp");
    }
    // mangomolo embed (embed-only hook).
    {
        auto res = mangomolo_extract_from_webpage(ctx, "https://example.com/mangomolo-embed",
                                                  kMangomoloEmbedPage, "video", false);
        CHECK_EQ(res.size(), 1u);
        CHECK_EQ(res[0].get_string("_type"), "url_transparent");
        CHECK_EQ(res[0].get_string("id"), "29431242");
        CHECK_EQ(res[0].get_string("ie_key"), "MangomoloVideo");
        CHECK_EQ(res[0].get_string("uploader"), "example.com");
        CHECK_EQ(res[0].get_string("url"), "https://player.mangomolo.com/v1/video?id=29431242&user_id=168");
    }
    // pandatv.
    {
        auto info = extract_url("https://www.pandalive.co.kr/play/bebenim", ctx);
        CHECK_EQ(info.get_string("id"), "bebenim");
        CHECK_EQ(info.get_string("title"), "Panda Live Title");
        CHECK(info.find("is_live") && info.find("is_live")->as_bool());
        CHECK_EQ(info.get_string("channel"), "PandaUser");
        CHECK_EQ(info_num(info, "concurrent_view_count"), 1234);
        CHECK_EQ(info_num(info, "like_count"), 56);
        CHECK_EQ(info_num(info, "release_timestamp"), 1704164645);
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/panda.jpg");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/panda/low.m3u8");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "");
        CHECK_EQ(fmt(info, 1).get_string("url"), "https://cdn.example.com/panda/high.m3u8");
    }
    // vidly.
    {
        auto info = extract_url("https://vid.ly/2i3o9j/embed", ctx);
        CHECK_EQ(info.get_string("id"), "2i3o9j");
        CHECK_EQ(info.get_string("title"), "2i3o9j");
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "http-sd");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/vidly-sd.mp4");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "http-hd");
        CHECK_EQ(fmt(info, 1).get_string("url"), "https://cdn.example.com/vidly-hd.mp4");
        CHECK_EQ(fmt(info, 2).get_string("format_id"), "");
        CHECK(info_is_null(fmt(info, 2), "ext"));
        CHECK_EQ(fmt(info, 2).get_string("url"), "https://d3fenhwk93s16g.cloudfront.net/2i3o9j/hls.m3u8");
    }
    // whyp.
    {
        auto info = extract_url("https://www.whyp.it/tracks/18337/home-page-example-track-b4kq7", ctx);
        CHECK_EQ(info.get_string("id"), "18337");
        CHECK_EQ(info.get_string("title"), "Example Track");
        CHECK_EQ(info.get_string("display_id"), "example-track");
        CHECK_EQ(info.get_string("description"), "Whyp track description");
        CHECK_EQ(info_num(info, "duration"), 135.63);
        CHECK_EQ(info_num(info, "timestamp"), 1643191200);
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/whyp.jpg");
        CHECK_EQ(info.get_string("uploader"), "Brad");
        CHECK_EQ(info.get_string("uploader_id"), "1");
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "audio");
        CHECK_EQ(info_num(fmt(info, 0), "quality"), -1);
        CHECK_EQ(info_num(fmt(info, 0), "filesize"), 12345);
        CHECK_EQ(fmt(info, 0).get_string("vcodec"), "none");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "lossy");
        CHECK_EQ(info_num(fmt(info, 1), "filesize"), 111);
        CHECK_EQ(fmt(info, 2).get_string("format_id"), "lossless");
        CHECK_EQ(info_num(fmt(info, 2), "quality"), 10);
        CHECK_EQ(info_num(fmt(info, 2), "filesize"), 222);
    }
    // canalsurmas.
    {
        auto info = extract_url("https://www.canalsurmas.es/videos/44006-el-gran-queo-1-lora-del-rio-sevilla-20072014", ctx);
        CHECK_EQ(info.get_string("id"), "44006");
        CHECK_EQ(info.get_string("title"), "Lora del Rio (Sevilla)");
        CHECK_EQ(info.get_string("description"), "Canal description here");
        CHECK_EQ(info_num(info, "duration"), 123.4);
        CHECK_EQ(info_num(info, "timestamp"), 1648116000);
        CHECK_EQ(arr_str(info, "tags", 0), "sevilla");
        CHECK_EQ(arr_str(info, "tags", 1), "lora");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/canal.jpg");
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hls-800");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/canal/low.m3u8");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "hls-2500");
        CHECK_EQ(fmt(info, 1).get_string("url"), "https://cdn.example.com/canal/high.m3u8");
        CHECK_EQ(fmt(info, 2).get_string("url"), "https://cdn.example.com/canal-direct.mp4");
        CHECK(info_is_null(fmt(info, 2), "format_id"));
    }
    // ctsnews.
    {
        auto info = extract_url("http://news.cts.com.tw/cts/international/201501/201501291578109.html", ctx);
        CHECK_EQ(info.get_string("id"), "201501291578109");
        CHECK_EQ(info.get_string("title"), "CTS News Title");
        CHECK_EQ(info.get_string("description"), "CTS description here");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/cts.jpg");
        CHECK_EQ(info_num(info, "timestamp"), 1422504000);
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/cts.mp4");
    }
    // ctsnews (youtube fallback).
    {
        auto info = extract_url("http://news.cts.com.tw/cts/money/201501/201501291578003.html", ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("ie_key"), "Youtube");
        CHECK_EQ(info.get_string("url"), "https://www.youtube.com/embed/OVbfO7d0_hQ");
    }
    // dailymail.
    {
        auto info = extract_url("http://www.dailymail.co.uk/video/tvshowbiz/video-1295863/test.html", ctx);
        CHECK_EQ(info.get_string("id"), "1295863");
        CHECK_EQ(info.get_string("title"), "DM Title Here");
        CHECK_EQ(info.get_string("description"), "DM description here");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/dm.jpg");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "https-2");
        CHECK_EQ(fmt(info, 0).get_string("protocol"), "https");
        CHECK_EQ(fmt(info, 0).get_string("container"), "MP4");
        CHECK_EQ(info_num(fmt(info, 0), "tbr"), 2);
        CHECK_EQ(info_num(fmt(info, 0), "width"), 1280);
        CHECK_EQ(info_num(fmt(info, 0), "height"), 720);
        CHECK_EQ(fmt(info, 0).get_string("vcodec"), "h264");
        CHECK(info_is_null(fmt(info, 0), "ext"));
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "hls-1");
        CHECK_EQ(fmt(info, 1).get_string("protocol"), "m3u8_native");
        CHECK_EQ(fmt(info, 1).get_string("container"), "M2TS");
        CHECK_EQ(info_num(fmt(info, 1), "tbr"), 1);
        CHECK_EQ(fmt(info, 1).get_string("ext"), "mp4");
    }
    // ina.
    {
        auto info = extract_url("https://www.ina.fr/video/I12055569/francois-hollande-je-crois-que-c-est-clair-video.html", ctx);
        CHECK_EQ(info.get_string("id"), "I12055569");
        CHECK_EQ(info.get_string("title"), "Ina Title Here");
        CHECK_EQ(info.get_string("description"), "Ina description here");
        CHECK_EQ(info_num(info, "duration"), 123);
        CHECK_EQ(info.get_string("upload_date"), "20070712");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/ina.mp4");
        CHECK_EQ(info.get_string("ext"), "mp4");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/ina.jpg");
    }
    // listennotes.
    {
        auto info = extract_url("https://www.listennotes.com/podcasts/thriving-on-overload/tim-oreilly-on-noticing-KrDgvNb_u1n/", ctx);
        CHECK_EQ(info.get_string("id"), "KrDgvNb_u1n");
        CHECK_EQ(info.get_string("title"), "Tim O'Reilly on noticing");
        CHECK_EQ(info.get_string("description"), "ListenNotes description here");
        CHECK_EQ(info_num(info, "duration"), 2215);
        CHECK_EQ(info.get_string("episode_id"), "e1312583fa7b4e24acfbb5131050be00");
        CHECK_EQ(info.get_string("channel"), "Amplifying Cognition");
        CHECK_EQ(info.get_string("channel_id"), "ed84wITivxF");
        CHECK_EQ(info.get_string("channel_url"), "https://www.listennotes.com/podcasts/amplifying-cognition-ross-dawson-ed84wITivxF/");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/ln.jpg");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/ln.mp3");
        CHECK_EQ(arr_str(info, "cast", 0), "Tim O'Reilly");
        CHECK_EQ(arr_str(info, "cast", 1), "Ross Dawson");
    }
    // noz.
    {
        auto info = extract_url("http://www.noz.de/video/25151/32-test", ctx);
        CHECK_EQ(info.get_string("id"), "25151");
        CHECK_EQ(info.get_string("title"), "Noz Title Here");
        CHECK_EQ(info.get_string("description"), "Noz description here");
        CHECK_EQ(info_num(info, "duration"), 215);
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/noz.jpg");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "http-1");
        CHECK_EQ(fmt(info, 0).get_string("format_name"), "HD");
        CHECK_EQ(info_num(fmt(info, 0), "width"), 1280);
        CHECK_EQ(info_num(fmt(info, 0), "height"), 720);
        CHECK_EQ(info_num(fmt(info, 0), "tbr"), 2500);
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/noz-720.mp4");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "hls");
        CHECK_EQ(fmt(info, 1).get_string("url"), "https://cdn.example.com/noz.m3u8");
    }
    // tele13.
    {
        auto info = extract_url("http://www.t13.cl/videos/actualidad/el-circulo-de-hierro-de-michelle-bachelet-en-su-regreso-a-la-moneda", ctx);
        CHECK_EQ(info.get_string("id"), "el-circulo-de-hierro-de-michelle-bachelet-en-su-regreso-a-la-moneda");
        CHECK_EQ(info.get_string("title"), "Tele13 Title Here");
        CHECK_EQ(info.get_string("description"), "Tele13 description here");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/t13.jpg");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "SD");
        CHECK_EQ(info_num(fmt(info, 0), "quality"), 1);
        CHECK_EQ(fmt(info, 0).get_string("ext"), "mp4");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/t13-sd.mp4");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "hls");
        CHECK_EQ(fmt(info, 1).get_string("url"), "https://cdn.example.com/t13.m3u8");
    }
    // camfm_show.
    {
        auto info = extract_url("https://camfm.co.uk/shows/soul-mining/", ctx);
        CHECK_EQ(info.get_string("_type"), "playlist");
        CHECK_EQ(info.get_string("id"), "soul-mining");
        CHECK_EQ(info.get_string("title"), "Soul Mining");
        CHECK_EQ(info.get_string("description"), "CamFM show description here");
        CHECK_EQ(info.get_string("thumbnail"), "https://camfm.co.uk/images/soul.jpg");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry(info, 0).get_string("ie_key"), "CamFMEpisode");
        CHECK_EQ(entry(info, 0).get_string("url"), "https://camfm.co.uk/player/43336");
        CHECK_EQ(entry(info, 1).get_string("url"), "https://camfm.co.uk/player/43337");
    }
    // camfm_episode.
    {
        auto info = extract_url("https://camfm.co.uk/player/43336", ctx);
        CHECK_EQ(info.get_string("id"), "43336");
        CHECK_EQ(info.get_string("title"), "AITAA: Am I the Agony Aunt?y - 19:00 Tue 16/05/2023");
        CHECK_EQ(info.get_string("series"), "AITAA: Am I the Agony Aunt?y");
        CHECK_EQ(info.get_string("description"), "Show\nEpisode description here >Aired at 19:00 Tue 16/05/2023Entertainment");
        CHECK_EQ(info_num(info, "timestamp"), 1684263600);
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/camfm.jpg");
        CHECK(info.find("was_live") && info.find("was_live")->as_bool());
        CHECK(info.find("categories") && info.find("categories")->as_array().empty());
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt(info, 0).get_string("ext"), "mp3");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://audio.camfm.co.uk/ep43336.mp3");
        CHECK_EQ(fmt(info, 0).get_string("vcodec"), "none");
    }
    // polsatgo.
    {
        auto info = extract_url("https://polsatgo.pl/wideo/seriale/swiat-wedlug-kiepskich/5024045/sezon-1/5028300/swiat-wedlug-kiepskich-odcinek-88/4121", ctx);
        CHECK_EQ(info.get_string("id"), "4121");
        CHECK_EQ(info.get_string("title"), "Polsat Title Here");
        CHECK_EQ(info_num(info, "age_limit"), 12);
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(info_num(fmt(info, 0), "height"), 720);
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/polsat-720.mp4");
    }
    // sport5.
    {
        auto info = extract_url("http://vod.sport5.co.il/?Vc=147&Vi=176331&Page=1", ctx);
        CHECK_EQ(info.get_string("id"), "abc-123");
        CHECK_EQ(info.get_string("title"), "Sport5 Title Here");
        CHECK_EQ(info.get_string("description"), "Sport5 description here");
        CHECK_EQ(info_num(info, "duration"), 228);
        CHECK_EQ(arr_str(info, "categories", 0), "Sports");
        CHECK_EQ(arr_str(info, "categories", 1), "Football");
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/sport5.jpg");
        CHECK_EQ(info_num(info.find("thumbnails")->as_array()[0], "width"), 640);
        CHECK_EQ(info_num(info.find("thumbnails")->as_array()[0], "height"), 360);
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt(info, 0).get_string("ext"), "mp4");
        CHECK_EQ(info_num(fmt(info, 0), "width"), 1280);
        CHECK_EQ(info_num(fmt(info, 0), "height"), 720);
        CHECK_EQ(info_num(fmt(info, 0), "vbr"), 2500);
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/sport5-720.mp4");
    }
    // lnk.
    {
        auto info = extract_url("https://lnk.lt/zinios/79791", ctx);
        CHECK_EQ(info.get_string("id"), "79791");
        CHECK_EQ(info.get_string("title"), "LNK Title Here");
        CHECK_EQ(info.get_string("description"), "LNK description here");
        CHECK_EQ(info_num(info, "duration"), 233);
        CHECK_EQ(info_num(info, "episode_number"), 13431);
        CHECK_EQ(info.get_string("series"), "Naujausi ziniu reportazai");
        CHECK_EQ(info.get_string("upload_date"), "20191123");
        CHECK_EQ(info_num(info, "view_count"), 1234);
        CHECK_EQ(info.get_string("thumbnail"), "https://lnk.lt/all-images/poster.jpg");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "800");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/lnk/low.m3u8");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "2500");
        CHECK_EQ(fmt(info, 1).get_string("url"), "https://cdn.example.com/lnk/high.m3u8");
    }
    // cracked.
    {
        auto info = extract_url("https://www.cracked.com/video_19070_if-animal-actors-got-e21-true-hollywood-stories.html", ctx);
        CHECK_EQ(info.get_string("id"), "19070");
        CHECK_EQ(info.get_string("title"), "Cracked Title Here");
        CHECK_EQ(info.get_string("description"), "Cracked description here");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/cracked_1280X720.mp4");
        CHECK_EQ(info_num(info, "timestamp"), 1404950400);
        CHECK_EQ(info_num(info, "view_count"), 1234);
        CHECK_EQ(info_num(info, "comment_count"), 56);
        CHECK_EQ(info_num(info, "width"), 1280);
        CHECK_EQ(info_num(info, "height"), 720);
    }
    // cracked (youtube embed).
    {
        auto info = extract_url("https://www.cracked.com/video_19006_4-plot-holes-you-didnt-notice-in-your-favorite-movies.html", ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("ie_key"), "Youtube");
        CHECK_EQ(info.get_string("url"), "https://www.youtube.com/embed/EjI00A3rZD0");
    }
    // hrfensehen.
    {
        auto info = extract_url("https://www.hessenschau.de/tv-sendung/hessenschau-vom-26082020,video-130546.html", ctx);
        CHECK_EQ(info.get_string("id"), "130546");
        CHECK_EQ(info.get_string("title"), "HRF Title Here");
        CHECK_EQ(info.get_string("description"), "HRF description here");
        CHECK_EQ(info_num(info, "duration"), 1654);
        CHECK_EQ(info_num(info, "timestamp"), 1598400000);
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/hrf.jpg");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "720p");
        CHECK_EQ(info_num(fmt(info, 0), "width"), 720);
        CHECK_EQ(info_num(fmt(info, 0), "height"), 480);
        CHECK_EQ(info_num(fmt(info, 0), "fps"), 25);
        CHECK_EQ(info_num(fmt(info, 0), "tbr"), 1000);
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/hrf-720x480-25p-1000kbit.mp4");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "1080p");
        CHECK_EQ(info_num(fmt(info, 1), "width"), 1080);
        CHECK_EQ(info_num(fmt(info, 1), "height"), 720);
        CHECK_EQ(info_num(fmt(info, 1), "tbr"), 2500);
        CHECK_EQ(subs_count(info, "de"), 1u);
        CHECK_EQ(subs_lang(info, "de")->as_array()[0].get_string("url"), "https://cdn.example.com/hrf-de.vtt");
    }
    // faz.
    {
        auto info = extract_url("http://www.faz.net/multimedia/videos/stockholm-chemie-nobelpreis-fuer-drei-amerikanische-forscher-12610585.html", ctx);
        CHECK_EQ(info.get_string("id"), "12610585");
        CHECK_EQ(info.get_string("title"), "FAZ Title Here");
        CHECK_EQ(info.get_string("description"), "FAZ description here");
        CHECK_EQ(info_num(info, "duration"), 123);
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/faz.jpg");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "low");
        CHECK_EQ(info_num(fmt(info, 0), "quality"), 0);
        CHECK_EQ(info_num(fmt(info, 0), "tbr"), 500);
        CHECK_EQ(info_num(fmt(info, 0), "width"), 640);
        CHECK_EQ(info_num(fmt(info, 0), "height"), 360);
        CHECK_EQ(fmt(info, 0).get_string("vcodec"), "h264");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/faz-low_640x360_500.mp4");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "high");
        CHECK_EQ(info_num(fmt(info, 1), "quality"), 1);
        CHECK_EQ(info_num(fmt(info, 1), "tbr"), 1500);
        CHECK_EQ(info_num(fmt(info, 1), "width"), 1280);
        CHECK_EQ(info_num(fmt(info, 1), "height"), 720);
        CHECK_EQ(fmt(info, 1).get_string("url"), "https://cdn.example.com/faz-high_1280x720_1500.mp4");
    }
    // mbn.
    {
        auto info = extract_url("https://www.mbn.co.kr/vod/programContents/previewlist/861/5433/1276155", ctx);
        CHECK_EQ(info.get_string("id"), "1276155");
        CHECK_EQ(info.get_string("title"), "MBN Title Here");
        CHECK_EQ(info_num(info, "duration"), 3891);
        CHECK_EQ(info_num(info, "episode_number"), 19);
        CHECK_EQ(info.get_string("release_date"), "20210703");
        CHECK_EQ(info.get_string("series"), "MBN Series Name");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/mbn.jpg");
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/mbn/manifest.m3u8");
    }
    // parler.
    {
        auto info = extract_url("https://parler.com/feed/df79fdba-07cc-48fe-b085-3293897520d7", ctx);
        CHECK_EQ(info.get_string("id"), "df79fdba-07cc-48fe-b085-3293897520d7");
        CHECK_EQ(info.get_string("title"), "Parler Title Here");
        CHECK_EQ(info.get_string("description"), "Parler description here");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/parler.mp4");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/parler.jpg");
        CHECK_EQ(info_num(info, "timestamp"), 1659780000);
        CHECK_EQ(info.get_string("uploader"), "Tulsi Gabbard");
        CHECK_EQ(info.get_string("uploader_id"), "TulsiGabbard");
        CHECK_EQ(info.get_string("uploader_url"), "https://parler.com/TulsiGabbard");
        CHECK_EQ(info_num(info, "view_count"), 100);
        CHECK_EQ(info_num(info, "comment_count"), 5);
        CHECK_EQ(info_num(info, "repost_count"), 2);
    }
    // parler (link -> youtube).
    {
        auto info = extract_url("https://parler.com/feed/aaaaaaaa-1111-2222-3333-444444444444", ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("ie_key"), "Youtube");
        CHECK_EQ(info.get_string("url"), "https://www.youtube.com/watch?v=r5vkSaz8PxQ");
    }
    // lumni.
    {
        auto info = extract_url("https://www.lumni.fr/video/l-homme-et-son-environnement-dans-la-revolution-industrielle", ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("id"), "d2b9a4e5-a526-495b-866c-ab72737e3645");
        CHECK_EQ(info.get_string("ie_key"), "FranceTV");
        CHECK_EQ(info.get_string("url"), "francetv:d2b9a4e5-a526-495b-866c-ab72737e3645#__youtubedl_smuggle=%7B%22hostname%22%3A+%22www.lumni.fr%22%7D");
    }
    // huffpost.
    {
        auto info = extract_url("http://live.huffingtonpost.com/r/segment/legalese-it/52dd3e4b02a7602131000677", ctx);
        CHECK_EQ(info.get_string("id"), "52dd3e4b02a7602131000677");
        CHECK_EQ(info.get_string("title"), "HuffPost Title Here");
        CHECK_EQ(info.get_string("description"), "HuffPost description here");
        CHECK_EQ(info_num(info, "duration"), 1549);
        CHECK_EQ(info.get_string("upload_date"), "20140124");
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/hp-320x180.jpg");
        CHECK_EQ(info.find("thumbnails")->as_array()[0].get_string("resolution"), "320x180");
        CHECK_EQ(thumb_url(info, 1), "https://cdn.example.com/hp-640x360.jpg");
        CHECK_EQ(info.find("thumbnails")->as_array()[1].get_string("resolution"), "640x360");
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hls-800");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/hp/low.m3u8");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "hls-2500");
        CHECK_EQ(fmt(info, 1).get_string("url"), "https://cdn.example.com/hp/high.m3u8");
        CHECK_EQ(fmt(info, 2).get_string("format"), "mp4");
        CHECK_EQ(fmt(info, 2).get_string("format_id"), "mp4");
        CHECK_EQ(fmt(info, 2).get_string("ext"), "mp4");
        CHECK_EQ(fmt(info, 2).get_string("url"), "https://cdn.example.com/hp.mp4");
        CHECK(info_is_null(fmt(info, 2), "vcodec"));
    }
    // rtvs.
    {
        auto info = extract_url("https://www.stvr.sk/televizia/archiv/8249/63118", ctx);
        CHECK_EQ(info.get_string("id"), "63118");
        CHECK_EQ(info.get_string("display_id"), "63118");
        CHECK_EQ(info.get_string("title"), "RTVS Title Here");
        CHECK_EQ(info.get_string("description"), "RTVS description here");
        CHECK_EQ(info_num(info, "duration"), 4986);
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/rtvs.jpg");
        CHECK_EQ(info_num(info, "timestamp"), 1428573600);
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "800");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/rtvs/low.m3u8");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "2500");
        CHECK_EQ(fmt(info, 1).get_string("url"), "https://cdn.example.com/rtvs/high.m3u8");
    }
    // stv.
    {
        auto info = extract_url("https://player.stv.tv/episode/4125/jennifer-saunders-memory-lane", ctx);
        CHECK_EQ(info.get_string("_type"), "url_transparent");
        CHECK_EQ(info.get_string("ie_key"), "BrightcoveNew");
        CHECK_EQ(info.get_string("id"), "5333973339001");
        CHECK_EQ(info.get_string("description"), "STV description here");
        CHECK_EQ(info_num(info, "duration"), 123.456);
        CHECK_EQ(info.get_string("series"), "Programme Name");
        CHECK_EQ(info_num(info, "view_count"), 42);
        CHECK_EQ(info.get_string("url"), "http://players.brightcove.net/1486976045/default_default/index.html?videoId=5333973339001#__youtubedl_smuggle=%7B%22geo_countries%22%3A+%5B%22GB%22%5D%7D");
        CHECK_EQ(subs_count(info, "en"), 1u);
        CHECK_EQ(subs_lang(info, "en")->as_array()[0].get_string("ext"), "vtt");
        CHECK_EQ(subs_lang(info, "en")->as_array()[0].get_string("url"), "https://cdn.example.com/stv-en.vtt");
    }
    return test_finish("test_extractors_group12");
}
