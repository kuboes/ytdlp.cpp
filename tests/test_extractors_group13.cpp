// Tests for src/extractors_group13.cpp (site extractors, group 13).
// The fetcher serves canned pages, so no real site is contacted.
// Fixtures are minimal pages containing exactly what each Python
// _real_extract reads (see yt-dlp-src/yt_dlp/extractor/*.py); expected
// values are from cpp/scripts/oracle_group13.py (fresh run).
// Fixture constants below are generated from oracle_group13.py, not
// hand-transcribed, so the C++ and Python oracles share one source.
#include "extractor_base.hpp"
#include "extractors_group13.hpp"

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

static const char* kTagesschauPage = R"PAGE(<html><head>
<meta property="og:title" content="OG Tagesschau Title"/>
<meta property="og:description" content="Tagesschau OG description here"/>
<meta property="og:image" content="https://cdn.example.com/tag.jpg"/>
<meta name="date" content="2023-01-02T10:00:00+01:00"/>
</head><body>
<span class="headline">Regierungsumbildung in Athen: Neue Minister in Griechenland vereidigt</span>
<div data-config='{"mc": {"_title": "MC Title", "_duration": 138, "_mediaArray": [{"_mediaStreamArray": [{"_stream": "https://cdn.example.com/tag/master.m3u8"}]}]}}'></div>
</body></html>)PAGE";
static const char* kTagesschauAudioPage = R"PAGE(<html><head>
<meta property="og:title" content="OG Tagesschau Audio Title"/>
<meta property="og:description" content="Tagesschau audio OG description"/>
<meta property="og:image" content="https://cdn.example.com/tag-audio.jpg"/>
<meta name="date" content="2023-03-22T10:00:00+01:00"/>
</head><body>
<span class="headline">EU-Gipfel: Im Verbrennerstreit hat Deutschland maximalen Schaden angerichtet</span>
<div data-config='{"mc": {"_title": "Audio MC Title", "_duration": 932, "_mediaArray": [{"_mediaStreamArray": [{"_stream": "https://cdn.example.com/tag/audio.mp3"}]}]}}'></div>
</body></html>)PAGE";
static const char* kTeachertubePage = R"PAGE(<html><head>
<meta name="title" content="Measures of dispersion from a frequency table - TeacherTube"/>
<meta name="description" content="Measures of dispersion from a frequency table"/>
<meta property="og:image" content="https://cdn.example.com/tt.jpg"/>
</head><body>
<div data-contenturl="https://cdn.example.com/tt.mp4"></div>
<script>var filePath = "https://cdn.example.com/tt-alt.mp4";</script>
</body></html>)PAGE";
static const char* kTeachertubeUserPage = R"PAGE(<html><body>
<div class="sidebar_thumb_time">1:23</div>
<a href="https://www.teachertube.com/video/some-title-123">Video 1</a>
<div class="sidebar_thumb_time">4:56</div>
<a href="https://www.teachertube.com/audio/some-audio-456">Audio 1</a>
<a href="/ajax-user/user-videos/rbhagwati2?page=2">2</a>
<a href="/ajax-user/user-videos/rbhagwati2?page=3">3</a>
</body></html>)PAGE";
static const char* kTeachertubeUserPage2 = R"PAGE(<html><body>
<div class="sidebar_thumb_time">7:89</div>
<a href="https://www.teachertube.com/video/other-title-789">Video 2</a>
</body></html>)PAGE";
static const char* kTeamTreeHouseVideoPage = R"PAGE(<html><head>
<meta property="og:title" content="Application Overview"/>
<meta name="description" content="TeamTreeHouse video description here"/>
</head><body>
<video data-duration="30000"><source src="https://cdn.example.com/tth.mp4" type="video/mp4"/></video>
</body></html>)PAGE";
static const char* kTeamTreeHouseWorkshopPage = R"PAGE(<html><head>
<meta property="og:title" content="Deploying a React App"/>
<meta name="description" content="TeamTreeHouse workshop description here"/>
</head><body>
<ul id="workshop-videos">
<li><a href="/library/introduction-to-react">Intro</a></li>
<li><a href="/library/deploying-react-app-2">Part 2</a></li>
</ul>
</body></html>)PAGE";
static const char* kTelecaribePage = R"PAGE(<html><head>
<meta property="og:title" content="Breicok | Telecaribe VOD"/>
</head><body>
<script>window.firstPageId = "abc123";</script>
<link href="https://example.com/telecaribe-props.json" id="features_abc123"/>
</body></html>)PAGE";
static const char* kTelecaribeProps = R"PAGE({"props": {"render": {"compProps": [{"url": "https://example.com/telecaribe-player"}, {"url": "https://example.com/telecaribe-player2"}]}}})PAGE";
static const char* kTelecaribePlayer = R"PAGE(<html><body>
<a href="https://cdn.example.com/tc1.mp4">Video 1</a>
<a href="https://cdn.example.com/tc2.mp4">Video 2</a>
</body></html>)PAGE";
static const char* kTelecaribeLivePage = R"PAGE(<html><head>
<meta property="og:title" content="Senal en vivo | Telecaribe VOD"/>
</head><body>
<script>window.firstPageId = "live99";</script>
<link href="https://example.com/telecaribe-props-live.json" id="features_live99"/>
</body></html>)PAGE";
static const char* kTelecaribePropsLive = R"PAGE({"props": {"render": {"compProps": [{"url": "https://example.com/telecaribe-player-live"}]}}})PAGE";
static const char* kTelecaribeLivePlayer = R"PAGE(<html><body><script>let source = 'https://cdn.example.com/tc-live.m3u8';</script></body></html>)PAGE";


static const char* kTelegramEmbed = R"PAGE(<html><body>
<div class="tgme_widget_message_text">Some description text here</div>
<div class="tgme_widget_message_author">Europa Press</div>
<time datetime="2021-10-30T12:00:00+00:00">Oct 30, 2021</time>
<a class="tgme_widget_message_video_player" href="https://t.me/europa_press/613?single"><video src="https://cdn.example.com/tg.mp4"></video><i class="tgme_widget_message_video_thumb" style="background-image:url('https://cdn.example.com/tg.jpg')"></i><time duration>1:01</time></a>
</body></html>)PAGE";
static const char* kTelegramEmbed2 = R"PAGE(<html><body>
<div class="tgme_widget_message_text">Two video post description</div>
<div class="tgme_widget_message_author">Vorpost</div>
<time datetime="2022-10-21T12:00:00+00:00">Oct 21, 2022</time>
<a class="tgme_widget_message_video_player" href="https://t.me/vorposte/29342?single"><video src="https://cdn.example.com/tg1.mp4"></video><i class="tgme_widget_message_video_thumb" style="background-image:url('https://cdn.example.com/tg1.jpg')"></i><time duration>0:33</time></a>
<a class="tgme_widget_message_video_player" href="https://t.me/vorposte/29343?single"><video src="https://cdn.example.com/tg2.mp4"></video><i class="tgme_widget_message_video_thumb" style="background-image:url('https://cdn.example.com/tg2.jpg')"></i><time duration>0:35</time></a>
</body></html>)PAGE";
static const char* kTelewebionApi = R"PAGE({"data": {"queryEpisode": [{"title": "Telewebion Episode Title", "program": {"ProgramID": "0x1b2505c", "title": "Football Plus"}, "image": "YjFhM2MxMDBkMDNiZTU0MjE5YjQ3ZDY0Mjk1ZDE0ZmUwZWU3OTE3OWRmMDAyODNhNzNkNjdmMWMzMWIyM2NmMA", "view_count": 1234, "duration": 420, "started_at": "2015-03-05T07:00:14+00:00", "created_at": "2015-03-05T07:53:34+00:00", "channel": {"ChannelID": "0x1b1a761", "name": "Channel 3", "descriptor": "tv3"}, "tags": [{"name": "sports"}, {"name": "europe"}]}]}})PAGE";
static const char* kTf1Api = R"PAGE({"data": {"videoBySlug": {"streamId": "13641379", "title": "TF1 Video Title Here", "tags": [{"label": "integral"}, {"label": "quotidien"}, {"label": "Replay"}], "decoration": {"image": {"sources": [{"url": "https://photos.tf1.fr/1280/720/tf1-thumb.jpg", "width": 1280}]}, "description": "TF1 video description here", "programLabel": "Quotidien avec Yann Barthes"}, "date": "2019-06-11T10:00:00Z", "publicPlayingInfos": {"duration": 1738}, "season": 3, "episode": 21}}})PAGE";
static const char* kTheChosenApi = R"PAGE({"title": "Season 3 Episode 2: Two by Two", "description": "The Chosen description here", "duration": 4212, "details": {"video": [{"url": "https://cdn.example.com/chosen/index.m3u8"}, {"url": "https://cdn.example.com/chosen/index.mpd"}]}, "thumbs": {"small": "https://cdn.example.com/chosen-small.jpg", "large": "https://cdn.example.com/chosen-large.jpg"}})PAGE";
static const char* kGuardianPage = R"PAGE(<html><head>
<meta property="og:title" content="Guardian Podcast Title Here"/>
<meta property="og:description" content="Guardian podcast description here"/>
<meta name="author" content="Stephen Buranyi"/>
<meta property="article:published_time" content="2023-11-03T10:00:00Z"/>
<meta property="og:image" content="https://cdn.example.com/guardian.jpg"/>
</head><body>
<div class="podcast__player" data-source="https://cdn.example.com/guardian.mp3"></div>
</body></html>)PAGE";
static const char* kGuardianListPage = R"PAGE(<html><head>
<meta property="og:description" content="Guardian series description here"/>
</head><body>
<div class="index-page-header__title">The Guardian Women's Football Weekly</div>
<div class="fc-item--type-media" data-id="https://www.theguardian.com/football/audio/2023/nov/06/episode-one"></div>
<div class="fc-item--type-media" data-id="https://www.theguardian.com/football/audio/2023/oct/30/episode-two"></div>
</body></html>)PAGE";
static const char* kThisOldHouseBcPage = R"PAGE(<html><body>
<iframe src="https://players.brightcove.net/6314471934001/default_default/index.html?videoId=6325298523112"></iframe>
</body></html>)PAGE";
static const char* kThisOldHouseZypePage = R"PAGE(<html><body>
<iframe src="https://www.thisoldhouse.com/videos/zype/0123456789abcdef01234567"></iframe>
</body></html>)PAGE";
static const char* kThreeQsdnConfig = R"PAGE({"streamContent": "vod", "aspect": 1.77778, "title": "Video Ads", "poster": "https://cdn.example.com/3q.jpg", "description": "Video Ads Demo", "upload_date": "2017-07-17T00:00:03+00:00", "vlength": 888.032, "sources": {"hls": "https://cdn.example.com/3q/index.m3u8", "progressive": [{"src": "https://cdn.example.com/3q-720.mp4", "height": 720}, {"src": "https://cdn.example.com/3q-360.mp4", "height": 360}]}, "subtitles": [{"src": "https://cdn.example.com/3q-en.vtt", "label": "eng"}]})PAGE";
static const char* kThreeQsdnEmbedPage = R"PAGE(<html><body><iframe src="https://playout.3qsdn.com/7201c779-6b3c-11e7-a40e-002590c750be"></iframe></body></html>)PAGE";

