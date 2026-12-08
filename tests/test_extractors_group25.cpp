// Tests for src/extractors_group25.cpp (site extractors, group 25).
// The fetcher serves canned pages, so no real site is contacted.
// Fixtures are the same canned pages/JSON as in
// cpp/scripts/oracle_group25.py; expected values are from
// cpp/scripts/oracle_group25.out (fresh run 2026-12-08).
#include "extractor_base.hpp"
#include "extractors_group25.hpp"
#include "utils_url.hpp"

#include <functional>
#include <memory>
#include <string>
#include <utility>

#include "test_common.hpp"

using namespace ytdlp;

static const char* kM3u8Master = R"G25(#EXTM3U
#EXT-X-VERSION:3
#EXT-X-STREAM-INF:BANDWIDTH=800000,RESOLUTION=640x360,CODECS="avc1.4d401e,mp4a.40.2"
low.m3u8
#EXT-X-STREAM-INF:BANDWIDTH=2500000,RESOLUTION=1280x720,CODECS="avc1.64001f,mp4a.40.2"
high.m3u8
)G25";
static const char* kMpd = R"G25(<?xml version="1.0" encoding="UTF-8"?>
<MPD xmlns="urn:mpeg:dash:schema:mpd:2011" mediaPresentationDuration="PT60S" type="static">
  <Period id="p0" duration="PT60S">
    <AdaptationSet mimeType="video/mp4" contentType="video">
      <SegmentTemplate timescale="1" duration="6" media="seg-$Number$.m4s" initialization="init-$Bandwidth$.m4s"/>
      <Representation id="v720" bandwidth="2500000" width="1280" height="720" codecs="avc1.64001f" frameRate="30"/>
      <Representation id="v360" bandwidth="800000" width="640" height="360" codecs="avc1.4d401e"/>
    </AdaptationSet>
  </Period>
</MPD>)G25";
static const char* kIsm = R"G25(<?xml version="1.0" encoding="utf-8"?>
<SmoothStreamingMedia MajorVersion="2" MinorVersion="0" Duration="7700000000" TimeScale="10000000">
  <StreamIndex Type="video" Url="QualityLevels({bitrate})/Fragments(video={start time})" QualityLevels="2" Chunks="2">
    <QualityLevel Index="0" Bitrate="800000" FourCC="H264" MaxWidth="640" MaxHeight="360" CodecPrivateData="000000016764001eacd9405005bb01100000300010000030014601831a80101000468ee3c80"/>
    <QualityLevel Index="1" Bitrate="2500000" FourCC="H264" MaxWidth="1280" MaxHeight="720" CodecPrivateData="000000016764001fadd9405005bb01100000300010000030014601831a80101000468ee3c80"/>
    <c d="20000000"/><c d="20000000"/>
  </StreamIndex>
  <StreamIndex Type="audio" Url="QualityLevels({bitrate})/Fragments(audio={start time})" QualityLevels="1" Chunks="2">
    <QualityLevel Index="0" Bitrate="128000" FourCC="AACL" CodecPrivateData="1210"/>
    <c d="20000000"/><c d="20000000"/>
  </StreamIndex>
