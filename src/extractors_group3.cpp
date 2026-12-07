#include "extractors_group3.hpp"

#include <algorithm>
#include <regex>

#include "extractor_common.hpp"
#include "extractor_net.hpp"
#include "pp_metadataparser.hpp"  // PyRegex (not used here; kept for parity)
#include "traversal.hpp"
#include "utils_date.hpp"
#include "utils_html.hpp"
#include "utils_misc.hpp"
#include "utils_parse.hpp"
#include "utils_str.hpp"
#include "utils_url.hpp"

namespace ytdlp {

namespace {

// Local regex/search helpers, same shape as extractors_group1/2.cpp.
std::optional<std::string> rx_opt(ExtractContext& ctx, const std::vector<std::string>& pats,
                                  const std::string& text, const std::string& name) {
    SearchOpts o;
    o.fatal = false;
    o.warn = ctx.warn;
    auto v = ctx.search(pats, text, name, o);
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

Value opt_value(const std::optional<std::string>& o) {
    return o ? Value(*o) : Value();
}

Value opt_num(const std::optional<long long>& o) {
    return o ? Value(*o) : Value();
}

Value opt_dbl(const std::optional<double>& o) {
    return o ? Value(*o) : Value();
}

std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

// Stringify a JSON value (numbers come back as integers in real pages).
std::string value_to_string(const Value& v) {
    if (v.is_string()) return v.as_string();
    if (v.is_number()) return std::to_string(static_cast<long long>(v.as_number()));
    if (v.is_bool()) return v.as_bool() ? "true" : "false";
    return "";
}

// Python: update_url(url, query=None, fragment=None) / scheme=... .
// utils_url only has update_url_query, so strip/replace by hand.
std::string strip_query_fragment(const std::string& url) {
    size_t cut = url.find_first_of("?#");
    return cut == std::string::npos ? url : url.substr(0, cut);
}

std::string with_scheme(const std::string& url, const std::string& scheme) {
    size_t pos = url.find("://");
    if (pos == std::string::npos) return url;
    return scheme + "://" + url.substr(pos + 3);
}

// All <...> tags matching a simple attribute pattern (BFIPlayer / TheSun).
std::vector<std::string> find_tags(const std::string& html, const std::string& pattern) {
    std::vector<std::string> out;
    try {
        std::regex re(pattern);
        auto begin = std::sregex_iterator(html.begin(), html.end(), re);
        for (auto it = begin; it != std::sregex_iterator(); ++it) out.push_back(it->str());
    } catch (const std::regex_error&) {
    }
    return out;
}

// JSON navigation helpers.
const Value* jget(const Value& v, const std::string& key) {
    if (!v.is_object()) return nullptr;
    return v.find(key);
}

std::optional<std::string> jstr(const Value& v, const std::string& key) {
    const Value* f = jget(v, key);
    if (f && f->is_string()) return f->as_string();
    return std::nullopt;
}

std::optional<std::string> jstr_or_num(const Value& v, const std::string& key) {
    const Value* f = jget(v, key);
    if (!f) return std::nullopt;
    if (f->is_string()) return f->as_string();
    if (f->is_number()) return value_to_string(*f);
    return std::nullopt;
}

// ---- KTH (Kaltura via smuggle_url) ----

class KTHIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "KTH"; }
    std::string valid_url() const override {
        return R"(https?://play\.kth\.se/(?:[^/]+/)+(?P<id>[a-z0-9_]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        (void)ctx;
        auto video_id = match_id(url).value_or("");
        Value data = Value::object({{"service_url", Value("https://api.kaltura.nordu.net")}});
        return url_result(smuggle_url("kaltura:308:" + video_id, data), "Kaltura");
    }
};

// ---- Freespeech ----

class FreespeechIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Freespeech"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?freespeech\.org/stories/(?P<id>.+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto display_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, display_id);
        auto youtube_url = rx_opt(ctx, {R"(data-video-url="([^"]+))"}, webpage.value_or(""),
                                  "youtube url");
        if (!youtube_url) throw ExtractorError("No youtube URL found");
        return url_result(*youtube_url, "Youtube");
    }
};

// ---- FuyinTV ----

class FuyinTVIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "FuyinTV"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?fuyin\.tv/html/(?:\d+)/(?P<id>\d+)\.html)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url).value_or("");
        auto json_data = ctx.json("https://www.fuyin.tv/api/api/tv.movie/url", video_id, true,
                                  std::nullopt, {{"urlid", video_id}});
        auto webpage = ctx.webpage(url, video_id, false);
        Value info = Value::object({});
        info.set("id", Value(video_id));
        const Value* data = json_data ? jget(*json_data, "data") : nullptr;
        if (data) {
            if (auto t = jstr(*data, "title")) info.set("title", Value(*t));
            if (auto u = jstr(*data, "url")) info.set("url", Value(*u));
        }
        info.set("ext", Value("mp4"));
        info.set("description",
                 opt_value(html_search_meta({"description"}, webpage.value_or(""))));
        return info;
    }
};

// ---- Kommunetv ----

class KommunetvIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Kommunetv"; }
    std::string valid_url() const override {
        return R"(https?://\w+\.kommunetv\.no/archive/(?P<id>\w+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url).value_or("");
        auto data = ctx.json("https://oslo.kommunetv.no/api/streams?streamType=1&id=" + video_id,
                             video_id, true, std::nullopt, {},
                             {{"Accept", "application/json"}});
        std::optional<std::string> title;
        std::optional<std::string> file;
        if (data) {
            if (const Value* stream = jget(*data, "stream")) title = jstr(*stream, "title");
            const Value* playlist = jget(*data, "playlist");
            if (playlist && playlist->is_array() && !playlist->as_array().empty()) {
                const Value& first = playlist->as_array()[0];
                const Value* inner = jget(first, "playlist");
                if (inner && inner->is_array() && !inner->as_array().empty())
                    file = jstr(inner->as_array()[0], "file");
            }
        }
        std::string m3u8_url = file ? strip_query_fragment(*file) : "";
        M3u8Opts opts;
        opts.ext = "mp4";
        opts.entry_protocol = "m3u8_native";
        opts.m3u8_id = "hls";
        opts.fatal = false;
        auto formats = ctx.m3u8_formats(m3u8_url, video_id, opts);
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("formats", Value(std::move(formats)));
        if (title) info.set("title", Value(*title));
        return info;
    }
};

// ---- Unity (_WORKING=False) ----

class UnityIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Unity"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?unity3d\.com/learn/tutorials/(?:[^/]+/)*(?P<id>[^/?#&]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        auto youtube_id = rx_opt(ctx, {R"(data-video-id="([_0-9a-zA-Z-]+))"},
                                 webpage.value_or(""), "youtube ID");
        if (!youtube_id) throw ExtractorError("No youtube ID found");
        return url_result(*youtube_id, "Youtube", video_id);
    }
};

// ---- Graspop ----

class GraspopIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Graspop"; }
    std::string valid_url() const override {
        return R"(https?://vod\.graspop\.be/[a-z]{2}/(?P<id>\d+)/)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url).value_or("");
        auto metadata = ctx.json(
            "https://tv.proximus.be/MWC/videocenter/festivals/" + video_id + "/stream", video_id);
        std::optional<std::string> title;
        std::optional<std::string> thumbnail;
        std::optional<std::string> asset;
        if (metadata) {
            title = jstr(*metadata, "name");
            if (const Value* source = jget(*metadata, "source")) {
                asset = jstr(*source, "assetUri");
                thumbnail = url_or_none(jstr(*source, "poster").value_or(""));
            }
        }
        M3u8Opts opts;
        opts.ext = "mp4";
        auto formats =
            ctx.m3u8_formats(asset ? with_scheme(*asset, "http") : "", video_id, opts);
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("formats", Value(std::move(formats)));
        if (title) info.set("title", Value(*title));
        if (thumbnail) info.set("thumbnail", Value(*thumbnail));
        return info;
    }
};

// ---- Bundesliga (JWPlatform url_result) ----

class BundesligaIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Bundesliga"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?bundesliga\.com/[a-z]{2}/bundesliga/videos(?:/[^?]+)?\?vid=(?P<id>[a-zA-Z0-9]{8}))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        (void)ctx;
        auto video_id = match_id(url).value_or("");
        return url_result("jwplatform:" + video_id, "JWPlatform", video_id);
    }
};

// ---- UnitedNationsWebTv (Kaltura url_result) ----

class UnitedNationsWebTvIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "UnitedNationsWebTv"; }
    std::string valid_url() const override {
        return R"(https?://webtv\.un\.org/(?:ar|zh|en|fr|ru|es)/asset/\w+/(?P<id>\w+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        auto partner_id = html_rx_opt(ctx, {R"(partnerId:\s*(\d+))"}, webpage.value_or(""),
                                      "partner_id");
        auto entry_id = html_rx_opt(ctx, {R"(const\s+kentryID\s*=\s*["'](\w+)["'])"},
                                    webpage.value_or(""), "kentry_id");
        if (!partner_id || !entry_id) throw ExtractorError("No Kaltura video found");
        return url_result("kaltura:" + *partner_id + ":" + *entry_id, "Kaltura");
    }
};

// ---- DiscogsReleasePlaylist ----

bool is_youtube_url(const std::string& url) {
    // Stand-in for YoutubeIE.suitable (YoutubeIE itself is not ported):
    // a youtube.com watch URL with an 11-char video id, or a youtu.be link.
    static const std::regex watch_re(
        R"(https?://(?:www\.|m\.)?youtube\.com/watch\?[^#]*v=[\w-]{11}(?:[&#]|$))");
    static const std::regex short_re(R"(https?://(?:www\.)?youtu\.be/[\w-]{11}(?:[?&#]|$))");
    return std::regex_search(url, watch_re) || std::regex_search(url, short_re);
}

class DiscogsReleasePlaylistIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "DiscogsReleasePlaylist"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?discogs\.com/(?P<type>release|master)/(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [named, groups] = match_valid_url(url);
        (void)groups;
        std::string playlist_id = named.count("id") ? named["id"] : "";
        std::string playlist_type = named.count("type") ? named["type"] : "";
        std::string display_id = playlist_type + playlist_id;
        auto response = ctx.json("https://api.discogs.com/" + playlist_type + "s/" + playlist_id,
                                 display_id);
        std::vector<Value> entries;
        if (response) {
            const Value* videos = jget(*response, "videos");
            if (videos && videos->is_array()) {
                for (const Value& video : videos->as_array()) {
                    auto uri = jstr(video, "uri");
                    if (!uri || !is_youtube_url(*uri)) continue;
                    auto title = jstr(video, "title");
                    entries.push_back(url_result(*uri, "Youtube", std::nullopt, title));
                }
            }
        }
        std::optional<std::string> title;
        if (response) title = jstr(*response, "title");
        return playlist_result(Value(std::move(entries)), display_id, title);
    }
};

