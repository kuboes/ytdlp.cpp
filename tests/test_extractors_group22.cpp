// Tests for src/extractors_group22.cpp (site extractors, group 22).
// The fetcher serves canned pages, so no real site is contacted.
// Fixtures are the same canned pages/JSON as in
// cpp/scripts/oracle_group22.py; expected values are from
// cpp/scripts/oracle_group22.out (fresh run).
#include "extractor_base.hpp"
#include "extractors_group22.hpp"
#include "utils_url.hpp"

#include <functional>
#include <memory>
#include <string>
#include <utility>

#include "test_common.hpp"

using namespace ytdlp;

static const char* kM3u8Master = R"JSON(#EXTM3U
#EXT-X-VERSION:3
#EXT-X-STREAM-INF:BANDWIDTH=800000,RESOLUTION=640x360,CODECS="avc1.4d401e,mp4a.40.2"
low.m3u8
#EXT-X-STREAM-INF:BANDWIDTH=2500000,RESOLUTION=1280x720,CODECS="avc1.64001f,mp4a.40.2"
high.m3u8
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
static const char* kKompasPage = R"JSON(<html><head>
<meta property="og:title" content="Kim Jong Un Siap Kirim Nuklir Lawan AS dan Korsel">
<meta property="og:description" content="Kompas desc">
<meta property="og:image" content="https://cdn.example.com/kompas/thumb.jpg">
</head><body>kompas</body></html>)JSON";
static const char* kVtmPage = R"JSON(<html><head><title>VTM page</title></head><body>
<script>window.__APOLLO_STATE__ = {"Video:{\"uuid\":\"e7534523-279f-4b4d-a5c9-a33ffdbe23e1\"}": {"myChannelsVideo": "192445"}};</script>
</body></html>)JSON";
static const char* kMychannelsEmbed = R"JSON(<html><head></head><body>
<script>window.mychannels.brand_config = {"brand": "vtm"};</script>
</body></html>)JSON";
static const char* kPopcornPage = R"JSON(<html><head>
<meta property="og:title" content="Hänsel und Gretel">
<meta property="og:image" content="https://cdn.example.com/popcorn/poster.jpg">
<meta property="video:director" content="John Paul">
<meta property="video:release_date" content="1954-10-09">
<meta property="video:duration" content="4260">
<meta property="ya:ovs:bitrate" content="5380">
<meta property="og:video:width" content="720">
<meta property="og:video:height" content="540">
</head><body>
<h1>Hänsel und Gretel</h1>
<script>var PCTMLOC = 'nUE0pUZ6Yl9wMT4hMKuuoKOfMF5wo20ipT9jL29lov9bLJIhp2IfYz1jAN==';</script>
<div class="pt-movie-desc">A fairy tale opera film.</div>
<img class="video-preview" src="https://cdn.example.com/popcorn/preview.jpg">
</body></html>)JSON";
static const char* kNzonscreenPage = R"JSON(<html><head>
<title>Shoop Shoop Diddy Wop Cumma Cumma Wang Dang | Music Video | NZ On Screen</title>
<meta property="og:title" content="Monte Video - &quot;Shoop Shoop, Diddy Wop&quot;">
</head><body>
<div data-video-config='{"uuid": "726ed6585c6bfb30", "label": "Monte Video - \"Shoop Shoop, Diddy Wop\"", "description": "Monte Video desc", "thumbnail": {"path": "https://www.nzonscreen.com/content/images/thumb.jpg"}, "duration": 158, "h264": {"lo_res": "https://cdn.example.com/nz/lo.mp4", "hi_res": "https://cdn.example.com/nz/hi.mp4", "lo_res_mb": 10, "hi_res_mb": 150, "height": 720, "width": 1280}}'></div>
</body></html>)JSON";
static const char* kPinkbikePage = R"JSON(<html><head>
<meta property="og:title" content="Brandon Semenuk - RAW 100 Video - Pinkbike">
<meta property="og:description" content="Official release: www.redbull.ca/rupertwalker">
<meta property="og:image" content="https://cdn.example.com/pinkbike/thumb.jpg">
<meta property="video:duration" content="100">
</head><body>
<div data-quality="720p" src="https://cdn.example.com/pinkbike/720.mp4"></div>
<div data-quality="480p" src="https://cdn.example.com/pinkbike/480.mp4"></div>
<div id="media-description">Official release: www.redbull.ca/rupertwalker</div>
<a rel="author" href="/u/revelco">revelco</a>
<span class="fullTime" title="Apr 6, 2015">Apr 6, 2015</span>
<dt>Location</dt><dd>Victoria, British Columbia, Canada</dd>
<span class="stat-num">1,234</span> <span class="stat-label">Views</span>
<span class="stat-num">56</span> <span class="stat-label">Comments</span>
</body></html>)JSON";
static const char* kExpressenPage = R"JSON(<html><head>
<meta property="og:title" content="Ledarsnack">
</head><body>
<div data-video-tracking-info='{"contentId": "ba90f5a9-78d1-4511-aa02-c177b9c99136", "titleRaw": "Ledarsnack: Om arbetslösheten", "descriptionRaw": "Expressen desc", "socialMediaImage": "https://cdn.example.com/exp/thumb.jpg", "videoTotalSecondsDuration": 788, "publishDate": "2018-05-18T10:00:00Z"}'></div>
<div data-article-data='{"stream": "https://cdn.example.com/exp/index.m3u8", "title": "Fallback title", "image": "https://cdn.example.com/exp/thumb2.jpg", "totalSecondsDuration": 788}'></div>
</body></html>)JSON";
static const char* kMonstercatPage = R"JSON(<html><head><title>Monstercat</title></head><body>
<h1>The Secret Language of Trees</h1>
<div class="h-normal text-uppercase mb-desktop-medium mb-smallish">BT</div>
<div class="font-italic mb-medium d-tablet-none d-phone-block">Released July 11, 2023</div>
<table class="table table-small"><tbody>
<tr><td class="py-xsmall">1</td><td><div class="d-inline-flex flex-column">Track One <span>extra</span></div></td>
<td><div class="d-block fs-xxsmall">BT</div></td>
<td><button class="btn-play cursor-pointer mr-small" data-track-id="track-1" data-release-id="742779548009"></button></td></tr>
<tr><td class="py-xsmall">2</td><td><div class="d-inline-flex flex-column">Track Two <span>extra</span></div></td>
<td><div class="d-block fs-xxsmall">BT, Guest</div></td>
<td><button class="btn-play cursor-pointer mr-small" data-track-id="track-2" data-release-id="742779548009"></button></td></tr>
</tbody></table>
</body></html>)JSON";
static const char* kRtl2Page = R"JSON(<html><body>
<div data-collection="5512" data-video="21040">rtl2</div>
</body></html>)JSON";
static const char* kCnbcPage = R"JSON(<html><head>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "LD title", "description": "LD desc", "thumbnailUrl": "https://cdn.example.com/cnbc/ld-thumb.jpg", "uploadDate": "2023-12-07T10:00:00Z"}</script>
</head><body>
<script>window.__s_data={"page": {"page": {"layout": [{"columns": [{"modules": [{"name": "clipPlayer", "data": {"id": "107344774", "title": "Here is a first look at McDonald's new spinoff brand, CosMc's", "description": "CNBC desc", "author": [{"name": "Sean Conlon"}], "datePublished": "2023-12-07T10:00:00Z", "uploadDate": "2023-12-07T09:00:00Z", "dateLastPublished": "2023-12-08T10:00:00Z", "thumbnail": "https://cdn.example.com/cnbc/thumb.jpg", "duration": 65, "section": {"title": "News Videos"}, "playbackURL": "https://cdn.example.com/cnbc/master.m3u8"}}]}]}]}}};</script>
</body></html>)JSON";
static const char* kGaskrankPage = R"JSON(<html><head>
<meta property="og:title" content="Strike! Einparken können nur Männer">
<meta name="title" content="Strike! title meta">
</head><body>
<p>Video von: Bikefun | vom: 10.01.2017</p>
<p>Homepage: <a href="#">www.iomtt.com</a></p>
<a href="/tv/tags/motorrad-fun/">motorrad-fun</a>
<div class="gkRight"><span><i class="icon-eye-open"></i></span> 1.234</div>
<span itemprop="ratingValue">4,5</span>
<a href="https://movies.gaskrank.tv/201601/26955-strike.mp4">dl</a>
<video src="https://movies.gaskrank.tv/201601/26955-strike.mp4" poster="https://cdn.example.com/gaskrank/thumb.jpg"></video>
</body></html>)JSON";
static const char* kMoviepilotPage = R"JSON(<html><head></head><body>
<script id="__NEXT_DATA__" type="application/json">{"props": {"initialProps": {"pageProps": {"title": "Moviepilot Trailer", "summary": "Moviepilot desc", "video": {"remoteId": "x5kesuj"}}}}}</script>
</body></html>)JSON";
static const char* kStartvPage = R"JSON(<html><head>
<meta property="og:title" content="StarTV OG title">
<meta property="og:description" content="StarTV OG desc">
<meta property="og:image" content="https://cdn.example.com/startv/thumb.jpg">
</head><body>
<script>var x = {"videoUrl": "https://api.example.com/startv/info/123"};</script>
</body></html>)JSON";
static const char* kMirrorPage = R"JSON(<html><body>
<div class="json-placeholder" data-json="{&quot;videoData&quot;: {&quot;videoId&quot;: &quot;abc123&quot;}}"></div>
</body></html>)JSON";
static const char* kNubilesPage = R"JSON(<html><head></head><body>
<h2>Trying To Focus My One Track Mind - S3:E1</h2>
<div class="watch-page-video-wrapper"><video src="https://cdn.example.com/nubiles/video.mp4" poster="https://images.nubiles-porn.com/videos/trying_to_focus_my_one_track_mind/samples/cover1280.jpg"></video></div>
<div class="site-link"><a href="/video/website/64">YoungerMommy.com</a></div>
<div class="content-pane-description">Nubiles desc text</div>
<span class="date">Feb 12, 2023</span>
<span id="likecount">42</span>
<span class="score">4.5</span>
<div class="categories"><a class="btn">Category One</a><a class="btn">Category Two</a></div>
<div class="tags"><span>x</span><div><a class="btn">tag1</a><a class="btn">tag2</a></div></div>
<span class="content-pane-performer">Performer One</span>
<span class="content-pane-performer">Performer Two</span>
</body></html>)JSON";
static const char* kSportboxPage = R"JSON(<html><head>
<meta property="og:title" content="SportBox OG title">
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "LD title", "description": "LD desc", "thumbnailUrl": "https://cdn.example.com/sportbox/ld.jpg", "uploadDate": "2023-01-01T10:00:00Z"}</script>
</head><body>
<script>
playerOptions.sources = [{"src": "https://cdn.example.com/sportbox/index.m3u8"}, {"src": "https://cdn.example.com/sportbox/video.mp4"}];
playerOptions = {"mediaId": "sb-123", "poster": "https://cdn.example.com/sportbox/poster.jpg", "duration": 90};
</script>
<p>Просмотров: 12345</p>
</body></html>)JSON";
static const char* kMeipaiPage = R"JSON(<html><head>
<meta property="og:title" content="Meipai title">
<meta property="og:description" content="Meipai desc">
<meta property="og:image" content="https://cdn.example.com/meipai/thumb.jpg">
<meta property="og:video:release_date" content="2020-01-01T10:00:00Z">
<meta property="og:video:tag" content="tag1,tag2">
<meta property="og:video:director" content="Meipai Creator">
<meta name="interactionCount" content="999">
<meta name="duration" content="PT1M30S">
</head><body>
<script>var p = {file: encodeURIComponent('https://cdn.example.com/meipai/index.m3u8')};</script>
<div data-video="https://cdn.example.com/meipai/video.mp4"></div>
</body></html>)JSON";
static const char* kNuvidMobile = R"JSON(<html><body>
<div class="video-tmb-wrap"><img src="https://cdn.example.com/nuvid/t1.jpg" /></div>
<div class="video-tmb-wrap"><img src="https://cdn.example.com/nuvid/t2.jpg" /></div>
</body></html>)JSON";
static const char* kShemPage = R"JSON(<html><head>
<meta property="og:image" content="https://cdn.example.com/shem/thumb.jpg">
</head><body>
<input type="hidden" id="ma_title" value="Shemaroo title">
<input type="hidden" id="content_definition" value="HD">
<input type="hidden" id="catalog_id" value="cat-1">
<input type="hidden" id="item_category" value="movie">
<input type="hidden" id="content_id" value="cont-1">
<p itemprop="uploadDate">2020-05-01</p>
<div>Synopsis</div><p>Shemaroo desc text</p></div>
</body></html>)JSON";
static const char* kPodbayPage = R"JSON(<html><body>
<script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"episode": {"_id": "62306451f4a48e58d0c4d6a8", "title": "Part One: Kissinger", "mediaURL": "https://cdn.example.com/podbay/ep.mp3", "description": "<p>Podbay desc</p>", "image": "eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9.eyJ1cmwiOiJodHRwczovL2Nkbi5leGFtcGxlLmNvbS9wb2RiYXkvdGh1bWIuanBnIn0.sig", "timestamp": 1647338400, "duration": 5001}}}}</script>
</body></html>)JSON";
static const char* kGermanupaPage = R"JSON(<html><body>
<iframe data-src="https://germanupa.de/media/oembed?url=https%3A%2F%2Fvimeo.com%2F909179246"></iframe>
</body></html>)JSON";
static const char* kSoftwhitePage = R"JSON(<html><head>
<meta name="description" content="Soft White Underbelly interview and portrait of Kenneth.">
<meta property="og:image" content="https://vhx.imgix.net/softwhiteunderbelly/assets/thumb.jpg">
</head><body>
<script>var x = {embed_url: 'https://embed.vhx.tv/videos/3201266?autoplay=1'};</script>
<div id="watch-info"><div class="video-title">Appalachian Man interview-Kenneth</div></div>
</body></html>)JSON";
static const char* kGbnewsPage = R"JSON(<html><head>
<meta property="og:title" content="BBC deletes post after furious backlash">
<meta property="og:description" content="The post was criticised by former employers">
<meta property="og:image" content="https://cdn.example.com/gbnews/thumb.jpg">
</head><body>
<div class="simplestream" data-id="GB003" data-env="production" data-uvid="52264136" data-key="key1" data-type="vod"></div>
</body></html>)JSON";
static const char* kMediaklikkPage = R"JSON(<html><head>
<meta property="og:title" content="MediaKlikk OG title">
</head><body>
<script>loadPlayer({"contentId": 12345, "title": "MediaKlikk title", "token": "tok%3Dabc", "bgImage": "https://cdn.example.com/mk/thumb.jpg"});</script>
</body></html>)JSON";
static const char* kMuseaiPage = R"JSON(<html><body>
<script>player.setData({"url": "https://cdn.example.com/muse/video/data", "filename": "video.mp4", "width": 1280, "height": 720, "size": 12345, "title": "MuseAI title", "description": "MuseAI desc", "duration": 60, "tcreated": 1700000000, "owner_name": "Muse Owner", "owner_username": "museowner", "views": 100, "mature": false});</script>
</body></html>)JSON";
static const char* kPiaproPage = R"JSON(<html><head>
<meta name="twitter:image" content="https://cdn.example.com/piapro/thumb.jpg">
</head><body>
<div class="contents_title">Piapro song title</div>
<div class="contents_description">Piapro desc</div>
<div class="contents_creator"><a href="/creator123">Creator Name</a></div>
<div class="contents_creator_txt">Creator Name</div>
<a href="?categoryId=1">cat</a>
<p>投稿日： 2020-01-02 12:00 </p>
<p>長さ： 3:21 </p>
<p>閲覧数： 1,234 </p>
<p>サイズ： 1,234,567 </p>
<script>var x = {"url": "https://cdn.example.com/piapro/song.mp3"};</script>
</body></html>)JSON";
static const char* kLibsynPage = R"JSON(<html><head><title>Libsyn</title></head><body>
<h3>Podcast Show</h3>
<div class="episode-title">Episode Title</div>
<script>var playlistItem = {"item_title": "Episode Title", "media_url_libsyn": "https://cdn.example.com/libsyn/ep.mp3", "media_url": "https://cdn.example.com/libsyn/ep2.mp3", "download_link": "https://cdn.example.com/libsyn/ep-dl.mp3", "release_date": "January 2, 2020"};</script>
<p id="info_text_body">Libsyn description text</p>
<div class="release_date">Released: January 2, 2020</div>
</body></html>)JSON";
static const char* kSinaPage = R"JSON(<html><body>
<script>var video_id: '12345';</script>
</body></html>)JSON";
static const char* kNdtvPage = R"JSON(<html><head>
<meta property="og:title" content="NDTV OG title">
<meta property="og:description" content="NDTV desc (Read more)">
<meta property="og:image" content="https://cdn.example.com/ndtv/thumb.jpg">
<meta name="publish-date" content="2020-01-02">
</head><body>
<script>var __title = 'NDTV video title'; var filename = 'ndtv-video.mp4'; var duration = '1:23';</script>
</body></html>)JSON";
static const char* kElpaisPage = R"JSON(<html><head>
<meta property="og:title" content="ElPais OG title">
<meta property="og:description" content="ElPais desc">
<meta property="og:image" content="https://cdn.example.com/elpais/thumb.jpg">
<meta name="datePublished" content="2014-02-06">
</head><body>
<script>var url_cache = "https://cdn.example.com/elpais/"; var id_multimedia = 'abc123'; var tituloVideo = 'Tiempo nuevo, recetas viejas';</script>
</body></html>)JSON";
static const char* kPvPage = R"JSON(<html><head>
<meta property="og:title" content="PV title">
<meta property="og:description" content="PV desc">
</head><body>
<img class="thumb" src="https://cdn.example.com/pv/thumb.jpg">
<p>Le <b>2020/01/02</b></p>
<p>1234 vues</p>
<p>Note : 4,5</p>
<p>Catégories : <b>Cat1, Cat2</b></p>
</body></html>)JSON";
static const char* kGoproPage = R"JSON(<html><head>
<meta property="og:title" content="GoPro OG title">
<meta property="og:image" content="https://cdn.example.com/gopro/thumb.jpg">
</head><body>
<script>window.__reflectData = {"collectionMedia": [{"id": "gopro-1", "source_duration": 60, "music_track_artist": "Artist One", "music_track_name": "Track One"}], "collection": {"title": "GoPro Collection", "created_at": "2020-01-01T10:00:00Z"}, "account": {"nickname": "goprouser"}};</script>
</body></html>)JSON";
static const char* kSharepointPage = R"JSON(<html><body>
<script>var g_fileInfo = {"VroomItemId": "sp-1", ".transformUrl": "https://tenant.sharepoint.com/sites/x/_layouts/15/videomanifest?x=1", ".ctag": "ctag1", "downloadUrl": "https://tenant.sharepoint.com/sites/x/video.mp4", "extension": "mp4", "name": "video.mp4", "size": 12345, "isAudio": false, "title": "SharePoint title", "authorId": "user1", "MediaServiceFastMetadata": "{\"media\": {\"duration\": 600000000}}", "thumbnailUrl": "https://cdn.example.com/sp/thumb.jpg"};</script>
</body></html>)JSON";
static const char* kPlyrVimeoPage = R"JSON(<html><body>
<div data-plyr-embed-id="https://player.vimeo.com/video/522319456/90e5c96063?dnt=1" data-plyr-provider="vimeo"></div>
</body></html>)JSON";
static const char* kPlyrYoutubePage = R"JSON(<html><body>
<div data-plyr-provider="youtube" data-plyr-embed-id="GF-BjYKoAqI"></div>
</body></html>)JSON";
static const char* kPlyrVnisPage = R"JSON(<html><body>
<div data-plyr-embed-id="B1TZV8rNZoc" data-plyr-provider="youtube"></div>
</body></html>)JSON";
static const char* kMediaklikkPlayer = R"JSON(<html><body>
<script>pl.setup({"playlist": [{"type": "hls", "file": "https://cdn.example.com/mk/index.m3u8"}, {"type": "mp4", "file": "https://cdn.example.com/mk/video.mp4"}]});</script>
</body></html>)JSON";
static const char* kMyspassXml = R"JSON(<?xml version="1.0" encoding="UTF-8"?>
<video>
<title>17.02.2013 - Die Highlights, Teil 2</title>
<url_flv>http://cdn.example.com/myspass2009/11741/1/2/video.mp4</url_flv>
<imagePreview>https://cdn.example.com/myspass/thumb.jpg</imagePreview>
<description>MySpass desc</description>
<duration>5:23</duration>
<format>Absolute Mehrheit</format>
<season>2</season>
<season_id>544</season_id>
<episode>1</episode>
</video>)JSON";
static const char* kElpaisVdpep = R"JSON(callback({"mp4": "video.mp4"});)JSON";
static const char* kJixieApi = R"JSON({"data": {"title": "Kim Jong Un Siap Kirim Nuklir Lawan AS dan Korsel", "streams": [{"type": "HLS", "url": "https://cdn.example.com/kompas/index.m3u8"}, {"type": "MP4", "url": "https://cdn.example.com/kompas/video.mp4", "width": 1280, "height": 720}], "metadata": {"description": "Kompas video desc", "duration": 85.066667, "thumbnails": [{"url": "https://cdn.example.com/kompas/thumb2.jpg"}], "keywords": "news,politics", "categories": "news"}, "owner_id": "9262bf2590d558736cac4fff7978fcb1"}})JSON";
static const char* kMychannelsApi = R"JSON({"title": "Gast vernielt Genkse hotelkamer", "description": "VTM desc", "durationMs": 74000, "genre": {"title": "Documentaries"}, "live": false, "publicationTimestampMs": 1611060180000, "tags": [{"title": "news"}, {"title": "hotel"}], "image": {"baseUrl": "https://images.mychannels.video/imgix/thumb.jpg"}, "channel": {"title": "VTM", "id": 867}, "organisation": {"title": "VTM", "id": 74}, "show": {"title": "Op Interventie", "id": 2658}, "streams": [{"url": "https://cdn.example.com/vtm/index.m3u8"}, {"url": "https://cdn.example.com/vtm/video_720.mp4", "quality": "720p"}]})JSON";
static const char* kMychannelsApiMedialaan = R"JSON({"title": "De terugkeer van Ally de Aap en wie vertrekt er nog bij NAC?", "description": "In een nieuwe Gegenpressing video bespreken Yadran Blanco en Dennis Kas het nieuws omrent NAC.", "durationMs": 238000, "genre": {"title": "Sports"}, "live": false, "publicationTimestampMs": 1611663540000, "tags": [{"title": "nac"}, {"title": "voetbal"}], "image": {"baseUrl": "https://images.mychannels.video/imgix/thumb.jpg"}, "channel": {"title": "BN DeStem", "id": 418}, "organisation": {"title": "BN De Stem", "id": 26}, "show": {"title": "Korte Reportage", "id": 972}, "streams": [{"url": "https://cdn.example.com/vtm/index.m3u8"}, {"url": "https://cdn.example.com/vtm/video_720.mp4", "quality": "720p"}]})JSON";
static const char* kRcMeta = R"JSON({"Metas": [{"name": "Title", "text": "Le parcours du tireur capté sur vidéo"}, {"name": "Description", "text": "Images des caméras de surveillance fournies par la GRC"}, {"name": "length", "text": "120"}, {"name": "Date", "text": "2014-10-23"}, {"name": "imageHR", "text": "https://cdn.example.com/rc/thumb.jpg"}, {"name": "closedCaption", "text": "https://cdn.example.com/rc/fr.vtt"}]})JSON";
static const char* kRcValidation = R"JSON({"url": "https://cdn.example.com/rc/index.m3u8"})JSON";
static const char* kToutvPresentation = R"JSON({"IdMedia": "122017", "Details": {"OriginalTitle": "Saison 2015 Épisode 17", "Description": "La photo de famille 2", "LengthInSeconds": 1500, "ImageUrl": "https://cdn.example.com/toutv/thumb.jpg"}, "ProgramTitle": "Garfield tout court", "SeasonNumber": 2015, "SeasonTitle": "Saison 2015", "EpisodeNumber": 17, "EpisodeTitle": "Épisode 17", "AppCode": "toutv"})JSON";
static const char* kOn24Json = R"JSON({"presentationLogInfo": {"eventid": 2197467}, "localelanguagecode": "en", "description": "Pearson Test of English General Teacher Training Guide", "mediaUrlInfo": [{"url": "audio.wav", "code": "audio"}, {"url": "video.mp4", "code": "fhvideo1"}], "session": {"startdate": 1582149600000}, "registrantcount": 42})JSON";
static const char* kMzaaloDetails = R"JSON({"data": {"streamURL": "https://cdn.example.com/mzaalo/index.m3u8", "title": "Jamun", "description": "Jamun desc", "duration": "5527", "language": "HIN", "genre": ["Drama"], "maturity_rating": "13+", "images": [{"url": "https://cdn.example.com/mzaalo/t1.jpg"}, {"url": "https://cdn.example.com/mzaalo/t2.jpg"}], "subtitles": {"en": "https://cdn.example.com/mzaalo/en.vtt"}}})JSON";
static const char* kRtl2Json = R"JSON({"video": {"titel": "GRIP sucht den Sommerkönig", "streamurl": "rtmp://cdn.example.com/ondemand/mp4:grip/video.mp4", "streamurl_hls": "https://cdn.example.com/rtl2/master.m3u8", "image": "https://cdn.example.com/rtl2/thumb.jpg", "beschreibung": "RTL2 desc", "duration": 1234}})JSON";
static const char* kStartvInfo = R"JSON({"data": {"id": 12345, "title": "StarTV title", "description": "StarTV desc", "release_date": 1700000000, "flavors": {"hls": "https://cdn.example.com/startv/index.m3u8"}}})JSON";
static const char* kStreetvoiceSong = R"JSON({"name": "流浪", "synopsis": "StreetVoice desc", "image": "https://cdn.example.com/sv/thumb.jpg", "length": 270, "created_at": "2010-09-23T10:00:00Z", "user": {"username": "skippylu", "id": 999, "profile": {"nickname": "Crispy脆樂團"}}, "album": {"name": "Album One"}, "plays_count": 1000, "likes_count": 50, "comments_count": 5, "share_count": 3})JSON";
static const char* kJwplayerJson = R"JSON({"title": "JW Title", "description": "JW desc", "playlist": [{"title": "JW Title", "description": "JW desc", "image": "https://cdn.example.com/jw/thumb.jpg", "duration": 60, "sources": [{"file": "https://cdn.example.com/jw/index.m3u8", "type": "hls"}, {"file": "https://cdn.example.com/jw/video.mp4", "type": "mp4", "label": "720p", "width": 1280, "height": 720}], "tracks": [{"file": "https://cdn.example.com/jw/en.vtt", "kind": "captions", "label": "English"}]}]})JSON";
static const char* kNuvidJson = R"JSON({"title": "Nuvid title", "files": {"lq": "https://cdn.example.com/nuvid/360.mp4", "hq": "https://cdn.example.com/nuvid/720.mp4"}, "duration": "1:23", "poster": "https://cdn.example.com/nuvid/poster.jpg"})JSON";
static const char* kShemLists = R"JSON({"status": true, "new_play_url": "yVWOg0A3yapOOICy6BNkYaxu6OalmVmPh4fYYnDiAGQ60QeyXVOrNoNbccnzdc73", "key": "AAECAwQFBgcICQoLDA0ODw==", "stream_key": "shem-stream-key", "subtitle": "//cdn.example.com/shem/en.srt"})JSON";
static const char* kHolodexPlaylist = R"JSON({"name": "Holodex PL", "videos": [{"id": "9kQ2GtvDV3s"}, {"id": "dQw4w9WgXcQ"}]})JSON";
static const char* kScrolllerJson = R"JSON({"data": {"getSubredditPost": {"id": "r-test", "title": "Scrolller title", "isNsfw": false, "mediaSources": [{"url": "https://cdn.example.com/scrolller/thumb.jpg", "width": 640, "height": 360}, {"url": "https://cdn.example.com/scrolller/video.mp4", "width": 1280, "height": 720}]}}})JSON";
static const char* kMediaworksnzJson = R"JSON({"asset": {"drm": "NonDRM", "type": "video", "streamingUrl": "https://cdn.example.com/mwnz/index.m3u8", "title": "MediaWorks title", "description": "MediaWorks desc", "duration": 120, "dateadded": "2020-01-01T10:00:00Z", "brand": "Newshub", "thumbnails": ["https://cdn.example.com/mwnz/t1.jpg", "https://cdn.example.com/mwnz/t2.jpg"]}})JSON";
static const char* kPvSettingsUrl = R"JSON({"video_settings_url": "https://cdn.example.com/pv/settings.json"})JSON";
static const char* kPvSettings = R"JSON({"data": {"variants": {"HLS": "https://cdn.example.com/pv/index.m3u8", "MP4": [{"url": "https://cdn.example.com/pv/720.mp4", "height": 720, "bitrate": 1000}]}, "main": {"duration": 600}, "subtitles": "https://cdn.example.com/pv/fr.srt"}})JSON";
static const char* kStreamableJson = R"JSON({"status": 2, "title": "Streamable title", "reddit_title": "Streamable reddit title", "description": "Streamable desc", "thumbnail_url": "//cdn.example.com/streamable/thumb.jpg", "owner": {"user_name": "streamuser"}, "date_added": 1700000000, "duration": 60, "plays": 100, "files": {"mp4": {"url": "//cdn.example.com/streamable/video.mp4", "width": 1280, "height": 720, "size": 12345, "framerate": 30, "bitrate": 2000, "input_metadata": {"video_codec_name": "h264", "audio_codec_name": "aac"}}}})JSON";
static const char* kGoproDownload = R"JSON({"_embedded": {"variations": [{"url": "https://cdn.example.com/gopro/1080.mp4", "quality": "1080p", "label": "High", "type": "mp4", "width": 1920, "height": 1080}, {"url": "https://cdn.example.com/gopro/720.mp4", "quality": "720p", "label": "Medium", "type": "mp4", "width": 1280, "height": 720}]}})JSON";
static const char* kManyvidsPrivate = R"JSON({"data": {"teaser": {"filepath": "https://cdn.example.com/mv/teaser.mp4"}, "transcodedFilepath": "https://cdn.example.com/mv/transcoded.mp4", "filepath": "https://cdn.example.com/mv/full_720.mp4"}})JSON";
static const char* kManyvidsPublic = R"JSON({"data": {"title": "ManyVids title", "description": "ManyVids desc", "model": {"displayName": "Model One"}, "screenshot": "https://cdn.example.com/mv/shot.jpg", "thumbnail": "https://cdn.example.com/mv/thumb.jpg", "views": "1,234", "likes": "56", "launchDate": "2020-01-02T10:00:00Z", "videoDuration": "5:00", "tagList": [{"label": "tag1"}, {"label": "tag2"}]}})JSON";
static const char* kSinaH5play = R"JSON({"code": 1, "data": {"title": "Sina title", "description": " Sina desc ", "image": "https://cdn.example.com/sina/thumb.jpg", "length": 60, "create_time": 1700000000, "videos": {"mp4": {"hd": {"file_api": "https://cdn.example.com/sina/video.mp4", "file_id": "file-1"}, "sd": {"file_api": "https://cdn.example.com/sina/video-sd.mp4", "file_id": "file-2"}}}}})JSON";
static const char* kGbnewsSsmp = R"JSON({"response": {"api_hostname": "https://api.example.com/gb"}})JSON";
static const char* kGbnewsStream = R"JSON({"response": {"stream": "https://cdn.example.com/gbnews/index.m3u8"}})JSON";
static const char* kPornboxPublic = R"JSON({"scene_name": " Pornbox Scene ", "small_description": " Pornbox desc ", "studio": "Studio One", "runtime": "1:00:00", "models": [{"model_name": "Model A"}], "male_models": [{"model_name": "Model B"}], "player_poster": "https://cdn.example.com/pb/thumb.jpg", "niches": [{"niche": "Niche1"}, {"niche": "Niche2"}], "studios": {"release_date": "2020-01-02T10:00:00Z"}, "publish_date": "2020-01-03T10:00:00Z", "price": {"is_available_for_free": true}, "is_purchased": true, "subtitles": ["en", "fr"], "medias": [{"title": "Full video", "media_id": 999}]})JSON";
static const char* kPornboxStream = R"JSON({"qualities": [{"src": "https://cdn.example.com/pb/720.mp4", "bitrate": 1000000, "quality": "hd", "size": "720p"}, {"src": "https://cdn.example.com/pb/1080.mp4", "bitrate": 2000000, "quality": "1080p", "size": "1080p"}]})JSON";
static const char* kPornboxPublicLocked = R"JSON({"scene_name": " Pornbox Scene ", "small_description": " Pornbox desc ", "studio": "Studio One", "runtime": "1:00:00", "models": [{"model_name": "Model A"}], "male_models": [{"model_name": "Model B"}], "player_poster": "https://cdn.example.com/pb/thumb.jpg", "niches": [{"niche": "Niche1"}, {"niche": "Niche2"}], "studios": {"release_date": "2020-01-02T10:00:00Z"}, "publish_date": "2020-01-03T10:00:00Z", "price": {"is_available_for_free": true}, "is_purchased": false, "subtitles": ["en", "fr"], "medias": [{"title": "Full video", "media_id": 999}]})JSON";
static const char* kPodbayChannelP0 = R"JSON({"podcast": {"title": "Behind the Bastards", "episodes": [{"_id": "62306451f4a48e58d0c4d6a8", "title": "Part One: Kissinger", "mediaURL": "https://cdn.example.com/podbay/ep.mp3", "description": "<p>Podbay desc</p>", "image": "eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9.eyJ1cmwiOiJodHRwczovL2Nkbi5leGFtcGxlLmNvbS9wb2RiYXkvdGh1bWIuanBnIn0.sig", "timestamp": 1647338400, "duration": 5001}, {"_id": "62306451f4a48e58d0c4d6a9", "title": "Part Two", "mediaURL": "https://cdn.example.com/podbay/ep.mp3", "description": "<p>Podbay desc</p>", "image": "eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9.eyJ1cmwiOiJodHRwczovL2Nkbi5leGFtcGxlLmNvbS9wb2RiYXkvdGh1bWIuanBnIn0.sig", "timestamp": 1647424800, "duration": 5001}]}})JSON";
static const char* kPodbayChannelP1 = R"JSON({"podcast": {"title": "Behind the Bastards", "episodes": []}})JSON";
static const char* kPdpConfig = R"JSON({"title": "Danses symphoniques", "files": {"mobile": {"file": "https://cdn.example.com/pdp/index.m3u8"}, "desktop": {"file": "https://cdn.example.com/pdp/index.m3u8"}, "thumbnail": "https://cdn.example.com/pdp/thumb.jpg"}})JSON";
static const char* kPdpConfigChapters = R"JSON({"title": "Concert Chapters", "chapters": [{"title": "Chapter One", "files": {"mobile": {"file": "https://cdn.example.com/pdp/ch1.m3u8"}, "desktop": {"file": "https://cdn.example.com/pdp/ch1.m3u8"}, "thumbnail": "https://cdn.example.com/pdp/ch1.jpg"}}, {"title": "Chapter Two", "files": {"mobile": {"file": "https://cdn.example.com/pdp/ch2.m3u8"}, "desktop": {"file": "https://cdn.example.com/pdp/ch2.m3u8"}, "thumbnail": "https://cdn.example.com/pdp/ch2.jpg"}}]})JSON";