</SmoothStreamingMedia>)G25";
static const char* kNexxArcAzure = R"G25({"result": {"general": {"ID": 1701834, "title": "Mein Leben mit 'nem TikTok E-Boy", "subtitle": "Mein Leben mit 'nem TikTok E-Boy", "description": "Nexx desc", "year": "2020", "studio": "funk", "runtime": "12:50", "uploaded": "1595600027", "hash": "abc123hash"}, "streamdata": {"cdnType": "azure", "azureLocator": "loc123", "azureAccount": "nexxplayplus01", "azureFileDistribution": "1000:640x360,2000:1280x720"}, "imagedata": {"thumb": "https://cdn.example.com/nexx/thumb.jpg"}, "protectiondata": {}, "captiondata": [{"language": "de", "language_long": "Deutsch", "data": [{"fromms": 0, "toms": 2000, "caption": "Hello"}, {"fromms": 2000, "toms": 4000, "caption": "World"}]}, {"language": "en", "url": "https://cdn.example.com/nexx/caps-en.vtt", "format": "vtt"}], "episodedata": {"general": {"episode": 2, "season": 2}}, "connectedmedia": [{"title": "Person One"}, {"title": "Person Two"}]}})G25";
static const char* kNexxArcFree = R"G25({"result": {"general": {"ID": 1701834, "title": "Mein Leben mit 'nem TikTok E-Boy", "subtitle": "Mein Leben mit 'nem TikTok E-Boy", "description": "Nexx desc", "year": "2020", "studio": "funk", "runtime": "12:50", "uploaded": "1595600027", "hash": "abc123hash"}, "streamdata": {"cdnType": "free", "originalDomain": "cdn.example.com", "applyFolderHierarchy": 1, "azureFileDistribution": "1000:640x360,2000:1280x720", "applyAzureStructure": 0, "cdnProvider": "ak", "cdnPathHLS": "hls.example.com", "cdnPathDASH": "dash.example.com"}, "imagedata": {"thumb": "https://cdn.example.com/nexx/thumb.jpg"}, "protectiondata": {}, "captiondata": [{"language": "de", "language_long": "Deutsch", "data": [{"fromms": 0, "toms": 2000, "caption": "Hello"}, {"fromms": 2000, "toms": 4000, "caption": "World"}]}, {"language": "en", "url": "https://cdn.example.com/nexx/caps-en.vtt", "format": "vtt"}], "episodedata": {"general": {"episode": 2, "season": 2}}, "connectedmedia": [{"title": "Person One"}, {"title": "Person Two"}]}})G25";
static const char* kNexxArc3q = R"G25({"result": {"general": {"ID": 1701834, "title": "Mein Leben mit 'nem TikTok E-Boy", "subtitle": "Mein Leben mit 'nem TikTok E-Boy", "description": "Nexx desc", "year": "2020", "studio": "funk", "runtime": "12:50", "uploaded": "1595600027", "hash": "abc123hash"}, "streamdata": {"cdnType": "3q", "qAccount": "qa1", "qPrefix": "qp", "qLocator": "ql", "qHash": "qh1", "qReferences": "720p:2000:ref720,360p:800:ref360", "azureFileDistribution": "1000:640x360,2000:1280x720"}, "imagedata": {"thumb": "https://cdn.example.com/nexx/thumb.jpg"}, "protectiondata": {"key": "protkey"}, "captiondata": [{"language": "de", "language_long": "Deutsch", "data": [{"fromms": 0, "toms": 2000, "caption": "Hello"}, {"fromms": 2000, "toms": 4000, "caption": "World"}]}, {"language": "en", "url": "https://cdn.example.com/nexx/caps-en.vtt", "format": "vtt"}], "episodedata": {"general": {"episode": 2, "season": 2}}, "connectedmedia": [{"title": "Person One"}, {"title": "Person Two"}]}})G25";
static const char* kNexxArcEmpty = R"G25({})G25";
static const char* kNexxSession = R"G25({"result": {"general": {"cid": "cid123"}, "device": {"domaintoken": "0123456789abcdefghijklmnopqrstuvwxyzABCD"}}})G25";
static const char* kNexxByidFreeCe = R"G25({"result": {"general": {"ID": 1269984, "title": "Mein Leben mit 'nem TikTok E-Boy", "subtitle": "Mein Leben mit 'nem TikTok E-Boy", "description": "Nexx desc", "year": "2020", "studio": "funk", "runtime": "12:50", "uploaded": "1595600027", "hash": "abc123hash"}, "streamdata": {"cdnType": "free", "originalDomain": "cdn.example.com", "applyFolderHierarchy": 0, "azureFileDistribution": "1000:640x360,2000:1280x720", "applyAzureStructure": 1, "cdnProvider": "ce", "cdnPathHTTP": "http.example.com", "cdnPathDASH": "dash.example.com", "cdnPathHLS": "hls.example.com"}, "imagedata": {"thumb": "https://cdn.example.com/nexx/thumb.jpg"}, "protectiondata": {}, "captiondata": [{"language": "de", "language_long": "Deutsch", "data": [{"fromms": 0, "toms": 2000, "caption": "Hello"}, {"fromms": 2000, "toms": 4000, "caption": "World"}]}, {"language": "en", "url": "https://cdn.example.com/nexx/caps-en.vtt", "format": "vtt"}], "episodedata": {"general": {"episode": 2, "season": 2}}, "connectedmedia": [{"title": "Person One"}, {"title": "Person Two"}]}})G25";
static const char* kNexxEmbedPage = R"G25(<html><head><title>Nexx embed</title></head><body>
<script src="//arc.nexx.cloud/741/sdk.js"></script>
<script>onPLAYReady(function(){ _play.init('player', '1701834'); });</script>
</body></html>)G25";
static const char* kVidyardPlayer = R"G25({"payload": {"chapters": [{"facadeUuid": "QV1U8a2yzcxigw7VFnqKyg", "videoId": 29018255, "name": "How to Lawfully Collect the Maximum Amount of Data From Android Devices", "description": "Vidyard desc", "milliseconds": 134315, "seconds": 134, "thumbnailUrls": {"small": "https://cdn.vidyard.com/thumbnails/29018255/small.jpg", "normal": "https://cdn.vidyard.com/thumbnails/29018255/normal.jpg"}, "tags": [{"name": "tag1"}, {"name": "tag2"}], "sources": {"hls": [{"profile": "auto", "url": "https://cdn.example.com/vd/master.m3u8"}], "mp4": [{"profile": "720p", "url": "https://cdn.example.com/vd/720.mp4", "mimeType": "video/mp4"}]}, "captions": [{"vttUrl": "https://cdn.example.com/vd/caps-en.vtt", "language": "en", "name": "English"}]}], "playerUuid": "puuid-1", "name": "Cellebrite player"}})G25";
static const char* kVidyardMeta = R"G25({"name": "Meta title", "seconds": 134, "thumbnailUrl": "https://cdn.example.com/vd/meta-thumb.jpg", "videoSections": [{"title": "Intro", "milliseconds": 0}, {"title": "Main", "milliseconds": 5000}]})G25";
static const char* kCellebritePage = R"G25(<html><head>
<meta property="og:description" content="Cellebrite og desc">
<meta property="og:image" content="https://cellebrite.com/wp-content/uploads/2022/07/thumb.png">
</head><body>
<iframe src="//play.vidyard.com/QV1U8a2yzcxigw7VFnqKyg"></iframe>
</body></html>)G25";
static const char* kRideHomePage = R"G25(<html><body>
<div class="iframeContainer" data-src="https://rss.art19.com/episodes/540e5493-9fe6-4c14-a488-dc508d8794b2.mp3"></div>
<div class="iframeContainer" data-src="https://example.com/not-art19.mp3"></div>
</body></html>)G25";
static const char* kOneNewsPage = R"G25(<html><head><title>1News</title></head><body><script>Fusion.globalContent = {"headlines": {"basic": "Cows painted green on Parliament lawn in climate protest"}, "content_elements": [{"subtype": "video", "embed": {"config": {"brightcoveAccount": "963482464001", "brightcoveVideoId": "6312993358112"}}}, {"subtype": "youtube", "referent": {"id": "https://www.youtube.com/watch?v=s4wEB9neTfU"}}, {"subtype": "text", "content": "plain text"}]};</script></body></html>)G25";
static const char* kSampleFocusPage = R"G25(<html><head>
<meta property="og:title" content="Lil Peep Sad Emo Guitar">
<meta property="og:image" content="https://cdn.example.com/sf/wave.png">
</head><body>
<h1>Lil Peep Sad Emo Guitar</h1>
<input type="hidden" id="sample_id" value="40316">
<input type="hidden" id="sample_mp3" value="https://cdn.example.com/sf/song.mp3">
<p class="comment-author"><a href="/users/alice">Alice</a></p><p class="comment-body">Great sample</p>
<p class="comment-author"><a href="/users/bob">Bob</a></p><p class="comment-body">Nice one</p>
<p>By <a href="/users/capsctrl">CapsCtrl</a></p>
<div typeof="BreadcrumbList"><span property="name">Samples</span><span property="name">Guitar</span><span property="name">Electric guitar</span></div>
<a href="/license">Standard License</a>
<span class="sample-40316-favorites-count">123</span>
<span class="comments-count">45</span>
</body></html>)G25";
static const char* kRkEpisode = R"G25({"title": "#5: It’s okay to be immaterial", "content": "<p>Episode desc</p>", "published": "20.05.2021", "mixcloud_url": "https://www.mixcloud.com/radiokapital/ep5/", "tags": [{"name": "tag1"}, {"name": "tag2"}], "show": {"title": "Tutaj są smoki"}})G25";
static const char* kRkEpisode2 = R"G25({"title": "Episode two", "content": "<p>Episode desc</p>", "published": "20.05.2021", "mixcloud_url": "https://www.mixcloud.com/radiokapital/ep6/", "tags": [{"name": "tag1"}, {"name": "tag2"}], "show": {"title": "Tutaj są smoki"}})G25";
static const char* kRkEpisode3 = R"G25({"title": "Episode three", "content": "<p>Episode desc</p>", "published": "20.05.2021", "mixcloud_url": "https://www.mixcloud.com/radiokapital/ep7/", "tags": [{"name": "tag1"}, {"name": "tag2"}], "show": {"title": "Tutaj są smoki"}})G25";
static const char* kRkShow = R"G25({"id": 100, "title": "WĘSZ", "content": "<p>Show desc</p>"})G25";
static const char* kRkListP1 = R"G25({"items": [{"title": "#5: It’s okay to be immaterial", "content": "<p>Episode desc</p>", "published": "20.05.2021", "mixcloud_url": "https://www.mixcloud.com/radiokapital/ep5/", "tags": [{"name": "tag1"}, {"name": "tag2"}], "show": {"title": "Tutaj są smoki"}}, {"title": "Episode two", "content": "<p>Episode desc</p>", "published": "20.05.2021", "mixcloud_url": "https://www.mixcloud.com/radiokapital/ep6/", "tags": [{"name": "tag1"}, {"name": "tag2"}], "show": {"title": "Tutaj są smoki"}}], "next": "https://www.radiokapital.pl/wp-json/kapital/v1/episodes?show=wesz&page=2"})G25";
static const char* kRkListP2 = R"G25({"items": [{"title": "Episode three", "content": "<p>Episode desc</p>", "published": "20.05.2021", "mixcloud_url": "https://www.mixcloud.com/radiokapital/ep7/", "tags": [{"name": "tag1"}, {"name": "tag2"}], "show": {"title": "Tutaj są smoki"}}], "next": null})G25";
static const char* kHseShowPage = R"G25(<html><body><script>window.__REDUX_DATA__ = {"tvShowPage": {"tvShowVideo": {"sources": [{"mimetype": "application/x-mpegURL", "url": "https://cdn.example.com/hse/index.m3u8"}, {"mimetype": "video/mp4", "url": "https://cdn.example.com/hse/video.mp4"}], "poster": "https://cdn.example.com/hse/poster.jpg"}, "tvShow": {"title": "Pfeffinger Mode & Accessoires", "date": "2021-12-06", "hour": "10", "actionFieldText": "tvShow | HSE24_foo", "presenter": "Arina Pirayesh"}}};</script></body></html>)G25";
static const char* kHseProductPage = R"G25(<html><body><script>window.__REDUX_DATA__ = {"productContent": {"productContent": {"videos": [{"sources": [{"mimetype": "application/x-mpegURL", "url": "https://cdn.example.com/hse/p-index.m3u8"}], "poster": "https://cdn.example.com/hse/p-poster.jpg"}]}}, "productDetail": {"product": {"name": {"short": "Hose im Ponte-Mix"}, "brand": {"brandName": "Judith Williams"}}}};</script></body></html>)G25";
static const char* kIhEpisode = R"G25({"episode": {"title": "Part One: Alexander Lukashenko: The Dictator of Belarus", "mediaUrl": "https://cdn.example.com/ih/ep.mp3?x=1", "imageUrl": "https://cdn.example.com/ih/thumb.jpg", "description": "<p>IHeart desc</p>", "startDate": 1597741200000, "duration": 3600}})G25";
static const char* kIhPodcastEps = R"G25({"data": [{"id": 111, "title": "Ep one", "mediaUrl": "https://cdn.example.com/ih/e1.mp3", "imageUrl": "https://cdn.example.com/ih/e1.jpg", "description": "<p>E1 desc</p>", "startDate": 1597741200000, "duration": 100}, {"id": 222, "title": "Ep two", "mediaUrl": "https://cdn.example.com/ih/e2.mp3", "imageUrl": "https://cdn.example.com/ih/e2.jpg", "description": "<p>E2 desc</p>", "startDate": 1597827600000, "duration": 200}, {"title": "No id episode"}]})G25";
static const char* kIhPodcast = R"G25({"title": "It Could Happen Here", "description": "Podcast desc"})G25";
static const char* kAdPage = R"G25(<html><body><script>playAudio('player_entry_9485');</script></body></html>)G25";
static const char* kAdJson = R"G25({"entry_id": 9485, "entry_title": "Hula Hula Calls", "path": "https://cdn.example.com/ad/song.mp3", "designer_name": "unclemaki", "designer_id": "13512", "entry_url": "http://nokiatune.audiodraft.com/entry/5874", "entry_likes": "42", "entry_rating": "5"})G25";
static const char* kAdJsonGeneric = R"G25({"entry_id": 30138, "entry_title": "DROP in sound_V2", "path": "https://cdn.example.com/ad/song2.mp3", "designer_name": "TiagoSilva", "designer_id": "19452", "entry_url": "https://www.audiodraft.com/contests/570#entries&eid=30138", "entry_likes": "7", "entry_rating": "4"})G25";
static const char* kRinseEntry = R"G25({"entry": {"id": 1536535, "title": "Club Glow - 15/12/2023 - 20:00", "fileUrl": "https://cdn.example.com/rinse/ep.mp3", "episodeDate": "2023-12-15T20:00:00Z", "featuredImage": [{"filename": "img.jpg"}], "slug": "club-glow-15-12-2023-2000"}})G25";
static const char* kRinseShow = R"G25({"entry": {"title": "[re]sources", "description": "Show desc"}, "episodes": [{"id": 1536535, "title": "Club Glow - 15/12/2023 - 20:00", "fileUrl": "https://cdn.example.com/rinse/ep.mp3", "episodeDate": "2023-12-15T20:00:00Z", "featuredImage": [{"filename": "img.jpg"}], "slug": "club-glow-15-12-2023-2000"}, {"id": 1536536, "title": "Second ep", "fileUrl": "https://cdn.example.com/rinse/ep2.mp3", "episodeDate": "2023-12-15T20:00:00Z", "featuredImage": [{"filename": "img.jpg"}], "slug": "second-ep"}, {"id": 1536537, "title": "Jpg only", "fileUrl": "https://cdn.example.com/rinse/ep3.jpg", "episodeDate": "2023-12-15T20:00:00Z", "featuredImage": [{"filename": "img.jpg"}], "slug": "jpg-ep"}]})G25";
static const char* kGronkhInfo = R"G25({"title": "H.O.R.D.E. - DAS ZWEiTE ZEiTALTER Session 1", "views": 1234, "preview_url": "https://01.cdn.vod.farm/preview/9e2555d3a23bf4e5c5b7c6b3b70a9d84.jpg", "created_at": "2022-11-11T10:00:00Z", "source_length": 31463, "vtt_url": "https://cdn.example.com/gr/caps.vtt", "chapters": [{"title": "Ch1", "offset": 0}, {"title": "Ch2", "offset": 100.5}, {"title": "NoOffset"}]})G25";
static const char* kGronkhPlaylist = R"G25({"playlist_url": "https://cdn.example.com/gr/index.m3u8"})G25";
static const char* kGronkhFeedRecent = R"G25({"discovery": [{"episode": 657, "title": "T1"}, {"episode": 536, "title": "T2"}]})G25";
static const char* kGronkhFeedViews = R"G25({"discovery": [{"episode": 546, "title": "T3"}]})G25";
static const char* kGronkhVodsP1 = R"G25({"results": {"videos": [{"episode": 657, "title": "V1"}, {"episode": 536, "title": "V2"}]}})G25";
static const char* kGronkhVodsP2 = R"G25({"results": {"videos": []}})G25";
static const char* kMarkizaJw = R"G25({"details": {"name": "Oteckovia 109", "duration": "46:00"}, "playlist": [{"mediaid": "139078", "title": "Oteckovia 109", "description": "Markiza desc", "image": "https://cdn.example.com/mk/thumb.jpg", "sources": [{"file": "https://cdn.example.com/mk/720.mp4", "type": "mp4", "label": "720p"}, {"file": "https://cdn.example.com/mk/index.m3u8", "type": "hls"}], "tracks": [{"kind": "captions", "file": "https://cdn.example.com/mk/caps.vtt", "label": "Slovak"}]}]})G25";
static const char* kMarkizaPage = R"G25(<html><body>
<script>initPlayer_139355();</script>
<div data-entity="139356"></div>
<div id="player_139357"></div>
<div id="player_139355"></div>
</body></html>)G25";
static const char* kNateClip = R"G25({"clipTitle": "LCK final opening", "synopsis": "Nate desc", "contentImg": "https://cdn.example.com/nate/thumb.jpg", "broadDate": "2018-09-08", "regDate": "2018-09-08", "targetAge": 15, "playTime": 73, "smcUriList": ["https://cdn.example.com/nate/v_31", "https://cdn.example.com/nate/v_34"], "programTitle": "2018 LCK", "programSeq": 3606, "hashTag": "a,b,c"})G25";
static const char* kNateProgP1 = R"G25({"content": [{"clipSeq": 111}, {"clipSeq": 222}], "last": false})G25";
static const char* kNateProgP2 = R"G25({"content": [{"clipSeq": 333}], "last": true})G25";
static const char* kPalcoSong = R"G25({"data": {"artist": {"music": {"musicID": 3162927, "title": "Nossas Composicoes - CUIDA BEM DELA", "duration": 210, "plays": 123, "hls": "https://cdn.example.com/palco/hls.m3u8", "mp3File": "https://cdn.example.com/palco/song.mp3"}}}})G25";
static const char* kPalcoArtist = R"G25({"data": {"artist": {"artistID": 358396, "name": "Conde do Forro", "musics": {"nodes": [{"musicID": 1, "title": "Song one", "duration": 100, "plays": 10, "hls": null, "mp3File": "https://cdn.example.com/palco/s1.mp3"}, {"musicID": 2, "title": "Song two", "duration": 200, "plays": 20, "hls": "https://cdn.example.com/palco/s2.m3u8", "mp3File": null}]}}}})G25";
static const char* kPalcoVideo = R"G25({"data": {"artist": {"music": {"youtubeID": "_pD1nR2qqPg"}}}})G25";
static const char* kPartiVideo = R"G25({"livestream_recording": "rec/66284.mp4", "event_title": "NOW LIVE ", "user_name": "ItZTMGG", "event_file": "https://media.parti.com/thumb.png", "category_name": "Gaming", "event_start_ts": 1743044379})G25";
static const char* kPartiUser = R"G25({"user_id": "u123"})G25";
static const char* kPartiLive = R"G25({"channel_info": {"channel": {"is_live": true, "playback_url": "https://cdn.example.com/parti/live.m3u8"}, "livestream_event_info": {"event_name": "Live event", "event_description": "Live desc", "livestream_preview_file": "https://cdn.example.com/parti/preview.png"}, "stream": {"start_time": "2025-03-27T10:00:00Z", "viewer_count": 42}}})G25";
static const char* kWwePage = R"G25(<html><body><script>Drupal.settings, {"WWEVideoLanding": {"initialVideoId": "40048199", "initialVideo": {"playlist": [{"nid": 40048199, "title": "Daniel Bryan vs. Andrade", "description": "WWE desc", "file": "https://cdn.example.com/wwe/index.m3u8", "image": "/images/thumb.jpg", "show_name": "SmackDown", "episode_name": "Ep1", "tracks": [{"kind": "captions", "file": "https://cdn.example.com/wwe/caps.vtt", "label": "English"}, {"kind": "subtitles", "file": "https://cdn.example.com/wwe/caps-de.vtt", "label": "Deutsch"}]}]}}});</script></body></html>)G25";
static const char* kWwePlaylistPage = R"G25(<html><body><div data-video='{"playlist": [{"nid": 111, "title": "T1", "description": "d1", "file": "https://cdn.example.com/wwe/a.m3u8", "image": "/i1.jpg"}]}'></div><div data-video='{"playlist": [{"nid": 222, "title": "T2", "description": "d2", "file": "https://cdn.example.com/wwe/b.m3u8", "image": "/i2.jpg", "show_name": "Raw", "episode_name": "Ep2", "tracks": [{"kind": "captions", "file": "https://cdn.example.com/wwe/c2.vtt", "label": "English"}]}]}'></div><div data-video='not json'></div></body></html>)G25";

