// Tests for src/extractors_group18.cpp (site extractors, group 18).
// The fetcher serves canned pages, so no real site is contacted.
// Fixtures are minimal pages containing exactly what each Python
// _real_extract reads (see yt-dlp-src/yt_dlp/extractor/*.py); expected
// values are from cpp/scripts/oracle_group18.py (fresh run).
#include "extractor_base.hpp"
#include "extractors_group18.hpp"
#include "utils_url.hpp"

#include <functional>
#include <memory>
#include <set>
#include <string>

#include "test_common.hpp"

using namespace ytdlp;

static const char* kM3U8_MEDIA = R"PAGE(#EXTM3U
#EXT-X-VERSION:3
#EXT-X-TARGETDURATION:10
#EXT-X-MEDIA-SEQUENCE:0
#EXTINF:10.0,
seg1.ts
#EXTINF:10.0,
seg2.ts
)PAGE";

static const char* kM3U8_MASTER = R"PAGE(#EXTM3U
#EXT-X-VERSION:3
#EXT-X-STREAM-INF:BANDWIDTH=800000,RESOLUTION=640x360,CODECS="avc1.4d401e,mp4a.40.2"
low.m3u8
#EXT-X-STREAM-INF:BANDWIDTH=2500000,RESOLUTION=1280x720,CODECS="avc1.64001f,mp4a.40.2"
high.m3u8
)PAGE";

static const char* kMPD = R"PAGE(<?xml version="1.0" encoding="UTF-8"?>
<MPD xmlns="urn:mpeg:dash:schema:mpd:2011" mediaPresentationDuration="PT60S" type="static">
  <Period id="p0" duration="PT60S">
    <AdaptationSet mimeType="video/mp4" contentType="video">
      <SegmentTemplate timescale="1" duration="6" media="seg-$Number$.m4s" initialization="init-$Bandwidth$.m4s"/>
      <Representation id="v720" bandwidth="2500000" width="1280" height="720" codecs="avc1.64001f" frameRate="30"/>
      <Representation id="v360" bandwidth="800000" width="640" height="360" codecs="avc1.4d401e"/>
    </AdaptationSet>
  </Period>
</MPD>)PAGE";

static const char* kAllstarClip = R"JSON({"_id": "64482c2da9eec30008a67d1b", "clipImageSource": "/img/src.png", "clipImageThumb": "/img/thumb.jpg", "clipLink": "/clips/abc/file.mp4", "clipTitle": "4K on Inferno", "createdDate": 1682451501000, "shareId": "64482c2da9eec30008a67d1b", "user": {"_id": "62b8bdfc9021052f7905882d"}, "username": "chrk.", "views": 123, "clipLength": 20, "clipSizeBytes": 21199257})JSON";

static const char* kAllstarClip2 = R"JSON({"_id": "64a1ec6b887f4c0008dc50b8", "clipImageSource": "/img/src.png", "clipImageThumb": "/img/thumb.jpg", "clipLink": "/clips/abc/file.mp4", "clipTitle": "AK-47 3K on Mirage", "createdDate": 1688333419000, "shareId": "8LJLY4JKB", "user": {"_id": "62b8bdfc9021052f7905882d"}, "username": "chrk.", "views": 123, "clipLength": 16, "clipSizeBytes": 21199257})JSON";

static const char* kAllstarProfile = R"JSON({"data": {"_id": "62b8bdfc9021052f7905882d", "profile": {"username": "cherokee"}}})JSON";

static const char* kBrArticle = R"JSON({"article": {"title": "FSU Stat Projections", "author": {"name": "Team Stream Now "}, "authorId": 3992341, "createdAt": "2015-06-15T20:16:52Z", "primaryPhoto": {"url": "https://cdn.example.com/br-photo.jpg", "width": 640, "height": 360}, "commentsCount": 12, "hitCount": 3456, "video": {"type": "youtube.com", "id": "dQw4w9WgXcQ"}}})JSON";

static const char* kBrFeed = R"JSON({"channel": {"item": {"guid": "8fd44c2f-3dc5-4821-9118-2c825a98c0e1", "title": "CMS title", "description": "CMS desc", "pubDate": "Thu, 23 Jul 2015 00:00:00 GMT", "media-group": {"media-content": [{"@attributes": {"url": "https://cdn.example.com/br-720.mp4", "type": "video/mp4", "bitrate": "2500", "fileSize": "1234567", "duration": "44"}}], "media-thumbnail": [{"@attributes": {"url": "https://cdn.example.com/br-thumb.jpg", "width": "640", "height": "360"}}]}}}})JSON";

static const char* kAntWatchPage = R"JSON(<html><head>
<meta property="og:description" content="Antenna description here">
</head><body>watch page</body></html>)JSON";

static const char* kAntApi = R"JSON({"url": "https://cdn.example.com/ant/index.m3u8", "title": "Antenna title", "thumb": "https://ant1media.azureedge.net/imgHandler/640/abc.jpg"})JSON";

static const char* kAntApiMp4 = R"JSON({"url": "https://cdn.example.com/ant-720.mp4", "title": "Embed title", "thumb": "https://ant1media.azureedge.net/imgHandler/640/def.jpg"})JSON";

static const char* kAntArticlePage = R"JSON(<html><head>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "NewsArticle", "headline": "Article headline", "datePublished": "2022-10-19T10:00:00+02:00"}</script>
</head><body>
<iframe src="https://www.antenna.gr/templates/pages/player?cid=3f_li_c_az_jw_y_u=&amp;w=670"></iframe>
</body></html>)JSON";

static const char* kBfmtvPage = R"JSON(<html><body>
<div class="video-block" data-video-id="6196747868001" data-account-id="876450610001" playerid="default">video</div>
</body></html>)JSON";

static const char* kBfmtvArticlePage = R"JSON(<html><head>
<meta property="og:title" content="BFMTV article title">
<meta property="og:description" content="BFMTV article desc">
</head><body>
<div data-video-id="6318445464112" data-account-id="876630703001" playerid="default">one</div>
<div data-video-id="6196747868001" data-account-id="876450610001" playerid="default">two</div>
</body></html>)JSON";

static const char* kBlerpApi = R"JSON({"data": {"web": {"biteById": {"_id": "6320fe8745636cb4dd677a5a", "title": "Samsung Galaxy S8 Over the Horizon Ringtone 2016", "userKeywords": ["samsung", "galaxy", "s8"], "ownerObject": {"_id": "5fb81e51aa66ae000c395478", "username": "luminousaj"}, "audio": {"mp3": {"url": "https://cdn.example.com/blerp.mp3"}}}}}})JSON";

static const char* kBoxcastPage = R"JSON(<html><head><title>BoxCast</title></head><body>
<script>var BOXCAST_PRELOAD = {"broadcast": {"data": {"id": "da1eqqgkacngd5djlqld", "name": "BoxCast title", "description": "BoxCast desc", "preview": "https://cdn.example.com/bc.jpg", "streamed_at": "2022-12-10T12:00:00Z", "account_name": "Children's Health Defense", "account_id": "re8w0v8hohhvpqtbskpe"}}, "view": {"data": {"status": "recorded", "playlist": "https://cdn.example.com/bc/index.m3u8"}}};
</script></body></html>)JSON";

static const char* kBpbPage = R"JSON(<html><head>
<script type="application/ld+json">{"@type": "VideoObject", "keywords": "Atomenergie,Endlager,Deutschland"}</script>
<meta name="author" content="Axel Schroeder">
<meta name="publisher" content="Bundeszentrale fuer politische Bildung">
<meta name="date" content="2020-09-21">
</head><body>
<h1 class="opening-header__title">Folge 1: Eine Einfuehrung<br>Series Name Here</h1>
<div class="opening-intro"><p>Intro paragraph one.</p></div>
<bpb-accordion-item><div class="text-content"><p>Accordion text.</p></div></bpb-accordion-item>
<bpb-player poster="/poster.jpg" :sources='[{"src": "https://cdn.example.com/bpb-high.mp4", "type": "video/mp4", "label": "1280x720"}, {"src": "https://cdn.example.com/bpb-low.mp4", "type": "video/mp4", "label": "640x360"}]'></bpb-player>
</body></html>)JSON";

static const char* kAcastEpisode = R"JSON({"id": "2a92b283-1a75-4ad8-8396-499c641de0d9", "episodeUrl": "2.raggarmordet-rosterurdetforflutna", "url": "https://cdn.example.com/acast/ep.mp3", "title": "2. Raggarmordet - Roster ur det forflutna", "description": "<p>Episode description</p>", "image": "https://cdn.example.com/acast.jpg", "publishDate": "2016-10-24T10:00:00Z", "duration": 2766, "contentLength": 123456, "season": 4, "episode": 2, "show": {"author": "Third Ear Studio", "title": "Spar"}})JSON";

static const char* kAcastShow = R"JSON({"id": "4efc5294-5385-4847-98bd-519799ce5786", "title": "Today in Focus", "description": "Show description", "author": "Guardian", "episodes": [{"id": "2a92b283-1a75-4ad8-8396-499c641de0d9", "episodeUrl": "2.raggarmordet-rosterurdetforflutna", "url": "https://cdn.example.com/acast/ep.mp3", "title": "2. Raggarmordet - Roster ur det forflutna", "description": "<p>Episode description</p>", "image": "https://cdn.example.com/acast.jpg", "publishDate": "2016-10-24T10:00:00Z", "duration": 2766, "contentLength": 123456, "season": 4, "episode": 2}, {"id": "ep2", "episodeUrl": "2.raggarmordet-rosterurdetforflutna", "url": "https://cdn.example.com/acast/ep.mp3", "title": "Second episode", "description": "<p>Episode description</p>", "image": "https://cdn.example.com/acast.jpg", "publishDate": "2016-10-24T10:00:00Z", "duration": 2766, "contentLength": 123456, "season": 4, "episode": 2, "show": {"author": "Third Ear Studio", "title": "Spar"}}]})JSON";