// ---- BFIPlayer (_WORKING=False, Ooyala playlist) ----

class BFIPlayerIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "BFIPlayer"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"(https?://player\.bfi\.org\.uk/[^/]+/film/watch-(?P<id>[\w-]+)-online)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        std::vector<Value> entries;
        for (const std::string& tag :
             find_tags(webpage.value_or(""), R"(<[^>]+class="player"[^>]*>)")) {
            Value attrs = extract_attributes(tag);
            auto ooyala_id = jstr(attrs, "data-video-id");
            if (!ooyala_id) continue;
            auto label = jstr(attrs, "data-label");
            entries.push_back(url_result("ooyala:" + *ooyala_id, "Ooyala", *ooyala_id, label));
        }
        return playlist_result(Value(std::move(entries)));
    }
};
// ---- Sen ----

class SenIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Sen"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?sen\.com/video/(?P<id>[0-9a-f-]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url).value_or("");
        auto api_data = ctx.json("https://api.sen.com/content/public/video/" + video_id, video_id);
        auto node_with_id = [&](const std::string& want) {
            return TravKey::func_key([want](const Value& k, const Value& v) {
                (void)k;
                if (!v.is_object()) return false;
                const Value* id = v.find("id");
                return id && id->is_string() && id->as_string() == want;
            });
        };
        auto url_or_none_fn = [](const Value& v) -> std::optional<Value> {
            if (!v.is_string()) return std::nullopt;
            auto u = url_or_none(v.as_string());
            if (!u) return std::nullopt;
            return Value(*u);
        };
        auto str_fn = [](const Value& v) -> std::optional<Value> {
            if (!v.is_string()) return std::nullopt;
            return Value(v.as_string());
        };
        std::optional<std::string> m3u8_url;
        std::optional<std::string> title;
        std::optional<std::string> description;
        std::vector<Value> tags;
        if (api_data) {
            Value m3u8_v = traverse_obj(
                *api_data,
                TravPath{TravKey::str_key("data"), TravKey::str_key("nodes"),
                         node_with_id("player"), TravKey::str_key("video"),
                         TravKey::str_key("url"), TravKey::transform(url_or_none_fn),
                         TravKey::any_key()});
            if (m3u8_v.is_string()) m3u8_url = m3u8_v.as_string();
            if (!m3u8_url)
                m3u8_url = "https://vod.sen.com/videos/" + video_id + "/manifest.m3u8";
            Value details = traverse_obj(
                *api_data,
                TravPath{TravKey::str_key("data"), TravKey::str_key("nodes"),
                         node_with_id("details"), TravKey::any_key(),
                         TravKey::str_key("content"),
                         TravKey::dict_key({
                             {Value("title"),
                              {TravKey::str_key("title"), TravKey::str_key("text"),
                               TravKey::transform(str_fn)}},
                             {Value("description"),
                              {TravKey::str_key("descriptions"), TravKey::int_key(0),
                               TravKey::str_key("text"), TravKey::transform(str_fn)}},
                             {Value("tags"),
                              {TravKey::str_key("badges"), TravKey::ellipsis(),
                               TravKey::str_key("text"), TravKey::transform(str_fn)}},
                         })});
            if (details.is_object()) {
                title = jstr(details, "title");
                description = jstr(details, "description");
                const Value* t = jget(details, "tags");
                if (t && t->is_array()) tags = t->as_array();
            }
        }
        M3u8Opts opts;
        opts.ext = "mp4";
        auto formats = ctx.m3u8_formats(m3u8_url.value_or(""), video_id, opts);
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("formats", Value(std::move(formats)));
        if (title) info.set("title", Value(*title));
        if (description) info.set("description", Value(*description));
        if (!tags.empty()) info.set("tags", Value(std::move(tags)));
        return info;
    }
};

// ---- CozyTV ----

class CozyTVIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "CozyTV"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?cozy\.tv/(?P<uploader>[^/]+)/replays/(?P<id>[^/$#&?]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [named, groups] = match_valid_url(url);
        (void)groups;
        std::string uploader = named.count("uploader") ? named["uploader"] : "";
        std::string date = named.count("id") ? named["id"] : "";
        std::string video_id = uploader + "-" + date;
        auto data_json =
            ctx.json("https://api.cozy.tv/cache/" + uploader + "/replay/" + date, video_id);
        M3u8Opts opts;
        opts.ext = "mp4";
        auto [formats, subtitles] = ctx.m3u8_formats_and_subtitles(
            "https://cozycdn.foxtrotstream.xyz/replays/" + uploader + "/" + date + "/index.m3u8",
            video_id, opts);
        Value info = Value::object({});
        info.set("id", Value(video_id));
        if (data_json) {
            if (auto t = jstr(*data_json, "title")) info.set("title", Value(*t));
            auto user = jstr(*data_json, "user");
            info.set("uploader", Value(user.value_or(uploader)));
            if (auto d = jstr(*data_json, "date")) {
                if (auto sd = unified_strdate(*d)) info.set("upload_date", Value(*sd));
            }
            if (const Value* dur = jget(*data_json, "duration"))
                info.set("duration", *dur);
        } else {
            info.set("uploader", Value(uploader));
        }
        info.set("was_live", Value(true));
        info.set("formats", Value(std::move(formats)));
        info.set("subtitles", subtitles);
        return info;
    }
};

