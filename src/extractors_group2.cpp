#include "extractors_group2.hpp"

#include <algorithm>
#include <ctime>
#include <random>
#include <sstream>

#include <openssl/evp.h>

#include "cookies.hpp"            // base64_decode_bytes
#include "extractor_common.hpp"
#include "extractor_net.hpp"
#include "extractor_search.hpp"
#include "pp_metadataparser.hpp"  // PyRegex (re.sub for TeleBruxelles)
#include "utils_date.hpp"
#include "utils_parse.hpp"
#include "utils_url.hpp"

namespace ytdlp {

namespace {

// Local regex/search helpers, same shape as extractors_group1.cpp.
std::optional<std::string> rx_opt(ExtractContext& ctx, const std::vector<std::string>& pats,
                                  const std::string& text, const std::string& name) {
    SearchOpts o;
    o.fatal = false;
    o.warn = ctx.warn;
    auto v = ctx.search(pats, text, name, o);
    if (!v || !v->is_string()) return std::nullopt;
    return v->as_string();
}

std::optional<std::string> rx_group_opt(ExtractContext& ctx,
                                        const std::vector<std::string>& pats,
                                        const std::string& text, const std::string& name,
                                        const std::string& group) {
    SearchOpts o;
    o.fatal = false;
    o.warn = ctx.warn;
    auto v = search_regex_group(pats, text, name, group, o);
    if (!v || !v->is_string()) return std::nullopt;
    return v->as_string();
}

std::optional<std::string> html_rx_opt(ExtractContext& ctx,
                                       const std::vector<std::string>& pats,
                                       const std::string& text, const std::string& name) {
    SearchOpts o;
    o.fatal = false;
    o.warn = ctx.warn;
    auto v = html_search_regex(pats, text, name, o);
    if (!v || !v->is_string()) return std::nullopt;
    return v->as_string();
}

std::optional<std::string> html_rx_group_opt(ExtractContext& ctx,
                                             const std::vector<std::string>& pats,
                                             const std::string& text, const std::string& name,
                                             const std::string& group) {
    SearchOpts o;
    o.fatal = false;
    o.warn = ctx.warn;
    auto v = html_search_regex_group(pats, text, name, group, o);
    if (!v || !v->is_string()) return std::nullopt;
    return v->as_string();
}

std::string rx_fatal(ExtractContext& ctx, const std::vector<std::string>& pats,
                     const std::string& text, const std::string& name) {
    SearchOpts o;
    o.warn = ctx.warn;
    auto v = ctx.search(pats, text, name, o);
    return v && v->is_string() ? v->as_string() : std::string();
}

Value opt_value(const std::optional<std::string>& o) {
    return o ? Value(*o) : Value();
}

std::string str_replace_all(std::string s, const std::string& from, const std::string& to) {
    if (from.empty()) return s;
    size_t pos = 0;
    while ((pos = s.find(from, pos)) != std::string::npos) {
        s.replace(pos, from.size(), to);
        pos += to.size();
    }
    return s;
}

// md5 hex digest, like hashlib.md5(s.encode()).hexdigest().
std::string md5_hex(const std::string& s) {
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int len = 0;
    EVP_Digest(s.data(), s.size(), digest, &len, EVP_md5(), nullptr);
    std::string out;
    const char* hex = "0123456789abcdef";
    for (unsigned int i = 0; i < len; ++i) {
        out += hex[(digest[i] >> 4) & 0xf];
        out += hex[digest[i] & 0xf];
    }
    return out;
}

// base64url decode (Python: base64.urlsafe_b64decode(s + '===')).
std::optional<std::string> base64url_decode(const std::string& s) {
    std::string t = s;
    for (char& c : t) {
        if (c == '-') c = '+';
        else if (c == '_') c = '/';
    }
    while (!t.empty() && t.back() == '=') t.pop_back();
    while (t.size() % 4) t += '=';
    auto bytes = base64_decode_bytes(t);
    return std::string(bytes.begin(), bytes.end());
}

std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

// Stringify a JSON value (numbers come back as integers in real pages,
// e.g. MLSSoccer accountId).
std::string value_to_string(const Value& v) {
    if (v.is_string()) return v.as_string();
    if (v.is_number()) return std::to_string(static_cast<long long>(v.as_number()));
    if (v.is_bool()) return v.as_bool() ? "true" : "false";
    return "";
}

// ---- Google search ----

class GoogleSearchIE : public SearchInfoExtractor {
public:
    std::string ie_key() const override { return "GoogleSearch"; }
    std::string search_key() const override { return "gvsearch"; }

