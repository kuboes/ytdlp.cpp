// Tests for src/extractors_group23.cpp (site extractors, group 23).
// The fetcher serves canned pages, so no real site is contacted.
// Fixtures are the same canned pages/JSON as in
// cpp/scripts/oracle_group23.py; expected values are from
// cpp/scripts/oracle_group23.out (fresh run).
#include "extractor_base.hpp"
#include "extractors_group23.hpp"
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

static const char* kTele5CmsTrek = R"JSON({"blocks": [{"videoId": "4140114"}, {"videoId": "4140115"}]})JSON";
static const char* kTele5CmsFilm = R"JSON({"blocks": [{"videoId": "4102641"}]})JSON";
static const char* kTele5Token = R"JSON({"data": {"attributes": {"token": "disco-token-123"}}})JSON";
static const char* kTele5Streaming = R"JSON({"data": {"attributes": {"streaming": [{"type": "hls", "url": "https://cdn.example.com/tele5/index.m3u8"}, {"type": "mp4", "url": "https://cdn.example.com/tele5/video.mp4"}]}}})JSON";
static const char* kTele5Video4140114 = R"JSON({"data": {"id": "4140114", "attributes": {"name": "Vox Sola", "description": "Tele5 desc A", "videoDuration": 2542760, "publishStart": "2026-02-07T10:00:00Z", "seasonNumber": 1, "episodeNumber": 22}}, "included": [{"type": "channel", "attributes": {"name": "Tele5"}}, {"type": "image", "attributes": {"src": "https://eu1-prod-images.disco-api.com/tele5/thumb.jpg", "width": 1280, "height": 720}}, {"type": "show", "attributes": {"name": "Star Trek - Enterprise"}}]})JSON";
static const char* kTele5Video4140115 = R"JSON({"data": {"id": "4140115", "attributes": {"name": "Vox Sola 2", "description": "Tele5 desc B", "videoDuration": 2400000, "publishStart": "2026-02-07T11:00:00Z", "seasonNumber": 1, "episodeNumber": 23}}, "included": [{"type": "channel", "attributes": {"name": "Tele5"}}, {"type": "image", "attributes": {"src": "https://eu1-prod-images.disco-api.com/tele5/thumb.jpg", "width": 1280, "height": 720}}, {"type": "show", "attributes": {"name": "Star Trek - Enterprise"}}]})JSON";
static const char* kTele5Video4102641 = R"JSON({"data": {"id": "4102641", "attributes": {"name": "30 Miles from Nowhere - Im Wald hört dich niemand schreien", "description": "Tele5 desc C", "videoDuration": 4849960, "publishStart": "2026-02-06T10:00:00Z", "seasonNumber": null, "episodeNumber": null}}, "included": [{"type": "channel", "attributes": {"name": "Tele5"}}, {"type": "image", "attributes": {"src": "https://eu1-prod-images.disco-api.com/tele5/thumb.jpg", "width": 1280, "height": 720}}, {"type": "show", "attributes": {"name": "30 Miles from Nowhere - Im Wald hört dich niemand schreien"}}]})JSON";
static const char* kPhoenixArticle = R"JSON({"absaetze": [{"titel": "Spitzbergen", "typ": "video", "basename": "221215_phx_spitzbergen"}], "subtitel": "Phoenix subtitel"})JSON";
static const char* kPhoenixArticleYt = R"JSON({"absaetze": [{"titel": "YT title", "typ": "video-youtube", "id": "dQw4w9WgXcQ"}], "subtitel": "sub"})JSON";
static const char* kPhoenixDetails = R"JSON({"title": "Spitzbergen", "leadParagraph": "Film von Tilmann Bünz", "editorialDate": "2019-04-18T10:00:00Z", "contentType": "episode", "tvService": "Phoenix", "tracking": {"nielsen": {"content": {"assetid": "221215_phx_spitzbergen", "length": 728, "program": "Dokumentationen"}}}, "teaserImageRef": {"layouts": {"768x432": "https://www.phoenix.de/sixcms/media.php/21/Bergspitzen1.png", "original": "https://www.phoenix.de/sixcms/media.php/21/Bergspitzen1-orig.png"}}})JSON";
static const char* kPhoenixPtmd = R"JSON({"basename": "221215_phx_spitzbergen", "attributes": {"duration": {"value": 728000}}, "captions": [{"uri": "https://cdn.example.com/phx/subs.vtt", "language": "deu"}], "priorityList": [{"formitaeten": [{"type": "http", "qualities": [{"mimeCodec": "avc1.640028,mp4a.40.2", "highestVerticalResolution": 720, "audio": {"tracks": [{"uri": "https://cdn.example.com/phx/video720.mp4", "filesize": 123456, "language": "deu", "class": "main"}, {"uri": "https://cdn.example.com/phx/video360.mp4", "filesize": 65432, "language": "deu", "class": "main"}]}}]}]}]})JSON";
static const char* kTwcApi = R"JSON({"dal": {"getCMSAssetsUrlConfig": {"cfg1": {"data": [{"id": "81acef2d-ee8c-4545-ba83-bff3cc80db97", "title": "Invest 95L In Atlantic Has A Medium Chance Of Development", "description": "TWC desc", "duration": "34", "providername": "TWC - Digital", "providerid": "b5a999e0-9e04-11e1-9ee2-001d092f5a10", "publishdate": "2023-07-21T10:00:00Z", "cc_url": "https://cdn.example.com/twc/cc.vtt", "seometa": {"title": "SEO title", "description": "SEO desc"}, "variants": {"thumb": "https://cdn.example.com/twc/thumb.jpg", "tp": "https://link.theplatform.com/s/g1Tz3B/media/guid/123/81acef2d-ee8c-4545-ba83-bff3cc80db97", "hls": "https://cdn.example.com/twc/index.m3u8", "mp4": "https://cdn.example.com/twc/video.mp4"}}]}}}})JSON";
static const char* kTwcSmil = R"JSON(<smil xmlns="http://www.w3.org/2005/SMIL21/Language">
<head><meta name="title" content="TWC SMIL"/></head>
<body><switch>
<video src="https://cdn.example.com/twc/smil-index.m3u8" system-bitrate="800000" width="640" height="360"/>
<video src="https://cdn.example.com/twc/smil-video.mp4" system-bitrate="2500000" width="1280" height="720"/>
</switch></body></smil>)JSON";
static const char* kWebexStream = R"JSON({"recordUUID": "88e7a42f7b19f5b423c54754aecc2ce9", "recordName": "Webex recording title", "description": "Webex desc", "ownerDisplayName": "Owner Name", "ownerUserName": "owneruser", "createTime": "2023-01-15T10:00:00Z", "duration": 3600000, "fallbackPlaySrc": "https://cdn.example.com/webex/video.mp4", "preventDownload": false, "downloadRecordingInfo": {"downloadInfo": {"mp4URL": "https://cdn.example.com/webex/dl.mp4", "audioURL": "https://cdn.example.com/webex/audio.mp3"}}})JSON";
static const char* kWebexRcidPage = R"JSON(<html><body>
<a href="https://demosubdomain.webex.com/recordingservice/sites/demositeurl/recording/88e7a42f7b19f5b423c54754aecc2ce9/playback">rec</a>
</body></html>)JSON";
static const char* kRrPage = R"JSON(<html><head>
<meta property="og:title" content="RadioRadicale title">
<meta property="og:description" content="RadioRadicale desc">
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "LD title", "uploadDate": "2016-04-07T10:00:00Z", "thumbnailUrl": "https://www.radioradicale.it/photo400/0/0/9/0/1/00901768.jpg"}</script>
</head><body>
<script>jQuery.extend(Drupal.settings, {"RRscheda": {"luogo": "Napoli", "playlist": [{"title": "RR video", "sources": [{"src": "https://cdn.example.com/rr/index.m3u8"}], "subtitles": [{"srclang": "it", "src": "https://cdn.example.com/rr/subs.vtt", "label": "Italiano"}]}]}});</script>
</body></html>)JSON";
static const char* kRrPageMulti = R"JSON(<html><head>
<meta property="og:title" content="Parlamento riunito">
<meta property="og:description" content="RR multi desc">
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "LD title 2", "uploadDate": "2024-10-30T10:00:00Z"}</script>
</head><body>
<script>jQuery.extend(Drupal.settings, {"RRscheda": {"luogo": "CAMERA", "playlist": [{"title": "Part 1", "sources": [{"src": "https://cdn.example.com/rr/p1.m3u8"}]}, {"title": "Part 2", "sources": [{"src": "https://cdn.example.com/rr/p2.m3u8"}]}]}});</script>
</body></html>)JSON";
static const char* kFlickrBeacon = R"JSON({"site_key": "flickr-site-key-1"})JSON";
static const char* kFlickrInfo = R"JSON({"stat": "ok", "photo": {"id": "5645318632", "secret": "abc123secret", "media": "video", "title": {"_content": "Dark Hollow Waterfalls"}, "description": {"_content": "Waterfalls desc"}, "dateuploaded": "1303528740", "video": {"duration": "19"}, "owner": {"nsid": "10922353@N03", "realname": "Forest Wander", "path_alias": "forestwander-nature-pictures"}, "comments": {"_content": "12"}, "views": "12345", "tags": {"tag": [{"_content": "waterfall"}, {"_content": "virginia"}]}, "license": "5"}})JSON";
static const char* kFlickrStreams = R"JSON({"stat": "ok", "streams": {"stream": [{"type": "720p", "_content": "https://cdn.example.com/flickr/720.mp4"}, {"type": "360p", "_content": "https://cdn.example.com/flickr/360.mp4"}, {"type": "orig", "_content": "https://cdn.example.com/flickr/orig.mp4"}]}})JSON";
static const char* kNbcGraphql = R"JSON({"data": {"bonanzaPage": {"metadata": {"description": "NBC desc", "episodeNumber": 86, "keywords": "tonight,fallon", "locked": false, "mpxAccountId": "NnzsPC", "mpxGuid": "4185302", "rating": "TV-14", "resourceId": "nbcentertainment", "seasonNumber": 2, "secondaryTitle": "Jimmy Fallon Surprises Fans at Ben & Jerry's", "seriesShortTitle": "Tonight"}}}})JSON";
static const char* kNbcTpMeta = R"JSON({"title": "Jimmy Fallon Surprises Fans at Ben & Jerry's", "description": "TP desc", "defaultThumbnailUrl": "https://cdn.example.com/nbc/thumb.jpg", "duration": 236504, "pubDate": 1424246400000, "billingCode": "NBCU-COM", "author": "NBC Author", "categories": [{"label": "category", "name": "Series/The Tonight Show Starring Jimmy Fallon"}], "keywords": "tonight; fallon", "ratings": [{"rating": "TV-14"}], "$seasonNumber": 2, "$episodeNumber": 86, "$show": "Tonight", "captions": [{"src": "https://cdn.example.com/nbc/caps.vtt", "lang": "en", "type": "text/vtt"}]})JSON";
static const char* kNbcSmil = R"JSON(<smil xmlns="http://www.w3.org/2005/SMIL21/Language">
<head><meta name="title" content="NBC SMIL"/></head>
<body><switch>
<video src="https://cdn.example.com/nbc/master.m3u8" system-bitrate="2500000" width="1280" height="720"/>
</switch></body></smil>)JSON";
static const char* kHboPage = R"JSON(<html><head><title>HBO page</title></head><body>
<div data-state="{&quot;video&quot;: {&quot;locationUrl&quot;: &quot;/warrior/video/s1-ep-1-recap-20126903.xml&quot;}}"></div>
</body></html>)JSON";
static const char* kHboXml = R"JSON(<?xml version="1.0" encoding="UTF-8"?>
<video>
<id>20126903</id>
<title>S1 Ep 1: Recap</title>
<program>Warrior</program>
<duration><tv14>PT45M</tv14></duration>
<captionUrl>https://cdn.example.com/hbo/caps.ttml</captionUrl>
<titleCardSizes><size width="640"><path>https://cdn.example.com/hbo/thumb640.jpg</path></size></titleCardSizes>
<videos><sources>
<size width="pro7"><path>https://cdn.example.com/hbo/pro7.mp4</path></size>
<tarball>https://cdn.example.com/hbo/video.tar</tarball>
<hls>https://cdn.example.com/hbo/video.tar</hls>
<dash>https://cdn.example.com/hbo/video.tar</dash>
</sources></videos>
</video>)JSON";
static const char* kHboPageGot = R"JSON(<html><head><title>HBO page</title></head><body>
<div data-state="{&quot;video&quot;: {&quot;locationUrl&quot;: &quot;/video/got/trailer.xml&quot;}}"></div>
</body></html>)JSON";
static const char* kHboXmlGot = R"JSON(<?xml version="1.0" encoding="UTF-8"?>
<video>
<id>22113301</id>
<title>Trailer</title>
<program>Game of Thrones</program>
<duration><tv14>PT2M</tv14></duration>
<titleCardSizes><size width="640"><path>https://cdn.example.com/hbo/got640.jpg</path></size></titleCardSizes>
<videos><sources>
<size width="pro7"><path>https://cdn.example.com/hbo/got-pro7.mp4</path></size>
</sources></videos>
</video>)JSON";
static const char* kFpPost = R"JSON({"id": "2Yf3UedF7C", "title": "8K Yule Log Fireplace", "text": "FP desc", "likes": 100, "dislikes": 5, "comments": 42, "releaseDate": "2019-12-06T10:00:00Z", "thumbnail": {"path": "https://pbs.floatplane.com/thumb.jpg"}, "creator": {"title": "LinusTechTips", "id": "59f94c0bdd241b70349eb72b", "urlname": "linustechtips"}, "channel": {"title": "Linus Tech Tips", "id": "63fe42c309e691e4e36de93d", "urlname": "linustechtips"}, "metadata": {"hasVideo": true, "hasAudio": false}, "videoAttachments": [{"id": "yuleLogLTT", "type": "video"}], "audioAttachments": []})JSON";
static const char* kFpStream = R"JSON({"groups": [{"origins": [{"url": "https://cdn.example.com/fp/"}], "variants": [{"url": "chunk.m3u8", "name": "720p", "label": "720p", "meta": {"video": {"width": 1280, "height": 720, "codec": "avc1", "bitrate": {"average": 2500000}, "fps": 30}, "audio": {"codec": "mp4a", "bitrate": {"average": 128000}, "channelCount": 2}}}, {"url": "chunk-360.m3u8", "name": "360p", "label": "360p", "meta": {"video": {"width": 640, "height": 360, "codec": "avc1", "bitrate": {"average": 800000}, "fps": 30}, "audio": {"codec": "mp4a", "bitrate": {"average": 96000}, "channelCount": 2}}}]}]})JSON";
static const char* kFpMedia = R"JSON({"title": "8K Yule Log Fireplace with Crackling Fire Sounds - 10 Hours", "duration": 36035, "thumbnail": {"path": "https://pbs.floatplane.com/video_thumbnails/yuleLogLTT/thumb.jpg"}, "textTracks": [{"src": "https://cdn.example.com/fp/subs.vtt", "language": "en", "generated": false}]})JSON";
static const char* kFpCreator = R"JSON([{"id": "59f94c0bdd241b70349eb72b", "title": "LinusTechTips", "about": "LTT about", "channels": [{"id": "63fe42c309e691e4e36de93d", "urlname": "linustechtips", "title": "Linus Tech Tips", "about": "Channel about"}]}])JSON";
static const char* kFpCreatorPage = R"JSON([{"id": "2Yf3UedF7C", "title": "Post one", "releaseDate": "2019-12-06T10:00:00Z"}, {"id": "3tK2tInhoN", "title": "Post two", "releaseDate": "2019-12-07T10:00:00Z"}])JSON";
static const char* kSaucePost = R"JSON({"id": "YbBwIa2A5g", "title": "Scare the Coyote - Episode 3", "text": "", "likes": 100, "dislikes": 5, "comments": 42, "releaseDate": "2019-12-06T10:00:00Z", "thumbnail": {"path": "https://pbs.floatplane.com/thumb.jpg"}, "creator": {"title": "Scare The Coyote", "id": "683e0a3269688656a5a49a44", "urlname": "ScareTheCoyote"}, "channel": {"title": "Scare The Coyote", "id": "683e0a326968866ceba49a45", "urlname": "ScareTheCoyote"}, "metadata": {"hasVideo": true, "hasAudio": false}, "videoAttachments": [{"id": "eit4Ugu5TL", "type": "video"}], "audioAttachments": []})JSON";
static const char* kRentvPage = R"JSON(<html><body><script>config = {"title": "RENTV title", "description": "RENTV desc", "image": "https://cdn.example.com/rentv/thumb.jpg", "duration": 1200, "date": 1472230800, "src": [{"src": "https://cdn.example.com/rentv/index.m3u8"}, {"src": "https://cdn.example.com/rentv/video.mp4"}]};</script></body></html>)JSON";
static const char* kRentvArticlePage = R"JSON(<html><body>
<script>jQuery.extend(Drupal.settings, {"ren_jwplayer": {"p1": {"mediaid": 118577}, "p2": {"mediaid": "118578"}}});</script>
</body></html>)JSON";
static const char* kScreencastPage = R"JSON(<html><head>
<meta property="og:title" content="Color Measurement with Ocean Optics Spectrometers">
<meta property="og:description" content="Screencast desc">
<meta property="og:image" content="https://cdn.example.com/sc/thumb.jpg">
<meta property="og:video" content="https://cdn.example.com/sc/video.m4v">
</head><body>
<embed name="Video" src="https://cdn.example.com/sc/video.m4v">
</body></html>)JSON";
static const char* kHearthisJson = R"JSON({"id": 150939, "user": {"username": "Moofi"}, "title": "Dr. Kreep", "genre": "Experimental", "description": "HearThis desc", "artwork_url": "https://cdn.example.com/ht/thumb.jpg", "playback_count": "1234", "duration": "70", "release_timestamp": 1421564134, "stream_url": "https://cdn.example.com/ht/stream.mp3", "download_url": "https://cdn.example.com/ht/dl.wav", "download_filename": "dr-kreep.wav"})JSON";
static const char* kInfoqPage = R"JSON(<html><head><title>A Few of My Favorite [Python] Things</title>
<meta name="description" content="Mike Pirnat presents some tips.">
</head><body>
<script>var jsclassref = 'aHR0cDovL2V4YW1wbGUuY29tL3ZpZGVvLm1wNA==';</script>
<script>InfoQConstants.scp = 'policy-abc'; InfoQConstants.scs = 'sig-xyz'; InfoQConstants.sck = 'key-123';</script>
<script>P.s = 'https://cdn.example.com/infoq/video.mp4';</script>
<form id="mp3Form"><input type="hidden" name="filename" value="talk.mp3"></form>
</body></html>)JSON";
static const char* kNintendoGraphql = R"JSON({"data": {"direct": {"id": "direct-1", "name": "Nintendo Direct 9.4.2019", "startDate": "2019-09-04T15:00:00Z", "description": {"text": "Nintendo desc"}, "contentRating": {"order": 17}, "contentDescriptors": [{"label": "Mild Fantasy Violence"}, {"label": "In-Game Purchases"}], "thumbnail": "thumb/direct.jpg", "video": {"publicId": "2oPmiviVePUA1IqAZzjuVh"}, "liveStream": null}}})JSON";
static const char* kNintendoGraphqlYt = R"JSON({"data": {"direct": {"id": "direct-2", "name": "YT Direct", "startDate": "2023-08-31T10:00:00Z", "description": {"text": "YT desc"}, "contentRating": {"order": 6}, "contentDescriptors": [], "thumbnail": "thumb/yt.jpg", "video": null, "liveStream": "dQw4w9WgXcQ"}}})JSON";
static const char* kPodchaserPodcast = R"JSON({"id": 36924, "title": "The Adam Friedland Show Podcast", "slug": "the-adam-friedland-show-podcast", "description": "Podchaser desc", "summary": {"categories": [{"text": "Comedy"}, {"text": "News"}]}, "tags": [{"text": "comedy"}, {"text": "dark humor"}]})JSON";
static const char* kPodchaserEpisode = R"JSON({"id": 104365585, "title": "Ep. 285 – freeze me off", "slug": "ep-285-freeze-me-off", "description": "cam ahn", "audio_url": "https://cdn.example.com/pc/ep.mp3", "image_url": "https://cdn.example.com/pc/thumb.jpg", "length": 3708, "air_date": "2021-11-10T10:00:00Z", "rating": 4.0})JSON";
static const char* kPodchaserList = R"JSON({"entities": [{"id": 104365585, "title": "Ep. 285 – freeze me off", "slug": "ep-285-freeze-me-off", "description": "cam ahn", "audio_url": "https://cdn.example.com/pc/ep.mp3", "image_url": "https://cdn.example.com/pc/thumb.jpg", "length": 3708, "air_date": "2021-11-10T10:00:00Z", "rating": 4.0}, {"id": 104365586, "title": "Ep. 286", "slug": "ep-285-freeze-me-off", "description": "cam ahn", "audio_url": "https://cdn.example.com/pc/ep.mp3", "image_url": "https://cdn.example.com/pc/thumb.jpg", "length": 3708, "air_date": "2021-11-10T10:00:00Z", "rating": 4.0}]})JSON";
static const char* kNprJson = R"JSON({"list": {"story": [{"title": {"$text": "New Music From Beach House"}, "audio": [{"id": "446929930", "title": {"$text": "Your Mercy is Boundless (Bazum en Qo gtutyunqd)"}, "duration": {"$text": "402"}, "altImageUrl": {"$text": "https://cdn.example.com/npr/thumb.jpg"}, "format": {"mp3": {"$text": "https://cdn.example.com/npr/audio.mp3"}, "m3u8": {"$text": "https://cdn.example.com/npr/index.m3u8"}}}], "multimedia": []}]}})JSON";
static const char* kNprPage = R"JSON(<html><head>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "LD", "subjectOf": {"embedUrl": "https://cdn.example.com/npr/ld.m3u8"}}</script>
</head><body>npr</body></html>)JSON";
static const char* kSapoRss = R"JSON(<?xml version="1.0" encoding="UTF-8"?>
<rss xmlns:mrss="http://videos.sapo.pt/mrss/" xmlns:media="http://search.yahoo.com/mrss/" version="2.0">
<channel><item>
<title>Benfica - Marcas na Hitória</title>
<pubDate>Fri, 29 Feb 2008 10:00:00 GMT</pubDate>
<mrss:synopse>Sapo desc</mrss:synopse>
<media:content url="https://cdn.example.com/sapo/thumb.jpg"/>
<mrss:time>264</mrss:time>
<mrss:author>tiago_1988</mrss:author>
<mrss:views>1000</mrss:views>
<mrss:comment_count>5</mrss:comment_count>
<mrss:tags>benfica cabral desporto</mrss:tags>
<mrss:m18>false</mrss:m18>
<mrss:videoFile>https://cdn.example.com/sapo/video/mov/1</mrss:videoFile>
<mrss:videoSize>640x360</mrss:videoSize>
<mrss:HD>false</mrss:HD>
</item></channel></rss>)JSON";