// Exact page URLs from the oracle PAGES dict.
static const std::pair<const char*, const char*> kPages[] = {
    {"https://video.kompas.com/watch/164474/kim-jong-un-siap-kirim-nuklir-lawan-as-dan-korsel", kKompasPage},
    {"https://vtm.be/gast-vernielt-genkse-hotelkamer~ve7534523-279f-4b4d-a5c9-a33ffdbe23e1", kVtmPage},
    {"https://mychannels.video/embed/193993", kMychannelsEmbed},
    {"https://mychannels.video/embed/192445", kMychannelsEmbed},
    {"https://popcorntimes.tv/de/m/A1XCFvz/haensel-und-gretel-opera-fantasy", kPopcornPage},
    {"https://www.nzonscreen.com/title/shoop-shoop-diddy-wop-cumma-cumma-wang-dang-1982", kNzonscreenPage},
    {"http://www.pinkbike.com/video/402811", kPinkbikePage},
    {"https://www.expressen.se/tv/ledare/ledarsnack/ledarsnack-om-arbetslosheten-bland-kvinnor-i-speciellt-utsatta-omraden/", kExpressenPage},
    {"https://www.monstercat.com/release/742779548009", kMonstercatPage},
    {"http://www.rtl2.de/sendung/grip-das-motormagazin/folge/folge-203-0", kRtl2Page},
    {"https://www.cnbc.com/video/2023/12/07/mcdonalds-just-unveiled-cosmcsits-new-spinoff-brand.html", kCnbcPage},
    {"http://www.gaskrank.tv/tv/motorrad-fun/strike-einparken-durch-anfaenger-crash-mit-groesserem-flurschaden.htm", kGaskrankPage},
    {"https://www.moviepilot.de/movies/some-movie", kMoviepilotPage},
    {"https://www.moviepilot.de/movies/some-movie/trailer", kMoviepilotPage},
    {"https://www.startv.com.tr/dizi/cocuk/bolumler/3-bolum", kStartvPage},
    {"https://www.mirror.co.uk/tv/tv-news/love-island-fans-baffled-after-27163139", kMirrorPage},
    {"https://members.nubiles-porn.com/video/watch/165320/trying-to-focus-my-one-track-mind-s3e1", kNubilesPage},
    {"http://news.sportbox.ru/vdl/player/ci/211355", kSportboxPage},
    {"http://www.meipai.com/media/531697625", kMeipaiPage},
    {"http://m.nuvid.com/video/12345", kNuvidMobile},
    {"https://www.shemaroome.com/movies/dil-hai-tumhaara", kShemPage},
    {"https://podbay.fm/p/behind-the-bastards/e/1647338400", kPodbayPage},
    {"https://germanupa.de/mediathek/4-figma-beratung-deine-sprechstunde-fuer-figma-fragen", kGermanupaPage},
    {"https://www.softwhiteunderbelly.com/videos/kenneth-final1", kSoftwhitePage},
    {"https://www.gbnews.com/news/bbc-claudine-gay-harvard-university-antisemitism-row", kGbnewsPage},
    {"https://www.mediaklikk.hu/video/2020/01/02/example/", kMediaklikkPage},
    {"https://muse.ai/embed/YdTWvUW", kMuseaiPage},
    {"https://piapro.jp/t/NXYR", kPiaproPage},
    {"https://html5-player.libsyn.com/embed/episode/id/12345", kLibsynPage},
    {"http://video.sina.com.cn/v/b/101314253-1290078633.html", kSinaPage},
    {"https://www.ndtv.com/video/example-1234567", kNdtvPage},
    {"http://blogs.elpais.com/la-voz-de-inaki/2014/02/tiempo-nuevo-recetas-viejas.html", kElpaisPage},
    {"http://www.pornovoisines.com/videos/show/919/recherche-appartement.html", kPvPage},
    {"https://gopro.com/v/ZNVvED8QDzR5V", kGoproPage},
    {"https://tenant.sharepoint.com/sites/x/stream.aspx?id=abc123", kSharepointPage},
};


