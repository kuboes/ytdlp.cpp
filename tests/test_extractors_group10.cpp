// Tests for src/extractors_group10.cpp (site extractors, group 10).
// The fetcher serves canned pages, so no real site is contacted.
// Fixtures are minimal pages containing exactly what each Python
// _real_extract reads (see yt-dlp-src/yt_dlp/extractor/*.py); expected
// values are from cpp/scripts/oracle_group10.py (fresh run).
#include "extractor_base.hpp"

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

// Tiny base64url encoder (test-only): JWT fixtures are built at runtime
// so no token literal is embedded in this file.
static std::string b64url(const std::string& s) {
    static const char* kAlphabet =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string out;
    for (size_t i = 0; i < s.size(); i += 3) {
        unsigned char b0 = static_cast<unsigned char>(s[i]);
        unsigned char b1 = i + 1 < s.size() ? static_cast<unsigned char>(s[i + 1]) : 0;
        unsigned char b2 = i + 2 < s.size() ? static_cast<unsigned char>(s[i + 2]) : 0;
        out += kAlphabet[b0 >> 2];
        out += kAlphabet[((b0 & 0x3) << 4) | (b1 >> 4)];
        if (i + 1 < s.size()) out += kAlphabet[((b1 & 0xf) << 2) | (b2 >> 6)];
        if (i + 2 < s.size()) out += kAlphabet[b2 & 0x3f];
    }
    return out;
}
static std::string make_jwt(const std::string& header_json, const std::string& payload_json) {
    return b64url(header_json) + "." + b64url(payload_json) + ".sig";
}