// ---- Livestreamfails ----

class LivestreamfailsIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Livestreamfails"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?livestreamfails\.com/(?:clip|post)/(?P<id>[0-9]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url).value_or("");
        auto api = ctx.json("https://api.livestreamfails.com/clip/" + video_id, video_id);
        Value info = Value::object({});
        info.set("id", Value(video_id));
        if (!api) return info;
        if (auto d = jstr(*api, "sourceId")) info.set("display_id", Value(*d));
        if (auto c = jstr(*api, "createdAt")) {
            if (auto ts = unified_timestamp(*c)) info.set("timestamp", Value(*ts));
        }
        if (auto v = jstr(*api, "videoId"))
            info.set("url", Value("https://livestreamfails-video-prod.b-cdn.net/video/" + *v));
        if (auto t = jstr(*api, "label")) info.set("title", Value(*t));
        if (const Value* streamer = jget(*api, "streamer")) {
            if (auto c = jstr(*streamer, "label")) info.set("creator", Value(*c));
        }
        std::string thumb = format_field(*api, Value("imageId"),
                                         "https://livestreamfails-image-prod.b-cdn.net/image/%s");
        if (!thumb.empty()) info.set("thumbnail", Value(thumb));
        return info;
    }
};

// ---- Masters ----

class MastersIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Masters"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?masters\.com/en_US/watch/(?P<date>\d{4}-\d{2}-\d{2})/(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [named, groups] = match_valid_url(url);
        (void)groups;
        std::string video_id = named.count("id") ? named["id"] : "";
        std::string upload_date = named.count("date") ? named["date"] : "";
        auto content = ctx.json("https://www.masters.com/relatedcontent/rest/v2/masters_v1/en/"
                                "content/masters_v1_" +
                                    video_id + "_en",
                                video_id);
        std::optional<std::string> m3u8_url;
        std::vector<Value> thumbnails;
        std::optional<std::string> title;
        if (content) {
            title = jstr(*content, "title");
            const Value* media = jget(*content, "media");
            if (media) m3u8_url = jstr(*media, "m3u8");
            const Value* images = jget(*content, "images");
            if (images && images->is_array() && !images->as_array().empty()) {
                const Value& first = images->as_array()[0];
                if (first.is_object()) {
                    for (const auto& [name, u] : first.as_object()) {
                        if (u.is_string())
                            thumbnails.push_back(
                                Value::object({{"id", Value(name)}, {"url", Value(u.as_string())}}));
                    }
                }
            }
        }
        M3u8Opts opts;
        opts.ext = "mp4";
        auto [formats, subtitles] =
            ctx.m3u8_formats_and_subtitles(m3u8_url.value_or(""), video_id, opts);
        Value info = Value::object({});
        info.set("id", Value(video_id));
        if (title) info.set("title", Value(*title));
        info.set("formats", Value(std::move(formats)));
        info.set("subtitles", subtitles);
        if (auto sd = unified_strdate(upload_date)) info.set("upload_date", Value(*sd));
        info.set("thumbnails", Value(std::move(thumbnails)));
        return info;
    }
};

// ---- Mir24Tv ----

class Mir24TvIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Mir24Tv"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?mir24\.tv/news/(?P<id>[0-9]+)/[^/?#]+)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        auto iframe_url = rx_opt(
            ctx, {R"(<iframe\b[^>]+\bsrc=["'](https?://mir24\.tv/players/[^"']+))"},
            webpage.value_or(""), "iframe URL");
        std::optional<std::string> m3u8_url;
        if (iframe_url) {
            QueryParams qp = parse_qs(*iframe_url);
            const std::vector<std::string>* src = qp.get("source");
            if (src && !src->empty())
                m3u8_url = url_or_none(proto_relative_url(src->back()));
        }
        if (!m3u8_url) throw ExtractorError("No m3u8 URL found");
        M3u8Opts opts;
        opts.ext = "mp4";
        opts.m3u8_id = "hls";
        auto [formats, subtitles] =
            ctx.m3u8_formats_and_subtitles(*m3u8_url, video_id, opts);
        Value info = Value::object({});
        info.set("id", Value(video_id));
        auto title = og_search_title(webpage.value_or(""));
        if (!title) title = html_extract_title(webpage.value_or(""));
        if (title) info.set("title", Value(*title));
        info.set("thumbnail", opt_value(og_search_thumbnail(webpage.value_or(""))));
        info.set("formats", Value(std::move(formats)));
        info.set("subtitles", subtitles);
        return info;
    }
};

// ---- NowCanal (BrightcoveNew url_result) ----

class NowCanalIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "NowCanal"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?nowcanal\.pt(?:/[\w-]+)+/detalhe/(?P<id>[\w-]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto display_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, display_id);
        Value data = search_json(R"(videoHandler\.addBrightcoveVideoWithJson\(\[)", webpage,
                                 "video data", display_id);
        const Value* vid = data.find("brightcoveVideoId");
        if (!vid) throw ExtractorError("No Brightcove video id found");
        return url_result("https://players.brightcove.net/6108484330001/chhIqzukMq_default/"
                          "index.html?videoId=" +
                              value_to_string(*vid),
                          "BrightcoveNew");
    }
};

// ---- VODPlatform (wowza) ----

class VODPlatformIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "VODPlatform"; }
    std::string valid_url() const override {
        return R"(https?://(?:(?:www\.)?vod-platform\.net|embed\.kwikmotion\.com)/[eE]mbed/(?P<id>[^/?#]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        std::string title = unescape_html(og_search_title(webpage.value_or("")).value_or(""));
        Value hidden = hidden_inputs(webpage.value_or(""));
        std::optional<std::string> hls = jstr(hidden, "HiddenmyhHlsLink");
        if (!hls) hls = jstr(hidden, "HiddenmyDashLink");
        if (!hls) throw ExtractorError("No wowza URL found");
        auto formats = ctx.wowza_formats(*hls, video_id, "m3u8_native", {"f4m", "smil"});
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("title", Value(title));
        auto thumb = jstr(hidden, "HiddenThumbnail");
        if (!thumb) thumb = og_search_thumbnail(webpage.value_or(""));
        if (thumb) info.set("thumbnail", Value(*thumb));
        info.set("formats", Value(std::move(formats)));
        return info;
    }
};

// ---- SenalColombiaLive (_WORKING=False) ----

class SenalColombiaLiveIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "SenalColombiaLive"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?senalcolombia\.tv/(?P<id>senal-en-vivo))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto display_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, display_id);
        Value hydration = search_json(
            R"(<script\b[^>]*data-drupal-selector\s*=\s*"[^"]*drupal-settings-json[^"]*"[^>]*>)",
            webpage, "hydration", display_id);
        const Value* src = hydration.find("envivosrc");
        if (!src || !src->is_string()) throw ExtractorError("No envivosrc found");
        return url_result(src->as_string(), "RTVCKaltura", display_id);
    }
};

// ---- Funk (url_transparent Nexx) ----

class FunkIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Funk"; }
    std::string valid_url() const override {
        return R"(https?://(?:(?:www|origin|play)\.)?funk\.net/(?:channel|playlist)/[^/?#]+/(?P<display_id>[0-9a-z-]+)-(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        (void)ctx;
        auto [named, groups] = match_valid_url(url);
        (void)groups;
        std::string display_id = named.count("display_id") ? named["display_id"] : "";
        std::string nexx_id = named.count("id") ? named["id"] : "";
        Value info = Value::object({});
        info.set("_type", Value("url_transparent"));
        info.set("url", Value("nexx:741:" + nexx_id));
        info.set("ie_key", Value("Nexx"));
        info.set("id", Value(nexx_id));
        info.set("display_id", Value(display_id));
        return info;
    }
};

// ---- BehindKink (_WORKING=False) ----

class BehindKinkIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "BehindKink"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?behindkink\.com/(?P<year>[0-9]{4})/(?P<month>[0-9]{2})/(?P<day>[0-9]{2})/(?P<id>[^/#?_]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [named, groups] = match_valid_url(url);
        (void)groups;
        std::string display_id = named.count("id") ? named["id"] : "";
        std::string upload_date = (named.count("year") ? named["year"] : "") +
                                  (named.count("month") ? named["month"] : "") +
                                  (named.count("day") ? named["day"] : "");
        auto webpage = ctx.webpage(url, display_id);
        auto video_url = rx_opt(ctx, {R"RX(<source src="([^"]+)")RX"}, webpage.value_or(""),
                                "video URL");
        if (!video_url) throw ExtractorError("No video URL found");
        std::string video_id = url_basename(*video_url);
        size_t us = video_id.find('_');
        if (us != std::string::npos) video_id = video_id.substr(0, us);
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("display_id", Value(display_id));
        info.set("url", Value(*video_url));
        info.set("title", opt_value(og_search_title(webpage.value_or(""))));
        info.set("thumbnail", opt_value(og_search_thumbnail(webpage.value_or(""))));
        info.set("description", opt_value(og_search_description(webpage.value_or(""))));
        info.set("upload_date", Value(upload_date));
        info.set("age_limit", Value(18));
        return info;
    }
};

// ---- LiveJournal (_WORKING=False, url_transparent EaglePlatform) ----

class LiveJournalIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "LiveJournal"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"(https?://(?:[^.]+\.)?livejournal\.com/video/album/\d+.+?\bid=(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        auto page_data = ctx.search({R"(Site\.page\s*=\s*({.+?});)"}, webpage.value_or(""),
                                    "page data");
        if (!page_data || !page_data->is_string())
            throw ExtractorError("No page data found");
        auto parsed = parse_json_ie(page_data->as_string(), video_id);
        if (!parsed) throw ExtractorError("Invalid page data");
        const Value* record = nullptr;
        if (const Value* video = jget(*parsed, "video")) record = jget(*video, "record");
        if (!record) throw ExtractorError("No video record found");
        const Value* storage = jget(*record, "storageid");
        std::string storage_id = storage ? value_to_string(*storage) : "";
        std::optional<std::string> title = jstr(*record, "name");
        if (title) {
            size_t dot = title->rfind('.');
            if (dot != std::string::npos) title = title->substr(0, dot);
        }
        Value info = Value::object({});
        info.set("_type", Value("url_transparent"));
        info.set("id", Value(video_id));
        if (title) info.set("title", Value(*title));
        info.set("thumbnail", opt_value(jstr(*record, "thumbnail")));
        const Value* tc = jget(*record, "timecreate");
        info.set("timestamp", opt_num(tc ? int_or_none(*tc) : std::nullopt));
        info.set("url", Value("eagleplatform:vc.videos.livejournal.com:" + storage_id));
        info.set("ie_key", Value("EaglePlatform"));
        return info;
    }
};