static const char* kThreeSpeakPage = R"PAGE(<html><head>
<meta property="ogvideo" content="https://cdn.example.com/3s/index.m3u8">
</head><body>
<script>var x = JSON.parse('{\"title\": \"Can People who took the Vax think Critically\", \"author\": \"dannyshine\", \"created\": \"2021-10-21T10:00:00Z\", \"root_title\": \"ThreeSpeak Root Title\", \"json_metadata\": \"{\\\"video\\\": {\\\"info\\\": {\\\"ipfs\\\": \\\"QmHash123456\\\", \\\"file\\\": \\\"video.mp4\\\", \\\"duration\\\": 2703.867, \\\"filesize\\\": 1620054781}, \\\"content\\\": {\\\"description\\\": \\\"ThreeSpeak video description here\\\", \\\"tags\\\": [\\\"sex\\\", \\\"covid\\\", \\\"comedy\\\"]}}, \\\"image\\\": [\\\"https://img.3speakcontent.co/wjgoxyfy/thumbnails/default.png\\\"]}\"}');</script>
</body></html>)PAGE";
static const char* kThreeSpeakUserPage = R"PAGE(<html><body>
<div data-payout="dannyshine/wjgoxyfy">Video 1</div>
<div data-payout="dannyshine/abcdefg">Video 2</div>
</body></html>)PAGE";
static const char* kTmzPage = R"PAGE(<html><head>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "TMZ Video Title Here", "description": "TMZ description here", "thumbnailUrl": "https://cdn.example.com/tmz.jpg", "uploadDate": "2016-07-06T10:00:00Z", "duration": "PT12M52S", "contentUrl": "https://cdn.example.com/tmz.mp4"}</script>
</head><body></body></html>)PAGE";
static const char* kToutiaoPage = R"PAGE(<html><body><script id="RENDER_DATA">%7B%22data%22%3A%20%7B%22initialVideo%22%3A%20%7B%22title%22%3A%20%22Toutiao%20Video%20Title%20Here%22%2C%20%22commentCount%22%3A%205%2C%20%22repinCount%22%3A%2010%2C%20%22publishTime%22%3A%201747483344%2C%20%22poster%22%3A%20%22https%3A//cdn.example.com/toutiao-poster.jpg%22%2C%20%22coverUrl%22%3A%20%22https%3A//cdn.example.com/toutiao-cover.jpg%22%2C%20%22detailUrl%22%3A%20%22https%3A//www.toutiao.com/video/7505382061495176511/%22%2C%20%22userInfo%22%3A%20%7B%22name%22%3A%20%22Toutiao%20Uploader%22%2C%20%22userId%22%3A%20%22MS4wLjABAAAAeateBb9Su8I3MJOZozmvyzWktmba5LMlliRDz1KffnM%22%7D%2C%20%22playCount%22%3A%20100%2C%20%22videoPlayInfo%22%3A%20%7B%22video_duration%22%3A%209.753%2C%20%22video_list%22%3A%20%5B%7B%22main_url%22%3A%20%22https%3A//cdn.example.com/toutiao-720.mp4%22%2C%20%22video_meta%22%3A%20%7B%22audio_profile%22%3A%20%22aac%22%2C%20%22audio_sample_rate%22%3A%2044100%2C%20%22audio_channels%22%3A%202%2C%20%22vtype%22%3A%20%22mp4%22%2C%20%22size%22%3A%2012345%2C%20%22definition%22%3A%20%22720p%22%2C%20%22fps%22%3A%2030%2C%20%22vheight%22%3A%20720%2C%20%22real_bitrate%22%3A%202500000%2C%20%22codec_type%22%3A%20%22h264%22%2C%20%22vwidth%22%3A%201280%7D%7D%5D%7D%7D%7D%7D</script></body></html>)PAGE";
static const char* kTrtWorldPage = R"PAGE(<html><body><script>window.__NUXT__=(function(a){return {"data": [{"videoData": {"content": {"platforms": {"website": {"metadata": {"hls_url": "https://cdn.example.com/trt/index.m3u8"}, "fields": {"title": {"text": "Turkiye switches to sustainable tourism"}, "description": {"text": "TRT description here"}, "thumbnail": {"url": "https://cdn.example.com/trt.jpg"}}, "published": {"date": "2023-12-02T10:00:00Z"}}, "ott": {"metadata": {"hls_url": "https://cdn.example.com/trt-ott.m3u8"}, "fields": {"title": {"text": "OTT title"}, "description": {"text": "OTT desc"}, "thumbnail": {"url": "https://cdn.example.com/trt-ott.jpg"}}, "published": {"date": "2023-12-02T10:00:00Z"}}}}}}]};}(0))</script></body></html>)PAGE";
static const char* kTrtWorldYtPage = R"PAGE(<html><body><script>window.__NUXT__=(function(a){return {"data": [{"videoData": {"content": {"platforms": {"youtube": {"metadata": {"youtubeId": "zEns2dWl00w"}}}}}}]};}(0))</script></body></html>)PAGE";
static const char* kTrueIdPage = R"PAGE(<html><head><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"initialContentData": {"title": "Pengabdi Setan", "slug_title": "pengabdi-setan", "synopsis": "TrueID description here", "thumb_list": {"thumb1": "https://cdn.example.com/trueid.jpg"}, "article_category_details": [{"name": "Film Indonesia"}, {"name": "Horror"}], "create_date": "2020-09-16T10:00:00Z", "publish_date": "2020-06-30T10:00:00Z", "release_year": 1982, "rate": "PG", "actor": ["Actor One"], "director": ["Director One"], "count_views": 100, "count_likes": 5, "count_ratings": 4, "display_country": "ID"}}}}</script></head><body></body></html>)PAGE";
static const char* kTrueIdStream = R"PAGE({"data": {"stream": {"stream_url": "https://cdn.example.com/trueid/index.m3u8"}}})PAGE";
static const char* kTube8Page = R"PAGE(<html><head></head><body>
<h1>Kasia music video</h1>
<script>flashvars = {"video_title": "Kasia music video", "image_url": "https://cdn.example.com/tube8.jpg", "video_duration": 230, "video_url": "https://cdn.example.com/tube8.mp4", "quality_720p": "https://cdn.example.com/tube8-720.mp4", "encrypted": false};</script>
<dl><dt>Description:</dt><dd>hot teen Kasia grinding</dd>
<dt>Views:</dt><dd>1,234</dd>
<dt>Category:</dt><dd><a href="/teen/">Teen</a></dd>
<dt>Tags:</dt><dd><a href="#">dancing</a></dd></dl>
<span class="username">unknown</span>
<script>var rupVar = "10"; var rdownVar = "2";</script>
<span id="allCommentsCount">5</span>
</body></html>)PAGE";
static const char* kTubiTvPage = R"PAGE(<html><body><script>window.__data = {"video": {"byId": {"554628": {"title": "S01:E01 - Rise of the Snakes", "description": "TubiTv description here", "duration": 1376, "publisher_id": "2a9273e728c510d22aa5c57d0646810b", "year": 2011, "thumbnails": ["https://canvas-lb.tubitv.com/tubi.jpg"], "video_resources": [{"type": "hlsv3", "manifest": {"url": "https://cdn.example.com/tubi/index.m3u8"}}, {"type": "dash", "manifest": {"url": "https://cdn.example.com/tubi/index.mpd"}}], "subtitles": [{"lang": "English", "url": "https://cdn.example.com/tubi-en.vtt"}]}}}};</script></body></html>)PAGE";
static const char* kTubiTvShowPage = R"PAGE(<html><body><script>window.__REACT_QUERY_STATE__ = {"queries": [{"state": {"data": {"seasons": [{"number": "1", "episodes": [{"id": "111", "num": 1}, {"id": "222", "num": 2}]}, {"number": "2", "episodes": [{"id": "333", "num": 1}]}]}}}]};</script></body></html>)PAGE";