    std::vector<Value> search_results(const std::string& query, ExtractContext& ctx,
                                      long long limit) override {
        std::vector<Value> out;
        for (long long pagenum = 0;; ++pagenum) {
            if (limit >= 0 && static_cast<long long>(out.size()) >= limit) break;
            // Python: _download_webpage with query={tbm:vid, q, start, num, hl:en}
            auto page = download_webpage(
                ctx.fetch, "http://www.google.com/search", "gvsearch:" + query,
                std::string("Unable to download Google search page"), true, std::nullopt,
                {}, {{"tbm", "vid"}, {"q", query},
                    {"start", std::to_string(pagenum * 100)}, {"num", "100"},
                    {"hl", "en"}});
            if (!page) break;
            auto hits = findall_regex(R"XX(<div[^>]* class="dXiKIc"[^>]*><a href="([^"]+)")XX",
                                      *page);
            for (const auto& h : hits) {
                if (h.size() > 1) out.push_back(url_result(h[1]));
            }
            if (page->find("id=\"pnnext\"") == std::string::npos) break;
        }
        if (limit >= 0 && static_cast<long long>(out.size()) > limit)
            out.resize(static_cast<size_t>(limit));
        return out;
    }
};

// ---- BreitBart ----

class BreitBartIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "BreitBart"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?breitbart\.com/videos/v/(?P<id>[^/?#]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        M3u8Opts opts;
        opts.ext = "mp4";
        auto formats = ctx.m3u8_formats(
            "https://cdn.jwplayer.com/manifests/" + video_id + ".m3u8", video_id, opts);
        auto title = generic_title("", webpage.value_or(""));
        Value info = Value::object({});
        info.set("id", Value(video_id));
        if (title) info.set("title", Value(*title));
        info.set("description", opt_value(og_search_description(webpage.value_or(""))));
        info.set("thumbnail", opt_value(og_search_thumbnail(webpage.value_or(""))));
        auto rta = rta_search(webpage.value_or(""));
        info.set("age_limit", rta ? Value(*rta) : Value());
        info.set("formats", Value(std::move(formats)));
        return info;
    }
};

// ---- EuropeanTour ----

class EuropeanTourIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "EuropeanTour"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?europeantour\.com/dpworld-tour/news/video/(?P<id>[^/&?#$]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        PyRegex re(R"XX((?s)brightcove-player\s?video-id="([^"]+)".*"ACCOUNT_ID":"([^"]+)")XX");
        std::smatch m;
        if (!re.search_match(webpage.value_or(""), m) || m.size() < 3)
            throw RegexNotFoundError("video id");
        std::string bc_id = m[1].str();
        std::string aid = m[2].str();
        if (aid.empty()) aid = "5136026580001";
        return url_result("http://players.brightcove.net/" + aid +
                              "/default_default/index.html?videoId=" + bc_id,
                          "BrightcoveNew");
    }
};

// ---- MatchTV ----

class MatchTVIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "MatchTV"; }
    std::string valid_url() const override {
        return R"(https?://(?:matchtv\.ru/on-air|video\.matchtv\.ru/iframe/channel/106)/?(?:$|[?#]))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto webpage = ctx.webpage("https://video.matchtv.ru/iframe/channel/106",
                                   "matchtv-live");
        std::string video_url = rx_fatal(
            ctx, {R"(data-config="config=(https?://[^?"]+)[?"])"}, webpage.value_or(""),
            "video url");
        video_url = str_replace_all(video_url, "/feed/", "/media/") + ".m3u8";
        M3u8Opts opts;
        opts.ext = "mp4";
        opts.live = true;
        auto formats = ctx.m3u8_formats(video_url, "matchtv-live", opts);
        Value info = Value::object({});
        info.set("id", Value("matchtv-live"));
        info.set("title", Value("Матч ТВ - Прямой эфир"));
        info.set("is_live", Value(true));
        info.set("formats", Value(std::move(formats)));
        return info;
    }
};

// ---- WorldStarHipHop ----

class WorldStarHipHopIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "WorldStarHipHop"; }
    std::string valid_url() const override {
        return R"(https?://(?:www|m)\.worldstar(?:candy|hiphop)\.com/(?:videos|android)/video\.php\?.*?\bv=(?P<id>[^&]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        auto entries = ctx.html5_entries(url, webpage.value_or(""), video_id);
        Value info;
        if (!entries.empty()) {
            info = entries[0];
        } else {
            info = url_result(url, "Generic");
        }
        auto title = html_rx_opt(ctx,
                                 {R"((?s)<div class="content-heading">\s*<h1>(.*?)</h1>)",
                                  R"(<span[^>]+class="tc-sp-pinned-title">(.*)</span>)"},
                                 webpage.value_or(""), "title");
        info.set("id", Value(video_id));
        if (title) info.set("title", Value(*title));
        return info;
    }
};

