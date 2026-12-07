// Tests for src/extractors_group8.cpp (32 site extractors, 34 classes).
// The fetcher serves canned pages, so no real site is contacted.
// Fixtures are minimal pages containing exactly what each Python
// _real_extract reads (see yt-dlp-src/yt_dlp/extractor/*.py); expected
// values are from cpp/scripts/oracle_group8.py.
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
static const std::map<std::string, std::string> kPages = {
    {"http://www.dhm.de/filmarchiv/die-filme/the-marshallplan-at-work-in-west-germany/",
     R"PAGE(<html><head><title> &raquo;MARSHALL PLAN AT WORK IN WESTERN GERMANY, THE</title></head><body>
<script>var x = {file: 'http://example.com/playlist.xspf'};</script>
<p><strong>Description:</strong>DHM description here</p>
<em>Length </em> : </strong>11:00
</body></html>)PAGE"},
    {"http://example.com/playlist.xspf",
     R"PAGE(<?xml version="1.0" encoding="UTF-8"?>
<playlist version="1" xmlns="http://xspf.org/ns/0/">
<trackList>
<track><title>DHM Track Title</title><annotation>DHM annotation here</annotation>
<image>https://cdn.example.com/dhm.jpg</image><duration>660000</duration>
<location>https://cdn.example.com/dhm.flv</location></track>
</trackList>
</playlist>)PAGE"},
    {"http://www.muenchen.tv/livestream/",
     R"PAGE(<html><head><title>münchen.tv-Livestream 2024-01-02 03:04</title>
<meta property="og:title" content="münchen.tv-Livestream 2024-01-02 03:04"/>
</head><body>
<script>
var player = {
playlist: [{"mediaid": "5334", "image": "https://cdn.example.com/mtv.jpg", "sources": [{"file": "https://cdn.example.com/mtv.m3u8", "label": "720"}, {"file": "https://cdn.example.com/mtv.smil", "label": "360"}]}],
};
</script>
</body></html>)PAGE"},
    {"https://www.tf1info.fr/replay-lci/videos/video-24h-pujadas-du-vendredi-24-mai-6708-2300831.html",
     R"PAGE(<html><head></head><body><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"page": {"tms": {"videos": {"14113788": {"title": "24H Pujadas"}}}}}}}</script></body></html>)PAGE"},
    {"https://drtalks.com/videos/six-pillars-of-resilience-tools-for-managing-stress-and-flourishing/",
     R"PAGE(<html><head></head><body><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"data": {"video": {"title": "Six Pillars of Resilience: Tools for Managing Stress and Flourishing", "videos": {"brightcoveVideoLink": "https://players.brightcove.net/6314452011001/default_default/index.html?videoId=6366193757112", "summury": "DrTalks description here"}, "featuredImage": {"node": {"sourceUrl": "https://drtalks.com/wp-content/uploads/2024/12/Episode-82-Eva-Selhub-DrTalks-Thumbs.jpg"}}}}}}}</script></body></html>)PAGE"},
    {"http://www.lcp.fr/emissions/277792-les-volontaires",
     R"PAGE(<html><head>
<meta property="og:title" content="Les volontaires"/>
<meta property="twitter:title" content="Les volontaires"/>
<meta name="description" content="LCP description here"/>
<meta name="twitter:description" content="LCP description here"/>
</head><body>
<iframe src="http://play.lcp.fr/embed/327336/131064/darkmatter/0"></iframe>
</body></html>)PAGE"},
    {"http://www.lcp.fr/emissions/277792-no-frame",
     R"PAGE(<html><head>
<meta property="og:title" content="No frame page"/>
</head><body>No iframe here</body></html>)PAGE"},
    {"https://www.telemundo.com/noticias/noticias-telemundo-en-la-noche/empleo/video/esta-aplicacion-gratuita-esta-ayudando-los-latinos-encontrar-trabajo-en-estados-unidos-tmvo9829325",
     R"PAGE(<html><head></head><body><h1 class="title">Esta aplicación gratuita está ayudando a los latinos a encontrar trabajo en Estados Unidos</h1>
<script id="__NEXT_DATA__" type="application/json">{"props": {"initialState": {"video": {"associatedPlaylists": [{"videos": [{"videoAssets": [{"publicUrl": "https://cdn.example.com/x/y/video/NBCU_Telemundo/tmvo9829325.m3u8"}], "datePublished": "Wed May 19 2021 00:00:00 GMT"}]}]}}}}</script></body></html>)PAGE"},
    {"http://www.freesound.org/people/miklovan/sounds/194503/",
     R"PAGE(<html><head>
<meta property="og:audio" content="https://cdn.example.com/194503-lq.mp3"/>
<meta property="og:audio:title" content="gulls in the city.wav"/>
<meta property="og:audio:artist" content="miklovan"/>
</head><body>
<div id="sound_description">the sounds of seagulls in the city</div>
<span class="duration">130233</span>
<span id="sound_date">15 July 2013</span>
<dl><dt>Channels</dt><dd>stereo</dd></dl>
<div class="tags"><a href="/browse/tags/gulls/">gulls</a><a href="/browse/tags/city/">city</a></div>
</body></html>)PAGE"},
    {"https://monster-siren.hypergryph.com/api/song/514562",
     R"PAGE({"code": 0, "data": {"name": "Flame Shadow", "artists": ["塞丟唱片-MSR"], "lyricUrl": "https://cdn.example.com/flame.lrc", "sourceUrl": "https://cdn.example.com/flame.wav", "albumCid": "123"}})PAGE"},
    {"https://monster-siren.hypergryph.com/api/album/123/detail",
     R"PAGE({"data": {"name": "Flame Shadow", "intro": "<p>Album intro here</p>", "coverUrl": "https://cdn.example.com/cover.jpg"}})PAGE"},
    {"http://www.sunporno.com/videos/807778",
     R"PAGE(<html><head><title>SunPorno video title - SunPorno</title>
<meta name="description" content="SunPorno description here"/>
<meta name="rating" content="RTA-5042-1996-1400-1577-RTA"/>
</head><body>
<video poster="https://cdn.example.com/sun.jpg"><source src="https://cdn.example.com/sun.mp4" type="video/mp4"/><source src="https://cdn.example.com/sun.flv" type="video/flv"/></video>
<span itemprop="duration">05:02</span>
<span class="views">12345</span>
<span><b>42</b> Comments</span>
</body></html>)PAGE"},
    {"http://scienceteachingtips.podomatic.com/entry/embed_params/2009-01-02T16_03_35-08_00?permalink=true&rtmp=0",
     R"PAGE({"downloadLink": "https://cdn.example.com/pod.mp3", "streamer": "rtmp://streamer.example.com/app", "mediaLocation": "pod.mp3", "podcast": "Science Teaching Tips", "title": "64.  When the Moon Hits Your Eye", "imageLocation": "https://cdn.example.com/pod.jpg", "length": 446000})PAGE"},
    {"http://hellporno.com/videos/dixie-is-posing-with-naked-ass-very-erotic/",
     R"PAGE(<html><head><title>Dixie is posing with naked ass very erotic - Hell Porno</title>
<meta name="keywords" content="dixie, erotic, posing"/>
<meta property="og:video:duration" content="240"/>
<meta property="og:video:release_date" content="2014-04-29T10:00:00Z"/>
<meta name="rating" content="RTA-5042-1996-1400-1577-RTA"/>
</head><body>
<video><source src="https://cdn.example.com/hell.mp4" type="video/mp4"/></video>
<script>var chs_object = "149116";</script>
<div class="desc_video_view_v2">HellPorno description here</div>
<span>Views 1234</span>
</body></html>)PAGE"},
    {"http://xxxymovies.com/videos/138669/ecstatic-orgasm-sofcore/",
     R"PAGE(<html><head>
<meta name="keywords" content="orgasm, sofcore"/>
<meta name="rating" content="RTA-5042-1996-1400-1577-RTA"/>
</head><body>
<script>var x = {video_url: 'https://cdn.example.com/xxxy.mp4', preview_url: 'https://cdn.example.com/xxxy.jpg'};</script>
<div class="block_header"><h1>Ecstatic Orgasm Sofcore</h1></div>
<span>Duration:</span> 15:31
<div class="video_views"> 54321 </div>
<span> Likes <b>(100)</b></span>
<span> Dislike <b>(5)</b></span>
</body></html>)PAGE"},
    {"https://massengeschmack.tv/play/fktv202",
     R"PAGE(<html><head></head><body>
<script>MEDIA = [{"src": "https://cdn.example.com/mass.m3u8", "type": "application/x-mpegURL"}, {"src": "https://cdn.example.com/mass.mp4", "type": "video/mp4"}];</script>
<script>POSTER = "https://cdn.example.com/mass.jpg";</script>
<span id="clip-title">Fernsehkritik-TV #202</span>
<a href="https://cdn.example.com/mass-720.mp4"><strong>720p</strong><small>1280x720 (45 MiB)</small></a>
<a href="https://cdn.example.com/mass-audio.mp3"><strong>Audio</strong><small> (12 MiB)</small></a>
</body></html>)PAGE"},
    {"http://www.alphaporno.com/videos/sensual-striptease-porn-with-samantha-alexandra/",
     R"PAGE(<html><head>
<meta itemprop="description" content="AlphaPorno description here"/>
<meta itemprop="thumbnail" content="https://cdn.example.com/alpha.jpg"/>
<meta itemprop="uploadDate" content="2014-12-16T10:00:00Z"/>
<meta itemprop="duration" content="PT6M27S"/>
<meta itemprop="contentSize" content="54120000"/>
<meta itemprop="bitrate" content="1145"/>
<meta name="keywords" content="sensual, striptease"/>
<meta name="rating" content="RTA-5042-1996-1400-1577-RTA"/>
</head><body>
<script>var x = {video_id: '258807', video_url: 'https://cdn.example.com/alpha.mp4'};</script>
<div class="title" itemprop="name">Sensual striptease porn with Samantha Alexandra</div>
<meta content="x" itemprop="description"/>
</body></html>)PAGE"},
    {"https://www.radiojavan.com/videos/video_host",
     R"PAGE({"host": "https://host1.rjmusicmedia.com"})PAGE"},
    {"http://www.radiojavan.com/videos/video/chaartaar-ashoobam",
     R"PAGE(<html><head>
<meta property="og:title" content="Chaartaar - Ashoobam"/>
<meta property="og:image" content="https://cdn.example.com/rj.jpg"/>
</head><body>
<script>RJ.video720p = 'https://cdn.example.com/rj-720.mp4'; RJ.video480p = "https://cdn.example.com/rj-480.mp4";</script>
<span class="date_added">Date added: 15 February 2015</span>
<span class="views">Plays: 12,345</span>
<span class="rating">100 likes</span>
<span class="rating">5 dislikes</span>
</body></html>)PAGE"},
    {"https://ruhr-uni-bochum.sciebo.de/s/wWhqZzh9jTumVFN",
     R"PAGE(<html><head></head><body>
<form><input type="hidden" name="filename" value="CmvpJST.mp4"/>
<input type="hidden" name="downloadURL" value="https://sciebo.example.com/s/wWhqZzh9jTumVFN/download?path=%2FCmvpJST.mp4"/></form>
</body></html>)PAGE"},
    {"https://api.steemit.com/",
     R"PAGE({"result": {"title": "Lefty 3-Rings is Back Baby!! NCAA Picks", "created": "2019-01-07T05:40:54", "json_metadata": "{\"video\": {\"content\": {\"video240hash\": \"Qm240\", \"video480hash\": \"Qm480\", \"video720hash\": \"Qm720\", \"description\": \"DTube description\", \"tags\": [\"ncaa\", \"picks\"]}, \"info\": {\"title\": \"Lefty 3-Rings is Back Baby!! NCAA Picks\", \"snaphash\": \"Qmsnap\", \"duration\": 300}}}"}})PAGE"},
    {"https://app.veo.co/api/app/matches/20201027-last-period",
     R"PAGE({"title": "Akidemy u11s v Bradford Boys u11s (Game 3)", "thumbnail": "https://c.veocdn.com/thumb/thumbnail.jpg", "created": "2020-10-28T00:00:08Z", "view_count": 1234, "duration": 1916})PAGE"},
    {"https://app.veo.co/api/app/matches/20201027-last-period/videos",
     R"PAGE([{"mime_type": "video/mp4", "url": "https://cdn.example.com/veo-720.mp4", "height": 720, "width": 1280, "render_type": "normal", "bit_rate": 2500000}, {"mime_type": "video/mp2t", "url": "https://cdn.example.com/veo.ts", "height": 720, "render_type": "normal"}, {"mime_type": "application/x-mpegURL", "url": "https://cdn.example.com/veo-pano.m3u8", "height": 720, "width": 1280, "render_type": "panorama", "bit_rate": 1500000}])PAGE"},
    {"http://video2.walla.co.il/?w=null/null/2642630/@@/video/flv_pl",
     R"PAGE(<?xml version="1.0" encoding="UTF-8"?>
<root><items><item>
<title>Walla title here</title><synopsis>Walla description here</synopsis>
<preview_pic>https://cdn.example.com/walla.jpg</preview_pic><duration>3600</duration>
<subtitles><subtitle><title>עברית</title><src>https://cdn.example.com/walla-heb.srt</src></subtitle></subtitles>
<qualities><quality><title>720P</title><src>mp4:walla720</src></quality><quality><title>360P</title><src>mp4:walla360</src></quality></qualities>
</item></items></root>)PAGE"},
    {"https://api.godresource.com/api/Streams/A01mTKjyf6w",
     R"PAGE({"streamUrl": "https://cdn.example.com/god.m3u8", "isLive": true, "title": "GodResource video #A01mTKjyf6w", "thumbnail": "https://cdn-02.godresource.com/e42968ac-9e8b-4231-ab86-f4f9d775841f/thumbnail.jpg", "views": 42, "channelName": "Stedfast Baptist Church", "channelId": 5, "streamDateCreated": "2024-03-20T12:00:00Z", "streamDataModified": "2024-03-21T12:00:00Z"})PAGE"},
    {"https://manifest-server.naiadsystems.com/live/s:AutumnKnight.json",
     R"PAGE({"formats": {"rtmp": {"videoCodec": "h264", "audioCodec": "aac", "encodings": [{"location": "rtmp://cdn.example.com/live/AutumnKnight", "videoWidth": 1280, "videoHeight": 720, "videoKbps": 2500, "audioKbps": 128, "fps": 30}]}, "hls": {"videoCodec": "h264", "audioCodec": "aac", "encodings": [{"location": "https://cdn.example.com/cam.m3u8", "videoWidth": 1280, "videoHeight": 720, "videoKbps": 2500, "audioKbps": 128, "fps": 30}]}, "jpeg": {"encodings": [{"location": "https://cdn.example.com/cam.jpg", "videoWidth": 640, "videoHeight": 360}]}, "bogus": "not-a-dict"}})PAGE"},
    {"https://btvplus.bg/produkt/predavaniya/67271/btv-reporterite/btv-reporterite-12-07-2025-g",
     R"PAGE(<html><head>
<meta property="og:title" content="bTV Репортерите - 12.07.2025 г."/>
<meta property="og:image" content="https://cdn.btv.bg/media/images/940x529/Jul2025/2113606319.jpg"/>
<meta property="og:description" content="BTVPlus description here"/>
</head><body>
<script>var videoUrl = '/api/player/67271';</script>
</body></html>)PAGE"},
    {"https://btvplus.bg/api/player/67271",
     R"PAGE({"config": "videojs(\"#player\", {\"sources\": [{\"src\": \"https://cdn.example.com/btv.m3u8\", \"type\": \"application/x-mpegURL\"}]});"})PAGE"},
    {"https://www.ultimedia.com/player/getConf/01836272/1/3x5x55k",
     R"PAGE({"video": {"title": "Il est passionné de DS", "image": "https://cdn.example.com/dig.jpg", "duration": 89, "creationDate": 1760285363, "ownerId": "3pz33", "media_sources": {"hls": {"hls_auto": "https://cdn.example.com/dig.m3u8"}, "mp4": {"mp4_720": "https://cdn.example.com/dig-720.mp4", "mp4_360": "https://cdn.example.com/dig-360.mp4"}}}})PAGE"},
    {"https://www.hollywoodreporter.com/video/chris-pine-michelle-rodriguez-dungeons-dragons-cast-directors-on-what-it-took-to-make-film-sxsw-2023/",
     R"PAGE(<html><head></head><body>
<a class="vlanding-video-card__link" data-video-showcase-trigger="zH4jZaR5" data-video-showcase-type="jwplayer" href="#">watch</a>
</body></html>)PAGE"},
    {"https://www.hollywoodreporter.com/vcategory/heat-vision-breakdown-57822/page/1/",
     R"PAGE(<html><body><div class="video-playlist-river">
<a href="https://www.hollywoodreporter.com/video/vid-one/" class="c-title__link">One</a>
<a href="https://www.hollywoodreporter.com/video/vid-two/" class="c-title__link">Two</a>
</div></body></html>)PAGE"},
    {"https://www.hollywoodreporter.com/vcategory/heat-vision-breakdown-57822/page/2/",
     R"PAGE(<html><body><div class="video-playlist-river"></div></body></html>)PAGE"},
    {"http://www.xnxx.com/video-55awb78/skyrim_test_video",
     R"PAGE(<html><head>
<meta property="og:title" content="Skyrim Test Video"/>
<meta property="og:image" content="https://cdn.example.com/xnxx.jpg"/>
<meta property="og:duration" content="469"/>
</head><body>
<script>
setVideoTitle('Skyrim Test Video');
setVideoUrlLow('https://cdn.example.com/xnxx-low.mp4');
setVideoUrlHigh('https://cdn.example.com/xnxx-high.mp4');
setVideoHLS('https://cdn.example.com/xnxx.m3u8');
setThumbUrl('https://cdn.example.com/xnxx-thumb.jpg');
</script>
<span id="nb-views-number">1,234</span>
</body></html>)PAGE"},
    {"http://www.telemb.be/mons-cook-with-danielle-des-cours-de-cuisine-en-anglais-_d_13466.html",
     R"PAGE(<html><head>
<meta property="og:title" content="TéléMB : Mons - Cook with Danielle : des cours de cuisine en anglais ! - Les reportages"/>
<meta property="og:description" content="TeleMB description here" />
<meta property="og:image" content="https://cdn.example.com/telemb.jpg"/>
</head><body>
<script>var player = {file: "https://cdn.example.com/telemb.mp4", file: "rtmp://stream.example.com/vod/mp4:telemb360"};</script>
</body></html>)PAGE"},
    {"http://x-minus.org/track/4542/%D0%BF%D0%B5%D1%81%D0%B5%D0%BD%D0%BA%D0%B0-%D1%88%D0%BE%D1%84%D0%B5%D1%80%D0%B0.html",
     R"PAGE(<html><head></head><body>
<a href="/artist/123">Леонид Агутин</a>
<span class="minustrack-full-title">Песенка шофёра</span>
<span class="player-duration">2:36</span>
<div class="dw-info">320 кбит/c 5.90 мб</div>
<span><i class="icon-chart-bar"></i>1234</span>
<pre id="lyrics-original">XMinus lyrics here</pre>
<div id="player-bottom" data-k="abcdef"></div>
</body></html>)PAGE"},
    {"https://streams.bitmovin.com/cqkl1t5giv3lrce7pjbg/config",
     R"PAGE({"sources": {"hls": "https://cdn.example.com/bit.m3u8"}, "title": "Developing Osteopathic Residents as Faculty", "poster": "https://streams.bitmovin.com/cqkl1t5giv3lrce7pjbg/poster"})PAGE"},
    {"https://screencast-o-matic.com/player/c2lD3BeOPl",
     R"PAGE(<html><head></head><body>
<video controls><source src="https://cdn.example.com/som.mp4" type="video/mp4"/></video>
<div class="overlayTitle">Welcome to 3-4 Philosophy @ DECV!</div>
<div class="overlayDescription">as the title says! also: some general info re 1) VCE philosophy and 2) distance learning.</div>
<div class="overlayPublished">Published: 16 December 2014</div>
<script>player.duration = function() { return 369; };</script>
</body></html>)PAGE"},
    {"https://api.ttinglive.com/api/channels/231638/stream?option=all",
     R"PAGE({"sources": [{"format": "ivs", "url": "https://cdn.example.com/flex-ivs.m3u8"}, {"format": "other", "urlDetail": {"hls": {"resolution": {"720": {"url": "https://cdn.example.com/flex-720.m3u8", "suffixName": "720p"}, "480": {"url": "https://cdn.example.com/flex-480.m3u8", "suffixName": "480p"}}}, "flv": {"resolution": {"360": {"url": "https://cdn.example.com/flex-360.flv", "suffixName": "360p"}}}}}], "stream": {"title": "FlexTV title here", "createdAt": "2025-07-01T10:00:00Z"}, "thumbUrl": "https://cdn.example.com/flex.jpg", "owner": {"name": "Hi별", "id": 244396}})PAGE"},
    {"http://www.giantbomb.com/videos/quick-look-destiny-the-dark-below/2300-9782/",
     R"PAGE(<html><head>
<meta property="og:title" content="Quick Look: Destiny: The Dark Below"/>
<meta property="og:description" content="GiantBomb description here"/>
<meta property="og:image" content="https://cdn.example.com/gb.jpg"/>
</head><body>
<div data-video="{&quot;lengthSeconds&quot;: 2399, &quot;videoStreams&quot;: {&quot;progressive_low&quot;: &quot;https://cdn.example.com/gb-low.mp4&quot;, &quot;progressive_high&quot;: &quot;https://cdn.example.com/gb-high.mp4&quot;, &quot;f4m_stream&quot;: &quot;https://cdn.example.com/gb.f4m&quot;}}"></div>
</body></html>)PAGE"},
};

static ExtractContext ctx_for(const Value& params = Value::object({})) {
    WebpageFetcher fetch = [](const FetchRequest& req) -> std::optional<FetchResult> {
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
        // Redirects (Python uses HEAD requests here; the fetcher has no
        // HEAD method, so the final URL is returned directly).
        if (url == "https://cdn.example.com/x/y/video/NBCU_Telemundo/tmvo9829325.m3u8?format=redirect&manifest=m3u&format=redirect&Tracking=true&Embedded=true&formats=MPEG4")
            return FetchResult{"", "https://cdn.example.com/x/y/video/NBCU_Telemundo/tmvo9829325-final.m3u8"};
        auto it = kPages.find(url);
        if (it != kPages.end()) return FetchResult{it->second, url};
        if (url.find(".m3u8") != std::string::npos)
            return FetchResult{kM3u8Media, url};
        if (url.find(".mpd") != std::string::npos) return FetchResult{kMpd, url};
        return std::nullopt;
    };
    return make_context(fetch, params);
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

static const Value* fmt_by_url(const Value& info, const std::string& sub) {
    const Value* formats = info.find("formats");
    if (!formats) return nullptr;
    for (const Value& f : formats->as_array()) {
        const Value* u = f.find("url");
        if (u && u->is_string() && u->as_string().find(sub) != std::string::npos) return &f;
    }
    return nullptr;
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

int main() {
    auto ctx = ctx_for();
    // DHM: XSPF playlist, entry overwritten with page title/description.
    {
        auto info = extract_url("http://www.dhm.de/filmarchiv/die-filme/the-marshallplan-at-work-in-west-germany/", ctx);
        CHECK_EQ(info.get_string("_type"), "playlist");
        CHECK_EQ(info.get_string("id"), "the-marshallplan-at-work-in-west-germany");
        CHECK_EQ(entry_count(info), 1u);
        const Value& e = entry(info, 0);
        CHECK_EQ(e.get_string("id"), "the-marshallplan-at-work-in-west-germany");
        CHECK_EQ(e.get_string("title"), "MARSHALL PLAN AT WORK IN WESTERN GERMANY, THE");
        CHECK_EQ(e.get_string("description"), "DHM description here");
        CHECK_EQ(info_num(e, "duration"), 660);
        CHECK_EQ(e.get_string("thumbnail"), "https://cdn.example.com/dhm.jpg");
        CHECK_EQ(fmt_count(e), 1u);
        CHECK_EQ(fmt(e, 0).get_string("url"), "https://cdn.example.com/dhm.flv");
        CHECK_EQ(fmt(e, 0).get_string("manifest_url"), "http://example.com/playlist.xspf");
        CHECK(info_is_null(fmt(e, 0), "format_id"));
    }
    // MuenchenTV.
    {
        auto info = extract_url("http://www.muenchen.tv/livestream/", ctx);
        CHECK_EQ(info.get_string("id"), "5334");
        CHECK_EQ(info.get_string("display_id"), "live");
        CHECK_EQ(info.get_string("title"), "münchen.tv-Livestream 2024-01-02 03:04");
        CHECK(info.find("is_live") != nullptr && info.find("is_live")->is_bool() && info.find("is_live")->as_bool());
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/mtv.jpg");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "m3u8-720");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/mtv.m3u8");
        CHECK_EQ(info_num(fmt(info, 0), "tbr"), 720);
        CHECK_EQ(info_num(fmt(info, 0), "preference"), 0);
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "smil-360");
        CHECK_EQ(fmt(info, 1).get_string("url"), "https://cdn.example.com/mtv.smil");
        CHECK_EQ(info_num(fmt(info, 1), "tbr"), 360);
        CHECK_EQ(info_num(fmt(info, 1), "preference"), -100);
    }
    // LCI: url_result to Wat.
    {
        auto info = extract_url("https://www.tf1info.fr/replay-lci/videos/video-24h-pujadas-du-vendredi-24-mai-6708-2300831.html", ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("ie_key"), "Wat");
        CHECK_EQ(info.get_string("id"), "14113788");
        CHECK_EQ(info.get_string("url"), "wat:14113788");
    }
    // DrTalks: url_transparent to BrightcoveNew.
    {
        auto info = extract_url("https://drtalks.com/videos/six-pillars-of-resilience-tools-for-managing-stress-and-flourishing/", ctx);
        CHECK_EQ(info.get_string("_type"), "url_transparent");
        CHECK_EQ(info.get_string("ie_key"), "BrightcoveNew");
        CHECK_EQ(info.get_string("id"), "six-pillars-of-resilience-tools-for-managing-stress-and-flourishing");
        CHECK_EQ(info.get_string("title"), "Six Pillars of Resilience: Tools for Managing Stress and Flourishing");
        CHECK_EQ(info.get_string("description"), "DrTalks description here");
        CHECK_EQ(info.get_string("thumbnail"), "https://drtalks.com/wp-content/uploads/2024/12/Episode-82-Eva-Selhub-DrTalks-Thumbs.jpg");
        CHECK_EQ(info.get_string("url"), "https://players.brightcove.net/6314452011001/default_default/index.html?videoId=6366193757112");
    }
    // Lcp: url_transparent to LcpPlay.
    {
        auto info = extract_url("http://www.lcp.fr/emissions/277792-les-volontaires", ctx);
        CHECK_EQ(info.get_string("_type"), "url_transparent");
        CHECK_EQ(info.get_string("ie_key"), "LcpPlay");
        CHECK_EQ(info.get_string("display_id"), "277792-les-volontaires");
        CHECK_EQ(info.get_string("title"), "Les volontaires");
        CHECK_EQ(info.get_string("description"), "LCP description here");
        CHECK_EQ(info.get_string("url"), "http://play.lcp.fr/embed/327336/131064/darkmatter/0");
    }
    // Lcp without iframe: falls back to Generic (smuggled, like Python).
    {
        auto info = extract_url("http://www.lcp.fr/emissions/277792-no-frame", ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("ie_key"), "Generic");
        CHECK_EQ(info.get_string("url"), "http://www.lcp.fr/emissions/277792-no-frame#__youtubedl_smuggle=%7B%22to_generic%22%3A+true%7D");
    }
    // LcpPlay: no _real_extract, throws like Python's NotImplementedError.
    CHECK_THROWS(extract_url("http://play.lcp.fr/embed/327336/131064/darkmatter/0", ctx));
    // Telemundo.
    {
        auto info = extract_url("https://www.telemundo.com/noticias/noticias-telemundo-en-la-noche/empleo/video/esta-aplicacion-gratuita-esta-ayudando-los-latinos-encontrar-trabajo-en-estados-unidos-tmvo9829325", ctx);
        CHECK_EQ(info.get_string("id"), "tmvo9829325");
        CHECK_EQ(info.get_string("title"), "Esta aplicación gratuita está ayudando a los latinos a encontrar trabajo en Estados Unidos");
        CHECK_EQ(info_num(info, "timestamp"), 1621382400);
        CHECK_EQ(info.get_string("uploader"), "Telemundo");
        CHECK_EQ(info.get_string("uploader_id"), "NBCU_Telemundo");
        CHECK_EQ(fmt_count(info), 1u);
        const Value* f = fmt_by_url(info, "tmvo9829325-final.m3u8");
        CHECK(f != nullptr);
        if (f) CHECK_EQ(f->get_string("ext"), "mp4");
    }
    // Freesound.
    {
        auto info = extract_url("http://www.freesound.org/people/miklovan/sounds/194503/", ctx);
        CHECK_EQ(info.get_string("id"), "194503");
        CHECK_EQ(info.get_string("title"), "gulls in the city.wav");
        CHECK_EQ(info.get_string("description"), "the sounds of seagulls in the city");
        CHECK_NEAR(info_num(info, "duration"), 130.233, 0.001);
        CHECK_EQ(info.get_string("upload_date"), "20130715");
        CHECK_EQ(info.get_string("uploader"), "miklovan");
        CHECK_EQ(arr_str(info, "tags", 0), "gulls");
        CHECK_EQ(arr_str(info, "tags", 1), "city");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/194503-lq.mp3");
        CHECK_EQ(fmt(info, 0).get_string("format_note"), "stereo");
        CHECK_EQ(info_num(fmt(info, 0), "quality"), 0);
        CHECK_EQ(fmt(info, 1).get_string("url"), "https://cdn.example.com/194503-hq.mp3");
        CHECK_EQ(info_num(fmt(info, 1), "quality"), 1);
    }
    // MonsterSirenHypergryphMusic.
    {
        auto info = extract_url("https://monster-siren.hypergryph.com/music/514562", ctx);
        CHECK_EQ(info.get_string("id"), "514562");
        CHECK_EQ(info.get_string("title"), "Flame Shadow");
        CHECK_EQ(info.get_string("description"), "Album intro here");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/cover.jpg");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/flame.wav");
        CHECK_EQ(info.get_string("vcodec"), "none");
        CHECK_EQ(arr_str(info, "artists", 0), "塞丟唱片-MSR");
        CHECK_EQ(info.get_string("album"), "Flame Shadow");
        const Value* subs = info.find("subtitles");
        CHECK(subs != nullptr);
        const Value* en = subs ? subs->find("en") : nullptr;
        CHECK(en != nullptr && en->is_array() && !en->as_array().empty());
        if (en && en->is_array() && !en->as_array().empty())
            CHECK_EQ(en->as_array()[0].get_string("url"), "https://cdn.example.com/flame.lrc");
    }
    // SunPorno.
    {
        auto info = extract_url("http://www.sunporno.com/videos/807778/", ctx);
        CHECK_EQ(info.get_string("id"), "807778");
        CHECK_EQ(info.get_string("title"), "SunPorno video title - SunPorno");
        CHECK_EQ(info.get_string("description"), "SunPorno description here");
        CHECK_EQ(info_num(info, "duration"), 302);
        CHECK_EQ(info_num(info, "view_count"), 12345);
        CHECK_EQ(info_num(info, "comment_count"), 42);
        CHECK_EQ(info_num(info, "age_limit"), 18);
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/sun.jpg");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "mp4");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/sun.mp4");
        CHECK_EQ(info_num(fmt(info, 0), "quality"), 0);
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "flv");
        CHECK_EQ(info_num(fmt(info, 1), "quality"), 1);
    }
    // Podomatic.
    {
        auto info = extract_url("http://scienceteachingtips.podomatic.com/entry/2009-01-02T16_03_35-08_00", ctx);
        CHECK_EQ(info.get_string("id"), "2009-01-02T16_03_35-08_00");
        CHECK_EQ(info.get_string("title"), "64.  When the Moon Hits Your Eye");
        CHECK_EQ(info_num(info, "duration"), 446);
        CHECK_EQ(info.get_string("uploader"), "Science Teaching Tips");
        CHECK_EQ(info.get_string("uploader_id"), "scienceteachingtips");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/pod.jpg");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/pod.mp3");
    }
    // HellPorno.
    {
        auto info = extract_url("http://hellporno.com/videos/dixie-is-posing-with-naked-ass-very-erotic/", ctx);
        CHECK_EQ(info.get_string("id"), "149116");
        CHECK_EQ(info.get_string("display_id"), "dixie-is-posing-with-naked-ass-very-erotic");
        CHECK_EQ(info.get_string("title"), "Dixie is posing with naked ass very erotic");
        CHECK_EQ(info.get_string("description"), "HellPorno description here");
        CHECK_EQ(info_num(info, "duration"), 240);
        CHECK_EQ(info_num(info, "timestamp"), 1398765600);
        CHECK_EQ(info_num(info, "view_count"), 1234);
        CHECK_EQ(info_num(info, "age_limit"), 18);
        CHECK_EQ(arr_str(info, "categories", 0), "dixie");
        CHECK_EQ(arr_str(info, "categories", 1), "erotic");
        CHECK_EQ(arr_str(info, "categories", 2), "posing");
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/hell.mp4");
        CHECK_EQ(fmt(info, 0).get_string("ext"), "mp4");
    }
    // XXXYMovies: categories keep the leading space (Python quirk).
    {
        auto info = extract_url("http://xxxymovies.com/videos/138669/ecstatic-orgasm-sofcore/", ctx);
        CHECK_EQ(info.get_string("id"), "138669");
        CHECK_EQ(info.get_string("display_id"), "ecstatic-orgasm-sofcore");
        CHECK_EQ(info.get_string("title"), "Ecstatic Orgasm Sofcore");
        CHECK_EQ(info_num(info, "duration"), 931);
        CHECK_EQ(info_num(info, "view_count"), 54321);
        CHECK_EQ(info_num(info, "like_count"), 100);
        CHECK_EQ(info_num(info, "dislike_count"), 5);
        CHECK_EQ(info_num(info, "age_limit"), 18);
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/xxxy.jpg");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/xxxy.mp4");
        CHECK_EQ(arr_str(info, "categories", 0), "orgasm");
        CHECK_EQ(arr_str(info, "categories", 1), " sofcore");
    }
    // MassengeschmackTV.
    {
        auto info = extract_url("https://massengeschmack.tv/play/fktv202", ctx);
        CHECK_EQ(info.get_string("id"), "fktv202");
        CHECK_EQ(info.get_string("title"), "Fernsehkritik-TV #202");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/mass.jpg");
        CHECK_EQ(fmt_count(info), 4u);
        const Value* hls = fmt_by_url(info, "mass.m3u8");
        CHECK(hls != nullptr);
        if (hls) {
            CHECK_EQ(hls->get_string("format_id"), "hls");
            CHECK_EQ(hls->get_string("ext"), "mp4");
        }
        const Value* mp4 = fmt_by_url(info, "mass.mp4");
        CHECK(mp4 != nullptr);
        if (mp4) CHECK_EQ(mp4->get_string("format_id"), "mp4");
        const Value* hd = fmt_by_url(info, "mass-720.mp4");
        CHECK(hd != nullptr);
        if (hd) {
            CHECK_EQ(hd->get_string("format_id"), "720p");
            CHECK_EQ(info_num(*hd, "width"), 1280);
            CHECK_EQ(info_num(*hd, "height"), 720);
            CHECK_EQ(info_num(*hd, "filesize"), 47185920);
        }
        const Value* audio = fmt_by_url(info, "mass-audio.mp3");
        CHECK(audio != nullptr);
        if (audio) {
            CHECK_EQ(audio->get_string("format_id"), "Audio");
            CHECK_EQ(info_num(*audio, "filesize"), 12582912);
            CHECK_EQ(audio->get_string("vcodec"), "none");
        }
    }
    // AlphaPorno: filesize_approx stays null (bare number has no unit).
    {
        auto info = extract_url("http://www.alphaporno.com/videos/sensual-striptease-porn-with-samantha-alexandra/", ctx);
        CHECK_EQ(info.get_string("id"), "258807");
        CHECK_EQ(info.get_string("display_id"), "sensual-striptease-porn-with-samantha-alexandra");
        CHECK_EQ(info.get_string("title"), "Sensual striptease porn with Samantha Alexandra");
        CHECK_EQ(info_num(info, "duration"), 387);
        CHECK_EQ(info_num(info, "timestamp"), 1418724000);
        CHECK_EQ(info_num(info, "age_limit"), 18);
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/alpha.jpg");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/alpha.mp4");
        CHECK_EQ(info.get_string("ext"), "mp4");
        CHECK_EQ(info_num(info, "tbr"), 1145);
        CHECK(info_is_null(info, "filesize_approx"));
        CHECK_EQ(arr_str(info, "categories", 0), "sensual");
        CHECK_EQ(arr_str(info, "categories", 1), " striptease");
    }
    // RadioJavan.
    {
        auto info = extract_url("http://www.radiojavan.com/videos/video/chaartaar-ashoobam", ctx);
        CHECK_EQ(info.get_string("id"), "chaartaar-ashoobam");
        CHECK_EQ(info.get_string("title"), "Chaartaar - Ashoobam");
        CHECK_EQ(info.get_string("upload_date"), "20150215");
        CHECK_EQ(info_num(info, "view_count"), 12345);
        CHECK_EQ(info_num(info, "like_count"), 100);
        CHECK_EQ(info_num(info, "dislike_count"), 5);
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/rj.jpg");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "720p");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/rj-720.mp4");
        CHECK_EQ(info_num(fmt(info, 0), "height"), 720);
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "480p");
        CHECK_EQ(info_num(fmt(info, 1), "height"), 480);
    }
    // OwnCloud.
    {
        auto info = extract_url("https://ruhr-uni-bochum.sciebo.de/s/wWhqZzh9jTumVFN", ctx);
        CHECK_EQ(info.get_string("id"), "wWhqZzh9jTumVFN");
        CHECK_EQ(info.get_string("title"), "CmvpJST.mp4");
        CHECK_EQ(info.get_string("url"), "https://sciebo.example.com/s/wWhqZzh9jTumVFN/download?path=%2FCmvpJST.mp4");
        CHECK_EQ(info.get_string("ext"), "mp4");
    }
    // DTube (no per-format reachability check in C++, unlike Python).
    {
        auto info = extract_url("https://d.tube/#!/v/broncnutz/x380jtr1", ctx);
        CHECK_EQ(info.get_string("id"), "x380jtr1");
        CHECK_EQ(info.get_string("title"), "Lefty 3-Rings is Back Baby!! NCAA Picks");
        CHECK_EQ(info.get_string("description"), "DTube description");
        CHECK_EQ(info_num(info, "duration"), 300);
        CHECK_EQ(info_num(info, "timestamp"), 1546839654);
        CHECK_EQ(info.get_string("uploader_id"), "broncnutz");
        CHECK_EQ(info.get_string("thumbnail"), "https://video.dtube.top/ipfs/Qmsnap");
        CHECK_EQ(arr_str(info, "tags", 0), "ncaa");
        CHECK_EQ(arr_str(info, "tags", 1), "picks");
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "240p");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://video.dtube.top/ipfs/Qm240");
        CHECK_EQ(info_num(fmt(info, 0), "height"), 240);
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "480p");
        CHECK_EQ(fmt(info, 2).get_string("format_id"), "720p");
        CHECK_EQ(fmt(info, 2).get_string("url"), "https://video.dtube.top/ipfs/Qm720");
    }
    // Veo.
    {
        auto info = extract_url("https://app.veo.co/matches/20201027-last-period/", ctx);
        CHECK_EQ(info.get_string("id"), "20201027-last-period");
        CHECK_EQ(info.get_string("title"), "Akidemy u11s v Bradford Boys u11s (Game 3)");
        CHECK_EQ(info_num(info, "duration"), 1916);
        CHECK_EQ(info_num(info, "timestamp"), 1603843208);
        CHECK_EQ(info_num(info, "view_count"), 1234);
        CHECK_EQ(info.get_string("thumbnail"), "https://c.veocdn.com/thumb/thumbnail.jpg");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "normal-720p");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/veo-720.mp4");
        CHECK_EQ(fmt(info, 0).get_string("ext"), "mp4");
        CHECK_EQ(info_num(fmt(info, 0), "height"), 720);
        CHECK_EQ(info_num(fmt(info, 0), "width"), 1280);
        CHECK_EQ(info_num(fmt(info, 0), "vbr"), 2500);
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "panorama-720p");
        CHECK_EQ(fmt(info, 1).get_string("url"), "https://cdn.example.com/veo-pano.m3u8");
        CHECK_EQ(fmt(info, 1).get_string("ext"), "m3u8");
        CHECK_EQ(info_num(fmt(info, 1), "vbr"), 1500);
    }
    // Walla.
    {
        auto info = extract_url("http://vod.walla.co.il/movie/2642630/one-direction-all-for-one", ctx);
        CHECK_EQ(info.get_string("id"), "2642630");
        CHECK_EQ(info.get_string("display_id"), "one-direction-all-for-one");
        CHECK_EQ(info.get_string("title"), "Walla title here");
        CHECK_EQ(info.get_string("description"), "Walla description here");
        CHECK_EQ(info_num(info, "duration"), 3600);
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/walla.jpg");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "720P");
        CHECK_EQ(fmt(info, 0).get_string("url"), "rtmp://wafla.walla.co.il/vod");
        CHECK_EQ(fmt(info, 0).get_string("play_path"), "mp4:walla720");
        CHECK_EQ(fmt(info, 0).get_string("player_url"), "http://isc.walla.co.il/w9/swf/video_swf/vod/WallaMediaPlayerAvod.swf");
        CHECK_EQ(fmt(info, 0).get_string("ext"), "flv");
        CHECK_EQ(info_num(fmt(info, 0), "height"), 720);
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "360P");
        CHECK_EQ(fmt(info, 1).get_string("play_path"), "mp4:walla360");
        CHECK_EQ(info_num(fmt(info, 1), "height"), 360);
        const Value* subs = info.find("subtitles");
        CHECK(subs != nullptr);
        const Value* heb = subs ? subs->find("heb") : nullptr;
        CHECK(heb != nullptr && heb->is_array() && !heb->as_array().empty());
        if (heb && heb->is_array() && !heb->as_array().empty()) {
            CHECK_EQ(heb->as_array()[0].get_string("url"), "https://cdn.example.com/walla-heb.srt");
            CHECK_EQ(heb->as_array()[0].get_string("ext"), "srt");
        }
    }
    // GodResource.
    {
        auto info = extract_url("https://new.godresource.com/video/A01mTKjyf6w", ctx);
        CHECK_EQ(info.get_string("id"), "A01mTKjyf6w");
        CHECK_EQ(info.get_string("title"), "GodResource video #A01mTKjyf6w");
        CHECK_EQ(info_num(info, "timestamp"), 1710936000);
        CHECK_EQ(info_num(info, "modified_timestamp"), 1711022400);
        CHECK_EQ(info_num(info, "view_count"), 42);
        CHECK_EQ(info.get_string("channel"), "Stedfast Baptist Church");
        CHECK_EQ(info.get_string("channel_id"), "5");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn-02.godresource.com/e42968ac-9e8b-4231-ab86-f4f9d775841f/thumbnail.jpg");
        CHECK(info.find("is_live") != nullptr && info.find("is_live")->is_bool() && info.find("is_live")->as_bool());
        CHECK_EQ(fmt_count(info), 1u);
        const Value* f = fmt_by_url(info, "god.m3u8");
        CHECK(f != nullptr);
        if (f) CHECK_EQ(f->get_string("protocol"), "m3u8_native");
    }
    // CamModels.
    {
        auto info = extract_url("https://www.cammodels.com/cam/AutumnKnight/", ctx);
        CHECK_EQ(info.get_string("id"), "AutumnKnight");
        CHECK_EQ(info.get_string("title"), "AutumnKnight");
        CHECK_EQ(info_num(info, "age_limit"), 18);
        CHECK(info.find("is_live") != nullptr && info.find("is_live")->is_bool() && info.find("is_live")->as_bool());
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "rtmp-720p");
        CHECK_EQ(fmt(info, 0).get_string("url"), "rtmp://cdn.example.com/live/AutumnKnight");
        CHECK_EQ(fmt(info, 0).get_string("ext"), "flv");
        CHECK_EQ(info_num(fmt(info, 0), "height"), 720);
        CHECK_EQ(info_num(fmt(info, 0), "width"), 1280);
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "hls-720p");
        CHECK_EQ(fmt(info, 1).get_string("url"), "https://cdn.example.com/cam.m3u8");
        CHECK_EQ(fmt(info, 1).get_string("ext"), "mp4");
        CHECK_EQ(info_num(fmt(info, 1), "quality"), -10);
        const Value* thumbs = info.find("thumbnails");
        CHECK(thumbs != nullptr && thumbs->is_array() && thumbs->as_array().size() == 1u);
        if (thumbs && thumbs->is_array() && !thumbs->as_array().empty())
            CHECK_EQ(thumbs->as_array()[0].get_string("url"), "https://cdn.example.com/cam.jpg");
    }
    // BTVPlus.
    {
        auto info = extract_url("https://btvplus.bg/produkt/predavaniya/67271/btv-reporterite/btv-reporterite-12-07-2025-g", ctx);
        CHECK_EQ(info.get_string("id"), "67271");
        CHECK_EQ(info.get_string("title"), "bTV Репортерите - 12.07.2025 г.");
        CHECK_EQ(info.get_string("description"), "BTVPlus description here");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.btv.bg/media/images/940x529/Jul2025/2113606319.jpg");
        CHECK_EQ(fmt_count(info), 1u);
        const Value* hls = fmt_by_url(info, "btv.m3u8");
        CHECK(hls != nullptr);
        if (hls) {
            CHECK_EQ(hls->get_string("format_id"), "hls");
            CHECK_EQ(hls->get_string("ext"), "mp4");
        }
    }
    // Digiteka.
    {
        auto info = extract_url("https://www.ultimedia.com/default/index/videogeneric/id/3x5x55k", ctx);
        CHECK_EQ(info.get_string("id"), "3x5x55k");
        CHECK_EQ(info.get_string("title"), "Il est passionné de DS");
        CHECK_EQ(info_num(info, "duration"), 89);
        CHECK_EQ(info_num(info, "timestamp"), 1760285363);
        CHECK_EQ(info.get_string("uploader_id"), "3pz33");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/dig.jpg");
        CHECK_EQ(fmt_count(info), 3u);
        const Value* hls = fmt_by_url(info, "dig.m3u8");
        CHECK(hls != nullptr);
        if (hls) CHECK_EQ(hls->get_string("format_id"), "hls");
        const Value* f720 = fmt_by_url(info, "dig-720.mp4");
        CHECK(f720 != nullptr);
        if (f720) {
            CHECK_EQ(f720->get_string("format_id"), "mp4_720");
            CHECK_EQ(info_num(*f720, "height"), 720);
        }
        const Value* f360 = fmt_by_url(info, "dig-360.mp4");
        CHECK(f360 != nullptr);
        if (f360) {
            CHECK_EQ(f360->get_string("format_id"), "mp4_360");
            CHECK_EQ(info_num(*f360, "height"), 360);
        }
    }
    // HollywoodReporter: url_result to JWPlatform.
    {
        auto info = extract_url("https://www.hollywoodreporter.com/video/chris-pine-michelle-rodriguez-dungeons-dragons-cast-directors-on-what-it-took-to-make-film-sxsw-2023/", ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("ie_key"), "JWPlatform");
        CHECK_EQ(info.get_string("url"), "jwplatform:zH4jZaR5");
    }
    // HollywoodReporterPlaylist: eager paging (Python is lazy).
    {
        auto info = extract_url("https://www.hollywoodreporter.com/vcategory/heat-vision-breakdown-57822/", ctx);
        CHECK_EQ(info.get_string("_type"), "playlist");
        CHECK_EQ(info.get_string("id"), "57822");
        CHECK_EQ(info.get_string("title"), "heat-vision-breakdown");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry(info, 0).get_string("url"), "https://www.hollywoodreporter.com/video/vid-one/");
        CHECK_EQ(entry(info, 1).get_string("url"), "https://www.hollywoodreporter.com/video/vid-two/");
    }
    // XNXX.
    {
        auto info = extract_url("http://www.xnxx.com/video-55awb78/skyrim_test_video", ctx);
        CHECK_EQ(info.get_string("id"), "55awb78");
        CHECK_EQ(info.get_string("title"), "Skyrim Test Video");
        CHECK_EQ(info_num(info, "duration"), 469);
        CHECK_EQ(info_num(info, "view_count"), 1234);
        CHECK_EQ(info_num(info, "age_limit"), 18);
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/xnxx.jpg");
        CHECK_EQ(fmt_count(info), 3u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "low");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/xnxx-low.mp4");
        CHECK_EQ(info_num(fmt(info, 0), "quality"), -1);
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "high");
        CHECK_EQ(info_num(fmt(info, 1), "quality"), 0);
        const Value* hls = fmt_by_url(info, "xnxx.m3u8");
        CHECK(hls != nullptr);
        if (hls) {
            CHECK_EQ(hls->get_string("format_id"), "hls");
            CHECK_EQ(info_num(*hls, "quality"), 1);
        }
    }
    // TeleMB.
    {
        auto info = extract_url("http://www.telemb.be/mons-cook-with-danielle-des-cours-de-cuisine-en-anglais-_d_13466.html", ctx);
        CHECK_EQ(info.get_string("id"), "13466");
        CHECK_EQ(info.get_string("display_id"), "mons-cook-with-danielle-des-cours-de-cuisine-en-anglais-");
        CHECK_EQ(info.get_string("title"), "Mons - Cook with Danielle : des cours de cuisine en anglais ! - Les reportages");
        CHECK_EQ(info.get_string("description"), "TeleMB description here");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/telemb.jpg");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "https");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/telemb.mp4");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "rtmp");
        CHECK_EQ(info_num(fmt(info, 1), "preference"), -10);
    }
    // XMinus: the token is time-dependent, so only the prefix is asserted.
    {
        auto info = extract_url("http://x-minus.org/track/4542/%D0%BF%D0%B5%D1%81%D0%B5%D0%BD%D0%BA%D0%B0-%D1%88%D0%BE%D1%84%D0%B5%D1%80%D0%B0.html", ctx);
        CHECK_EQ(info.get_string("id"), "4542");
        CHECK_EQ(info.get_string("title"), "Леонид Агутин-Песенка шофёра");
        CHECK_EQ(info.get_string("description"), "XMinus lyrics here");
        CHECK_EQ(info_num(info, "duration"), 156);
        CHECK_EQ(info_num(info, "view_count"), 1234);
        CHECK_EQ(info.get_string("ext"), "mp3");
        CHECK_EQ(info_num(info, "tbr"), 320);
        CHECK_EQ(info_num(info, "filesize_approx"), 5900000);
        std::string url = info.get_string("url");
        CHECK(url.rfind("http://x-minus.me/dl/minus?id=4542&tkn2=", 0) == 0);
        CHECK(url.find('f') != std::string::npos);
    }
    // Bitmovin: title/poster live under "sources" in Python, so none here.
    {
        auto info = extract_url("https://streams.bitmovin.com/cqkl1t5giv3lrce7pjbg/embed", ctx);
        CHECK_EQ(info.get_string("id"), "cqkl1t5giv3lrce7pjbg");
        CHECK(info_is_null(info, "title"));
        CHECK(info_is_null(info, "thumbnail"));
        CHECK_EQ(fmt_count(info), 1u);
        const Value* f = fmt_by_url(info, "bit.m3u8");
        CHECK(f != nullptr);
        if (f) CHECK_EQ(f->get_string("ext"), "mp4");
    }
    // ScreencastOMatic.
    {
        auto info = extract_url("http://screencast-o-matic.com/watch/c2lD3BeOPl", ctx);
        CHECK_EQ(info.get_string("id"), "c2lD3BeOPl");
        CHECK_EQ(info.get_string("title"), "Welcome to 3-4 Philosophy @ DECV!");
        CHECK_EQ(info.get_string("description"), "as the title says! also: some general info re 1) VCE philosophy and 2) distance learning.");
        CHECK_EQ(info_num(info, "duration"), 369);
        CHECK_EQ(info.get_string("upload_date"), "20141216");
        CHECK_EQ(fmt_count(info), 1u);
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/som.mp4");
    }
    // FlexTV.
    {
        auto info = extract_url("https://www.flextv.co.kr/channels/231638/live", ctx);
        CHECK_EQ(info.get_string("id"), "231638");
        CHECK_EQ(info.get_string("title"), "FlexTV title here");
        CHECK_EQ(info_num(info, "timestamp"), 1751364000);
        CHECK_EQ(info.get_string("channel"), "Hi별");
        CHECK_EQ(info.get_string("channel_id"), "244396");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/flex.jpg");
        CHECK(info.find("is_live") != nullptr && info.find("is_live")->is_bool() && info.find("is_live")->as_bool());
        CHECK_EQ(fmt_count(info), 4u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "ivs");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/flex-ivs.m3u8");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "hls720p");
        CHECK_EQ(fmt(info, 1).get_string("url"), "https://cdn.example.com/flex-720.m3u8");
        CHECK(info_is_null(fmt(info, 1), "height"));
        CHECK_EQ(fmt(info, 2).get_string("format_id"), "hls480p");
        CHECK_EQ(fmt(info, 3).get_string("format_id"), "flv360p");
        CHECK_EQ(fmt(info, 3).get_string("url"), "https://cdn.example.com/flex-360.flv");
        CHECK_EQ(fmt(info, 3).get_string("ext"), "flv");
        CHECK_EQ(fmt(info, 3).get_string("protocol"), "http");
    }
    // GiantBomb.
    {
        auto info = extract_url("http://www.giantbomb.com/videos/quick-look-destiny-the-dark-below/2300-9782/", ctx);
        CHECK_EQ(info.get_string("id"), "2300-9782");
        CHECK_EQ(info.get_string("display_id"), "quick-look-destiny-the-dark-below");
        CHECK_EQ(info.get_string("title"), "Quick Look: Destiny: The Dark Below");
        CHECK_EQ(info.get_string("description"), "GiantBomb description here");
        CHECK_EQ(info_num(info, "duration"), 2399);
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/gb.jpg");
        CHECK_EQ(fmt_count(info), 2u);
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "progressive_low");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/gb-low.mp4");
        CHECK_EQ(info_num(fmt(info, 0), "quality"), 1);
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "progressive_high");
        CHECK_EQ(info_num(fmt(info, 1), "quality"), 3);
    }
    return test_finish("extractors_group8");
}