static const char* kTv2DkPage = R"PAGE(<html><body><article>
<div x-data="video_player({'jwpMediaId': 'sPp5z21q'})"></div>
<div x-data="simple_player({'videoId': 'oD9cyq0m'})"></div>
</article></body></html>)PAGE";
static const char* kTv2DkBornholmApi = R"PAGE({"d": "title: 'Bornholm Title', sources: [{'src': 'https://cdn.example.com/born.m3u8', 'type': 'application/x-mpegurl'}],"})PAGE";
static const char* kTv2HuSearch = R"PAGE({"contentType": "video", "id": 249240, "playerId": "abc123", "seriesInfo": {"seasonNr": 1, "episodeNr": 213}, "title": "Mintaapak - 213. epizod", "seriesTitle": "Mintaapak", "length": 2164, "description": "TV2Hu description here", "thumbnailUrl": "/thumb.jpg", "uploadedAt": "2021.08.25"})PAGE";
static const char* kTv2HuStreamUrl = R"PAGE({"url": "https://cdn.example.com/tv2hu/video.json"})PAGE";
static const char* kTv2HuVideoJson = R"PAGE({"bitrates": {"hls": "https://cdn.example.com/tv2hu/index.m3u8"}})PAGE";
static const char* kTv2HuSeries = R"PAGE({"cards": [{"slug": "mintaapak/mintaapak_213_epizod_resz"}, {"slug": "taxi_2"}]})PAGE";
static const char* kTv4Asset = R"PAGE({"metadata": {"title": "Kalla Fakta 5 (english subtitles)", "description": "2491650", "seriesTitle": "Kalla fakta", "duration": 1335, "image": "https://cdn.example.com/tv4.jpg", "broadcast_date_time": "2013-11-25T10:00:00Z", "isLive": false, "seasonNumber": 1, "episodeTitle": "Episode 5", "episodeNumber": 5}})PAGE";
static const char* kTv4Play = R"PAGE({"playbackItem": {"manifestUrl": "https://cdn.example.com/tv4/index.m3u8"}})PAGE";
static const char* kTv5MondePlusPage = R"PAGE(<html><head></head><body>
<h1 class="main-title">Baudouin, l'heritage d'un roi</h1>
<div class="ep-summary"><div class="text">TV5MondePlus summary description here</div></div>
<div class="video_player_loader" data-broadcast='[{"url": "https://cdn.example.com/tv5/index.m3u8", "format": "m3u8"}, {"url": "https://cdn.example.com/tv5/deferred-asset", "type": "application/deferred", "token": "tok123"}]' data-metadata='{"content": {"id": "65931", "title": "Baudouin Title", "series": "Baudouin Series", "publishDate_ts": 1706641242, "duration": 4842}}' data-image="https://cdn.example.com/tv5.jpg" data-captions='{"files": [{"file": "https://cdn.example.com/tv5-fr.vtt", "label": "fra"}]}' data-guid="12345678-1234-1234-1234-123456789012"></div>
</body></html>)PAGE";
static const char* kTv5MondePlusDeferred = R"PAGE([{"url": "https://cdn.example.com/tv5/materials/ABCDEFGHIJ_1234567/deferred.m3u8"}])PAGE";
static const char* kTv5UnisVideoApi = R"PAGE({"data": {"productById": {"title": "Antigone", "summary": "TV5Unis video description here", "tags": ["drama"], "duration": 61, "seasonNumber": null, "episodeNumber": null, "collection": {"title": "Collection Title"}, "rating": {"name": "G"}, "videoElement": {"__typename": "Video", "mediaId": "56862325352147149dce0ae139afced6", "encodings": {"hls": {"url": "https://cdn.example.com/tv5unis/index.m3u8"}}}}}})PAGE";
static const char* kTv5UnisApi = R"PAGE({"data": {"productByRootProductSlug": {"title": "Watatatow Episode", "summary": "TV5Unis series description here", "tags": ["kids", "series"], "duration": 1440, "seasonNumber": 11, "episodeNumber": 1, "collection": {"title": "Watatatow"}, "rating": {"name": "8+"}, "videoElement": {"__typename": "Video", "mediaId": "2c06e4af20f0417b86c2536825287690", "encodings": {"hls": {"url": "https://cdn.example.com/tv5unis2/index.m3u8"}}}}}})PAGE";
static const char* kTvcApi = R"PAGE({"title": "TVC Title Here", "picture": "https://cdn.example.com/tvc.jpg", "duration": 1122, "path": {"quality": [{"url": "https://cdn.example.com/cdnvideo/720p-abc/tvc-720.mp4", "width": 1280, "height": 720, "bitrate": 2500}, {"url": "https://cdn.example.com/cdnvideo/360p-def/tvc-360.mp4", "width": 640, "height": 360, "bitrate": 800}]}})PAGE";
static const char* kTvcArticlePage = R"PAGE(<html><head>
<meta property="og:title" content="TVC Article Title Here"/>
<meta property="og:description" content="TVC article description here"/>
<meta property="og:image" content="https://cdn.example.com/tvc-article.jpg"/>
<meta property="og:video:url" content="http://www.tvc.ru/video/iframe/id/74622/isPlay/false/id_stat/channel/?acc_video_id=/channel/brand/id/17/show/episodes/episode_id/39702"/>
</head><body></body></html>)PAGE";
static const char* kTviglePage = R"PAGE(<html><body><div class="player" id="1848932"></div></body></html>)PAGE";
static const char* kTvigleApi = R"PAGE({"playlist": {"items": [{"title": "Tvigle Title Here", "description": "Tvigle description here", "thumbnail": "https://cdn.example.com/tvigle.jpg", "durationMilliseconds": 6586000, "ageRestrictions": "12+", "videos": {"hls": "https://cdn.example.com/tvigle/index.m3u8", "dash": "https://cdn.example.com/tvigle/index.mpd", "mp4": {"720p": "https://cdn.example.com/tvigle-720.mp4", "360p": "https://cdn.example.com/tvigle-360.mp4"}}, "video_files_size": {"mp4": {"720p": 123456, "360p": 65432}}}]}})PAGE";
static const char* kTvn24Page = R"PAGE(<html><head>
<meta property="og:title" content="TVN24 Title Here"/>
<meta property="og:description" content="TVN24 description here"/>
<meta property="og:image" content="https://cdn.example.com/tvn24.jpg"/>
</head><body>
<div data-quality='{"720p": "https://cdn.example.com/tvn24-720.mp4", "480p": "https://cdn.example.com/tvn24-480.mp4"}'></div>
<div data-share-params='{"id": "1584444"}'></div>
<div data-poster="https://cdn.example.com/tvn24-poster.jpg"></div>
</body></html>)PAGE";
static const char* kTvoApi = R"PAGE({"data": {"getTVOOrgVideo": {"contentCategory": "Documentaries", "description": "TVO description here", "length": "58:51", "program": {"nodeUrl": "/programs/tvo-at-amo", "title": "TVO at AMO"}, "programOrder": 1, "publishedAt": "2025-09-04T10:00:00Z", "season": 1, "tags": ["ontario", "trade"], "thumbnail": "https://cdn.example.com/tvo.jpg", "title": "How Can Ontario Survive the Trade War?", "videoSource": {"brightcoveRefId": "6377531034112"}}}})PAGE";
static const char* kTvOpenGrWatchPage = R"PAGE(<html><head>
<meta property="og:url" content="https://www.tvopen.gr/watch/101009/nikoskaprabelosdenexoymekanenanasthenhsemethmethmetallaxhomikron"/>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "TVOpenGr Title Here", "description": "TVOpenGr JSON-LD description", "thumbnailUrl": "https://opentv-static.siliconweb.com/imgHandler/1920/d573ba71-ec5f-43c6-b4cb-d181f327d3a8.jpg", "uploadDate": "2022-01-09T10:00:00Z", "duration": "PT4M6S", "contentUrl": "https://cdn.example.com/tvopen.mp4"}</script>
</head><body>
<div class="description"><span>TVOpenGr page description here</span></div>
</body></html>)PAGE";
static const char* kTvOpenGrPlayer = R"PAGE({"stream": "https://cdn.example.com/tvopen/index.m3u8", "httpstream": "https://cdn.example.com/tvopen-http.mp4", "mpegdash": "https://cdn.example.com/tvopen/index.mpd"})PAGE";
static const char* kTvOpenGrEmbedPage = R"PAGE(<html><head>
<meta property="og:url" content="https://www.tvopen.gr/watch/100963/koronoiosapotoysdieythyntestonsxoleionselftestgiaosoysdenbrhkan"/>
<meta property="og:title" content="TVOpenGr Embed Title Here"/>
</head><body></body></html>)PAGE";