// ---- PremiershipRugby ----

class PremiershipRugbyIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "PremiershipRugby"; }
    std::string valid_url() const override {
        return R"(https?://(?:\w+\.)premiershiprugby\.(?:com)/watch/(?P<id>[\w-]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto display_id = match_id(url).value_or("");
        auto resp = ctx.json("https://article-cms-api.incrowdsports.com/v2/articles/slug/" +
                                 display_id,
                             display_id, true, std::nullopt, {{"clientId", "PRL"}});
        const Value* article = nullptr;
        if (resp) {
            if (const Value* data = jget(*resp, "data")) article = jget(*data, "article");
        }
        if (!article) throw ExtractorError("No article found");
        const Value* hero = jget(*article, "heroMedia");
        const Value* content = hero ? jget(*hero, "content") : nullptr;
        std::optional<std::string> video_link =
            content ? jstr(*content, "videoLink") : std::nullopt;
        M3u8Opts opts;
        auto [formats, subtitles] =
            ctx.m3u8_formats_and_subtitles(video_link.value_or(""), display_id, opts);
        Value info = Value::object({});
        if (content) {
            if (auto id = jstr(*content, "sourceSystemId")) info.set("id", Value(*id));
        }
        info.set("display_id", Value(display_id));
        if (hero) {
            if (auto t = jstr(*hero, "title")) info.set("title", Value(*t));
        }
        info.set("formats", Value(std::move(formats)));
        info.set("subtitles", subtitles);
        if (content) {
            if (auto t = jstr(*content, "videoThumbnail")) info.set("thumbnail", Value(*t));
            const Value* meta = jget(*content, "metadata");
            if (meta) {
                const Value* ms = jget(*meta, "msDuration");
                if (ms) info.set("duration", opt_num(int_or_none(*ms, 1000)));
            }
        }
        if (const Value* tags = jget(*article, "tags")) info.set("tags", *tags);
        Value categories = traverse_obj(
            *article, TravPath{TravKey::str_key("categories"), TravKey::ellipsis(),
                               TravKey::str_key("text")});
        if (categories.is_array() && !categories.as_array().empty())
            info.set("categories", categories);
        return info;
    }
};

// ---- Alibaba ----
// NOTE: upstream's traverse path for 'formats' applies a filter lambda to
// the (string) videoUrl value, which always yields nothing, so the real
// extractor returns no formats either (verified with the oracle).

class AlibabaIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Alibaba"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?alibaba\.com/product-detail/[\w-]+_(?P<id>\d+)\.html)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto display_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, display_id);
        Value detail = search_json(R"(window\.detailData\s*=)", webpage, "detail data",
                                   display_id);
        const Value* product = nullptr;
        if (const Value* global = detail.find("globalData"))
            product = jget(*global, "product");
        Value info = Value::object({});
        if (product) {
            const Value* items = jget(*product, "mediaItems");
            if (items && items->is_array()) {
                for (const Value& item : items->as_array()) {
                    auto type = jstr(item, "type");
                    const Value* vid = jget(item, "videoId");
                    if (type != "video" || !vid || vid->is_null()) continue;
                    info.set("id", Value(value_to_string(*vid)));
                    const Value* dur = jget(item, "duration");
                    if (dur) info.set("duration", opt_num(int_or_none(*dur)));
                    auto thumb = jstr(item, "videoCoverUrl");
                    if (thumb) {
                        if (auto u = url_or_none(*thumb)) info.set("thumbnail", Value(*u));
                    }
                    break;
                }
            }
            Value title_v = traverse_obj(
                *product, TravPath{TravKey::str_key("subject"),
                                   TravKey::transform([](const Value& v) -> std::optional<Value> {
                                       if (!v.is_string()) return std::nullopt;
                                       return Value(v.as_string());
                                   })});
            if (title_v.is_string()) info.set("title", title_v);
        }
        info.set("display_id", Value(display_id));
        return info;
    }
};

// ---- Studyflix ----

class StudyflixIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Studyflix"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?studyflix\.de/[^/?#]+/(?:[^/?#]+-)?(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        auto player_host = ctx.search(
            {R"((<div\b[^>]+\bclass="video-player-host"[^>]*>))"}, webpage.value_or(""),
            "player host");
        if (!player_host || !player_host->is_string())
            throw ExtractorError("No player host found");
        Value attrs = extract_attributes(player_host->as_string());
        auto up_data = jstr(attrs, "up-data");
        if (!up_data) throw ExtractorError("No player data found");
        auto parsed = parse_json_ie(*up_data, video_id);
        if (!parsed) throw ExtractorError("Invalid player data");
        const Value* video = jget(*parsed, "video");
        if (!video) throw ExtractorError("No video data found");
        std::optional<std::string> stream_url;
        const Value* urls = jget(*video, "stream_urls");
        if (urls && urls->is_array() && !urls->as_array().empty() &&
            urls->as_array()[0].is_string())
            stream_url = urls->as_array()[0].as_string();
        M3u8Opts opts;
        opts.ext = "mp4";
        auto formats = ctx.m3u8_formats(stream_url.value_or(""), video_id, opts);
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("formats", Value(std::move(formats)));
        const Value* dur = jget(*video, "duration");
        if (dur) info.set("duration", opt_dbl(parse_duration(*dur)));
        auto poster = jstr(*video, "poster_url");
        if (poster) {
            if (auto u = url_or_none(*poster)) info.set("thumbnail", Value(*u));
        }
        auto title = jstr(*video, "title");
        if (title) info.set("title", Value(*title));
        return info;
    }
};