static const std::map<std::string, std::string> kPages = {
    {"https://demosubdomain.webex.com/demositeurl/ldr.php?RCID=e58e803bc0f766bb5f6376d2e86adb5b",
     kWebexRcidPage},
    {"https://www.radioradicale.it/scheda/471591", kRrPage},
    {"https://www.radioradicale.it/scheda/742783/parlamento-riunito-in-seduta-comune-11a-della-xix-legislatura",
     kRrPageMulti},
    {"http://ren.tv/player/118577", kRentvPage},
    {"http://ren.tv/novosti/2016-10-26/video-mikroavtobus-popavshiy-v-dtp-s-gruzovikami-v-podmoskove-prevratilsya-v",
     kRentvArticlePage},
    {"http://www.screencast.com/t/3ZEjQXlT", kScreencastPage},
    {"https://demosubdomain.webex.com/recordingservice/sites/demositeurl/recording/88e7a42f7b19f5b423c54754aecc2ce9/playback",
     ""},
    {"https://demosubdomain.webex.com/recordingservice/sites/demositeurl/recording/88e7a42f7b19f5b423c54754aecc2ce9",
     ""},
    {"http://www.infoq.com/presentations/A-Few-of-My-Favorite-Python-Things", kInfoqPage},
    {"https://www.npr.org/sections/allsongs/2015/10/21/449974205/new-music-from-beach-house-chairlift-cmj-discoveries-and-more",
     kNprPage},
    {"https://www.hbo.com/video/game-of-thrones/seasons/season-8/videos/trailer", kHboPageGot},
};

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
        std::string body = req.data.value_or("");
        // Tele5 / disco
        if (starts_with(url, "https://public.aurora.enhanced.live/site/shows/star-trek-enterprise/"))
            return FetchResult{kTele5CmsTrek, url};
        if (starts_with(url, "https://public.aurora.enhanced.live/site/page/star-trek-enterprise/"))
            return FetchResult{kTele5CmsTrek, url};
        if (starts_with(url, "https://public.aurora.enhanced.live/site/page/30-miles-from-nowhere-im-wald-hoert-dich-niemand-schreien/"))
            return FetchResult{kTele5CmsFilm, url};
        if (starts_with(url, "https://eu1-prod.disco-api.com/token"))
            return FetchResult{kTele5Token, url};
        if (starts_with(url, "https://eu1-prod.disco-api.com/content/videos/")) {
            std::string vid = url.substr(std::string("https://eu1-prod.disco-api.com/content/videos/").size());
            vid = vid.substr(0, vid.find_first_of("?/"));
            if (vid == "4140114") return FetchResult{kTele5Video4140114, url};
            if (vid == "4140115") return FetchResult{kTele5Video4140115, url};
            if (vid == "4102641") return FetchResult{kTele5Video4102641, url};
            return std::nullopt;
        }
        if (starts_with(url, "https://eu1-prod.disco-api.com/playback/v3/videoPlaybackInfo"))
            return FetchResult{kTele5Streaming, url};
        // Phoenix
        if (starts_with(url, "https://www.phoenix.de/response/id/893349"))
            return FetchResult{kPhoenixArticle, url};
        if (starts_with(url, "https://www.phoenix.de/response/id/893350"))
            return FetchResult{kPhoenixArticleYt, url};
        if (starts_with(url, "https://www.phoenix.de/php/mediaplayer/data/beitrags_details.php"))
            return FetchResult{kPhoenixDetails, url};
        if (starts_with(url, "https://tmd.phoenix.de/tmd/2/android_native_6/vod/ptmd/phoenix/"))
            return FetchResult{kPhoenixPtmd, url};
        // TheWeatherChannel
        if (starts_with(url, "https://weather.com/api/v1/p/redux-dal"))
            return FetchResult{kTwcApi, url};
        if (starts_with(url, "https://link.theplatform.com/s/g1Tz3B/"))
            return FetchResult{kTwcSmil, url};
        // Cisco Webex
        if (contains(url, "/webappng/api/v1/recordings/") && contains(url, "/stream"))
            return FetchResult{kWebexStream, url};
        // Flickr
        if (starts_with(url, "https://www.flickr.com/hermes_error_beacon.gne"))
            return FetchResult{kFlickrBeacon, url};
        if (starts_with(url, "https://api.flickr.com/services/rest?")) {
            if (contains(url, "method=flickr.video.getStreamInfo"))
                return FetchResult{kFlickrStreams, url};
            return FetchResult{kFlickrInfo, url};
        }
        // NBC / USANetwork
        if (starts_with(url, "https://friendship.nbc.co/v2/graphql"))
            return FetchResult{kNbcGraphql, url};
        if (starts_with(url, "https://link.theplatform.com/s/NnzsPC/")) {
            if (contains(url, "format=SMIL")) return FetchResult{kNbcSmil, url};
            return FetchResult{kNbcTpMeta, url};
        }
        // HBO / Cinemax
        if (starts_with(url, "https://www.cinemax.com/warrior/video/s1-ep-1-recap-20126903.xml"))
            return FetchResult{kHboXml, url};
        if (starts_with(url, "https://www.hbo.com/video/got/trailer.xml"))
            return FetchResult{kHboXmlGot, url};
        // Floatplane / SaucePlus
        for (const auto& base : {"https://www.floatplane.com", "https://www.sauceplus.com"}) {
            bool is_fp = std::string(base) == "https://www.floatplane.com";
            if (starts_with(url, std::string(base) + "/api/v3/content/post"))
                return FetchResult{is_fp ? kFpPost : kSaucePost, url};
            if (starts_with(url, std::string(base) + "/api/v3/delivery/info"))
                return FetchResult{kFpStream, url};
            if (starts_with(url, std::string(base) + "/api/v3/content/video"))
                return FetchResult{kFpMedia, url};
            if (starts_with(url, std::string(base) + "/api/v3/creator/named"))
                return FetchResult{kFpCreator, url};
            if (starts_with(url, std::string(base) + "/api/v3/content/creator")) {
                if (contains(url, "fetchAfter=20")) return FetchResult{"[]", url};
                return FetchResult{kFpCreatorPage, url};
            }
        }
        // HearThisAt
        if (starts_with(url, "https://api-v2.hearthis.at/"))
            return FetchResult{kHearthisJson, url};
        // Nintendo
        if (starts_with(url, "https://graph.nintendo.com/")) {
            if (contains(url, "09-04-2019")) return FetchResult{kNintendoGraphql, url};
            return FetchResult{kNintendoGraphqlYt, url};
        }
        // Podchaser
        if (starts_with(url, "https://api.podchaser.com/podcasts/36924/episodes/104365585/player_ids"))
            return FetchResult{kPodchaserEpisode, url};
        if (starts_with(url, "https://api.podchaser.com/podcasts/")) {
            // The oracle rewrites the podcast id from the URL.
            std::string rest = url.substr(std::string("https://api.podchaser.com/podcasts/").size());
            std::string pid = rest.substr(0, rest.find_first_of("/?"));
            std::string json = kPodchaserPodcast;
            const std::string needle = "\"id\": 36924";
            if (auto p = json.find(needle); p != std::string::npos)
                json.replace(p, needle.size(), "\"id\": " + pid);
            return FetchResult{json, url};
        }
        if (starts_with(url, "https://api.podchaser.com/list/episode")) {
            if (contains(body, "\"start\": 100") || contains(body, "\"start\":100"))
                return FetchResult{"{\"entities\": []}", url};
            return FetchResult{kPodchaserList, url};
        }
        // NPR
        if (starts_with(url, "http://api.npr.org/query"))
            return FetchResult{kNprJson, url};
        // Sapo
        if (starts_with(url, "http://rd3.videos.sapo.pt/UBz95kOtiWYUMTA5Ghfi/rss2"))
            return FetchResult{kSapoRss, url};
        // InfoQ validity probe
        if (starts_with(url, "http://ress.infoq.com/downloads/mp3downloads/"))
            return FetchResult{"", url};
        if (starts_with(url, "https://cdn.example.com/")) {
            if (contains(url, ".m3u8")) return FetchResult{kM3u8Master, url};
            if (contains(url, ".mpd")) return FetchResult{kMpd, url};
            if (contains(url, ".mp4") || contains(url, ".mp3") || contains(url, ".wav"))
                return FetchResult{"", url};
        }
        for (const auto& [page_url, page_body] : kPages) {
            if (url == page_url) return FetchResult{page_body, url};
        }
        if (contains(url, ".m3u8")) return FetchResult{kM3u8Master, url};
        if (contains(url, ".mpd")) return FetchResult{kMpd, url};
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
static bool subs_has(const Value& info, const char* key) {
    const Value* f = getf(info, "subtitles");
    return f && f->is_object() && f->find(key) != nullptr;
}
static std::string subs_url(const Value& info, const char* lang, size_t i = 0) {
    const Value* f = getf(info, "subtitles");
    if (!f || !f->is_object()) return std::string("\x01");
    const Value* arr = f->find(lang);
    if (!arr || !arr->is_array() || i >= arr->as_array().size()) return std::string("\x01");
    return strf(arr->as_array()[i], "url");
}