static const char* kAcfunPage = R"JSON(<html><body><script>window.videoInfo = {"title": "1 8 Sui Xian Zhuang", "coverUrl": "https://cdn.example.com/acf.jpg", "description": "AcFun description", "viewCount": 1000, "likeCountShow": 50, "commentCountShow": 7, "user": {"name": "chui zi game", "href": "51246077"}, "tagList": [{"name": "tag1"}, {"name": "tag2"}], "videoList": [{"id": 111, "title": "Part 1"}, {"id": 222, "title": "Part 2"}], "currentVideoInfo": {"id": 222, "ksPlayJson": "{\"adaptationSet\": [{\"representation\": [{\"url\": \"https://cdn.example.com/acf/index.m3u8\", \"frameRate\": 30, \"width\": 1280, \"height\": 720, \"avgBitrate\": 2000000, \"codecs\": \"avc1.64001f,mp4a.40.2\"}, {\"url\": \"https://cdn.example.com/acf/index2.m3u8\", \"frameRate\": 25, \"width\": 640, \"height\": 360, \"avgBitrate\": 800000, \"codecs\": \"avc1.4d401e,mp4a.40.2\"}]}]}", "durationMillis": 174208, "uploadTime": 1656403967000}};</script></body></html>)JSON";

static const char* kAcfunBangumiPage = R"JSON(<html><body><script>window.bangumiData = {"hlVideoInfo": {"id": 333, "title": "HL title", "ksPlayJson": "{\"adaptationSet\": [{\"representation\": [{\"url\": \"https://cdn.example.com/acf/index.m3u8\", \"frameRate\": 30, \"width\": 1280, \"height\": 720, \"avgBitrate\": 2000000, \"codecs\": \"avc1.64001f,mp4a.40.2\"}, {\"url\": \"https://cdn.example.com/acf/index2.m3u8\", \"frameRate\": 25, \"width\": 640, \"height\": 360, \"avgBitrate\": 800000, \"codecs\": \"avc1.4d401e,mp4a.40.2\"}]}]}", "durationMillis": 92091, "uploadTime": 1600243813000}, "currentVideoInfo": {"id": 444, "ksPlayJson": "{\"adaptationSet\": [{\"representation\": [{\"url\": \"https://cdn.example.com/acf/index.m3u8\", \"frameRate\": 30, \"width\": 1280, \"height\": 720, \"avgBitrate\": 2000000, \"codecs\": \"avc1.64001f,mp4a.40.2\"}, {\"url\": \"https://cdn.example.com/acf/index2.m3u8\", \"frameRate\": 25, \"width\": 640, \"height\": 360, \"avgBitrate\": 800000, \"codecs\": \"avc1.4d401e,mp4a.40.2\"}]}]}", "durationMillis": 760000, "uploadTime": 1545552185000}, "bangumiId": 5023171, "bangumiTitle": "Season Title", "showTitle": "Show Title", "title": "Episode 5", "image": "https://cdn.example.com/acf-b.jpg", "commentCount": 9, "relatedBangumis": [{"id": 5023171}, {"id": 6065485}]};</script><script>window.bangumiList = {"items": [{"videoId": 111}, {"videoId": 444}, {"videoId": 555}]};</script></body></html>)JSON";

static const char* kWyborczaVideo = R"JSON({"redirector": "http://redir.example.com/", "basePath": "/base/", "files": {"standard": "std/p720.mp4", "high": "high/p1080.mp4", "dash": "manifest.mpd"}, "title": "Wyborcza title", "lead": "Wyborcza lead", "signature": "Dorota Roman", "imageUrl": "https://cdn.example.com/wyb.jpg", "duration": 2474})JSON";

static const char* kWyborczaPodcast = R"JSON({"url": "https://cdn.example.com/pod.mp3", "title": "Cyfrodziewczyny. Kim byly pionierki polskiej informatyki ", "description": "Podcast description", "imageUrl": "https://cdn.example.com/pod.jpg", "duration": "1:01:24", "author": "Michal Nogas ", "publishedDate": "17 stycznia 2021"})JSON";

static const char* kTokfmMeta = R"JSON([{"podcast_name": "TokFM title", "series_name": "Analizy"}])JSON";

static const char* kTokfmSong = R"JSON({"link_ssl": "https://cdn.example.com/tokfm.mp3"})JSON";

static const char* kTokfmSeries = R"JSON([{"series_name": "Analizy"}])JSON";

static const char* kTokfmPodcastsP1 = R"JSON([{"podcast_sharing_url": "https://audycje.tokfm.pl/podcast/91275,-one", "podcast_name": "Pod one", "podcast_description": "Desc one", "podcast_timestamp": 1600000000}, {"podcast_sharing_url": "https://audycje.tokfm.pl/podcast/91276,-two", "podcast_name": "Pod two", "podcast_description": "Desc two", "podcast_timestamp": 1600001000}])JSON";

static const char* kAsobiVodMeta = R"JSON({"id": "1ypp48qd32p", "title": "Asobi VOD title", "body": "<p>Asobi desc</p>", "contents": {"video_thumb": {"url": "https://cdn.example.com/asobi.jpg"}, "video_id": "c123", "video_type": ["VOD"]}, "channel": {"name": "Idolmaster", "id": "idolmaster"}, "publishedAt": "2023-10-12T10:00:00Z", "updatedAt": "2023-10-27T10:00:00Z"})JSON";

static const char* kAsobiLiveMeta = R"JSON({"id": "live123", "title": "Asobi live title", "body": "<p>Asobi desc</p>", "contents": {"video_thumb": {"url": "https://cdn.example.com/asobi-live.jpg"}, "video_id": "ev1", "video_type": ["LIVE"]}, "channel": {"name": "Idolmaster", "id": "idolmaster"}, "publishedAt": "2023-10-12T10:00:00Z", "updatedAt": "2023-10-27T10:00:00Z", "period": {"start": "2023-10-14T12:00:00Z"}})JSON";

static const char* kAsobiVod = R"JSON({"ex_content": {"streaming_url": "https://cdn.example.com/asobi/index.m3u8"}})JSON";

static const char* kAsobiEvent = R"JSON({"data": {"Player_type": "player", "Channel": {"Custom_live_url": "https://cdn.example.com/asobi-live/index.m3u8"}}})JSON";

static const char* kAsobiTagPage = R"JSON(<html><head>
<script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"data": {"name": "Tag playlist title"}}}}</script>
</head><body>tag page</body></html>)JSON";

static const char* kAsobiTagMedia = R"JSON({"contents": [{"id": "media1", "title": "Media one", "body": "<p>Asobi desc</p>", "contents": {"video_thumb": {"url": "https://cdn.example.com/asobi.jpg"}, "video_id": "c123", "video_type": ["VOD"]}, "channel": {"name": "Idolmaster", "id": "idolmaster"}, "publishedAt": "2023-10-12T10:00:00Z", "updatedAt": "2023-10-27T10:00:00Z"}, {"id": "media2", "title": "Media two", "body": "<p>Asobi desc</p>", "contents": {"video_thumb": {"url": "https://cdn.example.com/asobi.jpg"}, "video_id": "c123", "video_type": ["VOD"]}, "channel": {"name": "Idolmaster", "id": "idolmaster"}, "publishedAt": "2023-10-12T10:00:00Z", "updatedAt": "2023-10-27T10:00:00Z"}]})JSON";

static const char* kAudiusHosts = R"JSON({"data": ["https://discoveryprovider.audius.co"]})JSON";

static const char* kAudiusTrack = R"JSON({"id": "KKdy2", "title": "RADAR", "description": "Track desc", "duration": 318, "genre": "Trance", "artwork": {"150x150": "https://cdn.example.com/aud-150.jpg", "480x480": "https://cdn.example.com/aud-480.jpg", "1000x1000": "https://cdn.example.com/aud-1000.jpg"}, "user": {"name": "voltra"}, "play_count": 100, "favorite_count": 10, "repost_count": 5})JSON";

static const char* kAudiusPlaylist = R"JSON({"id": "DNvjN", "playlist_name": "test playlist", "description": "Test description"})JSON";

static const char* kAudiusPlaylistTracks = R"JSON([{"id": "t1"}, {"id": "t2"}])JSON";

static const char* kAudiusProfile = R"JSON([{"id": "ezRo7", "bio": "TAMALE"}])JSON";

static const char* kBanbyeVideo = R"JSON({"title": "BanBye title", "desc": "BanBye desc", "channel": {"name": "wRealu24"}, "channelId": "ch_wrealu24", "publishedAt": "2022-03-18T10:00:00Z", "duration": 1931, "tags": ["tag1", "tag2"], "likes": 10, "dislikes": 1, "views": 100, "commentCount": 3})JSON";

static const char* kBanbyeUrl = R"JSON({"src": {"hls": {"masterPlaylist": "https://cdn.example.com/bb/index.m3u8"}, "mp4": {"levels": {"720": "https://cdn.example.com/bb-720.mp4", "1080": "https://cdn.example.com/bb-1080.mp4"}}}})JSON";

static const char* kBanbyePlaylist = R"JSON({"videoIds": ["v_aaa", "v_bbb"], "name": "Krzysztof Karon"})JSON";

static const char* kBanbyeChannel = R"JSON({"videoCount": 2, "name": "wRealu24", "description": "Channel desc"})JSON";

