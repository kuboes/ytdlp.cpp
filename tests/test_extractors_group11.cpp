// Tests for src/extractors_group11.cpp (site extractors, group 11).
// The fetcher serves canned pages, so no real site is contacted.
// Fixtures are minimal pages containing exactly what each Python
// _real_extract reads (see yt-dlp-src/yt_dlp/extractor/*.py); expected
// values are from cpp/scripts/oracle_group11.py (fresh run).
#include "extractor_base.hpp"
#include "extractors_group11.hpp"

#include <functional>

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

static const char* kEuscreenArgs = "screenid=123&foo=bar";
static const char* kEuscreenInfo = R"PAGE(setVideo({"sources": [{"src": "https://cdn.example.com/eu.mp4"}], "screenshot": "https://cdn.example.com/eu.jpg"})($end$)put
setData({"originalTitle": "L'effondrement du stade du Heysel", "title": "Collapse of the Heysel Stadium", "duration": "5:18", "summaryOriginal": "Orig summary", "summaryEnglish": "English summary", "series": "JA2 DERNIERE", "episodeNumber": "-", "provider": "INA /  France", "screenshot": "https://cdn.example.com/eu-meta.jpg"})($end$))PAGE";
static const char* kUkcolumnPage = R"PAGE(<html><head><meta property="og:title" content="UK Column News - 28th April 2021"/></head><body>
<iframe src="/media/oembed?url=https%3A%2F%2Fwww.youtube.com%2Fwatch%3Fv%3DFzbnb9t7XAw"></iframe>
</body></html>)PAGE";
static const char* kUkcolumnOembed = R"PAGE(<html><body><iframe src="https://www.youtube.com/embed/Fzbnb9t7XAw"></iframe></body></html>)PAGE";
static const char* kLosPage = R"PAGE(<html><head><title>Planet Earth</title></head><body>
<div id="programme-details"><h2>Planet Earth</h2><span class="broadcast-date">26 November 2006</span><span class="prog-running-time">1:00:00</span></div>
<video src="https://stream.learningonscreen.ac.uk/planet.mp4"></video>
</body></html>)PAGE";
static const char* kJstreamJsonp = R"PAGE(metaDataResult({"movie": {"title": "Test JStream Video", "duration": 672, "thumbnail_url": "https://cdn.example.com/js.jpg", "movie_list_hls": [{"text": "auto_hd", "url": "auto_hd.m3u8"}, {"text": "sd", "url": "sd.m3u8"}]}}))PAGE";
static const char* kLaxarxaApi = R"PAGE({"ContentUrl": "6339612436112", "Title": "Resum | UA Horta"})PAGE";
static const char* kPornflipPage = R"PAGE(<html><head><meta property="og:image" content="https://cdn.example.com/pf.jpg"/></head><body>
<p>&p[summary]=Flip description here &p</p>
<script>"duration": "7:56", "interactionCount": "12345", "uploadDate": "2021-04-08T00:00:00Z",</script>
<a id="mediaPlayerTitleLink" href="#">Flip Title Here</a>
<span class="title-chanel"><a href="#">Brazzers</a></span>
<button class="btn btn-up-rating"><i></i><span> 42 <</span></button>
<button class="btn btn-down-rating"><i></i><span> 7 <</span></button>
<script>"https://cdn.example.com/userscontent.net/dash/123/manifest.mpd"</script>
</body></html>)PAGE";
static const char* kPerformBootstrap = R"PAGE({"config": {"dataSource": {"sourceItems": [{"videos": [{"uuid": "xgrwobuzumes1lwjxtcdpwgxd", "title": "Liga MX Title", "description": "Perform desc", "poster": "https://cdn.example.com/pf.jpg", "duration": 120, "publishedTime": 1511533477000}]}]}}})PAGE";
static const char* kPerformVod = R"PAGE({"videos": {"video": [{"media": {"hls": {"url": "https://cdn.example.com/perf.m3u8"}, "content": [{"url": "https://cdn.example.com/perf-720.mp4", "bitrate": "2500", "width": 1280, "height": 720, "fileSize": 123456, "type": "h264", "videoFrameRate": 25, "videoRate": "2000", "audioRate": "128"}]}}]}})PAGE";
static const char* kCraftsyPage = R"PAGE(<html><head>
<meta property="og:title" content="The Midnight Quilt Show Season 5"/>
<meta property="og:description" content="Craftsy class description"/>
</head><body>
<div class="class-video-player" wire:snapshot='{"data": {"userHasAccess": true, "accountId": "12345", "lessons": {"s1": [{"video": {"video_id": "111", "title": "Lesson One"}, "title": "Lesson One"}, {"video": {"video_id": "222", "title": "Lesson Two"}, "title": "Lesson Two"}]}}}'><video-js data-video-id="111" data-account="12345"></video-js></div>
</body></html>)PAGE";
static const char* kFolketingetPage = R"PAGE(<html><head><meta property="og:title" content="Folketinget Title"/></head><body>
<div class="video-item-agenda">Folketinget description here <</div>
<embed src="http://ft.arkena.tv/flash/ftplayer.swf?xml=https%3A%2F%2Fcdn.example.com%2Ffolk.xml&amp;foo=1"/>
</body></html>)PAGE";
static const char* kFolketingetXml = R"PAGE(<root><date>2014-11-20T12:30:00Z</date><duration>3960</duration><width>768</width><height>432</height><views>123</views><streams><stream bitrate="928000"><url>https://cdn.example.com/folk-928.mp4</url></stream><stream bitrate="512000"><url>https://cdn.example.com/folk-512.mp4</url></stream></streams></root>)PAGE";
static const char* kInternazionalePage = R"PAGE(<html><head>
<meta property="og:image" content="https://cdn.example.com/int.jpg"/>
<meta property="og:description" content="Internazionale description"/>
<meta property="article:published_time" content="2015-02-19T12:00:00+01:00"/>
</head><body>
<div data-video-title="Richard Linklater racconta una scena di Boyhood" data-job-id="265968" data-video-path="2015/02/19" data-video-available_abroad="1"></div>
</body></html>)PAGE";
static const char* kDeuxmApi = R"PAGE({"response": {"News": {"titre": "Grand Angle Title", "url": "https://cdn.example.com/2m.mp4", "description": "2M description", "image": "https://cdn.example.com/2m.jpg"}}})PAGE";
static const char* kDeuxmNewsApi = R"PAGE({"response": {"article": [{"id": "635c5d1233b83834e35b282e", "title": "Kan Ya Mkan Title", "image": ["https://cdn.example.com/2m-news.mp4"], "content": "2M news content", "cover": "https://cdn.example.com/2m-news.jpg"}]}})PAGE";
static const char* kFrancaisPage = R"PAGE(<html><head><title>FrancaisFacile Title</title>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "LD Title", "description": "LD description here", "uploadDate": "2025-03-05T10:00:00Z", "thumbnailUrl": "https://cdn.example.com/ff.jpg"}</script>
</head><body>
<script data-media-id="x" type="application/json">{"mediaId": "WBMZ58952-FLE-FR-20250305", "title": "JSON Title", "sources": [{"url": "https://cdn.example.com/ff.mp3", "duration": 103.15}]}</script>
</body></html>)PAGE";
static const char* kNtsPage = R"PAGE(<html><body><script>
window._REACT_STATE_ = {"episode": {"audio_sources": [{"url": "https://cdn.example.com/nts.mp3"}], "name": "NTS Episode Title", "description": "NTS description", "genres": [{"value": "Deep House"}, {"value": "Jazz"}], "broadcast": "2024-04-02T00:00:00Z", "updated": "2024-04-08T00:00:00Z"}};
</script></body></html>)PAGE";
static const char* kSnapchatPage = R"PAGE(<html><body><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"spotlightFeed": {"spotlightStories": [{"story": {"storyId": {"value": "W7_EDlXWTBiXAEEniNoMPwAAYYWtidGhudGZpAX1TKn0JAX1TKnXJAAAAAA"}}, "metadata": {"videoMetadata": {"name": "Views", "description": "Snap desc", "uploadDateMs": 1637777831369, "viewCount": 100, "shareCount": 5, "contentUrl": "https://cdn.example.com/snap.mp4", "width": 720, "height": 1280, "durationMs": 4665, "thumbnailUrl": "https://cdn.example.com/snap.jpg", "creator": {"personCreator": {"username": "shreypatel57", "url": "https://www.snapchat.com/add/shreypatel57"}}}, "description": "Snap desc 2", "hashtags": ["#dramaspotlight"], "engagementStats": {"viewCount": 101, "shareCount": 6}}}]}}}}</script></body></html>)PAGE";
static const char* kStartrekPage = R"PAGE(<html><body><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"video": {"data": {"title": [{"text": "Official Trailer | Star Trek"}], "subhead": [{"text": "Alt subhead"}], "category": {"data": {"category_name": "trailers"}}, "slices": [{"primary": {"content": [{"text": "Startrek description here"}]}}], "published": "2023-07-22T10:00:00Z", "series_and_movies": [{"series_or_movie": {"slug": "star-trek-lower-decks"}}], "poster_frame": {"url": "https://cdn.example.com/st.jpg?x=1"}, "legacy_video_url": "https://cdn.example.com/st.mp4", "legacy_subtitle_file": "https://cdn.example.com/st-en.vtt"}}, "queried": {"header": {"tab3": {"slices": [{"items": [{"link": {"slug": "star-trek-lower-decks"}, "link_copy": "Star Trek: Lower Decks"}]}]}}}}}}</script></body></html>)PAGE";
static const char* kTvaPage = R"PAGE(<html><body><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"staticEntity": {"videoId": "6084352463001", "name": "Mon dernier jour", "longDescription": "TVA description", "durationMillis": 2625963, "knownEntities": {"channel": {"name": "TVA"}, "videoShow": {"name": "Alerte Amber"}}, "slug": "/tva/alerte-amber/saison-1/episode-01-1000036619", "episodeNumber": 1}}}}</script></body></html>)PAGE";
static const char* kTwentythreeApi = R"PAGE({"photo": {"title": "Video Marketing Minute", "creation_date_epoch": 1513855354, "video_length": 300, "view_count": 42, "number_of_comments": 3, "user_id": "12258964", "display_name": "Rasmus Bysted", "audio_download": "/audio/123.mp3", "audio_size": 1111, "video_mobile_high_download": "/v/mobile.mp4", "video_mobile_high_width": 640, "video_mobile_high_height": 360, "video_mobile_high_size": 2222, "video_hd_download": "/v/hd.mp4", "video_hd_width": 1280, "video_hd_height": 720, "video_hd_size": 3333, "quad16_download": "/t/16.jpg", "quad16_width": 16, "quad16_height": 16, "quad16_size": 100, "small_download": "/t/small.jpg", "small_width": 100, "small_height": 100, "small_size": 200}})PAGE";
static const char* kNewspicksPage = R"PAGE(<html><body><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"fragment": {"series": {"title": "HORIE ONE"}, "movie": {"viewable": "FREE", "canWatch": true, "movieUrl": "https://cdn.example.com/np.m3u8", "title": "Newspicks Movie Title", "relatedUsers": [{"displayName": "User One"}, {"displayName": "User Two"}], "explanation": "<p>Newspicks description</p>", "onAirStartDate": "2022-01-17T10:00:00Z", "image": "https://cdn.example.com/np.jpg", "coverImageUrl": null, "published": "2022-01-17T10:00:20Z"}}}}}</script></body></html>)PAGE";
static const char* kIvooxPage = R"PAGE(<html><head>
<meta property="og:image" content="https://cdn.example.com/iv.jpg"/>
<meta property="og:description" content="Ivoox OG description"/>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "AudioObject", "name": "LD Ivoox Title", "description": "LD ivoox desc", "uploadDate": "2025-03-23T00:00:00Z"}</script>
</head><body data-prm-author="Santiago Camacho" data-prm-pubdate="2025-03-23T00:00:00Z" data-prm-podname="DIAS EXTRAÑOS" data-prm-title="Ivoox HTML Title"></body></html>)PAGE";
static const char* kIvooxDl = R"PAGE({"data": {"downloadUrl": "/audios/143594959.mp3"}})PAGE";
static const char* kTv24uaPage = R"PAGE(<html><head><title>TV24UA Title Here</title>
<meta property="og:description" content="TV24UA description"/>
<meta property="og:image" content="https://cdn.example.com/tv24.jpg"/>
</head><body><script>
var vPlayConfig = {"poster": "https://cdn.example.com/tv24-poster.jpg"};
vPlayConfig.sources = [{"src": "https://cdn.example.com/tv24.mp4", "type": "video/mp4"}, {"src": "https://cdn.example.com/tv24.m3u8", "type": "application/x-mpegURL"}];
</script></body></html>)PAGE";
static const char* kCroatianApi = R"PAGE({"video": {"vimeoURL": "https://player.vimeo.com/videos/1078340774"}})PAGE";
static const char* kMyvideogePage = R"PAGE(<html><head><meta property="og:title" content="The best prikol"/>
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
</body></html>)PAGE";
static const char* kFifaPage = R"PAGE(<html><head><link rel="preconnect" href="https://cdn.example.com/fifa-api"/></head><body></body></html>)PAGE";
static const char* kFifaDetails = R"PAGE({"title": "Italy v France | Final", "description": "FIFA match description", "duration": 8165, "dateOfRelease": "2006-07-09T00:00:00Z", "videoCategory": "FIFA Tournaments", "videoSubcategory": null, "backgroundImage": {"src": "https://cdn.example.com/fifa.jpg"}})PAGE";
static const char* kFifaPreplay = R"PAGE({"preplayParameters": {"contentId": "abc123", "queryStr": "a=1", "signature": "sig456"}})PAGE";
static const char* kFifaContent = R"PAGE({"playURL": "https://cdn.example.com/fifa.m3u8"})PAGE";
static const char* kGabApi = R"PAGE({"account": {"display_name": "L", "username": "SomeBitchIKnow", "id": "946600", "url": "https://gab.com/SomeBitchIKnow"}, "created_at": "2021-10-25T12:00:00Z", "content": "<p>Gab post content</p>", "favourites_count": 10, "replies_count": 2, "reblogs_count": 3, "media_attachments": [{"type": "video", "url": "https://cdn.example.com/gab.mp4", "source_mp4": "https://cdn.example.com/gab-play.mp4", "meta": {"original": {"width": 640, "height": 360, "bitrate": 1000000}, "playable": {"width": 640, "height": 360, "bitrate": 500000}, "audio_encode": "mp4a.40.2", "audio_bitrate": "128 kbps", "fps": 30, "duration": 60}}, {"type": "image", "url": "https://cdn.example.com/gab.jpg", "meta": {}}]})PAGE";
static const char* kPornotubeToken = R"PAGE({"tokenKey": "tok-abc-123"})PAGE";
static const char* kPornotubeDelivery = R"PAGE({"mediaUrl": "https://cdn.example.com/pt.mp4"})PAGE";
static const char* kPornotubeMeta = R"PAGE({"title": "Weird Hot and Wet Science", "description": "Pornotube description", "startSecond": 10, "endSecond": 370, "publishDate": 1417582800000, "studios": [{"name": "Alpha Blue Archives"}], "categories": [{"name": "Adult Humor"}, {"name": "Blondes"}], "movieId": "M123", "primaryImageNumber": 5})PAGE";
static const char* kToggoApi = R"PAGE({"data": {"id": "VEP2977", "title": "Ein Geschenk für zwei", "language": "de", "images": {"thumb": "https://cdn.example.com/toggo.jpg?width=640"}, "description": "Toggo description", "earliest_start_date": 1637259179, "series_title": "Weihnachtsmann & Co. KG", "season_title": "Weihnachtsmann & Co. KG", "season_no": 1, "season_id": "VST118", "episode_no": 7, "custom_fields": [{"key": "video-cloud-id", "value": "6084352463001"}]}})PAGE";
static const char* kTvnoePage = R"PAGE(<html><head></head><body>
<h1>Outdoor Films s MUDr. Tomášem Kempným</h1>
<h2>Pomáhat potřebným nejen u nás</h2>
<p class="">TVNoe description here</p>
<p>Premiéra: 31.5.2025</p>
<div id="player-live" poster="https://www.tvnoe.cz/poster.jpg"></div>
<script>var INIT_PLAYER = {tracks: [{hls: {src: "https://cdn.example.com/tvnoe.m3u8", type: "application/x-mpegURL"}, dash: {src: "https://cdn.example.com/tvnoe.mpd", type: "application/dash+xml"}}]};</script>
</body></html>)PAGE";
static const char* kGmanetworkPage = R"PAGE(<html><body><script>var YOUTUBE_VIDEO = '28BqW0AXPe0';</script></body></html>)PAGE";
static const char* kIxiguaPage = R"PAGE(<html><body><script id="SSR_HYDRATED_DATA">window._SSR_HYDRATED_DATA={"anyVideo": {"gidInformation": {"packerData": {"video": {"title": "Ixigua Title Here", "video_abstract": "Ixigua description", "videoResource": {"video_list": [{"main_url": "aHR0cHM6Ly9jZG4uZXhhbXBsZS5jb20vaXhpZ3VhLm1wNA==", "vwidth": 1280, "vheight": 720, "fps": 30, "codec_type": "h264", "quality_type": "720p", "size": 99999}]}, "video_like_count": 11, "duration": 1030, "tag": "video_car", "user_info": {"user_id": "6480145787", "name": "Ixigua Uploader"}, "video_watch_count": 222, "video_unlike_count": 3, "video_publish_time": 1629088414}}}}}</script></body></html>)PAGE";
static const char* kNtvdePage = R"PAGE(<html><body><script>
article: {"headline": "Schnee und Glaette Title", "intro": "NTV description here", "kicker": "Winterchaos", "publishedDateAsUnixTimeStamp": 1422892797}
</script><script>
$("#playerwrapper").data("player", {setup: {source: {progressive: "https://cdn.example.com/ntv.mp4", hls: "https://cdn.example.com/ntv.m3u8", dash: "https://cdn.example.com/ntv.mpd", poster: "https://cdn.example.com/ntv.jpg", length: 67}}, ivw: "junk"});
</script></body></html>)PAGE";