static const std::map<std::string, std::string> kPages = {
    {"http://www.tagesschau.de/multimedia/video/video-102143.html", kTagesschauPage},
    {"http://www.tagesschau.de/multimedia/audio/audio-29417.html", kTagesschauAudioPage},
    {"http://www.teachertube.com/viewVideo.php?video_id=339997", kTeachertubePage},
    {"http://www.teachertube.com/user/profile/rbhagwati2", kTeachertubeUserPage},
    {"http://www.teachertube.com/ajax-user/user-videos/rbhagwati2?page=2", kTeachertubeUserPage2},
    {"https://teamtreehouse.com/library/application-overview-2", kTeamTreeHouseVideoPage},
    {"https://teamtreehouse.com/library/deploying-a-react-app", kTeamTreeHouseWorkshopPage},
    {"https://www.play.telecaribe.co/breicok", kTelecaribePage},
    {"https://example.com/telecaribe-props.json", kTelecaribeProps},
    {"https://example.com/telecaribe-player2", kTelecaribePlayer},
    {"https://www.play.telecaribe.co/live", kTelecaribeLivePage},
    {"https://t.me/europa_press/613?embed=1", kTelegramEmbed},
    {"https://t.me/vorposte/29342?embed=1", kTelegramEmbed2},
    {"https://www.theguardian.com/news/audio/2023/nov/03/we-are-just-getting-started-the-plastic-eating-bacteria-that-could-change-the-world-podcast", kGuardianPage},
    {"https://www.theguardian.com/football/series/theguardianswomensfootballweekly", kGuardianListPage},
    {"https://www.theguardian.com/football/series/theguardianswomensfootballweekly?page=1", kGuardianListPage},
    {"https://www.thisoldhouse.com/furniture/21017078/how-to-build-a-storage-bench", kThisOldHouseBcPage},
    {"https://www.thisoldhouse.com/21083431/seaside-transformation-the-westerly-project", kThisOldHouseZypePage},
    {"https://3speak.tv/watch?v=dannyshine/wjgoxyfy", kThreeSpeakPage},
    {"https://3speak.tv/user/theycallmedan", kThreeSpeakUserPage},
    {"http://www.tmz.com/videos/0-cegprt2p/", kTmzPage},
    {"https://www.toutiao.com/video/7505382061495176511/", kToutiaoPage},
    {"https://www.trtworld.com/video/news/turkiye-switches-to-sustainable-tourism-16067690", kTrtWorldPage},
    {"https://www.trtworld.com/video/africa-matters/locals-learning-to-cope-with-rising-tides-of-kenyas-great-lakes-16059545", kTrtWorldYtPage},
    {"https://trueid.id/movie/XYNlDOZZJzL6/pengabdi-setan/", kTrueIdPage},
    {"http://www.tube8.com/teen/kasia-music-video/229795/", kTube8Page},
    {"https://tubitv.com/tv-shows/554628/", kTubiTvPage},
    {"https://tubitv.com/series/300000435/the-saddle-club/season-1", kTubiTvShowPage},
    {"https://www.tvsyd.dk/nyheder/28-10-2019/1930/1930-28-okt-2019?autoplay=1", kTv2DkPage},
    {"https://tv2play.hu/api/search/mintaapak/mintaapak_213_epizod_resz", kTv2HuSearch},
    {"https://cdn.example.com/tv2hu/video.json", kTv2HuVideoJson},
    {"https://www.tv5monde.com/tv/video/65931-baudouin-l-heritage-d-un-roi-baudouin-l-heritage-d-un-roi", kTv5MondePlusPage},
    {"http://www.tvc.ru/video/json/id/74622", kTvcApi},
    {"http://www.tvc.ru/channel/brand/id/29/show/episodes/episode_id/39702/", kTvcArticlePage},
    {"http://www.tvigle.ru/video/sokrat/", kTviglePage},
    {"http://cloud.tvigle.ru/api/play/video/1848932/", kTvigleApi},
    {"http://www.tvn24.pl/wiadomosci-z-kraju,3/oredzie-artura-andrusa,702428.html", kTvn24Page},
    {"https://www.tvopen.gr/watch/101009/nikoskaprabelosdenexoymekanenanasthenhsemethmethmetallaxhomikron", kTvOpenGrWatchPage},
    {"https://cdn.ethnos.gr/embed/100963", kTvOpenGrEmbedPage},
    {"https://example.com/telecaribe-props-live.json", kTelecaribePropsLive},
    {"https://example.com/telecaribe-player-live", kTelecaribeLivePlayer},
};

static bool starts_with(const std::string& s, const std::string& prefix) {
    return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
}