// ---- TheSun (BrightcoveNew playlist) ----

class TheSunIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "TheSun"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?the-?sun(\.co\.uk|\.com)/[^/]+/(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto article_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, article_id);
        std::vector<Value> entries;
        for (const std::string& tag : find_tags(
                 webpage.value_or(""), R"(<video[^>]+data-video-id-pending=[^>]+>)")) {
            Value attrs = extract_attributes(tag);
            auto video_id = jstr(attrs, "data-video-id-pending");
            if (!video_id) continue;
            auto account = jstr(attrs, "data-account");
            std::string account_id = account.value_or("5067014667001");
            entries.push_back(url_result(
                "http://players.brightcove.net/" + account_id +
                    "/default_default/index.html?videoId=" + *video_id,
                "BrightcoveNew", *video_id));
        }
        return playlist_result(Value(std::move(entries)), article_id,
                               og_search_title(webpage.value_or("")));
    }
};

// ---- RoyaLive ----

class RoyaLiveIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "RoyaLive"; }
    std::string valid_url() const override {
        return R"(https?://(?:en\.)?roya\.tv/live-stream/(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto media_id = match_id(url).value_or("");
        auto ticket = ctx.json("https://ticket.roya-tv.com/api/v5/fastchannel/" + media_id,
                               media_id);
        std::optional<std::string> stream_url;
        if (ticket) {
            if (const Value* data = jget(*ticket, "data"))
                stream_url = jstr(*data, "secured_url");
        }
        auto schedule = ctx.json("https://backend.roya.tv/api/v01/channels/schedule-pagination",
                                 media_id, false);
        Value title_v;
        if (schedule) {
            title_v = traverse_obj(
                *schedule,
                TravPath{TravKey::str_key("data"), TravKey::int_key(0),
                         TravKey::str_key("channel"),
                         TravKey::func_key([media_id](const Value& k, const Value& v) {
                             (void)k;
                             if (!v.is_object()) return false;
                             const Value* id = v.find("id");
                             return id && value_to_string(*id) == media_id;
                         }),
                         TravKey::str_key("title"),
                         TravKey::transform([](const Value& v) -> std::optional<Value> {
                             if (!v.is_string()) return std::nullopt;
                             return Value(v.as_string());
                         }),
                         TravKey::any_key()});
        }
        M3u8Opts opts;
        opts.ext = "mp4";
        opts.m3u8_id = "hls";
        opts.live = true;
        auto formats = ctx.m3u8_formats(stream_url.value_or(""), media_id, opts);
        Value info = Value::object({});
        info.set("id", Value(media_id));
        info.set("formats", Value(std::move(formats)));
        if (title_v.is_string()) info.set("title", title_v);
        info.set("is_live", Value(true));
        return info;
    }
};

// ---- MatchiTV ----

class MatchiTVIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "MatchiTV"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?matchi\.tv/watch/?\?(?:[^#]+&)?s=(?P<id>[0-9a-zA-Z]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        Value nextjs = search_nextjs_data(webpage.value_or(""), video_id, false);
        Value loaded = traverse_obj(
            nextjs, TravPath{TravKey::str_key("props"), TravKey::str_key("pageProps"),
                             TravKey::str_key("loadedMedia"), TravKey::types({"dict"})});
        if (!loaded.is_object()) loaded = Value::object({});
        Value start_v = traverse_obj(
            loaded, TravPath{TravKey::str_key("startDateTime"), TravKey::types({"str"})});
        std::optional<std::string> start_dt =
            start_v.is_string() ? std::optional<std::string>(start_v.as_string()) : std::nullopt;
        std::optional<std::string> court = jstr(loaded, "courtDescription");
        std::string title = join_nonempty({court, start_dt}, " ");
        M3u8Opts opts;
        opts.ext = "mp4";
        opts.m3u8_id = "hls";
        auto formats = ctx.m3u8_formats("https://streams.padelgo.tv/v2/streams/m3u8/" +
                                            video_id + "/anonymous/playlist.m3u8",
                                        video_id, opts);
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("title", Value(title));
        info.set("thumbnail", Value("https://thumbnails.padelgo.tv/" + video_id + ".jpg"));
        if (start_dt) {
            if (auto sd = unified_strdate(*start_dt)) info.set("upload_date", Value(*sd));
        }
        info.set("formats", Value(std::move(formats)));
        return info;
    }
};

// ---- TheHighWire ----

class TheHighWireIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "TheHighWire"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?thehighwire\.com/ark-videos/(?P<id>[^/?#]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto display_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, display_id);
        Value page_v = Value(webpage.value_or(""));
        auto url_or_none_fn = [](const Value& v) -> std::optional<Value> {
            if (!v.is_string()) return std::nullopt;
            auto u = url_or_none(v.as_string());
            if (!u) return std::nullopt;
            return Value(*u);
        };
        auto clean_fn = [](const Value& v) -> std::optional<Value> {
            if (!v.is_string()) return std::nullopt;
            return clean_html(v.as_string());
        };
        Value embed_v = traverse_obj(
            page_v,
            TravPath{TravKey::transform(
                         find_element(std::nullopt, std::nullopt, "ark-video-embed",
                                      std::nullopt, std::nullopt, true)),
                     TravKey::transform([](const Value& v) -> std::optional<Value> {
                         if (!v.is_string()) return std::nullopt;
                         return extract_attributes(v.as_string());
                     }),
                     TravKey::str_key("src"), TravKey::transform(url_or_none_fn),
                     TravKey::transform(make_require("embed URL"))});
        if (!embed_v.is_string()) throw ExtractorError("No embed URL found");
        std::string embed_url = embed_v.as_string();
        auto embed_page = ctx.webpage(embed_url, display_id);
        Value title_v = traverse_obj(
            page_v, TravPath{TravKey::transform(find_element(
                         std::nullopt, std::nullopt, "section-header", std::nullopt,
                         std::nullopt)),
                         TravKey::transform(clean_fn)});
        Value desc_v = traverse_obj(
            page_v, TravPath{TravKey::transform(find_element(
                         std::nullopt, std::nullopt, "episode-description__copy",
                         std::nullopt, std::nullopt)),
                         TravKey::transform(clean_fn)});
        ManifestOpts mopts;
        mopts.m3u8_id = "hls";
        auto entries = ctx.html5_entries(embed_url, embed_page.value_or(""), display_id, mopts);
        if (entries.empty()) throw ExtractorError("No media entries found");
        Value info = entries[0];
        info.set("id", Value(display_id));
        if (title_v.is_string()) info.set("title", title_v);
        if (desc_v.is_string()) info.set("description", desc_v);
        return info;
    }
};

// ---- NonkTube (NuevoBase subclass, but only uses html5 entries) ----

class NonkTubeIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "NonkTube"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?nonktube\.com/(?:(?:video|embed)/|media/nuevo/embed\.php\?.*?\bid=)(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        auto title = og_search_title(webpage.value_or(""));
        auto entries = ctx.html5_entries(url, webpage.value_or(""), video_id);
        if (entries.empty()) throw ExtractorError("No media entries found");
        Value info = entries[0];
        info.set("id", Value(video_id));
        if (title) info.set("title", Value(*title));
        info.set("age_limit", Value(18));
        return info;
    }
};

// ---- NuevoBase (_extract_nuevo, used by LoveHomePorn) ----
// Python's _check_formats does a network validity check per format; the
// C++ context has no such check, so formats are returned as parsed.

Value extract_nuevo(ExtractContext& ctx, const std::string& config_url,
                    const std::string& video_id) {
    auto config = ctx.xml(config_url, video_id);
    std::string xml = config.value_or("");
    auto title = xml_find_text(xml, "title");
    if (!title) throw ExtractorError("No title in nuevo config");
    std::string id = xml_find_text(xml, "mediaid").value_or(video_id);
    std::optional<std::string> thumbnail = xml_find_text(xml, "image");
    if (!thumbnail) thumbnail = xml_find_text(xml, "thumb");
    std::optional<double> duration;
    if (auto d = xml_find_text(xml, "duration")) duration = float_or_none(Value(*d));
    std::vector<Value> formats;
    for (const auto& [tag, fid] :
         std::vector<std::pair<std::string, std::string>>{{"file", "sd"}, {"filehd", "hd"}}) {
        if (auto u = xml_find_text(xml, tag)) {
            formats.push_back(
                Value::object({{"url", Value(*u)}, {"format_id", Value(fid)}}));
        }
    }
    Value info = Value::object({});
    info.set("id", Value(id));
    info.set("title", Value(trim(*title)));
    if (thumbnail) info.set("thumbnail", Value(*thumbnail));
    if (duration) info.set("duration", Value(*duration));
    info.set("formats", Value(std::move(formats)));
    return info;
}

// ---- LoveHomePorn ----

class LoveHomePornIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "LoveHomePorn"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?lovehomeporn\.com/video/(?P<id>\d+)(?:/(?P<display_id>[^/?#&]+))?)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [named, groups] = match_valid_url(url);
        (void)groups;
        std::string video_id = named.count("id") ? named["id"] : "";
        std::optional<std::string> display_id =
            named.count("display_id") ? std::optional<std::string>(named["display_id"])
                                      : std::nullopt;
        Value info = extract_nuevo(
            ctx, "http://lovehomeporn.com/media/nuevo/config.php?key=" + video_id, video_id);
        if (display_id) info.set("display_id", Value(*display_id));
        info.set("age_limit", Value(18));
        return info;
    }
};

}  // namespace

void register_group3_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out) {
    auto add = [&out](InfoExtractor* ie) { out.emplace_back(ie); };
    add(new KTHIE());
    add(new FreespeechIE());
    add(new FuyinTVIE());
    add(new KommunetvIE());
    add(new UnityIE());
    add(new GraspopIE());
    add(new BundesligaIE());
    add(new UnitedNationsWebTvIE());
    add(new DiscogsReleasePlaylistIE());
    add(new BFIPlayerIE());
    add(new SenIE());
    add(new CozyTVIE());
    add(new LivestreamfailsIE());
    add(new MastersIE());
    add(new Mir24TvIE());
    add(new NowCanalIE());
    add(new VODPlatformIE());
    add(new SenalColombiaLiveIE());
    add(new FunkIE());
    add(new BehindKinkIE());
    add(new LiveJournalIE());
    add(new PremiershipRugbyIE());
    add(new AlibabaIE());
    add(new StudyflixIE());
    add(new TheSunIE());
    add(new RoyaLiveIE());
    add(new MatchiTVIE());
    add(new TheHighWireIE());
    add(new NonkTubeIE());
    add(new LoveHomePornIE());
}

}  // namespace ytdlp