static const std::map<std::string, std::string> kPages = {
    {"https://www.ukcolumn.org/ukcolumn-news/uk-column-news-28th-april-2021", kUkcolumnPage},
    {"https://www.ukcolumn.org/media/oembed?url=https%3A%2F%2Fwww.youtube.com%2Fwatch%3Fv%3DFzbnb9t7XAw", kUkcolumnOembed},
    {"https://learningonscreen.ac.uk/ondemand/index.php/prog/005D81B2?bcast=22757013", kLosPage},
    {"https://eqd638pvwx.eq.webcdn.stream.ne.jp/www50/eqd638pvwx/jmc_pub/eq_meta/v1/752.jsonp", kJstreamJsonp},
    {"https://www.pornflip.com/sv/dzv9Mtw1qj2", kPornflipPage},
    {"https://www.craftsy.com/class/the-midnight-quilt-show-season-5/", kCraftsyPage},
    {"http://www.ft.dk/webtv/video/20141/eru/td.1165642.aspx?as=1", kFolketingetPage},
    {"https://www.internazionale.it/video/2015/02/19/richard-linklater-racconta-una-scena-di-boyhood", kInternazionalePage},
    {"https://francaisfacile.rfi.fr/fr/actualit%C3%A9/20250305-r%C3%A9concilier-les-jeunes-avec-la-lecture-gr%C3%A2ce-aux-r%C3%A9seaux-sociaux", kFrancaisPage},
    {"https://www.nts.live/shows/yu-su/episodes/yu-su-2nd-april-2024", kNtsPage},
    {"https://www.snapchat.com/spotlight/W7_EDlXWTBiXAEEniNoMPwAAYYWtidGhudGZpAX1TKn0JAX1TKnXJAAAAAA", kSnapchatPage},
    {"https://www.startrek.com/en-un/videos/official-trailer-star-trek-lower-decks-season-4", kStartrekPage},
    {"https://www.tvaplus.ca/tva/alerte-amber/saison-1/episode-01-1000036619", kTvaPage},
    {"https://newspicks.com/movie-series/11/?movieId=1813", kNewspicksPage},
    {"https://www.ivoox.com/dex-08x30-rostros-del-mal-los-asesinos-en-audios-mp3_rf_143594959_1.html", kIvooxPage},
    {"https://24tv.ua/news/showPlayer.do?objectId=2074790&videoUrl=2022/07/2074790&w=640&h=360", kTv24uaPage},
    {"https://www.myvideo.ge/v/3941048", kMyvideogePage},
    {"https://www.fifa.com/fifaplus/en/watch/7on10qPcnyLajDDU3ntg6y", kFifaPage},
    {"https://www.toggo.de/weihnachtsmann--co-kg/folge/ein-geschenk-fuer-zwei", kToggoApi},
    {"https://www.tvnoe.cz/porad/43216-outdoor-films-s-mudr-tomasem-kempnym-pomahat-potrebnym-nejen-u-nas", kTvnoePage},
    {"https://www.gmanetwork.com/fullepisodes/home/running_man_philippines/168677/running-man-philippines-catch-the-thief-full-chapter-2/video?section=home", kGmanetworkPage},
    {"https://www.ixigua.com/6996881461559165471/", kIxiguaPage},
    {"http://www.n-tv.de/mediathek/videos/panorama/Schnee-und-Glaette-fuehren-zu-zahlreichen-Unfaellen-und-Staus-article14438086.html", kNtvdePage},
};