static ExtractContext ctx_for() {
    WebpageFetcher fetch = [](const FetchRequest& req) -> std::optional<FetchResult> {
        if (starts_with(req.url, "https://play.tv2bornholm.dk/controls/AJAX.aspx/specifikVideo"))
            return FetchResult{kTv2DkBornholmApi, req.url};
        if (starts_with(req.url, "https://tv2play.hu/api/streaming-url"))
            return FetchResult{kTv2HuStreamUrl, req.url};
        if (starts_with(req.url, "https://tv2play.hu/api/ribbons/"))
            return FetchResult{kTv2HuSeries, req.url};
        if (starts_with(req.url, "https://playback2.a2d.tv/asset/"))
            return FetchResult{kTv4Asset, req.url};
        if (starts_with(req.url, "https://playback2.a2d.tv/play/"))
            return FetchResult{kTv4Play, req.url};
        if (starts_with(req.url, "https://api.tv5monde.com/player/asset/"))
            return FetchResult{kTv5MondePlusDeferred, req.url};
        if (starts_with(req.url, "https://api.tv5unis.ca/graphql")) {
            auto qi = req.query.find("query");
            if (qi != req.query.end() && qi->second.find("productById") != std::string::npos)
                return FetchResult{kTv5UnisVideoApi, req.url};
            return FetchResult{kTv5UnisApi, req.url};
        }
        if (starts_with(req.url, "https://hmy0rc1bo2.execute-api.ca-central-1.amazonaws.com/graphql"))
            return FetchResult{kTvoApi, req.url};
        if (starts_with(req.url, "https://www.tvopen.gr/templates/data/player"))
            return FetchResult{kTvOpenGrPlayer, req.url};
        if (starts_with(req.url, "https://trueid.id/cmsPostProxy/") ||
            starts_with(req.url, "https://vn.trueid.net/cmsPostProxy/") ||
            starts_with(req.url, "https://trueid.ph/cmsPostProxy/"))
            return FetchResult{kTrueIdStream, req.url};
        if (starts_with(req.url, "https://graph.telewebion.ir/graphql"))
            return FetchResult{kTelewebionApi, req.url};
        if (starts_with(req.url, "https://www.tf1.fr/graphql/web"))
            return FetchResult{kTf1Api, req.url};
        if (starts_with(req.url, "https://api.watch.thechosen.tv/v1/videos/"))
            return FetchResult{kTheChosenApi, req.url};
        if (starts_with(req.url, "https://playout.3qsdn.com/config/"))
            return FetchResult{kThreeQsdnConfig, req.url};
        if (starts_with(req.url, "https://www.thisoldhouse.com/videos/zype/"))
            return FetchResult{"", req.url};
        // Longer prefix first: "player-live" also starts with "player".
        if (starts_with(req.url, "https://example.com/telecaribe-player-live"))
            return FetchResult{kTelecaribeLivePlayer, req.url};
        if (starts_with(req.url, "https://example.com/telecaribe-player"))
            return FetchResult{kTelecaribePlayer, req.url};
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
        if (starts_with(url, "https://www.theguardian.com/football/series/theguardianswomensfootballweekly?page=2"))
            return FetchResult{"", "https://www.theguardian.com/football/series/theguardianswomensfootballweekly"};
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

static std::string fmt_str(const Value& info, size_t i, const char* key) {
    const Value* v = fmt(info, i).find(key);
    return v && v->is_string() ? v->as_string() : "";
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

static const Value* subs_lang(const Value& info, const char* lang) {
    const Value* subs = info.find("subtitles");
    if (!subs) return nullptr;
    return subs->find(lang);
}

static size_t subs_count(const Value& info, const char* lang) {
    const Value* arr = subs_lang(info, lang);
    return arr && arr->is_array() ? arr->as_array().size() : 0;
}

int main() {
    auto ctx = ctx_for();

    {
        auto info = extract_url("http://www.tagesschau.de/multimedia/video/video-102143.html", ctx);
        CHECK_EQ(info_str(info, "id"), "video-102143");
        CHECK_EQ(info_str(info, "title"), "Regierungsumbildung in Athen: Neue Minister in Griechenland vereidigt");
        CHECK_NEAR(info_num(info, "duration"), 138, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1672650000, 0.001);
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/tag.jpg");
        CHECK_EQ(info_str(info, "description"), "Tagesschau OG description here");
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/tag/master.m3u8");
        CHECK_EQ(fmt_str(info, 0, "format_id"), "hls");
        CHECK_EQ(fmt_str(info, 0, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp4");
    }
    {
        auto info = extract_url("http://www.tagesschau.de/multimedia/audio/audio-29417.html", ctx);
        CHECK_EQ(info_str(info, "id"), "audio-29417");
        CHECK_NEAR(info_num(info, "duration"), 932, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1679475600, 0.001);
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/tag/audio.mp3");
        CHECK_EQ(fmt_str(info, 0, "vcodec"), "none");
    }
    {
        auto info = extract_url("http://www.teachertube.com/viewVideo.php?video_id=339997", ctx);
        CHECK_EQ(info_str(info, "id"), "339997");
        CHECK_EQ(info_str(info, "title"), "Measures of dispersion from a frequency table");
        CHECK_EQ(info_str(info, "description"), "Measures of dispersion from a frequency table");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/tt.jpg");
        CHECK_EQ(fmt_count(info), 2u);
        // Python iterates a set here (order varies run to run); the C++
        // port dedupes in findall order. Assert the set, not the order.
        std::set<std::string> urls;
        for (size_t i = 0; i < 2; ++i) {
            urls.insert(fmt_str(info, i, "url"));
            CHECK_NEAR(info_num(fmt(info, i), "quality"), 2, 0.001);
        }
        CHECK(urls.count("https://cdn.example.com/tt.mp4") == 1u);
        CHECK(urls.count("https://cdn.example.com/tt-alt.mp4") == 1u);
    }
    {
        auto info = extract_url("http://www.teachertube.com/user/profile/rbhagwati2", ctx);
        CHECK_EQ(info_str(info, "id"), "rbhagwati2");
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(entry_count(info), 3u);
        CHECK_EQ(entry_str(info, 0, "ie_key"), "TeacherTube");
        CHECK_EQ(entry_str(info, 0, "url"), "https://www.teachertube.com/video/some-title-123");
        CHECK_EQ(entry_str(info, 2, "url"), "https://www.teachertube.com/video/other-title-789");
    }
    {
        auto info = extract_url("https://teamtreehouse.com/library/application-overview-2", ctx);
        CHECK_EQ(info_str(info, "id"), "application-overview-2");
        CHECK_EQ(info_str(info, "title"), "Application Overview");
        CHECK_EQ(info_str(info, "description"), "TeamTreeHouse video description here");
        CHECK_NEAR(info_num(info, "duration"), 30, 0.001);
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/tth.mp4");
        const Value* hh = fmt(info, 0).find("http_headers");
        CHECK(hh != nullptr);
        const Value* ref = hh ? hh->find("Referer") : nullptr;
        CHECK(ref != nullptr && ref->is_string() &&
              ref->as_string() == "https://teamtreehouse.com/library/application-overview-2");
        CHECK(info_is_null(info, "thumbnail"));
    }
    {
        auto info = extract_url("https://teamtreehouse.com/library/deploying-a-react-app", ctx);
        CHECK_EQ(info_str(info, "id"), "deploying-a-react-app");
        CHECK_EQ(info_str(info, "title"), "Deploying a React App");
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "url"), "https://teamtreehouse.com/library/introduction-to-react");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "TeamTreeHouse");
        CHECK(entry(info, 0).find("_type") != nullptr &&
              entry(info, 0).find("_type")->as_string() == "url_transparent");
        CHECK_EQ(entry_str(info, 1, "url"), "https://teamtreehouse.com/library/deploying-react-app-2");
    }
    {
        auto info = extract_url("https://www.play.telecaribe.co/breicok", ctx);
        CHECK_EQ(info_str(info, "id"), "breicok");
        CHECK_EQ(info_str(info, "title"), "Breicok");
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "url"), "https://cdn.example.com/tc1.mp4");
        CHECK_EQ(entry_str(info, 1, "url"), "https://cdn.example.com/tc2.mp4");
    }
    {
        auto info = extract_url("https://www.play.telecaribe.co/live", ctx);
        CHECK_EQ(info_str(info, "id"), "live");
        CHECK_EQ(info_str(info, "title"), "Senal en vivo");
        CHECK(info.find("is_live") != nullptr && info.find("is_live")->is_bool() &&
              info.find("is_live")->as_bool());
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/tc-live.m3u8");
    }

    {
        auto info = extract_url("https://t.me/europa_press/613", ctx);
        CHECK_EQ(info_str(info, "id"), "613");
        CHECK_EQ(info_str(info, "title"), "Some description text here");
        CHECK_EQ(info_str(info, "description"), "Some description text here");
        CHECK_EQ(info_str(info, "channel"), "Europa Press");
        CHECK_EQ(info_str(info, "channel_id"), "europa_press");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/tg.jpg");
        CHECK_NEAR(info_num(info, "timestamp"), 1635595200, 0.001);
        CHECK_NEAR(info_num(info, "duration"), 61, 0.001);
        CHECK_EQ(info_str(info, "webpage_url"), "https://t.me/europa_press/613?single=True");
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/tg.mp4");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp4");
    }
    {
        auto info = extract_url("https://t.me/vorposte/29342", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "vorposte-29342");
        CHECK_EQ(info_str(info, "title"), "Vorpost 29342");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "id"), "29342");
        CHECK_EQ(entry_str(info, 1, "id"), "29343");
        CHECK_NEAR(info_num(entry(info, 0), "duration"), 33, 0.001);
        CHECK_NEAR(info_num(entry(info, 1), "duration"), 35, 0.001);
    }
    {
        auto info = extract_url("http://www.telewebion.ir/episode/0x1b3139c/", ctx);
        CHECK_EQ(info_str(info, "id"), "0x1b3139c");
        CHECK_EQ(info_str(info, "title"), "Telewebion Episode Title");
        CHECK_EQ(info_str(info, "series"), "Football Plus");
        CHECK_EQ(info_str(info, "series_id"), "0x1b2505c");
        CHECK_EQ(info_str(info, "channel"), "Channel 3");
        CHECK_EQ(info_str(info, "channel_id"), "0x1b1a761");
        CHECK_EQ(info_str(info, "channel_url"), "https://telewebion.ir/live/tv3");
        CHECK_NEAR(info_num(info, "release_timestamp"), 1425538814, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1425542014, 0.001);
        CHECK_NEAR(info_num(info, "duration"), 420, 0.001);
        CHECK_NEAR(info_num(info, "view_count"), 1234, 0.001);
        CHECK_EQ(info_str(info, "thumbnail"), "https://static.telewebion.ir/episodeImages/YjFhM2MxMDBkMDNiZTU0MjE5YjQ3ZDY0Mjk1ZDE0ZmUwZWU3OTE3OWRmMDAyODNhNzNkNjdmMWMzMWIyM2NmMA/default");
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdna.telewebion.ir/tv3/episode/0x1b3139c/playlist.m3u8");
        CHECK_EQ(fmt_str(info, 0, "format_id"), "hls");
    }
    {
        auto info = extract_url("test:", ctx);
        CHECK_EQ(info_str(info, "id"), ":test");
        CHECK_EQ(info_str(info, "title"), "");
        CHECK_EQ(info_str(info, "url"), "test:");
    }
    {
        auto info = extract_url("https://www.tf1.fr/tmc/quotidien-avec-yann-barthes/videos/quotidien-premiere-partie-11-juin-2019.html", ctx);
        CHECK_EQ(info_str(info, "_type"), "url_transparent");
        CHECK_EQ(info_str(info, "id"), "13641379");
        CHECK_EQ(info_str(info, "url"), "wat:13641379");
        CHECK_EQ(info_str(info, "title"), "TF1 Video Title Here");
        CHECK_EQ(info_str(info, "description"), "TF1 video description here");
        CHECK_EQ(info_str(info, "series"), "Quotidien avec Yann Barthes");
        CHECK_NEAR(info_num(info, "duration"), 1738, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1560247200, 0.001);
        CHECK_NEAR(info_num(info, "season_number"), 3, 0.001);
        CHECK_NEAR(info_num(info, "episode_number"), 21, 0.001);
        CHECK_EQ(arr_str(info, "tags", 0), "integral");
        CHECK_EQ(arr_str(info, "tags", 2), "Replay");
        const Value* thumbs = info.find("thumbnails");
        CHECK(thumbs != nullptr && thumbs->is_array() && thumbs->as_array().size() == 1u);
        CHECK_EQ(thumb_url(info, 0), "https://photos.tf1.fr/1280/720/tf1-thumb.jpg");
    }
    {
        auto info = extract_url("https://watch.thechosen.tv/video/184683594325", ctx);
        CHECK_EQ(info_str(info, "id"), "184683594325");
        CHECK_EQ(info_str(info, "title"), "Season 3 Episode 2: Two by Two");
        CHECK_EQ(info_str(info, "description"), "The Chosen description here");
        CHECK_NEAR(info_num(info, "duration"), 4212, 0.001);
        CHECK_EQ(fmt_count(info), 4u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "800");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "2500");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "v720");
        CHECK_EQ(fmt_str(info, 3, "format_id"), "v360");
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/chosen-small.jpg");
        CHECK_EQ(thumb_url(info, 1), "https://cdn.example.com/chosen-large.jpg");
        const Value* t0 = info.find("thumbnails");
        CHECK(t0 != nullptr && t0->as_array()[0].find("id") != nullptr &&
              t0->as_array()[0].find("id")->as_string() == "small");
    }
    {
        auto info = extract_url("https://www.theguardian.com/news/audio/2023/nov/03/we-are-just-getting-started-the-plastic-eating-bacteria-that-could-change-the-world-podcast", ctx);
        CHECK_EQ(info_str(info, "id"), "we-are-just-getting-started-the-plastic-eating-bacteria-that-could-change-the-world-podcast");
        CHECK_EQ(info_str(info, "title"), "Guardian Podcast Title Here");
        CHECK_EQ(info_str(info, "description"), "Guardian podcast description here");
        CHECK_EQ(info_str(info, "creator"), "Stephen Buranyi");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/guardian.jpg");
        CHECK_EQ(info_str(info, "release_date"), "20231103");
        CHECK_EQ(info_str(info, "url"), "https://cdn.example.com/guardian.mp3");
    }
    {
        auto info = extract_url("https://www.theguardian.com/football/series/theguardianswomensfootballweekly", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "theguardianswomensfootballweekly");
        CHECK_EQ(info_str(info, "title"), "The Guardian Women's Football Weekly");
        CHECK_EQ(info_str(info, "description"), "Guardian series description here");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "ie_key"), "TheGuardianPodcast");
        CHECK_EQ(entry_str(info, 0, "url"), "https://www.theguardian.com/football/audio/2023/nov/06/episode-one");
        CHECK_EQ(entry_str(info, 1, "url"), "https://www.theguardian.com/football/audio/2023/oct/30/episode-two");
    }
    {
        auto info = extract_url("https://www.thisoldhouse.com/furniture/21017078/how-to-build-a-storage-bench", ctx);
        CHECK_EQ(info_str(info, "_type"), "url");
        CHECK_EQ(info_str(info, "ie_key"), "BrightcoveNew");
        CHECK_EQ(info_str(info, "id"), "6325298523112");
        CHECK_EQ(info_str(info, "url"), "https://players.brightcove.net/6314471934001/default_default/index.html?videoId=6325298523112#__youtubedl_smuggle=%7B%22referrer%22%3A+%22https%3A%2F%2Fwww.thisoldhouse.com%2Ffurniture%2F21017078%2Fhow-to-build-a-storage-bench%22%7D");
    }
    {
        auto info = extract_url("https://www.thisoldhouse.com/21083431/seaside-transformation-the-westerly-project", ctx);
        CHECK_EQ(info_str(info, "_type"), "url");
        CHECK_EQ(info_str(info, "ie_key"), "Zype");
        CHECK_EQ(info_str(info, "id"), "0123456789abcdef01234567");
        CHECK_EQ(info_str(info, "url"), "https://www.thisoldhouse.com/videos/zype/0123456789abcdef01234567");
    }
    {
        auto info = extract_url("https://playout.3qsdn.com/7201c779-6b3c-11e7-a40e-002590c750be", ctx);
        CHECK_EQ(info_str(info, "id"), "7201c779-6b3c-11e7-a40e-002590c750be");
        CHECK_EQ(info_str(info, "title"), "Video Ads");
        CHECK_EQ(info_str(info, "description"), "Video Ads Demo");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/3q.jpg");
        CHECK_NEAR(info_num(info, "timestamp"), 1500249603, 0.001);
        CHECK_NEAR(info_num(info, "duration"), 888.032, 0.001);
        CHECK(info.find("is_live") != nullptr && info.find("is_live")->is_bool() &&
              !info.find("is_live")->as_bool());
        CHECK_EQ(fmt_count(info), 4u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "hls-2500");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "http-mp4-720p");
        CHECK_EQ(fmt_str(info, 3, "format_id"), "http-mp4-360p");
        CHECK_NEAR(info_num(fmt(info, 2), "width"), 1280, 0.001);
        CHECK_NEAR(info_num(fmt(info, 3), "width"), 640, 0.001);
        CHECK_EQ(subs_count(info, "eng"), 1u);
        const Value* subs = subs_lang(info, "eng");
        CHECK(subs != nullptr && subs->as_array()[0].find("url") != nullptr &&
              subs->as_array()[0].find("url")->as_string() == "https://cdn.example.com/3q-en.vtt");
        const Value* fsf = info.find("_format_sort_fields");
        CHECK(fsf != nullptr && fsf->is_array() && fsf->as_array().size() == 2u);
    }
    {
        auto ctx2 = ctx_for();
        auto entries = threeqsdn_extract_from_webpage(ctx2, "https://example.com/threeqsdn-page", kThreeQsdnEmbedPage);
        CHECK_EQ(entries.size(), 1u);
        CHECK_EQ(info_str(entries[0], "_type"), "url_transparent");
        CHECK_EQ(info_str(entries[0], "ie_key"), "ThreeQSDN");
        CHECK_EQ(info_str(entries[0], "uploader"), "example.com");
        CHECK_EQ(info_str(entries[0], "url"), "https://playout.3qsdn.com/7201c779-6b3c-11e7-a40e-002590c750be");
    }


    {
        auto info = extract_url("https://3speak.tv/watch?v=dannyshine/wjgoxyfy", ctx);
        CHECK_EQ(info_str(info, "id"), "wjgoxyfy");
        CHECK_EQ(info_str(info, "title"), "Can People who took the Vax think Critically");
        CHECK_EQ(info_str(info, "uploader"), "dannyshine");
        CHECK_EQ(info_str(info, "description"), "ThreeSpeak video description here");
        CHECK_EQ(arr_str(info, "tags", 0), "sex");
        CHECK_EQ(arr_str(info, "tags", 1), "covid");
        CHECK_EQ(arr_str(info, "tags", 2), "comedy");
        CHECK_EQ(info_str(info, "thumbnail"), "https://img.3speakcontent.co/wjgoxyfy/thumbnails/default.png");
        CHECK_EQ(info_str(info, "upload_date"), "20211021");
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "https-800");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "https-2500");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "https-mp4");
        CHECK_EQ(fmt_str(info, 2, "url"), "https://threespeakvideo.b-cdn.net/wjgoxyfy/video.mp4");
        CHECK_NEAR(info_num(fmt(info, 2), "duration"), 2703.867, 0.001);
        CHECK_NEAR(info_num(fmt(info, 2), "filesize"), 1620054781, 0.001);
        CHECK_NEAR(info_num(fmt(info, 2), "quality"), 11, 0.001);
        CHECK_EQ(fmt_str(info, 2, "format_note"), "Original file");
    }
    {
        auto info = extract_url("https://3speak.tv/user/theycallmedan", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "theycallmedan");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "ie_key"), "ThreeSpeak");
        CHECK_EQ(entry_str(info, 0, "url"), "https://3speak.tv/watch?v=dannyshine/wjgoxyfy");
        CHECK_EQ(entry_str(info, 1, "url"), "https://3speak.tv/watch?v=dannyshine/abcdefg");
    }
    {
        auto info = extract_url("http://www.tmz.com/videos/0-cegprt2p/", ctx);
        CHECK_EQ(info_str(info, "id"), "http://www.tmz.com/videos/0-cegprt2p/");
        CHECK_EQ(info_str(info, "title"), "TMZ Video Title Here");
        CHECK_EQ(info_str(info, "description"), "TMZ description here");
        CHECK_EQ(info_str(info, "url"), "https://cdn.example.com/tmz.mp4");
        CHECK_NEAR(info_num(info, "duration"), 772, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1467799200, 0.001);
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/tmz.jpg");
    }
    {
        auto info = extract_url("https://www.toutiao.com/video/7505382061495176511/", ctx);
        CHECK_EQ(info_str(info, "id"), "7505382061495176511");
        CHECK_EQ(info_str(info, "title"), "Toutiao Video Title Here");
        CHECK_NEAR(info_num(info, "comment_count"), 5, 0.001);
        CHECK_NEAR(info_num(info, "like_count"), 10, 0.001);
        CHECK_NEAR(info_num(info, "release_timestamp"), 1747483344, 0.001);
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/toutiao-poster.jpg");
        CHECK_EQ(info_str(info, "uploader"), "Toutiao Uploader");
        CHECK_EQ(info_str(info, "uploader_id"), "MS4wLjABAAAAeateBb9Su8I3MJOZozmvyzWktmba5LMlliRDz1KffnM");
        CHECK_NEAR(info_num(info, "view_count"), 100, 0.001);
        CHECK_NEAR(info_num(info, "duration"), 9.753, 0.001);
        CHECK_EQ(info_str(info, "webpage_url"), "https://www.toutiao.com/video/7505382061495176511/");
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/toutiao-720.mp4");
        CHECK_EQ(fmt_str(info, 0, "format_id"), "720p");
        CHECK_NEAR(info_num(fmt(info, 0), "tbr"), 2500.0, 0.001);
        CHECK_EQ(fmt_str(info, 0, "acodec"), "aac");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp4");
        CHECK_NEAR(info_num(fmt(info, 0), "height"), 720, 0.001);
        CHECK_NEAR(info_num(fmt(info, 0), "width"), 1280, 0.001);
        CHECK_NEAR(info_num(fmt(info, 0), "fps"), 30, 0.001);
        CHECK_NEAR(info_num(fmt(info, 0), "filesize"), 12345, 0.001);
        CHECK_EQ(fmt_str(info, 0, "vcodec"), "h264");
    }
    {
        auto info = extract_url("https://www.trtworld.com/video/news/turkiye-switches-to-sustainable-tourism-16067690", ctx);
        CHECK_EQ(info_str(info, "id"), "16067690");
        CHECK_EQ(info_str(info, "title"), "Turkiye switches to sustainable tourism");
        CHECK_EQ(info_str(info, "description"), "TRT description here");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/trt.jpg");
        CHECK_NEAR(info_num(info, "release_timestamp"), 1701511200, 0.001);
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "800");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "2500");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "");
        CHECK_EQ(fmt_str(info, 2, "url"), "https://cdn.example.com/trt-ott.m3u8");
        CHECK(info_is_null(fmt(info, 2), "ext"));
    }
    {
        auto info = extract_url("https://www.trtworld.com/video/africa-matters/locals-learning-to-cope-with-rising-tides-of-kenyas-great-lakes-16059545", ctx);
        CHECK_EQ(info_str(info, "_type"), "url");
        CHECK_EQ(info_str(info, "ie_key"), "Youtube");
        CHECK_EQ(info_str(info, "url"), "zEns2dWl00w");
    }
    {
        auto info = extract_url("https://trueid.id/movie/XYNlDOZZJzL6/pengabdi-setan/", ctx);
        CHECK_EQ(info_str(info, "id"), "XYNlDOZZJzL6");
        CHECK_EQ(info_str(info, "display_id"), "pengabdi-setan");
        CHECK_EQ(info_str(info, "title"), "Pengabdi Setan");
        CHECK_EQ(info_str(info, "description"), "TrueID description here");
        CHECK_NEAR(info_num(info, "timestamp"), 1600250400, 0.001);
        CHECK_NEAR(info_num(info, "release_timestamp"), 1593511200, 0.001);
        CHECK_NEAR(info_num(info, "release_year"), 1982, 0.001);
        CHECK_NEAR(info_num(info, "age_limit"), 7, 0.001);
        CHECK_EQ(arr_str(info, "cast", 0), "Actor One");
        CHECK_EQ(arr_str(info, "cast", 1), "Director One");
        CHECK_EQ(arr_str(info, "categories", 0), "Film Indonesia");
        CHECK_EQ(arr_str(info, "categories", 1), "Horror");
        CHECK_NEAR(info_num(info, "view_count"), 100, 0.001);
        CHECK_NEAR(info_num(info, "like_count"), 5, 0.001);
        CHECK_NEAR(info_num(info, "average_rating"), 4, 0.001);
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "800");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "2500");
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/trueid.jpg");
        const Value* t0 = info.find("thumbnails");
        CHECK(t0 != nullptr && t0->as_array()[0].find("id") != nullptr &&
              t0->as_array()[0].find("id")->as_string() == "thumb1");
    }
    {
        auto info = extract_url("http://www.tube8.com/teen/kasia-music-video/229795/", ctx);
        CHECK_EQ(info_str(info, "id"), "229795");
        CHECK_EQ(info_str(info, "display_id"), "kasia-music-video");
        CHECK_EQ(info_str(info, "title"), "Kasia music video");
        CHECK_EQ(info_str(info, "description"), "hot teen Kasia grinding");
        CHECK_EQ(info_str(info, "uploader"), "unknown");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/tube8.jpg");
        CHECK_NEAR(info_num(info, "duration"), 230, 0.001);
        CHECK_NEAR(info_num(info, "age_limit"), 18, 0.001);
        CHECK_EQ(arr_str(info, "categories", 0), "Teen");
        CHECK_EQ(arr_str(info, "tags", 0), "dancing");
        CHECK_NEAR(info_num(info, "like_count"), 10, 0.001);
        CHECK_NEAR(info_num(info, "dislike_count"), 2, 0.001);
        CHECK_NEAR(info_num(info, "view_count"), 1234, 0.001);
        CHECK_NEAR(info_num(info, "comment_count"), 5, 0.001);
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "720p");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/tube8-720.mp4");
        CHECK_NEAR(info_num(fmt(info, 0), "height"), 720, 0.001);
        CHECK_EQ(fmt_str(info, 1, "format_id"), "");
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/tube8.mp4");
    }
    {
        auto info = extract_url("https://tubitv.com/tv-shows/554628/s01-e01-rise-of-the-snakes", ctx);
        CHECK_EQ(info_str(info, "id"), "554628");
        CHECK_EQ(info_str(info, "title"), "S01:E01 - Rise of the Snakes");
        CHECK_EQ(info_str(info, "episode"), "Rise of the Snakes");
        CHECK_NEAR(info_num(info, "episode_number"), 1, 0.001);
        CHECK_NEAR(info_num(info, "season_number"), 1, 0.001);
        CHECK_EQ(info_str(info, "description"), "TubiTv description here");
        CHECK_NEAR(info_num(info, "duration"), 1376, 0.001);
        CHECK_EQ(info_str(info, "uploader_id"), "2a9273e728c510d22aa5c57d0646810b");
        CHECK_NEAR(info_num(info, "release_year"), 2011, 0.001);
        CHECK_EQ(thumb_url(info, 0), "https://canvas-lb.tubitv.com/tubi.jpg");
        CHECK_EQ(fmt_count(info), 4u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "hlsv3-800");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "hlsv3-2500");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "dash-v720");
        CHECK_EQ(fmt_str(info, 3, "format_id"), "dash-v360");
        CHECK_EQ(subs_count(info, "English"), 1u);
        const Value* subs = subs_lang(info, "English");
        CHECK(subs != nullptr && subs->as_array()[0].find("url") != nullptr &&
              subs->as_array()[0].find("url")->as_string() == "https://cdn.example.com/tubi-en.vtt");
    }
    {
        auto info = extract_url("https://tubitv.com/series/300000435/the-saddle-club/season-1", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "the-saddle-club-season-1");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "ie_key"), "TubiTv");
        CHECK_EQ(entry_str(info, 0, "url"), "https://tubitv.com/tv-shows/111/");
        CHECK_EQ(entry_str(info, 1, "url"), "https://tubitv.com/tv-shows/222/");
        CHECK_NEAR(info_num(entry(info, 0), "season_number"), 1, 0.001);
        CHECK_NEAR(info_num(entry(info, 0), "episode_number"), 1, 0.001);
        CHECK_NEAR(info_num(entry(info, 1), "episode_number"), 2, 0.001);
    }


    {
        auto info = extract_url("https://www.tvsyd.dk/nyheder/28-10-2019/1930/1930-28-okt-2019?autoplay=1#player", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "1930-28-okt-2019");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "ie_key"), "JWPlatform");
        CHECK_EQ(entry_str(info, 0, "url"), "jwplatform:sPp5z21q");
        CHECK_EQ(entry_str(info, 1, "url"), "jwplatform:oD9cyq0m");
    }
    {
        auto info = extract_url("http://play.tv2bornholm.dk/?area=specifikTV&id=781021", ctx);
        CHECK_EQ(info_str(info, "id"), "781021");
        CHECK_EQ(info_str(info, "title"), "Bornholm Title");
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/born.m3u8");
        CHECK_EQ(fmt_str(info, 0, "format_id"), "hls");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp4");
        CHECK_EQ(fmt_str(info, 0, "protocol"), "m3u8_native");
    }
    {
        auto info = extract_url("https://tv2play.hu/mintaapak/mintaapak_213_epizod_resz", ctx);
        CHECK_EQ(info_str(info, "id"), "249240");
        CHECK_EQ(info_str(info, "title"), "Mintaapak - 213. epizod");
        CHECK_EQ(info_str(info, "series"), "Mintaapak");
        CHECK_NEAR(info_num(info, "duration"), 2164, 0.001);
        CHECK_EQ(info_str(info, "description"), "TV2Hu description here");
        CHECK_EQ(info_str(info, "thumbnail"), "https://tv2play.hu/thumb.jpg");
        CHECK_EQ(info_str(info, "release_date"), "20210825");
        CHECK_NEAR(info_num(info, "season_number"), 1, 0.001);
        CHECK_NEAR(info_num(info, "episode_number"), 213, 0.001);
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "800");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "2500");
    }
    {
        auto info = extract_url("https://tv2play.hu/szalag/59?rendezes=nepszeruseg", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "59");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "ie_key"), "TV2Hu");
        CHECK_EQ(entry_str(info, 0, "id"), "mintaapak/mintaapak_213_epizod_resz");
        CHECK_EQ(entry_str(info, 0, "url"), "https://tv2play.hu/mintaapak/mintaapak_213_epizod_resz");
        CHECK_EQ(entry_str(info, 1, "url"), "https://tv2play.hu/taxi_2");
    }
    {
        auto info = extract_url("http://www.tv4.se/kalla-fakta/klipp/kalla-fakta-5-english-subtitles-2491650", ctx);
        CHECK_EQ(info_str(info, "id"), "2491650");
        CHECK_EQ(info_str(info, "title"), "Kalla Fakta 5 (english subtitles)");
        CHECK_EQ(info_str(info, "description"), "2491650");
        CHECK_EQ(info_str(info, "series"), "Kalla fakta");
        CHECK_NEAR(info_num(info, "duration"), 1335, 0.001);
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/tv4.jpg");
        CHECK_NEAR(info_num(info, "timestamp"), 1385373600, 0.001);
        const Value* tv4_live = info.find("is_live");
        CHECK(tv4_live != nullptr && tv4_live->is_bool() && !tv4_live->as_bool());
        CHECK_NEAR(info_num(info, "season_number"), 1, 0.001);
        CHECK_EQ(info_str(info, "episode"), "Episode 5");
        CHECK_NEAR(info_num(info, "episode_number"), 5, 0.001);
        CHECK_EQ(fmt_count(info), 4u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "hls-2500");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "dash-v720");
        CHECK_EQ(fmt_str(info, 3, "format_id"), "dash-v360");
    }
    {
        auto info = extract_url("https://www.tv5monde.com/tv/video/65931-baudouin-l-heritage-d-un-roi-baudouin-l-heritage-d-un-roi", ctx);
        CHECK_EQ(info_str(info, "id"), "ABCDEFGHIJ_1234567");
        CHECK_EQ(info_str(info, "display_id"), "65931-baudouin-l-heritage-d-un-roi-baudouin-l-heritage-d-un-roi");
        CHECK_EQ(info_str(info, "title"), "Baudouin, l'heritage d'un roi");
        CHECK_EQ(info_str(info, "description"), "TV5MondePlus summary description here");
        CHECK_EQ(info_str(info, "episode"), "Baudouin Title");
        CHECK_EQ(info_str(info, "series"), "Baudouin Series");
        CHECK_NEAR(info_num(info, "timestamp"), 1706641242, 0.001);
        CHECK_NEAR(info_num(info, "duration"), 4842, 0.001);
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/tv5.jpg");
        CHECK_EQ(fmt_count(info), 4u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "hls-2500");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "hls");
        CHECK_EQ(fmt_str(info, 2, "url"), "https://cdn.example.com/tv5/materials/ABCDEFGHIJ_1234567/deferred.m3u8");
        CHECK_EQ(fmt_str(info, 3, "format_id"), "hls");
        CHECK_EQ(fmt_str(info, 3, "url"), "https://cdn.example.com/tv5/materials/ABCDEFGHIJ_1234567/deferred.m3u8");
        CHECK_EQ(subs_count(info, "fra"), 1u);
        const Value* fra = subs_lang(info, "fra");
        CHECK(fra != nullptr && fra->as_array()[0].find("url") != nullptr &&
              fra->as_array()[0].find("url")->as_string() == "https://cdn.example.com/tv5-fr.vtt");
    }
    {
        auto info = extract_url("https://www.tv5unis.ca/videos/bande-annonces/144041", ctx);
        CHECK_EQ(info_str(info, "id"), "56862325352147149dce0ae139afced6");
        const Value* olds = info.find("_old_archive_ids");
        CHECK(olds != nullptr && olds->as_array().size() == 1 &&
              olds->as_array()[0].as_string() == "limelightmedia 56862325352147149dce0ae139afced6");
        CHECK_NEAR(info_num(info, "age_limit"), 0, 0.001);
        CHECK_EQ(info_str(info, "title"), "Antigone");
        CHECK_EQ(info_str(info, "description"), "TV5Unis video description here");
        CHECK_NEAR(info_num(info, "duration"), 61, 0.001);
        CHECK_EQ(info_str(info, "series"), "Collection Title");
        CHECK_EQ(arr_str(info, "tags", 0), "drama");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "800");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "2500");
    }
    {
        auto info = extract_url("https://www.tv5unis.ca/videos/watatatow/saisons/11/episodes/1", ctx);
        CHECK_EQ(info_str(info, "id"), "2c06e4af20f0417b86c2536825287690");
        const Value* olds = info.find("_old_archive_ids");
        CHECK(olds != nullptr && olds->as_array().size() == 1 &&
              olds->as_array()[0].as_string() == "limelightmedia 2c06e4af20f0417b86c2536825287690");
        CHECK_NEAR(info_num(info, "age_limit"), 8, 0.001);
        CHECK_EQ(info_str(info, "title"), "Watatatow Episode");
        CHECK_EQ(info_str(info, "description"), "TV5Unis series description here");
        CHECK_NEAR(info_num(info, "duration"), 1440, 0.001);
        CHECK_NEAR(info_num(info, "season_number"), 11, 0.001);
        CHECK_NEAR(info_num(info, "episode_number"), 1, 0.001);
        CHECK_EQ(info_str(info, "series"), "Watatatow");
        CHECK_EQ(arr_str(info, "tags", 0), "kids");
        CHECK_EQ(arr_str(info, "tags", 1), "series");
        CHECK_EQ(fmt_count(info), 2u);
    }
    {
        auto info = extract_url("http://www.tvc.ru/video/iframe/id/74622/isPlay/false/id_stat/channel/?acc_video_id=/channel/brand/id/17/show/episodes/episode_id/39702", ctx);
        CHECK_EQ(info_str(info, "id"), "74622");
        CHECK_EQ(info_str(info, "title"), "TVC Title Here");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/tvc.jpg");
        CHECK_NEAR(info_num(info, "duration"), 1122, 0.001);
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "720p");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/cdnvideo/720p-abc/tvc-720.mp4");
        CHECK_NEAR(info_num(fmt(info, 0), "width"), 1280, 0.001);
        CHECK_NEAR(info_num(fmt(info, 0), "height"), 720, 0.001);
        CHECK_NEAR(info_num(fmt(info, 0), "tbr"), 2500, 0.001);
        CHECK_EQ(fmt_str(info, 1, "format_id"), "360p");
        CHECK_NEAR(info_num(fmt(info, 1), "tbr"), 800, 0.001);
    }
    {
        auto info = extract_url("http://www.tvc.ru/channel/brand/id/29/show/episodes/episode_id/39702/", ctx);
        CHECK_EQ(info_str(info, "_type"), "url_transparent");
        CHECK_EQ(info_str(info, "ie_key"), "TVC");
        CHECK_EQ(info_str(info, "url"), "http://www.tvc.ru/video/iframe/id/74622/isPlay/false/id_stat/channel/?acc_video_id=/channel/brand/id/17/show/episodes/episode_id/39702");
        CHECK_EQ(info_str(info, "title"), "TVC Article Title Here");
        CHECK_EQ(info_str(info, "description"), "TVC article description here");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/tvc-article.jpg");
    }
    {
        auto info = extract_url("http://www.tvigle.ru/video/sokrat/", ctx);
        CHECK_EQ(info_str(info, "id"), "1848932");
        CHECK_EQ(info_str(info, "display_id"), "sokrat");
        CHECK_EQ(info_str(info, "title"), "Tvigle Title Here");
        CHECK_EQ(info_str(info, "description"), "Tvigle description here");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/tvigle.jpg");
        CHECK_NEAR(info_num(info, "duration"), 6586.0, 0.001);
        CHECK_NEAR(info_num(info, "age_limit"), 12, 0.001);
        CHECK_EQ(fmt_count(info), 6u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "hls-2500");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "dash-v720");
        CHECK_EQ(fmt_str(info, 3, "format_id"), "dash-v360");
        CHECK_EQ(fmt_str(info, 4, "format_id"), "mp4-720p");
        CHECK_EQ(fmt_str(info, 4, "url"), "https://cdn.example.com/tvigle-720.mp4");
        CHECK_EQ(fmt_str(info, 4, "vcodec"), "mp4");
        CHECK_NEAR(info_num(fmt(info, 4), "height"), 720, 0.001);
        CHECK_NEAR(info_num(fmt(info, 4), "filesize"), 123456, 0.001);
        CHECK_EQ(fmt_str(info, 5, "format_id"), "mp4-360p");
        CHECK_NEAR(info_num(fmt(info, 5), "filesize"), 65432, 0.001);
    }
    {
        auto info = extract_url("http://www.tvn24.pl/wiadomosci-z-kraju,3/oredzie-artura-andrusa,702428.html", ctx);
        CHECK_EQ(info_str(info, "id"), "1584444");
        CHECK_EQ(info_str(info, "title"), "TVN24 Title Here");
        CHECK_EQ(info_str(info, "description"), "TVN24 description here");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/tvn24.jpg");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "720p");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/tvn24-720.mp4");
        CHECK_NEAR(info_num(fmt(info, 0), "height"), 720, 0.001);
        CHECK_EQ(fmt_str(info, 1, "format_id"), "480p");
        CHECK_NEAR(info_num(fmt(info, 1), "height"), 480, 0.001);
    }
    {
        auto info = extract_url("https://www.tvo.org/video/how-can-ontario-survive-the-trade-war", ctx);
        CHECK_EQ(info_str(info, "_type"), "url_transparent");
        CHECK_EQ(info_str(info, "ie_key"), "BrightcoveNew");
        CHECK_EQ(info_str(info, "url"), "https://players.brightcove.net/18140038001/default_default/index.html?videoId=6377531034112#__youtubedl_smuggle=%7B%22geo_countries%22%3A+%5B%22CA%22%5D%7D");
        CHECK_EQ(info_str(info, "display_id"), "how-can-ontario-survive-the-trade-war");
        CHECK_EQ(info_str(info, "episode_id"), "how-can-ontario-survive-the-trade-war");
        CHECK_EQ(info_str(info, "title"), "How Can Ontario Survive the Trade War?");
        CHECK_EQ(arr_str(info, "categories", 0), "Documentaries");
        CHECK_EQ(info_str(info, "description"), "TVO description here");
        CHECK_NEAR(info_num(info, "duration"), 3531, 0.001);
        CHECK_EQ(info_str(info, "episode"), "How Can Ontario Survive the Trade War?");
        CHECK_NEAR(info_num(info, "episode_number"), 1, 0.001);
        CHECK_NEAR(info_num(info, "season_number"), 1, 0.001);
        CHECK_EQ(info_str(info, "series"), "TVO at AMO");
        CHECK_EQ(info_str(info, "series_id"), "tvo-at-amo");
        CHECK_EQ(arr_str(info, "tags", 0), "ontario");
        CHECK_EQ(arr_str(info, "tags", 1), "trade");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/tvo.jpg");
        CHECK_NEAR(info_num(info, "timestamp"), 1756980000, 0.001);
    }
    {
        auto info = extract_url("https://www.tvopen.gr/watch/101009/nikoskaprabelosdenexoymekanenanasthenhsemethmethmetallaxhomikron", ctx);
        CHECK_EQ(info_str(info, "id"), "101009");
        CHECK_EQ(info_str(info, "display_id"), "nikoskaprabelosdenexoymekanenanasthenhsemethmethmetallaxhomikron");
        CHECK_EQ(info_str(info, "title"), "TVOpenGr Title Here");
        CHECK_EQ(info_str(info, "description"), "TVOpenGr JSON-LD description");
        CHECK_NEAR(info_num(info, "duration"), 246, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1641722400, 0.001);
        CHECK_EQ(info_str(info, "url"), "https://cdn.example.com/tvopen.mp4");
        CHECK_EQ(thumb_url(info, 0), "https://opentv-static.siliconweb.com/imgHandler/1920/d573ba71-ec5f-43c6-b4cb-d181f327d3a8.jpg");
        CHECK_EQ(fmt_count(info), 5u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "stream-800");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "stream-2500");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "httpstream");
        CHECK_EQ(fmt_str(info, 2, "url"), "https://cdn.example.com/tvopen-http.mp4");
        CHECK_EQ(fmt_str(info, 3, "format_id"), "mp4-v720");
        CHECK_EQ(fmt_str(info, 4, "format_id"), "mp4-v360");
    }
    {
        auto info = extract_url("https://cdn.ethnos.gr/embed/100963", ctx);
        CHECK_EQ(info_str(info, "_type"), "url");
        CHECK_EQ(info_str(info, "ie_key"), "TVOpenGrWatch");
        CHECK_EQ(info_str(info, "id"), "100963");
        CHECK_EQ(info_str(info, "url"), "https://www.tvopen.gr/watch/100963/koronoiosapotoysdieythyntestonsxoleionselftestgiaosoysdenbrhkan");
        CHECK_EQ(info_str(info, "title"), "TVOpenGr Embed Title Here");
    }

    return test_finish("test_extractors_group13");
}