static bool starts_with(const std::string& s, const std::string& prefix) {
    return s.rfind(prefix, 0) == 0;
}

static ExtractContext ctx_for(const Value& params = Value::object({})) {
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
        if (starts_with(url, "https://apidam.jixie.io/api/public/stream"))
            return FetchResult{kJixieApi, url};
        if (starts_with(url, "https://api.mychannels.world/v1/embed/video/192445"))
            return FetchResult{kMychannelsApi, url};
        if (starts_with(url, "https://api.mychannels.world/v1/embed/video/193993"))
            return FetchResult{kMychannelsApiMedialaan, url};
        if (starts_with(url, "https://services.radio-canada.ca/media/meta/v1/index.ashx"))
            return FetchResult{kRcMeta, url};
        if (starts_with(url, "https://services.radio-canada.ca/media/validation/v2/"))
            return FetchResult{kRcValidation, url};
        if (starts_with(url, "https://services.radio-canada.ca/toutv/presentation/"))
            return FetchResult{kToutvPresentation, url};
        if (starts_with(url, "https://event.on24.com/apic/utilApp/EventConsoleCachedServlet"))
            return FetchResult{kOn24Json, url};
        if (starts_with(url, "https://production.mzaalo.com/platform/api/v2/player/details"))
            return FetchResult{kMzaaloDetails, url};
        if (starts_with(url, "https://service.rtl2.de/api-player-vipo/video.php"))
            return FetchResult{kRtl2Json, url};
        if (starts_with(url, "https://api.example.com/startv/info/"))
            return FetchResult{kStartvInfo, url};
        if (starts_with(url, "https://streetvoice.com/api/v4/song/123688/")) {
            std::string kind;
            if (url.find("/hls/file/") != std::string::npos) kind = "hls_file_";
            else if (url.find("/file/original/") != std::string::npos) kind = "file_original_";
            else if (url.find("/file/") != std::string::npos) kind = "file_";
            else return FetchResult{kStreetvoiceSong, url};
            return FetchResult{"{\"file\": \"https://cdn.example.com/sv/" + kind +
                                  ".mp3.128k\"}",
                              url};
        }
        if (starts_with(url, "https://cdn.jwplayer.com/v2/media/"))
            return FetchResult{kJwplayerJson, url};
        if (starts_with(url, "https://www.nuvid.com/player_config_json/"))
            return FetchResult{kNuvidJson, url};
        if (starts_with(url, "https://www.shemaroome.com/users/user_all_lists"))
            return FetchResult{kShemLists, url};
        if (starts_with(url, "https://holodex.net/api/v2/playlist/"))
            return FetchResult{kHolodexPlaylist, url};
        if (starts_with(url, "https://api.scrolller.com/api/v2/graphql"))
            return FetchResult{kScrolllerJson, url};
        if (url.find("pornovoisines.com/api/video/") != std::string::npos)
            return FetchResult{kPvSettingsUrl, url};
        if (starts_with(url, "https://cdn.example.com/pv/settings.json"))
            return FetchResult{kPvSettings, url};
        if (starts_with(url, "https://ajax.streamable.com/videos/"))
            return FetchResult{kStreamableJson, url};
        if (starts_with(url, "https://api.gopro.com/media/"))
            return FetchResult{kGoproDownload, url};
        if (starts_with(url, "https://www.manyvids.com/bff/store/video/530341/private"))
            return FetchResult{kManyvidsPrivate, url};
        if (starts_with(url, "https://www.manyvids.com/bff/store/video/530341"))
            return FetchResult{kManyvidsPublic, url};
        if (starts_with(url, "http://s.video.sina.com.cn/video/h5play"))
            return FetchResult{kSinaH5play, url};
        if (starts_with(url, "https://mm-v2.simplestream.com/ssmp/api.php"))
            return FetchResult{kGbnewsSsmp, url};
        if (starts_with(url, "https://api.example.com/gb/api/"))
            return FetchResult{kGbnewsStream, url};
        if (starts_with(url, "https://player.mediaklikk.hu/playernew/player.php"))
            return FetchResult{kMediaklikkPlayer, url};
        if (starts_with(url, "https://pornbox.com/contents/212108"))
            return FetchResult{kPornboxPublic, url};
        if (starts_with(url, "https://pornbox.com/contents/999"))
            return FetchResult{kPornboxPublicLocked, url};
        if (starts_with(url, "https://pornbox.com/media/999/stream"))
            return FetchResult{kPornboxStream, url};
        if (starts_with(url, "https://podbay.fm/api/podcast")) {
            if (url.find("page=1") != std::string::npos) return FetchResult{kPodbayChannelP1, url};
            return FetchResult{kPodbayChannelP0, url};
        }
        if (starts_with(url, "http://elpais.com/vdpep/1/"))
            return FetchResult{kElpaisVdpep, url};
        if (starts_with(url, "https://otoplayer.philharmoniedeparis.fr/fr/config/1129666.json"))
            return FetchResult{kPdpConfig, url};
        if (starts_with(url, "https://otoplayer.philharmoniedeparis.fr/fr/config/1032066.json"))
            return FetchResult{kPdpConfigChapters, url};
        if (starts_with(url, "https://tenant.sharepoint.com/sites/x/_layouts/15/videomanifest")) {
            if (url.find("format=dash") != std::string::npos) return FetchResult{kMpd, url};
            return FetchResult{kM3u8Master, url};
        }
        if (starts_with(url, "https://vodupload-api.mediaworks.nz/library/asset/published/"))
            return FetchResult{kMediaworksnzJson, url};
        if (starts_with(url, "https://muse.ai/embed/"))
            return FetchResult{kMuseaiPage, url};
        if (starts_with(url, "https://www.1news.co.nz/2022/09/29/cows-painted-green-on-parliament-lawn-in-climate-protest/"))
            return FetchResult{R"JSON({"content_elements": [{"subtype": "video", "embed": {"config": {"brightcoveAccount": "963482464001", "brightcoveVideoId": "6312993358112"}}}], "headlines": {"basic": "Cows painted green"}})JSON", url};
        if (starts_with(url, "http://www.myspass.de/myspass/includes/apps/video/getvideometadataxml.php"))
            return FetchResult{kMyspassXml, url};
        if (url.find("manifest.f4m") != std::string::npos) return std::nullopt;
        if (starts_with(url, "https://cdn.example.com/")) {
            if (url.find(".m3u8") != std::string::npos) return FetchResult{kM3u8Master, url};
            if (url.find(".mpd") != std::string::npos) return FetchResult{kMpd, url};
            if (url.find(".mp4") != std::string::npos) return FetchResult{"", url};
        }
        for (const auto& [page_url, body] : kPages) {
            if (url == page_url) return FetchResult{body, url};
        }
        if (url.find(".m3u8") != std::string::npos) return FetchResult{kM3u8Master, url};
        if (url.find(".mpd") != std::string::npos) return FetchResult{kMpd, url};
        return std::nullopt;
    };
    return make_context(fetch, params);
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
static std::string fmt_ext(const Value& info, size_t i) {
    const Value* f = getf(info, "formats");
    if (!f || !f->is_array() || i >= f->as_array().size()) return std::string("\x01");
    return strf(f->as_array()[i], "ext");
}
static double fmt_num(const Value& info, size_t i, const char* key) {
    const Value* f = getf(info, "formats");
    if (!f || !f->is_array() || i >= f->as_array().size()) return -1;
    return numf(f->as_array()[i], key);
}
static std::string entry_str(const Value& info, size_t i, const char* key) {
    const Value* e = getf(info, "entries");
    if (!e || !e->is_array() || i >= e->as_array().size()) return std::string("\x01");
    return strf(e->as_array()[i], key);
}
static std::string thumb_url(const Value& info, size_t i) {
    const Value* f = getf(info, "thumbnails");
    if (!f || !f->is_array() || i >= f->as_array().size()) return std::string("\x01");
    return strf(f->as_array()[i], "url");
}
static bool subs_has(const Value& info, const char* key) {
    const Value* f = getf(info, "subtitles");
    return f && f->is_object() && f->find(key) != nullptr;
}