// ---- Restudy (_WORKING=False) ----

class RestudyIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Restudy"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"(https?://(?:(?:www|portal)\.)?restudy\.dk/video/[^/]+/id/(?P<id>[0-9]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        auto formats = ctx.smil_formats(
            "https://cdn.portal.restudy.dk/dynamic/themes/front/awsmedia/SmilDirectory/video_" +
                video_id + ".xml",
            video_id);
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("title",
                 Value(trim(og_search_title(webpage.value_or("")).value_or(""))));
        info.set("description", opt_value(og_search_description(webpage.value_or(""))));
        info.set("formats", Value(std::move(formats)));
        return info;
    }
};

// ---- OnePlace ----

class OnePlacePodcastIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "OnePlacePodcast"; }
    std::string valid_url() const override {
        return R"(https?://www\.oneplace\.com/[\w]+/[^/]+/listen/[\w-]+-(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        std::optional<std::string> title =
            html_rx_group_opt(ctx,
                              {R"(<div[^>]class\s*=\s*"details"[^>]+>[^<]<h2[^>]+>(?P<content>[^>]+)>)"},
                              webpage.value_or(""), "title", "content");
        if (!title) title = html_search_meta({"og:title"}, webpage.value_or(""));
        if (!title) title = html_search_meta({"title"}, webpage.value_or(""));
        auto desc = html_rx_group_opt(
            ctx, {R"(<div[^>]+class="[^"]+epDesc"[^>]*>\s*(?P<desc>.+?)\s*</div>)"},
            webpage.value_or(""), "description", "desc");
        auto audio_url = rx_opt(ctx,
                                {R"(mp3-url\s*=\s*"([^"]+))",
                                 R"(<div[^>]+id\s*=\s*"player"[^>]+data-media-url\s*=\s*"(?P<media_url>[^"]+))"},
                                webpage.value_or(""), "media url");
        Value info = Value::object({});
        info.set("id", Value(video_id));
        if (audio_url) info.set("url", Value(*audio_url));
        info.set("ext", Value("mp3"));
        info.set("vcodec", Value("none"));
        if (title) info.set("title", Value(*title));
        if (desc) info.set("description", Value(*desc));
        return info;
    }
};

// ---- OktoberfestTV (_WORKING=False) ----

class OktoberfestTVIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "OktoberfestTV"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?oktoberfest-tv\.de/[^/]+/[^/]+/video/(?P<id>[^/?#]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto display_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, display_id);
        auto title = html_rx_opt(ctx, {R"(<h1><strong>.*?</strong>(.*?)</h1>)"},
                                 webpage.value_or(""), "title");
        std::string clip = rx_fatal(ctx, {R"(clip:\s*\{\s*url:\s*'([^']+)')"},
                                    webpage.value_or(""), "clip");
        std::string ncurl = rx_fatal(ctx, {R"(netConnectionUrl:\s*'([^']+)')"},
                                     webpage.value_or(""), "netConnectionUrl");
        auto thumb = html_rx_opt(
            ctx, {R"(canvas:\s*\{\s*backgroundImage:\s*'url\(([^)]+)\)')"},
            webpage.value_or(""), "thumbnail");
        Value info = Value::object({});
        info.set("id", Value(display_id));
        info.set("display_id", Value(display_id));
        if (title) info.set("title", Value(*title));
        info.set("url", Value(ncurl + clip));
        info.set("ext", Value("mp4"));
        info.set("is_live", Value(true));
        if (thumb) info.set("thumbnail", Value(*thumb));
        return info;
    }
};

// ---- KankaNews (_WORKING=False) ----

class KankaNewsIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "KankaNews"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?kankanews\.com/a/\d+-\d+-\d+/(?P<id>\d+)\.shtml)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto display_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, display_id);
        auto video_id = rx_opt(ctx, {R"XX(omsid\s*=\s*"(\d+)")XX"}, webpage.value_or(""), "omsid");
        if (!video_id) throw RegexNotFoundError("omsid");
        // nonce: 8 random [a-z0-9] chars; timestamp: current unix time.
        static const char* kChars = "abcdefghijklmnopqrstuvwxyz0123456789";
        std::mt19937 rng(static_cast<unsigned>(std::random_device{}()) ^
                         static_cast<unsigned>(std::time(nullptr)));
        std::string nonce;
        for (int i = 0; i < 8; ++i) nonce += kChars[rng() % 36];
        std::string timestamp = std::to_string(std::time(nullptr));
        std::vector<std::pair<std::string, std::vector<std::string>>> params = {
            {"nonce", {nonce}},
            {"omsid", {*video_id}},
            {"platform", {"pc"}},
            {"timestamp", {timestamp}},
            {"version", {"1.0"}},
        };
        std::string qs = url_encode(params);
        std::string sign = md5_hex(md5_hex(qs + "&28c8edde3d61a0411511d3b1866f0636"));
        auto data = ctx.json("https://api-app.kankanews.com/kankan/pc/getvideo", *video_id,
                             true, std::nullopt,
                             {{"nonce", nonce},
                              {"omsid", *video_id},
                              {"platform", "pc"},
                              {"timestamp", timestamp},
                              {"version", "1.0"},
                              {"sign", sign}});
        const Value* result = data ? data->find("result") : nullptr;
        const Value* video = result ? result->find("video") : nullptr;
        auto title = rx_opt(ctx, {R"(g\.title\s*=\s*"([^"]+))"}, webpage.value_or(""), "title");
        Value info = Value::object({});
        info.set("id", Value(*video_id));
        info.set("url", video && video->find("videourl")
                             ? Value(video->find("videourl")->as_string())
                             : Value());
        if (title) info.set("title", Value(*title));
        info.set("thumbnail", video && video->find("titlepic")
                                     ? Value(video->find("titlepic")->as_string())
                                     : Value());
        return info;
    }
};

// ---- Slutload ----

class SlutloadIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Slutload"; }
    std::string valid_url() const override {
        return R"(https?://(?:\w+\.)?slutload\.com/(?:video/[^/]+|embed_player|watch)/(?P<id>[^/]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url).value_or("");
        // Python: data-video-* attributes are extracted with a
        // backreference-in-lookahead; here the two quote variants are
        // tried as separate patterns, like extractors_group1 does.
        auto extract = [&](const std::string& what,
                           const std::string& webpage) -> std::optional<std::string> {
            return rx_opt(ctx,
                          {"data-video-" + what + "=\"([^\"]+)\"",
                           "data-video-" + what + "='([^']+)'"},
                          webpage, "data-video-" + what);
        };
        auto embed = ctx.webpage("http://www.slutload.com/embed_player/" + video_id,
                                 video_id, false);
        std::optional<std::string> video_url;
        if (embed) video_url = extract("url", *embed);
        if (video_url) {
            auto thumb = embed ? extract("preview", *embed) : std::nullopt;
            auto title = embed ? rx_opt(ctx, {R"(<title>([^<]+))"}, *embed, "title")
                               : std::nullopt;
            Value info = Value::object({});
            info.set("id", Value(video_id));
            info.set("url", Value(*video_url));
            info.set("title", Value(title.value_or(video_id)));
            if (thumb) info.set("thumbnail", Value(*thumb));
            info.set("age_limit", Value(18));
            return info;
        }
        auto webpage = ctx.webpage("http://www.slutload.com/video/_/" + video_id + "/",
                                   video_id);
        auto title = html_rx_opt(ctx, {R"(<h1><strong>([^<]+)</strong>)"},
                                 webpage.value_or(""), "title");
        auto entries = ctx.html5_entries(url, webpage.value_or(""), video_id);
        if (entries.empty()) throw ExtractorError("no formats found for " + video_id);
        Value info = entries[0];
        info.set("id", Value(video_id));
        if (title) info.set("title", Value(trim(*title)));
        info.set("age_limit", Value(18));
        return info;
    }
};

// ---- MuseScore ----

class MuseScoreIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "MuseScore"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?musescore\.com/(?:user/\d+|[^/]+)(?:/scores)?/(?P<id>[^#&?]+))";
    }
    static std::string generate_auth_token(const std::string& video_id) {
        return md5_hex(video_id + "mp30gs").substr(0, 4);
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto webpage = ctx.webpage(url, std::nullopt);
        auto url2 = og_search_url(webpage.value_or("")).value_or(url);
        auto video_id = match_id(url2).value_or("");
        std::string token = generate_auth_token(video_id);
        auto data = ctx.json("https://musescore.com/api/jmuse", video_id, true,
                             std::nullopt,
                             {{"id", video_id}, {"index", "0"}, {"type", "mp3"}},
                             {{"authorization", token}});
        const Value* info_v = data ? data->find("info") : nullptr;
        Value f = Value::object({});
        f.set("url", info_v && info_v->find("url") ? Value(info_v->find("url")->as_string())
                                                    : Value());
        f.set("ext", Value("mp3"));
        f.set("vcodec", Value("none"));
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("title", opt_value(og_search_title(webpage.value_or(""))));
        info.set("description", opt_value(html_search_meta({"description"}, webpage.value_or(""))));
        info.set("thumbnail", opt_value(og_search_thumbnail(webpage.value_or(""))));
        info.set("uploader", opt_value(html_search_meta({"musescore:author"}, webpage.value_or(""))));
        info.set("creator", opt_value(html_search_meta({"musescore:composer"}, webpage.value_or(""))));
        info.set("formats", Value(Value::Array{std::move(f)}));
        return info;
    }
};

// ---- TeleBruxelles ----

class TeleBruxellesIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "TeleBruxelles"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?(?:telebruxelles|bx1)\.be/(?:[^/]+/)*(?P<id>[^/#?]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto display_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, display_id);
        auto article_id = rx_opt(ctx, {R"(<article[^>]+\bid=["']post-(\d+))"},
                                 webpage.value_or(""), "article id");
        auto title = html_rx_opt(ctx, {R"(<h1[^>]*>(.+?)</h1>)"}, webpage.value_or(""),
                                 "title");
        if (!title) title = og_search_title(webpage.value_or(""));
        std::string rtmp_url = rx_fatal(
            ctx,
            {R"RE(file[\"']?\s*:\s*"(r(?:tm|mt)ps?://[^/]+/(?:vod/mp4:"\s*\+\s*"[^"]+"\s*\+\s*"\.mp4|stream/live))")RE"},
            webpage.value_or(""), "rtmp url");
        PyRegex rtmp_prefix(R"(^rmtp)");
        rtmp_url = rtmp_prefix.subn("rtmp", rtmp_url).first;
        PyRegex concat(R"("\s*\+\s*")");
        rtmp_url = concat.subn("", rtmp_url).first;
        auto formats = ctx.wowza_formats(rtmp_url, article_id.value_or(display_id));
        Value info = Value::object({});
        info.set("id", Value(article_id.value_or(display_id)));
        info.set("display_id", Value(display_id));
        if (title) info.set("title", Value(*title));
        info.set("description", opt_value(og_search_description(webpage.value_or(""))));
        info.set("is_live", Value(rtmp_url.find("stream/live") != std::string::npos));
        info.set("formats", Value(std::move(formats)));
        return info;
    }
};

// ---- GameSpot ----

class GameSpotIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "GameSpot"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?gamespot\.com/(?:video|article|review)s/(?:[^/]+/\d+-|embed/)(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto page_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, page_id);
        // data-video="{...}" — the two quote variants as separate
        // patterns (Python uses a \1 backreference here).
        auto data_video_str = rx_opt(ctx,
                                     {R"XX(data-video="(\{.*?\})")XX",
                                      R"XX(data-video='(\{.*?\})')XX"},
                                     webpage.value_or(""), "data-video");
        auto data_video_opt = data_video_str
                                  ? parse_json_ie(*data_video_str, page_id)
                                  : std::nullopt;
        Value data_video =
            data_video_opt ? *data_video_opt : Value::object({});
        const Value* streams = data_video.find("videoStreams");
        M3u8Opts m3u8_opts;
        m3u8_opts.ext = "mp4";
        m3u8_opts.entry_protocol = "m3u8_native";
        m3u8_opts.m3u8_id = "hls";
        m3u8_opts.fatal = false;
        ManifestOpts mpd_opts;
        mpd_opts.mpd_id = "dash";
        mpd_opts.fatal = false;
        std::vector<Value> formats;
        if (streams && streams->find("adaptive_stream")) {
            auto m3u8_formats = ctx.m3u8_formats(
                streams->find("adaptive_stream")->as_string(), page_id, m3u8_opts);
            for (const auto& f : m3u8_formats) {
                formats.push_back(f);
                Value http_f = f.deep_copy();
                http_f.set("manifest_url", Value());
                std::string fid = http_f.get_string("format_id");
                http_f.set("format_id", Value(str_replace_all(fid, "hls-", "http-")));
                http_f.set("protocol", Value("http"));
                http_f.set("url", Value(str_replace_all(
                                      http_f.get_string("url"), ".m3u8", ".mp4")));
                formats.push_back(std::move(http_f));
            }
        }
        if (streams && streams->find("adaptive_dash")) {
            auto mpd_formats = ctx.mpd_formats(
                streams->find("adaptive_dash")->as_string(), page_id, mpd_opts);
            formats.insert(formats.end(), mpd_formats.begin(), mpd_formats.end());
        }
        std::string vid = data_video.find("guid")
                              ? data_video.find("guid")->as_string()
                              : page_id;
        Value info = Value::object({});
        info.set("id", Value(vid));
        info.set("display_id", Value(page_id));
        const Value* t = data_video.find("title");
        info.set("title", t ? Value(url_unquote(t->as_string())) : Value());
        info.set("description",
                 opt_value(html_search_meta({"description"}, webpage.value_or(""))));
        info.set("thumbnail", opt_value(og_search_thumbnail(webpage.value_or(""))));
        info.set("formats", Value(std::move(formats)));
        return info;
    }
};

// ---- Bloomberg ----

class BloombergIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Bloomberg"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?bloomberg\.com/(?:[^/]+/)*(?P<id>[^/?#]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto webpage = ctx.webpage(url, std::nullopt);
        auto video_id = rx_opt(ctx,
                               {R"XX("bmmrId"\s*:\s*"([^"]+)")XX",
                                R"XX('bmmrId'\s*:\s*'([^']+)')XX",
                                R"XX(videoId\s*:\s*"([^"]+)")XX",
                                R"XX(videoId\s*:\s*'([^']+)')XX",
                                R"XX(data-bmmrid="([^"]+)")XX",
                                R"XX(data-bmmrid='([^']+)')XX"},
                               webpage.value_or(""), "video id");
        if (!video_id) {
            auto bplayer_str = rx_opt(ctx, {R"(BPlayer\(null,\s*(\{[^;]+\})\);)"},
                                      webpage.value_or(""), "BPlayer data");
            if (bplayer_str) {
                auto bplayer = parse_json_ie(*bplayer_str, std::nullopt);
                if (bplayer && bplayer->find("id"))
                    video_id = bplayer->find("id")->as_string();
            }
        }
        if (!video_id) throw RegexNotFoundError("video id");
        std::string title = og_search_title(webpage.value_or("")).value_or("");
        PyRegex colon_video(R"(: Video$)");
        title = colon_video.subn("", title).first;
        auto embed_info = ctx.json(
            "http://www.bloomberg.com/multimedia/api/embed?id=" + *video_id, *video_id);
        std::vector<Value> formats;
        if (embed_info) {
            const Value* streams = embed_info->find("streams");
            if (streams && streams->is_array()) {
                for (const auto& stream : streams->as_array()) {
                    const Value* su = stream.find("url");
                    if (!su || su->as_string().empty()) continue;
                    std::string muxing =
                        stream.find("muxing_format")
                            ? stream.find("muxing_format")->as_string()
                            : "";
                    if (muxing == "TS") {
                        M3u8Opts opts;
                        opts.ext = "mp4";
                        opts.m3u8_id = "hls";
                        opts.fatal = false;
                        auto fs = ctx.m3u8_formats(su->as_string(), *video_id, opts);
                        formats.insert(formats.end(), fs.begin(), fs.end());
                    } else {
                        ManifestOpts opts;
                        opts.f4m_id = "hds";
                        opts.fatal = false;
                        auto fs = ctx.f4m_formats(su->as_string(), *video_id, opts);
                        formats.insert(formats.end(), fs.begin(), fs.end());
                    }
                }
            }
        }
        Value info = Value::object({});
        info.set("id", Value(*video_id));
        info.set("title", Value(title));
        info.set("description", opt_value(og_search_description(webpage.value_or(""))));
        info.set("thumbnail", opt_value(og_search_thumbnail(webpage.value_or(""))));
        info.set("formats", Value(std::move(formats)));
        return info;
    }
};

// ---- Toypics ----

class ToypicsIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Toypics"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"(https?://videos\.toypics\.net/view/(?P<id>[0-9]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        auto entries = ctx.html5_entries(url, webpage.value_or(""), video_id);
        if (entries.empty()) throw ExtractorError("no formats found for " + video_id);
        const Value* fmts = entries[0].find("formats");
        auto title = html_rx_opt(ctx,
                                 {R"(<h1[^>]+class=["\']view-video-title[^>]+>([^<]+)</h)",
                                  R"(<title>([^<]+) - Toypics</title>)"},
                                 webpage.value_or(""), "title");
        auto uploader = html_rx_opt(ctx,
                                    {R"(More videos from <strong>([^<]+)</strong>)"},
                                    webpage.value_or(""), "uploader");
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("formats", fmts ? *fmts : Value::array({}));
        if (title) info.set("title", Value(*title));
        if (uploader) info.set("uploader", Value(*uploader));
        info.set("age_limit", Value(18));
        return info;
    }
};

class ToypicsUserIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "ToypicsUser"; }
    bool working() const override { return false; }
    // Note: Python has (?!view) here; PyRegex has no lookaround, so the
    // exclusion is dropped — ToypicsIE is registered first and wins
    // /view/ URLs in dispatch.
    std::string valid_url() const override {
        return R"(https?://videos\.toypics\.net/(?P<id>[^/?#&]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto username = match_id(url).value_or("");
        auto profile = ctx.webpage(url, username);
        std::string count_str = rx_fatal(ctx, {R"(public/">Public Videos \(([0-9]+)\)</a></li>)"},
                                         profile.value_or(""), "video count");
        long long video_count = std::stoll(count_str);
        long long page_count = (video_count + 8 + 1) / 8;
        Value entries = Value::array({});
        for (long long n = 1; n <= page_count; ++n) {
            std::string lpage_url = url + "/public/" + std::to_string(n);
            auto lpage = ctx.webpage(lpage_url, username);
            if (!lpage) continue;
            auto urls = findall_regex(
                R"XX(<div[^>]+class=["\']preview[^>]+>\s*<a[^>]+href="(https?://videos\.toypics\.net/view/[^"]+)")XX",
                *lpage);
            for (const auto& m : urls) {
                if (m.size() > 1) entries.as_array().push_back(url_result(m[1], "Toypics"));
            }
        }
        Value info = Value::object({});
        info.set("_type", Value("playlist"));
        info.set("id", Value(username));
        info.set("entries", std::move(entries));
        return info;
    }
};

