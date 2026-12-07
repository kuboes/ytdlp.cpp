// Tests for src/extractors_group3.cpp (30 site extractors).
// The fetcher serves canned pages, so no real site is contacted.
// Fixtures are minimal pages containing exactly what each Python
// _real_extract reads (see yt-dlp-src/yt_dlp/extractor/*.py); expected
// values are from cpp/scripts/oracle_group3.py.
#include "extractor_base.hpp"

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
    {"http://www.freespeech.org/stories/fcc-announces-net-neutrality-rollback-whats-stake/",
     R"PAGE(<html><body><div data-video-url="https://www.youtube.com/watch?v=waRk6IPqyWM"></div></body></html>)PAGE"},
    {"https://www.fuyin.tv/html/2733/44129.html",
     R"PAGE(<html><head><meta name="description" content="Fuyin test description"/></head></html>)PAGE"},
    {"https://www.fuyin.tv/api/api/tv.movie/url?urlid=44129",
     R"JSON({"data": {"title": "第1集", "url": "https://cdn.example.com/fuyin.mp4"}})JSON"},
    {"https://oslo.kommunetv.no/api/streams?streamType=1&id=921",
     R"JSON({"stream": {"title": "Bystyremøte"}, "playlist": [{"playlist": [{"file": "https://cdn.example.com/kommunetv.m3u8?token=x#frag"}]}]})JSON"},
    {"https://unity3d.com/learn/tutorials/topics/animation/animate-anything-mecanim",
     R"PAGE(<html><body><div data-video-id="jWuNtik0C8E"></div></body></html>)PAGE"},
    {"https://tv.proximus.be/MWC/videocenter/festivals/101556/stream",
     R"JSON({"name": "Thy Art Is Murder", "source": {"assetUri": "https://cdn.example.com/graspop.m3u8", "poster": "https://cdn.example.com/graspop.jpg"}})JSON"},
    {"https://webtv.un.org/en/asset/k1o/k1o7stmi6p",
     R"PAGE(<html><body><script>var x = {partnerId: 2503451}; const kentryID = "1_o7stmi6p";</script></body></html>)PAGE"},
    {"https://api.discogs.com/releases/1",
     R"JSON({"title": "Stockholm", "videos": [{"uri": "https://www.youtube.com/watch?v=aaaaaaaaaaa", "title": "Video One"}, {"uri": "https://www.youtube.com/watch?v=bbbbbbbbbbb", "title": "Video Two"}, {"uri": "https://example.com/notyoutube", "title": "Nope"}]})JSON"},
    {"https://player.bfi.org.uk/free/film/watch-computer-doctor-1974-online",
     R"PAGE(<html><body>
<div class="player" data-video-id="htNnhlZjE60C9VySkQEIBtU-cNV1Xx63" data-label="Computer Doctor"></div>
<div class="player" data-video-id="second123"></div>
</body></html>)PAGE"},
    {"https://api.sen.com/content/public/video/eef46eb1-4d79-4e28-be9d-bd937767f8c4",
     R"JSON({"data": {"nodes": [{"id": "player", "video": {"url": "https://cdn.example.com/sen.m3u8"}}, {"id": "details", "content": {"title": {"text": "Hurricane Ian"}, "descriptions": [{"text": "Florida, 28 Sep 2022"}], "badges": [{"text": "North America"}, {"text": "Storm"}, {"text": "Weather"}]}}]}})JSON"},
    {"https://api.cozy.tv/cache/beardson/replay/2021-11-19_1",
     R"JSON({"title": "pokemon pt2", "user": "beardson", "date": "2021-11-19", "duration": 7981})JSON"},
    {"https://api.livestreamfails.com/clip/139200",
     R"JSON({"sourceId": "ConcernedLitigiousSalmonPeteZaroll-O8yo9W2L8OZEKhV2", "createdAt": "2022-06-26T16:59:45.000Z", "videoId": "139200.mp4", "label": "Streamer jumps off a trampoline at full speed", "streamer": {"label": "paradeev1ch"}, "imageId": "img123"})JSON"},
    {"https://www.masters.com/relatedcontent/rest/v2/masters_v1/en/content/masters_v1_16493755593805191_en",
     R"JSON({"title": "Sungjae Im: Thursday Interview 2022", "media": {"m3u8": "https://cdn.example.com/masters.m3u8"}, "images": [{"thumb": "https://cdn.example.com/m-thumb.jpg", "large": "https://cdn.example.com/m-large.jpg"}]})JSON"},
    {"https://mir24.tv/news/16635210/test-news",
     R"PAGE(<html><head><meta property="og:title" content="Mir24 Test Title"/>
<meta property="og:image" content="https://images.mir24.tv/test.jpg"/></head>
<body><iframe src="https://mir24.tv/players/?source=https%3A%2F%2Fcdn.example.com%2Fmir24.m3u8"></iframe></body></html>)PAGE"},
    {"https://www.nowcanal.pt/ultimas/detalhe/pedro-sousa-hjulmand-pode-ter-uma-saida-limpa-do-sporting-daqui-a-um-ano",
     R"PAGE(<html><body><script>videoHandler.addBrightcoveVideoWithJson([{"brightcoveVideoId": "6376598467112"}]);</script></body></html>)PAGE"},
    {"http://vod-platform.net/embed/RufMcytHDolTH1MuKHY9Fw",
     R"PAGE(<html><head><meta property="og:title" content="LBCi News Test"/>
<meta property="og:image" content="https://cdn.example.com/vod.jpg"/></head>
<body><form><input type="hidden" name="HiddenmyhHlsLink" value="https://cdn.example.com/vod.m3u8"/>
<input type="hidden" name="HiddenThumbnail" value="https://cdn.example.com/vod-thumb.jpg"/></form></body></html>)PAGE"},
    {"https://www.senalcolombia.tv/senal-en-vivo",
     R"PAGE(<html><body><script type="application/json" data-drupal-selector="drupal-settings-json">{"envivosrc": "kaltura:123:abc456"}</script></body></html>)PAGE"},
    {"http://www.behindkink.com/2014/12/05/what-are-you-passionate-about-marley-blaze/",
     R"PAGE(<html><head><meta property="og:title" content="What are you passionate about - Marley Blaze"/>
<meta property="og:image" content="http://www.behindkink.com/wp-content/uploads/2014/12/blaze-1.jpg"/>
<meta property="og:description" content="BehindKink desc"/></head>
<body><video><source src="https://cdn.example.com/37127_720p.mp4"/></video></body></html>)PAGE"},
    {"https://andrei-bt.livejournal.com/video/album/407/?mode=view&id=51272",
     R"PAGE(<html><body><script>Site.page = {"video": {"record": {"storageid": 1263729, "name": "video.mp4", "thumbnail": "https://cdn.example.com/lj.jpg", "timecreate": 1561406715}}};</script></body></html>)PAGE"},
    {"https://article-cms-api.incrowdsports.com/v2/articles/slug/full-match-harlequins-v-newcastle-falcons?clientId=PRL",
     R"JSON({"data": {"article": {"heroMedia": {"title": "Full Match: Harlequins v Newcastle Falcons", "content": {"videoLink": "https://cdn.example.com/prem.m3u8", "sourceSystemId": "0_mbkb7ldt", "videoThumbnail": "https://cdn.example.com/prem.jpg", "metadata": {"msDuration": 6093000}}}, "tags": ["video"], "categories": [{"text": "Full Match"}, {"text": "Harlequins"}, {"text": "Newcastle Falcons"}, {"text": "gallaher premiership"}]}}})JSON"},
    {"https://www.alibaba.com/product-detail/Kids-Entertainment-Bouncer-Bouncy-Castle-Waterslide_1601271126969.html",
     R"PAGE(<html><body><script>window.detailData = {"globalData": {"product": {"subject": "Kids Entertainment Bouncer", "mediaItems": [{"type": "video", "videoId": 6000280444270, "duration": 30, "videoCoverUrl": "https://cdn.example.com/ali.jpg", "videoUrl": "https://cdn.example.com/ali.mp4", "definition": "HD", "bitrate": 1000, "width": 1280, "height": 720, "length": 123456}, {"type": "image", "videoId": 1}]}}};</script></body></html>)PAGE"},
    {"https://studyflix.de/ingenieurwissenschaften/arbeit-und-energie-ii-371",
     R"PAGE(<html><body><div class="video-player-host" up-data='{"video": {"stream_urls": ["https://cdn.example.com/study.m3u8"], "duration": "7:39", "poster_url": "https://cdn.example.com/study.jpg", "title": "Arbeit und Energie Übung"}}'></div></body></html>)PAGE"},
    {"https://www.thesun.co.uk/tvandshowbiz/2261604/test/",
     R"PAGE(<html><head><meta property="og:title" content="Sun Test Title"/></head>
<body><video data-video-id-pending="111" data-account="5067014667001"></video><video data-video-id-pending="222"></video></body></html>)PAGE"},
    {"https://ticket.roya-tv.com/api/v5/fastchannel/1",
     R"JSON({"data": {"secured_url": "https://cdn.example.com/roya.m3u8"}})JSON"},
    {"https://backend.roya.tv/api/v01/channels/schedule-pagination",
     R"JSON({"data": [{"channel": [{"id": 1, "title": "Roya TV 2026-12-07 10:00"}, {"id": 2, "title": "Roya News 2026-12-07 11:00"}]}]})JSON"},
    {"https://matchi.tv/watch?s=0euhjzrxsjm",
     R"PAGE(<html><body><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"loadedMedia": {"courtDescription": "Court 2 at Stratford Padel Club", "startDateTime": "2024-07-13T18:32:24"}}}}</script></body></html>)PAGE"},
    {"https://thehighwire.com/ark-videos/the-deposition-of-stanley-plotkin/",
     R"PAGE(<html><body><div class="ark-video-embed" src="https://embed.example.com/ark123"></div>
<h2 class="section-header">THE DEPOSITION OF STANLEY PLOTKIN</h2>
<div class="episode-description__copy">Highwire desc</div></body></html>)PAGE"},
    {"https://embed.example.com/ark123",
     R"PAGE(<html><body><video poster="https://cdn.example.com/hw.jpg"><source src="https://cdn.example.com/hw.mp4" type="video/mp4"/></video></body></html>)PAGE"},
    {"https://www.nonktube.com/video/118636/test",
     R"PAGE(<html><head><meta property="og:title" content="Sensual Wife Test"/></head>
<body><video><source src="https://cdn.example.com/nonk.mp4" type="video/mp4"/></video></body></html>)PAGE"},
    {"http://lovehomeporn.com/media/nuevo/config.php?key=48483",
     R"XML(<config><title>Stunning busty brunette test</title><mediaid>48483</mediaid><image>https://cdn.example.com/lhp.jpg</image><duration>238.47</duration><file>https://cdn.example.com/lhp-sd.mp4</file><filehd>https://cdn.example.com/lhp-hd.mp4</filehd></config>)XML"},
};

static ExtractContext ctx_for() {
    WebpageFetcher fetch = [](const FetchRequest& req) -> std::optional<FetchResult> {
        // Query params travel separately from the URL (see extractor_net);
        // rebuild the full URL the way Python's Request does.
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

int main() {
    auto ctx = ctx_for();

    // ---- URL matching: every group3 extractor matches its own URL ----
    {
        const std::vector<std::pair<std::string, std::string>> cases = {
            {"https://play.kth.se/media/Lunch+breakA+De+nya+aff%C3%A4rerna+inom+Fordonsdalen/0_uoop6oz9", "KTH"},
            {"http://www.freespeech.org/stories/fcc-announces-net-neutrality-rollback-whats-stake/", "Freespeech"},
            {"https://www.fuyin.tv/html/2733/44129.html", "FuyinTV"},
            {"https://oslo.kommunetv.no/archive/921", "Kommunetv"},
            {"https://unity3d.com/learn/tutorials/topics/animation/animate-anything-mecanim", "Unity"},
            {"https://vod.graspop.be/fr/101556/thy-art-is-murder-concert/", "Graspop"},
            {"https://www.bundesliga.com/en/bundesliga/videos?vid=bhhHkKyN", "Bundesliga"},
            {"https://webtv.un.org/en/asset/k1o/k1o7stmi6p", "UnitedNationsWebTv"},
            {"https://www.discogs.com/release/1-The-Persuader-Stockholm", "DiscogsReleasePlaylist"},
            {"https://player.bfi.org.uk/free/film/watch-computer-doctor-1974-online", "BFIPlayer"},
            {"https://www.sen.com/video/eef46eb1-4d79-4e28-be9d-bd937767f8c4", "Sen"},
            {"https://cozy.tv/beardson/replays/2021-11-19_1", "CozyTV"},
            {"https://livestreamfails.com/clip/139200", "Livestreamfails"},
            {"https://www.masters.com/en_US/watch/2022-04-07/16493755593805191/sungjae_im_thursday_interview_2022.html", "Masters"},
            {"https://mir24.tv/news/16635210/test-news", "Mir24Tv"},
            {"https://www.nowcanal.pt/ultimas/detalhe/pedro-sousa-hjulmand-pode-ter-uma-saida-limpa-do-sporting-daqui-a-um-ano", "NowCanal"},
            {"http://vod-platform.net/embed/RufMcytHDolTH1MuKHY9Fw", "VODPlatform"},
            {"https://www.senalcolombia.tv/senal-en-vivo", "SenalColombiaLive"},
            {"https://www.funk.net/channel/ba-793/die-lustigsten-instrumente-aus-dem-internet-teil-2-1155821", "Funk"},
            {"http://www.behindkink.com/2014/12/05/what-are-you-passionate-about-marley-blaze/", "BehindKink"},
            {"https://andrei-bt.livejournal.com/video/album/407/?mode=view&id=51272", "LiveJournal"},
            {"https://www.premiershiprugby.com/watch/full-match-harlequins-v-newcastle-falcons", "PremiershipRugby"},
            {"https://www.alibaba.com/product-detail/Kids-Entertainment-Bouncer-Bouncy-Castle-Waterslide_1601271126969.html", "Alibaba"},
            {"https://studyflix.de/ingenieurwissenschaften/arbeit-und-energie-ii-371", "Studyflix"},
            {"https://www.thesun.co.uk/tvandshowbiz/2261604/test/", "TheSun"},
            {"https://en.roya.tv/live-stream/1", "RoyaLive"},
            {"https://matchi.tv/watch?s=0euhjzrxsjm", "MatchiTV"},
            {"https://thehighwire.com/ark-videos/the-deposition-of-stanley-plotkin/", "TheHighWire"},
            {"https://www.nonktube.com/video/118636/test", "NonkTube"},
            {"http://lovehomeporn.com/video/48483/test-title", "LoveHomePorn"},
        };
        for (const auto& [url, key] : cases) {
            InfoExtractor* ie = find_extractor(url);
            CHECK(ie != nullptr);
            if (ie) CHECK_EQ(ie->ie_key(), key);
        }
        // _WORKING=False extractors stay registered but report not working.
        auto check_not_working = [](const std::string& url) {
            InfoExtractor* ie = find_extractor(url);
            CHECK(ie != nullptr);
            if (ie) CHECK(!ie->working());
        };
        check_not_working("https://unity3d.com/learn/tutorials/topics/animation/animate-anything-mecanim");
        check_not_working("https://player.bfi.org.uk/free/film/watch-computer-doctor-1974-online");
        check_not_working("https://www.senalcolombia.tv/senal-en-vivo");
        check_not_working("http://www.behindkink.com/2014/12/05/what-are-you-passionate-about-marley-blaze/");
        check_not_working("https://andrei-bt.livejournal.com/video/album/407/?mode=view&id=51272");
    }

    // ---- KTH ----
    {
        Value info = extract_url("https://play.kth.se/media/Lunch+breakA+De+nya+aff%C3%A4rerna+inom+Fordonsdalen/0_uoop6oz9", ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("ie_key"), "Kaltura");
        CHECK_EQ(info.get_string("url"), "kaltura:308:0_uoop6oz9#__youtubedl_smuggle=%7B%22service_url%22%3A+%22https%3A%2F%2Fapi.kaltura.nordu.net%22%7D");
    }

    // ---- Freespeech ----
    {
        Value info = extract_url("http://www.freespeech.org/stories/fcc-announces-net-neutrality-rollback-whats-stake/", ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("ie_key"), "Youtube");
        CHECK_EQ(info.get_string("url"), "https://www.youtube.com/watch?v=waRk6IPqyWM");
    }

    // ---- FuyinTV ----
    {
        Value info = extract_url("https://www.fuyin.tv/html/2733/44129.html", ctx);
        CHECK_EQ(info.get_string("id"), "44129");
        CHECK_EQ(info.get_string("title"), "第1集");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/fuyin.mp4");
        CHECK_EQ(info.get_string("ext"), "mp4");
        CHECK_EQ(info.get_string("description"), "Fuyin test description");
    }

    // ---- Kommunetv ----
    {
        Value info = extract_url("https://oslo.kommunetv.no/archive/921", ctx);
        CHECK_EQ(info.get_string("id"), "921");
        CHECK_EQ(info.get_string("title"), "Bystyremøte");
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/kommunetv.m3u8");
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hls");
        CHECK_EQ(fmt(info, 0).get_string("ext"), "mp4");
    }

    // ---- Unity ----
    {
        Value info = extract_url("https://unity3d.com/learn/tutorials/topics/animation/animate-anything-mecanim", ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("ie_key"), "Youtube");
        CHECK_EQ(info.get_string("url"), "jWuNtik0C8E");
        CHECK_EQ(info.get_string("id"), "animate-anything-mecanim");
    }

    // ---- Graspop ----
    {
        Value info = extract_url("https://vod.graspop.be/fr/101556/thy-art-is-murder-concert/", ctx);
        CHECK_EQ(info.get_string("id"), "101556");
        CHECK_EQ(info.get_string("title"), "Thy Art Is Murder");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/graspop.jpg");
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "http://cdn.example.com/graspop.m3u8");
    }

    // ---- Bundesliga ----
    {
        Value info = extract_url("https://www.bundesliga.com/en/bundesliga/videos?vid=bhhHkKyN", ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("ie_key"), "JWPlatform");
        CHECK_EQ(info.get_string("url"), "jwplatform:bhhHkKyN");
        CHECK_EQ(info.get_string("id"), "bhhHkKyN");
    }

    // ---- UnitedNationsWebTv ----
    {
        Value info = extract_url("https://webtv.un.org/en/asset/k1o/k1o7stmi6p", ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("ie_key"), "Kaltura");
        CHECK_EQ(info.get_string("url"), "kaltura:2503451:1_o7stmi6p");
    }

    // ---- Discogs ----
    {
        Value info = extract_url("https://www.discogs.com/release/1-The-Persuader-Stockholm", ctx);
        CHECK_EQ(info.get_string("_type"), "playlist");
        CHECK_EQ(info.get_string("id"), "release1");
        CHECK_EQ(info.get_string("title"), "Stockholm");
        CHECK_EQ(entry_count(info), size_t(2));
        CHECK_EQ(entry(info, 0).get_string("ie_key"), "Youtube");
        CHECK_EQ(entry(info, 0).get_string("url"), "https://www.youtube.com/watch?v=aaaaaaaaaaa");
        CHECK_EQ(entry(info, 0).get_string("title"), "Video One");
        CHECK_EQ(entry(info, 1).get_string("url"), "https://www.youtube.com/watch?v=bbbbbbbbbbb");
    }

    // ---- BFIPlayer ----
    {
        Value info = extract_url("https://player.bfi.org.uk/free/film/watch-computer-doctor-1974-online", ctx);
        CHECK_EQ(info.get_string("_type"), "playlist");
        CHECK_EQ(entry_count(info), size_t(2));
        CHECK_EQ(entry(info, 0).get_string("ie_key"), "Ooyala");
        CHECK_EQ(entry(info, 0).get_string("url"), "ooyala:htNnhlZjE60C9VySkQEIBtU-cNV1Xx63");
        CHECK_EQ(entry(info, 0).get_string("id"), "htNnhlZjE60C9VySkQEIBtU-cNV1Xx63");
        CHECK_EQ(entry(info, 0).get_string("title"), "Computer Doctor");
        CHECK_EQ(entry(info, 1).get_string("url"), "ooyala:second123");
        CHECK(entry(info, 1).find("title") == nullptr);
    }

    // ---- Sen ----
    {
        Value info = extract_url("https://www.sen.com/video/eef46eb1-4d79-4e28-be9d-bd937767f8c4", ctx);
        CHECK_EQ(info.get_string("id"), "eef46eb1-4d79-4e28-be9d-bd937767f8c4");
        CHECK_EQ(info.get_string("title"), "Hurricane Ian");
        CHECK_EQ(info.get_string("description"), "Florida, 28 Sep 2022");
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/sen.m3u8");
        const Value* tags = info.find("tags");
        CHECK(tags != nullptr && tags->is_array() && tags->as_array().size() == 3);
        if (tags && tags->is_array() && tags->as_array().size() == 3) {
            CHECK_EQ(tags->as_array()[0].as_string(), "North America");
            CHECK_EQ(tags->as_array()[1].as_string(), "Storm");
            CHECK_EQ(tags->as_array()[2].as_string(), "Weather");
        }
    }

    // ---- CozyTV ----
    {
        Value info = extract_url("https://cozy.tv/beardson/replays/2021-11-19_1", ctx);
        CHECK_EQ(info.get_string("id"), "beardson-2021-11-19_1");
        CHECK_EQ(info.get_string("title"), "pokemon pt2");
        CHECK_EQ(info.get_string("uploader"), "beardson");
        CHECK_EQ(info.get_string("upload_date"), "20211119");
        CHECK(info.find("was_live") && info.find("was_live")->as_bool());
        const Value* dur = info.find("duration");
        CHECK(dur != nullptr && dur->is_number() && dur->as_number() == 7981);
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cozycdn.foxtrotstream.xyz/replays/beardson/2021-11-19_1/index.m3u8");
        const Value* subs = info.find("subtitles");
        CHECK(subs != nullptr && subs->is_object());
    }

    // ---- Livestreamfails ----
    {
        Value info = extract_url("https://livestreamfails.com/clip/139200", ctx);
        CHECK_EQ(info.get_string("id"), "139200");
        CHECK_EQ(info.get_string("display_id"), "ConcernedLitigiousSalmonPeteZaroll-O8yo9W2L8OZEKhV2");
        CHECK_EQ(info.get_string("title"), "Streamer jumps off a trampoline at full speed");
        CHECK_EQ(info.get_string("creator"), "paradeev1ch");
        CHECK_EQ(info.get_string("thumbnail"), "https://livestreamfails-image-prod.b-cdn.net/image/img123");
        CHECK_EQ(info.get_string("url"), "https://livestreamfails-video-prod.b-cdn.net/video/139200.mp4");
        const Value* ts = info.find("timestamp");
        CHECK(ts != nullptr && ts->is_number() && ts->as_number() == 1656262785);
    }

    // ---- Masters ----
    {
        Value info = extract_url("https://www.masters.com/en_US/watch/2022-04-07/16493755593805191/sungjae_im_thursday_interview_2022.html", ctx);
        CHECK_EQ(info.get_string("id"), "16493755593805191");
        CHECK_EQ(info.get_string("title"), "Sungjae Im: Thursday Interview 2022");
        CHECK_EQ(info.get_string("upload_date"), "20220407");
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/masters.m3u8");
        const Value* thumbs = info.find("thumbnails");
        CHECK(thumbs != nullptr && thumbs->is_array() && thumbs->as_array().size() == 2);
        if (thumbs && thumbs->is_array() && thumbs->as_array().size() == 2) {
            CHECK_EQ(thumbs->as_array()[0].get_string("id"), "thumb");
            CHECK_EQ(thumbs->as_array()[0].get_string("url"), "https://cdn.example.com/m-thumb.jpg");
            CHECK_EQ(thumbs->as_array()[1].get_string("id"), "large");
        }
    }

    // ---- Mir24Tv ----
    {
        Value info = extract_url("https://mir24.tv/news/16635210/test-news", ctx);
        CHECK_EQ(info.get_string("id"), "16635210");
        CHECK_EQ(info.get_string("title"), "Mir24 Test Title");
        CHECK_EQ(info.get_string("thumbnail"), "https://images.mir24.tv/test.jpg");
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/mir24.m3u8");
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hls");
    }

    // ---- NowCanal ----
    {
        Value info = extract_url("https://www.nowcanal.pt/ultimas/detalhe/pedro-sousa-hjulmand-pode-ter-uma-saida-limpa-do-sporting-daqui-a-um-ano", ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("ie_key"), "BrightcoveNew");
        CHECK_EQ(info.get_string("url"), "https://players.brightcove.net/6108484330001/chhIqzukMq_default/index.html?videoId=6376598467112");
    }

    // ---- VODPlatform ----
    {
        Value info = extract_url("http://vod-platform.net/embed/RufMcytHDolTH1MuKHY9Fw", ctx);
        CHECK_EQ(info.get_string("id"), "RufMcytHDolTH1MuKHY9Fw");
        CHECK_EQ(info.get_string("title"), "LBCi News Test");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/vod-thumb.jpg");
        CHECK_EQ(fmt_count(info), size_t(2));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/vod.m3u8/playlist.m3u8");
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hls");
        CHECK_EQ(fmt(info, 1).get_string("url"), "rtmp://cdn.example.com/vod.m3u8");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "rtmp");
    }

    // ---- SenalColombiaLive ----
    {
        Value info = extract_url("https://www.senalcolombia.tv/senal-en-vivo", ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("ie_key"), "RTVCKaltura");
        CHECK_EQ(info.get_string("url"), "kaltura:123:abc456");
        CHECK_EQ(info.get_string("id"), "senal-en-vivo");
    }

    // ---- Funk ----
    {
        Value info = extract_url("https://www.funk.net/channel/ba-793/die-lustigsten-instrumente-aus-dem-internet-teil-2-1155821", ctx);
        CHECK_EQ(info.get_string("_type"), "url_transparent");
        CHECK_EQ(info.get_string("ie_key"), "Nexx");
        CHECK_EQ(info.get_string("url"), "nexx:741:1155821");
        CHECK_EQ(info.get_string("id"), "1155821");
        CHECK_EQ(info.get_string("display_id"), "die-lustigsten-instrumente-aus-dem-internet-teil-2");
    }

    // ---- BehindKink ----
    {
        Value info = extract_url("http://www.behindkink.com/2014/12/05/what-are-you-passionate-about-marley-blaze/", ctx);
        CHECK_EQ(info.get_string("id"), "37127");
        CHECK_EQ(info.get_string("display_id"), "what-are-you-passionate-about-marley-blaze");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/37127_720p.mp4");
        CHECK_EQ(info.get_string("title"), "What are you passionate about - Marley Blaze");
        CHECK_EQ(info.get_string("thumbnail"), "http://www.behindkink.com/wp-content/uploads/2014/12/blaze-1.jpg");
        CHECK_EQ(info.get_string("description"), "BehindKink desc");
        CHECK_EQ(info.get_string("upload_date"), "20141205");
        const Value* al = info.find("age_limit");
        CHECK(al != nullptr && al->is_number() && al->as_number() == 18);
    }

    // ---- LiveJournal ----
    {
        Value info = extract_url("https://andrei-bt.livejournal.com/video/album/407/?mode=view&id=51272", ctx);
        CHECK_EQ(info.get_string("_type"), "url_transparent");
        CHECK_EQ(info.get_string("ie_key"), "EaglePlatform");
        CHECK_EQ(info.get_string("id"), "51272");
        CHECK_EQ(info.get_string("title"), "video");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/lj.jpg");
        CHECK_EQ(info.get_string("url"), "eagleplatform:vc.videos.livejournal.com:1263729");
        const Value* ts = info.find("timestamp");
        CHECK(ts != nullptr && ts->is_number() && ts->as_number() == 1561406715);
    }

    // ---- PremiershipRugby ----
    {
        Value info = extract_url("https://www.premiershiprugby.com/watch/full-match-harlequins-v-newcastle-falcons", ctx);
        CHECK_EQ(info.get_string("id"), "0_mbkb7ldt");
        CHECK_EQ(info.get_string("display_id"), "full-match-harlequins-v-newcastle-falcons");
        CHECK_EQ(info.get_string("title"), "Full Match: Harlequins v Newcastle Falcons");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/prem.jpg");
        const Value* dur = info.find("duration");
        CHECK(dur != nullptr && dur->is_number() && dur->as_number() == 6093);
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/prem.m3u8");
        const Value* tags = info.find("tags");
        CHECK(tags != nullptr && tags->is_array() && tags->as_array().size() == 1);
        const Value* cats = info.find("categories");
        CHECK(cats != nullptr && cats->is_array() && cats->as_array().size() == 4);
        if (cats && cats->is_array() && cats->as_array().size() == 4)
            CHECK_EQ(cats->as_array()[3].as_string(), "gallaher premiership");
    }

    // ---- Alibaba ----
    // Upstream returns no formats here (see the note in extractors_group3.cpp).
    {
        Value info = extract_url("https://www.alibaba.com/product-detail/Kids-Entertainment-Bouncer-Bouncy-Castle-Waterslide_1601271126969.html", ctx);
        CHECK_EQ(info.get_string("id"), "6000280444270");
        CHECK_EQ(info.get_string("display_id"), "1601271126969");
        CHECK_EQ(info.get_string("title"), "Kids Entertainment Bouncer");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/ali.jpg");
        const Value* dur = info.find("duration");
        CHECK(dur != nullptr && dur->is_number() && dur->as_number() == 30);
        CHECK(info.find("formats") == nullptr);
    }

    // ---- Studyflix ----
    {
        Value info = extract_url("https://studyflix.de/ingenieurwissenschaften/arbeit-und-energie-ii-371", ctx);
        CHECK_EQ(info.get_string("id"), "371");
        CHECK_EQ(info.get_string("title"), "Arbeit und Energie Übung");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/study.jpg");
        const Value* dur = info.find("duration");
        CHECK(dur != nullptr && dur->is_number() && dur->as_number() == 459);
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/study.m3u8");
    }

    // ---- TheSun ----
    {
        Value info = extract_url("https://www.thesun.co.uk/tvandshowbiz/2261604/test/", ctx);
        CHECK_EQ(info.get_string("_type"), "playlist");
        CHECK_EQ(info.get_string("id"), "2261604");
        CHECK_EQ(info.get_string("title"), "Sun Test Title");
        CHECK_EQ(entry_count(info), size_t(2));
        CHECK_EQ(entry(info, 0).get_string("ie_key"), "BrightcoveNew");
        CHECK_EQ(entry(info, 0).get_string("url"), "http://players.brightcove.net/5067014667001/default_default/index.html?videoId=111");
        CHECK_EQ(entry(info, 0).get_string("id"), "111");
        CHECK_EQ(entry(info, 1).get_string("url"), "http://players.brightcove.net/5067014667001/default_default/index.html?videoId=222");
    }

    // ---- RoyaLive ----
    {
        Value info = extract_url("https://en.roya.tv/live-stream/1", ctx);
        CHECK_EQ(info.get_string("id"), "1");
        CHECK_EQ(info.get_string("title"), "Roya TV 2026-12-07 10:00");
        CHECK(info.find("is_live") && info.find("is_live")->as_bool());
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/roya.m3u8");
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hls");
    }

    // ---- MatchiTV ----
    {
        Value info = extract_url("https://matchi.tv/watch?s=0euhjzrxsjm", ctx);
        CHECK_EQ(info.get_string("id"), "0euhjzrxsjm");
        CHECK_EQ(info.get_string("title"), "Court 2 at Stratford Padel Club 2024-07-13T18:32:24");
        CHECK_EQ(info.get_string("thumbnail"), "https://thumbnails.padelgo.tv/0euhjzrxsjm.jpg");
        CHECK_EQ(info.get_string("upload_date"), "20240713");
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://streams.padelgo.tv/v2/streams/m3u8/0euhjzrxsjm/anonymous/playlist.m3u8");
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hls");
    }

    // ---- TheHighWire ----
    {
        Value info = extract_url("https://thehighwire.com/ark-videos/the-deposition-of-stanley-plotkin/", ctx);
        CHECK_EQ(info.get_string("id"), "the-deposition-of-stanley-plotkin");
        CHECK_EQ(info.get_string("title"), "THE DEPOSITION OF STANLEY PLOTKIN");
        CHECK_EQ(info.get_string("description"), "Highwire desc");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/hw.jpg");
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/hw.mp4");
        CHECK_EQ(fmt(info, 0).get_string("ext"), "mp4");
    }

    // ---- NonkTube ----
    {
        Value info = extract_url("https://www.nonktube.com/video/118636/test", ctx);
        CHECK_EQ(info.get_string("id"), "118636");
        CHECK_EQ(info.get_string("title"), "Sensual Wife Test");
        const Value* al = info.find("age_limit");
        CHECK(al != nullptr && al->is_number() && al->as_number() == 18);
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/nonk.mp4");
        CHECK_EQ(fmt(info, 0).get_string("ext"), "mp4");
    }

    // ---- LoveHomePorn ----
    {
        Value info = extract_url("http://lovehomeporn.com/video/48483/test-title", ctx);
        CHECK_EQ(info.get_string("id"), "48483");
        CHECK_EQ(info.get_string("display_id"), "test-title");
        CHECK_EQ(info.get_string("title"), "Stunning busty brunette test");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/lhp.jpg");
        const Value* dur = info.find("duration");
        CHECK(dur != nullptr && dur->is_number());
        if (dur) CHECK_NEAR(dur->as_number(), 238.47, 0.01);
        const Value* al = info.find("age_limit");
        CHECK(al != nullptr && al->is_number() && al->as_number() == 18);
        CHECK_EQ(fmt_count(info), size_t(2));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/lhp-sd.mp4");
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "sd");
        CHECK_EQ(fmt(info, 1).get_string("url"), "https://cdn.example.com/lhp-hd.mp4");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "hd");
    }

    return test_finish("extractors_group3");
}
