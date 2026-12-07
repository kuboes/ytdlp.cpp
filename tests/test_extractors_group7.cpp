// Tests for src/extractors_group7.cpp (30 site extractors).
// The fetcher serves canned pages, so no real site is contacted.
// Fixtures are minimal pages containing exactly what each Python
// _real_extract reads (see yt-dlp-src/yt_dlp/extractor/*.py); expected
// values are from cpp/scripts/oracle_group7.py.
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
    {"https://www.skynews.com.au/world-news/united-states/incredible-vision-shows-lava-overflowing-from-spains-la-palma-volcano/video/0f4c6243d6903502c01251f228b91a71",
     R"PAGE(<html><head><title>Sky News AU Test</title></head><body>
<script>var cfg = {embedcode = "6277184925001-5348771529001"};</script>
</body></html>)PAGE"},
    {"http://www.tfo.org/",
     R"PAGE(<html></html>)PAGE"},
    {"http://www.tfo.org/api/web/video/get_infos",
     R"PAGE({"success": 1, "data": {"llid": "tfo-llid-123", "title": "Video Game Hackathon", "description": "TFO description here", "collection": "TFO 24/7", "season": "1", "episode": "2", "duration": "1234"}})PAGE"},
    {"https://www.israelnationalnews.com/Generic/NewAPI/Item?type=0&Item=354520",
     R"PAGE({"Content2": [{"content": [{"attrs": {"src": "https://www.youtube.com/watch?v=jA84wQhVvg8"}}, {"attrs": {"src": "https://www.youtube.com/watch?v=dQw4w9WgXcQ"}}]}]})PAGE"},
    {"https://player.radiozet.pl/Podcasty/Nie-Ma-Za-Co/O-przedmiotach-szkolnych-ktore-przydaja-sie-w-zyciu",
     R"PAGE(<html><body>
<div class="player" id="player" data-id="42154">player</div>
</body></html>)PAGE"},
    {"https://player.radiozet.pl/api/podcasts/getPodcast/(node)/42154/(station)/radiozet",
     R"PAGE({"data": [{"title": "O przedmiotach szkolnych, ktore przydaja sie w zyciu", "program": {"desc": "RadioZet description here", "image": {"original": "https://cdn.example.com/rz.png"}, "title": "Nie Ma Za Co"}, "published_date": 1592985480, "player": {"stream": "https://cdn.example.com/rz.mp3", "duration": 83}, "presenter": [{"title": "Katarzyna Pakosinska"}]}]})PAGE"},
    {"https://www.foxsports.com/watch/play-612168c6700004b",
     R"PAGE(<html><head>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "FoxSports LD Title", "description": "FoxSports LD description", "thumbnailUrl": "https://cdn.example.com/fox.jpg", "uploadDate": "2022-12-05T10:00:00Z", "duration": "PT31S"}</script>
</head><body></body></html>)PAGE"},
    {"https://api3.fox.com/v2.0/vodplayer/sportsclip/play-612168c6700004b",
     R"PAGE({"url": "https://uplynk.example.com/preplay/abc123", "name": "FoxSports API Title", "description": "FoxSports API description", "durationInSeconds": 31.7317})PAGE"},
    {"https://www.projectveritas.com/page-data/news/exclusive-inside-the-new-york-and-new-jersey-hospitals-battling-coronavirus/page-data.json",
     R"PAGE({"result": {"data": {"video": {"id": "51910aab-365a-5cf1-88f2-8eb1ca5fd3c6", "title": "Exclusive: Inside The New York and New Jersey Hospitals Battling Coronavirus", "date": "2020-03-27", "image": {"ogImage": {"src": "//images.example.com/pv.jpg"}}, "body": {"json": {"content": [{"data": {"target": {"fields": {"muxAsset": {"playbackId": "pvplay123", "en-US": {"playbackId": "pvplay123"}}}}}}]}}}}}})PAGE"},
    {"https://www.amc.com/shows/dark-winds/videos/dark-winds-a-look-at-season-3--1072027",
     R"PAGE(<html><body><script>
window.initialData = JSON.parse(String.raw`{"initialData": {"properties": {"videoId": "6369261343112"}}, "config": {"brightcove": {"accountId": "6240731308001", "playerId": "player123"}}}`);
</script></body></html>)PAGE"},
    {"https://www.cinetecamilano.it/api/catalogo/1942/?",
     R"PAGE({"success": true, "archive": {"title": "Il draghetto Grisu (4 episodi)", "description": "Cineteca description here", "duration": 188340, "updated_at": "2022-01-29 10:00:00", "created_at": "2020-05-20 09:00:00", "thumb": {"src": "/public/thumb.png"}, "drm": {"hls": "https://cdn.example.com/cine.m3u8"}}})PAGE"},
    {"http://www.hotnewhiphop.com/freddie-gibbs-lay-it-down-song.1435540.html",
     R"PAGE(<html><head>
<meta property="og:title" content="Freddie Gibbs - Lay It Down"/>
<meta property="og:image" content="https://cdn.example.com/hnhh.jpg"/>
</head><body><div data-path="aHR0cHM6Ly9jZG4uZXhhbXBsZS5jb20vaG5oaC5tcDM="></div></body></html>)PAGE"},
    {"http://www.hotnewhiphop.com/ajax/media/getActions/",
     R"PAGE({"mediaKey": "hnhh-key-1"})PAGE"},
    {"http://video.mocha.com.vn/chuyen-meo-gia-su-tu-thong-diep-cuoc-song-v18694039",
     R"PAGE(<html></html>)PAGE"},
    {"https://api.gotostage.com/contents/60bb55548d434f21b9ce4f0e225c4895/asset",
     R"PAGE({"cdnLocation": "https://cdn.example.com/gts.mp4"})PAGE"},
    {"https://www.ilpost.it/episodes/1-avis-akvasas-ka/",
     R"PAGE(<html><body><script>
var ilpostpodcast = {"post_id": "2972047", "podcast_id": "235598", "ajax_url": "https://www.ilpost.it/wp-admin/admin-ajax.php", "cookie": "cookie123"};
</script></body></html>)PAGE"},
    {"https://www.ilpost.it/wp-admin/admin-ajax.php",
     R"PAGE({"data": {"postcastList": [{"id": 2972047, "title": "1. Avis akvasas ka", "description": "IlPost description", "podcast_raw_url": "https://www.ilpost.it/wp-content/uploads/2023/12/28/1703781217-l-invasione-pt1-v6.mp3", "image": "https://cdn.example.com/ilpost.jpg", "timestamp": 1703835014, "milliseconds": 2495000, "free": true}]}})PAGE"},
    {"http://vod.melon.com/video/playerInfo.json?mvId=50158734",
     R"PAGE({"mvInfo": {"MVTITLE": "Jessica 'Wonderland' MV Making Film"}, "artistList": [{"ARTISTNAMEWEBLIST": "Jessica"}, {"ARTISTNAMEWEBLIST": null}]})PAGE"},
    {"http://vod.melon.com/delivery/streamingInfo.json?contsId=50158734&contsType=VIDEO",
     R"PAGE({"staticDomain": "https://cdn.melon.com", "streamingInfo": {"encUrl": "https://cdn.example.com/melon.m3u8", "imgPath": "/img/melon.jpg", "playTime": 203, "mvSvcOpenDt": "20161212T00:00:00"}})PAGE"},
    {"http://www.pearvideo.com/video_1076290",
     R"PAGE(<html><body>
<h1 class="video-tt">Pear Video Title Here</h1>
<div class="summary">Pear description here</div>
<div class="date">2017-05-08 10:28:00</div>
<script>var sdUrl="https://cdn.example.com/pear-sd.mp4"; var hdUrl='https://cdn.example.com/pear-hd.mp4';</script>
</body></html>)PAGE"},
    {"http://www.pearvideo.com/video_1076291",
     R"PAGE(<html><body>
<h1 class="video-tt">Pear Video Title Here</h1>
<div class="summary">Pear description here</div>
<div class="date">2017-05-08 10:28:00</div>
</body></html>)PAGE"},
    {"https://de.bongacams.net/tools/amf.php",
     R"PAGE({"localData": {"videoServerUrl": "https://cdn.example.com/bonga"}, "performerData": {"username": "ClaireAshton", "displayName": "ClaireAshton", "loversCount": 1234}})PAGE"},
    {"https://goodgame.ru/api/4/users/TGW/stream",
     R"PAGE({"streamkey": "7998", "status": true, "title": "GoodGame Title", "channelkey": "JosephStalin", "id": 7998, "link": "https://goodgame.ru/TGW", "streamer": {"username": "TGW", "id": 2899}, "preview": "//hls.goodgame.ru/previews/7998_240.jpg", "viewers": 100, "followers": 500, "adult": true})PAGE"},
    {"https://raw.githubusercontent.com/pyvideo/data/master/pycon-us-2013/videos/become-a-logging-expert-in-30-minutes.json",
     R"PAGE({"id": 1234, "title": "Become a Logging Expert in 30 Minutes", "description": "Pyvideo description", "summary": "Pyvideo summary", "thumbnail_url": "https://cdn.example.com/pyvideo.jpg", "duration": 1800, "videos": [{"url": "https://www.youtube.com/watch?v=abc123def45", "type": "youtube"}, {"url": "https://cdn.example.com/pyvideo.mp4", "type": "mp4"}]})PAGE"},
    {"https://rest.arbeitsagentur.de/infosysbub/berufetv/pc/v1/film-metadata",
     R"PAGE({"metadaten": [{"miId": "DvKC3DUpMKvUZ_6fEnfg3u", "titel": "Volkswirtschaftslehre", "beschreibung": "BerufeTV description", "thumbnail": "https://cdn.example.com/berufe.jpg", "kategorie": "Studienberuf", "themengebiete": ["Studienfilm"]}]})PAGE"},
    {"https://d.video-cdn.net/play/player/8YRzUk6pTzmBdrsLe9Y88W/video/DvKC3DUpMKvUZ_6fEnfg3u",
     R"PAGE({"videoSources": {"html": {"auto": [{"source": "https://cdn.example.com/berufe.m3u8", "mimeType": "application/x-mpegURL"}], "720p": [{"source": "https://cdn.example.com/berufe-720.mp4", "mimeType": "video/mp4"}]}}, "videoMetaData": {"title": "Fallback Title"}, "duration": 602440, "videoTracks": [{"type": "SUBTITLES", "language": "de", "source": "https://cdn.example.com/berufe-de.vtt", "label": "Deutsch"}]})PAGE"},
    {"https://www.harpodeon.com/video/The_Smoking_Out_of_Bella_Butts/268068288",
     R"PAGE(<html><head>
<meta name="description" content="Harpodeon description here"/>
</head><body>
<div class="videoInfo"><h2>The Smoking Out of Bella Butts</h2><p>(Vitagraph Company of America, 1915)</p></div>
<script>
var hpBase = hpBase("https://cdn.example.com/hp/");
hpInjectVideo("vid123","720");
</script></body></html>)PAGE"},
    {"https://player.fm/series/chapo-trap-house/movie-mindset-33-casino-feat-felix.json",
     R"PAGE({"id": 478606546, "url": "https://cdn.example.com/playerfm.mp3?x=1", "title": "Movie Mindset 33 - Casino feat. Felix", "description": "<p>PlayerFm description here</p>", "duration": 6830, "image": {"url": "https://cdn.example.com/pf.jpg"}, "series": {"image": {"url": "https://cdn.example.com/pf-series.jpg"}, "author": "Chapo Trap House"}, "size": 123456, "publishedAt": 1745406000})PAGE"},
    {"https://umbrella.svc.screencastify.com/api/umbrellaService/watch/sYVkZip3quLKhHw4Ybk8",
     R"PAGE({"title": "Inserting and Aligning the Case Top and Bottom", "description": "Screencastify description", "userName": "Paul Gunn", "manifest": {"url": "https://cdn.example.com/sc.mpd", "hlsUrl": "https://cdn.example.com/sc.m3u8", "auth": {"query": "token=abc&sig=def"}}})PAGE"},
    {"https://www.zetland.dk/historie/sO9aq2MY-a81VP3BY-66e69",
     R"PAGE(<html><head>
<meta property="og:title" content="Zetland OG Title"/>
<meta property="og:description" content="Zetland OG description"/>
<meta property="og:image" content="https://zetland.imgix.net/og.jpg"/>
<meta name="author" content="Helle Fuusager"/>
<meta property="article:published_time" content="2024-01-16T10:00:00Z"/>
<script type="application/ld+json">{"@context": "https://schema.org", "@type": "AudioObject", "name": "Zetland LD Title", "description": "Zetland LD description", "uploadDate": "2024-01-16T10:00:00Z"}</script>
<script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"initialState": {"consume": {"story": {"story": {"story_content": {"content": {"title": "Afsnit 1: Zetland Title"}, "socialDescription": "Zetland social description", "meta": {"audioFiles": ["https://cdn.example.com/zetland.mp3"], "seriesId": "62d54630-e87b-4ab1-a255-8de58dbe1b14"}}, "sharer": {"name": "Helle Fuusager", "sharer_id": "a81VP3BY"}, "published_at": "2024-01-16T10:00:00Z", "revised_at": "2024-01-18T10:00:00Z"}}}}, "metaInfo": {"meta": {"title": "Zetland Meta Title", "description": "Zetland Meta description", "author": "Helle Fuusager"}, "ld": {"headline": "Zetland LD Headline", "description": "Zetland LD desc", "author": {"name": "Helle Fuusager", "url": "https://www.zetland.dk/skribent/a81VP3BY"}, "image": "https://zetland.imgix.net/2aafe500-b14e-11ee-bf83-65d5e1283a57/Zetland_Image_1.jpg", "dateModified": "2024-01-18T10:00:00Z", "datePublished": "2024-01-16T10:00:00Z", "dateCreated": "2024-01-16T09:00:00Z"}, "og": {"og:title": "Zetland OG2 Title", "og:description": "Zetland OG2 description", "og:image": "https://zetland.imgix.net/og2.jpg", "twitter:title": "Zetland TW Title", "twitter:description": "Zetland TW description", "twitter:image": "https://zetland.imgix.net/tw.jpg"}}}}}</script>
</head><body></body></html>)PAGE"},
    {"https://www.camsoda.com/lizzhopf",
     R"PAGE(<html><head>
<title>lizzhopf (lizzhopf) Nude on Cam. Free Live Sex Chat Room - CamSoda</title>
<meta name="description" content="Camsoda description here"/>
</head><body></body></html>)PAGE"},
    {"http://www.cultureunplugged.com/movie-data/cu-53662.json",
     R"PAGE({"url": "https://cdn.example.com/culture.mp4", "title": "The Next, Best West", "synopsis": "Culture description here", "producer": "Coldstream Creative", "duration": 2203, "views": 1234, "small_thumb": "https://cdn.example.com/culture-small.jpg", "large_thumb": "https://cdn.example.com/culture-large.jpg"})PAGE"},
    {"https://www.magellantv.com/watch/incas-the-new-story?type=v",
     R"PAGE(<html><head></head><body><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"reactContext": {"video": {"detail": {"title": "Incas: The New Story", "metadata": {"description": "Magellan description here"}, "duration": "51:00", "ratingCategory": "TV-14", "tags": ["Ancient History", "Archaeology", "Anthropology"], "manifests": [{"hls": "https://cdn.example.com/magellan.m3u8"}]}}, "series": {"currentEpisode": null}}}}}</script></body></html>)PAGE"},
    {"https://www.9news.com.au/videos/national/fair-trading-pulls-dozens-of-toys-from-shelves/clqgc7dvj000y0jnvfism0w5m",
     R"PAGE(<html><body><script>
var __INITIAL_STATE__ = {"videoIndex": {"currentVideo": {"brightcoveId": "6343717246112"}, "config": {"video": {"account": "664969388001"}}}, "article": []};
</script></body></html>)PAGE"},
    {"https://animemanga.popcorntv.it/guarda/food-wars-battaglie-culinarie-episodio-01/9183",
     R"PAGE(<html><head>
<meta property="og:title" content="Food Wars, Battaglie Culinarie | Episodio 01"/>
<meta property="og:image" content="https://cdn.example.com/popcorn.jpg"/>
<meta itemprop="uploadDate" content="2017-06-16T10:00:00Z"/>
<meta itemprop="duration" content="24"/>
<meta itemprop="interactionCount" content="5678"/>
</head><body>
<link itemprop="contentUrl" href="https://cdn.example.com/popcorn.m3u8"/>
<h1 itemprop="name">Food Wars, Battaglie Culinarie | Episodio 01</h1>
<article itemprop="description">PopcornTV description here</article>
</body></html>)PAGE"},
};

static const std::map<std::string, std::string> kPrefixes = {
    {"https://api.zype.com/videos?",
     R"PAGE({"response": [{"_id": "5c5a21e65d3c196e1c0020cc"}]})PAGE"},
    {"https://content.api.news/v3/videos/brightcove/",
     R"PAGE({"content": {"caption": "Incredible vision shows lava overflowing from Spain's La Palma volcano", "date": {"created": "2021-10-15T12:00:00Z"}}})PAGE"},
    {"http://apivideo.mocha.com.vn:8081/onMediaBackendBiz/mochavideo/getVideoDetail",
     R"PAGE({"data": {"videoDetail": {"id": 18694039, "slug": "chuyen-meo-gia-su-tu-thong-diep-cuoc-song", "name": "Chuyen meo gia su tu", "description": "Mocha description", "durationS": 70, "total_view": 100, "total_like": 5, "total_unlike": 1, "image_path_thumb": "https://cdn.example.com/mocha.jpg", "publish_time": 1652254203000, "isLive": false, "channels": [{"name": "Mocha", "id": 1, "numfollow": 10}], "categories": [{"categoryname": "Kids"}], "total_comment": 3, "list_resolution": [{"video_path": "https://cdn.example.com/mocha.m3u8"}], "original_path": "https://cdn.example.com/mocha.mp4"}}})PAGE"},
    {"https://api.gotostage.com/contents?ids=",
     R"PAGE([{"product": "GoToStage", "contentType": "recording", "productRefKey": "ref1", "title": "What is GoToStage?", "thumbnail": {"location": "https://cdn.example.com/gts.jpg"}, "duration": 93.924711, "category": "Webinar"}])PAGE"},
    {"https://api-registrations.logmeininc.com/registrations",
     R"PAGE({"registrationKey": "regkey1"})PAGE"},
    {"http://mas-e.cds1.yospace.com/mas/",
     R"PAGE([{"url": "https://cdn.example.com/reuters.m3u8", "method": "hls", "container": "mp4"}, {"url": "https://cdn.example.com/reuters.mp4", "method": "http", "container": "mp4"}, {"url": "https://cdn.example.com/reuters.3gp", "method": "mobile", "container": "3gp"}])PAGE"},
    {"http://www.reuters.com/assets/iframe/yovideo?videoId=",
     R"PAGE(<html><body><script>
Reuters.yovideo.drawPlayer({"title": "San Francisco police chief resigns", "flv": "http://vod.reuters.com/xyz,/1234567?f=7654321&x=1", "thumb": "https://cdn.example.com/reuters.jpg", "seconds": "120"});
</script></body></html>)PAGE"},
    {"https://beacon.tv/content/welcome-to-beacon",
     R"PAGE(<html><head></head><body><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"__APOLLO_STATE__": {"Content:welcome-to-beacon": {"slug": "welcome-to-beacon", "title": "Your home for Critical Role!", "description": "Beacon description here", "publishedAt": "2024-05-09T12:00:00Z", "contentType": "video", "contentVideo": {"video": {"videoData": "{\"playlist\": [{\"title\": \"JW Beacon Title\", \"description\": \"JW Beacon desc\", \"image\": \"https://cdn.jwplayer.com/v2/media/I4CkkEvN/poster.jpg?width=720\", \"duration\": 105.494, \"sources\": [{\"file\": \"https://cdn.example.com/beacon.m3u8\", \"type\": \"hls\"}]}]}"}}}}}}}</script></body></html>)PAGE"},
    {"https://camsoda.com/api/v1/video/vtoken/",
     R"PAGE({"stream_name": "lizzhopf_stream", "token": "tok123", "edge_servers": ["edge1.example.com", "edge2.example.com"]})PAGE"},
    {"https://www.pearvideo.com/videoStatus.jsp",
     R"PAGE({"systemTime": "1494275280000", "videoInfo": {"videos": {"srcUrl": "https://cdn.example.com/1494275280000-pear.mp4", "sdUrl": "https://cdn.example.com/pear-sd2.mp4", "hdUrl": ""}}})PAGE"},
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
        if (url == "https://uplynk.example.com/preplay/abc123")
            return FetchResult{"", "https://d1uplynk.example.com/preplay/abc123/index.m3u8?token=xyz"};
        if (url == "https://cdn.example.com/hnhh.mp3")
            return FetchResult{"", "https://cdn.example.com/hnhh-final.mp3"};
        auto it = kPages.find(url);
        if (it != kPages.end()) return FetchResult{it->second, url};
        for (const auto& [prefix, text] : kPrefixes) {
            if (url.rfind(prefix, 0) == 0) return FetchResult{text, url};
        }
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

static size_t arr_count(const Value& info, const char* key) {
    const Value* v = info.find(key);
    return (v && v->is_array()) ? v->as_array().size() : 0;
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
    // URL matching: every group7 extractor must match its URL.
    for (const auto& url : {
             "https://www.trunews.com/stream/will-democrats-stage-a-circus-during-president-trump-s-state-of-the-union-speech",
             "https://www.skynews.com.au/world-news/united-states/incredible-vision-shows-lava-overflowing-from-spains-la-palma-volcano/video/0f4c6243d6903502c01251f228b91a71",
             "http://www.tfo.org/en/universe/tfo-247/100463871/video-game-hackathon",
             "https://www.israelnationalnews.com/news/354520",
             "https://player.radiozet.pl/Podcasty/Nie-Ma-Za-Co/O-przedmiotach-szkolnych-ktore-przydaja-sie-w-zyciu",
             "https://www.foxsports.com/watch/play-612168c6700004b",
             "https://www.projectveritas.com/news/exclusive-inside-the-new-york-and-new-jersey-hospitals-battling-coronavirus",
             "https://www.amc.com/shows/dark-winds/videos/dark-winds-a-look-at-season-3--1072027",
             "https://www.cinetecamilano.it/film/1942",
             "http://www.hotnewhiphop.com/freddie-gibbs-lay-it-down-song.1435540.html",
             "http://video.mocha.com.vn/chuyen-meo-gia-su-tu-thong-diep-cuoc-song-v18694039",
             "https://www.gotostage.com/channel/8901680603948959494/recording/60bb55548d434f21b9ce4f0e225c4895/watch",
             "http://www.reuters.com/video/2016/05/20/san-francisco-police-chief-resigns?videoId=368575562",
             "https://beacon.tv/content/welcome-to-beacon",
             "https://www.ilpost.it/episodes/1-avis-akvasas-ka/",
             "http://vod.melon.com/video/detail2.htm?mvId=50158734",
             "http://www.pearvideo.com/video_1076290",
             "https://de.bongacams.net/claireashton",
             "https://goodgame.ru/TGW#autoplay",
             "http://pyvideo.org/pycon-us-2013/become-a-logging-expert-in-30-minutes.html",
             "https://web.arbeitsagentur.de/berufetv/studienberufe/wirtschaftswissenschaften/wirtschaftswissenschaften-volkswirtschaft/film;filmId=DvKC3DUpMKvUZ_6fEnfg3u",
             "https://www.harpodeon.com/video/The_Smoking_Out_of_Bella_Butts/268068288",
             "https://player.fm/series/chapo-trap-house/movie-mindset-33-casino-feat-felix",
             "https://watch.screencastify.com/v/sYVkZip3quLKhHw4Ybk8",
             "https://www.zetland.dk/historie/sO9aq2MY-a81VP3BY-66e69",
             "https://www.camsoda.com/lizzhopf",
             "http://www.cultureunplugged.com/documentary/watch-online/play/53662/The-Next--Best-West",
             "https://www.magellantv.com/watch/incas-the-new-story?type=v",
             "https://www.9news.com.au/videos/national/fair-trading-pulls-dozens-of-toys-from-shelves/clqgc7dvj000y0jnvfism0w5m",
             "https://animemanga.popcorntv.it/guarda/food-wars-battaglie-culinarie-episodio-01/9183",
         }) {
        CHECK(find_extractor(url) != nullptr);
    }
    // TruNews: Zype url_result.
    {
        auto info = extract_url("https://www.trunews.com/stream/will-democrats-stage-a-circus-during-president-trump-s-state-of-the-union-speech", ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("ie_key"), "Zype");
        CHECK_EQ(info.get_string("id"), "5c5a21e65d3c196e1c0020cc");
        CHECK(info.get_string("url").find("player.zype.com/embed/5c5a21e65d3c196e1c0020cc.js?api_key=") != std::string::npos);
    }
    // SkyNewsAU: BrightcoveNew url_transparent.
    {
        auto info = extract_url("https://www.skynews.com.au/world-news/united-states/incredible-vision-shows-lava-overflowing-from-spains-la-palma-volcano/video/0f4c6243d6903502c01251f228b91a71", ctx);
        CHECK_EQ(info.get_string("_type"), "url_transparent");
        CHECK_EQ(info.get_string("ie_key"), "BrightcoveNew");
        CHECK_EQ(info.get_string("url"), "https://players.brightcove.net/6277184925001/default_default/index.html?videoId=5348771529001");
        CHECK_EQ(info.get_string("title"), "Incredible vision shows lava overflowing from Spain's La Palma volcano");
        CHECK_EQ(info.get_string("upload_date"), "20211015");
    }
    // TFO: LimelightMedia url_transparent.
    {
        auto info = extract_url("http://www.tfo.org/en/universe/tfo-247/100463871/video-game-hackathon", ctx);
        CHECK_EQ(info.get_string("_type"), "url_transparent");
        CHECK_EQ(info.get_string("ie_key"), "LimelightMedia");
        CHECK_EQ(info.get_string("url"), "limelight:media:tfo-llid-123");
        CHECK_EQ(info.get_string("id"), "100463871");
        CHECK_EQ(info.get_string("title"), "Video Game Hackathon");
        CHECK_EQ(info.get_string("description"), "TFO description here");
        CHECK_EQ(info_num(info, "duration"), 1234);
        CHECK_EQ(info_num(info, "season_number"), 1);
        CHECK_EQ(info_num(info, "episode_number"), 2);
        CHECK_EQ(info.get_string("series"), "TFO 24/7");
    }
    // IsraelNationalNews: playlist of Youtube url_results.
    {
        auto info = extract_url("https://www.israelnationalnews.com/news/354520", ctx);
        CHECK_EQ(info.get_string("_type"), "playlist");
        CHECK_EQ(info.get_string("id"), "354520");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry(info, 0).get_string("_type"), "url");
        CHECK_EQ(entry(info, 0).get_string("ie_key"), "Youtube");
        CHECK_EQ(entry(info, 0).get_string("url"), "https://www.youtube.com/watch?v=jA84wQhVvg8");
        CHECK_EQ(entry(info, 1).get_string("url"), "https://www.youtube.com/watch?v=dQw4w9WgXcQ");
    }
    // RadioZetPodcast.
    {
        auto info = extract_url("https://player.radiozet.pl/Podcasty/Nie-Ma-Za-Co/O-przedmiotach-szkolnych-ktore-przydaja-sie-w-zyciu", ctx);
        CHECK_EQ(info.get_string("id"), "42154");
        CHECK_EQ(info.get_string("title"), "O przedmiotach szkolnych, ktore przydaja sie w zyciu");
        CHECK_EQ(info.get_string("description"), "RadioZet description here");
        CHECK_EQ(info_num(info, "release_timestamp"), 1592985480);
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/rz.mp3");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/rz.png");
        CHECK_EQ(info_num(info, "duration"), 83);
        CHECK_EQ(info.get_string("series"), "Nie Ma Za Co");
        CHECK_EQ(info.get_string("creator"), "Katarzyna Pakosinska");
    }
    // FoxSports: UplynkPreplay url_transparent with smuggled Origin.
    {
        auto info = extract_url("https://www.foxsports.com/watch/play-612168c6700004b", ctx);
        CHECK_EQ(info.get_string("_type"), "url_transparent");
        CHECK_EQ(info.get_string("ie_key"), "UplynkPreplay");
        CHECK(info.get_string("url").find("https://d1uplynk.example.com/preplay/abc123/index.m3u8?token=xyz") != std::string::npos);
        CHECK_EQ(info.get_string("display_id"), "play-612168c6700004b");
        CHECK_EQ(info.get_string("title"), "FoxSports API Title");
        CHECK_EQ(info.get_string("description"), "FoxSports API description");
        CHECK_EQ(info_num(info, "duration"), 31.7317);
        CHECK_EQ(info_num(info, "timestamp"), 1670234400);
        CHECK_EQ(arr_count(info, "_old_archive_ids"), 1u);
        CHECK_EQ(arr_str(info, "_old_archive_ids", 0), "foxsports play-612168c6700004b");
    }
    // ProjectVeritas: Mux m3u8.
    {
        auto info = extract_url("https://www.projectveritas.com/news/exclusive-inside-the-new-york-and-new-jersey-hospitals-battling-coronavirus", ctx);
        CHECK_EQ(info.get_string("id"), "51910aab-365a-5cf1-88f2-8eb1ca5fd3c6");
        CHECK_EQ(info.get_string("title"), "Exclusive: Inside The New York and New Jersey Hospitals Battling Coronavirus");
        CHECK_EQ(info.get_string("upload_date"), "20200327");
        CHECK(info.get_string("thumbnail").find("images.example.com/pv.jpg") != std::string::npos);
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://stream.mux.com/pvplay123.m3u8");
    }
    // AMCNetworks: BrightcoveNew url_result.
    {
        auto info = extract_url("https://www.amc.com/shows/dark-winds/videos/dark-winds-a-look-at-season-3--1072027", ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("ie_key"), "BrightcoveNew");
        CHECK_EQ(info.get_string("id"), "6369261343112");
        CHECK_EQ(info.get_string("url"), "https://players.brightcove.net/6240731308001/player123_default/index.html?videoId=6369261343112");
    }
    // CinetecaMilano.
    {
        auto info = extract_url("https://www.cinetecamilano.it/film/1942", ctx);
        CHECK_EQ(info.get_string("id"), "1942");
        CHECK_EQ(info.get_string("title"), "Il draghetto Grisu (4 episodi)");
        CHECK_EQ(info.get_string("description"), "Cineteca description here");
        CHECK_EQ(info_num(info, "duration"), 11300400.0);
        CHECK_EQ(info_num(info, "release_timestamp"), 1643450400);
        CHECK_EQ(info_num(info, "modified_timestamp"), 1589965200);
        CHECK_EQ(info.get_string("thumbnail"), "https://www.cinetecamilano.it/storage/thumb.png");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/cine.m3u8");
    }
    // HotNewHipHop: base64 audio path, redirect to final mp3.
    {
        auto info = extract_url("http://www.hotnewhiphop.com/freddie-gibbs-lay-it-down-song.1435540.html", ctx);
        CHECK_EQ(info.get_string("id"), "1435540");
        CHECK_EQ(info.get_string("title"), "Freddie Gibbs - Lay It Down");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/hnhh.jpg");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/hnhh-final.mp3");
    }
    // MochaVideo.
    {
        auto info = extract_url("http://video.mocha.com.vn/chuyen-meo-gia-su-tu-thong-diep-cuoc-song-v18694039", ctx);
        CHECK_EQ(info.get_string("id"), "18694039");
        CHECK_EQ(info.get_string("display_id"), "chuyen-meo-gia-su-tu-thong-diep-cuoc-song");
        CHECK_EQ(info.get_string("title"), "Chuyen meo gia su tu");
        CHECK_EQ(info_num(info, "duration"), 70);
        CHECK_EQ(info_num(info, "timestamp"), 1652254203);
        CHECK_EQ(info_num(info, "view_count"), 100);
        CHECK_EQ(info_num(info, "like_count"), 5);
        CHECK_EQ(info_num(info, "dislike_count"), 1);
        CHECK_EQ(info_num(info, "comment_count"), 3);
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/mocha.jpg");
        CHECK_EQ(arr_str(info, "categories", 0), "Kids");
        CHECK(info_is_null(info, "channel"));
        CHECK(info_is_null(info, "channel_id"));
        CHECK(info_is_null(info, "channel_follower_count"));
        CHECK(fmt_by_url(info, "mocha.m3u8") != nullptr);
        CHECK(fmt_by_url(info, "mocha.mp4") != nullptr);
    }
    // GoToStage.
    {
        auto info = extract_url("https://www.gotostage.com/channel/8901680603948959494/recording/60bb55548d434f21b9ce4f0e225c4895/watch", ctx);
        CHECK_EQ(info.get_string("id"), "60bb55548d434f21b9ce4f0e225c4895");
        CHECK_EQ(info.get_string("title"), "What is GoToStage?");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/gts.mp4");
        CHECK_EQ(info.get_string("ext"), "mp4");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/gts.jpg");
        CHECK_EQ(info_num(info, "duration"), 93.924711);
        CHECK_EQ(arr_str(info, "categories", 0), "Webinar");
    }
    // Reuters.
    {
        auto info = extract_url("http://www.reuters.com/video/2016/05/20/san-francisco-police-chief-resigns?videoId=368575562", ctx);
        CHECK_EQ(info.get_string("id"), "368575562");
        CHECK_EQ(info.get_string("title"), "San Francisco police chief resigns");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/reuters.jpg");
        CHECK_EQ(info_num(info, "duration"), 120);
        const Value* hls = fmt_by_url(info, "reuters.m3u8");
        CHECK(hls != nullptr);
        if (hls) CHECK_EQ(hls->get_string("format_id"), "hls");
        const Value* mp4 = fmt_by_url(info, "reuters.mp4");
        CHECK(mp4 != nullptr);
        if (mp4) {
            CHECK_EQ(mp4->get_string("format_id"), "mp4");
            CHECK_EQ(mp4->get_string("container"), "mp4");
        }
        const Value* gp = fmt_by_url(info, "reuters.3gp");
        CHECK(gp != nullptr);
        if (gp) CHECK_EQ(gp->get_string("format_id"), "3gp");
    }
    // BeaconTv.
    {
        auto info = extract_url("https://beacon.tv/content/welcome-to-beacon", ctx);
        CHECK_EQ(info.get_string("id"), "welcome-to-beacon");
        CHECK_EQ(info.get_string("title"), "Your home for Critical Role!");
        CHECK_EQ(info.get_string("description"), "Beacon description here");
        CHECK_EQ(info_num(info, "timestamp"), 1715256000);
        CHECK_EQ(info_num(info, "duration"), 105.494);
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.jwplayer.com/v2/media/I4CkkEvN/poster.jpg?width=720");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/beacon.m3u8");
    }
    // IlPost.
    {
        auto info = extract_url("https://www.ilpost.it/episodes/1-avis-akvasas-ka/", ctx);
        CHECK_EQ(info.get_string("id"), "2972047");
        CHECK_EQ(info.get_string("display_id"), "1-avis-akvasas-ka");
        CHECK_EQ(info.get_string("series_id"), "235598");
        CHECK_EQ(info.get_string("vcodec"), "none");
        CHECK_EQ(info.get_string("title"), "1. Avis akvasas ka");
        CHECK_EQ(info.get_string("description"), "IlPost description");
        CHECK_EQ(info.get_string("url"), "https://www.ilpost.it/wp-content/uploads/2023/12/28/1703781217-l-invasione-pt1-v6.mp3");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/ilpost.jpg");
        CHECK_EQ(info_num(info, "timestamp"), 1703835014);
        CHECK_EQ(info_num(info, "duration"), 2495.0);
        CHECK_EQ(info.get_string("availability"), "public");
    }
    // MelonVOD.
    {
        auto info = extract_url("http://vod.melon.com/video/detail2.htm?mvId=50158734", ctx);
        CHECK_EQ(info.get_string("id"), "50158734");
        CHECK_EQ(info.get_string("title"), "Jessica 'Wonderland' MV Making Film");
        CHECK_EQ(info.get_string("artist"), "Jessica");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.melon.com/img/melon.jpg");
        CHECK_EQ(info.get_string("upload_date"), "20161212");
        CHECK_EQ(info_num(info, "duration"), 203);
        const Value* hls = fmt_by_url(info, "melon.m3u8");
        CHECK(hls != nullptr);
        CHECK_EQ(hls->get_string("format_id"), "hls");
    }
    // PearVideo: normal path (sd + hd).
    {
        auto info = extract_url("http://www.pearvideo.com/video_1076290", ctx);
        CHECK_EQ(info.get_string("id"), "1076290");
        CHECK_EQ(info.get_string("title"), "Pear Video Title Here");
        CHECK_EQ(info.get_string("description"), "Pear description here");
        CHECK_EQ(info_num(info, "timestamp"), 1494239280);
        const Value* sd = fmt_by_url(info, "pear-sd.mp4");
        CHECK(sd != nullptr);
        if (sd) CHECK_EQ(info_num(*sd, "quality"), 3);
        const Value* hd = fmt_by_url(info, "pear-hd.mp4");
        CHECK(hd != nullptr);
        if (hd) CHECK_EQ(info_num(*hd, "quality"), 5);
    }
    // PearVideo: videoStatus.jsp fallback path.
    {
        auto info = extract_url("http://www.pearvideo.com/video_1076291", ctx);
        CHECK_EQ(info.get_string("id"), "1076291");
        CHECK(fmt_by_url(info, "cont-1076291-pear.mp4") != nullptr);
        CHECK(fmt_by_url(info, "pear-sd2.mp4") != nullptr);
    }
    // BongaCams.
    {
        auto info = extract_url("https://de.bongacams.net/claireashton", ctx);
        CHECK_EQ(info.get_string("id"), "claireashton");
        CHECK_EQ(info.get_string("title"), "ClaireAshton");
        CHECK_EQ(info.get_string("uploader"), "ClaireAshton");
        CHECK_EQ(info.get_string("uploader_id"), "ClaireAshton");
        CHECK_EQ(info_num(info, "like_count"), 1234);
        CHECK_EQ(info_num(info, "age_limit"), 18);
        const Value* hls = fmt_by_url(info, "stream_ClaireAshton/playlist.m3u8");
        CHECK(hls != nullptr);
        CHECK_EQ(hls->get_string("format_id"), "hls");
    }
    // GoodGame.
    {
        auto info = extract_url("https://goodgame.ru/TGW#autoplay", ctx);
        CHECK_EQ(info.get_string("id"), "7998");
        CHECK_EQ(info.get_string("title"), "GoodGame Title");
        CHECK_EQ(info.get_string("channel"), "JosephStalin");
        CHECK_EQ(info.get_string("channel_id"), "7998");
        CHECK_EQ(info.get_string("channel_url"), "https://goodgame.ru/TGW");
        CHECK_EQ(info.get_string("uploader"), "TGW");
        CHECK_EQ(info.get_string("uploader_id"), "2899");
        CHECK_EQ(info.get_string("thumbnail"), "https://hls.goodgame.ru/previews/7998_240.jpg");
        CHECK_EQ(info_num(info, "concurrent_view_count"), 100);
        CHECK_EQ(info_num(info, "channel_follower_count"), 500);
        CHECK_EQ(info_num(info, "age_limit"), 18);
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://hls.goodgame.ru/manifest/7998_master.m3u8");
    }
    // Pyvideo: playlist with a Youtube url_result and a direct entry.
    {
        auto info = extract_url("http://pyvideo.org/pycon-us-2013/become-a-logging-expert-in-30-minutes.html", ctx);
        CHECK_EQ(info.get_string("_type"), "playlist");
        CHECK_EQ(info.get_string("id"), "become-a-logging-expert-in-30-minutes");
        CHECK_EQ(entry_count(info), 2u);
        CHECK_EQ(entry(info, 0).get_string("_type"), "url");
        CHECK_EQ(entry(info, 0).get_string("ie_key"), "Youtube");
        CHECK_EQ(entry(info, 0).get_string("url"), "https://www.youtube.com/watch?v=abc123def45");
        CHECK_EQ(entry(info, 1).get_string("id"), "1234");
        CHECK_EQ(entry(info, 1).get_string("url"), "https://cdn.example.com/pyvideo.mp4");
        CHECK_EQ(entry(info, 1).get_string("title"), "Become a Logging Expert in 30 Minutes");
        CHECK_EQ(entry(info, 1).get_string("description"), "Pyvideo description");
        CHECK_EQ(entry(info, 1).get_string("thumbnail"), "https://cdn.example.com/pyvideo.jpg");
        CHECK_EQ(info_num(entry(info, 1), "duration"), 1800);
    }
    // BerufeTV.
    {
        auto info = extract_url("https://web.arbeitsagentur.de/berufetv/studienberufe/wirtschaftswissenschaften/wirtschaftswissenschaften-volkswirtschaft/film;filmId=DvKC3DUpMKvUZ_6fEnfg3u", ctx);
        CHECK_EQ(info.get_string("id"), "DvKC3DUpMKvUZ_6fEnfg3u");
        CHECK_EQ(info.get_string("title"), "Volkswirtschaftslehre");
        CHECK_EQ(info.get_string("description"), "BerufeTV description");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/berufe.jpg");
        CHECK_EQ(info_num(info, "duration"), 602.44);
        CHECK_EQ(arr_str(info, "categories", 0), "Studienberuf");
        CHECK_EQ(arr_str(info, "tags", 0), "Studienfilm");
        CHECK(fmt_by_url(info, "berufe.m3u8") != nullptr);
        CHECK(fmt_by_url(info, "berufe-720.mp4") != nullptr);
        const Value* subs = info.find("subtitles");
        CHECK(subs != nullptr);
        const Value* de = subs->find("de");
        CHECK(de != nullptr && de->is_array() && !de->as_array().empty());
        if (de && de->is_array() && !de->as_array().empty()) {
            CHECK_EQ(de->as_array()[0].get_string("url"), "https://cdn.example.com/berufe-de.vtt");
            CHECK_EQ(de->as_array()[0].get_string("name"), "Deutsch");
        }
    }
    // Harpodeon.
    {
        auto info = extract_url("https://www.harpodeon.com/video/The_Smoking_Out_of_Bella_Butts/268068288", ctx);
        CHECK_EQ(info.get_string("id"), "268068288");
        CHECK_EQ(info.get_string("title"), "The Smoking Out of Bella Butts");
        CHECK_EQ(info.get_string("creator"), "Vitagraph Company of America");
        CHECK_EQ(info_num(info, "release_year"), 1915);
        CHECK_EQ(info.get_string("description"), "Harpodeon description here");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/hp/vid123_720.mp4");
        const Value* headers = info.find("http_headers");
        CHECK(headers != nullptr);
        const Value* ref = headers->find("Referer");
        CHECK(ref != nullptr);
        CHECK_EQ(ref->as_string(), "https://www.harpodeon.com/video/The_Smoking_Out_of_Bella_Butts/268068288");
    }
    // PlayerFm.
    {
        auto info = extract_url("https://player.fm/series/chapo-trap-house/movie-mindset-33-casino-feat-felix", ctx);
        CHECK_EQ(info.get_string("id"), "478606546");
        CHECK_EQ(info.get_string("display_id"), "movie-mindset-33-casino-feat-felix");
        CHECK_EQ(info.get_string("title"), "Movie Mindset 33 - Casino feat. Felix");
        CHECK_EQ(info.get_string("description"), "PlayerFm description here");
        CHECK_EQ(info_num(info, "duration"), 6830);
        CHECK_EQ(info_num(info, "filesize"), 123456);
        CHECK_EQ(info_num(info, "timestamp"), 1745406000);
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/pf.jpg");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/playerfm.mp3?x=1");
        CHECK_EQ(arr_str(info, "creators", 0), "Chapo Trap House");
        CHECK_EQ(info.get_string("vcodec"), "none");
    }
    // Screencastify.
    {
        auto info = extract_url("https://watch.screencastify.com/v/sYVkZip3quLKhHw4Ybk8", ctx);
        CHECK_EQ(info.get_string("id"), "sYVkZip3quLKhHw4Ybk8");
        CHECK_EQ(info.get_string("title"), "Inserting and Aligning the Case Top and Bottom");
        CHECK_EQ(info.get_string("description"), "Screencastify description");
        CHECK_EQ(info.get_string("uploader"), "Paul Gunn");
        CHECK_EQ(info.get_string("extra_param_to_segment_url"), "token=abc&sig=def");
        const Value* dash = fmt_by_url(info, "sc.mpd?sig=def&token=abc");
        CHECK(dash != nullptr);
        if (dash) {
            CHECK_EQ(dash->get_string("format_id"), "dash-v720");
            CHECK_EQ(info_num(*dash, "width"), 1280);
            CHECK_EQ(info_num(*dash, "height"), 720);
        }
        const Value* dash360 = fmt_by_url(info, "sc.mpd?sig=def&token=abc");
        CHECK(dash360 != nullptr);
        const Value* hls = fmt_by_url(info, "sc.m3u8?sig=def&token=abc");
        CHECK(hls != nullptr);
        if (hls) CHECK_EQ(hls->get_string("format_id"), "hls");
    }
    // ZetlandDKArticle.
    {
        auto info = extract_url("https://www.zetland.dk/historie/sO9aq2MY-a81VP3BY-66e69", ctx);
        CHECK_EQ(info.get_string("id"), "sO9aq2MY-a81VP3BY-66e69");
        CHECK_EQ(info.get_string("title"), "Afsnit 1: Zetland Title");
        CHECK_EQ(info.get_string("description"), "Zetland Meta description");
        CHECK_EQ(info.get_string("uploader"), "Helle Fuusager");
        CHECK_EQ(info.get_string("uploader_id"), "a81VP3BY");
        CHECK_EQ(info.get_string("uploader_url"), "https://www.zetland.dk/skribent/a81VP3BY");
        CHECK_EQ(info.get_string("series_id"), "62d54630-e87b-4ab1-a255-8de58dbe1b14");
        CHECK_EQ(info_num(info, "release_timestamp"), 1705399200);
        CHECK_EQ(info_num(info, "modified_timestamp"), 1705572000);
        CHECK_EQ(info_num(info, "timestamp"), 1705395600);
        CHECK_EQ(info.get_string("thumbnail"), "https://zetland.imgix.net/2aafe500-b14e-11ee-bf83-65d5e1283a57/Zetland_Image_1.jpg");
        CHECK_EQ(info.get_string("vcodec"), "none");
        const Value* mp3 = fmt_by_url(info, "zetland.mp3");
        CHECK(mp3 != nullptr);
        if (mp3) CHECK_EQ(mp3->get_string("vcodec"), "none");
    }
    // Camsoda.
    {
        auto info = extract_url("https://www.camsoda.com/lizzhopf", ctx);
        CHECK_EQ(info.get_string("id"), "lizzhopf");
        CHECK_EQ(info.get_string("title"), "lizzhopf (lizzhopf) Nude on Cam. Free Live Sex Chat Room - CamSoda");
        CHECK_EQ(info.get_string("description"), "Camsoda description here");
        CHECK_EQ(info_num(info, "age_limit"), 18);
        const Value* hls = fmt_by_url(info, "edge1.example.com/lizzhopf_stream_v1/index.m3u8?token=tok123");
        CHECK(hls != nullptr);
        if (hls) CHECK_EQ(hls->get_string("format_id"), "hls");
    }
    // CultureUnplugged.
    {
        auto info = extract_url("http://www.cultureunplugged.com/documentary/watch-online/play/53662/The-Next--Best-West", ctx);
        CHECK_EQ(info.get_string("id"), "53662");
        CHECK_EQ(info.get_string("display_id"), "The-Next--Best-West");
        CHECK_EQ(info.get_string("title"), "The Next, Best West");
        CHECK_EQ(info.get_string("description"), "Culture description here");
        CHECK_EQ(info.get_string("creator"), "Coldstream Creative");
        CHECK_EQ(info_num(info, "duration"), 2203);
        CHECK_EQ(info_num(info, "view_count"), 1234);
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/culture.mp4");
        const Value* thumbs = info.find("thumbnails");
        CHECK(thumbs != nullptr && thumbs->is_array() && thumbs->as_array().size() == 2u);
        CHECK_EQ(thumbs->as_array()[0].get_string("url"), "https://cdn.example.com/culture-small.jpg");
        CHECK_EQ(info_num(thumbs->as_array()[0], "preference"), 0);
        CHECK_EQ(thumbs->as_array()[1].get_string("url"), "https://cdn.example.com/culture-large.jpg");
        CHECK_EQ(info_num(thumbs->as_array()[1], "preference"), 1);
    }
    // MagellanTV.
    {
        auto info = extract_url("https://www.magellantv.com/watch/incas-the-new-story?type=v", ctx);
        CHECK_EQ(info.get_string("id"), "incas-the-new-story");
        CHECK_EQ(info.get_string("title"), "Incas: The New Story");
        CHECK_EQ(info.get_string("description"), "Magellan description here");
        CHECK_EQ(info_num(info, "duration"), 3060);
        CHECK_EQ(info_num(info, "age_limit"), 14);
        CHECK_EQ(arr_str(info, "tags", 0), "Ancient History");
        CHECK_EQ(arr_str(info, "tags", 1), "Archaeology");
        CHECK_EQ(arr_str(info, "tags", 2), "Anthropology");
        const Value* hls = fmt_by_url(info, "magellan.m3u8");
        CHECK(hls != nullptr);
        if (hls) CHECK_EQ(hls->get_string("format_id"), "hls");
    }
    // NineNews: BrightcoveNew url_result.
    {
        auto info = extract_url("https://www.9news.com.au/videos/national/fair-trading-pulls-dozens-of-toys-from-shelves/clqgc7dvj000y0jnvfism0w5m", ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("ie_key"), "BrightcoveNew");
        CHECK_EQ(info.get_string("id"), "6343717246112");
        CHECK_EQ(info.get_string("url"), "https://players.brightcove.net/664969388001/default_default/index.html?videoId=6343717246112");
    }
    // PopcornTV.
    {
        auto info = extract_url("https://animemanga.popcorntv.it/guarda/food-wars-battaglie-culinarie-episodio-01/9183", ctx);
        CHECK_EQ(info.get_string("id"), "9183");
        CHECK_EQ(info.get_string("display_id"), "food-wars-battaglie-culinarie-episodio-01");
        CHECK_EQ(info.get_string("title"), "Food Wars, Battaglie Culinarie | Episodio 01");
        CHECK_EQ(info.get_string("description"), "PopcornTV description here");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/popcorn.jpg");
        CHECK_EQ(info_num(info, "timestamp"), 1497607200);
        CHECK_EQ(info_num(info, "duration"), 1440);
        CHECK_EQ(info_num(info, "view_count"), 5678);
        const Value* hls = fmt_by_url(info, "popcorn.m3u8");
        CHECK(hls != nullptr);
        if (hls) CHECK_EQ(hls->get_string("format_id"), "hls");
    }
    return test_finish("extractors_group7");
}