// ---- CloudflareStream ----

class CloudflareStreamIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "CloudflareStream"; }
    std::string valid_url() const override {
        return R"(https?://(?:(?:(?:watch|iframe|customer-\w+)\.)?(?P<domain>(?:cloudflarestream\.com|(?:videodelivery|bytehighway)\.net))/|(?:embed\.|(?:(?:watch|iframe|customer-\w+)\.)?)(?:cloudflarestream\.com|(?:videodelivery|bytehighway)\.net)/embed/[^/?#]+\.js\?(?:[^#]+&)?video=)(?P<id>[\da-f]{32}|eyJ[\w-]+\.[\w-]+\.[\w-]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [named, groups] = match_valid_url(url);
        std::string video_id = named.count("id") ? named["id"] : "";
        std::string domain =
            named.count("domain") ? named["domain"] : "cloudflarestream.com";
        if (domain != "bytehighway.net") domain = "cloudflarestream.com";
        // Python computes base_url from the raw video id (a JWT for
        // signed URLs) BEFORE decoding the 'sub' claim.
        std::string base_url = "https://" + domain + "/" + video_id + "/";
        // Signed URLs are JWTs; the video id is the 'sub' claim.
        if (video_id.find('.') != std::string::npos) {
            size_t dot1 = video_id.find('.');
            size_t dot2 = video_id.find('.', dot1 + 1);
            std::string payload = video_id.substr(
                dot1 + 1, dot2 == std::string::npos ? std::string::npos : dot2 - dot1 - 1);
            auto decoded = base64url_decode(payload);
            if (decoded) {
                auto payload_json = parse_json_ie(*decoded, std::nullopt);
                if (payload_json && payload_json->find("sub"))
                    video_id = payload_json->find("sub")->as_string();
            }
        }
        std::string manifest_base = base_url + "manifest/video.";
        M3u8Opts m3u8_opts;
        m3u8_opts.ext = "mp4";
        m3u8_opts.entry_protocol = "m3u8_native";
        m3u8_opts.m3u8_id = "hls";
        m3u8_opts.fatal = false;
        auto [formats, subtitles] =
            ctx.m3u8_formats_and_subtitles(manifest_base + "m3u8", video_id, m3u8_opts);
        ManifestOpts mpd_opts;
        mpd_opts.mpd_id = "dash";
        mpd_opts.fatal = false;
        auto [mpd_formats, mpd_subs] =
            ctx.mpd_formats_and_subtitles(manifest_base + "mpd", video_id, mpd_opts);
        formats.insert(formats.end(), mpd_formats.begin(), mpd_formats.end());
        subtitles = merge_subtitles({mpd_subs}, subtitles);
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("title", Value(video_id));
        info.set("thumbnail", Value(base_url + "thumbnails/thumbnail.jpg"));
        info.set("formats", Value(std::move(formats)));
        info.set("subtitles", std::move(subtitles));
        return info;
    }
};

