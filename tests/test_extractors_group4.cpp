// Tests for src/extractors_group4.cpp (32 site extractors).
// The fetcher serves canned pages, so no real site is contacted.
// Fixtures are minimal pages containing exactly what each Python
// _real_extract reads (see yt-dlp-src/yt_dlp/extractor/*.py); expected
// values are from cpp/scripts/oracle_group4.py.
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

static const char* kM3u8Master = R"M3U8(#EXTM3U
#EXT-X-VERSION:3
#EXT-X-STREAM-INF:BANDWIDTH=800000,RESOLUTION=640x360,CODECS="avc1.4d401e,mp4a.40.2"
gs-low.m3u8
#EXT-X-STREAM-INF:BANDWIDTH=2500000,RESOLUTION=1280x720,CODECS="avc1.64001f,mp4a.40.2"
gs-high.m3u8
)M3U8";

static const std::map<std::string, std::string> kPages = {
    {"https://www.shiey.com/videos/v/train-journey-to-edge-of-serbia-ep-2",
     R"PAGE(<html><body><div data-controller="VideoEmbed" data-config-embed-video="{&quot;oembedHtml&quot;: &quot;&lt;iframe src=\&quot;https://player.vimeo.com/video/1103409448\&quot;&gt;&lt;/iframe&gt;&quot;}"></div></body></html>)PAGE"},
    {"http://footyroom.com/matches/79922154/hull-city-vs-chelsea/review",
     R"PAGE(<html><head><meta property="og:title" content="VIDEO Hull City 0 - 2 Chelsea"/></head><body><script>DataStore.media = [{"payload": "<iframe src=\"https://streamable.com/dnd1\"></iframe>"}, {"payload": "<iframe src=\"https://streamable.com/moo\"></iframe>"}];</script></body></html>)PAGE"},
    {"https://live.aliexpress.com/live/2800002704436634",
     R"PAGE(<html><body><script>runParams = {"title": "CASIMA7.22", "replyStreamUrl": "https://cdn.example.com/ali.m3u8", "coverUrl": "https://cdn.example.com/ali.jpg", "followBar": {"name": "CASIMA Official Store"}, "startTimeLong": 1500717600000}; var x = 1;</script></body></html>)PAGE"},
    {"http://hypem.com/track/1v6ga/BODYWORK+-+TAME",
     R"PAGE(<html><body><script type="application/json" id="displayList-data">{"tracks": [{"id": "1v6ga", "song": "Tame", "artist": "BODYWORK", "time": 200, "ts": 1371810457, "key": "abc123"}]}</script></body></html>)PAGE"},
    {"http://hypem.com/serve/source/1v6ga/abc123",
     R"JSON({"url": "https://cdn.example.com/hypem.mp3"})JSON"},
    {"http://www.historicfilms.com/tapes/4728",
     R"PAGE(<html><head><meta property="og:title" content="Historic Films: GP-7"/><meta property="og:description" content="Historic desc"/><meta name="thumbnailUrl" content="https://cdn.example.com/hist.jpg"/><meta name="duration" content="34:56"/></head><body><div class="tapeId">4728</div></body></html>)PAGE"},
    {"https://api.reverbnation.com/song/16965047",
     R"JSON({"name": "MONA LISA", "url": "https://cdn.example.com/reverb.mp3", "artist": {"name": "ALKILADOS", "id": 216429}, "thumbnail": "https://cdn.example.com/reverb-thumb.jpg", "image": "https://cdn.example.com/reverb-img.jpg"})JSON"},
    {"https://player.megaphone.fm/ABC123",
     R"PAGE(<html><head><meta property="og:audio:title" content="Test Episode"/><meta property="og:audio:artist" content="Test Author"/><meta property="og:image" content="https://cdn.example.com/meg.jpg"/></head><body><script>var episode = {"mediaUrl": "//cdn.example.com/meg.mp3", "duration": 1234};</script></body></html>)PAGE"},
    {"https://www.fc-zenit.ru/video/12345",
     R"PAGE(<html><body><script>config = {foo: 1, video_id: 'msi123'};</script></body></html>)PAGE"},
    {"http://player.fc-zenit.ru/msi/video?video=msi123",
     R"JSON({"data": {"name": "Zenit Test", "preview": "https://cdn.example.com/zen.jpg", "duration": 95.5, "date": 1700000000, "qualities": [{"label": "720", "url": "https://cdn.example.com/zen720.mp4"}, {"label": "360", "url": "https://cdn.example.com/zen360.mp4"}, {"label": "no-url"}], "tags": [{"label": "football"}, {"label": "zenit"}, {}]}})JSON"},
    {"https://www.tele-task.de/archive/video/html5/1234",
     R"PAGE(<html><body><a itemprop="name">TeleTask Lecture</a><table><tr><td>Date:</td><td>15.01.2024</td></tr></table><video class="mp4"><source src="https://cdn.example.com/tt.mp4"></video><video class="webm"><source src="https://cdn.example.com/tt.webm"></video></body></html>)PAGE"},
    {"https://movingimage.nls.uk/film/12345",
     R"PAGE(<html><body><script>file: "https://cdn.example.com/mi.m3u8", image: 'https://cdn.example.com/mi.jpg'</script><span class="field_title">Title:</span> <span class="field_content">(Test Film)</span><span class="field_title">Description:</span> <span class="field_content">Moving desc</span><span class="field_title">Running time:</span> <span class="field_content">12:34</span></body></html>)PAGE"},
    {"http://www.godtube.com/resource/mediaplayer/abc123.xml",
     R"XML(<config><file>https://cdn.example.com/god.mp4</file><author>Preacher</author><date>2024-01-15T10:00:00</date><duration>5:30</duration><image>https://cdn.example.com/god.jpg</image></config>)XML"},
    {"http://www.godtube.com/media/xml/?v=abc123",
     R"XML(<media><title>GodTube Sermon</title></media>)XML"},
    {"https://www.huajiao.com/l/123456",
     R"PAGE(<html><head><meta name="description" content="Huajiao desc"/></head><body><script>var feed = {"feed": {"formated_title": "Huajiao Live", "duration": "01:02:03", "image": "https://cdn.example.com/hj.jpg", "m3u8": "https://cdn.example.com/hj.m3u8"}, "author": {"nickname": "Host", "uid": "789"}, "creatime": "2024-01-15 10:00:00"};</script></body></html>)PAGE"},
    {"http://player.m6web.fr/v1/player/clubic/12345.html",
     R"PAGE(<html><body><script>
M6.Player.config = {"videoInfo": {"title": "Clubic Test", "description": "<p>Clubic desc</p>"}, "sources": [{"streamQuality": "sd", "src": "https://cdn.example.com/clubic-sd.mp4"}, {"streamQuality": "hq", "src": "https://cdn.example.com/clubic-hq.mp4"}], "poster": "https://cdn.example.com/clubic.jpg"};
</script></body></html>)PAGE"},
    {"https://m.qtfm.cn/vchannels/123/programs/456/",
     R"PAGE(<html><body><script>window.__initStores = {"ProgramStore": {"programInfo": {"title": "QT Program", "audioUrl": "https://cdn.example.com/qt.m4a"}, "channelInfo": {"title": "QT Channel"}, "podcasterInfo": {"podcaster": {"nickname": "QT Host"}}}};</script></body></html>)PAGE"},
    {"https://krasview.ru/video/789",
     R"PAGE(<html><head><meta property="og:title" content="KrasView Test"/><meta property="og:description" content="KV desc"/><meta property="og:video:width" content="640"/><meta property="og:video:height" content="360"/></head><body><script>video_Init({"url": "https://cdn.example.com/kv.mp4", "image": "https://cdn.example.com/kv.jpg", "duration": "300"})</script></body></html>)PAGE"},
    {"http://www.t-online.de/tv/id_12345/tid_json_video",
     R"JSON({"subtitle": "T-Online Test", "description": "TO desc", "duration": 120, "assets": [{"type": "mp4", "profile": "high", "source": "https://cdn.example.com/to-high.mp4"}, {"type": "mp4", "profile": "low", "source2": "https://cdn.example.com/to-low.mp4"}, {"type": "mp4"}], "images": [{"source": "https://cdn.example.com/to.jpg"}, {}]})JSON"},
    {"https://www.56.com/v_sohu.html",
     R"PAGE(<html><body><script>var sohuVideoInfo = {"url": "https://cdn.example.com/sohu.mp4"};</script></body></html>)PAGE"},
    {"https://www.56.com/v_12345.html",
     R"PAGE(<html><body><p>no sohu info here</p></body></html>)PAGE"},
    {"http://vxml.56.com/json/12345/",
     R"JSON({"info": {"vid": "v999", "Subject": "56 Test", "duration": "120000", "rfiles": [{"type": "mp4", "filesize": "12345", "url": "https://cdn.example.com/56.mp4"}], "bimg": "https://cdn.example.com/56.jpg"}})JSON"},
    {"https://tass.ru/test/12345",
     R"PAGE(<html><head><meta property="og:title" content="Tass Test"/><meta property="og:description" content="Tass desc"/><meta property="og:image" content="https://cdn.example.com/tass.jpg"/></head><body><script>sources: [{"file": "https://cdn.example.com/tass-hd.mp4", "label": "hd"}, {"file": "https://cdn.example.com/tass-sd.mp4", "label": "sd"}, {"file": "https://example.com/other.avi", "label": "sd"}]</script></body></html>)PAGE"},
    {"https://theintercept.com/fieldofvision/test-video",
     R"PAGE(<html><body><script>initialStoreTree = {"resources": {"posts": {"1": {"slug": "test-video", "fov_videoid": "jw12345678", "ID": 999, "title": "Intercept Test", "excerpt": "IC desc", "date": "2024-01-15T10:00:00", "comments_number": 42}}}};</script></body></html>)PAGE"},
    {"https://www.businessinsider.com/test-article",
     R"PAGE(<html><body><div data-media-id="AbCdEfGh"></div></body></html>)PAGE"},
    {"http://app.video.baidu.com/xqinfo/?worktype=adnativecomic&id=1069",
     R"JSON({"title": "Baidu Comic", "intro": "Baidu &amp; desc"})JSON"},
    {"http://app.video.baidu.com/xqsingle/?worktype=adnativecomic&id=1069",
     R"JSON({"videos": [{"url": "https://cdn.example.com/bd1.mp4", "title": "Ep 1"}, {"url": "https://cdn.example.com/bd2.mp4", "title": "Ep 2"}]})JSON"},
    {"https://www.trtcocuk.net.tr/video/test-video-1",
     R"PAGE(<html><head><title>TRT Test Title</title></head><body><script>window.__NUXT__=(function(a){return {data:[{data:{"video":"https://cdn.example.com/trt.m3u8","id":123,"season":2,"publishedDate":"2024-01-15T10:00:00","show":[{"title":"TRT Show"}]}}]}}(0))</script></body></html>)PAGE"},
    {"https://charlierose.com/video/player/12345",
     R"PAGE(<html><head><meta property="og:title" content="Charlie Rose Test - Charlie Rose"/><meta property="og:description" content="CR desc"/><meta property="og:image" content="https://cdn.example.com/cr.jpg"/></head><body><video><source src="https://cdn.example.com/cr.mp4" type="video/mp4"/></video></body></html>)PAGE"},
    {"https://fathom.video/share/abc123",
     R"PAGE(<html><body><div id="app" data-page='{"props": {"call": {"id": 456, "video_url": "https://cdn.example.com/fathom.m3u8", "started_at": "2024-01-15T10:00:00Z"}, "head": {"title": "Fathom Test"}, "duration": 3600}}'></div></body></html>)PAGE"},
    {"https://www.dr.dk/bonanza/serie/123/episode/45678/test-title",
     R"PAGE(<html><body><video><source src="https://cdn.example.com/dr.mp4" type="video/mp4"/></video><script>currentAsset = {"AssetId": "45678", "AssetTitle": "DR Bonanza Test", "AssetImageUrl": "https://cdn.example.com/dr.jpg"}</script><div class="a"><p>Programinfo:<p></div><div class="b"><p>DR desc</p></div><div class="a"><p>Tid:<p></div><div class="b"><p>45:00</p></div></body></html>)PAGE"},
    {"https://of.tv/creators/this-is-fire/",
     R"PAGE(<html><body><script>var remaining_videos = [{"discovery_url": "https://of.tv/video/abc123"}, {"discovery_url": "https://of.tv/video/def456"}];</script></body></html>)PAGE"},
    {"http://www.pornoxo.com/videos/7564/striptease-from-sexy-secretary.html",
     R"PAGE(<html><head><title>Striptease From Sexy Secretary! - PornoXO</title><meta name="description" content="Watch this video featuring cat1, cat2"/></head><body><p>Views: 1,234</p><script>jwplayer("player").setup({file: "https://cdn.example.com/px.flv", image: "https://cdn.example.com/px.jpg", title: "PX Test"});</script></body></html>)PAGE"},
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
        auto it = kPages.find(url);
        if (it != kPages.end()) return FetchResult{it->second, url};
        if (url.size() >= 14 && url.compare(url.size() - 14, 14, "gs-master.m3u8") == 0)
            return FetchResult{kM3u8Master, url};
        if (url.size() >= 5 && url.compare(url.size() - 5, 5, ".m3u8") == 0)
            return FetchResult{kM3u8Media, url};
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

static double fmt_num(const Value& f, const char* key) {
    const Value* v = f.find(key);
    return v && v->is_number() ? v->as_number() : -1;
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

static std::string throws_message(const std::function<void()>& fn) {
    try {
        fn();
    } catch (const std::exception& e) {
        return e.what();
    }
    return "<no throw>";
}

int main() {
    auto ctx = ctx_for();

    // ---- URL matching: every group4 extractor matches its own URL ----
    {
        const std::vector<std::pair<std::string, std::string>> cases = {
            {"https://www.shiey.com/videos/v/train-journey-to-edge-of-serbia-ep-2", "Shiey"},
            {"http://footyroom.com/matches/79922154/hull-city-vs-chelsea/review", "FootyRoom"},
            {"https://live.aliexpress.com/live/2800002704436634", "AliExpressLive"},
            {"http://hypem.com/track/1v6ga/BODYWORK+-+TAME", "Hypem"},
            {"http://www.historicfilms.com/tapes/4728", "HistoricFilms"},
            {"https://player.videoken.com/embed/slideslive-38968434", "VideoKenPlayer"},
            {"http://www.reverbnation.com/alkilados/song/16965047-mona-lisa", "ReverbNation"},
            {"https://player.megaphone.fm/ABC123", "Megaphone"},
            {"https://www.fc-zenit.ru/video/12345", "Fczenit"},
            {"https://www.tele-task.de/archive/video/html5/1234", "TeleTask"},
            {"https://movingimage.nls.uk/film/12345", "MovingImage"},
            {"https://www.godtube.com/watch/?v=abc123", "GodTube"},
            {"https://www.huajiao.com/l/123456", "Huajiao"},
            {"https://www.clubic.com/video/test/video-test-12345.html", "Clubic"},
            {"https://m.qtfm.cn/vchannels/123/programs/456/", "QingTing"},
            {"https://krasview.ru/video/789", "KrasView"},
            {"https://www.t-online.de/tv/id_12345", "TOnline"},
            {"https://www.56.com/v_sohu.html", "C56"},
            {"https://www.56.com/v_12345.html", "C56"},
            {"https://tass.ru/test/12345", "Tass"},
            {"https://theintercept.com/fieldofvision/test-video", "TheIntercept"},
            {"https://www.businessinsider.com/test-article", "BusinessInsider"},
            {"https://www.pgatour.com/video/test/1234567", "PGATour"},
            {"https://www.pgatour.com/video/test/T7654321", "PGATour"},
            {"http://v.baidu.com/comic/1069.htm", "BaiduVideo"},
            {"https://www.trtcocuk.net.tr/video/test-video-1", "TrtCocukVideo"},
            {"https://www.charlierose.com/video/player/12345", "CharlieRose"},
            {"https://fathom.video/share/abc123", "Fathom"},
            {"https://www.dr.dk/bonanza/serie/123/episode/45678/test-title", "DRBonanza"},
            {"https://of.tv/creators/this-is-fire/", "OfTVPlaylist"},
            {"http://www.pornoxo.com/videos/7564/striptease-from-sexy-secretary.html", "PornoXO"},
            {"url", "CommonMistakes"},
            {"\xEF\xBB\xBFhttps://www.youtube.com/watch?v=YE7VzlLtp-4", "UnicodeBOM"},
            {"blob:https://www.youtube.com/4eb3d090-a761-46e6-8083-c32016a36e3b", "Blob"},
        };
        for (const auto& [u, key] : cases) {
            InfoExtractor* ie = find_extractor(u);
            CHECK(ie != nullptr);
            if (ie) CHECK_EQ(ie->ie_key(), key);
        }
    }

    // ---- Shiey (Vimeo embed + smuggled referer) ----
    {
        Value info = extract_url("https://www.shiey.com/videos/v/train-journey-to-edge-of-serbia-ep-2", ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("ie_key"), "Vimeo");
        CHECK_EQ(info.get_string("url"),
                 "https://player.vimeo.com/video/1103409448#__youtubedl_smuggle=%7B%22referer%22%3A+%22https%3A%2F%2Fwww.shiey.com%2Fvideos%2Fv%2Ftrain-journey-to-edge-of-serbia-ep-2%22%7D");
    }

    // ---- FootyRoom ----
    {
        Value info = extract_url("http://footyroom.com/matches/79922154/hull-city-vs-chelsea/review", ctx);
        CHECK_EQ(info.get_string("_type"), "playlist");
        CHECK_EQ(info.get_string("id"), "79922154");
        CHECK_EQ(info.get_string("title"), "VIDEO Hull City 0 - 2 Chelsea");
        CHECK_EQ(entry_count(info), size_t(2));
        CHECK_EQ(entry(info, 0).get_string("ie_key"), "Streamable");
        CHECK_EQ(entry(info, 0).get_string("url"), "https://streamable.com/dnd1");
        CHECK_EQ(entry(info, 1).get_string("url"), "https://streamable.com/moo");
    }

    // ---- AliExpressLive ----
    {
        Value info = extract_url("https://live.aliexpress.com/live/2800002704436634", ctx);
        CHECK_EQ(info.get_string("id"), "2800002704436634");
        CHECK_EQ(info.get_string("title"), "CASIMA7.22");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/ali.jpg");
        CHECK_EQ(info.get_string("uploader"), "CASIMA Official Store");
        const Value* ts = info.find("timestamp");
        CHECK(ts != nullptr && ts->is_number() && ts->as_number() == 1500717600);
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/ali.m3u8");
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hls");
    }

    // ---- Hypem ----
    {
        Value info = extract_url("http://hypem.com/track/1v6ga/BODYWORK+-+TAME", ctx);
        CHECK_EQ(info.get_string("id"), "1v6ga");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/hypem.mp3");
        CHECK_EQ(info.get_string("ext"), "mp3");
        CHECK_EQ(info.get_string("title"), "Tame");
        CHECK_EQ(info.get_string("uploader"), "BODYWORK");
        CHECK_EQ(info.get_string("track"), "Tame");
        const Value* dur = info.find("duration");
        CHECK(dur != nullptr && dur->is_number() && dur->as_number() == 200);
        const Value* ts = info.find("timestamp");
        CHECK(ts != nullptr && ts->is_number() && ts->as_number() == 1371810457);
    }

    // ---- HistoricFilms ----
    {
        Value info = extract_url("http://www.historicfilms.com/tapes/4728", ctx);
        CHECK_EQ(info.get_string("id"), "4728");
        CHECK_EQ(info.get_string("url"), "http://www.historicfilms.com/video/4728_4728_web.mov");
        CHECK_EQ(info.get_string("title"), "Historic Films: GP-7");
        CHECK_EQ(info.get_string("description"), "Historic desc");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/hist.jpg");
        const Value* dur = info.find("duration");
        CHECK(dur != nullptr && dur->is_number() && dur->as_number() == 2096);
    }

    // ---- VideoKenPlayer ----
    {
        Value info = extract_url("https://player.videoken.com/embed/slideslive-38968434", ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("ie_key"), "SlidesLive");
        CHECK_EQ(info.get_string("id"), "38968434");
        // Note: update_url_query sorts keys (std::map), so the two params
        // come out alphabetically; Python keeps insertion order.
        CHECK_EQ(info.get_string("url"),
                 "https://slideslive.com/embed/38968434?embed_container_origin=https%3A%2F%2Fplayer.videoken.com&embed_parent_url=https%3A%2F%2Fplayer.videoken.com%2Fembed%2Fslideslive-38968434");
    }

    // ---- ReverbNation ----
    {
        Value info = extract_url("http://www.reverbnation.com/alkilados/song/16965047-mona-lisa", ctx);
        CHECK_EQ(info.get_string("id"), "16965047");
        CHECK_EQ(info.get_string("title"), "MONA LISA");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/reverb.mp3");
        CHECK_EQ(info.get_string("uploader"), "ALKILADOS");
        CHECK_EQ(info.get_string("uploader_id"), "216429");
        CHECK_EQ(info.get_string("ext"), "mp3");
        CHECK_EQ(info.get_string("vcodec"), "none");
        const Value* thumbs = info.find("thumbnails");
        CHECK(thumbs != nullptr && thumbs->is_array() && thumbs->as_array().size() == 2);
        if (thumbs && thumbs->is_array() && thumbs->as_array().size() == 2) {
            CHECK_EQ(thumbs->as_array()[0].get_string("url"), "https://cdn.example.com/reverb-thumb.jpg");
            CHECK_EQ(fmt_num(thumbs->as_array()[0], "preference"), 0);
            CHECK_EQ(thumbs->as_array()[1].get_string("url"), "https://cdn.example.com/reverb-img.jpg");
            CHECK_EQ(fmt_num(thumbs->as_array()[1], "preference"), 1);
        }
    }

    // ---- Megaphone ----
    {
        Value info = extract_url("https://player.megaphone.fm/ABC123", ctx);
        CHECK_EQ(info.get_string("id"), "ABC123");
        CHECK_EQ(info.get_string("title"), "Test Episode");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/meg.jpg");
        const Value* creators = info.find("creators");
        CHECK(creators != nullptr && creators->is_array() && creators->as_array().size() == 1);
        if (creators && creators->is_array() && creators->as_array().size() == 1)
            CHECK_EQ(creators->as_array()[0].as_string(), "Test Author");
        const Value* dur = info.find("duration");
        CHECK(dur != nullptr && dur->is_number() && dur->as_number() == 1234);
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/meg.mp3");
    }

    // ---- Fczenit ----
    {
        Value info = extract_url("https://www.fc-zenit.ru/video/12345", ctx);
        CHECK_EQ(info.get_string("id"), "12345");
        CHECK_EQ(info.get_string("title"), "Zenit Test");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/zen.jpg");
        const Value* dur = info.find("duration");
        CHECK(dur != nullptr && dur->is_number());
        if (dur) CHECK_NEAR(dur->as_number(), 95.5, 0.01);
        const Value* ts = info.find("timestamp");
        CHECK(ts != nullptr && ts->is_number() && ts->as_number() == 1700000000);
        const Value* tags = info.find("tags");
        CHECK(tags != nullptr && tags->is_array() && tags->as_array().size() == 2);
        if (tags && tags->is_array() && tags->as_array().size() == 2) {
            CHECK_EQ(tags->as_array()[0].as_string(), "football");
            CHECK_EQ(tags->as_array()[1].as_string(), "zenit");
        }
        CHECK_EQ(fmt_count(info), size_t(2));
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "720");
        CHECK_EQ(fmt_num(fmt(info, 0), "height"), 720);
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/zen720.mp4");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "360");
        CHECK_EQ(fmt(info, 1).get_string("url"), "https://cdn.example.com/zen360.mp4");
    }

    // ---- TeleTask ----
    {
        Value info = extract_url("https://www.tele-task.de/archive/video/html5/1234", ctx);
        CHECK_EQ(info.get_string("_type"), "playlist");
        CHECK_EQ(info.get_string("id"), "1234");
        CHECK_EQ(info.get_string("title"), "TeleTask Lecture");
        CHECK_EQ(entry_count(info), size_t(2));
        CHECK_EQ(entry(info, 0).get_string("id"), "1234-mp4");
        CHECK_EQ(entry(info, 0).get_string("url"), "https://cdn.example.com/tt.mp4");
        CHECK_EQ(entry(info, 0).get_string("upload_date"), "20240115");
        CHECK_EQ(entry(info, 1).get_string("id"), "1234-webm");
        CHECK_EQ(entry(info, 1).get_string("url"), "https://cdn.example.com/tt.webm");
    }

    // ---- MovingImage ----
    {
        Value info = extract_url("https://movingimage.nls.uk/film/12345", ctx);
        CHECK_EQ(info.get_string("id"), "12345");
        CHECK_EQ(info.get_string("title"), "Test Film");
        CHECK_EQ(info.get_string("description"), "Moving desc");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/mi.jpg");
        const Value* dur = info.find("duration");
        CHECK(dur != nullptr && dur->is_number() && dur->as_number() == 754);
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/mi.m3u8");
    }

    // ---- GodTube ----
    {
        Value info = extract_url("https://www.godtube.com/watch/?v=abc123", ctx);
        CHECK_EQ(info.get_string("id"), "abc123");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/god.mp4");
        CHECK_EQ(info.get_string("title"), "GodTube Sermon");
        CHECK_EQ(info.get_string("uploader"), "Preacher");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/god.jpg");
        const Value* ts = info.find("timestamp");
        CHECK(ts != nullptr && ts->is_number() && ts->as_number() == 1705312800);
        const Value* dur = info.find("duration");
        CHECK(dur != nullptr && dur->is_number() && dur->as_number() == 330);
    }

    // ---- Huajiao ----
    {
        Value info = extract_url("https://www.huajiao.com/l/123456", ctx);
        CHECK_EQ(info.get_string("id"), "123456");
        CHECK_EQ(info.get_string("title"), "Huajiao Live");
        CHECK_EQ(info.get_string("description"), "Huajiao desc");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/hj.jpg");
        CHECK_EQ(info.get_string("uploader"), "Host");
        CHECK_EQ(info.get_string("uploader_id"), "789");
        const Value* dur = info.find("duration");
        CHECK(dur != nullptr && dur->is_number() && dur->as_number() == 3723);
        const Value* ts = info.find("timestamp");
        CHECK(ts != nullptr && ts->is_number() && ts->as_number() == 1705312800);
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/hj.m3u8");
    }

    // ---- Clubic ----
    {
        Value info = extract_url("https://www.clubic.com/video/test/video-test-12345.html", ctx);
        CHECK_EQ(info.get_string("id"), "12345");
        CHECK_EQ(info.get_string("title"), "Clubic Test");
        CHECK_EQ(info.get_string("description"), "Clubic desc");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/clubic.jpg");
        CHECK_EQ(fmt_count(info), size_t(2));
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "sd");
        CHECK_EQ(fmt_num(fmt(info, 0), "quality"), 0);
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/clubic-sd.mp4");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "hq");
        CHECK_EQ(fmt_num(fmt(info, 1), "quality"), 1);
        CHECK_EQ(fmt(info, 1).get_string("url"), "https://cdn.example.com/clubic-hq.mp4");
    }

    // ---- QingTing ----
    {
        Value info = extract_url("https://m.qtfm.cn/vchannels/123/programs/456/", ctx);
        CHECK_EQ(info.get_string("id"), "456");
        CHECK_EQ(info.get_string("title"), "QT Program");
        CHECK_EQ(info.get_string("channel_id"), "123");
        CHECK_EQ(info.get_string("channel"), "QT Channel");
        CHECK_EQ(info.get_string("uploader"), "QT Host");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/qt.m4a");
        CHECK_EQ(info.get_string("vcodec"), "none");
        CHECK_EQ(info.get_string("acodec"), "m4a");
        CHECK_EQ(info.get_string("ext"), "m4a");
    }

    // ---- KrasView ----
    {
        Value info = extract_url("https://krasview.ru/video/789", ctx);
        CHECK_EQ(info.get_string("id"), "789");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/kv.mp4");
        CHECK_EQ(info.get_string("title"), "KrasView Test");
        CHECK_EQ(info.get_string("description"), "KV desc");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/kv.jpg");
        const Value* dur = info.find("duration");
        CHECK(dur != nullptr && dur->is_number() && dur->as_number() == 300);
        CHECK_EQ(fmt_num(info, "width"), 640);
        CHECK_EQ(fmt_num(info, "height"), 360);
    }

    // ---- TOnline ----
    {
        Value info = extract_url("https://www.t-online.de/tv/id_12345", ctx);
        CHECK_EQ(info.get_string("id"), "12345");
        CHECK_EQ(info.get_string("title"), "T-Online Test");
        CHECK_EQ(info.get_string("description"), "TO desc");
        const Value* dur = info.find("duration");
        CHECK(dur != nullptr && dur->is_number() && dur->as_number() == 120);
        CHECK_EQ(fmt_count(info), size_t(2));
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "mp4-high");
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/to-high.mp4");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "mp4-low");
        CHECK_EQ(fmt(info, 1).get_string("url"), "https://cdn.example.com/to-low.mp4");
        const Value* thumbs = info.find("thumbnails");
        CHECK(thumbs != nullptr && thumbs->is_array() && thumbs->as_array().size() == 1);
        if (thumbs && thumbs->is_array() && thumbs->as_array().size() == 1)
            CHECK_EQ(thumbs->as_array()[0].get_string("url"), "https://cdn.example.com/to.jpg");
    }

    // ---- C56 (Sohu branch) ----
    {
        Value info = extract_url("https://www.56.com/v_sohu.html", ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("ie_key"), "Sohu");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/sohu.mp4");
    }

    // ---- C56 (JSON branch) ----
    {
        Value info = extract_url("https://www.56.com/v_12345.html", ctx);
        CHECK_EQ(info.get_string("id"), "v999");
        CHECK_EQ(info.get_string("title"), "56 Test");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/56.jpg");
        const Value* dur = info.find("duration");
        CHECK(dur != nullptr && dur->is_number());
        if (dur) CHECK_NEAR(dur->as_number(), 120.0, 0.01);
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "mp4");
        CHECK_EQ(fmt_num(fmt(info, 0), "filesize"), 12345);
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/56.mp4");
    }

    // ---- Tass ----
    {
        Value info = extract_url("https://tass.ru/test/12345", ctx);
        CHECK_EQ(info.get_string("id"), "12345");
        CHECK_EQ(info.get_string("title"), "Tass Test");
        CHECK_EQ(info.get_string("description"), "Tass desc");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/tass.jpg");
        CHECK_EQ(fmt_count(info), size_t(2));
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hd");
        CHECK_EQ(fmt_num(fmt(info, 0), "quality"), 1);
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/tass-hd.mp4");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "sd");
        CHECK_EQ(fmt_num(fmt(info, 1), "quality"), 0);
        CHECK_EQ(fmt(info, 1).get_string("url"), "https://cdn.example.com/tass-sd.mp4");
    }

    // ---- TheIntercept ----
    {
        Value info = extract_url("https://theintercept.com/fieldofvision/test-video", ctx);
        CHECK_EQ(info.get_string("_type"), "url_transparent");
        CHECK_EQ(info.get_string("ie_key"), "JWPlatform");
        CHECK_EQ(info.get_string("url"), "jwplatform:jw12345678");
        CHECK_EQ(info.get_string("id"), "999");
        CHECK_EQ(info.get_string("display_id"), "test-video");
        CHECK_EQ(info.get_string("title"), "Intercept Test");
        CHECK_EQ(info.get_string("description"), "IC desc");
        const Value* ts = info.find("timestamp");
        CHECK(ts != nullptr && ts->is_number() && ts->as_number() == 1705312800);
        const Value* cc = info.find("comment_count");
        CHECK(cc != nullptr && cc->is_number() && cc->as_number() == 42);
    }

    // ---- BusinessInsider ----
    {
        Value info = extract_url("https://www.businessinsider.com/test-article", ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("ie_key"), "JWPlatform");
        CHECK_EQ(info.get_string("id"), "test-article");
        CHECK_EQ(info.get_string("url"), "jwplatform:AbCdEfGh");
    }

    // ---- PGATour ----
    {
        Value info = extract_url("https://www.pgatour.com/video/test/1234567", ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("ie_key"), "BrightcoveNew");
        CHECK_EQ(info.get_string("url"),
                 "https://players.brightcove.net/6082840763001/FWIBYMBPj_default/index.html?videoId=1234567");
    }

    // ---- PGATour (tourcast) ----
    {
        Value info = extract_url("https://www.pgatour.com/video/test/T7654321", ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("ie_key"), "BrightcoveNew");
        CHECK_EQ(info.get_string("url"),
                 "https://players.brightcove.net/6116716431001/Vsd5Umu8r_default/index.html?videoId=7654321");
    }

    // ---- BaiduVideo ----
    {
        Value info = extract_url("http://v.baidu.com/comic/1069.htm", ctx);
        CHECK_EQ(info.get_string("_type"), "playlist");
        CHECK_EQ(info.get_string("id"), "1069");
        CHECK_EQ(info.get_string("title"), "Baidu Comic");
        CHECK_EQ(info.get_string("description"), "Baidu & desc");
        CHECK_EQ(entry_count(info), size_t(2));
        CHECK_EQ(entry(info, 0).get_string("url"), "https://cdn.example.com/bd1.mp4");
        CHECK_EQ(entry(info, 0).get_string("title"), "Ep 1");
        CHECK_EQ(entry(info, 1).get_string("url"), "https://cdn.example.com/bd2.mp4");
        CHECK_EQ(entry(info, 1).get_string("title"), "Ep 2");
    }

    // ---- TrtCocukVideo ----
    {
        Value info = extract_url("https://www.trtcocuk.net.tr/video/test-video-1", ctx);
        CHECK_EQ(info.get_string("id"), "123");
        CHECK_EQ(info.get_string("title"), "TRT Test Title");
        CHECK_EQ(info.get_string("series"), "TRT Show");
        const Value* season = info.find("season_number");
        CHECK(season != nullptr && season->is_number() && season->as_number() == 2);
        const Value* ts = info.find("release_timestamp");
        CHECK(ts != nullptr && ts->is_number() && ts->as_number() == 1705312800);
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/trt.m3u8");
        const Value* subs = info.find("subtitles");
        CHECK(subs != nullptr && subs->is_object());
    }

    // ---- CharlieRose ----
    {
        Value info = extract_url("https://www.charlierose.com/video/player/12345", ctx);
        CHECK_EQ(info.get_string("id"), "12345");
        CHECK_EQ(info.get_string("title"), "Charlie Rose Test");
        CHECK_EQ(info.get_string("description"), "CR desc");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/cr.jpg");
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/cr.mp4");
        CHECK_EQ(fmt(info, 0).get_string("ext"), "mp4");
        const Value* fsf = info.find("_format_sort_fields");
        CHECK(fsf != nullptr && fsf->is_array() && fsf->as_array().size() == 1);
        if (fsf && fsf->is_array() && fsf->as_array().size() == 1)
            CHECK_EQ(fsf->as_array()[0].as_string(), "proto");
    }

    // ---- Fathom ----
    {
        Value info = extract_url("https://fathom.video/share/abc123", ctx);
        CHECK_EQ(info.get_string("id"), "456");
        CHECK_EQ(info.get_string("title"), "Fathom Test");
        const Value* dur = info.find("duration");
        CHECK(dur != nullptr && dur->is_number());
        if (dur) CHECK_NEAR(dur->as_number(), 3600.0, 0.01);
        const Value* ts = info.find("timestamp");
        CHECK(ts != nullptr && ts->is_number() && ts->as_number() == 1705312800);
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/fathom.m3u8");
    }

    // ---- DRBonanza ----
    {
        Value info = extract_url("https://www.dr.dk/bonanza/serie/123/episode/45678/test-title", ctx);
        CHECK_EQ(info.get_string("id"), "45678");
        CHECK_EQ(info.get_string("display_id"), "test-title");
        CHECK_EQ(info.get_string("title"), "DR Bonanza Test");
        CHECK_EQ(info.get_string("description"), "DR desc");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/dr.jpg");
        const Value* dur = info.find("duration");
        CHECK(dur != nullptr && dur->is_number() && dur->as_number() == 2700);
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/dr.mp4");
    }

    // ---- OfTVPlaylist ----
    {
        Value info = extract_url("https://of.tv/creators/this-is-fire/", ctx);
        CHECK_EQ(info.get_string("_type"), "playlist");
        CHECK_EQ(info.get_string("id"), "this-is-fire");
        CHECK_EQ(entry_count(info), size_t(2));
        CHECK_EQ(entry(info, 0).get_string("url"), "https://of.tv/video/abc123");
        CHECK_EQ(entry(info, 1).get_string("url"), "https://of.tv/video/def456");
    }

    // ---- PornoXO ----
    {
        Value info = extract_url("http://www.pornoxo.com/videos/7564/striptease-from-sexy-secretary.html", ctx);
        CHECK_EQ(info.get_string("id"), "7564");
        CHECK_EQ(info.get_string("display_id"), "striptease-from-sexy-secretary");
        CHECK_EQ(info.get_string("title"), "Striptease From Sexy Secretary!");
        CHECK_EQ(info.get_string("description"), "Watch this video featuring cat1, cat2");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/px.jpg");
        const Value* cats = info.find("categories");
        CHECK(cats != nullptr && cats->is_array() && cats->as_array().size() == 2);
        if (cats && cats->is_array() && cats->as_array().size() == 2) {
            CHECK_EQ(cats->as_array()[0].as_string(), "cat1");
            CHECK_EQ(cats->as_array()[1].as_string(), " cat2");
        }
        const Value* vc = info.find("view_count");
        CHECK(vc != nullptr && vc->is_number() && vc->as_number() == 1234);
        const Value* al = info.find("age_limit");
        CHECK(al != nullptr && al->is_number() && al->as_number() == 18);
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/px.flv");
        CHECK_EQ(fmt(info, 0).get_string("ext"), "flv");
    }

    // ---- CommonMistakes (verbose params, like the FakeYDL oracle) ----
    {
        auto verbose_ctx = ctx_for(Value::object({{"verbose", Value(true)}}));
        std::string msg = throws_message(
            [&] { (void)extract_url("url", verbose_ctx); });
        CHECK_EQ(msg, "You've asked yt-dlp to download the URL \"url\". That doesn't make any "
                      "sense. Simply remove the parameter in your command or configuration.");
        // Default params: the -v hint is appended.
        std::string msg2 = throws_message([&] { (void)extract_url("url", ctx); });
        CHECK(msg2.find("Add -v to the command line") != std::string::npos);
        CHECK_THROWS(extract_url("url", ctx));
    }

    // ---- UnicodeBOM ----
    {
        Value info = extract_url("\xEF\xBB\xBFhttps://www.youtube.com/watch?v=YE7VzlLtp-4", ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("url"), "https://www.youtube.com/watch?v=YE7VzlLtp-4");
    }

    // ---- Blob ----
    {
        std::string msg = throws_message([&] {
            (void)extract_url("blob:https://www.youtube.com/4eb3d090-a761-46e6-8083-c32016a36e3b",
                              ctx);
        });
        CHECK(msg.find("blob URL exists only locally") != std::string::npos);
        CHECK_THROWS(extract_url("blob:https://www.youtube.com/4eb3d090-a761-46e6-8083-c32016a36e3b",
                                 ctx));
    }

    return test_finish("extractors_group4");
}