int main() {
    auto ctx = ctx_for();

    {
        auto info = extract_url("https://tele5.de/mediathek/star-trek-enterprise/vox-sola", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "mediathek-star-trek-enterprise-vox-sola");
        CHECK_EQ(arr_size(info, "entries"), 2u);
        CHECK_EQ(entry_str(info, 0, "id"), "4140114");
        CHECK_EQ(entry_str(info, 0, "title"), "Vox Sola");
        CHECK_EQ(entry_str(info, 0, "creator"), "Tele5");
        CHECK_EQ(entry_str(info, 0, "description"), "Tele5 desc A");
        CHECK_NEAR(entry_num(info, 0, "duration"), 2542.76, 0.001);
        CHECK_EQ(entry_num(info, 0, "season_number"), 1);
        CHECK_EQ(entry_num(info, 0, "episode_number"), 22);
        CHECK_EQ(entry_str(info, 0, "series"), "Star Trek - Enterprise");
        CHECK_EQ(entry_num(info, 0, "timestamp"), 1770458400);
        CHECK_EQ(entry_str(info, 1, "id"), "4140115");
        CHECK_EQ(entry_str(info, 1, "title"), "Vox Sola 2");
        CHECK_NEAR(entry_num(info, 1, "duration"), 2400.0, 0.001);
        CHECK_EQ(entry_num(info, 1, "episode_number"), 23);
        CHECK_EQ(entry_num(info, 1, "timestamp"), 1770462000);
        const Value* e0 = getf(info, "entries");
        const Value& f0 = e0->as_array()[0];
        CHECK_EQ(arr_size(f0, "formats"), 3u);
        CHECK_EQ(fmt_id(f0, 0), "hls-800");
        CHECK_EQ(fmt_url(f0, 0), "https://cdn.example.com/tele5/low.m3u8");
        CHECK_EQ(fmt_id(f0, 1), "hls-2500");
        CHECK_EQ(fmt_url(f0, 2), "https://cdn.example.com/tele5/video.mp4");
        CHECK_EQ(thumb_url(f0, 0), "https://eu1-prod-images.disco-api.com/tele5/thumb.jpg");
    }
    {
        auto info = extract_url("https://tele5.de/mediathek/30-miles-from-nowhere-im-wald-hoert-dich-niemand-schreien", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "mediathek-30-miles-from-nowhere-im-wald-hoert-dich-niemand-schreien");
        CHECK_EQ(arr_size(info, "entries"), 1u);
        CHECK_EQ(entry_str(info, 0, "id"), "4102641");
        CHECK_EQ(entry_str(info, 0, "title"), "30 Miles from Nowhere - Im Wald hört dich niemand schreien");
        CHECK_NEAR(entry_num(info, 0, "duration"), 4849.96, 0.001);
        CHECK_EQ(entry_num(info, 0, "season_number"), -1);
        CHECK_EQ(entry_num(info, 0, "episode_number"), -1);
        CHECK_EQ(entry_num(info, 0, "timestamp"), 1770372000);
    }
    {
        auto info = extract_url("https://www.phoenix.de/sendungen/dokumentationen/spitzbergen-a-893349.html", ctx);
        CHECK_EQ(strf(info, "id"), "221215_phx_spitzbergen");
        CHECK_EQ(strf(info, "title"), "Spitzbergen");
        CHECK_EQ(strf(info, "description"), "Film von Tilmann Bünz");
        CHECK_NEAR(numf(info, "duration"), 728.0, 0.001);
        CHECK_EQ(strf(info, "episode"), "Spitzbergen");
        CHECK_EQ(strf(info, "series"), "Dokumentationen");
        CHECK_EQ(numf(info, "timestamp"), 1555581600);
        CHECK_EQ(strf(info, "uploader"), "Phoenix");
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "http-http");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/phx/video720.mp4");
        CHECK_EQ(fmt_url(info, 1), "https://cdn.example.com/phx/video360.mp4");
        CHECK_EQ(fmt_num(info, 0, "height"), 720);
        CHECK_EQ(fmt_num(info, 0, "width"), -1);
        CHECK_EQ(fmt_num(info, 0, "preference"), -1);
        CHECK_EQ(fmt_num(info, 0, "language_preference"), 10);
        CHECK_EQ(fmt_id(info, 0), "http-http");
        CHECK_EQ(subs_url(info, "deu"), "https://cdn.example.com/phx/subs.vtt");
        CHECK_EQ(arr_size(info, "thumbnails"), 2u);
        CHECK_EQ(thumb_url(info, 0), "https://www.phoenix.de/sixcms/media.php/21/Bergspitzen1.png");
        CHECK_EQ(thumb_url(info, 1), "https://www.phoenix.de/sixcms/media.php/21/Bergspitzen1-orig.png");
    }
    {
        auto info = extract_url("https://www.phoenix.de/sendungen/dokumentationen/yt-a-893350.html", ctx);
        CHECK_EQ(strf(info, "_type"), "url");
        CHECK_EQ(strf(info, "id"), "dQw4w9WgXcQ");
        CHECK_EQ(strf(info, "ie_key"), "Youtube");
        CHECK_EQ(strf(info, "title"), "YT title");
        CHECK_EQ(strf(info, "url"), "dQw4w9WgXcQ");
    }
    {
        auto info = extract_url("https://weather.com/storms/hurricane/video/invest-95l-in-atlantic-has-a-medium-chance-of-development", ctx);
        CHECK_EQ(strf(info, "id"), "81acef2d-ee8c-4545-ba83-bff3cc80db97");
        CHECK_EQ(strf(info, "display_id"), "invest-95l-in-atlantic-has-a-medium-chance-of-development");
        CHECK_EQ(strf(info, "title"), "Invest 95L In Atlantic Has A Medium Chance Of Development");
        CHECK_EQ(strf(info, "description"), "TWC desc");
        CHECK_EQ(numf(info, "duration"), 34);
        CHECK_EQ(numf(info, "timestamp"), 1689933600);
        CHECK_EQ(strf(info, "uploader"), "TWC - Digital");
        CHECK_EQ(strf(info, "uploader_id"), "b5a999e0-9e04-11e1-9ee2-001d092f5a10");
        CHECK_EQ(arr_size(info, "formats"), 6u);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/twc/low.m3u8");
        CHECK_EQ(fmt_id(info, 1), "hls-2500");
        CHECK_EQ(fmt_id(info, 2), "http-2500");
        CHECK_EQ(fmt_url(info, 2), "https://cdn.example.com/twc/smil-video.mp4");
        CHECK_EQ(fmt_id(info, 3), "hls-800");
        CHECK_EQ(fmt_id(info, 4), "hls-2500");
        CHECK_EQ(fmt_id(info, 5), "mp4");
        CHECK_EQ(fmt_url(info, 5), "https://cdn.example.com/twc/video.mp4");
        CHECK_EQ(arr_size(info, "thumbnails"), 1u);
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/twc/thumb.jpg");
        CHECK_EQ(subs_url(info, "en"), "https://cdn.example.com/twc/cc.vtt");
    }
    {
        auto info = extract_url("https://demosubdomain.webex.com/recordingservice/sites/demositeurl/recording/88e7a42f7b19f5b423c54754aecc2ce9/playback", ctx);
        CHECK_EQ(strf(info, "id"), "88e7a42f7b19f5b423c54754aecc2ce9");
        CHECK_EQ(strf(info, "title"), "Webex recording title");
        CHECK_EQ(strf(info, "description"), "Webex desc");
        CHECK_EQ(strf(info, "uploader"), "Owner Name");
        CHECK_EQ(strf(info, "uploader_id"), "owneruser");
        CHECK_EQ(numf(info, "timestamp"), 1673776800);
        CHECK_EQ(numf(info, "duration"), 3600);
        CHECK_EQ(strf(info, "webpage_url"), "https://demosubdomain.webex.com/recordingservice/sites/demositeurl/recording/playback/88e7a42f7b19f5b423c54754aecc2ce9");
        CHECK_EQ(arr_size(info, "formats"), 3u);
        CHECK_EQ(fmt_id(info, 0), "video");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/webex/video.mp4");
        CHECK_EQ(fmt_url(info, 1), "https://cdn.example.com/webex/dl.mp4");
        CHECK_EQ(fmt_id(info, 2), "audio");
        CHECK_EQ(fmt_url(info, 2), "https://cdn.example.com/webex/audio.mp3");
    }
    {
        auto info = extract_url("https://demosubdomain.webex.com/demositeurl/ldr.php?RCID=e58e803bc0f766bb5f6376d2e86adb5b", ctx);
        CHECK_EQ(strf(info, "id"), "88e7a42f7b19f5b423c54754aecc2ce9");
        CHECK_EQ(strf(info, "title"), "Webex recording title");
        CHECK_EQ(arr_size(info, "formats"), 3u);
        CHECK_EQ(fmt_url(info, 2), "https://cdn.example.com/webex/audio.mp3");
    }
    {
        auto info = extract_url("https://www.radioradicale.it/scheda/471591", ctx);
        CHECK_EQ(strf(info, "id"), "471591");
        CHECK_EQ(strf(info, "title"), "LD title");
        CHECK_EQ(strf(info, "description"), "RadioRadicale desc");
        CHECK_EQ(strf(info, "location"), "Napoli");
        CHECK_EQ(numf(info, "timestamp"), 1460023200);
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "800");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/rr/low.m3u8");
        CHECK_EQ(fmt_id(info, 1), "2500");
        CHECK_EQ(arr_size(info, "thumbnails"), 1u);
        CHECK_EQ(thumb_url(info, 0), "https://www.radioradicale.it/photo400/0/0/9/0/1/00901768.jpg");
        CHECK(!subs_has(info, "it"));
    }
    {
        auto info = extract_url("https://www.radioradicale.it/scheda/742783/parlamento-riunito-in-seduta-comune-11a-della-xix-legislatura", ctx);
        CHECK_EQ(strf(info, "_type"), "multi_video");
        CHECK_EQ(strf(info, "id"), "742783");
        CHECK_EQ(strf(info, "title"), "LD title 2");
        CHECK_EQ(strf(info, "description"), "RR multi desc");
        CHECK_EQ(strf(info, "location"), "CAMERA");
        CHECK_EQ(numf(info, "timestamp"), 1730282400);
        CHECK_EQ(arr_size(info, "entries"), 2u);
        CHECK_EQ(entry_str(info, 0, "id"), "742783-0");
        CHECK_EQ(entry_str(info, 0, "title"), "Part 1");
        CHECK_EQ(entry_str(info, 1, "id"), "742783-1");
        CHECK_EQ(entry_str(info, 1, "title"), "Part 2");
        CHECK_EQ(arr_size(info, "thumbnails"), 0u);
    }
    {
        auto info = extract_url("http://www.flickr.com/photos/forestwander-nature-pictures/5645318632/in/photostream/", ctx);
        CHECK_EQ(strf(info, "id"), "5645318632");
        CHECK_EQ(strf(info, "title"), "Dark Hollow Waterfalls");
        CHECK_EQ(strf(info, "description"), "Waterfalls desc");
        CHECK_EQ(numf(info, "duration"), 19);
        CHECK_EQ(numf(info, "timestamp"), 1303528740);
        CHECK_EQ(strf(info, "uploader"), "Forest Wander");
        CHECK_EQ(strf(info, "uploader_id"), "10922353@N03");
        CHECK_EQ(strf(info, "uploader_url"), "https://www.flickr.com/photos/forestwander-nature-pictures/");
        CHECK_EQ(numf(info, "comment_count"), 12);
        CHECK_EQ(numf(info, "view_count"), 12345);
        CHECK_EQ(strf(info, "license"), "Attribution-ShareAlike");
        CHECK_EQ(arr_size(info, "formats"), 3u);
        CHECK_EQ(fmt_id(info, 0), "720p");
        CHECK_EQ(fmt_num(info, 0, "quality"), 7);
        CHECK_EQ(fmt_id(info, 1), "360p");
        CHECK_EQ(fmt_num(info, 1, "quality"), 5);
        CHECK_EQ(fmt_id(info, 2), "orig");
        CHECK_EQ(fmt_num(info, 2, "quality"), 9);
        const Value* tags = getf(info, "tags");
        CHECK(tags && tags->is_array() && tags->as_array().size() == 2);
        if (tags && tags->is_array() && tags->as_array().size() == 2) {
            CHECK_EQ(tags->as_array()[0].as_string(), "waterfall");
            CHECK_EQ(tags->as_array()[1].as_string(), "virginia");
        }
    }
    {
        auto info = extract_url("http://www.nbc.com/the-tonight-show/video/jimmy-fallon-surprises-fans-at-ben-jerrys/2848237", ctx);
        CHECK_EQ(strf(info, "id"), "4185302");
        CHECK_EQ(strf(info, "title"), "Jimmy Fallon Surprises Fans at Ben & Jerry's");
        CHECK_EQ(strf(info, "description"), "TP desc");
        CHECK_EQ(strf(info, "episode"), "Jimmy Fallon Surprises Fans at Ben & Jerry's");
        CHECK_EQ(numf(info, "episode_number"), 86);
        CHECK_EQ(numf(info, "season_number"), 2);
        CHECK_EQ(strf(info, "series"), "Tonight");
        CHECK_NEAR(numf(info, "duration"), 236.504, 0.001);
        CHECK_EQ(numf(info, "timestamp"), 1424246400);
        CHECK_EQ(strf(info, "uploader"), "NBCU-COM");
        CHECK_EQ(numf(info, "age_limit"), 14);
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/nbc/thumb.jpg");
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/nbc/low.m3u8");
        CHECK_EQ(fmt_id(info, 1), "hls-2500");
        CHECK_EQ(subs_url(info, "en"), "https://cdn.example.com/nbc/caps.vtt");
        const Value* creators = getf(info, "creators");
        CHECK(creators && creators->is_array() && creators->as_array().size() == 1);
        if (creators && creators->is_array() && !creators->as_array().empty())
            CHECK_EQ(creators->as_array()[0].as_string(), "NBC Author");
        const Value* old = getf(info, "_old_archive_ids");
        CHECK(old && old->is_array() && old->as_array().size() == 1);
        if (old && old->is_array() && !old->as_array().empty())
            CHECK_EQ(old->as_array()[0].as_string(), "theplatform 4185302");
        const Value* tags = getf(info, "tags");
        CHECK(tags && tags->is_array() && tags->as_array().size() == 2);
        if (tags && tags->is_array() && tags->as_array().size() == 2) {
            CHECK_EQ(tags->as_array()[0].as_string(), "tonight");
            CHECK_EQ(tags->as_array()[1].as_string(), "fallon");
        }
    }
    {
        auto info = extract_url("https://www.usanetwork.com/peacock-trailers/video/intelligence-trailer/4185302", ctx);
        CHECK_EQ(strf(info, "id"), "4185302");
        CHECK_EQ(strf(info, "title"), "Jimmy Fallon Surprises Fans at Ben & Jerry's");
        CHECK_EQ(numf(info, "episode_number"), 86);
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(subs_url(info, "en"), "https://cdn.example.com/nbc/caps.vtt");
    }
    {
        auto info = extract_url("https://www.hbo.com/video/game-of-thrones/seasons/season-8/videos/trailer", ctx);
        CHECK_EQ(strf(info, "id"), "22113301");
        CHECK_EQ(strf(info, "title"), "Game of Thrones - Trailer");
        CHECK_EQ(strf(info, "series"), "Game of Thrones");
        CHECK_EQ(strf(info, "episode"), "Trailer");
        CHECK_EQ(numf(info, "duration"), 120);
        CHECK_EQ(arr_size(info, "formats"), 1u);
        CHECK_EQ(fmt_id(info, 0), "http-sources");
        CHECK_EQ(fmt_url(info, 0), "\n");
        CHECK_EQ(arr_size(info, "thumbnails"), 1u);
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/hbo/got640.jpg");
        const Value* subs = getf(info, "subtitles");
        CHECK(subs && subs->is_null());
    }
    {
        auto info = extract_url("https://www.cinemax.com/warrior/video/s1-ep-1-recap-20126903", ctx);
        CHECK_EQ(strf(info, "id"), "20126903");
        CHECK_EQ(strf(info, "title"), "Warrior - S1 Ep 1: Recap");
        CHECK_EQ(strf(info, "series"), "Warrior");
        CHECK_EQ(strf(info, "episode"), "S1 Ep 1: Recap");
        CHECK_EQ(numf(info, "duration"), 2700);
        CHECK_EQ(arr_size(info, "formats"), 1u);
        CHECK_EQ(fmt_id(info, 0), "http-sources");
        CHECK_EQ(fmt_url(info, 0), "\n");
        CHECK_EQ(arr_size(info, "thumbnails"), 1u);
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/hbo/thumb640.jpg");
        CHECK_EQ(subs_url(info, "en"), "https://cdn.example.com/hbo/caps.ttml");
    }
    {
        auto info = extract_url("https://www.floatplane.com/post/2Yf3UedF7C", ctx);
        CHECK_EQ(strf(info, "id"), "yuleLogLTT");
        CHECK_EQ(strf(info, "display_id"), "2Yf3UedF7C");
        CHECK_EQ(strf(info, "title"), "8K Yule Log Fireplace with Crackling Fire Sounds - 10 Hours");
        CHECK_EQ(strf(info, "description"), "FP desc");
        CHECK_EQ(numf(info, "duration"), 36035);
        CHECK_EQ(numf(info, "like_count"), 100);
        CHECK_EQ(numf(info, "dislike_count"), 5);
        CHECK_EQ(numf(info, "comment_count"), 42);
        CHECK_EQ(numf(info, "release_timestamp"), 1575626400);
        CHECK_EQ(strf(info, "uploader"), "LinusTechTips");
        CHECK_EQ(strf(info, "uploader_id"), "59f94c0bdd241b70349eb72b");
        CHECK_EQ(strf(info, "uploader_url"), "https://www.floatplane.com/channel/linustechtips/home");
        CHECK_EQ(strf(info, "channel"), "Linus Tech Tips");
        CHECK_EQ(strf(info, "channel_id"), "63fe42c309e691e4e36de93d");
        CHECK_EQ(strf(info, "channel_url"), "https://www.floatplane.com/channel/linustechtips/home/linustechtips");
        CHECK_EQ(strf(info, "availability"), "subscriber_only");
        CHECK_EQ(strf(info, "thumbnail"), "https://pbs.floatplane.com/video_thumbnails/yuleLogLTT/thumb.jpg");
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "720p");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/fp/chunk.m3u8");
        CHECK_EQ(fmt_num(info, 0, "vbr"), 2500);
        CHECK_EQ(fmt_num(info, 0, "abr"), 128);
        CHECK_EQ(fmt_num(info, 0, "width"), 1280);
        CHECK_EQ(fmt_num(info, 0, "height"), 720);
        CHECK_EQ(fmt_num(info, 0, "fps"), 30);
        CHECK_EQ(fmt_id(info, 1), "360p");
        CHECK_EQ(fmt_url(info, 1), "https://cdn.example.com/fp/chunk-360.m3u8");
        CHECK_EQ(fmt_num(info, 1, "vbr"), 800);
        CHECK_EQ(fmt_num(info, 1, "abr"), 96);
        CHECK_EQ(subs_url(info, "en"), "https://cdn.example.com/fp/subs.vtt");
        const Value* hdrs = getf(info, "http_headers");
        CHECK(hdrs && strf(*hdrs, "Origin") == "https://www.floatplane.com");
        CHECK(hdrs && strf(*hdrs, "Referer") == "https://www.floatplane.com/");
    }
    {
        auto info = extract_url("https://www.floatplane.com/channel/linustechtips/home/linustechtips", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "linustechtips/linustechtips");
        CHECK_EQ(strf(info, "title"), "Linus Tech Tips");
        CHECK_EQ(strf(info, "description"), "Channel about");
        CHECK_EQ(arr_size(info, "entries"), 2u);
        CHECK_EQ(entry_str(info, 0, "ie_key"), "Floatplane");
        CHECK_EQ(entry_str(info, 0, "id"), "2Yf3UedF7C");
        CHECK_EQ(entry_str(info, 0, "title"), "Post one");
        CHECK_EQ(entry_num(info, 0, "release_timestamp"), 1575626400);
        CHECK_EQ(entry_str(info, 0, "url"), "https://www.floatplane.com/post/2Yf3UedF7C");
        CHECK_EQ(entry_str(info, 1, "id"), "3tK2tInhoN");
        CHECK_EQ(entry_str(info, 1, "title"), "Post two");
        CHECK_EQ(entry_num(info, 1, "release_timestamp"), 1575712800);
    }
    {
        auto info = extract_url("https://www.sauceplus.com/post/YbBwIa2A5g", ctx);
        CHECK_EQ(strf(info, "id"), "eit4Ugu5TL");
        CHECK_EQ(strf(info, "display_id"), "YbBwIa2A5g");
        CHECK_EQ(strf(info, "title"), "8K Yule Log Fireplace with Crackling Fire Sounds - 10 Hours");
        CHECK_EQ(strf(info, "description"), "");
        CHECK_EQ(strf(info, "uploader"), "Scare The Coyote");
        CHECK_EQ(strf(info, "uploader_id"), "683e0a3269688656a5a49a44");
        CHECK_EQ(strf(info, "channel"), "Scare The Coyote");
        CHECK_EQ(strf(info, "channel_id"), "683e0a326968866ceba49a45");
        CHECK_EQ(strf(info, "channel_url"), "https://www.sauceplus.com/channel/ScareTheCoyote/home/ScareTheCoyote");
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "720p");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/fp/chunk.m3u8");
        const Value* fmts = getf(info, "formats");
        CHECK(fmts && fmts->is_array() && fmts->as_array().size() == 2);
        if (fmts && fmts->is_array() && fmts->as_array().size() == 2) {
            CHECK(strf(fmts->as_array()[0], "hls_media_playlist_data").rfind("#EXTM3U", 0) == 0);
            CHECK(strf(fmts->as_array()[1], "hls_media_playlist_data").rfind("#EXTM3U", 0) == 0);
        }
        CHECK_EQ(subs_url(info, "en"), "https://cdn.example.com/fp/subs.vtt");
    }
    {
        auto info = extract_url("https://www.sauceplus.com/channel/ScareTheCoyote/home", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "ScareTheCoyote");
        CHECK_EQ(strf(info, "title"), "LinusTechTips");
        CHECK_EQ(strf(info, "description"), "LTT about");
        CHECK_EQ(arr_size(info, "entries"), 2u);
        CHECK_EQ(entry_str(info, 0, "ie_key"), "SaucePlus");
        CHECK_EQ(entry_str(info, 0, "id"), "2Yf3UedF7C");
        CHECK_EQ(entry_str(info, 1, "id"), "3tK2tInhoN");
    }
    {
        auto info = extract_url("http://ren.tv/video/epizod/118577", ctx);
        CHECK_EQ(strf(info, "id"), "118577");
        CHECK_EQ(strf(info, "title"), "RENTV title");
        CHECK_EQ(strf(info, "description"), "RENTV desc");
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/rentv/thumb.jpg");
        CHECK_EQ(numf(info, "duration"), 1200);
        CHECK_EQ(numf(info, "timestamp"), 1472230800);
        CHECK_EQ(arr_size(info, "formats"), 3u);
        CHECK_EQ(fmt_id(info, 0), "hls-800");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/rentv/low.m3u8");
        CHECK_EQ(fmt_id(info, 1), "hls-2500");
        CHECK_EQ(fmt_id(info, 2), "");
        CHECK_EQ(fmt_url(info, 2), "https://cdn.example.com/rentv/video.mp4");
    }
    {
        auto info = extract_url("http://ren.tv/novosti/2016-10-26/video-mikroavtobus-popavshiy-v-dtp-s-gruzovikami-v-podmoskove-prevratilsya-v", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "video-mikroavtobus-popavshiy-v-dtp-s-gruzovikami-v-podmoskove-prevratilsya-v");
        CHECK_EQ(arr_size(info, "entries"), 2u);
        CHECK_EQ(entry_str(info, 0, "ie_key"), "RENTV");
        CHECK_EQ(entry_str(info, 0, "id"), "118577");
        CHECK_EQ(entry_str(info, 0, "url"), "rentv:118577");
        CHECK_EQ(entry_str(info, 1, "id"), "118578");
        CHECK_EQ(entry_str(info, 1, "url"), "rentv:118578");
    }
    {
        auto info = extract_url("http://www.screencast.com/t/3ZEjQXlT", ctx);
        CHECK_EQ(strf(info, "id"), "3ZEjQXlT");
        CHECK_EQ(strf(info, "title"), "Color Measurement with Ocean Optics Spectrometers");
        CHECK_EQ(strf(info, "description"), "Screencast desc");
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/sc/thumb.jpg");
        CHECK_EQ(strf(info, "url"), "https://cdn.example.com/sc/video.m4v");
    }
    {
        auto info = extract_url("https://hearthis.at/moofi/dr-kreep", ctx);
        CHECK_EQ(strf(info, "id"), "150939");
        CHECK_EQ(strf(info, "display_id"), "moofi - dr-kreep");
        CHECK_EQ(strf(info, "title"), "Moofi - Dr. Kreep");
        CHECK_EQ(strf(info, "description"), "HearThis desc");
        CHECK_EQ(numf(info, "duration"), 70);
        CHECK_EQ(numf(info, "timestamp"), 1421564134);
        CHECK_EQ(numf(info, "view_count"), 1234);
        CHECK_EQ(strf(info, "genre"), "Experimental");
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/ht/thumb.jpg");
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "mp3");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/ht/stream.mp3");
        CHECK_EQ(fmt_id(info, 1), "wav");
        CHECK_EQ(fmt_url(info, 1), "https://cdn.example.com/ht/dl.wav");
        CHECK_EQ(fmt_num(info, 1, "quality"), 2);
    }
    {
        auto info = extract_url("http://www.infoq.com/presentations/A-Few-of-My-Favorite-Python-Things", ctx);
        CHECK_EQ(strf(info, "id"), "A-Few-of-My-Favorite-Python-Things");
        CHECK_EQ(strf(info, "title"), "A Few of My Favorite [Python] Things");
        CHECK_EQ(strf(info, "description"), "Mike Pirnat presents some tips.");
        CHECK_EQ(arr_size(info, "formats"), 3u);
        CHECK_EQ(fmt_id(info, 0), "rtmp_video");
        CHECK_EQ(fmt_url(info, 0), "rtmpe://videof.infoq.com/cfx/st/");
        CHECK_EQ(strf(getf(info, "formats")->as_array()[0], "play_path"),
                 "mp4:http://example.com/video.mp4");
        CHECK_EQ(fmt_id(info, 1), "http_video");
        // C++ update_url_query sorts params alphabetically (Python keeps
        // Policy, Signature, Key-Pair-Id order); order is semantically
        // irrelevant for the signed URL.
        CHECK_EQ(fmt_url(info, 1), "https://cdn.example.com/infoq/video.mp4?Key-Pair-Id=key-123&Policy=policy-abc&Signature=sig-xyz");
        CHECK_EQ(fmt_id(info, 2), "http_audio");
        CHECK_EQ(fmt_url(info, 2), "http://ress.infoq.com/downloads/mp3downloads/talk.mp3?Key-Pair-Id=key-123&Policy=policy-abc&Signature=sig-xyz");
    }
    {
        auto info = extract_url("https://www.nintendo.com/nintendo-direct/09-04-2019/", ctx);
        CHECK_EQ(strf(info, "id"), "direct-1");
        CHECK_EQ(strf(info, "display_id"), "09-04-2019");
        CHECK_EQ(strf(info, "title"), "Nintendo Direct 9.4.2019");
        CHECK_EQ(strf(info, "description"), "Nintendo desc");
        CHECK_EQ(numf(info, "age_limit"), 17);
        CHECK_EQ(numf(info, "timestamp"), 1567609200);
        CHECK_EQ(strf(info, "thumbnail"), "https://assets.nintendo.com/thumb/direct.jpg");
        CHECK_EQ(arr_size(info, "formats"), 2u);
        CHECK_EQ(fmt_id(info, 0), "800");
        CHECK_EQ(fmt_url(info, 0), "https://assets.nintendo.com/video/upload/sp_full_hd/v1/low.m3u8");
        CHECK_EQ(fmt_id(info, 1), "2500");
        CHECK_EQ(fmt_url(info, 1), "https://assets.nintendo.com/video/upload/sp_full_hd/v1/high.m3u8");
        const Value* tags = getf(info, "tags");
        CHECK(tags && tags->is_array() && tags->as_array().size() == 2);
        if (tags && tags->is_array() && tags->as_array().size() == 2) {
            CHECK_EQ(tags->as_array()[0].as_string(), "Mild Fantasy Violence");
            CHECK_EQ(tags->as_array()[1].as_string(), "In-Game Purchases");
        }
    }
    {
        auto info = extract_url("https://www.nintendo.com/en-ca/nintendo-direct/08-31-2023/", ctx);
        CHECK_EQ(strf(info, "_type"), "url_transparent");
        CHECK_EQ(strf(info, "id"), "direct-2");
        CHECK_EQ(strf(info, "display_id"), "08-31-2023");
        CHECK_EQ(strf(info, "title"), "YT Direct");
        CHECK_EQ(numf(info, "age_limit"), 6);
        CHECK_EQ(numf(info, "timestamp"), 1693476000);
        CHECK_EQ(strf(info, "url"), "dQw4w9WgXcQ");
    }
    {
        auto info = extract_url("https://www.podchaser.com/podcasts/cum-town-36924/episodes/ep-285-freeze-me-off-104365585", ctx);
        CHECK_EQ(strf(info, "id"), "104365585");
        CHECK_EQ(strf(info, "title"), "Ep. 285 \u2013 freeze me off");
        CHECK_EQ(strf(info, "description"), "cam ahn");
        CHECK_EQ(numf(info, "duration"), 3708);
        CHECK_EQ(numf(info, "timestamp"), 1636538400);
        CHECK_NEAR(numf(info, "average_rating"), 4.0, 0.001);
        CHECK_EQ(strf(info, "series"), "The Adam Friedland Show Podcast");
        CHECK_EQ(strf(info, "series_id"), "36924");
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/pc/thumb.jpg");
        CHECK_EQ(strf(info, "url"), "https://cdn.example.com/pc/ep.mp3");
        CHECK_EQ(strf(info, "vcodec"), "none");
        CHECK_EQ(strf(info, "webpage_url"), "https://www.podchaser.com/podcasts/the-adam-friedland-show-podcas-36924/ep-285-freeze-me-off-104365585");
        const Value* cats = getf(info, "categories");
        CHECK(cats && cats->is_array() && cats->as_array().size() == 2);
        if (cats && cats->is_array() && cats->as_array().size() == 2) {
            CHECK_EQ(cats->as_array()[0].as_string(), "Comedy");
            CHECK_EQ(cats->as_array()[1].as_string(), "News");
        }
        const Value* tags = getf(info, "tags");
        CHECK(tags && tags->is_array() && tags->as_array().size() == 2);
        if (tags && tags->is_array() && tags->as_array().size() == 2) {
            CHECK_EQ(tags->as_array()[0].as_string(), "comedy");
            CHECK_EQ(tags->as_array()[1].as_string(), "dark humor");
        }
    }
    {
        auto info = extract_url("https://www.podchaser.com/podcasts/the-bone-zone-28853", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "28853");
        CHECK_EQ(strf(info, "title"), "The Adam Friedland Show Podcast");
        CHECK_EQ(strf(info, "description"), "Podchaser desc");
        CHECK_EQ(arr_size(info, "entries"), 2u);
        CHECK_EQ(entry_str(info, 0, "id"), "104365585");
        CHECK_EQ(entry_str(info, 0, "series_id"), "28853");
        CHECK_EQ(entry_str(info, 0, "webpage_url"), "https://www.podchaser.com/podcasts/the-adam-friedland-show-podcas-28853/ep-285-freeze-me-off-104365585");
        CHECK_EQ(entry_str(info, 1, "id"), "104365586");
        CHECK_EQ(entry_str(info, 1, "title"), "Ep. 286");
    }
    {
        auto info = extract_url("https://www.npr.org/sections/allsongs/2015/10/21/449974205/new-music-from-beach-house-chairlift-cmj-discoveries-and-more", ctx);
        CHECK_EQ(strf(info, "_type"), "playlist");
        CHECK_EQ(strf(info, "id"), "449974205");
        CHECK_EQ(strf(info, "title"), "New Music From Beach House");
        CHECK_EQ(arr_size(info, "entries"), 1u);
        CHECK_EQ(entry_str(info, 0, "id"), "446929930");
        CHECK_EQ(entry_str(info, 0, "title"), "Your Mercy is Boundless (Bazum en Qo gtutyunqd)");
        CHECK_EQ(entry_num(info, 0, "duration"), 402);
        CHECK_EQ(entry_str(info, 0, "thumbnail"), "https://cdn.example.com/npr/thumb.jpg");
        const Value* e0 = getf(info, "entries");
        const Value& ent0 = e0->as_array()[0];
        CHECK_EQ(arr_size(ent0, "formats"), 3u);
        CHECK_EQ(fmt_id(ent0, 0), "mp3");
        CHECK_EQ(fmt_num(ent0, 0, "quality"), 4);
        CHECK_EQ(fmt_url(ent0, 0), "https://cdn.example.com/npr/audio.mp3");
        CHECK_EQ(fmt_id(ent0, 1), "hls-800");
        CHECK_EQ(fmt_url(ent0, 1), "https://cdn.example.com/npr/low.m3u8");
        CHECK_EQ(fmt_id(ent0, 2), "hls-2500");
    }
    {
        auto info = extract_url("http://videos.sapo.pt/UBz95kOtiWYUMTA5Ghfi", ctx);
        CHECK_EQ(strf(info, "id"), "UBz95kOtiWYUMTA5Ghfi");
        CHECK_EQ(strf(info, "title"), "Benfica - Marcas na Hitória");
        CHECK_EQ(strf(info, "description"), "Sapo desc");
        CHECK_EQ(numf(info, "duration"), 264);
        CHECK_EQ(strf(info, "uploader"), "tiago_1988");
        CHECK_EQ(strf(info, "upload_date"), "20080229");
        CHECK_EQ(numf(info, "view_count"), 1000);
        CHECK_EQ(numf(info, "comment_count"), 5);
        CHECK_EQ(numf(info, "age_limit"), 0);
        CHECK_EQ(strf(info, "thumbnail"), "https://cdn.example.com/sapo/thumb.jpg");
        CHECK_EQ(arr_size(info, "formats"), 1u);
        CHECK_EQ(fmt_id(info, 0), "sd");
        CHECK_EQ(fmt_url(info, 0), "https://cdn.example.com/sapo/video/mov/1");
        CHECK_EQ(fmt_num(info, 0, "width"), 640);
        CHECK_EQ(fmt_num(info, 0, "height"), 360);
        const Value* cats = getf(info, "categories");
        CHECK(cats && cats->is_array() && cats->as_array().size() == 3);
        if (cats && cats->is_array() && cats->as_array().size() == 3) {
            CHECK_EQ(cats->as_array()[0].as_string(), "benfica");
            CHECK_EQ(cats->as_array()[1].as_string(), "cabral");
            CHECK_EQ(cats->as_array()[2].as_string(), "desporto");
        }
    }

    return test_finish("test_extractors_group23");
}