static bool starts_with(const std::string& s, const std::string& prefix) {
    return s.rfind(prefix, 0) == 0;
}
static bool contains(const std::string& s, const std::string& sub) {
    return s.find(sub) != std::string::npos;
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
        // Nexx (same order as the oracle's fake_request)
        if (starts_with(url, "https://arc.nexx.cloud/api/video/1701834.json"))
            return FetchResult{kNexxArcAzure, url};
        if (starts_with(url, "https://arc.nexx.cloud/api/video/1701835.json"))
            return FetchResult{kNexxArcFree, url};
        if (starts_with(url, "https://arc.nexx.cloud/api/video/1701836.json"))
            return FetchResult{kNexxArc3q, url};
        if (starts_with(url, "https://arc.nexx.cloud/api/video/1269984.json"))
            return FetchResult{kNexxArcEmpty, url};
        if (starts_with(url, "https://api.nexx.cloud/v3/741/session/init"))
            return FetchResult{kNexxSession, url};
        if (starts_with(url, "https://api.nexx.cloud/v3/741/videos/byid/1269984"))
            return FetchResult{kNexxByidFreeCe, url};
        if (starts_with(url, "http://embed.nexx.cloud/748/"))
            return FetchResult{kNexxEmbedPage, url};
        if (contains(url, "cdn.example.com/nexx/") && url.size() >= 5 &&
            url.compare(url.size() - 5, 5, ".m3u8") == 0)
            return FetchResult{kM3u8Master, url};
        if (contains(url, ".mp4.csmil/master."))
            return FetchResult{kM3u8Master, url};
        if (contains(url, "format=m3u8-aapl"))
            return FetchResult{kM3u8Master, url};
        if (contains(url, "format=mpd-time-csf"))
            return FetchResult{kMpd, url};
        if (url.size() >= 9 && url.compare(url.size() - 9, 9, "/Manifest") == 0)
            return FetchResult{kIsm, url};
        if (contains(url, "/Manifest?"))
            return FetchResult{kIsm, url};
        if (contains(url, "cdnPathDASH") || contains(url, "dash.example.com"))
            return FetchResult{kMpd, url};
        // Vidyard / Cellebrite
        if (starts_with(url, "https://cellebrite.com/"))
            return FetchResult{kCellebritePage, url};
        if (starts_with(url, "https://play.vidyard.com/player/QV1U8a2yzcxigw7VFnqKyg.json"))
            return FetchResult{kVidyardPlayer, url};
        if (starts_with(url, "https://play.vidyard.com/video/QV1U8a2yzcxigw7VFnqKyg"))
            return FetchResult{kVidyardMeta, url};
        if (starts_with(url, "https://cdn.example.com/vd/master.m3u8"))
            return FetchResult{kM3u8Master, url};
        // RideHome
        if (starts_with(url, "https://www.ridehome.info/show/"))
            return FetchResult{kRideHomePage, url};
        // OneNewsNZ
        if (contains(url, "1news.co.nz") || contains(url, "onenews.co.nz"))
            return FetchResult{kOneNewsPage, url};
        // SampleFocus
        if (starts_with(url, "https://samplefocus.com/samples/"))
            return FetchResult{kSampleFocusPage, url};
        // RadioKapital
        if (starts_with(url, "https://www.radiokapital.pl/wp-json/kapital/v1/episodes/5-its-okay-to-be-immaterial"))
            return FetchResult{kRkEpisode, url};
        if (starts_with(url, "https://www.radiokapital.pl/wp-json/kapital/v1/shows/wesz"))
            return FetchResult{kRkShow, url};
        if (starts_with(url, "https://www.radiokapital.pl/wp-json/kapital/v1/episodes")) {
            if (contains(url, "page=2")) return FetchResult{kRkListP2, url};
            return FetchResult{kRkListP1, url};
        }
        // HSE
        if (starts_with(url, "https://www.hse.de/dpl/c/tv-shows/"))
            return FetchResult{kHseShowPage, url};
        if (starts_with(url, "https://www.hse.de/dpl/p/product/"))
            return FetchResult{kHseProductPage, url};
        if (starts_with(url, "https://cdn.example.com/hse/") &&
            url.size() >= 5 && url.compare(url.size() - 5, 5, ".m3u8") == 0)
            return FetchResult{kM3u8Master, url};
        // IHeart
        if (starts_with(url, "https://api.iheart.com/api/v3/podcast/episodes/70346499"))
            return FetchResult{kIhEpisode, url};
        if (starts_with(url, "https://api.iheart.com/api/v3/podcast/podcasts/30717896/episodes"))
            return FetchResult{kIhPodcastEps, url};
        if (starts_with(url, "https://api.iheart.com/api/v3/podcast/podcasts/30717896"))
            return FetchResult{kIhPodcast, url};
        // Audiodraft
        if (starts_with(url, "http://nokiatune.audiodraft.com/entry/"))
            return FetchResult{kAdPage, url};
        if (starts_with(url, "https://www.audiodraft.com/scripts/general/player/getPlayerInfoNew.php")) {
            if (req.data && contains(*req.data, "player_entry_30138"))
                return FetchResult{kAdJsonGeneric, url};
            return FetchResult{kAdJson, url};
        }
        // RinseFM
        if (starts_with(url, "https://rinse.fm/api/query/v1/episodes/"))
            return FetchResult{kRinseEntry, url};
        if (starts_with(url, "https://rinse.fm/api/query/v1/shows/"))
            return FetchResult{kRinseShow, url};
        // Gronkh
        if (starts_with(url, "https://api.gronkh.tv/v1/video/info?episode=657"))
            return FetchResult{kGronkhInfo, url};
        if (starts_with(url, "https://api.gronkh.tv/v1/video/playlist?episode=657"))
            return FetchResult{kGronkhPlaylist, url};
        if (starts_with(url, "https://api.gronkh.tv/v1/video/discovery/recent"))
            return FetchResult{kGronkhFeedRecent, url};
        if (starts_with(url, "https://api.gronkh.tv/v1/video/discovery/views"))
            return FetchResult{kGronkhFeedViews, url};
        if (starts_with(url, "https://api.gronkh.tv/v1/search")) {
            if (contains(url, "offset=25")) return FetchResult{kGronkhVodsP2, url};
            return FetchResult{kGronkhVodsP1, url};
        }
        if (starts_with(url, "https://cdn.example.com/gr/index.m3u8"))
            return FetchResult{kM3u8Master, url};
        // Markiza
        if (starts_with(url, "http://videoarchiv.markiza.sk/json/video_jwplayer7.json"))
            return FetchResult{kMarkizaJw, url};
        if (contains(url, "markiza.sk") || contains(url, "tvnoviny.sk"))
            return FetchResult{kMarkizaPage, url};
        if (starts_with(url, "https://cdn.example.com/mk/index.m3u8"))
            return FetchResult{kM3u8Master, url};
        // Nate
        if (starts_with(url, "https://tv.nate.com/api/v1/clip/1848976"))
            return FetchResult{kNateClip, url};
        if (starts_with(url, "https://tv.nate.com/api/v1/program/27987/clip/ranking")) {
            if (contains(url, "page=2")) return FetchResult{kNateProgP2, url};
            return FetchResult{kNateProgP1, url};
        }
        // PalcoMP3
        if (starts_with(url, "https://www.palcomp3.com.br/graphql/")) {
            if (contains(url, "maiaraemaraisaoficial")) {
                if (contains(url, "youtubeID")) return FetchResult{kPalcoVideo, url};
                return FetchResult{kPalcoSong, url};
            }
            return FetchResult{kPalcoArtist, url};
        }
        // Parti
        if (starts_with(url, "https://prod-api.parti.com/parti_v2/profile/get_livestream_channel_info/recent/66284"))
            return FetchResult{kPartiVideo, url};
        if (starts_with(url, "https://prod-api.parti.com/parti_v2/profile/user_id_from_name/247CryptoTracker"))
            return FetchResult{kPartiUser, url};
        if (starts_with(url, "https://prod-api.parti.com/parti_v2/profile/get_livestream_channel_info/u123"))
            return FetchResult{kPartiLive, url};
        if (starts_with(url, "https://media.parti.com/rec/"))
            return FetchResult{kM3u8Master, url};
        if (starts_with(url, "https://cdn.example.com/parti/live.m3u8"))
            return FetchResult{kM3u8Master, url};
        // WWE
        if (starts_with(url, "https://www.wwe.com/videos/daniel-bryan"))
            return FetchResult{kWwePage, url};
        if (starts_with(url, "https://www.wwe.com/shows/raw/2018-11-12"))
            return FetchResult{kWwePlaylistPage, url};
        if (starts_with(url, "https://cdn.example.com/wwe/") &&
            url.size() >= 5 && url.compare(url.size() - 5, 5, ".m3u8") == 0)
            return FetchResult{kM3u8Master, url};
        // Generic cdn fallbacks
        if (starts_with(url, "https://cdn.example.com/")) {
            if (url.size() >= 5 && url.compare(url.size() - 5, 5, ".m3u8") == 0)
                return FetchResult{kM3u8Master, url};
            if (url.size() >= 4 && url.compare(url.size() - 4, 4, ".mpd") == 0)
                return FetchResult{kMpd, url};
            return FetchResult{"", url};
        }
        if (url.size() >= 5 && url.compare(url.size() - 5, 5, ".m3u8") == 0)
            return FetchResult{kM3u8Master, url};
        if (url.size() >= 4 && url.compare(url.size() - 4, 4, ".mpd") == 0)
            return FetchResult{kMpd, url};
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
static int boolf(const Value& v, const char* key) {
    const Value* f = v.find(key);
    if (!f) return -1;
    if (f->is_bool()) return f->as_bool() ? 1 : 0;
    return -1;
}
static size_t arr_size(const Value& v, const char* key) {
    const Value* f = v.find(key);
    return (f && f->is_array()) ? f->as_array().size() : 0;
}
static std::string arr_str(const Value& v, const char* key, size_t i) {
    const Value* f = v.find(key);
    if (!f || !f->is_array() || i >= f->as_array().size()) return std::string("\x01");
    const Value& e = f->as_array()[i];
    return e.is_string() ? e.as_string() : std::string("\x01");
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
static double fmt_num(const Value& info, size_t i, const char* key) {
    const Value* f = getf(info, "formats");
    if (!f || !f->is_array() || i >= f->as_array().size()) return -1;
    return numf(f->as_array()[i], key);
}
static std::string fmt_hdr(const Value& info, size_t i, const char* key) {
    const Value* f = getf(info, "formats");
    if (!f || !f->is_array() || i >= f->as_array().size()) return std::string("\x01");
    const Value* h = f->as_array()[i].find("http_headers");
    if (!h || !h->is_object()) return std::string("\x01");
    return strf(*h, key);
}
static std::string entry_str(const Value& info, size_t i, const char* key) {
    const Value* e = getf(info, "entries");
    if (!e || !e->is_array() || i >= e->as_array().size()) return std::string("\x01");
    return strf(e->as_array()[i], key);
}
static double entry_num(const Value& info, size_t i, const char* key) {
    const Value* e = getf(info, "entries");
    if (!e || !e->is_array() || i >= e->as_array().size()) return -1;
    return numf(e->as_array()[i], key);
}
static std::string thumb_url(const Value& info, size_t i) {
    const Value* f = getf(info, "thumbnails");
    if (!f || !f->is_array() || i >= f->as_array().size()) return std::string("\x01");
    return strf(f->as_array()[i], "url");
}
static std::string subs_url(const Value& info, const char* lang, size_t i = 0) {
    const Value* f = getf(info, "subtitles");
    if (!f || !f->is_object()) return std::string("\x01");
    const Value* arr = f->find(lang);
    if (!arr || !arr->is_array() || i >= arr->as_array().size()) return std::string("\x01");
    return strf(arr->as_array()[i], "url");
}
static std::string subs_str(const Value& info, const char* lang, size_t i, const char* key) {
    const Value* f = getf(info, "subtitles");
    if (!f || !f->is_object()) return std::string("\x01");
    const Value* arr = f->find(lang);
    if (!arr || !arr->is_array() || i >= arr->as_array().size()) return std::string("\x01");
    return strf(arr->as_array()[i], key);
}
static bool subs_has(const Value& info, const char* key) {
    const Value* f = getf(info, "subtitles");
    return f && f->is_object() && f->find(key) != nullptr;
}


int main() {
    auto ctx = ctx_for();

    {
        auto info = extract_url("https://api.nexx.cloud/v3/748/videos/byid/1701834", ctx);
        CHECK_EQ(strf(info, "id"), "1701834");
        CHECK_EQ(strf(info, "title"), "Mein Leben mit 'nem TikTok E-Boy");
        CHECK_NEAR(numf(info, "duration"), 770, 0.001);
        CHECK_NEAR(numf(info, "timestamp"), 1595600027, 0.001);
        CHECK_EQ(strf(info, "creator"), "funk");
        CHECK_EQ(strf(info, "alt_title"), "Mein Leben mit 'nem TikTok E-Boy");
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/nexx/thumb.jpg");
        CHECK_EQ(numf(info, "episode_number"), -1);
        CHECK_EQ(numf(info, "season_number"), -1);
        CHECK_EQ(arr_size(info, "cast"), 2);
        CHECK_EQ(arr_str(info, "cast", 0), "Person One");
        CHECK_EQ(arr_str(info, "cast", 1), "Person Two");
        CHECK_EQ(arr_size(info, "formats"), 9);
        CHECK_EQ(fmt_id(info, 0), "azure-hls-800");
        CHECK_EQ(fmt_url(info, 0), "http://nx-p01.akamaized.net/loc123/1701834_src.ism/low.m3u8");
        CHECK_EQ(fmt_id(info, 1), "azure-hls-2500");
        CHECK_EQ(fmt_url(info, 1), "http://nx-p01.akamaized.net/loc123/1701834_src.ism/high.m3u8");
        CHECK_EQ(fmt_id(info, 2), "azure-dash-v720");
        CHECK_EQ(fmt_url(info, 2), "http://nx-p01.akamaized.net/loc123/1701834_src.ism/Manifest(format=mpd-time-csf)");
        CHECK_EQ(fmt_id(info, 3), "azure-dash-v360");
        CHECK_EQ(fmt_id(info, 4), "azure-mss-800");
        CHECK_EQ(fmt_id(info, 5), "azure-mss-2500");
        CHECK_EQ(fmt_id(info, 6), "azure-mss-128");
        CHECK_EQ(fmt_str(info, 6, "ext"), "isma");
        CHECK_EQ(fmt_id(info, 7), "azure-http-1000");
        CHECK_EQ(fmt_url(info, 7), "http://nx-d01.akamaized.net/loc123/1701834_src_640x360_1000.mp4");
        CHECK_EQ(fmt_id(info, 8), "azure-http-2000");
        CHECK_EQ(fmt_url(info, 8), "http://nx-d01.akamaized.net/loc123/1701834_src_1280x720_2000.mp4");
        CHECK(subs_has(info, "de"));
        CHECK_EQ(subs_str(info, "de", 0, "ext"), "srt");
        CHECK_EQ(subs_str(info, "de", 0, "name"), "Deutsch");
        CHECK_EQ(subs_str(info, "de", 0, "data"),
                 "1\n00:00:00,000 --> 00:00:02,000\nHello\n\n2\n00:00:02,000 --> 00:00:04,000\nWorld");
        CHECK_EQ(subs_url(info, "en"), "https://cdn.example.com/nexx/caps-en.vtt");
    }
    {
        auto info = extract_url("https://api.nexx.cloud/v3/748/videos/byid/1701835", ctx);
        CHECK_EQ(strf(info, "id"), "1701835");
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_id(info, 0), "free-hls-800");
        CHECK_EQ(fmt_url(info, 0), "http://hls.example.comcdn.example.com/53/81/1701835/abc123hash_,640x360,1280x720,.mp4.csmil/low.m3u8");
        CHECK_EQ(fmt_id(info, 1), "free-hls-2500");
        CHECK_EQ(fmt_url(info, 1), "http://hls.example.comcdn.example.com/53/81/1701835/abc123hash_,640x360,1280x720,.mp4.csmil/high.m3u8");
    }
    {
        auto info = extract_url("https://api.nexx.cloud/v3/748/videos/byid/1701836", ctx);
        CHECK_EQ(strf(info, "id"), "1701836");
        CHECK_EQ(arr_size(info, "formats"), 6);
        CHECK_EQ(fmt_id(info, 0), "3q-hls-800");
        CHECK_EQ(fmt_url(info, 0), "http://sdn-global-streaming-cache.3qsdn.com/s/protkey/qa1/files/qp/ql/qa1-qh1.ism/low.m3u8");
        CHECK_EQ(fmt_id(info, 1), "3q-hls-2500");
        CHECK_EQ(fmt_id(info, 2), "3q-dash-v720");
        CHECK_EQ(fmt_url(info, 2), "http://sdn-global-streaming-cache.3qsdn.com/s/protkey/qa1/files/qp/ql/qa1-qh1.ism/manifest.mpd");
        CHECK_EQ(fmt_id(info, 3), "3q-dash-v360");
        CHECK_EQ(fmt_id(info, 4), "3q-720p-2");
        CHECK_EQ(fmt_url(info, 4), "http://sdn-global-prog-cache.3qsdn.com/s/protkey/qa1/uploads/qa1-ref720.webm");
        CHECK_NEAR(fmt_num(info, 4, "tbr"), 2, 0.001);
        CHECK_EQ(fmt_id(info, 5), "3q-360p");
        CHECK_EQ(fmt_url(info, 5), "http://sdn-global-prog-cache.3qsdn.com/s/protkey/qa1/uploads/qa1-ref360.webm");
        CHECK_NEAR(fmt_num(info, 5, "tbr"), 0, 0.001);
    }
    {
        auto info = extract_url("nexx:741:1269984", ctx);
        CHECK_EQ(strf(info, "id"), "1269984");
        CHECK_EQ(arr_size(info, "formats"), 4);
        CHECK_EQ(fmt_id(info, 0), "free-http-1000");
        CHECK_EQ(fmt_url(info, 0), "http://http.example.comcdn.example.com/1269984/abc123hash_640x360_1000.mp4");
        CHECK_EQ(fmt_id(info, 1), "free-http-2000");
        CHECK_EQ(fmt_url(info, 1), "http://http.example.comcdn.example.com/1269984/abc123hash_1280x720_2000.mp4");
        CHECK_EQ(fmt_id(info, 2), "free-dash-v720");
        CHECK_EQ(fmt_url(info, 2), "http://dash.example.comcdn.example.com/1269984/asset.ism/manifest.mpd?dcp_ver=aos4&videostream=abc123hash_640x360_1000.mp4:1000000,abc123hash_1280x720_2000.mp4:2000000&audiostream=abc123hash_1280x720_2000.mp4");
        CHECK_EQ(fmt_id(info, 3), "free-dash-v360");
    }
    {
        auto info = extract_url("http://embed.nexx.cloud/748/KC1614647Z27Y7T?autoplay=1", ctx);
        CHECK_EQ(strf(info, "_type"), "url");
        CHECK_EQ(strf(info, "url"), "https://api.nexx.cloud/v3/741/videos/byid/1701834");
        CHECK_EQ(strf(info, "ie_key"), "Nexx");
    }
    {
        auto info = extract_url("https://cellebrite.com/en/how-to-lawfully-collect-the-maximum-amount-of-data-from-android-devices/", ctx);
        CHECK_EQ(strf(info, "id"), "QV1U8a2yzcxigw7VFnqKyg");
        CHECK_EQ(strf(info, "display_id"), "29018255");
        CHECK_NEAR(numf(info, "duration"), 134.315, 0.001);
        CHECK_EQ(strf(info, "title"), "How to Lawfully Collect the Maximum Amount of Data From Android Devices");
        CHECK_EQ(strf(info, "description"), "Vidyard desc");
        CHECK_EQ(arr_size(info, "tags"), 2);
        CHECK_EQ(arr_str(info, "tags", 0), "tag1");
        CHECK_EQ(arr_str(info, "tags", 1), "tag2");
        CHECK_EQ(arr_size(info, "thumbnails"), 3);
        CHECK_EQ(thumb_url(info, 0), "https://cdn.vidyard.com/thumbnails/29018255/small.jpg");
        CHECK_EQ(thumb_url(info, 1), "https://cdn.vidyard.com/thumbnails/29018255/normal.jpg");
        CHECK_EQ(thumb_url(info, 2), "https://cellebrite.com/wp-content/uploads/2022/07/thumb.png");
        CHECK_EQ(arr_size(info, "chapters"), 2);
        CHECK_EQ(arr_size(info, "_old_archive_ids"), 1);
        CHECK_EQ(arr_str(info, "_old_archive_ids", 0), "cellebrite 29018255");
        CHECK_EQ(arr_size(info, "formats"), 3);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/vd/low.m3u8");
        CHECK_EQ(fmt_id(info, 1), "hls-2500");
        CHECK_EQ(fmt_id(info, 2), "http-mp4-720p");
        CHECK_EQ(fmt_url(info, 2), "https://cdn.example.com/vd/720.mp4");
        CHECK_EQ(subs_url(info, "en"), "https://cdn.example.com/vd/caps-en.vtt");
        CHECK_EQ(subs_str(info, "en", 0, "name"), "English");
    }
    {
        auto info = extract_url("https://www.ridehome.info/show/techmeme-ride-home/thu-1228-will-2024-be-the-year-apple-gets-serious-about-gaming-on-macs/", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "thu-1228-will-2024-be-the-year-apple-gets-serious-about-gaming-on-macs");
        CHECK_EQ(arr_size(info, "entries"), 1);
        CHECK_EQ(entry_str(info, 0, "url"), "https://rss.art19.com/episodes/540e5493-9fe6-4c14-a488-dc508d8794b2.mp3");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "Art19");
    }
    {
        auto info = extract_url("https://www.1news.co.nz/2022/09/29/cows-painted-green-on-parliament-lawn-in-climate-protest/", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "cows-painted-green-on-parliament-lawn-in-climate-protest");
        CHECK_EQ(strf(info, "title"), "Cows painted green on Parliament lawn in climate protest");
        CHECK_EQ(arr_size(info, "entries"), 2);
        CHECK_EQ(entry_str(info, 0, "url"), "http://players.brightcove.net/963482464001/0xpHIR6IB_default/index.html?videoId=6312993358112");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "BrightcoveNew");
        CHECK_EQ(entry_str(info, 1, "url"), "https://www.youtube.com/watch?v=s4wEB9neTfU");
        CHECK_EQ(entry_str(info, 1, "ie_key"), "Youtube");
    }
    {
        auto info = extract_url("https://samplefocus.com/samples/lil-peep-sad-emo-guitar", ctx);
        CHECK_EQ(strf(info, "id"), "40316");
        CHECK_EQ(strf(info, "title"), "Lil Peep Sad Emo Guitar");
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/sf/wave.png");
        CHECK_EQ(strf(info, "uploader"), "CapsCtrl");
        CHECK_EQ(strf(info, "uploader_id"), "capsctrl");
        CHECK_NEAR(numf(info, "like_count"), 123, 0.001);
        CHECK_NEAR(numf(info, "comment_count"), 45, 0.001);
        CHECK_EQ(strf(info, "license"), "Standard License");
        CHECK_EQ(arr_size(info, "categories"), 3);
        CHECK_EQ(arr_str(info, "categories", 0), "Samples");
        CHECK_EQ(arr_str(info, "categories", 1), "Guitar");
        CHECK_EQ(arr_str(info, "categories", 2), "Electric guitar");
        CHECK_EQ(arr_size(info, "comments"), 2);
        CHECK_EQ(arr_size(info, "formats"), 1);
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/sf/song.mp3");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp3");
        CHECK_EQ(fmt_hdr(info, 0, "Referer"), "https://samplefocus.com/samples/lil-peep-sad-emo-guitar");
    }
    {
        auto info = extract_url("https://radiokapital.pl/shows/tutaj-sa-smoki/5-its-okay-to-be-immaterial", ctx);
        CHECK_EQ(strf(info, "_type"), "url_transparent");
        CHECK_EQ(strf(info, "url"), "https://www.mixcloud.com/radiokapital/ep5/");
        CHECK_EQ(strf(info, "ie_key"), "Mixcloud");
        CHECK_EQ(strf(info, "title"), "#5: It" "\xE2\x80\x99" "s okay to" "\xC2\xA0" "be" "\xC2\xA0" "immaterial");
        CHECK_EQ(strf(info, "release_date"), "202105.20.");
        CHECK_EQ(strf(info, "description"), "Episode desc");
        CHECK_EQ(arr_size(info, "tags"), 2);
        CHECK_EQ(strf(info, "series"), "Tutaj s\xC4\x85 smoki");
    }
    {
        auto info = extract_url("https://radiokapital.pl/shows/wesz", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "100");
        CHECK_EQ(strf(info, "title"), "W\xC4\x98SZ");
        CHECK_EQ(strf(info, "description"), "Show desc");
        CHECK_EQ(arr_size(info, "entries"), 3);
        CHECK_EQ(entry_str(info, 0, "url"), "https://www.mixcloud.com/radiokapital/ep5/");
        CHECK_EQ(entry_str(info, 1, "url"), "https://www.mixcloud.com/radiokapital/ep6/");
        CHECK_EQ(entry_str(info, 2, "url"), "https://www.mixcloud.com/radiokapital/ep7/");
        CHECK_EQ(entry_str(info, 2, "title"), "Episode three");
    }
    {
        auto info = extract_url("https://www.hse.de/dpl/c/tv-shows/505350", ctx);
        CHECK_EQ(strf(info, "id"), "505350");
        CHECK_EQ(strf(info, "title"), "Pfeffinger Mode & Accessoires");
        CHECK_NEAR(numf(info, "timestamp"), 1638784800, 0.001);
        CHECK_EQ(strf(info, "channel"), "HSE24");
        CHECK_EQ(strf(info, "uploader"), "Arina Pirayesh");
        CHECK_EQ(strf(info, "thumbnail"), "");
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_id(info, 0), "800");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/hse/low.m3u8");
        CHECK_EQ(fmt_id(info, 1), "2500");
        CHECK_EQ(fmt_url(info, 1), "https://cdn.example.com/hse/high.m3u8");
    }
    {
        auto info = extract_url("https://www.hse.de/dpl/p/product/408630", ctx);
        CHECK_EQ(strf(info, "id"), "408630");
        CHECK_EQ(strf(info, "title"), "Hose im Ponte-Mix");
        CHECK_EQ(strf(info, "uploader"), "Judith Williams");
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/hse/p-poster.jpg");
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_id(info, 0), "800");
        CHECK_EQ(fmt_id(info, 1), "2500");
    }
    {
        auto info = extract_url("https://www.iheart.com/podcast/105-behind-the-bastards-29236323/episode/part-one-alexander-lukashenko-the-dictator-70346499/?embed=true", ctx);
        CHECK_EQ(strf(info, "id"), "70346499");
        CHECK_EQ(strf(info, "title"), "Part One: Alexander Lukashenko: The Dictator of Belarus");
        CHECK_NEAR(numf(info, "duration"), 3600, 0.001);
        CHECK_NEAR(numf(info, "timestamp"), 1597741200, 0.001);
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/ih/thumb.jpg");
        CHECK_EQ(strf(info, "description"), "IHeart desc");
        CHECK_EQ(strf(info, "url"), "https://cdn.example.com/ih/ep.mp3?x=1");
    }
    {
        auto info = extract_url("https://www.iheart.com/podcast/1119-it-could-happen-here-30717896/", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "30717896");
        CHECK_EQ(strf(info, "title"), "It Could Happen Here");
        CHECK_EQ(strf(info, "description"), "Podcast desc");
        CHECK_EQ(arr_size(info, "entries"), 2);
        CHECK_EQ(entry_str(info, 0, "id"), "111");
        CHECK_EQ(entry_str(info, 0, "url"), "iheartradio:111");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "IHeartRadio");
        CHECK_EQ(entry_str(info, 0, "title"), "Ep one");
        CHECK_NEAR(entry_num(info, 0, "timestamp"), 1597741200, 0.001);
        CHECK_EQ(entry_str(info, 1, "id"), "222");
        CHECK_EQ(entry_str(info, 1, "url"), "iheartradio:222");
    }
    {
        auto info = extract_url("http://nokiatune.audiodraft.com/entry/5874", ctx);
        CHECK_EQ(strf(info, "id"), "9485");
        CHECK_EQ(strf(info, "title"), "Hula Hula Calls");
        CHECK_EQ(strf(info, "url"), "https://cdn.example.com/ad/song.mp3");
        CHECK_EQ(strf(info, "ext"), "mp3");
        CHECK_EQ(strf(info, "vcodec"), "none");
        CHECK_EQ(strf(info, "uploader"), "unclemaki");
        CHECK_EQ(strf(info, "uploader_id"), "13512");
        CHECK_EQ(strf(info, "webpage_url"), "http://nokiatune.audiodraft.com/entry/5874");
        CHECK_NEAR(numf(info, "like_count"), 42, 0.001);
        CHECK_NEAR(numf(info, "average_rating"), 5, 0.001);
    }
    {
        auto info = extract_url("https://www.audiodraft.com/contests/570-Score-A-Video-Surprise-Us#entries&eid=30138", ctx);
        CHECK_EQ(strf(info, "id"), "30138");
        CHECK_EQ(strf(info, "title"), "DROP in sound_V2");
        CHECK_EQ(strf(info, "url"), "https://cdn.example.com/ad/song2.mp3");
        CHECK_EQ(strf(info, "uploader"), "TiagoSilva");
        CHECK_EQ(strf(info, "uploader_id"), "19452");
        CHECK_NEAR(numf(info, "like_count"), 7, 0.001);
        CHECK_NEAR(numf(info, "average_rating"), 4, 0.001);
    }
    {
        auto info = extract_url("https://rinse.fm/episodes/club-glow-15-12-2023-2000/", ctx);
        CHECK_EQ(strf(info, "id"), "");
        CHECK_EQ(strf(info, "title"), "Club Glow - 15/12/2023 - 20:00");
        CHECK_EQ(strf(info, "url"), "https://cdn.example.com/rinse/ep.mp3");
        CHECK_NEAR(numf(info, "release_timestamp"), 1702670400, 0.001);
        CHECK_EQ(strf(info, "thumbnail"), "https://rinse.imgix.net/media/img.jpg");
        CHECK_EQ(strf(info, "webpage_url"), "https://rinse.fm/episodes/club-glow-15-12-2023-2000");
        CHECK_EQ(strf(info, "vcodec"), "none");
        CHECK_EQ(strf(info, "extractor"), "RinseFM");
        CHECK_EQ(strf(info, "extractor_key"), "RinseFM");
    }
    {
        auto info = extract_url("https://rinse.fm/shows/resources/", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "resources");
        CHECK_EQ(strf(info, "title"), "[re]sources");
        CHECK_EQ(strf(info, "description"), "Show desc");
        CHECK_EQ(arr_size(info, "entries"), 2);
        CHECK_EQ(entry_str(info, 0, "url"), "https://cdn.example.com/rinse/ep.mp3");
        CHECK_EQ(entry_str(info, 0, "title"), "Club Glow - 15/12/2023 - 20:00");
        CHECK_EQ(entry_str(info, 1, "url"), "https://cdn.example.com/rinse/ep2.mp3");
        CHECK_EQ(entry_str(info, 1, "title"), "Second ep");
    }
    {
        auto info = extract_url("https://gronkh.tv/streams/657", ctx);
        CHECK_EQ(strf(info, "id"), "657");
        CHECK_EQ(strf(info, "title"), "H.O.R.D.E. - DAS ZWEiTE ZEiTALTER Session 1");
        CHECK_NEAR(numf(info, "view_count"), 1234, 0.001);
        CHECK_EQ(strf(info, "upload_date"), "20221111");
        CHECK_NEAR(numf(info, "duration"), 31463, 0.001);
        CHECK_EQ(strf(info, "thumbnail"), "https://01.cdn.vod.farm/preview/9e2555d3a23bf4e5c5b7c6b3b70a9d84.jpg");
        CHECK_EQ(arr_size(info, "chapters"), 2);
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_id(info, 0), "800");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/gr/low.m3u8");
        CHECK_EQ(fmt_id(info, 1), "2500");
        CHECK_EQ(fmt_url(info, 1), "https://cdn.example.com/gr/high.m3u8");
        CHECK_EQ(subs_url(info, "en"), "https://cdn.example.com/gr/caps.vtt");
        CHECK_EQ(subs_str(info, "en", 0, "ext"), "vtt");
    }
    {
        auto info = extract_url("https://gronkh.tv/feed", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "feed");
        CHECK_EQ(arr_size(info, "entries"), 3);
        CHECK_EQ(entry_str(info, 0, "id"), "T1");
        CHECK_EQ(entry_str(info, 0, "url"), "https://gronkh.tv/watch/stream/657");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "Gronkh");
        CHECK_EQ(entry_str(info, 1, "id"), "T2");
        CHECK_EQ(entry_str(info, 1, "url"), "https://gronkh.tv/watch/stream/536");
        CHECK_EQ(entry_str(info, 2, "id"), "T3");
        CHECK_EQ(entry_str(info, 2, "url"), "https://gronkh.tv/watch/stream/546");
    }
    {
        auto info = extract_url("https://gronkh.tv/vods/streams", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "vods");
        CHECK_EQ(arr_size(info, "entries"), 2);
        CHECK_EQ(entry_str(info, 0, "id"), "657");
        CHECK_EQ(entry_str(info, 0, "url"), "https://gronkh.tv/watch/stream/657");
        CHECK_EQ(entry_str(info, 0, "title"), "V1");
        CHECK_EQ(entry_str(info, 1, "id"), "536");
        CHECK_EQ(entry_str(info, 1, "title"), "V2");
    }
    {
        auto info = extract_url("http://videoarchiv.markiza.sk/video/oteckovia/84723_oteckovia-109", ctx);
        CHECK_EQ(strf(info, "id"), "139078");
        CHECK_EQ(strf(info, "title"), "Oteckovia 109");
        CHECK_NEAR(numf(info, "duration"), 2760, 0.001);
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/mk/thumb.jpg");
        CHECK_EQ(strf(info, "description"), "Markiza desc");
        CHECK_EQ(arr_size(info, "formats"), 3);
        CHECK_EQ(fmt_id(info, 0), "720p");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/mk/720.mp4");
        CHECK_EQ(fmt_id(info, 1), "hls-800");
        CHECK_EQ(fmt_url(info, 1), "https://cdn.example.com/mk/low.m3u8");
        CHECK_EQ(fmt_id(info, 2), "hls-2500");
        CHECK_EQ(fmt_url(info, 2), "https://cdn.example.com/mk/high.m3u8");
        CHECK_EQ(subs_url(info, "Slovak"), "https://cdn.example.com/mk/caps.vtt");
        CHECK_EQ(numf(info, "age_limit"), -1);
        CHECK_EQ(numf(info, "timestamp"), -1);
    }
    {
        auto info = extract_url("http://www.markiza.sk/soubiz/zahranicny/1923705_oteckovia-maju-svoj-den-ti-slavni-nie-su-o-nic-menej-rozkosni", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "1923705");
        CHECK_EQ(arr_size(info, "entries"), 3);
        CHECK_EQ(entry_str(info, 0, "url"), "http://videoarchiv.markiza.sk/video/139355");
        CHECK_EQ(entry_str(info, 1, "url"), "http://videoarchiv.markiza.sk/video/139356");
        CHECK_EQ(entry_str(info, 2, "url"), "http://videoarchiv.markiza.sk/video/139357");
    }
    {
        auto info = extract_url("https://tv.nate.com/clip/1848976", ctx);
        CHECK_EQ(strf(info, "id"), "1848976");
        CHECK_EQ(strf(info, "title"), "LCK final opening");
        CHECK_NEAR(numf(info, "duration"), 73, 0.001);
        CHECK_EQ(strf(info, "upload_date"), "20180908");
        CHECK_NEAR(numf(info, "age_limit"), 15, 0.001);
        CHECK_EQ(strf(info, "uploader"), "2018 LCK");
        CHECK_EQ(strf(info, "channel"), "2018 LCK");
        CHECK_EQ(strf(info, "uploader_id"), "3606");
        CHECK_EQ(strf(info, "channel_id"), "3606");
        CHECK_EQ(arr_size(info, "tags"), 3);
        CHECK_EQ(arr_str(info, "tags", 0), "a");
        CHECK_EQ(arr_str(info, "tags", 2), "c");
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/nate/thumb.jpg");
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_id(info, 0), "31");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/nate/v_31");
        CHECK_NEAR(fmt_num(info, 0, "height"), 270, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "quality"), 31, 0.001);
        CHECK_EQ(fmt_id(info, 1), "34");
        CHECK_EQ(fmt_url(info, 1), "https://cdn.example.com/nate/v_34");
        CHECK_NEAR(fmt_num(info, 1, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "quality"), 34, 0.001);
    }
    {
        auto info = extract_url("https://tv.nate.com/program/clips/27987", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "27987");
        CHECK_EQ(arr_size(info, "entries"), 3);
        CHECK_EQ(entry_str(info, 0, "url"), "https://tv.nate.com/clip/111");
        CHECK_EQ(entry_str(info, 0, "id"), "27987");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "Nate");
        CHECK_EQ(entry_str(info, 1, "url"), "https://tv.nate.com/clip/222");
        CHECK_EQ(entry_str(info, 2, "url"), "https://tv.nate.com/clip/333");
    }
    {
        auto info = extract_url("https://www.palcomp3.com/maiaraemaraisaoficial/nossas-composicoes-cuida-bem-dela/", ctx);
        CHECK_EQ(strf(info, "id"), "3162927");
        CHECK_EQ(strf(info, "title"), "Nossas Composicoes - CUIDA BEM DELA");
        CHECK_NEAR(numf(info, "duration"), 210, 0.001);
        CHECK_NEAR(numf(info, "view_count"), 123, 0.001);
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/palco/hls.m3u8");
        CHECK_EQ(fmt_str(info, 0, "protocol"), "m3u8_native");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp4");
        CHECK_EQ(fmt_url(info, 1), "https://cdn.example.com/palco/song.mp3");
    }
    {
        auto info = extract_url("https://www.palcomp3.com.br/condedoforro/", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "358396");
        CHECK_EQ(strf(info, "title"), "Conde do Forro");
        CHECK_EQ(arr_size(info, "entries"), 2);
        CHECK_EQ(entry_str(info, 0, "id"), "1");
        CHECK_EQ(entry_str(info, 0, "title"), "Song one");
        CHECK_NEAR(entry_num(info, 0, "duration"), 100, 0.001);
        CHECK_NEAR(entry_num(info, 0, "view_count"), 10, 0.001);
        CHECK_EQ(entry_str(info, 1, "id"), "2");
        CHECK_EQ(entry_str(info, 1, "title"), "Song two");
    }
    {
        auto info = extract_url("https://www.palcomp3.com/maiaraemaraisaoficial/maiara-e-maraisa-voce-faz-falta-aqui-ao-vivo-em-vicosa-mg/#clipe", ctx);
        CHECK_EQ(strf(info, "_type"), "url");
        CHECK_EQ(strf(info, "url"), "_pD1nR2qqPg");
        CHECK_EQ(strf(info, "ie_key"), "Youtube");
        CHECK_EQ(strf(info, "id"), "_pD1nR2qqPg");
    }
    {
        auto info = extract_url("https://parti.com/video/66284", ctx);
        CHECK_EQ(strf(info, "id"), "66284");
        CHECK_EQ(strf(info, "title"), "NOW LIVE ");
        CHECK_NEAR(numf(info, "timestamp"), 1743044379, 0.001);
        CHECK_EQ(strf(info, "channel"), "ItZTMGG");
        CHECK_EQ(arr_size(info, "categories"), 1);
        CHECK_EQ(arr_str(info, "categories", 0), "Gaming");
        CHECK_EQ(strf(info, "thumbnail"), "https://media.parti.com/thumb.png");
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_id(info, 0), "800");
        CHECK_EQ(fmt_url(info, 0), "https://media.parti.com/rec/low.m3u8");
        CHECK_EQ(fmt_id(info, 1), "2500");
        CHECK_EQ(fmt_url(info, 1), "https://media.parti.com/rec/high.m3u8");
    }
    {
        auto info = extract_url("https://parti.com/247CryptoTracker", ctx);
        CHECK_EQ(strf(info, "id"), "247CryptoTracker");
        CHECK_EQ(strf(info, "title"), "Live event");
        CHECK_EQ(strf(info, "description"), "Live desc");
        CHECK_NEAR(numf(info, "timestamp"), 1743069600, 0.001);
        CHECK_NEAR(numf(info, "view_count"), 42, 0.001);
        CHECK_EQ(boolf(info, "is_live"), 1);
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/parti/preview.png");
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_id(info, 0), "");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/parti/low.m3u8");
        CHECK_EQ(fmt_id(info, 1), "");
        CHECK_EQ(fmt_url(info, 1), "https://cdn.example.com/parti/high.m3u8");
    }
    {
        auto info = extract_url("https://www.wwe.com/videos/daniel-bryan-vs-andrade-cien-almas-smackdown-live-sept-4-2018", ctx);
        CHECK_EQ(strf(info, "id"), "40048199");
        CHECK_EQ(strf(info, "display_id"), "daniel-bryan-vs-andrade-cien-almas-smackdown-live-sept-4-2018");
        CHECK_EQ(strf(info, "title"), "Daniel Bryan vs. Andrade");
        CHECK_EQ(strf(info, "description"), "WWE desc");
        CHECK_EQ(strf(info, "series"), "SmackDown");
        CHECK_EQ(strf(info, "episode"), "Ep1");
        CHECK_EQ(strf(info, "thumbnail"), "https://www.wwe.com/images/thumb.jpg");
        CHECK_EQ(arr_size(info, "formats"), 2);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/wwe/low.m3u8");
        CHECK_EQ(fmt_id(info, 1), "hls-2500");
        CHECK_EQ(fmt_url(info, 1), "https://cdn.example.com/wwe/high.m3u8");
        CHECK_EQ(subs_url(info, "en"), "https://cdn.example.com/wwe/caps.vtt");
        CHECK(!subs_has(info, "de"));
    }
    {
        auto info = extract_url("https://www.wwe.com/shows/raw/2018-11-12", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "2018-11-12");
        CHECK_EQ(arr_size(info, "entries"), 2);
        CHECK_EQ(entry_str(info, 0, "id"), "111");
        CHECK_EQ(entry_str(info, 0, "title"), "T1");
        CHECK_EQ(entry_str(info, 0, "extractor_key"), "WWE");
        CHECK_EQ(entry_str(info, 0, "thumbnail"), "https://www.wwe.com/i1.jpg");
        CHECK_EQ(entry_str(info, 0, "series"), "");
        CHECK_EQ(entry_str(info, 1, "id"), "222");
        CHECK_EQ(entry_str(info, 1, "title"), "T2");
        CHECK_EQ(entry_str(info, 1, "series"), "Raw");
        CHECK_EQ(entry_str(info, 1, "episode"), "Ep2");
        CHECK_EQ(entry_str(info, 1, "thumbnail"), "https://www.wwe.com/i2.jpg");
    }

    return test_finish("test_extractors_group25");
}