static bool starts_with(const std::string& s, const std::string& p) {
    return s.rfind(p, 0) == 0;
}

static ExtractContext ctx_for() {
    WebpageFetcher fetch = [](const FetchRequest& req) -> std::optional<FetchResult> {
        if (starts_with(req.url, "https://euscreen.eu/lou/LouServlet/")) {
            if (req.data && req.data->rfind("screenId=", 0) == 0)
                return FetchResult{kEuscreenInfo, req.url};
            return FetchResult{kEuscreenArgs, req.url};
        }
        if (starts_with(req.url, "https://2m.ma/api/watchDetail/"))
            return FetchResult{kDeuxmApi, req.url};
        if (starts_with(req.url, "https://2m.ma/api/articlesByUrl"))
            return FetchResult{kDeuxmNewsApi, req.url};
        if (starts_with(req.url, "https://api.laxarxames.cat/Media/GetMediaPlayInfo"))
            return FetchResult{kLaxarxaApi, req.url};
        if (starts_with(req.url, "http://ep3.performfeeds.com/epbootstrap/"))
            return FetchResult{kPerformBootstrap, req.url};
        if (starts_with(req.url, "http://ep3.performfeeds.com/epvod/"))
            return FetchResult{kPerformVod, req.url};
        if (starts_with(req.url, "https://api.aebn.net/auth/"))
            return FetchResult{kPornotubeToken, req.url};
        if (starts_with(req.url, "https://api.aebn.net/delivery/"))
            return FetchResult{kPornotubeDelivery, req.url};
        if (starts_with(req.url, "https://api.aebn.net/content/"))
            return FetchResult{kPornotubeMeta, req.url};
        if (starts_with(req.url, "https://production-n.toggo.de/api/assetstore/"))
            return FetchResult{kToggoApi, req.url};
        if (starts_with(req.url, "https://gab.com/api/v1/statuses/"))
            return FetchResult{kGabApi, req.url};
        if (starts_with(req.url, "https://api.croatian.film/api/videos/"))
            return FetchResult{kCroatianApi, req.url};
        if (starts_with(req.url, "https://vcore-web.ivoox.com/"))
            return FetchResult{kIvooxDl, req.url};
        if (starts_with(req.url, "https://video.twentythree.net/api/photo/list"))
            return FetchResult{kTwentythreeApi, req.url};
        if (starts_with(req.url, "https://cdn.example.com/fifa-api/sections/videoDetails/"))
            return FetchResult{kFifaDetails, req.url};
        if (starts_with(req.url, "https://cdn.example.com/fifa-api/videoPlayerData/"))
            return FetchResult{kFifaPreplay, req.url};
        if (starts_with(req.url, "https://content.uplynk.com/preplay/"))
            return FetchResult{kFifaContent, req.url};
        if (req.url == "https://cdn.example.com/folk.xml")
            return FetchResult{kFolketingetXml, req.url};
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
            if (url.find("auto_hd") != std::string::npos || url.find("perf.m3u8") != std::string::npos ||
                url.find("fifa.m3u8") != std::string::npos || url.find("np.m3u8") != std::string::npos ||
                url.find("tvnoe.m3u8") != std::string::npos || url.find("ntv.m3u8") != std::string::npos)
                return FetchResult{kM3u8Master, url};
            return FetchResult{kM3u8Media, url};
        }
        if (url.find(".mpd") != std::string::npos) return FetchResult{kMpd, url};
        return std::nullopt;
    };
    return make_context(fetch);
}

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