static const char* kBanbyeChannelVideos = R"JSON({"items": [{"_id": "v_aaa"}, {"_id": "v_bbb"}]})JSON";

static const char* kBskyPost = R"JSON({"uri": "at://did:plc:z72i7hdynmk6r22z27h6tvur/app.bsky.feed.post/3l3vgf77uco2g", "author": {"did": "did:plc:z72i7hdynmk6r22z27h6tvur", "handle": "bsky.app", "displayName": "Bluesky"}, "record": {"text": "Bluesky now has video! Update your app to version 1.91 or refresh on the web to watch."}, "indexedAt": "2024-09-11T10:00:00Z", "likeCount": 11, "repostCount": 22, "replyCount": 33, "labels": [{"val": "sexual"}], "embed": {"$type": "app.bsky.embed.video#view", "playlist": "https://cdn.example.com/bsky/index.m3u8", "cid": "bafkreicid1", "thumbnail": "https://cdn.example.com/bsky-thumb.jpg", "alt": "Bluesky video feature announcement", "aspectRatio": {"width": 1280, "height": 720}}})JSON";

static const char* kBskyPostExternal = R"JSON({"uri": "at://did:plc:xxx/app.bsky.feed.post/3l7gqcfes742o", "author": {"did": "did:plc:yyy", "handle": "yunayuispink.bsky.social", "displayName": "yunayu"}, "record": {"text": "external post"}, "indexedAt": "2024-10-26T10:00:00Z", "likeCount": 1, "repostCount": 2, "replyCount": 3, "embed": {"external": {"uri": "https://www.youtube.com/watch?v=XxK3t_5V3ao"}}})JSON";

static const char* kBskyPostRecord = R"JSON({"uri": "at://did:plc:zzz/app.bsky.feed.post/3l7gv55dc2o2w", "author": {"did": "did:plc:zzz", "handle": "purpleicetea.bsky.social", "displayName": "Purple.Ice.Tea"}, "record": {"text": "top level text"}, "indexedAt": "2024-10-26T10:00:00Z", "likeCount": 1, "repostCount": 2, "replyCount": 3, "embed": {"record": {"record": {"value": {"text": "quoted video post"}, "author": {"did": "did:plc:qqq", "handle": "thafnine.net", "displayName": "T9"}, "embeds": [{"playlist": "https://cdn.example.com/bsky2/index.m3u8", "cid": "bafkreicid2", "thumbnail": "https://cdn.example.com/bsky2-thumb.jpg", "alt": "quoted alt"}]}}}})JSON";

static const char* kBskyDidDoc = R"JSON({"service": [{"type": "AtprotoPersonalDataServer", "serviceEndpoint": "https://pds.example.com"}]})JSON";

static const char* kBoostyPost = R"JSON({"title": "Ban? A! Ban! (Phasmophobia)", "hasAccess": true, "user": {"name": "Kuplinov", "id": 7958701}, "createdAt": 1655031975, "publishTime": 1655049000, "updatedAt": 1743328648, "tags": [{"title": "kuplinov"}, {"title": "phasmophobia"}], "count": {"likes": 42}, "data": [{"type": "ok_video", "id": "d7473824-352e-48e2-ae53-d4aa39459968", "title": "Ban? A! Ban! (Phasmophobia)", "duration": 105, "viewsCounter": 1000, "preview": "https://cdn.example.com/boosty-preview.jpg", "playerUrls": {"hls": {"url": "https://cdn.example.com/boosty/index.m3u8", "type": "hls"}, "dash": {"url": "https://cdn.example.com/boosty/manifest.mpd", "type": "dash"}, "high": {"url": "https://cdn.example.com/boosty-high.mp4", "type": "high"}}}]})JSON";

static const char* kBoostyPostVideo = R"JSON({"title": "Ban? A! Ban! (Phasmophobia)", "hasAccess": true, "user": {"name": "Kuplinov", "id": 7958701}, "createdAt": 1655031975, "publishTime": 1655049000, "updatedAt": 1743328648, "tags": [{"title": "kuplinov"}, {"title": "phasmophobia"}], "count": {"likes": 42}, "data": [{"type": "video", "url": "https://www.youtube.com/watch?v=-37FW_YQ3B4"}]})JSON";

static const char* kBoostyPostMulti = R"JSON({"title": "Ban? A! Ban! (Phasmophobia)", "hasAccess": true, "user": {"name": "Kuplinov", "id": 7958701}, "createdAt": 1655031975, "publishTime": 1655049000, "updatedAt": 1743328648, "tags": [{"title": "kuplinov"}, {"title": "phasmophobia"}], "count": {"likes": 42}, "data": [{"type": "ok_video", "id": "vid-one", "title": "Ban? A! Ban! (Phasmophobia)", "duration": 105, "viewsCounter": 1000, "preview": "https://cdn.example.com/boosty-preview.jpg", "playerUrls": {"hls": {"url": "https://cdn.example.com/boosty/index.m3u8", "type": "hls"}, "dash": {"url": "https://cdn.example.com/boosty/manifest.mpd", "type": "dash"}, "high": {"url": "https://cdn.example.com/boosty-high.mp4", "type": "high"}}}, {"type": "ok_video", "id": "vid-two", "title": "Ban? A! Ban! (Phasmophobia)", "duration": 105, "viewsCounter": 1000, "preview": "https://cdn.example.com/boosty-preview.jpg", "playerUrls": {"hls": {"url": "https://cdn.example.com/boosty/index.m3u8", "type": "hls"}, "dash": {"url": "https://cdn.example.com/boosty/manifest.mpd", "type": "dash"}, "high": {"url": "https://cdn.example.com/boosty-high.mp4", "type": "high"}}}]})JSON";


static std::string info_str(const Value& info, const char* key) {
    const Value* v = info.find(key);
    return v && v->is_string() ? v->as_string() : "";
}

static double info_num(const Value& info, const char* key) {
    const Value* v = info.find(key);
    return v && v->is_number() ? v->as_number() : -999999;
}

static bool info_has(const Value& info, const char* key) {
    return info.find(key) != nullptr;
}

static bool info_is_null(const Value& info, const char* key) {
    const Value* v = info.find(key);
    return v && v->is_null();
}

static size_t arr_count(const Value& info, const char* key) {
    const Value* v = info.find(key);
    return v && v->is_array() ? v->as_array().size() : 0;
}

static std::string arr_str(const Value& info, const char* key, size_t i) {
    const Value* v = info.find(key);
    if (!v || !v->is_array() || v->as_array().size() <= i) return "";
    const Value& e = v->as_array()[i];
    return e.is_string() ? e.as_string() : "";
}

static size_t fmt_count(const Value& info) {
    const Value* v = info.find("formats");
    return v && v->is_array() ? v->as_array().size() : 0;
}

static const Value& fmt(const Value& info, size_t i) {
    return info.find("formats")->as_array().at(i);
}

static std::string fmt_str(const Value& info, size_t i, const char* key) {
    const Value* v = fmt(info, i).find(key);
    return v && v->is_string() ? v->as_string() : "";
}

static double fmt_num(const Value& info, size_t i, const char* key) {
    const Value* v = fmt(info, i).find(key);
    return v && v->is_number() ? v->as_number() : -999999;
}

static bool fmt_is_null(const Value& info, size_t i, const char* key) {
    const Value* v = fmt(info, i).find(key);
    return v && v->is_null();
}

static size_t thumb_count(const Value& info) {
    const Value* v = info.find("thumbnails");
    return v && v->is_array() ? v->as_array().size() : 0;
}

static std::string thumb_url(const Value& info, size_t i) {
    const Value* v = info.find("thumbnails");
    if (!v || !v->is_array() || v->as_array().size() <= i) return "";
    const Value* u = v->as_array()[i].find("url");
    return u && u->is_string() ? u->as_string() : "";
}

static double thumb_num(const Value& info, size_t i, const char* key) {
    const Value* v = info.find("thumbnails");
    if (!v || !v->is_array() || v->as_array().size() <= i) return -999999;
    const Value* u = v->as_array()[i].find(key);
    return u && u->is_number() ? u->as_number() : -999999;
}

