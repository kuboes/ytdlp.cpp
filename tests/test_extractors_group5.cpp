// Tests for src/extractors_group5.cpp (30 site extractors).
// The fetcher serves canned pages, so no real site is contacted.
// Fixtures are minimal pages containing exactly what each Python
// _real_extract reads (see yt-dlp-src/yt_dlp/extractor/*.py); expected
// values are from cpp/scripts/oracle_group5.py.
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

static const char* kSmil = R"SMIL(<smil><head><meta base="https://cdn.example.com/"/></head><body><switch><video src="mag-720.mp4" system-bitrate="2500000" width="1280" height="720"/><video src="mag-360.mp4" system-bitrate="800000" width="640" height="360"/></switch></body></smil>)SMIL";

static const std::map<std::string, std::string> kPages = {
    {"https://www.filmarchiv.at/de/filmarchiv-on/video/f_0305p7xKrXUPBwoNE9x6mh",
     R"PAGE(<html><body><title-div>FilmArchiv Test Title</title-div><div class="border-base-content"><div class="prose">FilmArchiv desc</div></div></body></html>)PAGE"},
    {"https://audioboom.com/posts/7398103",
     R"PAGE(<html><head><meta property="og:audio:title" content="Fallback Title"/><meta property="og:description" content="Fallback desc"/><meta property="og:audio:artist" content="Fallback Artist"/></head><body><div data-react-class="V5DetailPagePlayer" data-react-props="{&quot;clips&quot;: [{&quot;clipURLPriorToLoading&quot;: &quot;https://cdn.example.com/ab.mp3&quot;, &quot;title&quot;: &quot;AudioBoom Test&quot;, &quot;description&quot;: &quot;AB desc&quot;, &quot;formattedDescription&quot;: &quot;&lt;p&gt;AB formatted&lt;/p&gt;&quot;, &quot;duration&quot;: 4000.99, &quot;author&quot;: &quot;AB Author&quot;, &quot;author_url&quot;: &quot;https://audioboom.com/channel/ab&quot;}]}"></div><div class="avatar flex-shrink-0"><a href="https://audioboom.com/channel/avatar">x</a></div></body></html>)PAGE"},
    {"https://ta.bigo.tv/official_website/studio/getInternalStudioInfo",
     R"JSON({"code": 0, "msg": "ok", "data": {"alive": true, "roomId": "221338632", "roomTopic": "Bigo Live Test", "nick_name": "Bigo Host", "hls_src": "https://cdn.example.com/bigo.m3u8", "snapshot": "https://cdn.example.com/bigo.jpg"}})JSON"},
    {"https://mediaplayer.nobelprize.org/mediaplayer/?id=2636",
     R"PAGE(<html><head><meta name="caption" content="Nobel Test Title"/><meta name="duration" content="12:34"/><script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "Nobel LD Title", "description": "Nobel LD desc", "thumbnailUrl": "https://cdn.example.com/nobel.jpg", "uploadDate": "2024-01-15T10:00:00", "duration": "PT12M34S"}</script></head><body><span itemprop="description">Nobel span desc</span></body></html>)PAGE"},
    {"https://tweakers.net/video/s1playlist/9926/1920/1080/playlist.json",
     R"JSON({"items": [{"title": "Tweakers Test", "description": "TW desc", "poster": "https://cdn.example.com/tw.jpg", "duration": 300, "account": "tw-account", "locations": {"progressive": [{"label": "720p", "width": 1280, "height": 720, "sources": [{"src": "https://cdn.example.com/tw-720.mp4", "type": "video/mp4"}, {"src": "https://cdn.example.com/tw-720.webm", "type": "video/webm"}]}]}}]})JSON"},
    {"http://www.usatoday.com/media/cinematic/video/81729424/us-france-warn-syrian-regime-ahead-of-new-peace-talks/?ajax=true",
     R"PAGE(<html><body><div class="ui-video-data">{"id": 81729424, "title": "USA Today Test", "brightcove_id": "81729424", "thumbnail": "https://cdn.example.com/usa.jpg", "description": "USA desc", "length": "1:23", "asset_metadata": {"items": {"brightcoveaccount": "29906170001", "brightcoveid": "123456789"}}}</div></body></html>)PAGE"},
    {"https://zeenews.india.com/hindi/india/delhi-ncr-haryana/delhi-ncr/video/greater-noida-video-viral-on-social-media-attackers-beat-businessman-and-his-son-oppose-market-closed-atdnh/1402138",
     R"PAGE(<html><head><script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "Zee Test", "description": "Zee desc", "thumbnailUrl": "https://cdn.example.com/zee.jpg", "uploadDate": "2024-01-15T10:00:00", "duration": "PT5M30S", "embedUrl": "https://cdn.example.com/zee.m3u8"}</script></head><body></body></html>)PAGE"},
    {"https://aitube.kz/video?id=9291d29b-c038-49a1-ad42-3da2051d353c&playlistId=d55b1f5f-ef2a-4f23-b646-2a86275b86b7&season=1",
     R"PAGE(<html><head><script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "Aitube LD Title", "description": "Aitube LD desc", "thumbnailUrl": "https://cdn.example.com/ai-ld.jpg", "uploadDate": "2024-01-15T10:00:00"}</script><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"videoInfo": {"title": "Aitube Test", "description": "AI desc", "viewCount": 1234, "likeCount": 56, "channelTitle": "AI Channel", "channelId": "ch123", "coverUrl": "https://cdn.example.com/ai.jpg", "commentCount": 7, "channelSubscriberCount": 890}}}}</script></head><body></body></html>)PAGE"},
    {"https://www.ettu.tv/api/v3/contents/1573849/player-settings?device=desktop&language=en&showTitle=true",
     R"JSON({"title": "Ettu Test", "metaInformation": {"competition": "Ettu Competition"}, "image": "https://cdn.example.com/ettu.jpg", "date": "2024-01-15T10:00:00", "isLivestream": false, "streamAccess": "https://www.ettu.tv/api/v3/stream/1573849"})JSON"},
    {"https://www.ettu.tv/api/v3/stream/1573849",
     R"JSON({"data": {"stream": "https://cdn.example.com/ettu.m3u8"}})JSON"},
    {"http://www.gamestar.de/videos/trailer,3/hobbit-3-die-schlacht-der-fuenf-heere,76110.html",
     R"PAGE(<html><head><script type="application/ld+json">{"@context": "https://schema.org", "@type": "VideoObject", "name": "GameStar Test - GameStar", "description": "GS desc", "thumbnailUrl": "https://cdn.example.com/gs.jpg", "uploadDate": "2024-01-15T10:00:00", "duration": "PT3M00S", "interactionCount": "9876"}</script></head><body><span>Kommentare</span> <span class="count"> ( 42 )</span></body></html>)PAGE"},
    {"https://classics.nascar.com/video/Ka5qGuxzZ~SIvJii7uAC~wszPshklHN",
     R"PAGE(<html><head><script id="__NEXT_DATA__" type="application/json">{"props": {"pageProps": {"contentData": {"input": {"name": "Nascar Test", "description": "NASCAR desc", "thumbnail": "https://cdn.example.com/nas.jpg", "settings": {"tags": ["racing", "nascar"]}, "start_time": "2024-01-15T10:00:00Z", "src": "https://cdn.example.com/nas.m3u8"}, "overlay": {"data": {"timelines": [{"events": [{"timestamp": "10.5", "name": "Start"}, {"timestamp": "120", "name": "Finish"}, {"timestamp": null, "name": "NoTime"}]}]}}}}}}</script></head><body></body></html>)PAGE"},
    {"http://urort.p3.no/breeze/urort/TrackDTOViews?$filter=InternalBandUrl%20eq%20%27Gerilja%27&$orderby=Released%20desc&$expand=Tags%2CFiles",
     R"JSON([{"BandId": 123, "$id": "abc", "Title": "Urort Song", "BandName": "Gerilja", "Image": "urort.jpg", "Released": "2022-07-07T00:00:00", "Files": [{"Quality": 192, "FileType": "mp3", "FileRef": "track.mp3"}, {"Quality": 320, "FileType": "flac", "FileRef": "track.flac"}]}])JSON"},
    {"https://www.wimbledon.com/relatedcontent/rest/v2/wim_v1/en/content/wim_v1_6330247525112_en",
     R"JSON({"title": "Wimbledon Test", "description": "WIM desc", "metadata": {"duration": "1:23"}})JSON"},
    {"https://dal.walla.co.il/media/3611585?origin=player.maariv.co.il",
     R"JSON({"data": {"title": "Maariv Test", "upload_date": "2024-01-15 10:00:00", "video": {"url": "https://cdn.example.com/maariv.m3u8", "duration": 120, "stream_urls": [{"stream_url": "https://cdn.example.com/maariv-720.mp4"}]}}})JSON"},
    {"https://www.magentamusik.de/marty-friedman-woa-2023-9208205928595409235",
     R"PAGE(<html><body><div data-js-element="o-video-player__config">{"assetId": "9208205928595409235"}</div></body></html>)PAGE"},
    {"https://wcps.t-online.de/cvss/magentamusic/vodclient/v2/assetdetails/58938/9208205928595409235",
     R"JSON({"content": {"partnerInformation": [{"reference": "mag-video-1"}]}})JSON"},
    {"https://wcps.t-online.de/cvss/magentamusic/vodclient/v2/player/58935/mag-video-1/Main%20Movie",
     R"JSON({"content": {"feature": {"representations": [{"contentPackages": [{"media": {"href": "https://cdn.example.com/mag.smil"}}]}], "metadata": {"title": "Magenta Test", "originalTitle": "Magenta Orig", "longDescription": "MAG desc", "runtimeInSeconds": 3600, "countriesOfProduction": ["DE", "AT"], "yearOfProduction": 2023, "mainGenre": "Rock"}}}})JSON"},
    {"http://www.metacritic.com/game/playstation-4/infamous-second-son/trailers/3698222",
     R"PAGE(<html><body><p><b>Description:</b>Meta desc here</p></body></html>)PAGE"},
    {"http://www.metacritic.com/video_data?video=3698222",
     R"XML(<root><playList><clip><id>3698222</id><title>Metacritic Test</title><duration>90</duration><httpURI><videoFile><rate>720</rate><filePath>https://cdn.example.com/meta720.mp4</filePath></videoFile><videoFile><rate>360</rate><filePath>https://cdn.example.com/meta360.mp4</filePath></videoFile></httpURI></clip></playList></root>)XML"},
    {"https://api.screen9.com/embed/8kTNEjvoXGM33dmWwF0uDA",
     R"PAGE(<html><body><script>var config = {"src": [{"type": "application/x-mpegURL", "src": "https://cdn.example.com/s9.m3u8"}, {"type": "video/mp4", "src": "https://cdn.example.com/s9.mp4"}], "plugins": {"title": {"title": "Screen9 Test", "description": "S9 desc"}, "googleAnalytics": {"title": "GA Title"}, "share": {"mediaTitle": "Share Title"}}, "poster": "https://cdn.example.com/s9.jpg"};</script></body></html>)PAGE"},
    {"https://gameclips.io/Iabdulelah/074a69a9-5faf-46aa-b93b-9909c1720325",
     R"PAGE(<html><head><meta property="og:title" content="Xbox Test Clip"/></head><body><video><source src="https://cdn.example.com/xbox.mp4" type="video/mp4"/></video><p>Recorded: 15-Jan-2024</p><p>Size: 12 MB</p><p>Duration: 30 Seconds</p><p>Views: 1234</p></body></html>)PAGE"},
    {"http://www.bild.de/video/clip/apple-ipad-air/das-koennen-die-neuen-ipads-38184146,view=json.bild.html",
     R"JSON({"title": "Bild &amp; Title", "description": "Bild &amp; desc", "poster": "https://cdn.example.com/bild.jpg", "durationSec": 120, "clipList": [{"srces": [{"type": "application/x-mpegURL", "src": "https://cdn.example.com/bild.m3u8"}, {"type": "video/mp4", "src": "https://cdn.example.com/bild.mp4"}, {"type": "video/webm", "src": "https://cdn.example.com/bild.webm"}]}]})JSON"},
    {"https://erocast.me/track/9787/f",
     R"PAGE(<html><body><script> var song_data_9787 = {"file_url": "https://cdn.example.com/ero.m3u8", "title": "Erocast Test", "description": "Ero desc", "created_at": "2024-01-15T10:00:00Z", "updated_at": "2024-01-16T10:00:00Z", "user": {"name": "Ero User", "id": 42, "permalink_url": "https://erocast.me/user/42"}, "artwork_url": "https://cdn.example.com/ero.jpg", "duration": 300, "plays": 999, "comment_count": 11, "permalink_url": "https://erocast.me/track/9787/f"} </script></body></html>)PAGE"},
    {"https://ott-widget.kinopoisk.ru/v1/kp/?kpId=81041",
     R"PAGE(<html><body><script type="application/json">{"models": {"filmStatus": {"title": "KP Test", "originalTitle": "KP Orig", "descriptscription": "KP desc", "coverUrl": "https://cdn.example.com/kp.jpg", "duration": 5400, "restrictionAge": 12}, "playlistEntity": {"uri": "https://cdn.example.com/kp.m3u8"}}}</script></body></html>)PAGE"},
    {"https://vodapi.aph.gov.au/api/search/parlview/3406614",
     R"JSON({"videoDetails": {"parlViewTitle": "Parlview Test", "parlViewDescription": "Parl desc", "recordingFrom": "2024-01-15T10:00:00", "thumbUrl": "https://cdn.example.com/parl.jpg", "files": {"file": {"url": "https://cdn.example.com/parl.m3u8", "duration": "01:02:03:00"}}}})JSON"},
    {"https://stripchat.com/Joselin_Flower",
     R"PAGE(<html><head><meta property="og:description" content="Strip desc"/></head><body><script> window.__PRELOADED_STATE__ = {"viewCam": {"model": {"id": "12345", "isLive": true}}, "config": {"data": {"features": {"hlsFallback": {"fallbackDomains": {"hlsStreamHost": "hls1.example.com"}}}}}};</script></body></html>)PAGE"},
    {"https://media1.vocaroo.com/mp3/1de8yA3LNe77", ""},
    {"https://elonet.finna.fi/Record/kavi.elonet_elokuva_107867",
     R"PAGE(<html><head><meta property="og:title" content="Elonet Test"/><meta property="og:description" content="Elo desc"/><meta property="og:image" content="https://cdn.example.com/elo.jpg"/></head><body><div id='video-data' data-video-sources="[{&quot;src&quot;: &quot;https://cdn.example.com/elo.m3u8&quot;}]"></div></body></html>)PAGE"},
    {"https://www.liputan6.com/news/read/5007510/video-duh-perawat-rs-di-medan-diduga-salah-berikan-obat-ke-pasien",
     R"PAGE(<html><body><script>window.kmklabs.gtm = {"videos": {"video_1": {"video_id": "7082543"}}};</script></body></html>)PAGE"},
    {"https://news.cgtn.com/news/2021-03-09/Up-and-Out-of-Poverty-Ep-1-A-solemn-promise-YuOUaOzGQU/index.html",
     R"PAGE(<html><head><meta property="og:title" content="CGTN Test"/><meta property="og:description" content="CGTN desc"/><meta property="og:image" content="https://cdn.example.com/cgtn.jpg"/></head><body><div data-video ="https://cdn.example.com/cgtn.m3u8"></div><span class="date"> 2024-01-15 10:00:00 </span><span class="section"> World </span><div class="news-author-name"> CGTN Author </div></body></html>)PAGE"},
    {"https://hitrecord.org/api/web/records/2954362",
     R"JSON({"title": "HitRecord Test", "source_url": {"mp4_url": "https://cdn.example.com/hr.mp4"}, "body": "<p>HR desc</p>", "duration": 123456, "created_at_i": 1700000000, "user": {"username": "hruser", "id": 777}, "total_views_count": 1000, "hearts_count": 50, "comments_count": 5, "tags": [{"text": "tag1"}, {"text": "tag2"}, {}]})JSON"},
    {"https://www.zhihu.com/api/v4/zvideos/1342930761977176064",
     R"JSON({"title": "Zhihu Test", "video": {"playlist": {"hd": {"url": "https://cdn.example.com/zhihu-hd.mp4", "sample_rate": 44100, "size": 12345, "fps": 30, "height": 720, "bitrate": 2000.5, "width": 1280}}, "thumbnail": "https://cdn.example.com/zhihu.jpg", "duration": 60.5}, "image_url": "https://cdn.example.com/zhihu-img.jpg", "author": {"name": "ZH Author", "id": "zh123", "url_token": "zhtoken"}, "published_at": 1700000000, "play_count": 5000, "liked_count": 300, "comment_count": 20})JSON"},
    {"https://www.rockstargames.com/videoplayer/videos/get-video.json?id=11544&locale=en_us",
     R"JSON({"video": {"title": "Rockstar Test", "description": "RS desc", "screencap": "//cdn.example.com/rs.jpg", "created": "2024-01-15T10:00:00Z", "files_processed": {"video/mp4": [{"src": "//cdn.example.com/rs-720.mp4", "resolution": "720p"}, {"src": "//cdn.example.com/rs-1080.mp4", "resolution": "1080p"}]}}})JSON"},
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
        if (url.size() >= 5 && url.compare(url.size() - 5, 5, ".smil") == 0)
            return FetchResult{kSmil, url};
        if (url.size() >= 5 && url.compare(url.size() - 5, 5, ".m3u8") == 0)
            return FetchResult{kM3u8Media, url};
        if (url.find("aitube.kz") != std::string::npos &&
            url.size() >= 6 && url.compare(url.size() - 6, 6, "/video") == 0)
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

static std::string thumb_url(const Value& info) {
    const Value* v = info.find("thumbnails");
    if (!v || !v->is_array() || v->as_array().empty()) return "";
    const Value* u = v->as_array()[0].find("url");
    return u && u->is_string() ? u->as_string() : "";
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

    // ---- URL matching: every group5 extractor matches its own URL ----
    {
        const std::vector<std::pair<std::string, std::string>> cases = {
            {"https://www.filmarchiv.at/de/filmarchiv-on/video/f_0305p7xKrXUPBwoNE9x6mh", "FilmArchiv"},
            {"https://audioboom.com/posts/7398103-asim-chaudhry", "AudioBoom"},
            {"https://www.bigo.tv/ja/221338632", "Bigo"},
            {"https://www.nobelprize.org/mediaplayer/?id=2636", "NobelPrize"},
            {"https://tweakers.net/video/9926/new-nintendo-3ds-xl-op-alle-fronten-beter.html", "Tweakers"},
            {"http://www.usatoday.com/media/cinematic/video/81729424/us-france-warn-syrian-regime-ahead-of-new-peace-talks/", "USAToday"},
            {"https://zeenews.india.com/hindi/india/delhi-ncr-haryana/delhi-ncr/video/greater-noida-video-viral-on-social-media-attackers-beat-businessman-and-his-son-oppose-market-closed-atdnh/1402138", "ZeeNews"},
            {"https://aitube.kz/video?id=9291d29b-c038-49a1-ad42-3da2051d353c&playlistId=d55b1f5f-ef2a-4f23-b646-2a86275b86b7&season=1", "AitubeKZVideo"},
            {"https://www.ettu.tv/en-int/playerpage/1573849", "EttuTv"},
            {"http://www.gamestar.de/videos/trailer,3/hobbit-3-die-schlacht-der-fuenf-heere,76110.html", "GameStar"},
            {"https://classics.nascar.com/video/Ka5qGuxzZ~SIvJii7uAC~wszPshklHN", "NascarClassics"},
            {"https://urort.p3.no/#!/Band/Gerilja", "Urort"},
            {"https://www.wimbledon.com/en_GB/video/media/6330247525112.html", "Wimbledon"},
            {"https://player.maariv.co.il/public/player.html?player=maariv-desktop&media=3611585", "Maariv"},
            {"https://www.magentamusik.de/marty-friedman-woa-2023-9208205928595409235", "MagentaMusik"},
            {"http://www.metacritic.com/game/playstation-4/infamous-second-son/trailers/3698222", "Metacritic"},
            {"https://api.screen9.com/embed/8kTNEjvoXGM33dmWwF0uDA", "Screen9"},
            {"http://xboxclips.com/video.php?uid=2533274823424419&gamertag=Iabdulelah&vid=074a69a9-5faf-46aa-b93b-9909c1720325", "XboxClips"},
            {"http://www.bild.de/video/clip/apple-ipad-air/das-koennen-die-neuen-ipads-38184146.bild.html", "Bild"},
            {"https://erocast.me/track/9787/f", "Erocast"},
            {"https://www.kinopoisk.ru/film/81041/watch/", "KinoPoisk"},
            {"https://www.aph.gov.au/News_and_Events/Watch_Read_Listen/ParlView/video/3406614", "Parlview"},
            {"https://stripchat.com/Joselin_Flower", "Stripchat"},
            {"https://vocaroo.com/1de8yA3LNe77", "Vocaroo"},
            {"https://elonet.finna.fi/Record/kavi.elonet_elokuva_107867", "Elonet"},
            {"https://www.liputan6.com/news/read/5007510/video-duh-perawat-rs-di-medan-diduga-salah-berikan-obat-ke-pasien", "Liputan6"},
            {"https://news.cgtn.com/news/2021-03-09/Up-and-Out-of-Poverty-Ep-1-A-solemn-promise-YuOUaOzGQU/index.html", "CGTN"},
            {"https://hitrecord.org/records/2954362", "HitRecord"},
            {"https://www.zhihu.com/zvideo/1342930761977176064", "Zhihu"},
            {"https://www.rockstargames.com/videos/video/11544/", "RockstarGames"},
        };
        for (const auto& [u, key] : cases) {
            InfoExtractor* ie = find_extractor(u);
            CHECK(ie != nullptr);
            if (ie) CHECK_EQ(ie->ie_key(), key);
        }
    }

    // ---- FilmArchiv ----
    {
        Value info = extract_url("https://www.filmarchiv.at/de/filmarchiv-on/video/f_0305p7xKrXUPBwoNE9x6mh", ctx);
        CHECK_EQ(info.get_string("id"), "f_0305p7xKrXUPBwoNE9x6mh");
        CHECK_EQ(info.get_string("title"), "FilmArchiv Test Title");
        CHECK_EQ(info.get_string("description"), "FilmArchiv desc");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.filmarchiv.at/f_0305/p7xKrXUPBwoNE9x6mh_v1/poster.jpg");
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.filmarchiv.at/f_0305/p7xKrXUPBwoNE9x6mh_v1_sv1/playlist.m3u8");
    }

    // ---- AudioBoom ----
    {
        Value info = extract_url("https://audioboom.com/posts/7398103-asim-chaudhry", ctx);
        CHECK_EQ(info.get_string("id"), "7398103");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/ab.mp3");
        CHECK_EQ(info.get_string("title"), "AudioBoom Test");
        CHECK_EQ(info.get_string("description"), "AB desc");
        CHECK_NEAR(info_num(info, "duration"), 4000.99, 0.001);
        CHECK_EQ(info.get_string("uploader"), "AB Author");
        CHECK_EQ(info.get_string("uploader_url"), "https://audioboom.com/channel/ab");
    }

    // ---- Bigo ----
    {
        Value info = extract_url("https://www.bigo.tv/ja/221338632", ctx);
        CHECK_EQ(info.get_string("id"), "221338632");
        CHECK_EQ(info.get_string("title"), "Bigo Live Test");
        CHECK_EQ(info.get_string("uploader"), "Bigo Host");
        CHECK_EQ(info.get_string("uploader_id"), "221338632");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/bigo.jpg");
        const Value* live = info.find("is_live");
        CHECK(live != nullptr && live->is_bool() && live->as_bool());
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/bigo.m3u8");
    }

    // ---- NobelPrize ----
    {
        Value info = extract_url("https://www.nobelprize.org/mediaplayer/?id=2636", ctx);
        CHECK_EQ(info.get_string("id"), "2636");
        CHECK_EQ(info.get_string("title"), "Nobel Test Title");
        CHECK_EQ(info.get_string("description"), "Nobel span desc");
        CHECK_NEAR(info_num(info, "duration"), 754, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1705312800, 0.001);
        CHECK_EQ(thumb_url(info), "https://cdn.example.com/nobel.jpg");
    }

    // ---- Tweakers ----
    {
        Value info = extract_url("https://tweakers.net/video/9926/new-nintendo-3ds-xl-op-alle-fronten-beter.html", ctx);
        CHECK_EQ(info.get_string("id"), "9926");
        CHECK_EQ(info.get_string("title"), "Tweakers Test");
        CHECK_EQ(info.get_string("description"), "TW desc");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/tw.jpg");
        CHECK_NEAR(info_num(info, "duration"), 300, 0.001);
        CHECK_EQ(info.get_string("uploader_id"), "tw-account");
        CHECK_EQ(fmt_count(info), size_t(2));
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "720p");
        CHECK_EQ(fmt(info, 0).get_string("ext"), "mp4");
        CHECK_NEAR(fmt_num(fmt(info, 0), "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(fmt(info, 0), "height"), 720, 0.001);
        CHECK_EQ(fmt(info, 1).get_string("ext"), "webm");
    }

    // ---- USAToday ----
    {
        Value info = extract_url("http://www.usatoday.com/media/cinematic/video/81729424/us-france-warn-syrian-regime-ahead-of-new-peace-talks/", ctx);
        CHECK_EQ(info.get_string("_type"), "url_transparent");
        CHECK_EQ(info.get_string("ie_key"), "BrightcoveNew");
        CHECK_EQ(info.get_string("id"), "81729424");
        CHECK_EQ(info.get_string("title"), "USA Today Test");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/usa.jpg");
        CHECK_EQ(info.get_string("description"), "USA desc");
        CHECK_NEAR(info_num(info, "duration"), 83, 0.001);
        CHECK_EQ(info.get_string("url"), "http://players.brightcove.net/29906170001/default_default/index.html?videoId=123456789");
    }

    // ---- ZeeNews ----
    {
        Value info = extract_url("https://zeenews.india.com/hindi/india/delhi-ncr-haryana/delhi-ncr/video/greater-noida-video-viral-on-social-media-attackers-beat-businessman-and-his-son-oppose-market-closed-atdnh/1402138", ctx);
        CHECK_EQ(info.get_string("id"), "1402138");
        CHECK_EQ(info.get_string("display_id"), "greater-noida-video-viral-on-social-media-attackers-beat-businessman-and-his-son-oppose-market-closed-atdnh");
        CHECK_EQ(info.get_string("title"), "Zee Test");
        CHECK_EQ(info.get_string("description"), "Zee desc");
        CHECK_NEAR(info_num(info, "duration"), 330, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1705312800, 0.001);
        CHECK_EQ(thumb_url(info), "https://cdn.example.com/zee.jpg");
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/zee.m3u8");
    }

    // ---- AitubeKZVideo ----
    {
        Value info = extract_url("https://aitube.kz/video?id=9291d29b-c038-49a1-ad42-3da2051d353c&playlistId=d55b1f5f-ef2a-4f23-b646-2a86275b86b7&season=1", ctx);
        CHECK_EQ(info.get_string("id"), "9291d29b-c038-49a1-ad42-3da2051d353c");
        CHECK_EQ(info.get_string("title"), "Aitube Test");
        CHECK_EQ(info.get_string("description"), "AI desc");
        CHECK_NEAR(info_num(info, "view_count"), 1234, 0.001);
        CHECK_NEAR(info_num(info, "like_count"), 56, 0.001);
        CHECK_EQ(info.get_string("channel"), "AI Channel");
        CHECK_EQ(info.get_string("channel_id"), "ch123");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/ai.jpg");
        CHECK_NEAR(info_num(info, "comment_count"), 7, 0.001);
        CHECK_NEAR(info_num(info, "channel_follower_count"), 890, 0.001);
        CHECK_EQ(thumb_url(info), "https://cdn.example.com/ai-ld.jpg");
        CHECK_NEAR(info_num(info, "timestamp"), 1705312800, 0.001);
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://api-http.aitube.kz/kz.aitudala.aitube.staticaccess/video/9291d29b-c038-49a1-ad42-3da2051d353c/video");
    }

    // ---- EttuTv ----
    {
        Value info = extract_url("https://www.ettu.tv/en-int/playerpage/1573849", ctx);
        CHECK_EQ(info.get_string("id"), "1573849");
        CHECK_EQ(info.get_string("title"), "Ettu Test");
        CHECK_EQ(info.get_string("description"), "Ettu Competition");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/ettu.jpg");
        CHECK_NEAR(info_num(info, "timestamp"), 1705312800, 0.001);
        const Value* live = info.find("is_live");
        CHECK(live != nullptr && live->is_bool() && !live->as_bool());
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/ettu.m3u8");
    }

    // ---- GameStar ----
    {
        Value info = extract_url("http://www.gamestar.de/videos/trailer,3/hobbit-3-die-schlacht-der-fuenf-heere,76110.html", ctx);
        CHECK_EQ(info.get_string("id"), "76110");
        CHECK_EQ(info.get_string("title"), "GameStar Test");
        CHECK_EQ(info.get_string("description"), "GS desc");
        CHECK_NEAR(info_num(info, "duration"), 180, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1705312800, 0.001);
        CHECK_EQ(thumb_url(info), "https://cdn.example.com/gs.jpg");
        CHECK_NEAR(info_num(info, "view_count"), 9876, 0.001);
        CHECK_NEAR(info_num(info, "comment_count"), 42, 0.001);
        CHECK_EQ(info.get_string("url"), "http://gamestar.de/_misc/videos/portal/getVideoUrl.cfm?premium=0&videoId=76110");
        CHECK_EQ(info.get_string("ext"), "mp4");
    }

    // ---- NascarClassics ----
    {
        Value info = extract_url("https://classics.nascar.com/video/Ka5qGuxzZ~SIvJii7uAC~wszPshklHN", ctx);
        CHECK_EQ(info.get_string("id"), "Ka5qGuxzZ~SIvJii7uAC~wszPshklHN");
        CHECK_EQ(info.get_string("title"), "Nascar Test");
        CHECK_EQ(info.get_string("description"), "NASCAR desc");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/nas.jpg");
        CHECK_NEAR(info_num(info, "timestamp"), 1705312800, 0.001);
        CHECK_EQ(arr_count(info, "tags"), size_t(2));
        CHECK_EQ(arr_str(info, "tags", 0), "racing");
        CHECK_EQ(arr_str(info, "tags", 1), "nascar");
        CHECK_EQ(arr_count(info, "chapters"), size_t(2));
        const Value* ch = info.find("chapters");
        CHECK(ch != nullptr);
        if (ch) {
            CHECK_NEAR(ch->as_array()[0].find("start_time")->as_number(), 10.5, 0.001);
            CHECK_EQ(ch->as_array()[0].get_string("title"), "Start");
            CHECK_NEAR(ch->as_array()[1].find("start_time")->as_number(), 120, 0.001);
            CHECK_EQ(ch->as_array()[1].get_string("title"), "Finish");
        }
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/nas.m3u8");
    }

    // ---- Urort ----
    {
        Value info = extract_url("https://urort.p3.no/#!/Band/Gerilja", ctx);
        CHECK_EQ(info.get_string("_type"), "playlist");
        CHECK_EQ(info.get_string("id"), "Gerilja");
        CHECK_EQ(info.get_string("title"), "Gerilja");
        CHECK_EQ(entry_count(info), size_t(1));
        const Value& e = entry(info, 0);
        CHECK_EQ(e.get_string("id"), "123-abc");
        CHECK_EQ(e.get_string("title"), "Urort Song");
        CHECK_EQ(e.get_string("uploader"), "Gerilja");
        CHECK_EQ(e.get_string("uploader_id"), "Gerilja");
        CHECK_EQ(e.get_string("thumbnail"), "http://urort.p3.no/cloud/images/urort.jpg");
        CHECK_EQ(e.get_string("upload_date"), "20220707");
        const Value* ef = e.find("formats");
        CHECK(ef != nullptr && ef->as_array().size() == 2);
        if (ef && ef->as_array().size() == 2) {
            CHECK_EQ(ef->as_array()[0].get_string("format_id"), "mp3-192");
            CHECK_NEAR(ef->as_array()[0].find("tbr")->as_number(), 192, 0.001);
            CHECK_NEAR(ef->as_array()[0].find("quality")->as_number(), 3, 0.001);
            CHECK_EQ(ef->as_array()[0].get_string("url"), "http://p3urort.blob.core.windows.net/tracks/track.mp3");
            CHECK_EQ(ef->as_array()[1].get_string("format_id"), "flac-320");
            CHECK_NEAR(ef->as_array()[1].find("quality")->as_number(), 2, 0.001);
        }
    }

    // ---- Wimbledon ----
    {
        Value info = extract_url("https://www.wimbledon.com/en_GB/video/media/6330247525112.html", ctx);
        CHECK_EQ(info.get_string("_type"), "url_transparent");
        CHECK_EQ(info.get_string("ie_key"), "BrightcoveNew");
        CHECK_EQ(info.get_string("id"), "6330247525112");
        CHECK_EQ(info.get_string("title"), "Wimbledon Test");
        CHECK_EQ(info.get_string("description"), "WIM desc");
        CHECK_NEAR(info_num(info, "duration"), 83, 0.001);
        CHECK_EQ(info.get_string("url"), "http://players.brightcove.net/3506358525001/default_default/index.html?videoId=6330247525112");
    }

    // ---- Maariv ----
    {
        Value info = extract_url("https://player.maariv.co.il/public/player.html?player=maariv-desktop&media=3611585", ctx);
        CHECK_EQ(info.get_string("id"), "3611585");
        CHECK_EQ(info.get_string("title"), "Maariv Test");
        CHECK_NEAR(info_num(info, "duration"), 120, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1705312800, 0.001);
        CHECK_EQ(fmt_count(info), size_t(2));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/maariv.m3u8");
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hls");
        CHECK_EQ(fmt(info, 1).get_string("url"), "https://cdn.example.com/maariv-720.mp4");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "http");
    }

    // ---- MagentaMusik ----
    {
        Value info = extract_url("https://www.magentamusik.de/marty-friedman-woa-2023-9208205928595409235", ctx);
        CHECK_EQ(info.get_string("id"), "mag-video-1");
        CHECK_EQ(info.get_string("display_id"), "marty-friedman-woa-2023-9208205928595409235");
        CHECK_EQ(info.get_string("title"), "Magenta Test");
        CHECK_EQ(info.get_string("alt_title"), "Magenta Orig");
        CHECK_EQ(info.get_string("description"), "MAG desc");
        CHECK_NEAR(info_num(info, "duration"), 3600, 0.001);
        CHECK_EQ(info.get_string("location"), "DE, AT");
        CHECK_NEAR(info_num(info, "release_year"), 2023, 0.001);
        CHECK_EQ(arr_str(info, "categories", 0), "Rock");
        CHECK_EQ(fmt_count(info), size_t(2));
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "http-2500");
        CHECK_NEAR(fmt_num(fmt(info, 0), "tbr"), 2500, 0.001);
        CHECK_NEAR(fmt_num(fmt(info, 0), "width"), 1280, 0.001);
        CHECK_NEAR(fmt_num(fmt(info, 0), "height"), 720, 0.001);
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/mag-720.mp4");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "http-800");
        CHECK_EQ(fmt(info, 1).get_string("url"), "https://cdn.example.com/mag-360.mp4");
    }

    // ---- Metacritic ----
    {
        Value info = extract_url("http://www.metacritic.com/game/playstation-4/infamous-second-son/trailers/3698222", ctx);
        CHECK_EQ(info.get_string("id"), "3698222");
        CHECK_EQ(info.get_string("title"), "Metacritic Test");
        CHECK_EQ(info.get_string("description"), "Meta desc here");
        CHECK_NEAR(info_num(info, "duration"), 90, 0.001);
        CHECK_EQ(fmt_count(info), size_t(2));
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "720");
        CHECK_NEAR(fmt_num(fmt(info, 0), "tbr"), 720, 0.001);
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/meta720.mp4");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "360");
        CHECK_EQ(fmt(info, 1).get_string("url"), "https://cdn.example.com/meta360.mp4");
    }

    // ---- Screen9 ----
    {
        Value info = extract_url("https://api.screen9.com/embed/8kTNEjvoXGM33dmWwF0uDA", ctx);
        CHECK_EQ(info.get_string("id"), "8kTNEjvoXGM33dmWwF0uDA");
        CHECK_EQ(info.get_string("title"), "Screen9 Test");
        CHECK_EQ(info.get_string("description"), "S9 desc");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/s9.jpg");
        CHECK_EQ(fmt_count(info), size_t(2));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/s9.m3u8");
        CHECK_EQ(fmt(info, 1).get_string("url"), "https://cdn.example.com/s9.mp4");
        CHECK_EQ(fmt(info, 1).get_string("format"), "mp4");
    }

    // ---- XboxClips ----
    {
        Value info = extract_url("http://xboxclips.com/video.php?uid=2533274823424419&gamertag=Iabdulelah&vid=074a69a9-5faf-46aa-b93b-9909c1720325", ctx);
        CHECK_EQ(info.get_string("id"), "074a69a9-5faf-46aa-b93b-9909c1720325");
        CHECK_EQ(info.get_string("title"), "Xbox Test Clip");
        CHECK_EQ(info.get_string("upload_date"), "20240115");
        CHECK_NEAR(info_num(info, "duration"), 30, 0.001);
        CHECK_NEAR(info_num(info, "filesize_approx"), 12000000, 0.001);
        CHECK_NEAR(info_num(info, "view_count"), 1234, 0.001);
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/xbox.mp4");
    }

    // ---- Bild ----
    {
        Value info = extract_url("http://www.bild.de/video/clip/apple-ipad-air/das-koennen-die-neuen-ipads-38184146.bild.html", ctx);
        CHECK_EQ(info.get_string("id"), "38184146");
        CHECK_EQ(info.get_string("title"), "Bild & Title");
        CHECK_EQ(info.get_string("description"), "Bild & desc");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/bild.jpg");
        CHECK_NEAR(info_num(info, "duration"), 120, 0.001);
        CHECK_EQ(fmt_count(info), size_t(2));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/bild.m3u8");
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hls");
        CHECK_EQ(fmt(info, 1).get_string("url"), "https://cdn.example.com/bild.mp4");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "http-mp4");
    }

    // ---- Erocast ----
    {
        Value info = extract_url("https://erocast.me/track/9787/f", ctx);
        CHECK_EQ(info.get_string("id"), "9787");
        CHECK_EQ(info.get_string("title"), "Erocast Test");
        CHECK_EQ(info.get_string("description"), "Ero desc");
        CHECK_NEAR(info_num(info, "duration"), 300, 0.001);
        CHECK_NEAR(info_num(info, "age_limit"), 18, 0.001);
        CHECK_EQ(info.get_string("uploader"), "Ero User");
        CHECK_EQ(info.get_string("uploader_id"), "42");
        CHECK_EQ(info.get_string("uploader_url"), "https://erocast.me/user/42");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/ero.jpg");
        CHECK_NEAR(info_num(info, "view_count"), 999, 0.001);
        CHECK_NEAR(info_num(info, "comment_count"), 11, 0.001);
        CHECK_NEAR(info_num(info, "release_timestamp"), 1705312800, 0.001);
        CHECK_NEAR(info_num(info, "modified_timestamp"), 1705399200, 0.001);
        CHECK_EQ(info.get_string("webpage_url"), "https://erocast.me/track/9787/f");
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/ero.m3u8");
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hls");
    }

    // ---- KinoPoisk ----
    {
        Value info = extract_url("https://www.kinopoisk.ru/film/81041/watch/", ctx);
        CHECK_EQ(info.get_string("id"), "81041");
        CHECK_EQ(info.get_string("title"), "KP Test");
        CHECK_EQ(info.get_string("description"), "KP desc");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/kp.jpg");
        CHECK_NEAR(info_num(info, "duration"), 5400, 0.001);
        CHECK_NEAR(info_num(info, "age_limit"), 12, 0.001);
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/kp.m3u8");
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hls");
    }

    // ---- Parlview ----
    {
        Value info = extract_url("https://www.aph.gov.au/News_and_Events/Watch_Read_Listen/ParlView/video/3406614", ctx);
        CHECK_EQ(info.get_string("id"), "3406614");
        CHECK_EQ(info.get_string("title"), "Parlview Test");
        CHECK_EQ(info.get_string("description"), "Parl desc");
        CHECK_NEAR(info_num(info, "duration"), 3723, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1705312800, 0.001);
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/parl.jpg");
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/parl.m3u8");
    }

    // ---- Stripchat ----
    {
        Value info = extract_url("https://stripchat.com/Joselin_Flower", ctx);
        CHECK_EQ(info.get_string("id"), "Joselin_Flower");
        CHECK_EQ(info.get_string("title"), "Joselin_Flower");
        CHECK_EQ(info.get_string("description"), "Strip desc");
        const Value* live = info.find("is_live");
        CHECK(live != nullptr && live->is_bool() && live->as_bool());
        CHECK_NEAR(info_num(info, "age_limit"), 18, 0.001);
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://edge-hls.hls1.example.com/hls/12345/master/12345_auto.m3u8");
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hls");
    }

    // ---- Vocaroo ----
    {
        Value info = extract_url("https://vocaroo.com/1de8yA3LNe77", ctx);
        CHECK_EQ(info.get_string("id"), "1de8yA3LNe77");
        CHECK_EQ(info.get_string("title"), "");
        CHECK_EQ(info.get_string("url"), "https://media1.vocaroo.com/mp3/1de8yA3LNe77");
        CHECK_EQ(info.get_string("ext"), "mp3");
        CHECK_EQ(info.get_string("vcodec"), "none");
        const Value* ts = info.find("timestamp");
        CHECK(ts != nullptr && ts->is_null());
        const Value* hh = info.find("http_headers");
        CHECK(hh != nullptr);
        if (hh) CHECK_EQ(hh->get_string("Referer"), "https://vocaroo.com/");
    }

    // ---- Elonet ----
    {
        Value info = extract_url("https://elonet.finna.fi/Record/kavi.elonet_elokuva_107867", ctx);
        CHECK_EQ(info.get_string("id"), "107867");
        CHECK_EQ(info.get_string("title"), "Elonet Test");
        CHECK_EQ(info.get_string("description"), "Elo desc");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/elo.jpg");
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/elo.m3u8");
    }

    // ---- Liputan6 ----
    {
        Value info = extract_url("https://www.liputan6.com/news/read/5007510/video-duh-perawat-rs-di-medan-diduga-salah-berikan-obat-ke-pasien", ctx);
        CHECK_EQ(info.get_string("_type"), "url");
        CHECK_EQ(info.get_string("ie_key"), "Vidio");
        CHECK_EQ(info.get_string("id"), "video-duh-perawat-rs-di-medan-diduga-salah-berikan-obat-ke-pasien");
        CHECK_EQ(info.get_string("url"), "https://www.vidio.com/watch/7082543-video-duh-perawat-rs-di-medan-diduga-salah-berikan-obat-ke-pasien");
    }

    // ---- CGTN ----
    {
        Value info = extract_url("https://news.cgtn.com/news/2021-03-09/Up-and-Out-of-Poverty-Ep-1-A-solemn-promise-YuOUaOzGQU/index.html", ctx);
        CHECK_EQ(info.get_string("id"), "YuOUaOzGQU");
        CHECK_EQ(info.get_string("title"), "CGTN Test");
        CHECK_EQ(info.get_string("description"), "CGTN desc");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/cgtn.jpg");
        CHECK_EQ(arr_str(info, "categories", 0), "World");
        CHECK_EQ(arr_str(info, "creators", 0), "CGTN Author");
        CHECK_NEAR(info_num(info, "timestamp"), 1705284000, 0.001);
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/cgtn.m3u8");
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hls");
    }

    // ---- HitRecord ----
    {
        Value info = extract_url("https://hitrecord.org/records/2954362", ctx);
        CHECK_EQ(info.get_string("id"), "2954362");
        CHECK_EQ(info.get_string("title"), "HitRecord Test");
        CHECK_EQ(info.get_string("description"), "HR desc");
        CHECK_NEAR(info_num(info, "duration"), 123.456, 0.001);
        CHECK_NEAR(info_num(info, "timestamp"), 1700000000, 0.001);
        CHECK_EQ(info.get_string("uploader"), "hruser");
        CHECK_EQ(info.get_string("uploader_id"), "777");
        CHECK_NEAR(info_num(info, "view_count"), 1000, 0.001);
        CHECK_NEAR(info_num(info, "like_count"), 50, 0.001);
        CHECK_NEAR(info_num(info, "comment_count"), 5, 0.001);
        CHECK_EQ(arr_count(info, "tags"), size_t(2));
        CHECK_EQ(arr_str(info, "tags", 0), "tag1");
        CHECK_EQ(info.get_string("url"), "https://cdn.example.com/hr.mp4");
    }

    // ---- Zhihu ----
    {
        Value info = extract_url("https://www.zhihu.com/zvideo/1342930761977176064", ctx);
        CHECK_EQ(info.get_string("id"), "1342930761977176064");
        CHECK_EQ(info.get_string("title"), "Zhihu Test");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/zhihu.jpg");
        CHECK_EQ(info.get_string("uploader"), "ZH Author");
        CHECK_EQ(info.get_string("uploader_id"), "zh123");
        CHECK_EQ(info.get_string("uploader_url"), "https://www.zhihu.com/people/zhtoken");
        CHECK_NEAR(info_num(info, "timestamp"), 1700000000, 0.001);
        CHECK_NEAR(info_num(info, "duration"), 60.5, 0.001);
        CHECK_NEAR(info_num(info, "view_count"), 5000, 0.001);
        CHECK_NEAR(info_num(info, "like_count"), 300, 0.001);
        CHECK_NEAR(info_num(info, "comment_count"), 20, 0.001);
        CHECK_EQ(fmt_count(info), size_t(1));
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "hd");
        CHECK_NEAR(fmt_num(fmt(info, 0), "asr"), 44100, 0.001);
        CHECK_NEAR(fmt_num(fmt(info, 0), "filesize"), 12345, 0.001);
        CHECK_NEAR(fmt_num(fmt(info, 0), "fps"), 30, 0.001);
        CHECK_NEAR(fmt_num(fmt(info, 0), "height"), 720, 0.001);
        CHECK_NEAR(fmt_num(fmt(info, 0), "tbr"), 2000.5, 0.001);
        CHECK_NEAR(fmt_num(fmt(info, 0), "width"), 1280, 0.001);
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/zhihu-hd.mp4");
    }

    // ---- RockstarGames ----
    {
        Value info = extract_url("https://www.rockstargames.com/videos/video/11544/", ctx);
        CHECK_EQ(info.get_string("id"), "11544");
        CHECK_EQ(info.get_string("title"), "Rockstar Test");
        CHECK_EQ(info.get_string("description"), "RS desc");
        CHECK_EQ(info.get_string("thumbnail"), "https://cdn.example.com/rs.jpg");
        CHECK_NEAR(info_num(info, "timestamp"), 1705312800, 0.001);
        CHECK_EQ(fmt_count(info), size_t(2));
        CHECK_EQ(fmt(info, 0).get_string("format_id"), "720p");
        CHECK_NEAR(fmt_num(fmt(info, 0), "height"), 720, 0.001);
        CHECK_EQ(fmt(info, 0).get_string("url"), "https://cdn.example.com/rs-720.mp4");
        CHECK_EQ(fmt(info, 1).get_string("format_id"), "1080p");
        CHECK_NEAR(fmt_num(fmt(info, 1), "height"), 1080, 0.001);
        CHECK_EQ(fmt(info, 1).get_string("url"), "https://cdn.example.com/rs-1080.mp4");
    }

    return test_finish("extractors_group5");
}