int main() {
    auto ctx = ctx_for();
    // euscreen.
    {
        auto info = extract_url("https://euscreen.eu/item.html?id=EUS_0EBCBF356BFC4E12A014023BA41BD98C", ctx);
        CHECK_EQ(info.get_string("id"), "EUS_0EBCBF356BFC4E12A014023BA41BD98C");
        CHECK_EQ(info.get_string("title"), "L'effondrement du stade du Heysel");
        CHECK_EQ(info.get_string("alt_title"), "Collapse of the Heysel Stadium");
        CHECK_EQ(info_num(info, "duration"), 318);
        CHECK_EQ(info.get_string("description"), "Orig summary\nEnglish summary");
        CHECK_EQ(info.get_string("series"), "JA2 DERNIERE");
        CHECK_EQ(info.get_string("episode"), "-");
        CHECK_EQ(info.get_string("uploader"), "INA /  France");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/eu-meta.jpg");
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/eu.mp4");
    }
    // ukcolumn.
    {
        auto info = extract_url("https://www.ukcolumn.org/ukcolumn-news/uk-column-news-28th-april-2021", ctx);
        CHECK_EQ(info.get_string("_type"), "url_transparent");
        CHECK_EQ(info.get_string("ie_key"), "Youtube");
        CHECK_EQ(info.get_string("title"), "UK Column News - 28th April 2021");
        CHECK_EQ(info.get_string("url"), "https://www.youtube.com/embed/Fzbnb9t7XAw");
    }
    // learningonscreen.
    {
        auto info = extract_url("https://learningonscreen.ac.uk/ondemand/index.php/prog/005D81B2?bcast=22757013", ctx);
        CHECK_EQ(info.get_string("id"), "005D81B2");
        CHECK_EQ(info.get_string("title"), "Planet Earth");
        CHECK_EQ(info_num(info, "duration"), 3600);
        CHECK_EQ(info_num(info, "timestamp"), 1164499200);
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://stream.learningonscreen.ac.uk/planet.mp4");
    }
    // jstream.
    {
        auto info = extract_url("jstream:www50:eqd638pvwx:752", ctx);
        CHECK_EQ(info.get_string("id"), "eqd638pvwx:752");
        CHECK_EQ(info.get_string("title"), "Test JStream Video");
        CHECK_EQ(info_num(info, "duration"), 672);
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/js.jpg");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hd-800");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://eqd638pvwx.eq.webcdn.stream.ne.jp/www50/eqd638pvwx/jmc_pub/low.m3u8");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "hd-2500");
        CHECK_EQ(fmt(info, 1).get_string("url"), "https://eqd638pvwx.eq.webcdn.stream.ne.jp/www50/eqd638pvwx/jmc_pub/high.m3u8");
    }
    // laxarxames: no token -> login required; with token -> Brightcove url_result.
    {
        CHECK_THROWS(extract_url("https://www.laxarxames.cat/player/3459421", ctx));
        laxarxames_set_token("testtoken123");
        auto info = extract_url("https://www.laxarxames.cat/player/3459421", ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("ie_key"), "BrightcoveNew");
        CHECK_EQ(info.get_string("id"), "3459421");
        CHECK_EQ(info.get_string("title"), "Resum | UA Horta");
        CHECK_EQ(info.get_string("url"), "https://players.brightcove.net/5779379807001/default_default/index.html?videoId=6339612436112");
        laxarxames_set_token("");
    }
    // pornflip.
    {
        auto info = extract_url("https://www.pornflip.com/dzv9Mtw1qj2/sv/brazzers-double-dare-two-couples-fucked-jenna-reid-maya-bijou", ctx);
        CHECK_EQ(info.get_string("id"), "dzv9Mtw1qj2");
        CHECK_EQ(info.get_string("title"), "Flip Title Here");
        CHECK_EQ(info.get_string("description"), "Flip description here");
        CHECK_EQ(info_num(info, "duration"), 476);
        CHECK_EQ(info_num(info, "like_count"), 42);
        CHECK_EQ(info_num(info, "dislike_count"), 7);
        CHECK_EQ(info_num(info, "view_count"), 12345);
        CHECK_EQ(info_num(info, "timestamp"), 1617840000);
        CHECK_EQ(info.get_string("uploader"), "Brazzers");
        CHECK_EQ(info_num(info, "age_limit"), 18);
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "dash-v720");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "dash-v360");
    }
    // performgroup.
    {
        auto info = extract_url("http://player.performgroup.com/eplayer/eplayer.html#d478c41c5d192f56b9aa859de8.1w4crrej5w14e1ed4s1ce4ykab", ctx);
        CHECK_EQ(info.get_string("id"), "xgrwobuzumes1lwjxtcdpwgxd");
        CHECK_EQ(info.get_string("title"), "Liga MX Title");
        CHECK_EQ(info.get_string("description"), "Perform desc");
        CHECK_EQ(info_num(info, "duration"), 120);
        CHECK_EQ(info_num(info, "timestamp"), 1511533477);
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hls-800");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "hls-2500");
        CHECK_EQ(fmt(info, 2).get_string("format_id"), "http-2");
        CHECK_EQ(fmt(info, 2).get_string("url"), "https://cdn.example.com/perf-720.mp4");
        CHECK_EQ(info_num(fmt(info, 2), "tbr"), 2);
        CHECK_EQ(info_num(fmt(info, 2), "width"), 1280);
        CHECK_EQ(info_num(fmt(info, 2), "fps"), 25);
    }
    // craftsy.
    {
        auto info = extract_url("https://www.craftsy.com/class/the-midnight-quilt-show-season-5/", ctx);
        CHECK_EQ(info.get_string("_type"), "playlist");
        CHECK_EQ(info.get_string("id"), "the-midnight-quilt-show-season-5");
        CHECK_EQ(info.get_string("title"), "The Midnight Quilt Show Season 5");
        CHECK_EQ(info.get_string("description"), "Craftsy class description");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry(info, 0).get_string("ie_key"), "BrightcoveNew");
        CHECK_EQ(entry(info, 0).get_string("id"), "111");
        CHECK_EQ(entry(info, 0).get_string("title"), "Lesson One");
        CHECK_EQ(entry(info, 0).get_string("url"), "http://players.brightcove.net/12345/default_default/index.html?videoId=111");
        CHECK_EQ(entry(info, 1).get_string("id"), "222");
        CHECK_EQ(entry(info, 1).get_string("title"), "Lesson Two");
    }
    // folketinget.
    {
        auto info = extract_url("http://www.ft.dk/webtv/video/20141/eru/td.1165642.aspx?as=1#player", ctx);
        CHECK_EQ(info.get_string("id"), "1165642");
        CHECK_EQ(info.get_string("title"), "Folketinget Title");
        CHECK_EQ(info.get_string("description"), "Folketinget description here");
        CHECK_EQ(info_num(info, "timestamp"), 1416486600);
        CHECK_EQ(info_num(info, "duration"), 3960);
        CHECK_EQ(info_num(info, "width"), 768);
        CHECK_EQ(info_num(info, "height"), 432);
        CHECK_EQ(info_num(info, "view_count"), 123);
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "928000");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/folk-928.mp4");
        CHECK_EQ(info_num(fmt(info, 0), "tbr"), 928000);
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "512000");
    }
    // internazionale.
    {
        auto info = extract_url("https://www.internazionale.it/video/2015/02/19/richard-linklater-racconta-una-scena-di-boyhood", ctx);
        CHECK_EQ(info.get_string("id"), "265968");
        CHECK_EQ(info.get_string("display_id"), "richard-linklater-racconta-una-scena-di-boyhood");
        CHECK_EQ(info.get_string("title"), "Richard Linklater racconta una scena di Boyhood");
        CHECK_EQ(info.get_string("description"), "Internazionale description");
        CHECK_EQ(info_num(info, "timestamp"), 1424343600);
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/int.jpg");
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hls");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://video.internazionale.it/2015/02/19/265968.m3u8");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "dash-v720");
        CHECK_EQ(fmt(info, 2).get_string("format_id"), "dash-v360");
    }
    // deuxm / deuxm_news.
    {
        auto info = extract_url("https://2m.ma/fr/replay/single/6351d439b15e1a613b3debe8", ctx);
        CHECK_EQ(info.get_string("id"), "6351d439b15e1a613b3debe8");
        CHECK_EQ(info.get_string("title"), "Grand Angle Title");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/2m.mp4");
        CHECK_EQ(info.get_string("description"), "2M description");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/2m.jpg");
    }
    {
        auto info = extract_url("https://2m.ma/fr/news/Kan-Ya-Mkan-d%C3%A9poussi%C3%A8re-l-histoire-du-phare-du-Cap-Beddouza-20221028", ctx);
        CHECK_EQ(info.get_string("id"), "635c5d1233b83834e35b282e");
        CHECK_EQ(info.get_string("title"), "Kan Ya Mkan Title");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/2m-news.mp4");
        CHECK_EQ(info.get_string("description"), "2M news content");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/2m-news.jpg");
    }
    // francaisfacile.
    {
        auto info = extract_url("https://francaisfacile.rfi.fr/fr/actualit%C3%A9/20250305-r%C3%A9concilier-les-jeunes-avec-la-lecture-gr%C3%A2ce-aux-r%C3%A9seaux-sociaux", ctx);
        CHECK_EQ(info.get_string("id"), "WBMZ58952-FLE-FR-20250305");
        CHECK_EQ(info.get_string("display_id"), "20250305-réconcilier-les-jeunes-avec-la-lecture-grâce-aux-réseaux-sociaux");
        CHECK_EQ(info.get_string("vcodec"), "none");
        CHECK_EQ(info.get_string("title"), "JSON Title");
        CHECK_EQ(info.get_string("description"), "LD description here");
        CHECK_EQ(info_num(info, "duration"), 103.15);
        CHECK_EQ(info_num(info, "timestamp"), 1741168800);
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/ff.mp3");
        const Value* thumbs = info.find("thumbnails");
        CHECK(thumbs != nullptr && thumbs->is_array() && thumbs->as_array().size() == 1u);
        CHECK_EQ(thumbs->as_array()[0].get_string("url"), "https://cdn.example.com/ff.jpg");
    }
    // nts.
    {
        auto info = extract_url("https://www.nts.live/shows/yu-su/episodes/yu-su-2nd-april-2024", ctx);
        CHECK_EQ(info.get_string("_type"), "url_transparent");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/nts.mp3");
        CHECK_EQ(info.get_string("title"), "NTS Episode Title");
        CHECK_EQ(info.get_string("description"), "NTS description");
        CHECK_EQ(arr_str(info, "genres", 0), "Deep House");
        CHECK_EQ(arr_str(info, "genres", 1), "Jazz");
        CHECK_EQ(info_num(info, "timestamp"), 1712016000);
        CHECK_EQ(info_num(info, "modified_timestamp"), 1712534400);
    }
    // snapchat.
    {
        auto info = extract_url("https://www.snapchat.com/spotlight/W7_EDlXWTBiXAEEniNoMPwAAYYWtidGhudGZpAX1TKn0JAX1TKnXJAAAAAA", ctx);
        CHECK_EQ(info.get_string("id"), "W7_EDlXWTBiXAEEniNoMPwAAYYWtidGhudGZpAX1TKn0JAX1TKnXJAAAAAA");
        CHECK_EQ(info.get_string("ext"), "mp4");
        CHECK_EQ(info.get_string("title"), "Views");
        CHECK_EQ(info.get_string("description"), "Snap desc 2");
        CHECK_NEAR(info_num(info, "timestamp"), 1637777831.369, 0.001);
        CHECK_NEAR(info_num(info, "duration"), 4.665, 0.001);
        CHECK_EQ(info_num(info, "view_count"), 101);
        CHECK_EQ(info_num(info, "repost_count"), 6);
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/snap.mp4");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/snap.jpg");
        CHECK_EQ(info.get_string("uploader"), "shreypatel57");
        CHECK_EQ(info.get_string("uploader_url"), "https://www.snapchat.com/add/shreypatel57");
        CHECK_EQ(arr_str(info, "tags", 0), "#dramaspotlight");
        CHECK_EQ(info_num(info, "width"), 720);
        CHECK_EQ(info_num(info, "height"), 1280);
    }
    // startrek.
    {
        auto info = extract_url("https://www.startrek.com/en-un/videos/official-trailer-star-trek-lower-decks-season-4", ctx);
        CHECK_EQ(info.get_string("id"), "official-trailer-star-trek-lower-decks-season-4");
        CHECK_EQ(info.get_string("title"), "Official Trailer | Star Trek");
        CHECK_EQ(info.get_string("alt_title"), "Alt subhead");
        CHECK_EQ(arr_str(info, "categories", 0), "TRAILERS");
        CHECK_EQ(info.get_string("description"), "Startrek description here");
        CHECK_EQ(info_num(info, "release_timestamp"), 1690020000);
        CHECK_EQ(info.get_string("series"), "Star Trek: Lower Decks");
        CHECK_EQ(info.get_string("series_id"), "star-trek-lower-decks");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/st.jpg");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/st.mp4");
        CHECK_EQ(subs_count(info, "en"), 1u);
        CHECK_EQ(subs_lang(info, "en")->as_array()[0].get_string("url"), "https://cdn.example.com/st-en.vtt");
    }
    // tva.
    {
        auto info = extract_url("https://www.tvaplus.ca/tva/alerte-amber/saison-1/episode-01-1000036619", ctx);
        CHECK_EQ(info.get_string("_type"), "url_transparent");
        CHECK_EQ(info.get_string("ie_key"), "BrightcoveNew");
        CHECK_EQ(info.get_string("id"), "6084352463001");
        CHECK_EQ(info.get_string("title"), "Mon dernier jour");
        CHECK_EQ(info.get_string("episode"), "Mon dernier jour");
        CHECK_EQ(info.get_string("description"), "TVA description");
        CHECK_NEAR(info_num(info, "duration"), 2625.963, 0.001);
        CHECK_EQ(info.get_string("channel"), "TVA");
        CHECK_EQ(info.get_string("series"), "Alerte Amber");
        CHECK_EQ(info_num(info, "season_number"), 1);
        CHECK_EQ(info_num(info, "episode_number"), 1);
        CHECK_EQ(info.get_string("url"), "https://players.brightcove.net/5481942443001/default_default/index.html?videoId=6084352463001#__youtubedl_smuggle=%7B%22geo_countries%22%3A+%5B%22CA%22%5D%7D");
    }
    // twentythreevideo.
    {
        auto info = extract_url("https://video.twentythree.net/v.ihtml/player.html?showDescriptions=0&source=site&photo%5fid=20448876&autoPlay=1", ctx);
        CHECK_EQ(info.get_string("id"), "20448876");
        CHECK_EQ(info.get_string("title"), "Video Marketing Minute");
        CHECK_EQ(info_num(info, "timestamp"), 1513855354);
        CHECK_EQ(info_num(info, "duration"), 300);
        CHECK_EQ(info_num(info, "view_count"), 42);
        CHECK_EQ(info_num(info, "comment_count"), 3);
        CHECK_EQ(info.get_string("uploader"), "Rasmus Bysted");
        CHECK_EQ(info.get_string("uploader_id"), "12258964");
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "audio");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://video.twentythree.net/audio/123.mp3");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "mobile_high");
        CHECK_EQ(fmt(info, 2).get_string("format_id"), "hd");
        const Value* thumbs = info.find("thumbnails");
        CHECK(thumbs != nullptr && thumbs->as_array().size() == 2u);
        CHECK_EQ(thumbs->as_array()[0].get_string("id"), "quad16");
        CHECK_EQ(thumbs->as_array()[1].get_string("id"), "small");
    }
    // newspicks.
    {
        auto info = extract_url("https://newspicks.com/movie-series/11/?movieId=1813", ctx);
        CHECK_EQ(info.get_string("id"), "1813");
        CHECK_EQ(info.get_string("series"), "HORIE ONE");
        CHECK_EQ(info.get_string("series_id"), "11");
        CHECK_EQ(info.get_string("title"), "Newspicks Movie Title");
        CHECK_EQ(info.get_string("description"), "Newspicks description");
        CHECK_EQ(arr_str(info, "cast", 0), "User One");
        CHECK_EQ(arr_str(info, "cast", 1), "User Two");
        CHECK_EQ(info_num(info, "release_timestamp"), 1642413600);
        CHECK_EQ(info_num(info, "timestamp"), 1642413620);
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/np.jpg");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "800");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "2500");
    }
    // ivoox.
    {
        auto info = extract_url("https://www.ivoox.com/dex-08x30-rostros-del-mal-los-asesinos-en-audios-mp3_rf_143594959_1.html", ctx);
        CHECK_EQ(info.get_string("id"), "143594959");
        CHECK_EQ(info.get_string("title"), "LD Ivoox Title");
        CHECK_EQ(info.get_string("description"), "LD ivoox desc");
        CHECK_EQ(info_num(info, "timestamp"), 1742688000);
        CHECK_EQ(info.get_string("channel"), "DIAS EXTRAÑOS");
        CHECK_EQ(info.get_string("uploader"), "Santiago Camacho");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/iv.jpg");
        CHECK_EQ(info.get_string("vcodec"), "none");
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://ivoox.com/audios/143594959.mp3");
    }
    // tv24ua.
    {
        auto info = extract_url("https://24tv.ua/news/showPlayer.do?objectId=2074790&videoUrl=2022/07/2074790&w=640&h=360", ctx);
        CHECK_EQ(info.get_string("id"), "2074790");
        CHECK_EQ(info.get_string("title"), "TV24UA Title Here");
        CHECK_EQ(info.get_string("description"), "TV24UA description");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/tv24-poster.jpg");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/tv24.mp4");
        CHECK_EQ(fmt(info, 1).get_string("url"), "https://cdn.example.com/tv24.m3u8");
    }
    // croatianfilm.
    {
        auto info = extract_url("https://www.croatian.film/hr/films/72472", ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("ie_key"), "Vimeo");
        CHECK_EQ(info.get_string("id"), "1078340774");
        CHECK_EQ(info.get_string("url"), "https://player.vimeo.com/video/1078340774#__youtubedl_smuggle=%7B%22referer%22%3A+%22https%3A%2F%2Fwww.croatian.film%2Fhr%2Ffilms%2F72472%22%7D");
    }
    // myvideoge.
    {
        auto info = extract_url("https://www.myvideo.ge/v/3941048", ctx);
        CHECK_EQ(info.get_string("id"), "3941048");
        CHECK_EQ(info.get_string("title"), "The best prikol");
        CHECK_EQ(info.get_string("description"), "MyVideoGe description");
        CHECK_EQ(info.get_string("uploader"), "chixa33");
        CHECK_EQ(info.get_string("upload_date"), "20200611");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/mv.jpg");
        CHECK_EQ(info_num(info, "view_count"), 1234);
        CHECK_EQ(info_num(info, "like_count"), 56);
        CHECK_EQ(info_num(info, "dislike_count"), 7);
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "SD");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/mv-sd.mp4");
        CHECK_EQ(info_num(fmt(info, 0), "quality"), 0);
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "HD");
        CHECK_EQ(fmt(info, 1).get_string("url"), "https://cdn.example.com/mv-hd.mp4");
        CHECK_EQ(info_num(fmt(info, 1), "quality"), 1);
    }
    // fifa.
    {
        auto info = extract_url("https://www.fifa.com/fifaplus/en/watch/7on10qPcnyLajDDU3ntg6y", ctx);
        CHECK_EQ(info.get_string("id"), "7on10qPcnyLajDDU3ntg6y");
        CHECK_EQ(info.get_string("title"), "Italy v France | Final");
        CHECK_EQ(info.get_string("description"), "FIFA match description");
        CHECK_EQ(info_num(info, "duration"), 8165);
        CHECK_EQ(info_num(info, "release_timestamp"), 1152403200);
        CHECK_EQ(arr_str(info, "categories", 0), "FIFA Tournaments");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/fifa.jpg");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "800");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "2500");
    }
    // gab.
    {
        auto info = extract_url("https://gab.com/SomeBitchIKnow/posts/107163961867310434", ctx);
        CHECK_EQ(info.get_string("id"), "107163961867310434-0");
        CHECK_EQ(info.get_string("title"), "L on Gab");
        CHECK_EQ(info.get_string("description"), "Gab post content");
        CHECK_EQ(info_num(info, "duration"), 60);
        CHECK_EQ(info_num(info, "timestamp"), 1635163200);
        CHECK_EQ(info.get_string("uploader"), "SomeBitchIKnow");
        CHECK_EQ(info.get_string("uploader_id"), "946600");
        CHECK_EQ(info.get_string("uploader_url"), "https://gab.com/SomeBitchIKnow");
        CHECK_EQ(info_num(info, "like_count"), 10);
        CHECK_EQ(info_num(info, "comment_count"), 2);
        CHECK_EQ(info_num(info, "repost_count"), 3);
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/gab.mp4");
        CHECK_EQ(info_num(fmt(info, 0), "tbr"), 1000);
        CHECK_EQ(fmt(info, 1).get_string("url"), "https://cdn.example.com/gab-play.mp4");
        CHECK_EQ(info_num(fmt(info, 1), "tbr"), 500);
        CHECK_EQ(fmt(info, 1).get_string("acodec"), "mp4a.40.2");
        CHECK_EQ(info_num(fmt(info, 1), "asr"), 128);
        CHECK_EQ(info_num(fmt(info, 1), "fps"), 30);
    }
    // pornotube.
    {
        auto info = extract_url("https://www.pornotube.com/weird-hot-and-wet-science/video/100016", ctx);
        CHECK_EQ(info.get_string("id"), "100016");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/pt.mp4");
        CHECK_EQ(info.get_string("title"), "Weird Hot and Wet Science");
        CHECK_EQ(info.get_string("description"), "Pornotube description");
        CHECK_EQ(info_num(info, "duration"), 360);
        CHECK_EQ(info_num(info, "timestamp"), 1417582800);
        CHECK_EQ(info.get_string("uploader"), "Alpha Blue Archives");
        CHECK_EQ(info.get_string("thumbnail"), "http://pic.aebn.net/dis/t/M123/M123_00000005.jpg");
        CHECK_EQ(arr_str(info, "categories", 0), "Adult Humor");
        CHECK_EQ(arr_str(info, "categories", 1), "Blondes");
        CHECK_EQ(info_num(info, "age_limit"), 18);
    }
    // toggo (deviation: BrightcoveNew url_transparent, not inlined).
    {
        auto info = extract_url("https://www.toggo.de/weihnachtsmann--co-kg/folge/ein-geschenk-fuer-zwei", ctx);
        CHECK_EQ(info.get_string("_type"), "url_transparent");
        CHECK_EQ(info.get_string("ie_key"), "BrightcoveNew");
        CHECK_EQ(info.get_string("id"), "VEP2977");
        CHECK_EQ(info.get_string("display_id"), "ein-geschenk-fuer-zwei");
        CHECK_EQ(info.get_string("title"), "Ein Geschenk für zwei");
        CHECK_EQ(info.get_string("language"), "de");
        CHECK_EQ(info.get_string("description"), "Toggo description");
        CHECK_EQ(info_num(info, "release_timestamp"), 1637259179);
        CHECK_EQ(info.get_string("series"), "Weihnachtsmann & Co. KG");
        CHECK_EQ(info.get_string("season"), "Weihnachtsmann & Co. KG");
        CHECK_EQ(info_num(info, "season_number"), 1);
        CHECK_EQ(info.get_string("season_id"), "VST118");
        CHECK_EQ(info.get_string("episode"), "Ein Geschenk für zwei");
        CHECK_EQ(info_num(info, "episode_number"), 7);
        CHECK_EQ(info.get_string("episode_id"), "VEP2977");
        CHECK_EQ(info.get_string("url"), "http://players.brightcove.net/6057955896001/default_default/index.html?videoId=6084352463001");
        const Value* thumbs = info.find("thumbnails");
        CHECK(thumbs != nullptr && thumbs->as_array().size() == 1u);
        CHECK_EQ(thumbs->as_array()[0].get_string("id"), "thumb");
        CHECK_EQ(thumbs->as_array()[0].get_string("url"), "https://cdn.example.com/toggo.jpg?width=640");
        CHECK_EQ(info_num(thumbs->as_array()[0], "width"), 640);
    }
    // tvnoe.
    {
        auto info = extract_url("https://www.tvnoe.cz/porad/43216-outdoor-films-s-mudr-tomasem-kempnym-pomahat-potrebnym-nejen-u-nas", ctx);
        CHECK_EQ(info.get_string("id"), "43216-outdoor-films-s-mudr-tomasem-kempnym-pomahat-potrebnym-nejen-u-nas");
        CHECK_EQ(info.get_string("title"), "Pomáhat potřebným nejen u nás");
        CHECK_EQ(info.get_string("description"), "TVNoe description here");
        CHECK_EQ(info.get_string("release_date"), "20250531");
        CHECK_EQ(info.get_string("series"), "Outdoor Films s MUDr. Tomášem Kempným");
        CHECK_EQ(info.get_string("thumbnail"), "https://www.tvnoe.cz/poster.jpg");
        CHECK_EQ(fmt_count(info), 4u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hls-800");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "hls-2500");
        CHECK_EQ(fmt(info, 2).get_string("format_id"), "dash-v720");
        CHECK_EQ(fmt(info, 3).get_string("format_id"), "dash-v360");
    }
    // gmanetwork.
    {
        auto info = extract_url("https://www.gmanetwork.com/fullepisodes/home/running_man_philippines/168677/running-man-philippines-catch-the-thief-full-chapter-2/video?section=home", ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("ie_key"), "Youtube");
        CHECK_EQ(info.get_string("id"), "28BqW0AXPe0");
        CHECK_EQ(info.get_string("url"), "28BqW0AXPe0");
    }
    // ixigua.
    {
        auto info = extract_url("https://www.ixigua.com/6996881461559165471/", ctx);
        CHECK_EQ(info.get_string("id"), "6996881461559165471");
        CHECK_EQ(info.get_string("title"), "Ixigua Title Here");
        CHECK_EQ(info.get_string("description"), "Ixigua description");
        CHECK_EQ(info_num(info, "duration"), 1030);
        CHECK_EQ(info_num(info, "like_count"), 11);
        CHECK_EQ(info_num(info, "dislike_count"), 3);
        CHECK_EQ(info_num(info, "view_count"), 222);
        CHECK_EQ(arr_str(info, "tags", 0), "video_car");
        CHECK_EQ(info.get_string("uploader"), "Ixigua Uploader");
        CHECK_EQ(info.get_string("uploader_id"), "6480145787");
        CHECK_EQ(info_num(info, "timestamp"), 1629088414);
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/ixigua.mp4");
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "720p");
        CHECK_EQ(info_num(fmt(info, 0), "width"), 1280);
        CHECK_EQ(info_num(fmt(info, 0), "height"), 720);
        CHECK_EQ(info_num(fmt(info, 0), "fps"), 30);
        CHECK_EQ(fmt(info, 0).get_string("vcodec"), "h264");
        CHECK_EQ(info_num(fmt(info, 0), "filesize"), 99999);
    }
    // ntvde.
    {
        auto info = extract_url("http://www.n-tv.de/mediathek/videos/panorama/Schnee-und-Glaette-fuehren-zu-zahlreichen-Unfaellen-und-Staus-article14438086.html", ctx);
        CHECK_EQ(info.get_string("id"), "14438086");
        CHECK_EQ(info.get_string("title"), "Schnee und Glaette Title");
        CHECK_EQ(info.get_string("alt_title"), "Winterchaos");
        CHECK_EQ(info.get_string("description"), "NTV description here");
        CHECK_EQ(info_num(info, "timestamp"), 1422892797);
        CHECK_EQ(info_num(info, "duration"), 67);
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/ntv.jpg");
        CHECK_EQ(fmt_count(info), 5u);
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/ntv.mp4");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "hls-800");
        CHECK_EQ(fmt(info, 2).get_string("format_id"), "hls-2500");
        CHECK_EQ(fmt(info, 3).get_string("format_id"), "dash-v720");
        CHECK_EQ(fmt(info, 4).get_string("format_id"), "dash-v360");
    }
    return test_finish("test_extractors_group11");
}