static size_t entry_count(const Value& info) {
    const Value* entries = info.find("entries");
    return entries && entries->is_array() ? entries->as_array().size() : 0;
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

static double entry_num(const Value& info, size_t i, const char* key) {
    const Value* v = entry(info, i).find(key);
    return v && v->is_number() ? v->as_number() : -999999;
}

static size_t entry_fmt_count(const Value& info, size_t i) {
    const Value* formats = entry(info, i).find("formats");
    return formats && formats->is_array() ? formats->as_array().size() : 0;
}

static std::string entry_fmt_str(const Value& info, size_t i, size_t j, const char* key) {
    const Value* formats = entry(info, i).find("formats");
    if (!formats || !formats->is_array() || formats->as_array().size() <= j) return "";
    const Value* v = formats->as_array()[j].find(key);
    return v && v->is_string() ? v->as_string() : "";
}

static double entry_fmt_num(const Value& info, size_t i, size_t j, const char* key) {
    const Value* formats = entry(info, i).find("formats");
    if (!formats || !formats->is_array() || formats->as_array().size() <= j) return -999999;
    const Value* v = formats->as_array()[j].find(key);
    return v && v->is_number() ? v->as_number() : -999999;
}

static const std::map<std::string, const char*> kPages = {
    {"https://www.antenna.gr/watch/1643812/oi-prodotes-epeisodio-01", kAntWatchPage},
    {"https://www.ant1news.gr/afieromata/article/549468/x", kAntArticlePage},
    {"https://www.bfmtv.com/politique/emmanuel-macron-x_VN-202010020146.html", kBfmtvPage},
    {"https://www.bfmtv.com/en-direct/", kBfmtvPage},
    {"https://www.bfmtv.com/sante/x_AV-202101060198.html", kBfmtvArticlePage},
    {"https://boxcast.tv/view-embed/ozmq5eclj50ujl4bmpwx", kBoxcastPage},
    {"http://www.bpb.de/mediathek/297/x", kBpbPage},
    {"https://www.acfun.cn/v/ac35457073", kAcfunPage},
    {"https://www.acfun.cn/bangumi/aa6002917_36188_1745457?ac=2", kAcfunBangumiPage},
    {"https://www.acfun.cn/bangumi/aa5023171_36188_1750645", kAcfunBangumiPage},
    {"https://asobichannel.asobistore.jp/tag/bjhh-nbcja", kAsobiTagPage},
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
        if (starts_with(url, "https://a1.allstar.gg/graphql")) {
            if (body.find("getMontage") != std::string::npos)
                return FetchResult{std::string("{\"data\": {\"video\": ") + kAllstarClip2 + "}}", url};
            if (body.find("\"page\": 2") != std::string::npos || body.find("\"page\":2") != std::string::npos)
                return FetchResult{"{\"data\": {\"videos\": {\"data\": []}}}", url};
            if (body.find("clips(") != std::string::npos || body.find("montages(") != std::string::npos)
                return FetchResult{std::string("{\"data\": {\"videos\": {\"data\": [") + kAllstarClip + "," + kAllstarClip2 + "]}}}", url};
            return FetchResult{std::string("{\"data\": {\"video\": ") + kAllstarClip + "}}", url};
        }
        if (starts_with(url, "https://api.allstar.gg/v1/users/profile/"))
            return FetchResult{kAllstarProfile, url};
        if (starts_with(url, "http://api.bleacherreport.com/api/v1/articles/"))
            return FetchResult{kBrArticle, url};
        if (starts_with(url, "http://vid.bleacherreport.com/videos/"))
            return FetchResult{kBrFeed, url};
        if (starts_with(url, "https://www.antenna.gr/templates/data/player"))
            return FetchResult{kAntApi, url};
        if (starts_with(url, "https://www.antenna.gr/templates/data/jsonPlayer"))
            return FetchResult{kAntApiMp4, url};
        if (starts_with(url, "https://www.antenna.gr/templates/pages/player"))
            return FetchResult{"", url};
        if (starts_with(url, "https://api.blerp.com/graphql"))
            return FetchResult{kBlerpApi, url};
        if (starts_with(url, "https://feeder.acast.com/api/v1/shows/sparpodcast/episodes/"))
            return FetchResult{kAcastEpisode, url};
        if (starts_with(url, "https://feeder.acast.com/api/v1/shows/todayinfocus"))
            return FetchResult{kAcastShow, url};
        if (starts_with(url, "https://wyborcza.pl/api-video/"))
            return FetchResult{kWyborczaVideo, url};
        if (starts_with(url, "https://wyborcza.pl/api/podcast"))
            return FetchResult{kWyborczaPodcast, url};
        if (starts_with(url, "https://audycje.tokfm.pl/getp/"))
            return FetchResult{kTokfmMeta, url};
        if (starts_with(url, "https://api.podcast.radioagora.pl/api4/getSongUrl"))
            return FetchResult{kTokfmSong, url};
        if (starts_with(url, "https://api.podcast.radioagora.pl/api4/getSeries"))
            return FetchResult{kTokfmSeries, url};
        if (starts_with(url, "https://api.podcast.radioagora.pl/api4/getPodcasts")) {
            if (url.find("offset=30") != std::string::npos) return FetchResult{"[]", url};
            return FetchResult{kTokfmPodcastsP1, url};
        }
        if (starts_with(url, "https://channel.microcms.io/api/v1/media/1ypp48qd32p"))
            return FetchResult{kAsobiVodMeta, url};
        if (starts_with(url, "https://channel.microcms.io/api/v1/media/live123"))
            return FetchResult{kAsobiLiveMeta, url};
        if (starts_with(url, "https://channel.microcms.io/api/v1/media?"))
            return FetchResult{kAsobiTagMedia, url};
        if (starts_with(url, "https://asobichannel-api.asobistore.jp/api/v1/vspf/token"))
            return FetchResult{"\"tok123\"", url};
        if (starts_with(url, "https://survapi.channel.or.jp/proxy/v1/contents/c123/get_by_cuid"))
            return FetchResult{kAsobiVod, url};
        if (starts_with(url, "https://survapi.channel.or.jp/ex/events/ev1"))
            return FetchResult{kAsobiEvent, url};
        if (starts_with(url, "https://api.audius.co/"))
            return FetchResult{kAudiusHosts, url};
        if (starts_with(url, "https://discoveryprovider.audius.co/v1/resolve")) {
            if (url.find("playlist") != std::string::npos)
                return FetchResult{std::string("{\"data\": [") + kAudiusPlaylist + "]}", url};
            return FetchResult{std::string("{\"data\": ") + kAudiusTrack + "}", url};
        }
        if (starts_with(url, "https://discoveryprovider.audius.co/v1/tracks/9RWlo"))
            return FetchResult{std::string("{\"data\": ") + kAudiusTrack + "}", url};
        if (starts_with(url, "https://discoveryprovider.audius.co/v1/playlists/DNvjN/tracks"))
            return FetchResult{std::string("{\"data\": ") + kAudiusPlaylistTracks + "}", url};
        if (starts_with(url, "https://discoveryprovider.audius.co/v1/full/users/handle/pzl/tracks"))
            return FetchResult{std::string("{\"data\": ") + kAudiusPlaylistTracks + "}", url};
        if (starts_with(url, "https://discoveryprovider.audius.co/v1/full/users/handle/pzl"))
            return FetchResult{std::string("{\"data\": ") + kAudiusProfile + "}", url};
        if (starts_with(url, "https://api.banbye.com/videos/v_ytfmvkVYLE8T/url"))
            return FetchResult{kBanbyeUrl, url};
        if (starts_with(url, "https://api.banbye.com/videos/v_ytfmvkVYLE8T"))
            return FetchResult{kBanbyeVideo, url};
        if (starts_with(url, "https://api.banbye.com/playlists/p_Ld82N6gBw_OJ"))
            return FetchResult{kBanbyePlaylist, url};
        if (starts_with(url, "https://api.banbye.com/channels/ch_wrealu24"))
            return FetchResult{kBanbyeChannel, url};
        if (starts_with(url, "https://api.banbye.com/videos")) {
            if (url.find("channelId=ch_wrealu24") != std::string::npos)
                return FetchResult{kBanbyeChannelVideos, url};
        }
        if (starts_with(url, "https://public.api.bsky.app/xrpc/app.bsky.feed.getPostThread")) {
            if (url.find("3l7gqcfes742o") != std::string::npos)
                return FetchResult{std::string("{\"thread\": {\"post\": ") + kBskyPostExternal + "}}", url};
            if (url.find("3l7gv55dc2o2w") != std::string::npos)
                return FetchResult{std::string("{\"thread\": {\"post\": ") + kBskyPostRecord + "}}", url};
            return FetchResult{std::string("{\"thread\": {\"post\": ") + kBskyPost + "}}", url};
        }
        if (starts_with(url, "https://plc.directory/did:plc:z72i7hdynmk6r22z27h6tvur"))
            return FetchResult{kBskyDidDoc, url};
        if (starts_with(url, "https://plc.directory/"))
            return FetchResult{"{}", url};
        if (starts_with(url, "https://api.boosty.to/v1/blog/kuplinov/post/e55d050c"))
            return FetchResult{kBoostyPost, url};
        if (starts_with(url, "https://api.boosty.to/v1/blog/futuremusicproduction/post/32a8cae2"))
            return FetchResult{kBoostyPostVideo, url};
        if (starts_with(url, "https://api.boosty.to/v1/blog/maddyson/post/0c652798"))
            return FetchResult{kBoostyPostMulti, url};
        if (url.size() >= 4 && url.substr(url.size() - 4) == ".mp4")
            return FetchResult{"", url};
        auto it = kPages.find(url);
        if (it != kPages.end()) return FetchResult{it->second, url};
        if (url.find(".m3u8") != std::string::npos) {
            if (url.find("index") != std::string::npos) return FetchResult{kM3U8_MASTER, url};
            return FetchResult{kM3U8_MEDIA, url};
        }
        if (url.find(".mpd") != std::string::npos) return FetchResult{kMPD, url};
        return std::nullopt;
    };
    return make_context(fetch);
}