static const std::map<std::string, std::string> kPages = {
    {"http://abcnews.go.com/video/itemfeed?id=20411932",
     R"PAGE({"channel": {"item": {"guid": "20411932", "title": "ABC Title", "description": "ABC description", "pubDate": "Sun, 29 Sep 2013 12:30:00 GMT", "media-group": {"media-content": {"@attributes": {"url": "https://cdn.example.com/abc.m3u8", "type": "application/x-mpegURL", "duration": "180"}}, "media-thumbnail": {"@attributes": {"url": "https://cdn.example.com/abc.jpg", "width": "640", "height": "360"}}}}}})PAGE"},
    {"https://abcnews.go.com/Entertainment/peter-billingsley-child-actor-christmas-story-hollywood-power/story?id=51286501",
     R"PAGE(<html><head></head><body>
<script>window['__abcnews__'] = {"page": {"content": {"story": {"everscroll": [{"articleContents": {"headline": "Story Headline", "subHead": "Story subhead", "inlines": [{"type": "video", "id": "38897857", "imgSrc": "https://cdn.example.com/inline.jpg", "description": "Inline desc", "duration": "3:00"}, {"type": "iframe", "attrs": {"src": "https://www.youtube.com/embed/xyz123"}}]}, "featuredVideo": {"id": "38897857", "name": "Featured Name", "video": {"feed": "http://abcnews.go.com/video/embed?id=38897857"}, "images": "https://cdn.example.com/feat.jpg", "description": "Featured desc", "uploadDate": "2016-05-05T12:00:00Z", "duration": "180"}}]}}}};</script>
</body></html>)PAGE"},
    {"https://clips.abcotvs.com/vogo/video/getByIds?ids=214814",
     R"PAGE({"results": [{"title": "SpaceX launch pad explosion destroys rocket, satellite", "videoURL": "https://cdn.example.com/clips.m3u8?x=1", "description": "Clips description here", "thumbnailURL": "https://cdn.example.com/clips.jpg", "duration": 300, "pubDate": 1472756695}]})PAGE"},
    {"https://video.tv.adobe.com/v/2456",
     R"PAGE(<html><body><script>var bridge = {"title": "New experience with Acrobat DC", "description": "New experience with Acrobat DC", "video": {"poster": "https://cdn.example.com/adobe.jpg"}, "sources": [{"format": "mp4", "src": "https://cdn.example.com/adobe-720.mp4", "duration": 248522, "kilobytes": 12345, "label": "720p", "height": 720, "bitrate": 1000, "width": 1280}, {"format": "hls", "src": "https://cdn.example.com/adobe.m3u8", "duration": 248522, "kilobytes": 0, "label": "hls", "height": 0, "bitrate": 0, "width": 0}], "translations": [{"language_w3c": "en", "vttPath": "https://cdn.example.com/adobe-en.vtt"}]};</script></body></html>)PAGE"},
    {"https://aeon.co/videos/raw-solar-storm-footage-is-the-punk-rock-antidote-to-sleek-james-webb-imagery",
     R"PAGE(<html><head>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "embedUrl": "https://player.vimeo.com/video/1284717", "name": "Brilliant Noise"}</script>
</head><body></body></html>)PAGE"},
    {"https://www.aljazeera.com/videos/2021/11/6/fallback-video",
     R"PAGE(<html><body><iframe src="https://players.brightcove.net/12345/abc_default/index.html?videoId=999"></iframe></body></html>)PAGE"},
    {"http://www.allocine.fr/ws/AcVisiondataV5.ashx?media=19540403",
     R"PAGE({"video": {"ldPath": "https://cdn.example.com/allocine-ld.mp4", "hdPath": "https://cdn.example.com/allocine-hd.mp4", "other": "x"}})PAGE"},
    {"http://www.allocine.fr/article/fichearticle_gen_carticle=18635087.html",
     R"PAGE(<html><head>
<meta property="og:description" content="Allocine description here"/>
<meta property="og:image" content="https://cdn.example.com/allocine.jpg"/>
</head><body>
<div data-model="{&quot;videos&quot;: [{&quot;title&quot;: &quot;Allocine Title&quot;, &quot;sources&quot;: {&quot;ld&quot;: &quot;https://cdn.example.com/19546517_ld.mp4&quot;, &quot;hd&quot;: &quot;https://cdn.example.com/19546517_hd.mp4&quot;}, &quot;duration&quot;: 39, &quot;view_count&quot;: 123, &quot;added_at&quot;: {&quot;date&quot;: &quot;2014-07-02 12:00:00&quot;}}]}"></div>
</body></html>)PAGE"},
    {"http://www.allocine.fr/video/player_gen_cmedia=19540403&cfilm=222257.html",
     R"PAGE(<html><head>
<title>Allocine API Title - AlloCiné</title>
<meta property="og:description" content="Allocine API description here"/>
<meta property="og:image" content="https://cdn.example.com/allocine2.jpg"/>
</head><body></body></html>)PAGE"},
    {"https://www.altcensored.com/watch?v=k0srjLSkga8",
     R"PAGE(<html><body>
<a href="/category/12">News &amp; Politics</a>
<p>YouTube Views: 1,234</p>
</body></html>)PAGE"},
    {"https://altcensored.com/channel/UCFPTO55xxHqFqkzRZHu4kcw",
     R"PAGE(<html><head>
<meta name="altcen_title" content="Virginie Vota"/>
</head><body>
<a href="/channel/UCFPTO55xxHqFqkzRZHu4kcw/page/2">2</a>
</body></html>)PAGE"},
    {"https://altcensored.com/channel/UCFPTO55xxHqFqkzRZHu4kcw/page/1",
     R"PAGE(<html><body>
<a href="/watch?v=aaa111">one</a>
<a href="/watch?v=bbb222">two</a>
</body></html>)PAGE"},
    {"https://altcensored.com/channel/UCFPTO55xxHqFqkzRZHu4kcw/page/2",
     R"PAGE(<html><body>
<a href="/watch?v=bbb222">two again</a>
<a href="/watch?v=ccc333">three</a>
</body></html>)PAGE"},
    {"https://cursos.alura.com.br/course/clojure-mutabilidade-com-atoms-e-refs/task/60095/video",
     R"PAGE([{"mp4": "https://cdn.example.com/alura.m3u8"}])PAGE"},
    {"https://cursos.alura.com.br/course/clojure-mutabilidade-com-atoms-e-refs/task/60095",
     R"PAGE(<html><body>
<span class="task-body-header-title-text">Referências, ref-set e alter</span>
</body></html>)PAGE"},
    {"https://cursos.alura.com.br/course/clojure-mutabilidade-com-atoms-e-refs",
     R"PAGE(<html><body>
<h1>Course <strong>Course Title Here</strong></h1>
<a class="courseSectionList-section" href="/course/clojure-mutabilidade-com-atoms-e-refs/section/1">Section 1</a>
</body></html>)PAGE"},
    {"https://cursos.alura.com.br/course/clojure-mutabilidade-com-atoms-e-refs/section/1",
     R"PAGE(<html><body>
<a class="task-menu-nav-item-link-VIDEO" href="/course/clojure-mutabilidade-com-atoms-e-refs/task/60095">Video 1</a>
<h3 class="task-menu-section-title-text">Chapter One</h3>
<span class="task-menu-section-title-number"><strong>1</strong></span>
</body></html>)PAGE"},
    {"http://www.amadeus.tv/library/65091a87ff85af59d9fc54c3",
     R"PAGE(<html><body>
<script>window.__NUXT__=(function(a){return {fetch:{"0":{"item":{"video":"5576678021301411311","title":"Amadeus Title","description":"Amadeus desc","date":"2023-09-18T12:00:00+08:00","view":42}}}}}(1))</script>
</body></html>)PAGE"},
    {"https://music.apple.com/us/post/1018290019",
     R"PAGE(<html><head>
<meta property="og:image" content="https://cdn.example.com/apple.jpg"/>
<script src="/assets/index~abc123def456.js"></script>
</head><body></body></html>)PAGE"},
    {"https://music.apple.com/assets/index~abc123def456.js",
     ""},  // filled at runtime from the Apple token (see ctx_for)
    {"https://podcasts.apple.com/us/podcast/urbana-podcast-724-by-david-penn/id1531349107?i=1000748574256",
     R"PAGE(<html><head>
<meta property="og:image" content="https://cdn.example.com/pod-thumb.jpg"/>
</head><body>
<script id="serialized-server-data" type="application/json">{"data": [{"data": {"headerButtonItems": [{"$kind": "share", "modelType": "EpisodeLockup", "model": {"title": "URBANA PODCAST 724 BY DAVID PENN", "summary": "Podcast description here", "playAction": {"episodeOffer": {"streamUrl": "https://cdn.example.com/podcast.m4a"}}, "releaseDate": "2026-02-06T12:00:00Z", "duration": 3602, "episodeNumber": 724, "showTitle": "Urbana Radio Show"}}]}}]}</script>
</body></html>)PAGE"},
    {"https://asobistage.asobistore.jp/event/315passionhour_2022summer/archive/frame",
     R"PAGE(<html><body>
<script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"eventCMSData": {"event_name": "315 Event Title", "event_thumbnail_image": "https://cdn.example.com/asobi.jpg"}}}}</script>
</body></html>)PAGE"},
    {"https://asobistage.asobistore.jp/cdn/v101/events/315passionhour_2022summer/archives.json",
     R"PAGE({"archives": [{"broadcast_slug": "frame", "channels": [{"chennel_vspf_id": "12345", "channel_name": "FRAME", "viewrights": [{"rights_type_id": 6}]}]}]})PAGE"},
    {"https://survapi.channel.or.jp/proxy/v1/contents/12345/get_by_cuid",
     R"PAGE({"ex_content": {"streaming_url": "https://cdn.example.com/asobi.m3u8", "title": "315passion_FRAME_only", "thumbnail": {"url": "https://cdn.example.com/asobi-ch.jpg"}}})PAGE"},
    {"https://api.atresplayer.com/metadata/123.json",
     R"PAGE({"urlVideo": "https://api.atresplayer.com/video/123.json", "title": "Meta Title", "description": "Meta description here", "duration": 31, "tags": [{"title": "Tag1"}, {"title": "Tag2"}], "ageRating": "TP", "format": {"title": "El Objetivo"}, "currentSeason": {"title": "Temporada 12", "seasonNumber": 12}, "numberOfEpisode": 5, "publicationDate": 1743970079000, "channel": {"title": "laSexta"}})PAGE"},
    {"https://api.atresplayer.com/video/123.json",
     R"PAGE({"titulo": "Video Title", "descripcion": "Video description here", "duration": 31, "imgPoster": "https://cdn.example.com/atres-poster-", "ageRating": "TP", "sources": [{"src": "https://cdn.example.com/atres.m3u8", "type": "application/vnd.apple.mpegurl"}, {"src": "https://cdn.example.com/atres.mpd", "type": "application/dash+xml"}]})PAGE"},
    {"https://www.audi-mediacenter.com/en/audimediatv/60-seconds-of-audi-sport-104-2015-wec-bahrain-rookie-test-1467",
     R"PAGE(<html><body><div class="amtv-embed" id="amtve-v-1565-en"></div></body></html>)PAGE"},
    {"http://www.aparat.com/v/wP8On",
     R"PAGE(<html><head>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "Aparat Title", "description": "Aparat description here", "uploadDate": "2013-12-18T12:00:00Z"}</script>
</head><body>
<script>options = {"multiSRC": [[{"src": "https://cdn.example.com/aparat-720.mp4", "type": "video/mp4", "label": "720p"}, {"src": "https://cdn.example.com/aparat.m3u8", "type": "application/vnd.apple.mpegurl", "label": "hls"}]], "poster": "https://cdn.example.com/aparat.jpg", "duration": 231};</script>
</body></html>)PAGE"},
    {"http://uvp.apa.at/player/293f6d17-692a-44e3-9fd5-7b178f3a1029",
     ""},  // APA_PAGE or APA_JW_PAGE, chosen by ctx_for(apa_jw)
    {"https://beatport.com/track/synesthesia-original-mix/5379371",
     R"PAGE(<html><body><script>window.Playables = {"tracks": [{"id": 5379371, "slug": "synesthesia-original-mix", "name": "Synesthesia", "mix": "Original Mix", "artists": [{"name": "Froxic"}], "preview": {"mp4": {"url": "https://cdn.example.com/beatport.mp4"}, "mp3": {"url": ""}}, "images": {"small": {"url": "https://cdn.example.com/beatport-small.jpg", "height": 100, "width": 100}, "dynamic": {"url": "https://cdn.example.com/dyn.jpg"}}}]};</script></body></html>)PAGE"},
    {"https://beeg.com/-0983946056129650",
     R"PAGE(<html><head><meta name="rating" content="RTA-5042-1996-1400-1577-RTA"/></head><body></body></html>)PAGE"},
    {"http://tv.biobiochile.cl/notas/2015/10/21/sobre-camaras-y-camarillas-parlamentarias.shtml",
     R"PAGE(<html><head>
<meta property="og:title" content="Sobre Cámaras y camarillas parlamentarias - BioBioChile TV"/>
<meta property="og:image" content="https://cdn.example.com/biobio.jpg"/>
</head><body>
<iframe src="//rudo.video/vod/abc123XYZ"></iframe>
<a href="/lista/author/fernando-atria">Fernando Atria</a>
</body></html>)PAGE"},
    {"https://old.bitchute.com/channel/bitchute/",
     R"PAGE(<html><head>
<title>BitChute - Channel Title</title>
<meta name="description" content="Channel description here"/>
</head><body><span>2 videos</span></body></html>)PAGE"},
};

static const char* kApaPage =
    R"PAGE(<html><body><script>var player = {"title": "APA Title", "description": "APA description here", "poster": "https://cdn.example.com/apa.jpg", "hls": "https://cdn.example.com/apa.m3u8", "progressive": "https://cdn.example.com/apa-720.mp4"};</script></body></html>)PAGE";
static const char* kApaJwPage =
    R"PAGE(<html><body><script>var player = {mediaId: "abcd1234", title: "APA JW Title"};</script></body></html>)PAGE";
static const char* kAbcotvsApi =
    R"JSON({"data": {"featuredMedia": {"video": {"id": "472548", "title": "East Bay museum celebrates synthesized music", "linkText": "link text", "description": "ABCOTVS description here", "image": {"source": "https://cdn.example.com/abc7.jpg"}, "date": 1421118520, "length": 120, "m3u8": "https://cdn.example.com/abc7.m3u8?token=abc", "mp4": "https://cdn.example.com/abc7.mp4"}}}})JSON";
static const char* kAgalegaContentApi =
    R"JSON({"name": "Roberto e Angel Martin", "description": "Agalega description here", "short_description": "Agalega short", "image": "https://cdn.example.com/ag.jpg"})JSON";
static const char* kAgalegaResourceApi =
    R"JSON({"results": [{"media_url": "https://cdn.example.com/ag.m3u8"}]})JSON";
static const char* kAljazeeraGraphql =
    R"JSON({"data": {"article": {"video": {"id": "6280641530001", "accountId": "911432371001", "playerId": "csvTfAlKW"}}}})JSON";
static const char* kAljazeeraGraphqlNull =
    R"JSON({"data": {"article": {"video": null}}})JSON";
static const char* kAluraMaster = R"M3U8(#EXTM3U
#EXT-X-VERSION:3
#EXT-X-STREAM-INF:BANDWIDTH=2500000,RESOLUTION=1280x720,CODECS="avc1.64001f,mp4a.40.2"
alura-hd.mp4.m3u8
)M3U8";
static const char* kAmadeusApi =
    R"JSON({"videoInfo": {"basicInfo": {"name": "Jieon Park - Test"}, "sourceVideo": {"floatDuration": 1264.8, "transcodeList": [{"url": "https://cdn.example.com/amadeus-720.mp4", "definition": 20, "width": 1280, "height": 720, "totalSize": 123456, "videoStreamList": [{"codec": "h264", "fps": 30}], "audioStreamList": [{"codec": "aac"}]}]}, "coverInfo": {"coverUrl": "https://cdn.example.com/amadeus.jpg"}}})JSON";
static const char* kAmaraApi =
    R"JSON({"title": "Why jury trials are becoming less common", "all_urls": ["https://www.youtube.com/watch?v=h6ZuVdvYnfE"], "languages": [{"code": "en", "subtitles_uri": "https://amara.org/api/videos/jVx79ZKGK1ky/languages/en/subtitles/", "published": true}], "description": "Amara description here", "thumbnail": "https://cdn.example.com/amara.jpg", "duration": 300, "created": "2016-08-13T12:00:00Z"})JSON";
static const char* kAolApi =
    R"JSON({"response": {"statusText": "Ok", "data": {"title": "AOL Title", "duration": 300, "publishDate": 1395405060, "views": 1234, "description": "AOL description here", "videoOwner": "Newsy Studio", "videoMasterPlaylist": "https://cdn.example.com/aol.m3u8", "renditions": [{"url": "https://cdn.example.com/aol-640x360.mp4", "format": "mp4", "quality": "360p"}, {"url": "https://cdn.example.com/aol-hls.m3u8", "format": "m3u8", "quality": "hls"}]}}})JSON";
static const char* kAppleConnectApi =
    R"JSON({"data": [{"attributes": {"name": "Energy", "durationInMilliseconds": 177911, "uploadDate": "2015-07-10", "artistName": "Drake", "postUrl": "https://music.apple.com/us/post/1018290019", "assetTokens": {"sdVideo": "https://cdn.example.com/apple-sd.m4v", "720pHdVideo": "https://cdn.example.com/apple-720.m4v"}}}]})JSON";
static const char* kArcApi =
    R"JSON([{"headlines": {"basic": "Arc Title"}, "status": "published", "streams": [{"url": "https://cdn.example.com/arc.m3u8", "stream_type": "hls"}, {"url": "https://cdn.example.com/arc-720.mp4", "stream_type": "mp4", "bitrate": 2500, "width": 1280, "height": 720, "filesize": 123456}], "subtitles": {"urls": [{"url": "https://cdn.example.com/arc-en.vtt"}]}, "promo_image": {"url": "https://cdn.example.com/arc.jpg"}, "subheadlines": {"basic": "Arc description here"}, "duration": 201600, "created_date": "2025-07-18T12:00:00Z"}])JSON";
static const char* kArcMaster = R"M3U8(#EXTM3U
#EXT-X-VERSION:3
#EXT-X-STREAM-INF:BANDWIDTH=2500000,RESOLUTION=1280x720,CODECS="avc1.64001f,mp4a.40.2"
arc_720_2500.m3u8
)M3U8";
static const char* kArnesApi =
    R"JSON({"data": {"title": "Arnes Title", "media": [{"url": "/api/asset/abc/play.mp4", "format": "FORMAT_MP4", "formatTranslation": "MP4", "width": 1280, "height": 720}], "thumbnailUrl": "/thumb.jpg", "description": "Arnes description here", "license": "PRIVATE", "author": "Polona Oblak", "creationTime": "2020-03-24T12:00:00Z", "channel": {"name": "Polona Oblak", "url": "q6pc04hw24cj"}, "duration": 596750, "views": 100, "hashtags": ["linearna_algebra"]}})JSON";
static const char* kAtresUrlApi =
    R"JSON({"href": "https://api.atresplayer.com/metadata/123.json"})JSON";
static const char* kAudimediaApi =
    R"JSON({"results": {"title": "60 Seconds of Audi Sport", "subtitle": "Audi description here", "thumbnail_image": {"file": "https://cdn.example.com/audi.jpg"}, "publication_date": "2015-11-24T12:00:00Z", "duration": 74022, "view_count": 100, "stream_url_hls": "https://cdn.example.com/audi.m3u8", "video_versions": [{"download_url": "https://cdn.example.com/audi-720k.mp4", "width": 1280, "height": 720, "audio_bitrate": 128, "video_bitrate": 1000}]}})JSON";
static const char* kAudiomackSongApi =
    R"JSON({"id": 310086, "artist": "Roosh Williams", "title": "Extraordinary", "url": "https://cdn.example.com/audiomack.mp3"})JSON";
static const char* kAudiomackAlbumApi0 =
    R"JSON({"id": 812251, "album_id": 812251, "album_title": "Tha Tour: Part 2", "artist": "Artist1", "title": "Song One", "url": "https://cdn.example.com/track1.mp3"})JSON";
static const char* kAudiomackAlbumApi1 =
    R"JSON({"id": 812252, "album_id": 812251, "album_title": "Tha Tour: Part 2", "artist": "Artist2", "title": "Song Two", "url": "https://cdn.example.com/track2.mp3"})JSON";
static const char* kAudiomackAlbumApi2 = R"JSON({"url": ""})JSON";
static const char* kBannedGraphql =
    R"JSON({"data": {"getVideo": {"streamUrl": "https://cdn.example.com/banned.m3u8", "directUrl": "https://cdn.example.com/banned.mp4", "unlisted": false, "live": false, "tags": [{"name": "tag1"}], "title": "Test Title!", "summary": "Banned description here", "playCount": 100, "largeImage": "https://cdn.example.com/banned.jpg", "videoDuration": 300.5, "channel": {"_id": "ch1", "title": "Channel One"}, "createdAt": "2020-03-24T12:00:00Z"}, "getVideoComments": [{"_id": "c1", "content": "Great video", "user": {"_id": "u1", "username": "user1"}, "voteCount": {"positive": 5}, "createdAt": "2020-03-25T12:00:00Z", "replyCount": 0}]}})JSON";
static const char* kBeegApi =
    R"JSON({"fc_facts": [{"id": 2540839, "fc_created": "2022-01-31T12:00:00Z", "hls_resources": {"fl_cdn_720": "beeg720.m3u8"}}], "file": {"hls_resources": {"fl_cdn_720": "beeg720.m3u8", "fl_cdn_360": "beeg360.m3u8"}, "stuff": {"sf_name": "Beeg Title", "sf_story": "Beeg description here"}, "fl_duration": 927}, "tags": [{"tg_name": "tag1"}, {"tg_name": "tag2"}]})JSON";
static const char* kBitchuteMediaApi =
    R"JSON({"media_url": "https://cdn.example.com/bitchute.mp4"})JSON";
static const char* kBitchuteVideoApi =
    R"JSON({"video_name": "BitChute Title", "description": "BitChute description here", "thumbnail_url": "https://cdn.example.com/bc.jpg", "channel": {"channel_name": "BitChute", "channel_id": "1VBwRfyNcKdX", "channel_url": "bitchute"}, "profile_id": "I5NgtHZn9vPj", "date_published": "2017-01-03T12:00:00Z", "duration": "0:16", "hashtags": ["bitchute"], "view_count": 100, "state_id": "published"})JSON";
static const char* kBitchuteChannelApi =
    R"JSON({"channel_name": "BitChute", "channel_id": "1VBwRfyNcKdX", "url_slug": "bitchute", "profile_name": "BitChute", "profile_id": "I5NgtHZn9vPj"})JSON";
static const char* kBitchuteExtendP0 =
    R"JSON({"success": true, "html": "<div class=\"channel-videos-container\"><a href=\"/video/VID1\"><div class=\"channel-videos-title\">Video One</div><div class=\"channel-videos-text\">Desc One</div><div class=\"video-duration\">1:23</div><div class=\"video-views\">1,234 views</div></a></div><div class=\"channel-videos-container\"><a href=\"/video/VID2\"><div class=\"channel-videos-title\">Video Two</div><div class=\"channel-videos-text\">Desc Two</div><div class=\"video-duration\">2:34</div><div class=\"video-views\">5,678 views</div></a></div>"})JSON";
static const char* kBitchuteExtendP1 = R"JSON({"success": false, "html": ""})JSON";
static const char* kBbcDataApi =
    R"JSON({"name": "HESI A2 Information Session - Thursday, May 6, 2021 - recording_1", "created": "2021-05-06T12:00:00Z", "duration": 1896000, "extStreams": [{"streamUrl": "https://cdn.example.com/bbc.mp4", "contentType": "video/mp4", "aspectRatio": 1.78}], "subtitles": [{"lang": "en", "label": "English", "url": "https://cdn.example.com/bbc-en.vtt"}], "chats": [{"url": "https://cdn.example.com/bbc-chat.vtt"}]})JSON";
static const char* kBbcExtraApi = R"JSON({"storageSize": 123456789})JSON";

static bool starts_with(const std::string& s, const std::string& p) {
    return s.size() >= p.size() && s.compare(0, p.size(), p) == 0;
}

static ExtractContext ctx_for(bool apa_jw = false) {
    // Runtime-built JWT fixtures (no token literal embedded).
    std::string ag_token = make_jwt("{\"alg\":\"HS256\",\"typ\":\"JWT\"}", "{\"exp\": 9999999999}");
    std::string apple_token =
        make_jwt("{\"typ\": \"JWT\", \"alg\": \"ES256\", \"kid\": \"WebPlayKid\"}",
                 "{\"exp\": 9999999999}");
    std::string apple_js = "var token = \"" + apple_token + "\";\n";
    std::string bbc_launch_token = make_jwt(
        "{\"alg\":\"HS256\"}",
        "{\"resourceAccessTicket\": {\"resourceId\": \"0a633b6a88824deb8c918f470b22b256\"}}");
    std::string bbc_launch_url = "https://us.bbcollab.com/launch/" + bbc_launch_token;
    WebpageFetcher fetch = [apa_jw, ag_token, apple_js, bbc_launch_url](
                               const FetchRequest& req) -> std::optional<FetchResult> {
        // Prefix / POST-body / query dispatch (mirrors oracle_group10.py).
        if (starts_with(req.url, "https://amara.org/api/videos/"))
            return FetchResult{kAmaraApi, req.url};
        if (starts_with(req.url, "https://api.abcotvs.com/v2/content"))
            return FetchResult{kAbcotvsApi, req.url};
        if (starts_with(req.url, "http://playvideo.qcloud.com/getplayinfo"))
            return FetchResult{kAmadeusApi, req.url};
        if (starts_with(req.url, "https://api-agalega.interactvty.com/api/2.0/contents/content/288664/"))
            return FetchResult{kAgalegaContentApi, req.url};
        if (starts_with(req.url, "https://api-agalega.interactvty.com/api/2.0/contents/content_resources/288664/"))
            return FetchResult{kAgalegaResourceApi, req.url};
        if (starts_with(req.url, "https://www.agalega.gal/api/fetch-api/jwt/token"))
            return FetchResult{"{\"access\": \"" + ag_token + "\"}", req.url};
        if (starts_with(req.url, "https://balkans.aljazeera.net/graphql"))
            return FetchResult{kAljazeeraGraphql, req.url};
        if (starts_with(req.url, "https://www.aljazeera.com/graphql"))
            return FetchResult{kAljazeeraGraphqlNull, req.url};
        if (starts_with(req.url, "https://feedapi.b2c.on.aol.com/"))
            return FetchResult{kAolApi, req.url};
        if (starts_with(req.url, "https://amp-api.music.apple.com/"))
            return FetchResult{kAppleConnectApi, req.url};
        if (starts_with(req.url, "https://amp-api.podcasts.apple.com/"))
            return FetchResult{"{}", req.url};
        if (starts_with(req.url, "https://api.atresplayer.com/client/v1/url"))
            return FetchResult{kAtresUrlApi, req.url};
        if (starts_with(req.url, "https://www.audimedia.tv/api/video/v1/videos/"))
            return FetchResult{kAudimediaApi, req.url};
        if (starts_with(req.url, "http://www.audiomack.com/api/music/url/song/"))
            return FetchResult{kAudiomackSongApi, req.url};
        if (starts_with(req.url, "http://www.audiomack.com/api/music/url/album/flytunezcom/tha-tour-part-2-mixtape/0"))
            return FetchResult{kAudiomackAlbumApi0, req.url};
        if (starts_with(req.url, "http://www.audiomack.com/api/music/url/album/flytunezcom/tha-tour-part-2-mixtape/1"))
            return FetchResult{kAudiomackAlbumApi1, req.url};
        if (starts_with(req.url, "http://www.audiomack.com/api/music/url/album/flytunezcom/tha-tour-part-2-mixtape/2"))
            return FetchResult{kAudiomackAlbumApi2, req.url};
        if (starts_with(req.url, "https://api.infowarsmedia.com/graphql"))
            return FetchResult{kBannedGraphql, req.url};
        if (starts_with(req.url, "https://store.externulls.com/facts/file/"))
            return FetchResult{kBeegApi, req.url};
        if (starts_with(req.url, "https://api.bitchute.com/api/beta/video/media"))
            return FetchResult{kBitchuteMediaApi, req.url};
        if (starts_with(req.url, "https://api.bitchute.com/api/beta/video"))
            return FetchResult{kBitchuteVideoApi, req.url};
        if (starts_with(req.url, "https://api.bitchute.com/api/beta/channel"))
            return FetchResult{kBitchuteChannelApi, req.url};
        if (starts_with(req.url, "https://old.bitchute.com/channel/bitchute/extend/")) {
            if (req.data && req.data->find("offset=25") != std::string::npos)
                return FetchResult{kBitchuteExtendP1, req.url};
            return FetchResult{kBitchuteExtendP0, req.url};
        }
        if (starts_with(req.url, "https://video.arnes.si/api/public/video/"))
            return FetchResult{kArnesApi, req.url};
        if (starts_with(req.url, "https://us.bbcollab.com/collab/api/csa/recordings/0a633b6a88824deb8c918f470b22b256/data/secure"))
            return std::nullopt;  // secure endpoint fails -> fallback
        if (starts_with(req.url, "https://us.bbcollab.com/collab/api/csa/recordings/0a633b6a88824deb8c918f470b22b256/data"))
            return FetchResult{kBbcDataApi, req.url};
        if (starts_with(req.url, "https://us.bbcollab.com/collab/api/csa/recordings/0a633b6a88824deb8c918f470b22b256"))
            return FetchResult{kBbcExtraApi, req.url};
        if (req.url == "https://cdn.example.com/alura.m3u8")
            return FetchResult{kAluraMaster, req.url};
        if (req.url == "https://cdn.example.com/arc.m3u8")
            return FetchResult{kArcMaster, req.url};
        if (starts_with(req.url, "https://video-api-cdn.adn.arcpublishing.com/"))
            return FetchResult{kArcApi, req.url};
        if (req.url == "https://music.apple.com/assets/index~abc123def456.js")
            return FetchResult{apple_js, req.url};
        if (req.url == "http://uvp.apa.at/player/293f6d17-692a-44e3-9fd5-7b178f3a1029")
            return FetchResult{apa_jw ? kApaJwPage : kApaPage, req.url};
        if (req.url == bbc_launch_url)
            return FetchResult{"", "https://us-lti.bbcollab.com/collab/ui/session/playback/load/0a633b6a88824deb8c918f470b22b256"};
        std::string url = req.url;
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
        if (url.find(".m3u8") != std::string::npos) return FetchResult{kM3u8Media, url};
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

static std::string bbc_launch_url() {
    return "https://us.bbcollab.com/launch/" +
           make_jwt("{\"alg\":\"HS256\"}",
                    "{\"resourceAccessTicket\": {\"resourceId\": "
                    "\"0a633b6a88824deb8c918f470b22b256\"}}");
}

int main() {
    auto ctx = ctx_for();
    // abcnews_video (AMP feed).
    {
        auto info = extract_url(
            "http://abcnews.go.com/ThisWeek/video/week-exclusive-irans-foreign-minister-zarif-20411932",
            ctx);
        CHECK_EQ(info.get_string("id"), "20411932");
        CHECK_EQ(info.get_string("display_id"), "week-exclusive-irans-foreign-minister-zarif");
        CHECK_EQ(info.get_string("title"), "ABC Title");
        CHECK_EQ(info.get_string("description"), "ABC description");
        CHECK_EQ(info_num(info, "duration"), 180);
        CHECK_EQ(info_num(info, "timestamp"), 1380457800);
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hls");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/abc.m3u8");
        const Value* thumbs = info.find("thumbnails");
        CHECK(thumbs != nullptr && thumbs->as_array().size() == 1);
        CHECK_EQ(thumbs->as_array()[0].get_string("url"), "https://cdn.example.com/abc.jpg");
        CHECK_EQ(info_num(thumbs->as_array()[0], "width"), 640);
        CHECK_EQ(info_num(thumbs->as_array()[0], "height"), 360);
    }
    // abcnews (story playlist).
    {
        auto info = extract_url(
            "https://abcnews.go.com/Entertainment/peter-billingsley-child-actor-christmas-story-hollywood-power/story?id=51286501",
            ctx);
        CHECK_EQ(info.get_string("_type"), "playlist");
        CHECK_EQ(info.get_string("id"), "51286501");
        CHECK_EQ(info.get_string("title"), "Story Headline");
        CHECK_EQ(info.get_string("description"), "Story subhead");
        CHECK_EQ(entry_count(info), 3u);
        CHECK_EQ(entry(info, 0).get_string("ie_key"), "AbcNewsVideo");
        CHECK_EQ(entry(info, 0).get_string("id"), "38897857");
        CHECK_EQ(entry(info, 0).get_string("title"), "Featured Name");
        CHECK_EQ(entry(info, 0).get_string("url"), "http://abcnews.go.com/video/embed?id=38897857");
        CHECK_EQ(info_num(entry(info, 0), "duration"), 180);
        CHECK_EQ(info_num(entry(info, 0), "timestamp"), 1462449600);
        CHECK_EQ(entry(info, 1).get_string("thumbnail"), "https://cdn.example.com/inline.jpg");
        CHECK_EQ(entry(info, 1).get_string("description"), "Inline desc");
        CHECK_EQ(entry(info, 2).get_string("url"), "https://www.youtube.com/embed/xyz123");
        CHECK(info_is_null(entry(info, 2), "ie_key"));
    }
    // abcotvs.
    {
        auto info = extract_url(
            "http://abc7news.com/entertainment/east-bay-museum-celebrates-vintage-synthesizers/472581/",
            ctx);
        CHECK_EQ(info.get_string("id"), "472548");
        CHECK_EQ(info.get_string("display_id"), "east-bay-museum-celebrates-vintage-synthesizers");
        CHECK_EQ(info.get_string("title"), "East Bay museum celebrates synthesized music");
        CHECK_EQ(info.get_string("description"), "ABCOTVS description here");
        CHECK_EQ(info_num(info, "timestamp"), 1421118520);
        CHECK_EQ(info_num(info, "duration"), 120);
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/abc7.jpg");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hls");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/abc7.m3u8");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "https");
        CHECK_EQ(info_num(fmt(info, 1), "abr"), 128);
        CHECK_EQ(info_num(fmt(info, 1), "height"), 360);
        CHECK_EQ(info_num(fmt(info, 1), "width"), 640);
    }
    // abcotvs_clips (empty m3u8 format_id).
    {
        auto info = extract_url("https://clips.abcotvs.com/kabc/video/214814", ctx);
        CHECK_EQ(info.get_string("id"), "214814");
        CHECK_EQ(info.get_string("title"), "SpaceX launch pad explosion destroys rocket, satellite");
        CHECK_EQ(info_num(info, "duration"), 300);
        CHECK_EQ(info_num(info, "timestamp"), 1472756695);
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/clips.m3u8");
    }
    // adobetv.
    {
        auto info = extract_url("https://video.tv.adobe.com/v/2456", ctx);
        CHECK_EQ(info.get_string("id"), "2456");
        CHECK_EQ(info.get_string("title"), "New experience with Acrobat DC");
        CHECK_EQ(info.get_string("description"), "New experience with Acrobat DC");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/adobe.jpg");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "mp4-720p");
        CHECK_NEAR(info_num(fmt(info, 0), "duration"), 248.522, 0.001);
        CHECK_EQ(info_num(fmt(info, 0), "filesize"), 12345000);
        CHECK_EQ(info_num(fmt(info, 0), "height"), 720);
        CHECK_EQ(info_num(fmt(info, 0), "tbr"), 1000);
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "hls-hls");
        CHECK_EQ(info_num(fmt(info, 1), "filesize"), 0);
        CHECK_EQ(subs_count(info, "en"), 1u);
        CHECK_EQ(subs_lang(info, "en")->as_array()[0].get_string("ext"), "vtt");
        CHECK_EQ(subs_lang(info, "en")->as_array()[0].get_string("url"),
                 "https://cdn.example.com/adobe-en.vtt");
    }
    // aeonco (smuggled Vimeo URL).
    {
        auto info = extract_url(
            "https://aeon.co/videos/raw-solar-storm-footage-is-the-punk-rock-antidote-to-sleek-james-webb-imagery",
            ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("url"),
                 "https://player.vimeo.com/video/1284717#__youtubedl_smuggle=%7B%22referer%22%3A+%22https%3A%2F%2Faeon.co%2F%22%7D");
    }
    // agalega (JWT token flow).
    {
        auto info = extract_url("https://www.agalega.gal/videos/288664-lr-ninguencheconta", ctx);
        CHECK_EQ(info.get_string("id"), "288664");
        CHECK_EQ(info.get_string("title"), "Roberto e Angel Martin");
        CHECK_EQ(info.get_string("description"), "Agalega description here");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/ag.jpg");
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hls");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/ag.m3u8");
    }
    // aljazeera (GraphQL -> Brightcove).
    {
        auto info = extract_url(
            "https://balkans.aljazeera.net/videos/2021/11/6/pojedini-domovi-u-sarajevu-jos-pod-vodom-mjestanima-se-dostavlja-hrana",
            ctx);
        CHECK_EQ(info.get_string("_type"), "url_transparent");
        CHECK_EQ(info.get_string("ie_key"), "BrightcoveNew");
        CHECK_EQ(info.get_string("url"),
                 "https://players.brightcove.net/911432371001/csvTfAlKW_default/index.html?videoId=6280641530001");
    }
    // aljazeera fallback (GraphQL null -> webpage iframe).
    {
        auto info = extract_url("https://www.aljazeera.com/videos/2021/11/6/fallback-video", ctx);
        CHECK_EQ(info.get_string("_type"), "url_transparent");
        CHECK_EQ(info.get_string("ie_key"), "BrightcoveNew");
        CHECK_EQ(info.get_string("url"),
                 "https://players.brightcove.net/12345/abc_default/index.html?videoId=999");
    }
    // allocine (data-model branch).
    {
        auto info = extract_url(
            "http://www.allocine.fr/article/fichearticle_gen_carticle=18635087.html", ctx);
        CHECK_EQ(info.get_string("id"), "19546517");
        CHECK_EQ(info.get_string("display_id"), "18635087");
        CHECK_EQ(info.get_string("title"), "Allocine Title");
        CHECK_EQ(info_num(info, "duration"), 39);
        CHECK_EQ(info_num(info, "view_count"), 123);
        CHECK_EQ(info_num(info, "timestamp"), 1404302400);
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "ld.mp4");
        CHECK_EQ(info_num(fmt(info, 0), "quality"), -1);
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "hd.mp4");
    }
    // allocine (ws API branch).
    {
        auto info = extract_url(
            "http://www.allocine.fr/video/player_gen_cmedia=19540403&cfilm=222257.html", ctx);
        CHECK_EQ(info.get_string("id"), "19540403");
        CHECK_EQ(info.get_string("title"), "Allocine API Title");
        CHECK(info_is_null(info, "duration"));
        CHECK(info_is_null(info, "timestamp"));
        CHECK(info_is_null(info, "view_count"));
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "ld");
        CHECK_EQ(info_num(fmt(info, 0), "quality"), 0);
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "hd");
        CHECK_EQ(info_num(fmt(info, 1), "quality"), 2);
    }
    // altcensored (url_transparent to ArchiveOrg).
    {
        auto info = extract_url("https://www.altcensored.com/watch?v=k0srjLSkga8", ctx);
        CHECK_EQ(info.get_string("_type"), "url_transparent");
        CHECK_EQ(info.get_string("ie_key"), "ArchiveOrg");
        CHECK_EQ(info.get_string("url"), "https://archive.org/details/youtube-k0srjLSkga8");
        CHECK_EQ(info_num(info, "view_count"), 1234);
        CHECK_EQ(arr_str(info, "categories", 0), "News & Politics");
    }
    // altcensored_channel (2 pages, dedup -> 3 entries).
    {
        auto info = extract_url("https://www.altcensored.com/channel/UCFPTO55xxHqFqkzRZHu4kcw",
                                ctx);
        CHECK_EQ(info.get_string("_type"), "playlist");
        CHECK_EQ(info.get_string("id"), "UCFPTO55xxHqFqkzRZHu4kcw");
        CHECK_EQ(info.get_string("title"), "Virginie Vota");
        CHECK_EQ(entry_count(info), 3u);
        CHECK_EQ(entry(info, 0).get_string("url"), "https://www.altcensored.com/watch?v=aaa111");
        CHECK_EQ(entry(info, 1).get_string("url"), "https://www.altcensored.com/watch?v=bbb222");
        CHECK_EQ(entry(info, 2).get_string("url"), "https://www.altcensored.com/watch?v=ccc333");
    }
    // alura.
    {
        auto info = extract_url(
            "https://cursos.alura.com.br/course/clojure-mutabilidade-com-atoms-e-refs/task/60095",
            ctx);
        CHECK_EQ(info.get_string("id"), "60095");
        CHECK_EQ(info.get_string("title"), "Referências, ref-set e alter");
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hls-2500");
        CHECK_EQ(info_num(fmt(info, 0), "height"), 720);
        CHECK_EQ(info_num(fmt(info, 0), "width"), 1280);
        CHECK_NEAR(info_num(fmt(info, 0), "tbr"), 2500.0, 0.001);
    }
    // alura_course.
    {
        auto info = extract_url(
            "https://cursos.alura.com.br/course/clojure-mutabilidade-com-atoms-e-refs", ctx);
        CHECK_EQ(info.get_string("_type"), "playlist");
        CHECK_EQ(info.get_string("id"), "clojure-mutabilidade-com-atoms-e-refs");
        CHECK_EQ(info.get_string("title"), "Course Title Here");
        CHECK_EQ(entry_count(info), 1u);
        CHECK_EQ(entry(info, 0).get_string("_type"), "url_transparent");
        CHECK_EQ(entry(info, 0).get_string("ie_key"), "AluraCourse");
        CHECK_EQ(entry(info, 0).get_string("id"), "clojure-mutabilidade-com-atoms-e-refs");
        CHECK_EQ(entry(info, 0).get_string("chapter"), "Chapter One");
        CHECK_EQ(info_num(entry(info, 0), "chapter_number"), 1);
    }
    // amadeustv (formats empty by traverse semantics).
    {
        auto info = extract_url("http://www.amadeus.tv/library/65091a87ff85af59d9fc54c3", ctx);
        CHECK_EQ(info.get_string("id"), "5576678021301411311");
        CHECK_EQ(info.get_string("display_id"), "65091a87ff85af59d9fc54c3");
        CHECK_EQ(info.get_string("title"), "Amadeus Title");
        CHECK_EQ(info.get_string("description"), "Amadeus desc");
        CHECK_NEAR(info_num(info, "duration"), 1264.8, 0.001);
        CHECK_EQ(info_num(info, "timestamp"), 1695009600);
        CHECK_EQ(info_num(info, "view_count"), 42);
        CHECK_EQ(fmt_count(info), 0u);
    }
    // amara (url_transparent to Youtube).
    {
        auto info = extract_url(
            "https://amara.org/en/videos/jVx79ZKGK1ky/info/why-jury-trials-are-becoming-less-common/?tab=video",
            ctx);
        CHECK_EQ(info.get_string("_type"), "url_transparent");
        CHECK_EQ(info.get_string("ie_key"), "Youtube");
        CHECK_EQ(info.get_string("id"), "jVx79ZKGK1ky");
        CHECK_EQ(info.get_string("title"), "Why jury trials are becoming less common");
        CHECK_EQ(info_num(info, "duration"), 300);
        CHECK_EQ(info_num(info, "timestamp"), 1471089600);
        CHECK_EQ(subs_count(info, "en"), 3u);
        CHECK_EQ(subs_lang(info, "en")->as_array()[0].get_string("ext"), "json");
        CHECK_EQ(subs_lang(info, "en")->as_array()[2].get_string("ext"), "vtt");
        CHECK_EQ(subs_lang(info, "en")->as_array()[2].get_string("url"),
                 "https://amara.org/api/videos/jVx79ZKGK1ky/languages/en/subtitles/?format=vtt");
    }
    // aol.
    {
        auto info = extract_url(
            "https://www.aol.com/video/view/u-s--official-warns-of-largest-ever-irs-phone-scam/518167793/",
            ctx);
        CHECK_EQ(info.get_string("id"), "518167793");
        CHECK_EQ(info.get_string("title"), "AOL Title");
        CHECK_EQ(info_num(info, "duration"), 300);
        CHECK_EQ(info_num(info, "timestamp"), 1395405060);
        CHECK_EQ(info_num(info, "view_count"), 1234);
        CHECK_EQ(info.get_string("uploader"), "Newsy Studio");
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hls");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "360p");
        CHECK_EQ(info_num(fmt(info, 1), "width"), 640);
        CHECK_EQ(info_num(fmt(info, 1), "height"), 360);
        CHECK(info_is_null(fmt(info, 1), "ext"));
        CHECK_EQ(fmt(info, 2).get_string("format_id"), "hls");
    }
    // apa.
    {
        auto info = extract_url("http://uvp.apa.at/embed/293f6d17-692a-44e3-9fd5-7b178f3a1029",
                                ctx);
        CHECK_EQ(info.get_string("id"), "293f6d17-692a-44e3-9fd5-7b178f3a1029");
        CHECK_EQ(info.get_string("title"), "APA Title");
        CHECK_EQ(info.get_string("description"), "APA description here");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/apa.jpg");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hls");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "progressive");
        CHECK_EQ(info_num(fmt(info, 1), "height"), 720);
    }
    // apa_jw.
    {
        auto ctx_jw = ctx_for(true);
        auto info = extract_url("http://uvp.apa.at/embed/293f6d17-692a-44e3-9fd5-7b178f3a1029",
                                ctx_jw);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("ie_key"), "JWPlatform");
        CHECK_EQ(info.get_string("id"), "293f6d17-692a-44e3-9fd5-7b178f3a1029");
        CHECK_EQ(info.get_string("url"), "jwplatform:abcd1234");
    }
    // aparat.
    {
        auto info = extract_url("http://www.aparat.com/v/wP8On", ctx);
        CHECK_EQ(info.get_string("id"), "wP8On");
        CHECK_EQ(info.get_string("title"), "Aparat Title");
        CHECK_EQ(info.get_string("description"), "Aparat description here");
        CHECK_EQ(info_num(info, "duration"), 231);
        CHECK_EQ(info_num(info, "timestamp"), 1387368000);
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/aparat.jpg");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "http-720p");
        CHECK_EQ(info_num(fmt(info, 0), "height"), 720);
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "hls");
    }
    // appleconnect.
    {
        auto info = extract_url("https://music.apple.com/us/post/1018290019", ctx);
        CHECK_EQ(info.get_string("id"), "1018290019");
        CHECK_EQ(info.get_string("title"), "Energy");
        CHECK_NEAR(info_num(info, "duration"), 177.911, 0.001);
        CHECK_EQ(info.get_string("upload_date"), "20150710");
        CHECK_EQ(info.get_string("uploader"), "Drake");
        CHECK_EQ(info.get_string("webpage_url"), "https://music.apple.com/us/post/1018290019");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/apple.jpg");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "sdVideo");
        CHECK_EQ(info_num(fmt(info, 0), "height"), 480);
        CHECK_EQ(info_num(fmt(info, 0), "quality"), 1);
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "720pHdVideo");
        CHECK_EQ(info_num(fmt(info, 1), "height"), 720);
        CHECK_EQ(info_num(fmt(info, 1), "quality"), 4);
    }
    // applepodcasts (webpage path).
    {
        auto info = extract_url(
            "https://podcasts.apple.com/us/podcast/urbana-podcast-724-by-david-penn/id1531349107?i=1000748574256",
            ctx);
        CHECK_EQ(info.get_string("id"), "1000748574256");
        CHECK_EQ(info.get_string("title"), "URBANA PODCAST 724 BY DAVID PENN");
        CHECK_EQ(info.get_string("description"), "Podcast description here");
        CHECK_EQ(info_num(info, "duration"), 3602);
        CHECK_EQ(info_num(info, "episode_number"), 724);
        CHECK_EQ(info.get_string("series"), "Urbana Radio Show");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/pod-thumb.jpg");
        CHECK_EQ(info_num(info, "timestamp"), 1770379200);
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/podcast.m4a");
        CHECK_EQ(info.get_string("vcodec"), "none");
    }
    // arcpublishing.
    {
        auto info = extract_url("arcpublishing:adn:8c99cb6e-b29c-4bc9-9173-7bf9979225ab", ctx);
        CHECK_EQ(info.get_string("id"), "8c99cb6e-b29c-4bc9-9173-7bf9979225ab");
        CHECK_EQ(info.get_string("title"), "Arc Title");
        CHECK_EQ(info.get_string("description"), "Arc description here");
        CHECK_EQ(info_num(info, "duration"), 2016);
        CHECK_EQ(info_num(info, "timestamp"), 1752840000);
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/arc.jpg");
        CHECK(info.find("is_live") != nullptr && info.find("is_live")->is_bool() &&
              !info.find("is_live")->as_bool());
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hls-2500");
        CHECK_EQ(info_num(fmt(info, 0), "vbr"), 2500);
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "mp4-2500");
        CHECK_EQ(info_num(fmt(info, 1), "vbr"), 2500);
        CHECK_EQ(info_num(fmt(info, 1), "filesize"), 123456);
        CHECK_EQ(info_num(fmt(info, 1), "quality"), -10);
        CHECK_EQ(subs_count(info, "en"), 1u);
        CHECK_EQ(subs_lang(info, "en")->as_array()[0].get_string("url"),
                 "https://cdn.example.com/arc-en.vtt");
    }
    // arnes.
    {
        auto info = extract_url("https://video.arnes.si/watch/a1qrWTOQfVoU?t=10", ctx);
        CHECK_EQ(info.get_string("id"), "a1qrWTOQfVoU");
        CHECK_EQ(info.get_string("title"), "Arnes Title");
        CHECK_NEAR(info_num(info, "duration"), 596.75, 0.001);
        CHECK_EQ(info_num(info, "timestamp"), 1585051200);
        CHECK_EQ(info.get_string("thumbnail"), "https://video.arnes.si/thumb.jpg");
        CHECK_EQ(info.get_string("creator"), "Polona Oblak");
        CHECK_EQ(info.get_string("channel"), "Polona Oblak");
        CHECK_EQ(info.get_string("channel_id"), "q6pc04hw24cj");
        CHECK_EQ(info.get_string("channel_url"), "https://video.arnes.si/?channel=q6pc04hw24cj");
        CHECK_EQ(info.get_string("license"), "PRIVATE");
        CHECK_EQ(arr_str(info, "tags", 0), "linearna_algebra");
        CHECK_EQ(info_num(info, "view_count"), 100);
        CHECK_EQ(info_num(info, "start_time"), 10);
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "MP4");
        CHECK_EQ(fmt(info, 0).get_string("format_note"), "MP4");
        CHECK_EQ(info_num(fmt(info, 0), "width"), 1280);
        CHECK_EQ(info_num(fmt(info, 0), "height"), 720);
    }
    // asobistage.
    {
        auto info = extract_url(
            "https://asobistage.asobistore.jp/event/315passionhour_2022summer/archive/frame",
            ctx);
        CHECK_EQ(info.get_string("_type"), "playlist");
        CHECK_EQ(info.get_string("id"), "315passionhour_2022summer/archive/frame");
        CHECK_EQ(info.get_string("title"), "315 Event Title");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/asobi.jpg");
        CHECK_EQ(entry_count(info), 1u);
        CHECK_EQ(entry(info, 0).get_string("id"), "12345");
        CHECK_EQ(entry(info, 0).get_string("title"), "315passion_FRAME_only");
        CHECK(entry(info, 0).find("is_live") != nullptr &&
              entry(info, 0).find("is_live")->is_bool() &&
              !entry(info, 0).find("is_live")->as_bool());
        CHECK_EQ(entry(info, 0).get_string("thumbnail"), "https://cdn.example.com/asobi-ch.jpg");
        const Value* eformats = entry(info, 0).find("formats");
        CHECK(eformats != nullptr && eformats->as_array().size() == 1);
        CHECK_EQ(eformats->as_array()[0].get_string("url"), "https://cdn.example.com/asobi.m3u8");
    }
    // atresplayer.
    {
        auto info = extract_url(
            "https://www.atresplayer.com/lasexta/programas/el-objetivo/clips/mbappe-describe-como-entrenador-a-carlo-ancelotti-sabe-cuando-tiene-que-ser-padre-jefe-amigo-entrenador_67f2dfb2fb6ab0e4c7203849/",
            ctx);
        CHECK_EQ(info.get_string("id"), "67f2dfb2fb6ab0e4c7203849");
        CHECK_EQ(info.get_string("display_id"),
                 "mbappe-describe-como-entrenador-a-carlo-ancelotti-sabe-cuando-tiene-que-ser-padre-jefe-amigo-entrenador");
        CHECK_EQ(info.get_string("title"), "Meta Title");
        CHECK_EQ(info.get_string("description"), "Meta description here");
        CHECK_EQ(info_num(info, "duration"), 31);
        CHECK_EQ(info.get_string("channel"), "laSexta");
        CHECK_EQ(info.get_string("series"), "El Objetivo");
        CHECK_EQ(info.get_string("season"), "Temporada 12");
        CHECK_EQ(info_num(info, "season_number"), 12);
        CHECK_EQ(info_num(info, "episode_number"), 5);
        CHECK_EQ(info_num(info, "timestamp"), 1743970079);
        CHECK_EQ(arr_str(info, "tags", 0), "Tag1");
        CHECK_EQ(arr_str(info, "tags", 1), "Tag2");
        CHECK_EQ(info.get_string("thumbnail"),
                 "https://cdn.example.com/atres-poster-1920x1080.jpg");
        CHECK(info_is_null(info, "age_limit"));
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hls");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "dash-v720");
        CHECK_EQ(info_num(fmt(info, 1), "height"), 720);
        CHECK_EQ(fmt(info, 2).get_string("format_id"), "dash-v360");
        CHECK_EQ(info_num(fmt(info, 2), "height"), 360);
    }
    // audimedia.
    {
        auto info = extract_url(
            "https://www.audi-mediacenter.com/en/audimediatv/60-seconds-of-audi-sport-104-2015-wec-bahrain-rookie-test-1467",
            ctx);
        CHECK_EQ(info.get_string("id"), "1565");
        CHECK_EQ(info.get_string("title"), "60 Seconds of Audi Sport");
        CHECK_EQ(info.get_string("description"), "Audi description here");
        CHECK_EQ(info_num(info, "timestamp"), 1448366400);
        CHECK_EQ(info_num(info, "duration"), 74022);
        CHECK_EQ(info_num(info, "view_count"), 100);
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/audi.jpg");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hls");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "http-720");
        CHECK_EQ(info_num(fmt(info, 1), "width"), 1280);
        CHECK_EQ(info_num(fmt(info, 1), "height"), 720);
        CHECK_EQ(info_num(fmt(info, 1), "abr"), 128);
        CHECK_EQ(info_num(fmt(info, 1), "vbr"), 1000);
    }
    // audiomack.
    {
        auto info = extract_url("http://www.audiomack.com/song/roosh-williams/extraordinary",
                                ctx);
        CHECK_EQ(info.get_string("id"), "310086");
        CHECK_EQ(info.get_string("title"), "Extraordinary");
        CHECK_EQ(info.get_string("uploader"), "Roosh Williams");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/audiomack.mp3");
    }
    // audiomack_album.
    {
        auto info = extract_url("http://www.audiomack.com/album/flytunezcom/tha-tour-part-2-mixtape",
                                ctx);
        CHECK_EQ(info.get_string("_type"), "playlist");
        CHECK_EQ(info.get_string("id"), "812251");
        CHECK_EQ(info.get_string("title"), "Tha Tour: Part 2");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry(info, 0).get_string("id"), "812251");
        CHECK_EQ(entry(info, 0).get_string("title"), "Song One");
        CHECK_EQ(entry(info, 0).get_string("uploader"), "Artist1");
        CHECK_EQ(entry(info, 1).get_string("id"), "812252");
        CHECK_EQ(entry(info, 1).get_string("title"), "Song Two");
    }
    // bannedvideo.
    {
        auto info = extract_url("https://banned.video/watch?id=5e7a859644e02200c6ef5f11", ctx);
        CHECK_EQ(info.get_string("id"), "5e7a859644e02200c6ef5f11");
        CHECK_EQ(info.get_string("title"), "Test Title");
        CHECK_EQ(info.get_string("description"), "Banned description here");
        CHECK_NEAR(info_num(info, "duration"), 300.5, 0.001);
        CHECK_EQ(info_num(info, "timestamp"), 1585051200);
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/banned.jpg");
        CHECK_EQ(info.get_string("channel"), "Channel One");
        CHECK_EQ(info.get_string("channel_id"), "ch1");
        CHECK_EQ(info_num(info, "view_count"), 100);
        CHECK_EQ(arr_str(info, "tags", 0), "tag1");
        CHECK(info_is_null(info, "availability"));
        CHECK(info.find("is_live") != nullptr && info.find("is_live")->is_bool() &&
              !info.find("is_live")->as_bool());
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "direct");
        CHECK_EQ(info_num(fmt(info, 0), "quality"), 1);
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "hls");
        const Value* comments = info.find("comments");
        CHECK(comments != nullptr && comments->as_array().size() == 1);
        CHECK_EQ(comments->as_array()[0].get_string("id"), "c1");
        CHECK_EQ(comments->as_array()[0].get_string("author"), "user1");
        CHECK_EQ(comments->as_array()[0].get_string("author_id"), "u1");
        CHECK_EQ(comments->as_array()[0].get_string("text"), "Great video");
        CHECK_EQ(info_num(comments->as_array()[0], "timestamp"), 1585137600);
        CHECK_EQ(info_num(comments->as_array()[0], "like_count"), 5);
        CHECK_EQ(comments->as_array()[0].get_string("parent"), "root");
    }
    // beatport.
    {
        auto info = extract_url("https://beatport.com/track/synesthesia-original-mix/5379371",
                                ctx);
        CHECK_EQ(info.get_string("id"), "5379371");
        CHECK_EQ(info.get_string("display_id"), "synesthesia-original-mix");
        CHECK_EQ(info.get_string("title"), "Froxic - Synesthesia (Original Mix)");
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt(info, 0).get_string("ext"), "mp4");
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "mp4");
        CHECK_EQ(info_num(fmt(info, 0), "abr"), 96);
        CHECK_EQ(fmt(info, 0).get_string("acodec"), "aac");
        CHECK_EQ(info_num(fmt(info, 0), "asr"), 44100);
        CHECK_EQ(fmt(info, 0).get_string("vcodec"), "none");
        const Value* thumbs = info.find("thumbnails");
        CHECK(thumbs != nullptr && thumbs->as_array().size() == 1);
        CHECK_EQ(thumbs->as_array()[0].get_string("id"), "small");
        CHECK_EQ(thumbs->as_array()[0].get_string("url"),
                 "https://cdn.example.com/beatport-small.jpg");
        CHECK_EQ(info_num(thumbs->as_array()[0], "height"), 100);
        CHECK_EQ(info_num(thumbs->as_array()[0], "width"), 100);
    }
    // beeg.
    {
        auto info = extract_url("https://beeg.com/-0983946056129650", ctx);
        CHECK_EQ(info.get_string("id"), "0983946056129650");
        CHECK_EQ(info.get_string("display_id"), "2540839");
        CHECK_EQ(info.get_string("title"), "Beeg Title");
        CHECK_EQ(info.get_string("description"), "Beeg description here");
        CHECK_EQ(info_num(info, "duration"), 927);
        CHECK_EQ(info_num(info, "timestamp"), 1643630400);
        CHECK_EQ(arr_str(info, "tags", 0), "tag1");
        CHECK_EQ(arr_str(info, "tags", 1), "tag2");
        CHECK_EQ(info_num(info, "age_limit"), 18);
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "720");
        CHECK_EQ(info_num(fmt(info, 0), "height"), 720);
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://video.beeg.com/beeg720.m3u8");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "360");
        CHECK_EQ(info_num(fmt(info, 1), "height"), 360);
    }
    // biobio (url_transparent, proto-relative URL kept as-is).
    {
        auto info = extract_url(
            "http://tv.biobiochile.cl/notas/2015/10/21/sobre-camaras-y-camarillas-parlamentarias.shtml",
            ctx);
        CHECK_EQ(info.get_string("_type"), "url_transparent");
        CHECK_EQ(info.get_string("id"), "sobre-camaras-y-camarillas-parlamentarias");
        CHECK_EQ(info.get_string("url"), "//rudo.video/vod/abc123XYZ");
        CHECK_EQ(info.get_string("title"), "Sobre Cámaras y camarillas parlamentarias");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/biobio.jpg");
        CHECK_EQ(info.get_string("uploader"), "Fernando Atria");
    }
    // bitchute.
    {
        auto info = extract_url("https://www.bitchute.com/video/UGlrF9o9b-Q/", ctx);
        CHECK_EQ(info.get_string("id"), "UGlrF9o9b-Q");
        CHECK_EQ(info.get_string("title"), "BitChute Title");
        CHECK_EQ(info.get_string("description"), "BitChute description here");
        CHECK_EQ(info_num(info, "duration"), 16);
        CHECK_EQ(info_num(info, "timestamp"), 1483444800);
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/bc.jpg");
        CHECK_EQ(info.get_string("channel"), "BitChute");
        CHECK_EQ(info.get_string("channel_id"), "1VBwRfyNcKdX");
        CHECK_EQ(info.get_string("channel_url"), "https://www.bitchute.com/channel/bitchute/");
        CHECK_EQ(info.get_string("uploader"), "BitChute");
        CHECK_EQ(info.get_string("uploader_id"), "I5NgtHZn9vPj");
        CHECK_EQ(info.get_string("uploader_url"), "https://www.bitchute.com/profile/I5NgtHZn9vPj/");
        CHECK_EQ(info_num(info, "view_count"), 100);
        CHECK_EQ(arr_str(info, "tags", 0), "bitchute");
        CHECK(info.find("is_live") != nullptr && info.find("is_live")->is_bool() &&
              !info.find("is_live")->as_bool());
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/bitchute.mp4");
    }
    // bitchute_channel (eager pages: 2 videos, then success=false stops).
    {
        auto info = extract_url("https://www.bitchute.com/channel/bitchute/", ctx);
        CHECK_EQ(info.get_string("_type"), "playlist");
        CHECK_EQ(info.get_string("id"), "bitchute");
        CHECK_EQ(info.get_string("title"), "BitChute - Channel Title");
        CHECK_EQ(info.get_string("description"), "Channel description here");
        CHECK_EQ(info_num(info, "playlist_count"), 2);
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry(info, 0).get_string("ie_key"), "BitChute");
        CHECK_EQ(entry(info, 0).get_string("id"), "VID1");
        CHECK_EQ(entry(info, 0).get_string("url"), "https://www.bitchute.com/video/VID1");
        CHECK_EQ(entry(info, 0).get_string("title"), "Video One");
        CHECK_EQ(entry(info, 0).get_string("description"), "Desc One");
        CHECK_EQ(info_num(entry(info, 0), "duration"), 83);
        CHECK_EQ(info_num(entry(info, 0), "view_count"), 1234);
        CHECK_EQ(entry(info, 1).get_string("id"), "VID2");
        CHECK_EQ(info_num(entry(info, 1), "duration"), 154);
        CHECK_EQ(info_num(entry(info, 1), "view_count"), 5678);
    }
    // blackboard (secure endpoint fails -> fallback, no filesize).
    {
        auto info = extract_url(
            "https://us-lti.bbcollab.com/collab/ui/session/playback/load/0a633b6a88824deb8c918f470b22b256",
            ctx);
        CHECK_EQ(info.get_string("id"), "0a633b6a88824deb8c918f470b22b256");
        CHECK_EQ(info.get_string("title"),
                 "HESI A2 Information Session - Thursday, May 6, 2021 - recording_1");
        CHECK_EQ(info_num(info, "duration"), 1896);
        CHECK_EQ(info_num(info, "timestamp"), 1620302400);
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/bbc.mp4");
        CHECK_EQ(fmt(info, 0).get_string("ext"), "mp4");
        CHECK_NEAR(info_num(fmt(info, 0), "aspect_ratio"), 1.78, 0.001);
        CHECK(info_is_null(fmt(info, 0), "filesize"));
        CHECK_EQ(subs_count(info, "en"), 1u);
        CHECK_EQ(subs_lang(info, "en")->as_array()[0].get_string("name"), "English");
        CHECK_EQ(subs_lang(info, "en")->as_array()[0].get_string("url"),
                 "https://cdn.example.com/bbc-en.vtt");
        CHECK_EQ(subs_count(info, "live_chat"), 1u);
        CHECK_EQ(subs_lang(info, "live_chat")->as_array()[0].get_string("url"),
                 "https://cdn.example.com/bbc-chat.vtt");
    }
    // blackboard_launch (JWT -> redirect url_result).
    {
        auto info = extract_url(bbc_launch_url(), ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("ie_key"), "BlackboardCollaborate");
        CHECK_EQ(info.get_string("id"), "0a633b6a88824deb8c918f470b22b256");
        CHECK_EQ(info.get_string("url"),
                 "https://us-lti.bbcollab.com/collab/ui/session/playback/load/0a633b6a88824deb8c918f470b22b256");
    }
    return test_finish("test_extractors_group10");
}