int main() {
    auto ctx = ctx_for();

    {
        auto info = extract_url("https://video.kompas.com/watch/164474/kim-jong-un-siap-kirim-nuklir-lawan-as-dan-korsel", ctx);
        CHECK_EQ(strf(info, "id"), "164474");
        CHECK_EQ(strf(info, "display_id"), "kim-jong-un-siap-kirim-nuklir-lawan-as-dan-korsel");
        CHECK_EQ(strf(info, "title"), "Kim Jong Un Siap Kirim Nuklir Lawan AS dan Korsel");
        CHECK_NEAR(numf(info, "duration"), 85.066667, 0.001);
        CHECK_EQ(strf(info, "uploader_id"), "9262bf2590d558736cac4fff7978fcb1");
        CHECK_EQ(strf(info, "description"), "Kompas video desc");
        CHECK_EQ(arr_size(info, "formats"), 3u);
        CHECK_EQ(fmt_id(info, 0), "800");
        CHECK_EQ(fmt_id(info, 1), "2500");
        CHECK_EQ(fmt_url(info, 2), "https://cdn.example.com/kompas/video.mp4");
        CHECK_EQ(arr_size(info, "thumbnails"), 1u);
    }
    {
        auto info = extract_url("https://vtm.be/gast-vernielt-genkse-hotelkamer~ve7534523-279f-4b4d-a5c9-a33ffdbe23e1", ctx);
        CHECK_EQ(strf(info, "id"), "192445");
        CHECK_EQ(strf(info, "title"), "Gast vernielt Genkse hotelkamer");
        CHECK_EQ(numf(info, "duration"), 74);
        CHECK_EQ(strf(info, "uploader"), "VTM");
        CHECK_EQ(strf(info, "uploader_id"), "74");
        CHECK_EQ(strf(info, "channel"), "VTM");
        CHECK_EQ(strf(info, "series"), "Op Interventie");
        CHECK_EQ(arr_size(info, "formats"), 3u);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_id(info, 1), "hls-2500");
        CHECK_EQ(fmt_id(info, 2), "720p");
    }
    {
        auto info = extract_url("https://mychannels.video/embed/193993", ctx);
        CHECK_EQ(strf(info, "id"), "193993");
        CHECK_EQ(strf(info, "title"), "De terugkeer van Ally de Aap en wie vertrekt er nog bij NAC?");
        CHECK_EQ(numf(info, "duration"), 238);
        CHECK_EQ(strf(info, "uploader"), "BN De Stem");
        CHECK_EQ(strf(info, "uploader_id"), "26");
        CHECK_EQ(strf(info, "channel"), "BN DeStem");
        CHECK_EQ(strf(info, "series"), "Korte Reportage");
        CHECK_EQ(arr_size(info, "formats"), 3u);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_id(info, 2), "720p");
    }
    {
        auto info = extract_url("http://ici.radio-canada.ca/widgets/mediaconsole/medianet/7184272", ctx);
        CHECK_EQ(strf(info, "id"), "7184272");
        CHECK_EQ(strf(info, "title"), "Le parcours du tireur capté sur vidéo");
        CHECK_EQ(numf(info, "duration"), 120);
        CHECK_EQ(strf(info, "upload_date"), "20141023");
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "800");
        CHECK_EQ(fmt_id(info, 1), "2500");
        CHECK(subs_has(info, "fr"));
    }
    {
        auto info = extract_url("http://ici.radio-canada.ca/audio-video/media-7527184/barack-obama-au-vietnam", ctx);
        CHECK_EQ(strf(info, "_type"), "url");
        CHECK_EQ(strf(info, "url"), "radiocanada:medianet:7527184");
    }
    {
        auto info = extract_url("http://ici.tou.tv/garfield-tout-court/S2015E17", ctx);
        CHECK_EQ(strf(info, "id"), "122017");
        CHECK_EQ(strf(info, "title"), "Saison 2015 Épisode 17");
        CHECK_EQ(numf(info, "duration"), 1500);
        CHECK_EQ(strf(info, "upload_date"), "20141023");
        CHECK_EQ(strf(info, "series"), "Garfield tout court");
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "800");
        CHECK(subs_has(info, "fr"));
    }
    {
        auto info = extract_url("https://popcorntimes.tv/de/m/A1XCFvz/haensel-und-gretel-opera-fantasy", ctx);
        CHECK_EQ(strf(info, "id"), "A1XCFvz");
        CHECK_EQ(strf(info, "display_id"), "haensel-und-gretel-opera-fantasy");
        CHECK_EQ(strf(info, "title"), "Hänsel und Gretel");
        CHECK_EQ(strf(info, "url"), "https://cdn.example.com/popcorn/haensel.mp4");
        CHECK_EQ(numf(info, "duration"), 4260);
        CHECK_EQ(strf(info, "release_date"), "19541009");
    }
    {
        auto info = extract_url("https://www.nzonscreen.com/title/shoop-shoop-diddy-wop-cumma-cumma-wang-dang-1982", ctx);
        CHECK_EQ(strf(info, "id"), "726ed6585c6bfb30");
        CHECK_EQ(strf(info, "display_id"), "shoop-shoop-diddy-wop-cumma-cumma-wang-dang-1982");
        CHECK_EQ(strf(info, "title"), "Monte Video - \"Shoop Shoop, Diddy Wop\"");
        CHECK_NEAR(numf(info, "duration"), 158.0, 0.01);
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "lo");
        CHECK_EQ(fmt_id(info, 1), "hi");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/nz/lo.mp4");
    }
    {
        auto info = extract_url("http://www.pinkbike.com/video/402811/", ctx);
        CHECK_EQ(strf(info, "id"), "402811");
        CHECK_EQ(strf(info, "title"), "Brandon Semenuk - RAW 100");
        CHECK_EQ(numf(info, "duration"), 100);
        CHECK_EQ(strf(info, "upload_date"), "20150406");
        CHECK_EQ(strf(info, "uploader"), "revelco");
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "720p");
        CHECK_EQ(fmt_id(info, 1), "480p");
    }
    {
        auto info = extract_url("https://event.on24.com/wcc/r/2197467/5DF57BE53237F36A43B478DD36277A84", ctx);
        CHECK_EQ(strf(info, "id"), "2197467");
        CHECK_EQ(strf(info, "title"), "Pearson Test of English General Teacher Training Guide");
        CHECK_EQ(numf(info, "timestamp"), 1582149600);
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "audio");
        CHECK_EQ(fmt_ext(info, 0), "wav");
        CHECK_EQ(fmt_id(info, 1), "video");
        CHECK_EQ(fmt_ext(info, 1), "mp4");
    }
    {
        auto info = extract_url("https://www.mzaalo.com/play/movie/c0958d9f-f90e-4503-a755-44358758921d/Jamun", ctx);
        CHECK_EQ(strf(info, "id"), "c0958d9f-f90e-4503-a755-44358758921d");
        CHECK_EQ(strf(info, "title"), "Jamun");
        CHECK_EQ(numf(info, "duration"), 5527);
        CHECK_EQ(numf(info, "age_limit"), 13);
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "800");
        CHECK(subs_has(info, "en"));
    }
    {
        auto info = extract_url("https://www.expressen.se/tv/ledare/ledarsnack/ledarsnack-om-arbetslosheten-bland-kvinnor-i-speciellt-utsatta-omraden/", ctx);
        CHECK_EQ(strf(info, "id"), "ba90f5a9-78d1-4511-aa02-c177b9c99136");
        CHECK_EQ(strf(info, "title"), "Ledarsnack: Om arbetslösheten");
        CHECK_EQ(numf(info, "duration"), 788);
        CHECK_EQ(numf(info, "timestamp"), 1526637600);
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_id(info, 1), "hls-2500");
    }
    {
        auto info = extract_url("https://www.monstercat.com/release/742779548009", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "742779548009");
        CHECK_EQ(strf(info, "title"), "The Secret Language of Trees");
        CHECK_EQ(strf(info, "release_date"), "20230711");
        CHECK_EQ(arr_size(info, "entries"), 2u);
        CHECK_EQ(entry_str(info, 0, "id"), "track-1");
        CHECK_EQ(entry_str(info, 1, "id"), "track-2");
    }
    {
        auto info = extract_url("https://philharmoniedeparis.fr/fr/live/concert/1129666-danses-symphoniques", ctx);
        CHECK_EQ(strf(info, "id"), "1129666");
        CHECK_EQ(strf(info, "title"), "Danses symphoniques");
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_id(info, 1), "hls-2500");
    }
    {
        auto info = extract_url("https://philharmoniedeparis.fr/fr/live/concert/1032066-akademie-fur-alte-musik-berlin", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "1032066");
        CHECK_EQ(strf(info, "title"), "Concert Chapters");
        CHECK_EQ(arr_size(info, "entries"), 2u);
        CHECK_EQ(entry_str(info, 0, "id"), "1032066-1");
        CHECK_EQ(entry_str(info, 1, "id"), "1032066-2");
    }
    {
        auto info = extract_url("http://www.rtl2.de/sendung/grip-das-motormagazin/folge/folge-203-0", ctx);
        CHECK_EQ(strf(info, "id"), "folge-203-0");
        CHECK_EQ(strf(info, "title"), "GRIP sucht den Sommerkönig");
        CHECK_EQ(numf(info, "duration"), 1234);
        CHECK_EQ(arr_size(info, "formats"), 3u);
        CHECK_EQ(fmt_id(info, 0), "rtmp");
        CHECK_EQ(fmt_url(info, 0), "rtmp://cdn.example.com/ondemand/mp4:grip/video.mp4");
        CHECK_EQ(fmt_id(info, 1), "hls-800");
        CHECK_EQ(fmt_id(info, 2), "hls-2500");
    }
    {
        auto info = extract_url("https://www.cnbc.com/video/2023/12/07/mcdonalds-just-unveiled-cosmcsits-new-spinoff-brand.html", ctx);
        CHECK_EQ(strf(info, "id"), "107344774");
        CHECK_EQ(strf(info, "display_id"), "mcdonalds-just-unveiled-cosmcsits-new-spinoff-brand");
        CHECK_EQ(strf(info, "title"), "Here is a first look at McDonald's new spinoff brand, CosMc's");
        CHECK_EQ(numf(info, "duration"), 65);
        CHECK_EQ(numf(info, "timestamp"), 1701943200);
        CHECK_EQ(strf(info, "channel"), "News Videos");
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_id(info, 1), "hls-2500");
        CHECK_EQ(arr_size(info, "thumbnails"), 1u);
    }
    {
        auto info = extract_url("http://www.gaskrank.tv/tv/motorrad-fun/strike-einparken-durch-anfaenger-crash-mit-groesserem-flurschaden.htm", ctx);
        CHECK_EQ(strf(info, "id"), "201601/26955");
        CHECK_EQ(strf(info, "display_id"), "strike-einparken-durch-anfaenger-crash-mit-groesserem-flurschaden");
        CHECK_EQ(strf(info, "title"), "Strike! Einparken können nur Männer");
        CHECK_EQ(strf(info, "upload_date"), "20170110");
        CHECK_EQ(strf(info, "uploader_id"), "Bikefun");
        CHECK_EQ(arr_size(info, "formats"), 1u);
        CHECK_EQ(fmt_url(info, 0), "https://movies.gaskrank.tv/201601/26955-strike.mp4");
        CHECK_EQ(fmt_ext(info, 0), "mp4");
    }
    {
        auto info = extract_url("https://www.moviepilot.de/movies/some-movie", ctx);
        CHECK_EQ(strf(info, "_type"), "url_transparent");
        CHECK_EQ(strf(info, "ie_key"), "Dailymotion");
        CHECK_EQ(strf(info, "url"), "https://www.dailymotion.com/video/x5kesuj");
        CHECK_EQ(strf(info, "display_id"), "some-movie");
        CHECK_EQ(strf(info, "title"), "Moviepilot Trailer");
    }
    {
        auto info = extract_url("https://www.startv.com.tr/dizi/cocuk/bolumler/3-bolum", ctx);
        CHECK_EQ(strf(info, "id"), "12345");
        CHECK_EQ(strf(info, "display_id"), "3-bolum");
        CHECK_EQ(strf(info, "title"), "StarTV title");
        CHECK_EQ(numf(info, "timestamp"), 1700000000);
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_id(info, 1), "hls-2500");
    }
    {
        auto info = extract_url("https://streetvoice.com/skippylu/songs/123688/", ctx);
        CHECK_EQ(strf(info, "id"), "123688");
        CHECK_EQ(strf(info, "title"), "流浪");
        CHECK_EQ(numf(info, "duration"), 270);
        CHECK_EQ(numf(info, "timestamp"), 1285236000);
        CHECK_EQ(strf(info, "uploader"), "Crispy脆樂團");
        CHECK_EQ(strf(info, "uploader_id"), "999");
        CHECK_EQ(arr_size(info, "formats"), 3u);
        CHECK_EQ(fmt_id(info, 0), "hls");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/sv/hls_file_.mp3.128k");
        CHECK_EQ(fmt_id(info, 1), "http");
        CHECK_EQ(fmt_url(info, 1), "https://cdn.example.com/sv/file_.mp3.128k");
        CHECK_EQ(fmt_id(info, 2), "original");
        CHECK_EQ(fmt_url(info, 2), "https://cdn.example.com/sv/file_original_.mp3.128k");
    }
    {
        auto info = extract_url("https://www.mirror.co.uk/tv/tv-news/love-island-fans-baffled-after-27163139", ctx);
        CHECK_EQ(strf(info, "_type"), "url_transparent");
        CHECK_EQ(strf(info, "ie_key"), "JWPlatform");
        CHECK_EQ(strf(info, "url"), "jwplatform:abc123");
        CHECK_EQ(strf(info, "display_id"), "27163139");
    }
    {
        auto info = extract_url("http://content.jwplatform.com/players/nPripu9l-ALJ3XQCI.js", ctx);
        CHECK_EQ(strf(info, "id"), "nPripu9l");
        CHECK_EQ(strf(info, "title"), "JW Title");
        CHECK_NEAR(numf(info, "duration"), 60.0, 0.01);
        CHECK_EQ(arr_size(info, "formats"), 3u);
        CHECK_EQ(fmt_id(info, 0), "800");
        CHECK_EQ(fmt_id(info, 1), "2500");
        CHECK_EQ(fmt_id(info, 2), "720p");
        CHECK(subs_has(info, "English"));
    }
    {
        auto info = extract_url("https://members.nubiles-porn.com/video/watch/165320/trying-to-focus-my-one-track-mind-s3e1", ctx);
        CHECK_EQ(strf(info, "id"), "165320");
        CHECK_EQ(strf(info, "display_id"), "trying-to-focus-my-one-track-mind-s3e1");
        CHECK_EQ(strf(info, "title"), "Trying To Focus My One Track Mind - S3:E1");
        CHECK_EQ(numf(info, "timestamp"), 1676160000);
        CHECK_EQ(numf(info, "age_limit"), 18);
        CHECK_EQ(strf(info, "availability"), "needs_auth");
        CHECK_EQ(strf(info, "channel"), "Younger Mommy");
        CHECK_EQ(strf(info, "series"), "YoungerMommy");
        CHECK_EQ(strf(info, "thumbnail"), "https://images.nubiles-porn.com/videos/trying_to_focus_my_one_track_mind/samples/cover1280.jpg");
        CHECK_EQ(arr_size(info, "formats"), 1u);
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/nubiles/video.mp4");
    }
    {
        auto info = extract_url("http://news.sportbox.ru/vdl/player/ci/211355", ctx);
        CHECK_EQ(strf(info, "id"), "sb-123");
        CHECK_EQ(strf(info, "title"), "LD title");
        CHECK_EQ(numf(info, "duration"), 90);
        CHECK_EQ(numf(info, "timestamp"), 1672567200);
        CHECK_EQ(arr_size(info, "formats"), 3u);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_id(info, 1), "hls-2500");
        CHECK_EQ(fmt_url(info, 2), "https://cdn.example.com/sportbox/video.mp4");
        CHECK_EQ(arr_size(info, "thumbnails"), 1u);
    }
    {
        auto info = extract_url("http://www.meipai.com/media/531697625", ctx);
        CHECK_EQ(strf(info, "id"), "531697625");
        CHECK_EQ(strf(info, "title"), "Meipai title");
        CHECK_EQ(numf(info, "duration"), 90);
        CHECK_EQ(numf(info, "timestamp"), 1577872800);
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_id(info, 1), "hls-2500");
    }
    {
        auto info = extract_url("https://www.nuvid.com/video/12345", ctx);
        CHECK_EQ(strf(info, "id"), "12345");
        CHECK_EQ(strf(info, "title"), "Nuvid title");
        CHECK_EQ(numf(info, "duration"), 83);
        CHECK_EQ(numf(info, "age_limit"), 18);
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "360p");
        CHECK_EQ(fmt_id(info, 1), "720p");
        CHECK_EQ(arr_size(info, "thumbnails"), 3u);
    }
    {
        auto info = extract_url("https://www.shemaroome.com/movies/dil-hai-tumhaara", ctx);
        CHECK_EQ(strf(info, "id"), "dil-hai-tumhaara");
        CHECK_EQ(strf(info, "title"), "Shemaroo title");
        CHECK_EQ(strf(info, "release_date"), "20200501");
        CHECK_EQ(strf(info, "description"), "Shemaroo desc text");
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "800");
        CHECK_EQ(fmt_id(info, 1), "2500");
        CHECK(subs_has(info, "EN"));
    }
    {
        auto info = extract_url("https://holodex.net/watch/9kQ2GtvDV3s", ctx);
        CHECK_EQ(strf(info, "_type"), "url");
        CHECK_EQ(strf(info, "ie_key"), "Youtube");
        CHECK_EQ(strf(info, "url"), "https://www.youtube.com/watch?v=9kQ2GtvDV3s");
    }
    {
        auto info = extract_url("https://holodex.net/api/v2/playlist/123", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "123");
        CHECK_EQ(strf(info, "title"), "Holodex PL");
        CHECK_EQ(arr_size(info, "entries"), 2u);
        CHECK_EQ(entry_str(info, 0, "ie_key"), "Youtube");
        CHECK_EQ(entry_str(info, 0, "url"), "9kQ2GtvDV3s");
        CHECK_EQ(entry_str(info, 1, "url"), "dQw4w9WgXcQ");
    }
    {
        auto info = extract_url("https://scrolller.com/a-helping-hand-1k9pxikxkw", ctx);
        CHECK_EQ(strf(info, "id"), "a-helping-hand-1k9pxikxkw");
        CHECK_EQ(strf(info, "title"), "Scrolller title");
        CHECK_EQ(numf(info, "age_limit"), 0);
        CHECK_EQ(arr_size(info, "formats"), 1u);
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/scrolller/video.mp4");
        CHECK_EQ(arr_size(info, "thumbnails"), 1u);
    }
    {
        auto info = extract_url("https://vodupload-api.mediaworks.nz/library/asset/published/VID00359", ctx);
        CHECK_EQ(strf(info, "id"), "VID00359");
        CHECK_EQ(strf(info, "title"), "MediaWorks title");
        CHECK_NEAR(numf(info, "duration"), 120.0, 0.01);
        CHECK_EQ(numf(info, "timestamp"), 1577872800);
        CHECK_EQ(strf(info, "channel"), "Newshub");
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "800");
        CHECK_EQ(fmt_id(info, 1), "2500");
        CHECK_EQ(arr_size(info, "thumbnails"), 2u);
    }
    {
        auto info = extract_url("http://www.pornovoisines.com/videos/show/919/recherche-appartement.html", ctx);
        CHECK_EQ(strf(info, "id"), "919");
        CHECK_EQ(strf(info, "display_id"), "recherche-appartement");
        CHECK_EQ(strf(info, "title"), "PV title");
        CHECK_EQ(numf(info, "duration"), 600);
        CHECK_EQ(strf(info, "upload_date"), "20200102");
        CHECK_EQ(numf(info, "age_limit"), 18);
        CHECK_EQ(arr_size(info, "formats"), 3u);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_id(info, 1), "hls-2500");
        CHECK_EQ(fmt_url(info, 2), "https://cdn.example.com/pv/720.mp4");
        CHECK_EQ(fmt_num(info, 2, "height"), 720);
        CHECK(subs_has(info, "fr"));
    }
    {
        auto info = extract_url("https://streamable.com/abc123", ctx);
        CHECK_EQ(strf(info, "id"), "abc123");
        CHECK_EQ(strf(info, "title"), "Streamable reddit title");
        CHECK_NEAR(numf(info, "duration"), 60.0, 0.01);
        CHECK_NEAR(numf(info, "timestamp"), 1700000000.0, 0.01);
        CHECK_EQ(strf(info, "uploader"), "streamuser");
        CHECK_EQ(arr_size(info, "formats"), 1u);
        CHECK_EQ(fmt_id(info, 0), "mp4");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/streamable/video.mp4");
        CHECK_EQ(fmt_num(info, 0, "height"), 720);
    }
    {
        auto info = extract_url("https://gopro.com/v/ZNVvED8QDzR5V", ctx);
        CHECK_EQ(strf(info, "id"), "ZNVvED8QDzR5V");
        CHECK_EQ(strf(info, "title"), "GoPro Collection");
        CHECK_EQ(numf(info, "duration"), 60);
        CHECK_EQ(numf(info, "timestamp"), 1577872800);
        CHECK_EQ(strf(info, "uploader_id"), "goprouser");
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "1080p");
        CHECK_EQ(fmt_id(info, 1), "720p");
    }
    {
        auto info = extract_url("https://www.ndtv.com/video/example-1234567", ctx);
        CHECK_EQ(strf(info, "id"), "1234567");
        CHECK_EQ(strf(info, "title"), "NDTV video title");
        CHECK_EQ(strf(info, "url"), "https://ndtvod.bc-ssl.cdn.bitgravity.com/23372/ndtv/ndtv-video.mp4");
        CHECK_EQ(numf(info, "duration"), 83);
        CHECK_EQ(strf(info, "upload_date"), "20200102");
    }
    {
        auto info = extract_url("https://www.manyvids.com/Video/530341/mv-tips-tricks", ctx);
        CHECK_EQ(strf(info, "id"), "530341");
        CHECK_EQ(strf(info, "title"), "ManyVids title");
        CHECK_EQ(numf(info, "duration"), 300);
        CHECK_EQ(strf(info, "uploader"), "Model One");
        CHECK_EQ(arr_size(info, "formats"), 3u);
        CHECK_EQ(fmt_id(info, 0), "preview");
        CHECK_EQ(fmt_id(info, 1), "transcoded");
        CHECK_EQ(fmt_id(info, 2), "filepath");
        CHECK_EQ(fmt_url(info, 2), "https://cdn.example.com/mv/full_720.mp4");
    }
    {
        auto info = extract_url("http://video.sina.com.cn/v/b/101314253-1290078633.html", ctx);
        CHECK_EQ(strf(info, "id"), "12345");
        CHECK_EQ(strf(info, "title"), "Sina title");
        CHECK_EQ(numf(info, "duration"), 60);
        CHECK_EQ(numf(info, "timestamp"), 1700000000);
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "hd");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/sina/video.mp4?vid=file-1");
        CHECK_EQ(fmt_id(info, 1), "sd");
        CHECK_EQ(fmt_url(info, 1), "https://cdn.example.com/sina/video-sd.mp4?vid=file-2");
    }
    {
        auto info = extract_url("https://cdn.embedly.com/widgets/media.html?src=https%3A%2F%2Fwww.youtube.com%2Fwatch%3Fv%3DdQw4w9WgXcQ&url=https%3A%2F%2Fexample.com", ctx);
        CHECK_EQ(strf(info, "_type"), "url");
        CHECK(starts_with(strf(info, "url"), "https://www.youtube.com/watch?v=dQw4w9WgXcQ#__youtubedl_smuggle="));
    }
    {
        auto info = extract_url("https://html5-player.libsyn.com/embed/episode/id/12345", ctx);
        CHECK_EQ(strf(info, "id"), "12345");
        CHECK_EQ(strf(info, "title"), "Podcast Show - Episode Title");
        CHECK_EQ(strf(info, "upload_date"), "20200102");
        CHECK_EQ(strf(info, "description"), "Libsyn description text");
        CHECK_EQ(arr_size(info, "formats"), 3u);
        CHECK_EQ(fmt_id(info, 0), "libsyn");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/libsyn/ep.mp3");
        CHECK_EQ(fmt_id(info, 1), "main");
        CHECK_EQ(fmt_id(info, 2), "download");
    }
    {
        auto info = extract_url("https://muse.ai/embed/YdTWvUW", ctx);
        CHECK_EQ(strf(info, "id"), "YdTWvUW");
        CHECK_EQ(strf(info, "title"), "MuseAI title");
        CHECK_NEAR(numf(info, "duration"), 60.0, 0.01);
        CHECK_EQ(numf(info, "timestamp"), 1700000000);
        CHECK_EQ(strf(info, "availability"), "public");
        CHECK_EQ(strf(info, "uploader"), "Muse Owner");
        CHECK_EQ(strf(info, "uploader_id"), "museowner");
        CHECK_EQ(arr_size(info, "formats"), 5u);
        CHECK_EQ(fmt_id(info, 0), "source");
        CHECK_EQ(fmt_id(info, 1), "hls-800");
        CHECK_EQ(fmt_id(info, 2), "hls-2500");
        CHECK_EQ(fmt_id(info, 3), "dash-v720");
        CHECK_EQ(fmt_id(info, 4), "dash-v360");
    }
    {
        auto info = extract_url("https://piapro.jp/t/NXYR", ctx);
        CHECK_EQ(strf(info, "id"), "NXYR");
        CHECK_EQ(strf(info, "title"), "Piapro song title");
        CHECK_EQ(strf(info, "url"), "https://cdn.example.com/piapro/song.mp3");
        CHECK_EQ(numf(info, "duration"), 201);
        CHECK_EQ(strf(info, "uploader"), "Creator Name");
        CHECK_EQ(strf(info, "uploader_id"), "creator123");
    }
    {
        auto info = extract_url("https://www.gbnews.com/news/bbc-claudine-gay-harvard-university-antisemitism-row", ctx);
        CHECK_EQ(strf(info, "id"), "52264136");
        CHECK_EQ(strf(info, "display_id"), "bbc-claudine-gay-harvard-university-antisemitism-row");
        CHECK_EQ(strf(info, "title"), "BBC deletes post after furious backlash");
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "800");
        CHECK_EQ(fmt_id(info, 1), "2500");
    }
    {
        auto info = extract_url("https://www.mediaklikk.hu/video/2020/01/02/example/", ctx);
        CHECK_EQ(strf(info, "id"), "12345");
        CHECK_EQ(strf(info, "display_id"), "example");
        CHECK_EQ(strf(info, "title"), "MediaKlikk title");
        CHECK_EQ(strf(info, "upload_date"), "20200102");
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "800");
        CHECK_EQ(fmt_id(info, 1), "2500");
    }
    {
        auto info = extract_url("https://pornbox.com/application/watch-page/212108", ctx);
        CHECK_EQ(strf(info, "id"), "212108");
        CHECK_EQ(strf(info, "title"), "Pornbox Scene");
        CHECK_EQ(numf(info, "duration"), 3600);
        CHECK_EQ(numf(info, "timestamp"), 1577959200);
        CHECK_EQ(numf(info, "age_limit"), 18);
        CHECK_EQ(strf(info, "availability"), "needs_auth");
        CHECK_EQ(strf(info, "uploader"), "Studio One");
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "hd");
        CHECK_EQ(fmt_num(info, 0, "width"), 720);
        CHECK_EQ(fmt_id(info, 1), "1080p");
        CHECK_EQ(fmt_num(info, 1, "width"), 1080);
        CHECK(subs_has(info, "en"));
        CHECK(subs_has(info, "fr"));
    }
    CHECK_THROWS(extract_url("https://pornbox.com/application/watch-page/999", ctx));
    {
        auto info = extract_url("https://podbay.fm/p/behind-the-bastards/e/1647338400", ctx);
        CHECK_EQ(strf(info, "id"), "62306451f4a48e58d0c4d6a8");
        CHECK_EQ(strf(info, "title"), "Part One: Kissinger");
        CHECK_EQ(strf(info, "url"), "https://cdn.example.com/podbay/ep.mp3");
        CHECK_EQ(numf(info, "duration"), 5001);
        CHECK_EQ(numf(info, "timestamp"), 1647338400);
    }
    {
        auto info = extract_url("https://podbay.fm/p/behind-the-bastards", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "behind-the-bastards");
        CHECK_EQ(strf(info, "title"), "Behind the Bastards");
        CHECK_EQ(arr_size(info, "entries"), 2u);
        CHECK_EQ(entry_str(info, 0, "id"), "62306451f4a48e58d0c4d6a8");
        CHECK_EQ(entry_str(info, 1, "id"), "62306451f4a48e58d0c4d6a9");
    }
    {
        auto info = extract_url("https://germanupa.de/mediathek/4-figma-beratung-deine-sprechstunde-fuer-figma-fragen", ctx);
        CHECK_EQ(strf(info, "_type"), "url");
        CHECK_EQ(strf(info, "ie_key"), "Vimeo");
        CHECK_EQ(strf(info, "id"), "4-figma-beratung-deine-sprechstunde-fuer-figma-fragen");
        CHECK(starts_with(strf(info, "url"), "https://player.vimeo.com/video/909179246#__youtubedl_smuggle="));
    }
    {
        auto info = extract_url("http://www.myspass.de/myspass/shows/tvshows/absolute-mehrheit/Absolute-Mehrheit-vom-17022013-Die-Highlights-Teil-2--/11741/", ctx);
        CHECK_EQ(strf(info, "id"), "11741");
        CHECK_EQ(strf(info, "title"), "17.02.2013 - Die Highlights, Teil 2");
        CHECK_EQ(strf(info, "url"), "http://cdn.example.com/myspass2009/11741/1/2/video.mp4");
        CHECK_EQ(numf(info, "duration"), 323);
        CHECK_EQ(strf(info, "series"), "Absolute Mehrheit");
    }
    {
        auto info = extract_url("http://blogs.elpais.com/la-voz-de-inaki/2014/02/tiempo-nuevo-recetas-viejas.html", ctx);
        CHECK_EQ(strf(info, "id"), "tiempo-nuevo-recetas-viejas");
        CHECK_EQ(strf(info, "title"), "Tiempo nuevo, recetas viejas");
        CHECK_EQ(strf(info, "url"), "https://cdn.example.com/elpais/video.mp4");
        CHECK_EQ(strf(info, "upload_date"), "20140206");
        CHECK_EQ(strf(info, "description"), "ElPais desc");
    }
    {
        auto info = extract_url("https://player.mux.com/OCtRWZiZqKvLbnZ32WSEYiGNvHdAmB01j", ctx);
        CHECK_EQ(strf(info, "id"), "OCtRWZiZqKvLbnZ32WSEYiGNvHdAmB01j");
        CHECK_EQ(strf(info, "title"), "OCtRWZiZqKvLbnZ32WSEYiGNvHdAmB01j");
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "800");
        CHECK_EQ(fmt_id(info, 1), "2500");
    }
    {
        auto info = extract_url("https://www.softwhiteunderbelly.com/videos/kenneth-final1", ctx);
        CHECK_EQ(strf(info, "_type"), "url_transparent");
        CHECK_EQ(strf(info, "ie_key"), "VHXEmbed");
        CHECK_EQ(strf(info, "id"), "3201266");
        CHECK_EQ(strf(info, "display_id"), "kenneth-final1");
        CHECK_EQ(strf(info, "title"), "Appalachian Man interview-Kenneth");
        CHECK(starts_with(strf(info, "url"), "https://embed.vhx.tv/videos/3201266?autoplay=1#__youtubedl_smuggle="));
    }
    {
        auto info = extract_url("https://tenant.sharepoint.com/sites/x/stream.aspx?id=abc123", ctx);
        CHECK_EQ(strf(info, "id"), "sp-1");
        CHECK_EQ(strf(info, "display_id"), "abc123");
        CHECK_EQ(strf(info, "title"), "SharePoint title");
        CHECK_NEAR(numf(info, "duration"), 60.0, 0.01);
        CHECK_EQ(strf(info, "uploader_id"), "user1");
        CHECK_EQ(arr_size(info, "formats"), 7u);
        CHECK_EQ(fmt_id(info, 0), "dash-v720");
        CHECK_EQ(fmt_id(info, 1), "dash-v360");
        CHECK_EQ(fmt_id(info, 2), "hls-800");
        CHECK_EQ(fmt_id(info, 3), "hls-2500");
        CHECK_EQ(fmt_id(info, 4), "hls-vnext-800");
        CHECK_EQ(fmt_id(info, 5), "hls-vnext-2500");
        CHECK_EQ(fmt_id(info, 6), "source");
        CHECK_EQ(fmt_ext(info, 6), "unknown_video");
    }
    {
        auto urls = plyr_extract_embed_urls("https://www.dhm.de/zeughauskino/filmreihen/online-filmreihen/filme-des-marshall-plans/200000000-mouths/", kPlyrVimeoPage);
        CHECK_EQ(urls.size(), 1u);
        CHECK_EQ(strf(urls[0], "url"), "https://player.vimeo.com/video/522319456/90e5c96063?dnt=1#__youtubedl_smuggle=%7B%22referer%22%3A+%22https%3A%2F%2Fwww.dhm.de%2Fzeughauskino%2Ffilmreihen%2Fonline-filmreihen%2Ffilme-des-marshall-plans%2F200000000-mouths%2F%22%7D");
    }
    {
        auto urls = plyr_extract_embed_urls("https://www.inarcassa.it/", kPlyrYoutubePage);
        CHECK_EQ(urls.size(), 1u);
        CHECK_EQ(strf(urls[0], "url"), "https://youtube.com/watch?v=GF-BjYKoAqI");
    }
    {
        auto urls = plyr_extract_embed_urls("https://www.vnis.edu.vn", kPlyrVnisPage);
        CHECK_EQ(urls.size(), 1u);
        CHECK_EQ(strf(urls[0], "url"), "https://youtube.com/watch?v=B1TZV8rNZoc");
    }

    return test_finish("test_extractors_group22");
}