int main() {
    auto ctx = ctx_for();

    {
        auto info = extract_url("https://allstar.gg/clip?clip=64482c2da9eec30008a67d1b", ctx);
        CHECK_EQ(info_str(info, "id"), "64482c2da9eec30008a67d1b");
        CHECK_EQ(info_str(info, "display_id"), "64482c2da9eec30008a67d1b");
        CHECK_EQ(info_str(info, "title"), "4K on Inferno");
        CHECK_EQ(info_str(info, "uploader"), "chrk.");
        CHECK_EQ(info_str(info, "uploader_id"), "62b8bdfc9021052f7905882d");
        CHECK_EQ(info_str(info, "uploader_url"), "https://allstar.gg/u/62b8bdfc9021052f7905882d");
        CHECK_EQ(info_str(info, "url"), "https://media.allstar.gg/clips/abc/file.mp4");
        CHECK_NEAR(info_num(info, "timestamp"), 1682451501, 0.001);
        CHECK_NEAR(info_num(info, "duration"), 20, 0.001);
        CHECK_NEAR(info_num(info, "filesize"), 21199257, 0.001);
        CHECK_NEAR(info_num(info, "view_count"), 123, 0.001);
        CHECK_EQ(thumb_count(info), 2u);
        CHECK_EQ(thumb_url(info, 0), "https://media.allstar.gg/img/thumb.jpg");
        CHECK_EQ(thumb_url(info, 1), "https://media.allstar.gg/img/src.png");
    }

    {
        auto info = extract_url("https://allstar.gg/profile?user=62b8bdfc9021052f7905882d", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "62b8bdfc9021052f7905882d-clips");
        CHECK_EQ(info_str(info, "title"), "cherokee - Clips");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "id"), "64482c2da9eec30008a67d1b");
        CHECK_EQ(entry_str(info, 0, "title"), "4K on Inferno");
        CHECK_EQ(entry_str(info, 1, "id"), "64a1ec6b887f4c0008dc50b8");
        CHECK_EQ(entry_str(info, 1, "display_id"), "8LJLY4JKB");
        CHECK_EQ(entry_str(info, 1, "title"), "AK-47 3K on Mirage");
        CHECK_NEAR(entry_num(info, 1, "duration"), 16, 0.001);
        CHECK_NEAR(entry_num(info, 1, "timestamp"), 1688333419, 0.001);
    }

    {
        auto info = extract_url("http://bleacherreport.com/articles/2496438-fsu-stat-projections", ctx);
        CHECK_EQ(info_str(info, "_type"), "url_transparent");
        CHECK_EQ(info_str(info, "id"), "2496438");
        CHECK_EQ(info_str(info, "title"), "FSU Stat Projections");
        CHECK_EQ(info_str(info, "uploader"), "Team Stream Now ");
        CHECK_EQ(info_str(info, "uploader_id"), "3992341");
        CHECK_EQ(info_str(info, "url"), "dQw4w9WgXcQ");
        CHECK_NEAR(info_num(info, "timestamp"), 1434399412, 0.001);
        CHECK_NEAR(info_num(info, "comment_count"), 12, 0.001);
        CHECK_NEAR(info_num(info, "view_count"), 3456, 0.001);
        CHECK_EQ(thumb_count(info), 1u);
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/br-photo.jpg");
        CHECK_NEAR(thumb_num(info, 0, "width"), 640, 0.001);
        CHECK_NEAR(thumb_num(info, 0, "height"), 360, 0.001);
    }

    {
        auto info = extract_url("http://bleacherreport.com/video_embed?id=8fd44c2f-3dc5-4821-9118-2c825a98c0e1", ctx);
        CHECK_EQ(info_str(info, "id"), "8fd44c2f-3dc5-4821-9118-2c825a98c0e1");
        CHECK_EQ(info_str(info, "title"), "CMS title");
        CHECK_EQ(info_str(info, "description"), "CMS desc");
        CHECK_NEAR(info_num(info, "duration"), 44, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1437609600, 0.001);
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/br-720.mp4");
        CHECK_EQ(fmt_str(info, 0, "ext"), "mp4");
        CHECK(fmt_is_null(info, 0, "format_id"));
        CHECK_NEAR(fmt_num(info, 0, "tbr"), 2500, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "filesize"), 1234567, 0.001);
        CHECK_EQ(thumb_count(info), 1u);
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/br-thumb.jpg");
    }

    {
        auto info = extract_url("https://www.antenna.gr/watch/1643812/oi-prodotes-epeisodio-01", ctx);
        CHECK_EQ(info_str(info, "id"), "1643812");
        CHECK_EQ(info_str(info, "title"), "Antenna title");
        CHECK_EQ(info_str(info, "description"), "Antenna description here");
        CHECK_EQ(arr_str(info, "_old_archive_ids", 0), "ant1newsgrwatch 1643812");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "800");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/ant/low.m3u8");
        CHECK_NEAR(fmt_num(info, 0, "width"), 640, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "height"), 360, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "tbr"), 800, 0.001);
        CHECK_EQ(fmt_str(info, 1, "format_id"), "2500");
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/ant/high.m3u8");
        CHECK_NEAR(fmt_num(info, 1, "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(info, 1, "height"), 720, 0.001);
        CHECK_EQ(thumb_count(info), 1u);
        CHECK_EQ(thumb_url(info, 0), "https://ant1media.azureedge.net/imgHandler/1280/abc.jpg");
        CHECK_NEAR(thumb_num(info, 0, "width"), 1280, 0.001);
        CHECK_NEAR(thumb_num(info, 0, "height"), 720, 0.001);
    }

    {
        auto info = extract_url("https://www.ant1news.gr/afieromata/article/549468/x", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "549468");
        CHECK_EQ(info_str(info, "title"), "Article headline");
        CHECK_EQ(entry_count(info), 1u);
        CHECK_EQ(entry_str(info, 0, "_type"), "url_transparent");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "Ant1NewsGrEmbed");
        CHECK_NEAR(entry_num(info, 0, "timestamp"), 1666166400, 0.001);
        CHECK_EQ(entry_str(info, 0, "url"), "https://www.antenna.gr/templates/pages/player?cid=3f_li_c_az_jw_y_u=&w=670");
    }

    {
        auto info = extract_url("https://www.antenna.gr/templates/pages/player?cid=3f_li_c_az_jw_y_u=&w=670&h=377", ctx);
        CHECK_EQ(info_str(info, "id"), "3f_li_c_az_jw_y_u=");
        CHECK_EQ(info_str(info, "title"), "Embed title");
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "mp4");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://cdn.example.com/ant-720.mp4");
        CHECK_EQ(thumb_count(info), 1u);
        CHECK_EQ(thumb_url(info, 0), "https://ant1media.azureedge.net/imgHandler/640/def.jpg");
        CHECK_NEAR(thumb_num(info, 0, "width"), -999999, 0.001);
    }

    {
        auto info = extract_url("https://www.bfmtv.com/politique/emmanuel-macron-x_VN-202010020146.html", ctx);
        CHECK_EQ(info_str(info, "_type"), "url");
        CHECK_EQ(info_str(info, "id"), "6196747868001");
        CHECK_EQ(info_str(info, "ie_key"), "BrightcoveNew");
        CHECK_EQ(info_str(info, "url"), "http://players.brightcove.net/876450610001/default_default/index.html?videoId=6196747868001");
    }

    {
        auto info = extract_url("https://www.bfmtv.com/en-direct/", ctx);
        CHECK_EQ(info_str(info, "_type"), "url");
        CHECK_EQ(info_str(info, "id"), "6196747868001");
        CHECK_EQ(info_str(info, "ie_key"), "BrightcoveNew");
    }

    {
        auto info = extract_url("https://www.bfmtv.com/sante/x_AV-202101060198.html", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "202101060198");
        CHECK_EQ(info_str(info, "title"), "BFMTV article title");
        CHECK_EQ(info_str(info, "description"), "BFMTV article desc");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "_type"), "url");
        CHECK_EQ(entry_str(info, 0, "id"), "6318445464112");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "BrightcoveNew");
        CHECK_EQ(entry_str(info, 1, "id"), "6196747868001");
    }

    {
        auto info = extract_url("https://blerp.com/soundbites/6320fe8745636cb4dd677a5a", ctx);
        CHECK_EQ(info_str(info, "id"), "6320fe8745636cb4dd677a5a");
        CHECK_EQ(info_str(info, "title"), "Samsung Galaxy S8 Over the Horizon Ringtone 2016");
        CHECK_EQ(info_str(info, "uploader"), "luminousaj");
        CHECK_EQ(info_str(info, "uploader_id"), "5fb81e51aa66ae000c395478");
        CHECK_EQ(info_str(info, "url"), "https://cdn.example.com/blerp.mp3");
        CHECK_EQ(info_str(info, "ext"), "mp3");
        CHECK_EQ(arr_count(info, "tags"), 3u);
        CHECK_EQ(arr_str(info, "tags", 0), "samsung");
        CHECK_EQ(arr_str(info, "tags", 2), "s8");
    }

    {
        auto info = extract_url("https://boxcast.tv/view-embed/ozmq5eclj50ujl4bmpwx", ctx);
        CHECK_EQ(info_str(info, "id"), "da1eqqgkacngd5djlqld");
        CHECK_EQ(info_str(info, "title"), "BoxCast title");
        CHECK_EQ(info_str(info, "description"), "BoxCast desc");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/bc.jpg");
        CHECK_EQ(info_str(info, "uploader"), "Children's Health Defense");
        CHECK_EQ(info_str(info, "uploader_id"), "re8w0v8hohhvpqtbskpe");
        CHECK_NEAR(info_num(info, "release_timestamp"), 1670673600, 0.001);
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "800");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "2500");
        CHECK_EQ(fmt_str(info, 1, "url"), "https://cdn.example.com/bc/high.m3u8");
    }

    {
        auto info = extract_url("http://www.bpb.de/mediathek/297/x", ctx);
        CHECK_EQ(info_str(info, "id"), "297");
        CHECK_EQ(info_str(info, "title"), "Folge 1: Eine Einfuehrung");
        CHECK_EQ(info_str(info, "series"), "Series Name Here");
        CHECK_EQ(info_str(info, "description"), "Intro paragraph one.\n\nAccordion text.");
        CHECK_EQ(arr_count(info, "creators"), 1u);
        CHECK_EQ(arr_str(info, "creators", 0), "Axel Schroeder");
        CHECK_EQ(info_str(info, "release_date"), "20200921");
        CHECK_EQ(info_str(info, "thumbnail"), "http://www.bpb.de/poster.jpg");
        CHECK_EQ(info_str(info, "uploader"), "Bundeszentrale fuer politische Bildung");
        CHECK_EQ(arr_count(info, "tags"), 3u);
        CHECK_EQ(arr_str(info, "tags", 0), "Atomenergie");
        CHECK_EQ(arr_str(info, "tags", 2), "Deutschland");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "mp4-high");
        CHECK_EQ(fmt_str(info, 0, "format_note"), "high");
        CHECK_NEAR(fmt_num(info, 0, "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "quality"), 10, 0.001);
        CHECK(fmt_is_null(info, 0, "vcodec"));
        CHECK_EQ(fmt_str(info, 1, "format_id"), "mp4-low");
        CHECK_NEAR(fmt_num(info, 1, "quality"), 0, 0.001);
    }

    {
        auto info = extract_url("https://shows.acast.com/sparpodcast/episodes/2.raggarmordet-rosterurdetforflutna", ctx);
        CHECK_EQ(info_str(info, "id"), "2a92b283-1a75-4ad8-8396-499c641de0d9");
        CHECK_EQ(info_str(info, "display_id"), "2.raggarmordet-rosterurdetforflutna");
        CHECK_EQ(info_str(info, "title"), "2. Raggarmordet - Roster ur det forflutna");
        CHECK_EQ(info_str(info, "episode"), "2. Raggarmordet - Roster ur det forflutna");
        CHECK_NEAR(info_num(info, "episode_number"), 2, 0.001);
        CHECK_NEAR(info_num(info, "season_number"), 4, 0.001);
        CHECK_EQ(info_str(info, "series"), "Spar");
        CHECK_EQ(info_str(info, "creator"), "Third Ear Studio");
        CHECK_EQ(info_str(info, "description"), "Episode description");
        CHECK_NEAR(info_num(info, "duration"), 2766, 0.001);
        CHECK_NEAR(info_num(info, "filesize"), 123456, 0.001);
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/acast.jpg");
        CHECK_NEAR(info_num(info, "timestamp"), 1477303200, 0.001);
        CHECK_EQ(info_str(info, "url"), "https://cdn.example.com/acast/ep.mp3");
    }

    {
        auto info = extract_url("https://www.acast.com/todayinfocus", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "4efc5294-5385-4847-98bd-519799ce5786");
        CHECK_EQ(info_str(info, "title"), "Today in Focus");
        CHECK_EQ(info_str(info, "description"), "Show description");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "creator"), "Guardian");
        CHECK_EQ(entry_str(info, 0, "series"), "Today in Focus");
        CHECK_EQ(entry_str(info, 0, "title"), "2. Raggarmordet - Roster ur det forflutna");
        CHECK_EQ(entry_str(info, 1, "id"), "ep2");
        CHECK_EQ(entry_str(info, 1, "title"), "Second episode");
    }

    {
        auto info = extract_url("https://www.acfun.cn/v/ac35457073", ctx);
        CHECK_EQ(info_str(info, "id"), "35457073");
        CHECK_EQ(info_str(info, "title"), "1 8 Sui Xian Zhuang P02 Part 2");
        CHECK_EQ(info_str(info, "uploader"), "chui zi game");
        CHECK_EQ(info_str(info, "uploader_id"), "51246077");
        CHECK_EQ(info_str(info, "description"), "AcFun description");
        CHECK_NEAR(info_num(info, "duration"), 174.208, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1656403967, 0.001);
        CHECK_NEAR(info_num(info, "view_count"), 1000, 0.001);
        CHECK_NEAR(info_num(info, "like_count"), 50, 0.001);
        CHECK_NEAR(info_num(info, "comment_count"), 7, 0.001);
        CHECK_EQ(arr_count(info, "tags"), 2u);
        CHECK_EQ(arr_str(info, "tags", 1), "tag2");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/acf.jpg");
        CHECK_EQ(fmt_count(info), 4u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "800");
        CHECK_NEAR(fmt_num(info, 0, "fps"), 30, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "tbr"), 2000000, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(info, 0, "height"), 720, 0.001);
        CHECK_EQ(fmt_str(info, 2, "manifest_url"), "https://cdn.example.com/acf/index2.m3u8");
        CHECK_NEAR(fmt_num(info, 2, "fps"), 25, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "tbr"), 800000, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "width"), 640, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "height"), 360, 0.001);
    }

    {
        auto info = extract_url("https://www.acfun.cn/bangumi/aa6002917_36188_1745457?ac=2", ctx);
        CHECK_EQ(info_str(info, "id"), "aa6002917_36188_1745457__2");
        CHECK_EQ(info_str(info, "title"), "HL title");
        CHECK_NEAR(info_num(info, "duration"), 92.091, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1600243813, 0.001);
        CHECK_EQ(fmt_count(info), 4u);
    }

    {
        auto info = extract_url("https://www.acfun.cn/bangumi/aa5023171_36188_1750645", ctx);
        CHECK_EQ(info_str(info, "id"), "aa5023171_36188_1750645");
        CHECK_EQ(info_str(info, "title"), "Show Title");
        CHECK_EQ(info_str(info, "episode"), "Episode 5");
        CHECK_NEAR(info_num(info, "episode_number"), 2, 0.001);
        CHECK_EQ(info_str(info, "season"), "Season Title");
        CHECK_EQ(info_str(info, "season_id"), "5023171");
        CHECK_NEAR(info_num(info, "season_number"), 1, 0.001);
        CHECK_NEAR(info_num(info, "duration"), 760, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1545552185, 0.001);
        CHECK_NEAR(info_num(info, "comment_count"), 9, 0.001);
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/acf-b.jpg");
        CHECK_EQ(fmt_count(info), 4u);
    }

    {
        auto info = extract_url("https://wyborcza.pl/video/26207634", ctx);
        CHECK_EQ(info_str(info, "id"), "26207634");
        CHECK_EQ(info_str(info, "title"), "Wyborcza title");
        CHECK_EQ(info_str(info, "description"), "Wyborcza lead");
        CHECK_EQ(info_str(info, "uploader"), "Dorota Roman");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/wyb.jpg");
        CHECK_NEAR(info_num(info, "duration"), 2474, 0.001);
        CHECK_EQ(fmt_count(info), 4u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "standard");
        CHECK_EQ(fmt_str(info, 0, "url"), "https://redir.example.com//base/std/p720.mp4");
        CHECK(fmt_is_null(info, 0, "height"));
        CHECK_EQ(fmt_str(info, 1, "format_id"), "high");
        CHECK_EQ(fmt_str(info, 1, "url"), "https://redir.example.com//base/high/p1080.mp4");
        CHECK(fmt_is_null(info, 1, "height"));
        CHECK_EQ(fmt_str(info, 2, "format_id"), "v720");
        CHECK_NEAR(fmt_num(info, 2, "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "tbr"), 2500, 0.001);
        CHECK_EQ(fmt_str(info, 3, "format_id"), "v360");
        CHECK_NEAR(fmt_num(info, 3, "tbr"), 800, 0.001);
    }

    {
        auto info = extract_url("https://wyborcza.pl/podcast/0,172673.html?podcast=100720", ctx);
        CHECK_EQ(info_str(info, "id"), "100720");
        CHECK_EQ(info_str(info, "title"), "Cyfrodziewczyny. Kim byly pionierki polskiej informatyki ");
        CHECK_EQ(info_str(info, "description"), "Podcast description");
        CHECK_EQ(info_str(info, "uploader"), "Michal Nogas ");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/pod.jpg");
        CHECK_NEAR(info_num(info, "duration"), 3684, 0.001);
        CHECK_EQ(info_str(info, "upload_date"), "20210117");
        CHECK_EQ(info_str(info, "url"), "https://cdn.example.com/pod.mp3");
    }

    {
        auto info = extract_url("https://wyborcza.pl/podcast", ctx);
        CHECK_EQ(info_str(info, "_type"), "url");
        CHECK_EQ(info_str(info, "id"), "334");
        CHECK_EQ(info_str(info, "ie_key"), "TokFMAudition");
        CHECK_EQ(info_str(info, "url"), "https://audycje.tokfm.pl/audycja/334");
    }

    {
        auto info = extract_url("https://audycje.tokfm.pl/podcast/91275,-x", ctx);
        CHECK_EQ(info_str(info, "id"), "91275");
        CHECK_EQ(info_str(info, "title"), "TokFM title");
        CHECK_EQ(info_str(info, "episode"), "TokFM title");
        CHECK_EQ(info_str(info, "series"), "Analizy");
        CHECK_EQ(info_str(info, "url"), "https://cdn.example.com/tokfm.mp3");
        CHECK_EQ(info_str(info, "ext"), "mp3");
        CHECK_EQ(info_str(info, "vcodec"), "none");
    }

    {
        auto info = extract_url("https://audycje.tokfm.pl/audycja/218,Analizy", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "218");
        CHECK_EQ(info_str(info, "title"), "Analizy");
        CHECK_EQ(info_str(info, "series"), "Analizy");
        CHECK(!info_has(info, "description"));
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "_type"), "url_transparent");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "TokFMPodcast");
        CHECK_EQ(entry_str(info, 0, "title"), "Pod one");
        CHECK_EQ(entry_str(info, 0, "description"), "Desc one");
        CHECK_EQ(entry_str(info, 0, "series"), "Analizy");
        CHECK_NEAR(entry_num(info, 0, "timestamp"), 1600000000, 0.001);
        CHECK_EQ(entry_str(info, 0, "url"), "https://audycje.tokfm.pl/podcast/91275,-one");
        CHECK_EQ(entry_str(info, 1, "title"), "Pod two");
        CHECK_NEAR(entry_num(info, 1, "timestamp"), 1600001000, 0.001);
    }

    {
        auto info = extract_url("https://asobichannel.asobistore.jp/watch/1ypp48qd32p", ctx);
        CHECK_EQ(info_str(info, "id"), "1ypp48qd32p");
        CHECK_EQ(info_str(info, "title"), "Asobi VOD title");
        CHECK_EQ(info_str(info, "description"), "Asobi desc");
        CHECK_EQ(info_str(info, "channel"), "Idolmaster");
        CHECK_EQ(info_str(info, "channel_id"), "idolmaster");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/asobi.jpg");
        CHECK_NEAR(info_num(info, "timestamp"), 1697104800, 0.001);
        CHECK_NEAR(info_num(info, "modified_timestamp"), 1698400800, 0.001);
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "800");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "2500");
    }

    {
        auto info = extract_url("https://asobichannel.asobistore.jp/watch/live123", ctx);
        CHECK_EQ(info_str(info, "id"), "live123");
        CHECK_EQ(info_str(info, "title"), "Asobi live title");
        CHECK_EQ(info_str(info, "live_status"), "is_live");
        CHECK_NEAR(info_num(info, "release_timestamp"), 1697284800, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1697104800, 0.001);
        CHECK_NEAR(info_num(info, "modified_timestamp"), 1698400800, 0.001);
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "");
    }

    {
        auto info = extract_url("https://asobichannel.asobistore.jp/tag/bjhh-nbcja", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "bjhh-nbcja");
        CHECK_EQ(info_str(info, "title"), "Tag playlist title");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "_type"), "url");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "AsobiChannel");
        CHECK_EQ(entry_str(info, 0, "id"), "media1");
        CHECK_EQ(entry_str(info, 0, "title"), "Media one");
        CHECK_EQ(entry_str(info, 0, "channel"), "Idolmaster");
        CHECK_EQ(entry_str(info, 0, "channel_id"), "idolmaster");
        CHECK_EQ(entry_str(info, 0, "description"), "Asobi desc");
        CHECK_NEAR(entry_num(info, 0, "timestamp"), 1697104800, 0.001);
        CHECK_NEAR(entry_num(info, 0, "modified_timestamp"), 1698400800, 0.001);
        CHECK_EQ(entry_str(info, 0, "url"), "https://asobichannel.asobistore.jp/watch/media1");
        CHECK_EQ(entry_str(info, 1, "id"), "media2");
        CHECK_EQ(entry_str(info, 1, "title"), "Media two");
    }

    {
        auto info = extract_url("https://audius.co/voltra/radar-103692", ctx);
        CHECK_EQ(info_str(info, "id"), "KKdy2");
        CHECK_EQ(info_str(info, "title"), "RADAR");
        CHECK_EQ(info_str(info, "track"), "RADAR");
        CHECK_EQ(info_str(info, "artist"), "voltra");
        CHECK_EQ(info_str(info, "description"), "Track desc");
        CHECK_NEAR(info_num(info, "duration"), 318, 0.001);
        CHECK_EQ(info_str(info, "genre"), "Trance");
        CHECK_EQ(info_str(info, "url"), "https://discoveryprovider.audius.co/v1/tracks/KKdy2/stream");
        CHECK_EQ(info_str(info, "ext"), "mp3");
        CHECK_NEAR(info_num(info, "like_count"), 10, 0.001);
        CHECK_NEAR(info_num(info, "repost_count"), 5, 0.001);
        CHECK_NEAR(info_num(info, "view_count"), 100, 0.001);
        CHECK_EQ(thumb_count(info), 3u);
        CHECK_EQ(thumb_url(info, 0), "https://cdn.example.com/aud-150.jpg");
        CHECK_NEAR(thumb_num(info, 0, "preference"), 150, 0.001);
        CHECK_EQ(thumb_url(info, 1), "https://cdn.example.com/aud-480.jpg");
        CHECK_NEAR(thumb_num(info, 1, "preference"), 480, 0.001);
        CHECK_EQ(thumb_url(info, 2), "https://cdn.example.com/aud-1000.jpg");
        CHECK_NEAR(thumb_num(info, 2, "preference"), 1000, 0.001);
    }

    {
        auto info = extract_url("audius:9RWlo", ctx);
        CHECK_EQ(info_str(info, "id"), "KKdy2");
        CHECK_EQ(info_str(info, "title"), "RADAR");
        CHECK_EQ(info_str(info, "artist"), "voltra");
    }

    {
        auto info = extract_url("https://audius.co/test_acc/playlist/test-playlist-22910", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "DNvjN");
        CHECK_EQ(info_str(info, "title"), "test playlist");
        CHECK_EQ(info_str(info, "description"), "Test description");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "_type"), "url");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "AudiusTrack");
        CHECK_EQ(entry_str(info, 0, "id"), "t1");
        CHECK_EQ(entry_str(info, 0, "url"), "audius:t1");
        CHECK_EQ(entry_str(info, 1, "id"), "t2");
        CHECK_EQ(entry_str(info, 1, "url"), "audius:t2");
    }

    {
        auto info = extract_url("https://audius.co/pzl/", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "ezRo7");
        CHECK_EQ(info_str(info, "title"), "pzl");
        CHECK_EQ(info_str(info, "description"), "TAMALE");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "ie_key"), "AudiusTrack");
        CHECK_EQ(entry_str(info, 0, "url"), "audius:t1");
        CHECK_EQ(entry_str(info, 1, "url"), "audius:t2");
    }

    {
        auto info = extract_url("https://banbye.com/watch/v_ytfmvkVYLE8T", ctx);
        CHECK_EQ(info_str(info, "id"), "v_ytfmvkVYLE8T");
        CHECK_EQ(info_str(info, "title"), "BanBye title");
        CHECK_EQ(info_str(info, "description"), "BanBye desc");
        CHECK_EQ(info_str(info, "channel_id"), "ch_wrealu24");
        CHECK_EQ(info_str(info, "channel_url"), "https://banbye.com/channel/ch_wrealu24");
        CHECK_EQ(info_str(info, "uploader"), "wRealu24");
        CHECK_NEAR(info_num(info, "timestamp"), 1647597600, 0.001);
        CHECK_NEAR(info_num(info, "duration"), 1931, 0.001);
        CHECK_NEAR(info_num(info, "like_count"), 10, 0.001);
        CHECK_NEAR(info_num(info, "dislike_count"), 1, 0.001);
        CHECK_NEAR(info_num(info, "view_count"), 100, 0.001);
        CHECK_NEAR(info_num(info, "comment_count"), 3, 0.001);
        CHECK_EQ(arr_count(info, "tags"), 2u);
        CHECK_EQ(arr_str(info, "tags", 1), "tag2");
        CHECK_EQ(thumb_count(info), 6u);
        CHECK_EQ(thumb_url(info, 0), "https://cdn.banbye.com/video/v_ytfmvkVYLE8T/48.webp");
        CHECK_EQ(thumb_url(info, 5), "https://cdn.banbye.com/video/v_ytfmvkVYLE8T/1080.webp");
        CHECK_EQ(fmt_count(info), 4u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "hls-2500");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "720");
        CHECK_EQ(fmt_str(info, 2, "url"), "https://cdn.example.com/bb-720.mp4");
        CHECK_NEAR(fmt_num(info, 2, "height"), 720, 0.001);
        CHECK_EQ(fmt_str(info, 3, "format_id"), "1080");
        CHECK_NEAR(fmt_num(info, 3, "height"), 1080, 0.001);
    }

    {
        auto info = extract_url("https://banbye.com/watch/v_2JjQtqjKUE_F?playlistId=p_Ld82N6gBw_OJ", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "p_Ld82N6gBw_OJ");
        CHECK_EQ(info_str(info, "title"), "Krzysztof Karon");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "_type"), "url");
        CHECK_EQ(entry_str(info, 0, "ie_key"), "BanBye");
        CHECK_EQ(entry_str(info, 0, "url"), "https://banbye.com/watch/v_aaa");
        CHECK_EQ(entry_str(info, 1, "url"), "https://banbye.com/watch/v_bbb");
    }

    {
        auto info = extract_url("https://banbye.com/channel/ch_wrealu24", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "ch_wrealu24");
        CHECK_EQ(info_str(info, "title"), "wRealu24");
        CHECK_EQ(info_str(info, "description"), "Channel desc");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "ie_key"), "BanBye");
        CHECK_EQ(entry_str(info, 0, "url"), "https://banbye.com/watch/v_aaa");
        CHECK_EQ(entry_str(info, 1, "url"), "https://banbye.com/watch/v_bbb");
    }

    {
        auto info = extract_url("https://bsky.app/profile/bsky.app/post/3l3vgf77uco2g", ctx);
        CHECK_EQ(info_str(info, "id"), "3l3vgf77uco2g");
        CHECK_EQ(info_str(info, "title"), "Bluesky now has video! Update your app to version 1.91 or refresh on ...");
        CHECK_EQ(info_str(info, "alt_title"), "Bluesky video feature announcement");
        CHECK_EQ(info_str(info, "description"), "Bluesky now has video! Update your app to version 1.91 or refresh on the web to watch.");
        CHECK_EQ(info_str(info, "uploader"), "Bluesky");
        CHECK_EQ(info_str(info, "uploader_id"), "bsky.app");
        CHECK_EQ(info_str(info, "uploader_url"), "https://bsky.app/profile/bsky.app");
        CHECK_EQ(info_str(info, "channel_id"), "did:plc:z72i7hdynmk6r22z27h6tvur");
        CHECK_EQ(info_str(info, "channel_url"), "https://bsky.app/profile/did:plc:z72i7hdynmk6r22z27h6tvur");
        CHECK_NEAR(info_num(info, "age_limit"), 18, 0.001);
        CHECK_NEAR(info_num(info, "comment_count"), 33, 0.001);
        CHECK_NEAR(info_num(info, "like_count"), 11, 0.001);
        CHECK_NEAR(info_num(info, "repost_count"), 22, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1726048800, 0.001);
        CHECK_EQ(arr_count(info, "tags"), 1u);
        CHECK_EQ(arr_str(info, "tags", 0), "sexual");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/bsky-thumb.jpg");
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "hls-2500");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "blob");
        CHECK_EQ(fmt_str(info, 2, "url"), "https://pds.example.com/xrpc/com.atproto.sync.getBlob?did=did%3Aplc%3Az72i7hdynmk6r22z27h6tvur&cid=bafkreicid1");
        CHECK_NEAR(fmt_num(info, 2, "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "quality"), 1, 0.001);
    }

    {
        auto info = extract_url("https://bsky.app/profile/yunayuispink.bsky.social/post/3l7gqcfes742o", ctx);
        CHECK_EQ(info_str(info, "_type"), "url");
        CHECK_EQ(info_str(info, "url"), "https://www.youtube.com/watch?v=XxK3t_5V3ao");
    }

    {
        auto info = extract_url("https://bsky.app/profile/purpleicetea.bsky.social/post/3l7gv55dc2o2w", ctx);
        CHECK_EQ(info_str(info, "id"), "3l7gv55dc2o2w");
        CHECK_EQ(info_str(info, "title"), "quoted video post");
        CHECK_EQ(info_str(info, "alt_title"), "quoted alt");
        CHECK_EQ(info_str(info, "description"), "quoted video post");
        CHECK_EQ(info_str(info, "uploader"), "T9");
        CHECK_EQ(info_str(info, "uploader_id"), "thafnine.net");
        CHECK_EQ(info_str(info, "uploader_url"), "https://bsky.app/profile/thafnine.net");
        CHECK_EQ(info_str(info, "channel_id"), "did:plc:qqq");
        CHECK_EQ(info_str(info, "channel_url"), "https://bsky.app/profile/did:plc:qqq");
        CHECK_EQ(arr_count(info, "tags"), 0u);
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/bsky2-thumb.jpg");
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "blob");
        CHECK_EQ(fmt_str(info, 2, "url"), "https://bsky.social/xrpc/com.atproto.sync.getBlob?did=did%3Aplc%3Aqqq&cid=bafkreicid2");
        CHECK_NEAR(fmt_num(info, 2, "width"), -999999, 0.001);
        CHECK_NEAR(fmt_num(info, 2, "height"), -999999, 0.001);
    }

    {
        auto info = extract_url("https://boosty.to/kuplinov/posts/e55d050c-e3bb-4873-a7db-ac7a49b40c38", ctx);
        CHECK_EQ(info_str(info, "id"), "d7473824-352e-48e2-ae53-d4aa39459968");
        CHECK_EQ(info_str(info, "title"), "Ban? A! Ban! (Phasmophobia)");
        CHECK_EQ(info_str(info, "alt_title"), "Ban? A! Ban! (Phasmophobia)");
        CHECK_EQ(info_str(info, "channel"), "Kuplinov");
        CHECK_EQ(info_str(info, "channel_id"), "7958701");
        CHECK_NEAR(info_num(info, "duration"), 105, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1655031975, 0.001);
        CHECK_NEAR(info_num(info, "release_timestamp"), 1655049000, 0.001);
        CHECK_NEAR(info_num(info, "modified_timestamp"), 1743328648, 0.001);
        CHECK_EQ(arr_count(info, "tags"), 2u);
        CHECK_EQ(arr_str(info, "tags", 0), "kuplinov");
        CHECK_EQ(arr_str(info, "tags", 1), "phasmophobia");
        CHECK_EQ(info_str(info, "thumbnail"), "https://cdn.example.com/boosty-preview.jpg");
        CHECK_NEAR(info_num(info, "like_count"), 42, 0.001);
        CHECK_NEAR(info_num(info, "view_count"), 1000, 0.001);
        CHECK_EQ(fmt_count(info), 5u);
        CHECK_EQ(fmt_str(info, 0, "format_id"), "hls-800");
        CHECK_EQ(fmt_str(info, 1, "format_id"), "hls-2500");
        CHECK_EQ(fmt_str(info, 2, "format_id"), "dash-v720");
        CHECK_NEAR(fmt_num(info, 2, "tbr"), 2500, 0.001);
        CHECK_EQ(fmt_str(info, 3, "format_id"), "dash-v360");
        CHECK_EQ(fmt_str(info, 4, "format_id"), "high");
        CHECK_EQ(fmt_str(info, 4, "url"), "https://cdn.example.com/boosty-high.mp4");
        CHECK_NEAR(fmt_num(info, 4, "quality"), 4, 0.001);
    }

    {
        auto info = extract_url("https://boosty.to/futuremusicproduction/posts/32a8cae2-3252-49da-b285-0e014bc6e565", ctx);
        CHECK_EQ(info_str(info, "_type"), "url");
        CHECK_EQ(info_str(info, "ie_key"), "Youtube");
        CHECK_EQ(info_str(info, "url"), "https://www.youtube.com/watch?v=-37FW_YQ3B4");
    }

    {
        auto info = extract_url("https://boosty.to/maddyson/posts/0c652798-3b35-471f-8b48-a76a0b28736f", ctx);
        CHECK_EQ(info_str(info, "_type"), "playlist");
        CHECK_EQ(info_str(info, "id"), "0c652798-3b35-471f-8b48-a76a0b28736f");
        CHECK_EQ(info_str(info, "title"), "Ban? A! Ban! (Phasmophobia)");
        CHECK_EQ(info_str(info, "channel"), "Kuplinov");
        CHECK_EQ(info_str(info, "channel_id"), "7958701");
        CHECK_NEAR(info_num(info, "like_count"), 42, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1655031975, 0.001);
        CHECK_NEAR(info_num(info, "release_timestamp"), 1655049000, 0.001);
        CHECK_NEAR(info_num(info, "modified_timestamp"), 1743328648, 0.001);
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry_str(info, 0, "id"), "vid-one");
        CHECK_EQ(entry_str(info, 0, "title"), "Ban? A! Ban! (Phasmophobia)");
        CHECK_EQ(entry_fmt_count(info, 0), 5u);
        CHECK_EQ(entry_fmt_str(info, 0, 2, "format_id"), "dash-v720");
        CHECK_EQ(entry_str(info, 1, "id"), "vid-two");
        CHECK_EQ(entry_fmt_count(info, 1), 5u);
        CHECK_EQ(entry_fmt_str(info, 1, 4, "format_id"), "high");
    }

    // Registration: 31 new extractors, keys in registration order.
    std::vector<std::shared_ptr<InfoExtractor>> all;
    register_group18_extractors(all);
    CHECK_EQ(all.size(), 31u);
    std::set<std::string> keys;
    for (const auto& ie : all) keys.insert(ie->ie_key());
    for (const char* k : {"Allstar", "AllstarProfile", "BleacherReport", "BleacherReportCMS",
                          "AntennaGrWatch", "Ant1NewsGrEmbed", "Ant1NewsGrArticle",
                          "BFMTV", "BFMTVLive", "BFMTVArticle", "Blerp", "BoxCastVideo", "Bpb",
                          "ACast", "ACastChannel", "AcFunVideo", "AcFunBangumi",
                          "WyborczaVideo", "WyborczaPodcast", "TokFMPodcast", "TokFMAudition",
                          "AsobiChannel", "AsobiChannelTag", "AudiusPlaylist", "AudiusProfile",
                          "AudiusTrack", "Audius", "BanBye", "BanByeChannel", "Bluesky", "Boosty"}) {
        CHECK(keys.count(k) == 1u);
    }
    // URL matching smoke checks (find_extractor over the full registry).
    CHECK(find_extractor("https://allstar.gg/clip?clip=abc123") != nullptr);
    CHECK(find_extractor("https://www.bleacherreport.com/articles/12345") != nullptr);
    CHECK(find_extractor("https://www.antenna.gr/watch/1643812/x") != nullptr);
    CHECK(find_extractor("https://www.bfmtv.com/politique/x_VN-202010020146.html") != nullptr);
    CHECK(find_extractor("https://blerp.com/soundbites/6320fe8745636cb4dd677a5a") != nullptr);
    CHECK(find_extractor("https://boxcast.tv/view-embed/abc-def123") != nullptr);
    CHECK(find_extractor("https://www.bpb.de/mediathek/297/x") != nullptr);
    CHECK(find_extractor("https://shows.acast.com/sparpodcast/episodes/abc") != nullptr);
    CHECK(find_extractor("https://www.acfun.cn/v/ac35457073") != nullptr);
    CHECK(find_extractor("https://wyborcza.pl/video/26207634") != nullptr);
    CHECK(find_extractor("https://audycje.tokfm.pl/podcast/91275,x") != nullptr);
    CHECK(find_extractor("https://asobichannel.asobistore.jp/watch/1ypp48qd32p") != nullptr);
    CHECK(find_extractor("https://audius.co/voltra/radar-103692") != nullptr);
    CHECK(find_extractor("audius:9RWlo") != nullptr);
    CHECK(find_extractor("https://banbye.com/watch/v_ytfmvkVYLE8T") != nullptr);
    CHECK(find_extractor("https://bsky.app/profile/bsky.app/post/3l3vgf77uco2g") != nullptr);
    CHECK(find_extractor("at://did:plc:ia76kvnndjutgedggx2ibrem/app.bsky.feed.post/3l6zrz6zyl2dr") != nullptr);
    CHECK(find_extractor("https://boosty.to/kuplinov/posts/e55d050c-e3bb-4873-a7db-ac7a49b40c38") != nullptr);
    return test_finish("test_extractors_group18");
}