// ---- Mediaite ----

class MediaiteIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Mediaite"; }
    // Note: Python has (?!/category) here; PyRegex has no lookaround, so
    // it is dropped — no other extractor claims mediaite.com.
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?mediaite\.com(?:/[\w-]+){2})";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto webpage = ctx.webpage(url, std::nullopt);
        auto video_id = rx_opt(ctx,
                               {R"("https://cdn\.jwplayer\.com/players/(\w+))",
                                R"(data-video-id\s*=\s*"([^"]+))"},
                               webpage.value_or(""), "video id");
        if (!video_id) throw RegexNotFoundError("video id");
        auto data = ctx.json("https://cdn.jwplayer.com/v2/media/" + *video_id, *video_id);
        Value info = parse_jwplayer_data(data ? *data : Value::object({}), *video_id, true,
                                         std::nullopt, std::nullopt, std::nullopt,
                                         ctx.manifests, ctx.warn);
        return info;
    }
};

// ---- MLSSoccer ----

class MLSSoccerIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "MLSSoccer"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?(?:(?:cfmontreal|intermiamicf|lagalaxy|lafc|houstondynamofc|dcunited|atlutd|mlssoccer|fcdallas|columbuscrew|coloradorapids|fccincinnati|chicagofirefc|austinfc|nashvillesc|whitecapsfc|sportingkc|soundersfc|sjearthquakes|rsl|timbers|philadelphiaunion|orlandocitysc|newyorkredbulls|nycfc)\.com|(?:torontofc)\.ca|(?:revolutionsoccer)\.net)/video/#?(?P<id>[^/&$#?]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        auto data_json_str = html_rx_opt(ctx, {R"(data-options\=\"([^\"]+)\")"},
                                         webpage.value_or(""), "json");
        if (!data_json_str) throw RegexNotFoundError("data-options");
        auto data_json = parse_json_ie(*data_json_str, video_id);
        if (!data_json) throw ExtractorError("no data-options json for " + video_id);
        const Value* video_list = data_json->find("videoList");
        if (!video_list || !video_list->is_array() || video_list->as_array().empty())
            throw ExtractorError("no videoList for " + video_id);
        const Value& video = video_list->as_array()[0];
        std::string account_id =
            video.find("accountId") ? value_to_string(*video.find("accountId")) : "";
        std::string bc_video_id =
            video.find("videoId") ? value_to_string(*video.find("videoId")) : "";
        return url_result("https://players.brightcove.net/" + account_id +
                              "/default_default/index.html?videoId=" + bc_video_id,
                          "BrightcoveNew", video_id);
    }
};

void add(std::vector<std::shared_ptr<InfoExtractor>>& out, InfoExtractor* ie) {
    out.emplace_back(ie);
}

}  // namespace

void register_group2_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out) {
    add(out, new GoogleSearchIE());
    add(out, new BreitBartIE());
    add(out, new EuropeanTourIE());
    add(out, new MatchTVIE());
    add(out, new WorldStarHipHopIE());
    add(out, new RestudyIE());
    add(out, new OnePlacePodcastIE());
    add(out, new OktoberfestTVIE());
    add(out, new KankaNewsIE());
    add(out, new SlutloadIE());
    add(out, new MuseScoreIE());
    add(out, new TeleBruxellesIE());
    add(out, new GameSpotIE());
    add(out, new BloombergIE());
    add(out, new ToypicsIE());
    add(out, new ToypicsUserIE());
    add(out, new CloudflareStreamIE());
    add(out, new MediaiteIE());
    add(out, new MLSSoccerIE());
}

}  // namespace ytdlp
