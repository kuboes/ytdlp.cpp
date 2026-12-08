// Site extractors, group 26: ComedyCentral / VH1 / Nick / SouthPark
// (MTVServicesBaseIE family), plus the dependency-light sites listed in
// extractors_group26.hpp.
// See extractors_group26.hpp for the list and the deferred items.
#include "extractors_group26.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <random>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <openssl/evp.h>

#include "cookies.hpp"
#include "extractor_common.hpp"
#include "extractor_manifests.hpp"
#include "extractor_net.hpp"
#include "pp_ffmpeg.hpp"  // media_common_audio
#include "pp_metadataparser.hpp"  // PyRegex (re.sub)
#include "traversal.hpp"
#include "utils_date.hpp"
#include "utils_errors.hpp"
#include "utils_html.hpp"
#include "utils_misc.hpp"
#include "utils_parse.hpp"
#include "utils_str.hpp"
#include "utils_url.hpp"

namespace ytdlp {
namespace {

// Non-fatal search returning the matched string, or nullopt.
std::optional<std::string> rx_opt(ExtractContext& ctx, const std::vector<std::string>& pats,
                                  const std::string& text, const std::string& name) {
    SearchOpts o;
    o.fatal = false;
    o.warn = ctx.warn;
    auto v = ctx.search(pats, text, name, o);
    if (v && v->is_string()) return v->as_string();
    auto g0 = search_regex_group(pats, text, name, 0, o);
    if (!g0 || !g0->is_string()) return std::nullopt;
    return g0->as_string();
}
std::optional<std::string> rx_group_opt(ExtractContext& ctx, const std::vector<std::string>& pats,
                                        const std::string& text, const std::string& name,
                                        const std::string& group = "1") {
    SearchOpts o;
    o.fatal = false;
    o.warn = ctx.warn;
    bool numeric = !group.empty() &&
                   std::all_of(group.begin(), group.end(),
                               [](unsigned char c) { return std::isdigit(c); });
    std::optional<Value> v;
    if (numeric) v = search_regex_group(pats, text, name, std::stoi(group), o);
    else v = search_regex_group(pats, text, name, group, o);
    if (!v || !v->is_string()) return std::nullopt;
    return v->as_string();
}
std::optional<std::string> html_rx_opt(ExtractContext& ctx, const std::vector<std::string>& pats,
                                       const std::string& text, const std::string& name) {
    SearchOpts o;
    o.fatal = false;
    o.warn = ctx.warn;
    auto v = html_search_regex(pats, text, name, o);
    if (v && v->is_string()) {
        auto c = clean_html(v->as_string());
        return c ? c : v->as_string();
    }
    auto g0 = search_regex_group(pats, text, name, 0, o);
    if (!g0 || !g0->is_string()) return std::nullopt;
    auto c = clean_html(g0->as_string());
    return c ? c : g0->as_string();
}
std::string rx_fatal(ExtractContext& ctx, const std::vector<std::string>& pats,
                     const std::string& text, const std::string& name) {
    auto v = rx_opt(ctx, pats, text, name);
    if (!v) throw RegexNotFoundError("Unable to extract " + name);
    return *v;
}
Value str_or_null(const std::optional<std::string>& s) {
    return s ? Value(*s) : Value();
}
Value num_or_null(const std::optional<double>& d) {
    return d ? Value(*d) : Value();
}
Value ll_or_null(const std::optional<long long>& v) {
    return v ? Value(static_cast<double>(*v)) : Value();
}
std::string value_to_string(const Value& v) {
    if (v.is_string()) return v.as_string();
    if (v.is_number()) return std::to_string(static_cast<long long>(v.as_number()));
    if (v.is_bool()) return v.as_bool() ? "true" : "false";
    return "";
}
const Value* jget(const Value& v, const std::string& key) {
    if (!v.is_object()) return nullptr;
    return v.find(key);
}
Value jval_or_null(const Value* v) { return v ? *v : Value(); }
std::optional<std::string> jstr(const Value& v, const std::string& key) {
    const Value* f = jget(v, key);
    if (f && f->is_string()) return f->as_string();
    return std::nullopt;
}
std::optional<std::string> jstr_or_num(const Value& v, const std::string& key) {
    const Value* f = jget(v, key);
    if (!f) return std::nullopt;
    if (f->is_string()) return f->as_string();
    if (f->is_number()) {
        std::ostringstream oss;
        oss << static_cast<long long>(f->as_number());
        return oss.str();
    }
    return std::nullopt;
}
std::optional<long long> jint_opt(const Value* v) {
    if (!v || !v->is_number()) return std::nullopt;
    return static_cast<long long>(v->as_number());
}
std::optional<double> fnum_opt(const Value* v) {
    if (!v || !v->is_number()) return std::nullopt;
    return v->as_number();
}
bool starts_with(const std::string& s, const std::string& prefix) {
    return s.rfind(prefix, 0) == 0;
}
bool contains(const std::string& s, const std::string& sub) {
    return s.find(sub) != std::string::npos;
}

// Boilerplate for the common one-class-per-file extractors.
#define IE_CLASS(name, key, valid)                                    \
    class name : public InfoExtractor {                              \
    public:                                                          \
        std::string ie_key() const override { return key; }         \
        std::string valid_url() const override { return valid; }    \
        Value real_extract(const std::string& url, ExtractContext& ctx) override {

#define IE_END } };

SearchOpts nonfatal_opts(ExtractContext& ctx) {
    SearchOpts o;
    o.fatal = false;
    o.warn = ctx.warn;
    return o;
}

// ---- mtv.py: MTVServicesBaseIE ----
// Same implementation as group 19's local copy (anonymous namespaces
// cannot be shared across translation units). Deviation: token caching
// is per-instance memory only (no disk cache); the AdobePass MVPD branch
// raises an expected error (it needs a webpage-handle redirect flow the
// injected fetcher does not expose); _download_json 404 -> geo-restricted
// distinction is lost (the fetcher reports failure without a status), so
// a failed page JSON raises the generic download error.
std::string url_no_query(const std::string& url) {
    size_t q = url.find('?');
    if (q == std::string::npos) return url;
    size_t f = url.find('#', q);
    if (f == std::string::npos) return url.substr(0, q);
    return url.substr(0, q) + url.substr(f);
}
// Recursive search: first object (BFS) whose "type" field equals `type`.
const Value* find_typed_node(const Value& node, const std::string& type) {
    if (node.is_object()) {
        if (auto t = jstr(node, "type"); t && *t == type) return &node;
        if (const Value* ch = jget(node, "children")) {
            if (ch->is_array()) {
                for (const Value& c : ch->as_array())
                    if (const Value* f = find_typed_node(c, type)) return f;
            }
        }
        // (None, (...)) branch: also descend into "props" children-less dicts.
        for (const auto& [k, v] : node.as_object()) {
            if (k == "children") continue;
            if (v.is_object() || v.is_array()) {
                if (const Value* f = find_typed_node(v, type)) return f;
            }
        }
    } else if (node.is_array()) {
        for (const Value& c : node.as_array())
            if (const Value* f = find_typed_node(c, type)) return f;
    }
    return nullptr;
}
// First dict anywhere under `node` that has key `key`.
const Value* find_keyed_node(const Value& node, const std::string& key) {
    if (node.is_object()) {
        if (jget(node, key)) return &node;
        for (const auto& [k, v] : node.as_object()) {
            if (const Value* f = find_keyed_node(v, key)) return f;
        }
    } else if (node.is_array()) {
        for (const Value& c : node.as_array())
            if (const Value* f = find_keyed_node(c, key)) return f;
    }
    return nullptr;
}

struct MtvTokens {
    std::string access, refresh, media;
};

class MtvServicesBaseIE : public InfoExtractor {
protected:
    std::map<std::string, MtvTokens> token_cache_;
    static bool jwt_expired(const std::string& token) {
        try {
            Value payload = jwt_decode_hs256(token);
            auto exp = fnum_opt(jget(payload, "exp"));
            if (!exp) return true;
            return *exp - (double)std::time(nullptr) < 120;
        } catch (...) {
            return true;
        }
    }
    static std::map<std::string, std::string> auth_suite_data(const Value& config) {
        std::map<std::string, std::string> out;
        if (auto v = jstr(config, "clientId")) out["clientId"] = *v;
        if (auto v = jstr(config, "countryCode")) out["countryCode"] = *v;
        return out;
    }
    Value call_auth_api(ExtractContext& ctx, const std::string& path, const Value& config,
                        const std::optional<std::string>& display_id,
                        const std::string& note, const std::optional<std::string>& data,
                        const std::map<std::string, std::string>& headers = {},
                        const std::map<std::string, std::string>& query = {}) {
        std::map<std::string, std::string> hdrs = {
            {"Accept", "application/json"},
            {"Client-Description", "deviceName=Chrome Windows;deviceType=desktop;system=Windows NT 10.0"},
            {"Api-Version", "2025-07-09"},
        };
        for (const auto& [k, v] : headers) hdrs[k] = v;
        if (data) hdrs["Content-Type"] = "application/json";
        std::map<std::string, std::string> q = auth_suite_data(config);
        for (const auto& [k, v] : query) q[k] = v;
        auto res = download_json(ctx.fetch, "https://auth.mtvnservices.com/" + path, display_id,
                                 note, true, data, hdrs, q);
        if (!res) throw ExtractorError(note);
        return *res;
    }
    std::string get_fresh_access_token(ExtractContext& ctx, const Value& config,
                                       const std::optional<std::string>& display_id,
                                       bool force_refresh = false) {
        std::string resource_id = jstr(config, "resourceId").value_or("");
        MtvTokens& tokens = token_cache_[resource_id];
        if (!force_refresh && !tokens.access.empty() && !jwt_expired(tokens.access))
            return tokens.access;
        Value response;
        if (tokens.refresh.empty()) {
            response = call_auth_api(ctx, "accessToken", config, display_id,
                                     "Retrieving auth tokens", std::string(""));
        } else {
            Value body = Value::object({{"refreshToken", Value(tokens.refresh)}});
            response = call_auth_api(ctx, "accessToken/refresh", config, display_id,
                                     "Refreshing auth tokens", body.dump(),
                                     {{"Authorization", "Bearer " + tokens.access}});
        }
        tokens.access = jstr(response, "applicationAccessToken").value_or("");
        tokens.refresh = jstr(response, "deviceRefreshToken").value_or("");
        return tokens.access;
    }
    std::string get_media_token(ExtractContext& ctx, const Value& video_config, const Value& config,
                                const std::optional<std::string>& display_id) {
        std::string resource_id = jstr(config, "resourceId").value_or("");
        MtvTokens& tokens = token_cache_[resource_id];
        if (!tokens.media.empty() && !jwt_expired(tokens.media)) return tokens.media;
        std::string access_token = get_fresh_access_token(ctx, config, display_id);
        bool has_access_methods = false;
        try {
            Value payload = jwt_decode_hs256(access_token);
            has_access_methods = jget(payload, "accessMethods") != nullptr;
        } catch (...) {
        }
        if (!has_access_methods) {
            // AdobePass MVPD flow: needs a provider redirect + webpage
            // handle; the injected fetcher cannot do it, so this is an
            // expected login error (same message as Python without --ap-mso).
            throw ExtractorError(
                "This video is only available for users of participating TV providers. "
                "Use --ap-mso to specify Adobe Pass Multiple-system operator Identifier and pass "
                "cookies from a browser session where you are signed-in to your provider.",
                true);
        }
        Value content = Value::object({});
        for (const auto& [k, v] : video_config.as_object()) {
            content.set(k == "videoId" ? "id" : k, v);
        }
        Value body = Value::object({{"content", content}, {"resourceId", Value(resource_id)}});
        Value res = call_auth_api(ctx, "mediaToken", config, display_id, "Fetching media token",
                                  body.dump(), {{"Authorization", "Bearer " + access_token}});
        tokens.media = jstr(res, "mediaToken").value_or("");
        return tokens.media;
    }
    Value mtv_extract(const std::string& url, ExtractContext& ctx) {
        std::string display_id = match_id(url).value_or("");
        auto data = ctx.json(url_no_query(url), display_id, true, std::nullopt,
                             {{"json", "true"}});
        if (!data) throw ExtractorError("Unable to download JSON");
        const Value* flex = find_typed_node(*data, "FlexWrapper");
        const Value* player = flex ? find_typed_node(*flex, "Player") : nullptr;
        const Value* video_detail = nullptr;
        if (player) {
            if (const Value* props = jget(*player, "props"))
                video_detail = jget(*props, "videoDetail");
        }
        if (!video_detail) {
            if (const Value* n = find_keyed_node(*data, "videoDetail"))
                video_detail = jget(*n, "videoDetail");
        }
        if (!video_detail || !video_detail->is_object())
            throw ExtractorError("Unable to extract video detail");
        std::string mgid = jstr(*video_detail, "mgid").value_or("");
        std::string video_id = mgid.substr(mgid.rfind(':') + 1);
        std::optional<std::string> service_url = jstr(*video_detail, "videoServiceUrl");
        if (service_url) service_url = url_no_query(*service_url);
        if (!service_url || service_url->empty())
            throw ExtractorError("This content is no longer available", true);
        std::map<std::string, std::string> headers;
        bool auth_required = false;
        if (const Value* ar = jget(*video_detail, "authRequired"))
            auth_required = ar->is_bool() && ar->as_bool();
        if (auth_required) {
            const Value* video_config = nullptr;
            const Value* auth_config = nullptr;
            if (flex) {
                if (const Value* n = find_typed_node(*flex, "AuthSuiteWrapper")) {
                    if (const Value* props = jget(*n, "props"))
                        video_config = jget(*props, "videoConfig");
                }
            }
            if (const Value* props = jget(*data, "props"))
                auth_config = jget(*props, "authSuiteConfig");
            if (!video_config || !auth_config)
                throw ExtractorError("Unable to extract video config");
            headers["X-VIA-TVE-MEDIATOKEN"] = get_media_token(ctx, *video_config, *auth_config, display_id);
        }
        auto stream_json = ctx.json(*service_url, video_id, true, std::nullopt,
                                    {{"clientPlatform", "desktop"}}, headers);
        if (!stream_json) throw ExtractorError("Unable to download API JSON");
        const Value* stream_info = jget(*stream_json, "stitchedstream");
        if (!stream_info) throw ExtractorError("Unable to extract stream info");
        std::string manifest_type = jstr(*stream_info, "manifesttype").value_or("");
        std::string source = jstr(*stream_info, "source").value_or("");
        std::vector<Value> formats;
        Value subtitles = Value::object({});
        if (manifest_type == "hls") {
            M3u8Opts o;
            o.ext = "mp4";
            o.m3u8_id = "hls";
            auto r = ctx.m3u8_formats_and_subtitles(source, video_id, o);
            formats = r.first;
            subtitles = r.second;
        } else if (manifest_type == "dash") {
            ManifestOpts o;
            o.mpd_id = "dash";
            auto r = ctx.mpd_formats_and_subtitles(source, video_id, o);
            formats = r.first;
            subtitles = r.second;
        } else {
            throw ExtractorError("Unsupported manifest type \"" + manifest_type + "\"", true);
        }
        Value info = Value::object({});
        if (auto v = jstr(*video_detail, "title")) info.set("title", Value(*v));
        if (const Value* ch = jget(*video_detail, "channel")) {
            if (auto v = jstr(*ch, "name")) info.set("channel", Value(*v));
        }
        if (const Value* imgs = jget(*video_detail, "images")) {
            Value thumbs = Value::array({});
            if (imgs->is_array()) {
                for (const Value& im : imgs->as_array()) {
                    if (auto u = jstr(im, "url")) {
                        if (auto ok = url_or_none(*u))
                            thumbs.as_array().push_back(Value::object({{"url", Value(*ok)}}));
                    }
                }
            }
            if (!thumbs.as_array().empty()) info.set("thumbnails", thumbs);
        }
        auto desc = jstr(*video_detail, "fullDescription");
        if (!desc) desc = jstr(*video_detail, "description");
        if (desc) info.set("description", Value(*desc));
        if (const Value* pe = jget(*video_detail, "parentEntity")) {
            if (auto v = jstr(*pe, "title")) info.set("series", Value(*v));
        }
        if (auto v = jint_opt(jget(*video_detail, "seasonNumber")))
            info.set("season_number", Value(static_cast<double>(*v)));
        if (auto v = jint_opt(jget(*video_detail, "episodeAiringOrder")))
            info.set("episode_number", Value(static_cast<double>(*v)));
        if (const Value* dur = jget(*video_detail, "duration")) {
            if (auto ms = fnum_opt(jget(*dur, "milliseconds")))
                info.set("duration", Value(*ms / 1000.0));
        }
        auto ts_of = [&](const char* date_key, const char* ts_key) -> std::optional<double> {
            if (auto d = jstr(*video_detail, date_key)) {
                if (auto ts = parse_iso8601(*d)) return (double)*ts;
            }
            if (const Value* t = jget(*video_detail, ts_key)) {
                if (const Value* ts = jget(*t, "timestamp")) {
                    if (auto v = jint_opt(ts)) return (double)*v;
                }
            }
            return std::nullopt;
        };
        if (auto ts = ts_of("originalPublishDate", "publishDate"))
            info.set("timestamp", Value(*ts));
        if (auto ts = ts_of("originalAirDate", "airDate"))
            info.set("release_timestamp", Value(*ts));
        info.set("id", Value(video_id));
        info.set("display_id", Value(display_id));
        Value fmts = Value::array({});
        for (auto& f : formats) fmts.as_array().push_back(f);
        info.set("formats", fmts);
        info.set("subtitles", subtitles);
        return info;
    }
};

// ---- comedycentral.py / vh1.py / nick.py: thin MTVServices subclasses ----
class ComedyCentralIE : public MtvServicesBaseIE {
public:
    std::string ie_key() const override { return "ComedyCentral"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?cc\.com/video-clips/(?P<id>[\da-z]{6}))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        return mtv_extract(url, ctx);
    }
};

class VH1IE : public MtvServicesBaseIE {
public:
    std::string ie_key() const override { return "VH1"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?vh1\.com/(?:video-clips|episodes)/(?P<id>[\da-z]{6}))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        return mtv_extract(url, ctx);
    }
};

class NickIE : public MtvServicesBaseIE {
public:
    std::string ie_key() const override { return "Nick"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?nick\.com/(?:video-clips|episodes)/(?P<id>[\da-z]{6}))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        return mtv_extract(url, ctx);
    }
};

// ---- southpark.py: thin MTVServices subclasses (no _real_extract of their own) ----
class SouthParkIE : public MtvServicesBaseIE {
public:
    std::string ie_key() const override { return "SouthPark"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?southpark(?:\.cc|studios)\.com/(?:video-clips|episodes|collections)/(?P<id>[^?#]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        return mtv_extract(url, ctx);
    }
};

class SouthParkEsIE : public MtvServicesBaseIE {
public:
    std::string ie_key() const override { return "SouthParkEs"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?southpark\.cc\.com/es/episodios/(?P<id>[^?#]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        return mtv_extract(url, ctx);
    }
};

class SouthParkDeIE : public MtvServicesBaseIE {
public:
    std::string ie_key() const override { return "SouthParkDe"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?southpark\.de/(?:en/)?(?:videoclip|collections|episodes|video-clips|folgen)/(?P<id>[^?#]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        return mtv_extract(url, ctx);
    }
};

class SouthParkLatIE : public MtvServicesBaseIE {
public:
    std::string ie_key() const override { return "SouthParkLat"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?southpark\.lat/(?:en/)?(?:video-?clips?|collections|episod(?:e|io)s)/(?P<id>[^?#]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        return mtv_extract(url, ctx);
    }
};

class SouthParkDkIE : public MtvServicesBaseIE {
public:
    std::string ie_key() const override { return "SouthParkDk"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?southparkstudios\.nu/(?:video-clips|episodes|collections)/(?P<id>[^?#]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        return mtv_extract(url, ctx);
    }
};

class SouthParkComBrIE : public MtvServicesBaseIE {
public:
    std::string ie_key() const override { return "SouthParkComBr"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?southparkstudios\.com\.br/(?:en/)?(?:video-clips|episodios|collections|episodes)/(?P<id>[^?#]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        return mtv_extract(url, ctx);
    }
};

class SouthParkCoUkIE : public MtvServicesBaseIE {
public:
    std::string ie_key() const override { return "SouthParkCoUk"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?southparkstudios\.co\.uk/(?:video-clips|collections|episodes)/(?P<id>[^?#]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        return mtv_extract(url, ctx);
    }
};


// First present string field among `keys`, or nullopt.
std::optional<std::string> first_str(const Value& obj, const std::vector<std::string>& keys) {
    for (const std::string& k : keys) {
        if (auto s = jstr(obj, k)) return s;
    }
    return std::nullopt;
}
std::vector<std::string> split_sep(const std::string& s, const std::string& sep) {
    std::vector<std::string> out;
    size_t pos = 0;
    while (true) {
        size_t n = s.find(sep, pos);
        if (n == std::string::npos) { out.push_back(s.substr(pos)); break; }
        out.push_back(s.substr(pos, n - pos));
        pos = n + sep.size();
    }
    return out;
}

// ---- odkmedia.py: OnDemandChinaEpisodeIE ----
IE_CLASS(OnDemandChinaEpisodeIE, "OnDemandChinaEpisode",
         R"(https?://(?:www\.)?ondemandchina\.com/\w+/watch/(?P<series>[\w-]+)/(?P<id>ep-(?P<ep>\d+)))")
    std::string display_id = match_id(url).value_or("");
    std::string series = rx_group_opt(ctx, {valid_url()}, url, "series", "series").value_or("");
    long long ep_num = 0;
    if (auto e = rx_group_opt(ctx, {valid_url()}, url, "episode number", "ep")) {
        try { ep_num = std::stoll(*e); } catch (...) {}
    }
    auto webpage = ctx.webpage(url, display_id).value_or("");
    static const char* kQuery =
        "query Episode($programSlug: String!, $episodeNumber: Int!) {"
        " episode(programSlug: $programSlug episodeNumber: $episodeNumber kind: \"series\" part: null) {"
        " id title titleEn titleKo titleZhHans titleZhHant synopsis synopsisEn synopsisKo"
        " synopsisZhHans synopsisZhHant videoDuration images { thumbnail } } }";
    Value payload = Value::object({
        {"operationName", Value("Episode")},
        {"query", Value(kQuery)},
        {"variables", Value::object({
            {"programSlug", Value(series)},
            {"episodeNumber", Value(static_cast<double>(ep_num))}})}});
    auto gql = download_json(ctx.fetch, "https://odc-graphql.odkmedia.io/graphql",
                             display_id, std::nullopt, true, payload.dump(),
                             {{"Content-Type", "application/json"}});
    if (!gql || !gql->is_object()) throw ExtractorError("Unable to download GraphQL JSON");
    const Value* data = jget(*gql, "data");
    const Value* episode = data ? jget(*data, "episode") : nullptr;
    if (!episode || !episode->is_object()) throw ExtractorError("Unable to extract episode info");
    std::string video_id = jstr_or_num(*episode, "id").value_or(display_id);
    auto playback = ctx.json("https://odkmedia.io/odc/api/v2/playback/" + video_id + "/",
                             display_id, true, std::nullopt, {},
                             {{"Authorization", ""}, {"service-name", "odc"}});
    std::vector<Value> formats;
    Value subtitles = Value::object({});
    if (playback && playback->is_object()) {
        const Value* sources = jget(*playback, "sources");
        if (sources && sources->is_array()) {
            for (const Value& source : sources->as_array()) {
                auto type = jstr(source, "type");
                auto src_url = jstr(source, "url");
                if (!src_url) continue;
                if (type && *type == "hls") {
                    auto [fmts, subs] = ctx.m3u8_formats_and_subtitles(*src_url, display_id);
                    formats.insert(formats.end(), fmts.begin(), fmts.end());
                    if (subs.is_object()) {
                        for (const auto& kv : subs.as_object()) subtitles.set(kv.first, kv.second);
                    }
                } else if (ctx.warn) {
                    ctx.warn("Unsupported format " + type.value_or(""));
                }
            }
        }
    }
    Value out = Value::object({});
    out.set("id", Value(video_id));
    if (const Value* d = jget(*episode, "videoDuration")) {
        if (auto dur = float_or_none(*d, 1000)) out.set("duration", Value(*dur));
    }
    std::optional<std::string> thumbnail;
    if (const Value* images = jget(*episode, "images")) thumbnail = jstr(*images, "thumbnail");
    if (!thumbnail) thumbnail = html_search_meta({"og:image", "twitter:image"}, webpage);
    if (thumbnail) out.set("thumbnail", Value(*thumbnail));
    std::optional<std::string> title = first_str(*episode, {"title", "titleEn"});
    if (!title) title = html_search_meta({"og:title", "twitter:title"}, webpage);
    if (!title) title = html_extract_title(webpage);
    if (title) out.set("title", Value(*title));
    if (auto alt = first_str(*episode, {"titleKo", "titleZhHans", "titleZhHant"}))
        out.set("alt_title", Value(*alt));
    // Python's traverse list has the 'synopisis' typo and no 'synopsis'.
    std::optional<std::string> description = first_str(
        *episode, {"synopsisEn", "synopsisKo", "synopsisZhHans", "synopsisZhHant", "synopisis"});
    if (!description)
        description = html_search_meta({"og:description", "twitter:description", "description"}, webpage);
    if (description) out.set("description", Value(*description));
    out.set("formats", Value(formats));
    out.set("subtitles", subtitles);
    if (auto kw = html_search_meta({"keywords"}, webpage)) {
        Value tags = Value::array({});
        for (const std::string& t : split_sep(*kw, ", ")) tags.as_array().push_back(Value(t));
        out.set("tags", tags);
    }
    return out;
IE_END

// ---- pokergo.py: PokerGoIE / PokerGoCollectionIE ----
// Deviation: the login gate (_real_initialize raising when no credentials
// are configured) is skipped and the API is called with an empty Bearer
// token (same shape as CuriosityStream's no-login path in group 20).
// The hardcoded _AUTH_TOKEN in the Python source is a secret and is not
// reproduced here.
const std::string kPokerGoProperty = "1dfb3940-7d53-4980-b0b0-f28b369a000d";
Value pokergo_api_data(ExtractContext& ctx, const std::string& path, const std::string& video_id) {
    auto j = ctx.json("https://api.pokergo.com/v2/properties/" + kPokerGoProperty + path,
                      video_id, true, std::nullopt, {}, {{"authorization", "Bearer "}});
    if (!j || !j->is_object()) throw ExtractorError("Unable to download PokerGo API JSON");
    const Value* data = jget(*j, "data");
    if (!data) throw ExtractorError("Unable to extract PokerGo API data");
    return *data;
}

IE_CLASS(PokerGoIE, "PokerGo",
         R"(https?://(?:www\.)?pokergo\.com/videos/(?P<id>[^&$#/?]+))")
    std::string video_id = match_id(url).value_or("");
    Value data = pokergo_api_data(ctx, "/videos/" + video_id, video_id);
    std::string v_id = jstr(data, "source").value_or("");
    Value thumbnails = Value::array({});
    if (const Value* images = jget(data, "images"); images && images->is_array()) {
        for (const Value& image : images->as_array()) {
            auto u = jstr(image, "url");
            if (!u) continue;
            Value t = Value::object({});
            t.set("url", Value(*u));
            if (auto label = jstr(image, "label")) t.set("id", Value(*label));
            if (const Value* w = jget(image, "width")) t.set("width", *w);
            if (const Value* h = jget(image, "height")) t.set("height", *h);
            thumbnails.as_array().push_back(t);
        }
    }
    const Value* series_json = nullptr;
    if (const Value* tags = jget(data, "show_tags"); tags && tags->is_array()) {
        for (const Value& t : tags->as_array()) {
            auto vid = jstr(t, "video_id");
            if (vid && *vid == video_id) { series_json = &t; break; }
        }
    }
    Value extra = Value::object({});
    extra.set("display_id", Value(video_id));
    if (auto t = jstr(data, "title")) extra.set("title", Value(*t));
    if (auto d = jstr(data, "description")) extra.set("description", Value(*d));
    if (const Value* d = jget(data, "duration")) extra.set("duration", *d);
    extra.set("thumbnails", thumbnails);
    if (series_json) {
        if (const Value* s = jget(*series_json, "season")) extra.set("season_number", *s);
        if (const Value* e = jget(*series_json, "episode_number")) extra.set("episode_number", *e);
        if (const Value* tag = jget(*series_json, "tag")) {
            if (auto name = jstr(*tag, "name")) extra.set("series", Value(*name));
        }
    }
    return url_result("https://cdn.jwplayer.com/v2/media/" + v_id, std::nullopt,
                      std::nullopt, std::nullopt, true, extra);
IE_END

IE_CLASS(PokerGoCollectionIE, "PokerGoCollection",
         R"(https?://(?:www\.)?pokergo\.com/collections/(?P<id>[^&$#/?]+))")
    std::string playlist_id = match_id(url).value_or("");
    Value data = pokergo_api_data(ctx, "/collections/" + playlist_id + "?include=entities", playlist_id);
    Value entries = Value::array({});
    if (const Value* videos = jget(data, "collection_video"); videos && videos->is_array()) {
        for (const Value& video : videos->as_array()) {
            auto vid = jstr(video, "id");
            if (!vid) continue;
            entries.as_array().push_back(
                url_result("https://www.pokergo.com/videos/" + *vid, "PokerGo", *vid));
        }
    }
    return playlist_result(entries, playlist_id);
IE_END

// ---- cbssports.py ----
IE_CLASS(CBSSportsEmbedIE, "CBSSportsEmbed",
         R"(https?://(?:(?:www\.)?cbs|embed\.247)sports\.com/player/embed.+?(?:ids%3D(?P<id>[\da-f]{8}-(?:[\da-f]{4}-){3}[\da-f]{12})|pcid%3D(?P<pcid>\d+)))")
    std::string uuid = rx_group_opt(ctx, {valid_url()}, url, "video id", "id").value_or("");
    std::string pcid = rx_group_opt(ctx, {valid_url()}, url, "pcid", "pcid").value_or("");
    std::map<std::string, std::string> query;
    std::string video_id;
    if (!uuid.empty()) { query["id"] = uuid; video_id = uuid; }
    else { query["pcid"] = pcid; video_id = pcid; }
    auto video_list = ctx.json("https://www.cbssports.com/api/content/video/", video_id,
                               true, std::nullopt, query);
    if (!video_list || !video_list->is_array() || video_list->as_array().empty())
        throw ExtractorError("Unable to extract CBS Sports video");
    const Value& video = video_list->as_array()[0];
    std::string vid = jstr_or_num(video, "id").value_or(video_id);
    std::string title = jstr(video, "title").value_or("");
    const Value* metadata = jget(video, "metaData");
    std::vector<Value> formats;
    if (metadata) {
        if (const Value* files = jget(*metadata, "files");
            files && files->is_array() && !files->as_array().empty()) {
            auto furl = jstr(files->as_array()[0], "url");
            if (furl) {
                M3u8Opts o;
                o.ext = "mp4";
                o.m3u8_id = "hls";
                o.fatal = false;
                formats = ctx.m3u8_formats(*furl, vid, o);
            }
        }
    }
    Value out = Value::object({});
    out.set("id", Value(vid));
    out.set("title", Value(title));
    out.set("formats", Value(formats));
    if (const Value* image = jget(video, "image"); image && image->is_object()) {
        if (auto path = jstr(*image, "path")) {
            Value t = Value::object({});
            t.set("url", Value(*path));
            if (const Value* w = jget(*image, "width")) {
                if (auto n = int_or_none(*w)) t.set("width", Value(static_cast<double>(*n)));
            }
            if (const Value* h = jget(*image, "height")) {
                if (auto n = int_or_none(*h)) t.set("height", Value(static_cast<double>(*n)));
            }
            if (const Value* s = jget(*image, "size")) {
                if (auto n = int_or_none(*s)) t.set("filesize", Value(static_cast<double>(*n)));
            }
            out.set("thumbnails", Value::array({t}));
        }
    }
    if (auto d = jstr(video, "description")) out.set("description", Value(*d));
    if (const Value* dc = jget(video, "dateCreated")) {
        if (const Value* ep = jget(*dc, "epoch")) {
            if (auto n = int_or_none(*ep)) out.set("timestamp", Value(static_cast<double>(*n)));
        }
    }
    if (metadata) {
        if (const Value* dur = jget(*metadata, "duration")) {
            if (auto n = int_or_none(*dur)) out.set("duration", Value(static_cast<double>(*n)));
        }
    }
    return out;
IE_END

IE_CLASS(CBSSportsIE, "CBSSports",
         R"(https?://(?:www\.)?cbssports\.com/[^/]+/video/(?P<id>[^/?#&]+))")
    std::string display_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, display_id).value_or("");
    auto iframe = rx_fatal(ctx, {R"RE(<iframe[^>]+(?:data-)?src="(https?://[^/]+/player/embed[^"]+)")RE"},
                           webpage, "embed url");
    return url_result(iframe, "CBSSportsEmbed");
IE_END

IE_CLASS(TwentyFourSevenSportsIE, "TwentyFourSevenSports",
         R"(https?://(?:www\.)?247sports\.com/Video/(?:[^/?#&]+-)?(?P<id>\d+))")
    std::string display_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, display_id).value_or("");
    auto iframe = rx_fatal(ctx, {R"RE(<iframe[^>]+(?:data-)?src="(https?://[^/]+/player/embed[^"]+)")RE"},
                           webpage, "embed url");
    return url_result(iframe, "CBSSportsEmbed");
IE_END

// ---- r7.py ----
IE_CLASS(R7IE, "R7",
         R"(https?://(?:(?:[a-zA-Z]+)\.r7\.com(?:/[^/]+)+/idmedia/|noticias\.r7\.com(?:/[^/]+)+/[^/]+-|player\.r7\.com/video/i/)(?P<id>[\da-f]{24}))")
    std::string video_id = match_id(url).value_or("");
    auto video = ctx.json("http://player-api.r7.com/video/i/" + video_id, video_id);
    if (!video || !video->is_object()) throw ExtractorError("Unable to download R7 video JSON");
    std::string title = jstr(*video, "title").value_or("");
    std::vector<Value> formats;
    if (auto hls = jstr(*video, "media_url_hls")) {
        M3u8Opts o;
        o.ext = "mp4";
        o.m3u8_id = "hls";
        o.fatal = false;
        formats = ctx.m3u8_formats(*hls, video_id, o);
    }
    if (auto media_url = jstr(*video, "media_url")) {
        Value f = Value::object({{"url", Value(*media_url)}, {"format_id", Value("http")}});
        // m3u8 format always matches the http format: copy metadata from
        // one to another when there is exactly one such format.
        const Value* single = nullptr;
        size_t with_vcodec = 0;
        for (const Value& fmt : formats) {
            auto vc = jstr(fmt, "vcodec");
            if (!vc || *vc != "none") { ++with_vcodec; single = &fmt; }
        }
        if (with_vcodec == 1 && single) {
            Value copy = single->deep_copy();
            copy.set("url", Value(*media_url));
            copy.set("format_id", Value("http"));
            copy.set("protocol", Value("http"));
            f = copy;
        }
        formats.push_back(f);
    }
    Value out = Value::object({});
    out.set("id", Value(video_id));
    out.set("title", Value(title));
    if (auto d = jstr(*video, "description")) out.set("description", Value(*d));
    if (auto t = jstr(*video, "thumb")) out.set("thumbnail", Value(*t));
    if (const Value* d = jget(*video, "media_duration")) {
        if (auto n = int_or_none(*d)) out.set("duration", Value(static_cast<double>(*n)));
    }
    if (const Value* v = jget(*video, "likes")) {
        if (auto n = int_or_none(*v)) out.set("like_count", Value(static_cast<double>(*n)));
    }
    if (const Value* v = jget(*video, "views")) {
        if (auto n = int_or_none(*v)) out.set("view_count", Value(static_cast<double>(*n)));
    }
    out.set("formats", Value(formats));
    return out;
IE_END

IE_CLASS(R7ArticleIE, "R7Article",
         R"(https?://(?:[a-zA-Z]+)\.r7\.com/(?:[^/]+/)+[^/?#&]+-(?P<id>\d+))")
    std::string display_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, display_id).value_or("");
    auto video_id = rx_fatal(ctx, {R"RE(<div[^>]+(?:id=["']player-|class=["']embed["'][^>]+id=["'])([\da-f]{24}))RE"},
                             webpage, "video id");
    return url_result("http://player.r7.com/video/i/" + video_id, "R7");
IE_END

// ---- laracasts.py ----
Value laracasts_prop_data(ExtractContext& ctx, const std::string& url, const std::string& display_id) {
    auto webpage = ctx.webpage(url, display_id).value_or("");
    auto app = get_element_html_by_id("app", webpage);
    if (!app) throw ExtractorError("Unable to extract app element");
    auto attrs = extract_attributes(*app);
    const Value* data_page = jget(attrs, "data-page");
    if (!data_page || !data_page->is_string()) throw ExtractorError("Unable to extract data-page");
    auto parsed = parse_json_ie(data_page->as_string(), display_id);
    if (!parsed || !parsed->is_object()) throw ExtractorError("Unable to parse data-page JSON");
    const Value* props = jget(*parsed, "props");
    if (!props) throw ExtractorError("Unable to extract props");
    return *props;
}

// Python raises login-required when an episode has no vimeoId; the
// playlist path filters such episodes out instead.
Value laracasts_parse_episode(ExtractContext& ctx, const Value& episode) {
    auto vimeo_id = jstr(episode, "vimeoId");
    if (!vimeo_id || vimeo_id->empty())
        throw ExtractorError("This video is only available for subscribers.", true);
    std::string smuggled = smuggle_url("https://player.vimeo.com/video/" + *vimeo_id,
                                       Value::object({{"referer", Value("https://laracasts.com/")}}));
    Value extra = Value::object({});
    if (const Value* id = jget(episode, "id")) {
        if (auto n = int_or_none(*id)) extra.set("id", Value(std::to_string(*n)));
    }
    if (auto path = jstr(episode, "path")) {
        if (auto joined = urljoin("https://laracasts.com", *path))
            extra.set("webpage_url", Value(*joined));
    }
    if (auto t = jstr(episode, "title")) {
        if (auto c = clean_html(*t)) extra.set("title", Value(*c));
    }
    if (const Value* c = jget(episode, "chapter")) {
        if (auto n = int_or_none(*c)) extra.set("season_number", Value(static_cast<double>(*n)));
    }
    if (const Value* p = jget(episode, "position")) {
        if (auto n = int_or_none(*p)) extra.set("episode_number", Value(static_cast<double>(*n)));
    }
    if (auto b = jstr(episode, "body")) {
        if (auto c = clean_html(*b)) extra.set("description", Value(*c));
    }
    if (auto th = jstr(episode, "largeThumbnail")) extra.set("thumbnail", Value(*th));
    if (const Value* l = jget(episode, "length")) {
        if (auto n = int_or_none(*l)) extra.set("duration", Value(static_cast<double>(*n)));
    }
    if (const Value* ds = jget(episode, "dateSegments")) {
        if (auto pub = jstr(*ds, "published")) {
            if (auto d = unified_strdate(*pub)) extra.set("upload_date", Value(*d));
        }
    }
    return url_result(smuggled, "Vimeo", std::nullopt, std::nullopt, true, extra);
}

IE_CLASS(LaracastsIE, "Laracasts",
         R"(https?://(?:www\.)?laracasts\.com/series/(?P<id>[\w-]+/episodes/\d+)/?(?:[?#]|$))")
    std::string display_id = match_id(url).value_or("");
    Value props = laracasts_prop_data(ctx, url, display_id);
    const Value* lesson = jget(props, "lesson");
    if (!lesson) throw ExtractorError("Unable to extract lesson");
    return laracasts_parse_episode(ctx, *lesson);
IE_END

IE_CLASS(LaracastsPlaylistIE, "LaracastsPlaylist",
         R"(https?://(?:www\.)?laracasts\.com/series/(?P<id>[\w-]+)/?(?:[?#]|$))")
    std::string display_id = match_id(url).value_or("");
    Value props = laracasts_prop_data(ctx, url, display_id);
    const Value* series = jget(props, "series");
    if (!series) throw ExtractorError("Unable to extract series");
    Value entries = Value::array({});
    if (const Value* chapters = jget(*series, "chapters"); chapters && chapters->is_array()) {
        for (const Value& chapter : chapters->as_array()) {
            const Value* episodes = jget(chapter, "episodes");
            if (!episodes || !episodes->is_array()) continue;
            for (const Value& episode : episodes->as_array()) {
                auto vimeo_id = jstr(episode, "vimeoId");
                if (!vimeo_id || vimeo_id->empty()) continue;
                entries.as_array().push_back(laracasts_parse_episode(ctx, episode));
            }
        }
    }
    std::string playlist_id;
    if (const Value* id = jget(*series, "id")) {
        if (auto n = int_or_none(*id)) playlist_id = std::to_string(*n);
    }
    std::optional<std::string> title = jstr(*series, "title");
    std::optional<std::string> description;
    if (auto b = jstr(*series, "body")) description = clean_html(*b);
    Value extra = Value::object({});
    extra.set("display_id", Value(display_id));
    std::optional<std::string> thumbnail = first_str(*series, {"large_thumbnail", "thumbnail"});
    if (thumbnail) extra.set("thumbnail", Value(*thumbnail));
    if (const Value* rt = jget(*series, "runTime")) {
        if (auto d = parse_duration(*rt)) extra.set("duration", Value(*d));
    }
    if (const Value* tax = jget(*series, "taxonomy")) {
        if (auto name = jstr(*tax, "name")) extra.set("categories", Value::array({Value(*name)}));
    }
    if (const Value* topics = jget(*series, "topics"); topics && topics->is_array()) {
        Value tags = Value::array({});
        for (const Value& topic : topics->as_array()) {
            if (auto name = jstr(topic, "name")) tags.as_array().push_back(Value(*name));
        }
        extra.set("tags", tags);
    }
    if (auto lu = jstr(*series, "lastUpdated")) {
        if (auto d = unified_strdate(*lu)) extra.set("modified_date", Value(*d));
    }
    return playlist_result(entries, playlist_id, title, description, false, extra);
IE_END

// ---- joj.py ----
IE_CLASS(JojIE, "Joj",
         R"((?:joj:|https?://media\.joj\.sk/embed/)(?P<id>[^/?#^]+))")
    std::string video_id = match_id(url).value_or("");
    auto webpage = ctx.webpage("https://media.joj.sk/embed/" + video_id, video_id).value_or("");
    std::optional<std::string> title;
    auto title_val = search_json(R"(videoTitle\s*:)", webpage, "title", video_id,
                                 "", R"(["'].+["'])", false, std::nullopt, nullptr, ctx.warn);
    if (title_val.is_string()) title = title_val.as_string();
    if (!title) title = html_extract_title(webpage);
    if (!title) title = og_search_title(webpage);
    auto bitrates_str = rx_group_opt(ctx, {R"((?s)(?:src|bitrates)\s*=\s*({.+?});)"},
                                     webpage, "bitrates", "1");
    std::vector<Value> formats;
    auto bitrates = parse_json_ie(bitrates_str.value_or("{}"), video_id,
                                  [](const std::string& s) { return js_to_json(s); }, false);
    if (bitrates && bitrates->is_object()) {
        const Value* mp4s = jget(*bitrates, "mp4");
        if (mp4s && mp4s->is_array()) {
            for (const Value& format_url : mp4s->as_array()) {
                if (!format_url.is_string()) continue;
                std::string u = format_url.as_string();
                std::optional<std::string> height =
                    rx_group_opt(ctx, {R"((\d+)[pP]|(pal)\.)"}, u, "height", "1");
                if (!height) height = rx_group_opt(ctx, {R"((\d+)[pP]|(pal)\.)"}, u, "height", "2");
                long long height_num = 0;
                if (height) {
                    if (*height == "pal") height_num = 576;
                    else if (auto n = int_or_none(Value(*height))) height_num = *n;
                }
                Value f = Value::object({});
                f.set("url", Value(u));
                f.set("format_id", Value(height ? *height == "pal" ? "576p" : *height + "p" : ""));
                if (height_num) f.set("height", Value(static_cast<double>(height_num)));
                formats.push_back(f);
            }
        }
    }
    if (formats.empty()) {
        auto xml = ctx.xml("https://media.joj.sk/services/Video.php?clip=" + video_id, video_id);
        if (xml) {
            for (const auto& m : findall_regex(R"RE(<file\b[^>]*>)RE", *xml)) {
                if (m.empty()) continue;
                auto attrs = extract_attributes(m[0]);
                auto path = jstr(attrs, "path");
                if (!path) continue;
                std::string p = *path;
                if (size_t pos = p.find("dat/"); pos != std::string::npos) p.erase(pos, 4);
                std::optional<std::string> format_id = jstr(attrs, "id");
                if (!format_id) format_id = jstr(attrs, "label");
                Value f = Value::object({});
                f.set("url", Value("http://n16.joj.sk/storage/" + p));
                if (format_id) f.set("format_id", Value(*format_id));
                std::string hay = format_id.value_or("") + " " + p;
                if (auto h = rx_group_opt(ctx, {R"((\d+)[pP])"}, hay, "height", "1")) {
                    if (auto n = int_or_none(Value(*h))) f.set("height", Value(static_cast<double>(*n)));
                }
                formats.push_back(f);
            }
        }
    }
    Value out = Value::object({});
    out.set("id", Value(video_id));
    if (title) out.set("title", Value(*title));
    if (auto th = og_search_thumbnail(webpage)) out.set("thumbnail", Value(*th));
    if (auto d = rx_group_opt(ctx, {R"(videoDuration\s*:\s*(\d+))"}, webpage, "duration", "1")) {
        if (auto n = int_or_none(Value(*d))) out.set("duration", Value(static_cast<double>(*n)));
    }
    out.set("formats", Value(formats));
    return out;
IE_END

// ---- nosnl.py ----
IE_CLASS(NOSNLArticleIE, "NOSNLArticle",
         R"(https?://nos\.nl/(?P<type>video|(?:\w+/)?\w+)/?\d+-(?P<display_id>[\w-]+))")
    std::string display_id = match_id(url).value_or("");
    bool is_video = url.find("nos.nl/video/") != std::string::npos;
    auto webpage = ctx.webpage(url, display_id).value_or("");
    auto nextjs = search_nextjs_data(webpage, display_id);
    const Value* data = nullptr;
    if (const Value* props = jget(nextjs, "props")) {
        if (const Value* page_props = jget(*props, "pageProps")) data = jget(*page_props, "data");
    }
    if (!data || !data->is_object()) throw ExtractorError("Unable to extract NOSNL data");
    Value entries = Value::array({});
    const Value* items = nullptr;
    Value single_video;
    if (is_video) {
        if (const Value* v = jget(*data, "video")) {
            single_video = Value::array({*v});
            items = &single_video;
        }
    } else {
        items = jget(*data, "items");
    }
    if (items && items->is_array()) {
        for (const Value& item : items->as_array()) {
            auto type = jstr(item, "type");
            if (type && *type == "video") {
                std::vector<Value> formats;
                Value subtitles = Value::object({});
                if (const Value* source = jget(item, "source")) {
                    if (auto src_url = jstr(*source, "url")) {
                        M3u8Opts o;
                        o.ext = "mp4";
                        auto [fmts, subs] = ctx.m3u8_formats_and_subtitles(*src_url, display_id, o);
                        formats = fmts;
                        subtitles = subs;
                    }
                }
                Value e = Value::object({});
                if (const Value* id = jget(item, "id")) {
                    if (auto n = int_or_none(*id)) e.set("id", Value(std::to_string(*n)));
                }
                if (auto t = jstr(item, "title")) e.set("title", Value(*t));
                if (auto d = jstr(item, "description")) e.set("description", Value(*d));
                e.set("formats", Value(formats));
                e.set("subtitles", subtitles);
                if (const Value* dur = jget(item, "duration")) {
                    if (auto d = parse_duration(*dur)) e.set("duration", Value(*d));
                }
                if (const Value* ratios = jget(item, "imagesByRatio");
                    ratios && ratios->is_array() && !ratios->as_array().empty()) {
                    const Value& first_ratio = ratios->as_array()[0];
                    if (first_ratio.is_array()) {
                        Value thumbs = Value::array({});
                        for (const Value& image : first_ratio.as_array()) {
                            Value t = Value::object({});
                            if (auto u = jstr(image, "url")) t.set("url", Value(*u));
                            if (const Value* w = jget(image, "width")) t.set("width", *w);
                            if (const Value* h = jget(image, "height")) t.set("height", *h);
                            thumbs.as_array().push_back(t);
                        }
                        e.set("thumbnails", thumbs);
                    }
                }
                entries.as_array().push_back(e);
            } else if (type && *type == "audio") {
                Value e = Value::object({});
                if (const Value* id = jget(item, "id")) {
                    if (auto n = int_or_none(*id)) e.set("id", Value(std::to_string(*n)));
                }
                if (auto t = jstr(item, "title")) e.set("title", Value(*t));
                if (const Value* media = jget(item, "media")) {
                    if (auto src = jstr(*media, "src")) e.set("url", Value(*src));
                }
                e.set("ext", Value("mp3"));
                entries.as_array().push_back(e);
            }
        }
    }
    std::string playlist_id;
    if (const Value* id = jget(*data, "id")) {
        if (auto n = int_or_none(*id)) playlist_id = std::to_string(*n);
    }
    std::optional<std::string> title = jstr(*data, "title");
    if (!title) title = html_search_meta({"title", "og:title", "twitter:title"}, webpage);
    std::optional<std::string> description = jstr(*data, "description");
    if (!description)
        description = html_search_meta({"description", "twitter:description", "og:description"}, webpage);
    Value extra = Value::object({});
    if (const Value* kw = jget(*data, "keywords")) extra.set("tags", *kw);
    if (auto m = jstr(*data, "modifiedAt")) {
        if (auto ts = parse_iso8601(*m)) extra.set("modified_timestamp", Value(static_cast<double>(*ts)));
    }
    std::optional<std::string> thumbnail = jstr(*data, "shareImageSrc");
    if (!thumbnail) thumbnail = html_search_meta({"og:image", "twitter:image"}, webpage);
    if (thumbnail) extra.set("thumbnail", Value(*thumbnail));
    if (auto p = jstr(*data, "publishedAt")) {
        if (auto ts = parse_iso8601(*p)) extra.set("timestamp", Value(static_cast<double>(*ts)));
    }
    if (const Value* cats = jget(*data, "categories"); cats && cats->is_array()) {
        Value labels = Value::array({});
        for (const Value& cat : cats->as_array()) {
            if (auto label = jstr(cat, "label")) labels.as_array().push_back(Value(*label));
        }
        extra.set("categories", labels);
    }
    return playlist_result(entries, playlist_id, title, description, false, extra);
IE_END

// ---- skynewsarabia.py ----
std::string sna_image_url(const std::string& tmpl) {
    std::string out = tmpl;
    auto replace_all = [](std::string& s, const std::string& from, const std::string& to) {
        size_t pos = 0;
        while ((pos = s.find(from, pos)) != std::string::npos) { s.replace(pos, from.size(), to); pos += to.size(); }
    };
    replace_all(out, "{width}", "1600");
    replace_all(out, "{height}", "1200");
    return "http://www.skynewsarabia.com/web/images" + out;
}
Value sna_extract_video_info(ExtractContext& ctx, const Value& video_data) {
    std::string video_id;
    if (const Value* id = jget(video_data, "id")) {
        if (auto n = int_or_none(*id)) video_id = std::to_string(*n);
    }
    std::string media_id;
    if (const Value* urls = jget(video_data, "videoUrl");
        urls && urls->is_array() && !urls->as_array().empty()) {
        if (auto u = jstr(urls->as_array()[0], "url"))
            media_id = rx_fatal(ctx, {R"(/media/[^/]+/([a-z0-9]{32}))"}, *u, "limelight media id");
    }
    Value extra = Value::object({});
    extra.set("id", Value(video_id));
    if (auto t = jstr(video_data, "headline")) extra.set("title", Value(*t));
    if (auto d = jstr(video_data, "summary")) extra.set("description", Value(*d));
    if (const Value* asset = jget(video_data, "mediaAsset")) {
        if (auto img = jstr(*asset, "imageUrl")) extra.set("thumbnail", Value(sna_image_url(*img)));
    }
    if (auto d = jstr(video_data, "date")) {
        if (auto ts = parse_iso8601(*d)) extra.set("timestamp", Value(static_cast<double>(*ts)));
    }
    if (const Value* rt = jget(video_data, "runTime")) {
        if (auto dur = parse_duration(*rt)) extra.set("duration", Value(*dur));
    }
    if (const Value* tags = jget(video_data, "tags")) extra.set("tags", *tags);
    std::optional<std::string> topic = jstr(video_data, "topicTitle");
    extra.set("categories", topic ? Value::array({Value(*topic)}) : Value::array({}));
    extra.set("webpage_url", Value("http://www.skynewsarabia.com/web/video/" + video_id));
    return url_result("limelight:media:" + media_id, "LimelightMedia", video_id,
                      std::nullopt, true, extra);
}

IE_CLASS(SkyNewsArabiaIE, "SkyNewsArabia",
         R"(https?://(?:www\.)?skynewsarabia\.com/web/video/(?P<id>[0-9]+))")
    std::string video_id = match_id(url).value_or("");
    auto video_data = ctx.json("http://api.skynewsarabia.com/web/rest/v2/video/" + video_id + ".json", video_id);
    if (!video_data || !video_data->is_object()) throw ExtractorError("Unable to download SkyNewsArabia JSON");
    return sna_extract_video_info(ctx, *video_data);
IE_END

IE_CLASS(SkyNewsArabiaArticleIE, "SkyNewsArabiaArticle",
         R"(https?://(?:www\.)?skynewsarabia\.com/web/article/(?P<id>[0-9]+))")
    std::string article_id = match_id(url).value_or("");
    auto article_data = ctx.json("http://api.skynewsarabia.com/web/rest/v2/article/" + article_id + ".json", article_id);
    if (!article_data || !article_data->is_object()) throw ExtractorError("Unable to download SkyNewsArabia article JSON");
    const Value* media_asset = jget(*article_data, "mediaAsset");
    if (media_asset && media_asset->is_object()) {
        auto type = jstr(*media_asset, "type");
        if (type && *type == "VIDEO") {
            std::string media_id;
            if (const Value* urls = jget(*media_asset, "videoUrl");
                urls && urls->is_array() && !urls->as_array().empty()) {
                if (auto u = jstr(urls->as_array()[0], "url"))
                    media_id = rx_fatal(ctx, {R"(/media/[^/]+/([a-z0-9]{32}))"}, *u, "limelight media id");
            }
            Value extra = Value::object({});
            extra.set("id", Value(article_id));
            if (auto t = jstr(*article_data, "headline")) extra.set("title", Value(*t));
            if (auto d = jstr(*article_data, "summary")) extra.set("description", Value(*d));
            if (auto img = jstr(*media_asset, "imageUrl")) extra.set("thumbnail", Value(sna_image_url(*img)));
            if (auto d = jstr(*article_data, "date")) {
                if (auto ts = parse_iso8601(*d)) extra.set("timestamp", Value(static_cast<double>(*ts)));
            }
            if (const Value* tags = jget(*article_data, "tags")) extra.set("tags", *tags);
            std::optional<std::string> topic = jstr(*article_data, "topicTitle");
            extra.set("categories", topic ? Value::array({Value(*topic)}) : Value::array({}));
            extra.set("webpage_url", Value(url));
            return url_result("limelight:media:" + media_id, "LimelightMedia", article_id,
                              std::nullopt, true, extra);
        }
    }
    Value entries = Value::array({});
    if (const Value* items = jget(*article_data, "inlineItems"); items && items->is_array()) {
        for (const Value& item : items->as_array()) {
            auto type = jstr(item, "type");
            if (type && *type == "VIDEO") entries.as_array().push_back(sna_extract_video_info(ctx, item));
        }
    }
    std::optional<std::string> title = jstr(*article_data, "headline");
    std::optional<std::string> description = jstr(*article_data, "summary");
    return playlist_result(entries, article_id, title, description);
IE_END

// ---- epicon.py ----
// Deviation: upstream calls _parse_json(_download_json(...)) here, but
// _download_json already returns a dict, so this yt-dlp version raises
// TypeError on every Epicon video. The C++ port implements the intended
// behavior (use the downloaded JSON as-is).
IE_CLASS(EpiconIE, "Epicon",
         R"(https?://(?:www\.)?epicon\.in/(?:documentaries|movies|tv-shows/[^/?#]+/[^/?#]+)/(?P<id>[^/?#]+))")
    std::string video_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, video_id).value_or("");
    auto cid = rx_fatal(ctx, {R"(class="mylist-icon iconclick" id="(\d+))"}, webpage, "cid");
    auto data_json = download_json(ctx.fetch, "https://www.epicon.in/ajaxplayer/", video_id,
                                   std::nullopt, true, "cid=" + cid + "&action=st&type=video",
                                   {{"content-type", "application/x-www-form-urlencoded; charset=UTF-8"}});
    if (!data_json || !data_json->is_object()) throw ExtractorError("Unable to download Epicon JSON");
    const Value* success = jget(*data_json, "success");
    if (!success || !success->is_bool() || !success->as_bool()) {
        throw ExtractorError(jstr(*data_json, "message").value_or("Epicon error"), true);
    }
    std::string title = rx_fatal(ctx, {R"(setplaytitle="([^"]+))"}, webpage, "title");
    std::string video_url;
    if (const Value* u = jget(*data_json, "url")) video_url = jstr(*u, "video_url").value_or("");
    auto formats = ctx.m3u8_formats(video_url, video_id);
    Value subtitles = Value::object({});
    if (const Value* subs = jget(*data_json, "subtitles"); subs && subs->is_array()) {
        for (const Value& sub : subs->as_array()) {
            auto file = jstr(sub, "file");
            if (!file) continue;
            std::string lang = jstr(sub, "lang").value_or("English");
            std::string surl = proto_relative_url(*file, "https:");
            Value entry = Value::object({{"url", Value(surl)}});
            Value* existing = subtitles.find(lang);
            if (existing) existing->as_array().push_back(entry);
            else subtitles.set(lang, Value::array({entry}));
        }
    }
    Value out = Value::object({});
    out.set("id", Value(video_id));
    out.set("formats", Value(formats));
    out.set("title", Value(title));
    if (auto d = og_search_description(webpage)) out.set("description", Value(*d));
    if (auto t = og_search_thumbnail(webpage)) out.set("thumbnail", Value(*t));
    out.set("subtitles", subtitles);
    return out;
IE_END

IE_CLASS(EpiconSeriesIE, "EpiconSeries",
         R"(https?://(?:www\.)?epicon\.in/tv-shows/(?P<id>[^/?#]+))")
    std::string playlist_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, playlist_id).value_or("");
    Value entries = Value::array({});
    std::string pat = "ct-tray-url=\"(tv-shows/" + playlist_id + "/[^\"]+)";
    for (const auto& m : findall_regex(pat, webpage)) {
        if (m.size() < 2) continue;
        entries.as_array().push_back(url_result("https://www.epicon.in/" + m[1], "Epicon"));
    }
    return playlist_result(entries, playlist_id);
IE_END

// ---- noice.py ----
IE_CLASS(NoicePodcastIE, "NoicePodcast",
         R"(https?://open\.noice\.id/content/(?P<id>[a-fA-F0-9-]+))")
    std::string display_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, display_id).value_or("");
    auto nextjs = search_nextjs_data(webpage, display_id);
    const Value* content = nullptr;
    if (const Value* props = jget(nextjs, "props")) {
        if (const Value* pp = jget(*props, "pageProps")) content = jget(*pp, "contentDetails");
    }
    if (!content || !content->is_object()) throw ExtractorError("Unable to extract Noice content");
    std::vector<std::string> media_urls;
    auto collect_urls = [&](const std::string& key) {
        const Value* v = jget(*content, key);
        if (!v) return;
        if (v->is_string()) media_urls.push_back(v->as_string());
        else if (v->is_array()) {
            for (const Value& u : v->as_array()) {
                if (u.is_string()) media_urls.push_back(u.as_string());
            }
        }
    };
    collect_urls("rawContentUrl");
    if (media_urls.empty()) collect_urls("url");
    std::vector<Value> formats;
    Value subtitles = Value::object({});
    for (const std::string& media_url : media_urls) {
        auto ext = determine_ext(media_url);
        if (ext && *ext == "m3u8") {
            auto [fmts, subs] = ctx.m3u8_formats_and_subtitles(media_url, display_id);
            formats.insert(formats.end(), fmts.begin(), fmts.end());
            if (subs.is_object()) {
                for (const auto& kv : subs.as_object()) subtitles.set(kv.first, kv.second);
            }
        } else {
            formats.push_back(Value::object({{"url", Value(media_url)}, {"ext", Value("mp3")},
                                             {"vcodec", Value("none")}, {"acodec", Value("mp3")}}));
        }
    }
    Value out = Value::object({});
    std::optional<std::string> id = jstr(*content, "id");
    out.set("id", Value(id.value_or(display_id)));
    std::optional<std::string> title = jstr(*content, "title");
    if (!title) title = html_search_meta({"og:title"}, webpage);
    if (title) out.set("title", Value(*title));
    out.set("formats", Value(formats));
    out.set("subtitles", subtitles);
    std::optional<std::string> description = jstr(*content, "description");
    if (!description) {
        if (auto h = jstr(*content, "htmlDescription")) description = clean_html(*h);
    }
    if (!description)
        description = html_search_meta({"description", "og:description"}, webpage);
    if (description) out.set("description", Value(*description));
    std::optional<std::string> thumbnail = jstr(*content, "image");
    if (!thumbnail) thumbnail = html_search_meta({"og:image"}, webpage);
    if (thumbnail) out.set("thumbnail", Value(*thumbnail));
    if (auto c = jstr(*content, "createdAt")) {
        if (auto ts = parse_iso8601(*c)) out.set("timestamp", Value(static_cast<double>(*ts)));
    }
    if (auto p = jstr(*content, "publishedAt")) {
        if (auto ts = parse_iso8601(*p)) out.set("release_timestamp", Value(static_cast<double>(*ts)));
    }
    std::optional<std::string> updated = jstr(*content, "updatedAt");
    if (!updated) updated = html_search_meta({"og:updated_time"}, webpage);
    if (updated) {
        if (auto ts = parse_iso8601(*updated)) out.set("modified_timestamp", Value(static_cast<double>(*ts)));
    }
    if (const Value* d = jget(*content, "duration")) {
        if (auto n = int_or_none(*d)) out.set("duration", Value(static_cast<double>(*n)));
    }
    if (const Value* genres = jget(*content, "genres"); genres && genres->is_array()) {
        Value cats = Value::array({});
        for (const Value& g : genres->as_array()) {
            if (auto name = jstr(g, "name")) cats.as_array().push_back(Value(*name));
        }
        out.set("categories", cats);
    }
    if (auto s = jstr(*content, "seasonName")) out.set("season", Value(*s));
    if (const Value* sn = jget(*content, "seasonNumber")) {
        if (auto n = int_or_none(*sn)) out.set("season_number", Value(static_cast<double>(*n)));
    }
    if (const Value* catalog = jget(*content, "catalog")) {
        if (auto t = jstr(*catalog, "title")) out.set("channel", Value(*t));
    }
    std::optional<std::string> channel_id;
    if (const Value* catalog = jget(*content, "catalog")) channel_id = jstr(*catalog, "id");
    if (!channel_id) channel_id = jstr(*content, "catalogId");
    if (channel_id) out.set("channel_id", Value(*channel_id));
    if (const Value* meta = jget(*content, "meta")) {
        if (const Value* agg = jget(*meta, "aggregations")) {
            auto set_count = [&](const char* key, const char* out_key) {
                if (const Value* v = jget(*agg, key)) {
                    if (auto n = int_or_none(*v)) out.set(out_key, Value(static_cast<double>(*n)));
                }
            };
            set_count("likes", "like_count");
            set_count("dislikes", "dislike_count");
            set_count("comments", "comment_count");
            set_count("followers", "channel_follower_count");
        }
    }
    return out;
IE_END

// ---- fptplay.py ----
std::string md5_hex(const std::string& s) {
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int len = 0;
    EVP_Digest(s.data(), s.size(), digest, &len, EVP_md5(), nullptr);
    static const char* hex = "0123456789abcdef";
    std::string out;
    for (unsigned int i = 0; i < len; ++i) {
        out += hex[digest[i] >> 4];
        out += hex[digest[i] & 15];
    }
    return out;
}
// Fptplay's custom base64-ish encoding of the MD5 bytes (no padding).
std::string fpt_convert(const std::vector<int>& e) {
    static const char* r = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string t;
    int n = 0;
    int i[3] = {0, 0, 0};
    int a[4] = {0, 0, 0, 0};
    size_t c = 0;
    for (size_t k = e.size(); k > 0; --k) {
        if (n <= 3) i[n] = e[c];
        ++n;
        ++c;
        if (n == 3) {
            a[0] = (252 & i[0]) >> 2;
            a[1] = ((3 & i[0]) << 4) + ((240 & i[1]) >> 4);
            a[2] = ((15 & i[1]) << 2) + ((192 & i[2]) >> 6);
            a[3] = (63 & i[2]);
            for (int v = 0; v < 4; ++v) t += r[a[v]];
            n = 0;
        }
    }
    if (n) {
        for (int o = n; o < 3; ++o) i[o] = 0;
        for (int o = 0; o < n + 1; ++o) {
            a[0] = (252 & i[0]) >> 2;
            a[1] = ((3 & i[0]) << 4) + ((240 & i[1]) >> 4);
            a[2] = ((15 & i[1]) << 2) + ((192 & i[2]) >> 6);
            a[3] = (63 & i[2]);
            t += r[a[o]];
        }
    }
    return t;
}
std::string fpt_api_url(const std::string& video_id, long long episode) {
    std::string path = "/api/v6.2_w/stream/vod/" + video_id + "/" + std::to_string(episode) + "/auto_vip";
    long long timestamp = static_cast<long long>(std::time(nullptr)) + 10800;
    std::string t = md5_hex("WEBv6Dkdsad90dasdjlALDDDS" + std::to_string(timestamp) + path);
    for (auto& c : t) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    std::vector<int> n;
    for (size_t o = 0; o < t.size() / 2; ++o) {
        n.push_back(std::stoi(t.substr(2 * o, 2), nullptr, 16));
    }
    std::string st_token = t.substr(24) + "_WEB" + fpt_convert(n);
    std::string query = url_encode(std::vector<std::pair<std::string, std::vector<std::string>>>{
        {"st", {st_token}}, {"e", {std::to_string(timestamp)}}});
    return "https://api.fptplay.net" + path + "?" + query;
}

IE_CLASS(FptplayIE, "Fptplay",
         R"(https?://fptplay\.vn/xem-video/[^/]+\-(?P<id>\w+)(?:/tap-(?P<episode>\d+)?/?(?:[?#]|$)|))")
    std::string video_id = match_id(url).value_or("");
    auto slug_episode = rx_group_opt(ctx, {valid_url()}, url, "episode", "episode");
    auto webpage = ctx.webpage(url, video_id, false).value_or("");
    auto h4 = rx_group_opt(ctx, {R"((?s)<h4\s+class="mb-1 text-2xl text-white"[^>]*>(.+)</h4>)"},
                           webpage, "title", "1");
    std::optional<std::string> real_episode;
    if (!h4) {
        real_episode = slug_episode;
    } else {
        real_episode = rx_group_opt(ctx, {R"RE(<p.+title="([^">]+)"\s+class="epi-title active")RE"},
                                    webpage, "episode", "1");
    }
    std::optional<std::string> title;
    if (h4) title = strip_or_none(Value(*h4));
    if (!title) title = html_search_meta({"og:title", "twitter:title"}, webpage);
    long long episode = 0;
    if (slug_episode) {
        try { episode = std::stoll(*slug_episode) - 1; } catch (...) {}
    }
    auto info = ctx.json(fpt_api_url(video_id, episode), video_id);
    if (!info || !info->is_object()) throw ExtractorError("Unable to download Fptplay JSON");
    std::string m3u8_url;
    if (const Value* data = jget(*info, "data")) m3u8_url = jstr(*data, "url").value_or("");
    M3u8Opts o;
    o.ext = "mp4";
    auto [formats, subtitles] = ctx.m3u8_formats_and_subtitles(m3u8_url, video_id, o);
    std::optional<std::string> description;
    if (auto d = rx_group_opt(ctx, {R"(<p\s+class="overflow-hidden"[^>]*>(.+)</p>)"},
                              webpage, "description", "1")) {
        description = clean_html(*d);
    }
    if (!description)
        description = html_search_meta({"og:description", "twitter:description"}, webpage);
    Value out = Value::object({});
    out.set("id", Value(video_id));
    out.set("title", Value(join_nonempty({title, real_episode}, " - ")));
    if (description) out.set("description", Value(*description));
    out.set("formats", Value(formats));
    out.set("subtitles", subtitles);
    return out;
IE_END

// ---- litv.py ----
// Deviation: there is no cookie jar, so PUID is always a fresh random
// uuid and the 'get-urls-no-auth' endpoint is used (Python falls back
// to the same endpoint when no PUID cookie is present).
std::string uuid4_str() {
    static std::random_device rd;
    static std::mt19937_64 gen(rd());
    std::uniform_int_distribution<unsigned long long> dist;
    unsigned long long hi = dist(gen), lo = dist(gen);
    char buf[40];
    std::snprintf(buf, sizeof buf, "%08llx-%04llx-4%03llx-%04llx-%012llx",
                  hi >> 32, (hi >> 16) & 0xffff, hi & 0xfff,
                  0x8000 | (lo >> 48 & 0x3fff), lo & 0xffffffffffffULL);
    return buf;
}

IE_CLASS(LiTVIE, "LiTV",
         R"(https?://(?:www\.)?litv\.tv/(?:[^/?#]+/watch/|vod/[^/?#]+/content\.do\?content_id=)(?P<id>[\w-]+))")
    auto [clean_url, smuggled] = unsmuggle_url(url, Value::object({}));
    std::string video_id = match_id(clean_url).value_or("");
    auto webpage = ctx.webpage(clean_url, video_id).value_or("");
    auto nextjs = search_nextjs_data(webpage, video_id);
    const Value* page_props = nullptr;
    if (const Value* props = jget(nextjs, "props")) page_props = jget(*props, "pageProps");
    if (!page_props || !page_props->is_object()) throw ExtractorError("Unable to extract LiTV data");
    Value program_info = Value::object({});
    if (const Value* pi = jget(*page_props, "programInformation")) program_info = *pi;
    const Value* playlist_data = jget(*page_props, "seriesTree");
    std::optional<std::string> series_id = jstr(program_info, "series_id");
    Value smuggled_data = smuggled ? *smuggled : Value();
    if (playlist_data && playlist_data->is_object() &&
        yes_playlist(ctx.params, series_id, video_id, smuggled_data)) {
        std::string content_type = jstr(program_info, "content_type").value_or("");
        Value entries = Value::array({});
        if (const Value* seasons = jget(*playlist_data, "seasons"); seasons && seasons->is_array()) {
            for (const Value& season : seasons->as_array()) {
                const Value* episodes = jget(season, "episodes");
                if (!episodes || !episodes->is_array()) continue;
                for (const Value& episode : episodes->as_array()) {
                    auto cid = jstr(episode, "content_id");
                    if (!cid) continue;
                    std::string ep_url = "https://www.litv.tv/" + content_type + "/watch/" + *cid;
                    std::string smuggled_url = smuggle_url(
                        ep_url, Value::object({{"force_noplaylist", Value(true)}}));
                    entries.as_array().push_back(url_result(smuggled_url));
                }
            }
        }
        std::optional<std::string> pid = jstr(*playlist_data, "content_id");
        std::optional<std::string> ptitle = jstr(*playlist_data, "title");
        return playlist_result(entries, pid, ptitle);
    }
    std::optional<std::string> asset_id;
    std::string media_type;
    if (const Value* assets = jget(program_info, "assets");
        assets && assets->is_array() && !assets->as_array().empty()) {
        asset_id = jstr(assets->as_array()[0], "asset_id");
        media_type = "vod";
    }
    if (!asset_id) {
        asset_id = jstr(program_info, "content_id");
        media_type = jstr(program_info, "content_type").value_or("");
    }
    std::string puid = uuid4_str();
    Value payload = Value::object({{"AssetId", Value(asset_id.value_or(""))},
                                   {"MediaType", Value(media_type)},
                                   {"puid", Value(puid)}});
    auto video_data = download_json(ctx.fetch, "https://www.litv.tv/api/get-urls-no-auth",
                                    video_id, std::nullopt, true, payload.dump(),
                                    {{"Content-Type", "application/json"}});
    if (!video_data || !video_data->is_object()) throw ExtractorError("Unable to download LiTV JSON");
    if (const Value* error = jget(*video_data, "error"); error && error->is_object()) {
        std::optional<std::string> error_msg = jstr(*error, "message");
        if (error_msg && error_msg->find("OutsideRegionError") != std::string::npos) {
            throw GeoRestrictedError("This video is available in Taiwan only", {"TW"});
        } else if (error_msg) {
            throw ExtractorError("LiTV said: " + *error_msg, true);
        }
        throw ExtractorError("Unexpected error from LiTV");
    }
    std::string asset_url;
    if (const Value* result = jget(*video_data, "result")) {
        if (const Value* urls = jget(*result, "AssetURLs");
            urls && urls->is_array() && !urls->as_array().empty())
            asset_url = urls->as_array()[0].is_string() ? urls->as_array()[0].as_string() : "";
    }
    M3u8Opts o;
    o.ext = "mp4";
    o.m3u8_id = "hls";
    auto formats = ctx.m3u8_formats(asset_url, video_id, o);
    for (Value& f : formats) {
        // LiTV HLS segments don't like compression.
        Value headers = Value::object({{"Accept-Encoding", Value("identity")}});
        f.set("http_headers", headers);
    }
    Value out = Value::object({});
    out.set("id", Value(video_id));
    out.set("formats", Value(formats));
    std::optional<std::string> title = jstr(program_info, "title");
    std::optional<std::string> secondary = jstr(program_info, "secondary_mark");
    out.set("title", Value(join_nonempty({title, secondary}, "")));
    if (auto d = jstr(program_info, "description")) out.set("description", Value(*d));
    if (auto pic = jstr(program_info, "picture")) {
        if (auto joined = urljoin("https://p-cdnstatic.svc.litv.tv/", *pic))
            out.set("thumbnail", Value(*joined));
    }
    if (const Value* genres = jget(program_info, "genres"); genres && genres->is_array()) {
        Value cats = Value::array({});
        for (const Value& g : genres->as_array()) {
            if (auto name = jstr(g, "name")) cats.as_array().push_back(Value(*name));
        }
        out.set("categories", cats);
    }
    if (const Value* ep = jget(program_info, "episode")) {
        if (auto n = int_or_none(*ep)) out.set("episode_number", Value(static_cast<double>(*n)));
    }
    return out;
IE_END

std::string trim_str(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

// Python's _json_ld / _search_json_ld / _yield_json_ld, VideoObject
// subset (common.py): title/description/thumbnails/duration/timestamp/
// uploader/artist/filesize/tbr/width/height/view_count/tags/url/ext,
// interactionStatistic counts and hasPart chapters. Only fields that
// are present are set (Python filters None out with filter_dict).
std::vector<Value> yield_json_ld(const std::string& html,
                                 const std::optional<std::string>& video_id) {
    std::vector<Value> out;
    try {
        std::regex re(R"RE(<script[^>]+type=(["'])application/ld\+json\1[^>]*>([\s\S]*?)</script>)RE");
        auto begin = std::sregex_iterator(html.begin(), html.end(), re);
        for (auto it = begin; it != std::sregex_iterator(); ++it) {
            auto parsed = parse_json_ie((*it)[2].str(), video_id, nullptr, false);
            if (!parsed) continue;
            if (parsed->is_array()) {
                for (const Value& e : parsed->as_array())
                    if (e.is_object()) out.push_back(e);
            } else if (parsed->is_object()) {
                out.push_back(*parsed);
            }
        }
    } catch (const std::regex_error&) {
    }
    return out;
}

bool json_ld_is_type(const Value& e, const std::vector<std::string>& types) {
    const Value* t = jget(e, "@type");
    if (!t) return false;
    if (t->is_string()) {
        return std::find(types.begin(), types.end(), t->as_string()) != types.end();
    }
    if (t->is_array()) {
        for (const Value& v : t->as_array()) {
            if (v.is_string() &&
                std::find(types.begin(), types.end(), v.as_string()) != types.end())
                return true;
        }
    }
    return false;
}

// Collect thumbnail {url} entries from a thumbnailUrl-ish value.
void json_ld_thumbnails(Value& info, const Value& e) {
    for (const char* key : {"thumbnailUrl", "thumbnailURL", "thumbnail_url"}) {
        const Value* tv = jget(e, key);
        if (!tv || tv->is_null()) continue;
        std::vector<Value> items;
        if (tv->is_array()) items = tv->as_array();
        else items = {*tv};
        Value thumbs = Value::array({});
        for (const Value& item : items) {
            std::optional<std::string> u;
            if (item.is_string()) u = item.as_string();
            else if (item.is_object()) u = jstr(item, "url");
            if (!u) continue;
            std::string url = proto_relative_url(unescape_html(*u), "https:");
            if (auto ok = url_or_none(url)) thumbs.as_array().push_back(
                Value::object({{"url", Value(*ok)}}));
        }
        if (!thumbs.as_array().empty()) info.set("thumbnails", thumbs);
        return;
    }
}

Value json_ld_video_object(const Value& e) {
    Value info = Value::object({});
    if (auto u = jstr(e, "contentUrl")) {
        if (auto ok = url_or_none(*u)) info.set("url", Value(*ok));
    }
    if (auto enc = jstr(e, "encodingFormat")) {
        if (auto ext = mimetype2ext(*enc)) info.set("ext", Value(*ext));
    }
    if (auto name = jstr(e, "name")) info.set("title", Value(unescape_html(*name)));
    if (auto desc = jstr(e, "description"))
        info.set("description", Value(unescape_html(*desc)));
    json_ld_thumbnails(info, e);
    if (const Value* d = jget(e, "duration")) {
        if (auto dur = parse_duration(*d)) info.set("duration", Value(*dur));
    }
    if (auto up = jstr(e, "uploadDate")) {
        if (auto ts = unified_timestamp(*up)) info.set("timestamp", Value(static_cast<double>(*ts)));
    }
    if (const Value* author = jget(e, "author")) {
        if (author->is_object()) {
            if (auto n = jstr(*author, "name")) info.set("uploader", Value(*n));
        } else if (author->is_string()) {
            info.set("uploader", Value(author->as_string()));
        }
    }
    if (const Value* by = jget(e, "byArtist")) {
        if (auto n = jstr(*by, "name")) info.set("artist", Value(*n));
    }
    if (const Value* cs = jget(e, "contentSize")) {
        if (auto f = float_or_none(*cs)) {
            if (auto i = int_or_none(Value(*f))) info.set("filesize", Value(static_cast<double>(*i)));
        }
    }
    if (const Value* b = jget(e, "bitrate")) {
        if (auto i = int_or_none(*b)) info.set("tbr", Value(static_cast<double>(*i)));
    }
    if (const Value* w = jget(e, "width")) {
        if (auto i = int_or_none(*w)) info.set("width", Value(static_cast<double>(*i)));
    }
    if (const Value* h = jget(e, "height")) {
        if (auto i = int_or_none(*h)) info.set("height", Value(static_cast<double>(*i)));
    }
    if (const Value* ic = jget(e, "interactionCount")) {
        if (auto i = int_or_none(*ic)) info.set("view_count", Value(static_cast<double>(*i)));
    }
    if (auto kw = jstr(e, "keywords")) {
        Value tags = Value::array({});
        size_t start = 0;
        while (start <= kw->size()) {
            size_t comma = kw->find(',', start);
            std::string tag = trim_str(kw->substr(
                start, comma == std::string::npos ? std::string::npos : comma - start));
            if (!tag.empty()) tags.as_array().push_back(Value(tag));
            if (comma == std::string::npos) break;
            start = comma + 1;
        }
        if (!tags.as_array().empty()) info.set("tags", tags);
    }
    if (json_ld_is_type(e, {"AudioObject"})) {
        info.set("vcodec", Value("none"));
        if (const Value* b = jget(e, "bitrate")) {
            if (auto i = int_or_none(*b)) info.set("abr", Value(static_cast<double>(*i)));
        }
    }
    // interactionStatistic -> {like,dislike,view,comment}_count.
    static const std::vector<std::pair<std::string, std::string>> kInteraction = {
        {"CommentAction", "comment"}, {"AgreeAction", "like"}, {"DisagreeAction", "dislike"},
        {"LikeAction", "like"}, {"DislikeAction", "dislike"}, {"ListenAction", "view"},
        {"WatchAction", "view"}, {"ViewAction", "view"},
    };
    if (const Value* stats = jget(e, "interactionStatistic")) {
        std::vector<Value> list;
        if (stats->is_array()) list = stats->as_array();
        else if (stats->is_object()) list = {*stats};
        for (const Value& s : list) {
            if (!json_ld_is_type(s, {"InteractionCounter"})) continue;
            std::optional<std::string> itype;
            if (const Value* it = jget(s, "interactionType")) {
                if (it->is_string()) itype = it->as_string();
                else if (it->is_object()) itype = jstr(*it, "@type");
            }
            if (!itype) continue;
            std::string last = itype->substr(itype->find_last_of('/') + 1);
            std::string kind;
            for (const auto& [k, v] : kInteraction) {
                if (k == last) kind = v;
            }
            if (kind.empty()) continue;
            std::string count_key = kind + "_count";
            if (info.contains(count_key)) continue;
            if (const Value* c = jget(s, "userInteractionCount")) {
                if (auto n = str_to_int(c->is_string() ? c->as_string() : value_to_string(*c)))
                    info.set(count_key, Value(static_cast<double>(*n)));
            }
        }
    }
    // hasPart Clip chapters.
    if (const Value* parts = jget(e, "hasPart")) {
        std::vector<Value> clips;
        std::vector<Value> arr = parts->is_array() ? parts->as_array() : std::vector<Value>{*parts};
        for (const Value& p : arr) {
            if (p.is_object() && json_ld_is_type(p, {"Clip"})) clips.push_back(p);
        }
        if (!clips.empty()) {
            Value chapters = Value::array({});
            std::optional<double> prev_end;
            for (size_t i = 0; i < clips.size(); ++i) {
                const Value& c = clips[i];
                std::optional<double> start = jget(c, "startOffset")
                                                  ? float_or_none(*jget(c, "startOffset"))
                                                  : std::nullopt;
                std::optional<double> end = jget(c, "endOffset")
                                                ? float_or_none(*jget(c, "endOffset"))
                                                : std::nullopt;
                if (!end && i + 1 < clips.size() && jget(clips[i + 1], "startOffset"))
                    end = float_or_none(*jget(clips[i + 1], "startOffset"));
                if (!end && i + 1 == clips.size()) {
                    if (const Value* dur = info.find("duration")) end = float_or_none(*dur);
                }
                if (!start) start = prev_end;
                if (!start || !end) {
                    chapters = Value::array({});
                    break;
                }
                prev_end = end;
                chapters.as_array().push_back(Value::object({
                    {"title", str_or_null(jstr(c, "name"))},
                    {"start_time", Value(*start)},
                    {"end_time", Value(*end)},
                }));
            }
            if (!chapters.as_array().empty()) info.set("chapters", chapters);
        }
    }
    return info;
}

// Python: _search_json_ld (first VideoObject/AudioObject, @context
// required at top level; @graph is descended into).
Value search_json_ld(const std::string& html, const std::optional<std::string>& video_id,
                     bool fatal = true) {
    auto items = yield_json_ld(html, video_id);
    for (const Value& e : items) {
        if (!jget(e, "@context")) continue;
        if (const Value* graph = jget(e, "@graph")) {
            if (graph->is_array()) {
                for (const Value& g : graph->as_array()) {
                    if (json_ld_is_type(g, {"VideoObject", "AudioObject"}))
                        return json_ld_video_object(g);
                }
            }
            continue;
        }
        if (json_ld_is_type(e, {"VideoObject", "AudioObject"})) return json_ld_video_object(e);
    }
    if (fatal) throw RegexNotFoundError("Unable to extract JSON-LD");
    return Value::object({});
}

// ---- nest.py ----
IE_CLASS(NestIE, "Nest",
         R"(https?://video\.nest\.com/(?:embedded/)?live/(?P<id>\w+))")
    std::string video_id = match_id(url).value_or("");
    auto item_json = ctx.json("https://video.nest.com/api/dropcam/cameras.get_by_public_token",
                              video_id, true, std::nullopt, {{"token", video_id}});
    if (!item_json || !item_json->is_object()) throw ExtractorError("Unable to download Nest JSON");
    const Value* items = jget(*item_json, "items");
    if (!items || !items->is_array() || items->as_array().empty())
        throw ExtractorError("Unable to extract Nest camera");
    const Value& item = items->as_array()[0];
    std::string uuid = jstr(item, "uuid").value_or("");
    std::string stream_domain = jstr(item, "live_stream_host").value_or("");
    if (stream_domain.empty() || uuid.empty())
        throw ExtractorError("Unable to construct playlist URL");
    Value out = Value::object({});
    out.set("id", Value(video_id));
    if (auto d = jstr(item, "description")) out.set("description", Value(*d));
    if (auto t = first_str(item, {"title", "name", "where"})) out.set("title", Value(*t));
    if (auto n = jstr(item, "name")) out.set("alt_title", Value(*n));
    std::optional<std::string> location;
    if (auto tz = jstr(item, "timezone")) {
        size_t slash = tz->find('/');
        if (slash != std::string::npos) {
            std::string city = tz->substr(slash + 1);
            for (auto& c : city) if (c == '_') c = ' ';
            location = city;
        }
    }
    if (!location) location = jstr(item, "where");
    if (location) out.set("location", Value(*location));
    std::optional<std::string> thumb_domain = jstr(item, "nexus_api_nest_domain_host");
    if (thumb_domain) {
        std::string thumb = update_url_query("https://" + *thumb_domain + "/get_image",
                                             {{"uuid", {uuid}}, {"public", {video_id}}});
        out.set("thumbnail", Value(thumb));
    }
    // Python's _availability(is_private=...) returns None here: 'public'
    // needs all availability flags known, and only is_private is passed.
    // YoutubeDL later defaults it to 'public'; the raw result has no key.
    M3u8Opts o;
    o.ext = "mp4";
    o.live = true;
    auto formats = extract_m3u8_formats(ctx.fetch,
                                        "https://" + stream_domain + "/nexus_aac/" + uuid + "/playlist.m3u8",
                                        video_id, o, std::nullopt, std::nullopt,
                                        {}, {{"public", video_id}}, ctx.warn);
    out.set("formats", Value(formats));
    out.set("is_live", Value(true));
    return out;
IE_END

IE_CLASS(NestClipIE, "NestClip",
         R"(https?://video\.nest\.com/(?:embedded/)?clip/(?P<id>\w+))")
    std::string video_id = match_id(url).value_or("");
    auto data = ctx.json("https://video.nest.com/api/dropcam/videos.get_by_filename",
                         video_id, true, std::nullopt, {{"filename", video_id + ".mp4"}});
    if (!data || !data->is_object()) throw ExtractorError("Unable to download Nest clip JSON");
    const Value* items = jget(*data, "items");
    if (!items || !items->is_array() || items->as_array().empty())
        throw ExtractorError("Unable to extract Nest clip");
    const Value& item = items->as_array()[0];
    Value out = Value::object({});
    out.set("id", Value(video_id));
    if (auto t = jstr(item, "title")) out.set("title", Value(*t));
    if (auto th = jstr(item, "thumbnail_url")) out.set("thumbnail", Value(*th));
    if (auto u = jstr(item, "download_url")) out.set("url", Value(*u));
    if (const Value* st = jget(item, "start_time")) {
        if (auto ts = float_or_none(*st)) out.set("timestamp", Value(*ts));
    }
    return out;
IE_END

// ---- mirrativ.py ----
void mirrativ_assert_error(const Value& response) {
    const Value* status = jget(response, "status");
    if (status) {
        if (auto err = jstr(*status, "error")) {
            throw ExtractorError("Mirrativ says: " + *err, true);
        }
    }
}

IE_CLASS(MirrativIE, "Mirrativ",
         R"(https?://(?:www\.)?mirrativ\.com/live/(?P<id>[^/?#&]+))")
    std::string video_id = match_id(url).value_or("");
    auto webpage = ctx.webpage("https://www.mirrativ.com/live/" + video_id, video_id).value_or("");
    auto live_response = ctx.json("https://www.mirrativ.com/api/live/live?live_id=" + video_id, video_id);
    if (!live_response || !live_response->is_object()) throw ExtractorError("Unable to download Mirrativ JSON");
    mirrativ_assert_error(*live_response);
    std::optional<std::string> hls_url = jstr(*live_response, "archive_url_hls");
    if (!hls_url) hls_url = jstr(*live_response, "streaming_url_hls");
    bool is_live = false;
    if (const Value* v = jget(*live_response, "is_live")) is_live = v->is_bool() && v->as_bool();
    if (!hls_url) throw ExtractorError("Neither archive nor live is available.", true);
    M3u8Opts o;
    o.ext = "mp4";
    o.entry_protocol = "m3u8_native";
    o.m3u8_id = "hls";
    o.live = is_live;
    auto formats = ctx.m3u8_formats(*hls_url, video_id, o);
    std::optional<std::string> title = og_search_title(webpage);
    if (!title) {
        title = rx_group_opt(ctx, {R"(<title>\s*(.+?) - Mirrativ\s*</title>)"},
                             webpage, "title", "1");
    }
    if (!title) title = jstr(*live_response, "title");
    Value out = Value::object({});
    out.set("id", Value(video_id));
    if (title) out.set("title", Value(*title));
    out.set("is_live", Value(is_live));
    if (auto d = jstr(*live_response, "description")) out.set("description", Value(*d));
    out.set("formats", Value(formats));
    if (auto t = jstr(*live_response, "image_url")) out.set("thumbnail", Value(*t));
    if (const Value* owner = jget(*live_response, "owner")) {
        if (auto n = jstr(*owner, "name")) out.set("uploader", Value(*n));
        if (const Value* uid = jget(*owner, "user_id")) {
            if (uid->is_string()) out.set("uploader_id", Value(uid->as_string()));
            else if (uid->is_number()) out.set("uploader_id", Value(value_to_string(*uid)));
        }
    }
    if (!is_live) {
        auto ended = jget(*live_response, "ended_at");
        auto started = jget(*live_response, "started_at");
        if (ended && started) {
            auto e = float_or_none(*ended);
            auto s = float_or_none(*started);
            if (e && s) out.set("duration", Value(*e - *s));
        }
    }
    if (const Value* v = jget(*live_response, "total_viewer_num")) {
        if (auto n = int_or_none(*v)) out.set("view_count", Value(static_cast<double>(*n)));
    }
    if (const Value* v = jget(*live_response, "started_at")) {
        if (auto n = int_or_none(*v)) out.set("release_timestamp", Value(static_cast<double>(*n)));
    }
    if (const Value* v = jget(*live_response, "created_at")) {
        if (auto n = int_or_none(*v)) out.set("timestamp", Value(static_cast<double>(*n)));
    }
    bool was_live = false;
    if (const Value* v = jget(*live_response, "is_archive")) was_live = v->is_bool() && v->as_bool();
    out.set("was_live", Value(was_live));
    return out;
IE_END

IE_CLASS(MirrativUserIE, "MirrativUser",
         R"(https?://(?:www\.)?mirrativ\.com/user/(?P<id>\d+))")
    std::string user_id = match_id(url).value_or("");
    auto user_info = ctx.json("https://www.mirrativ.com/api/user/profile?user_id=" + user_id,
                              user_id, false);
    if (user_info && user_info->is_object()) mirrativ_assert_error(*user_info);
    Value entries = Value::array({});
    std::optional<long long> page = 1;
    while (page) {
        std::string api_url = "https://www.mirrativ.com/api/live/live_history?user_id=" + user_id +
                              "&page=" + std::to_string(*page);
        auto api_response = ctx.json(api_url, user_id);
        if (!api_response || !api_response->is_object()) break;
        mirrativ_assert_error(*api_response);
        const Value* lives = jget(*api_response, "lives");
        if (!lives || !lives->is_array() || lives->as_array().empty()) break;
        for (const Value& live : lives->as_array()) {
            bool is_archive = false, is_live = false;
            if (const Value* v = jget(live, "is_archive")) is_archive = v->is_bool() && v->as_bool();
            if (const Value* v = jget(live, "is_live")) is_live = v->is_bool() && v->as_bool();
            // Neither archive nor live: skip it, or the service bans the IP.
            if (!is_archive && !is_live) continue;
            auto live_id = jstr(live, "live_id");
            if (!live_id) continue;
            entries.as_array().push_back(url_result(
                "https://www.mirrativ.com/live/" + *live_id, std::nullopt,
                live_id, jstr(live, "title")));
        }
        page = std::nullopt;
        if (const Value* np = jget(*api_response, "next_page")) {
            if (auto n = int_or_none(*np)) page = *n;
        }
    }
    std::optional<std::string> name, description;
    if (user_info && user_info->is_object()) {
        name = jstr(*user_info, "name");
        description = jstr(*user_info, "description");
    }
    return playlist_result(entries, user_id, name, description);
IE_END

// ---- hidive.py ----
// Deviation: login is skipped (no credential flow in this port), so the
// settings API is called directly, like PokerGo's empty-Bearer call.
IE_CLASS(HiDiveIE, "HiDive",
         R"(https?://(?:www\.)?hidive\.com/stream/(?P<id>(?P<title>[^/]+)/(?P<key>[^/?#&]+)))")
    std::string video_id = match_id(url).value_or("");
    auto title = rx_group_opt(ctx, {valid_url()}, url, "title", "title").value_or("");
    auto key = rx_group_opt(ctx, {valid_url()}, url, "key", "key").value_or("");
    std::string body = url_encode(std::vector<std::pair<std::string, std::vector<std::string>>>{
        {"Title", {title}},
        {"Key", {key}},
        {"PlayerId", {"f4f895ce1ca713ba263b91caeb1daa2d08904783"}}});
    auto settings = download_json(ctx.fetch, "https://www.hidive.com/play/settings",
                                  video_id, std::nullopt, true, body,
                                  {{"Content-Type", "application/x-www-form-urlencoded"}});
    if (!settings || !settings->is_object()) throw ExtractorError("Unable to download HiDive JSON");
    std::optional<std::string> restriction = jstr(*settings, "restrictionReason");
    if (restriction == "RegionRestricted") {
        throw GeoRestrictedError("This video is not available from your location due to geo restriction");
    }
    if (restriction && *restriction != "None") {
        throw ExtractorError("HiDive said: " + *restriction, true);
    }
    std::vector<Value> formats;
    std::set<std::string> parsed_urls;
    Value subtitles = Value::object({});
    const Value* renditions = jget(*settings, "renditions");
    if (renditions && renditions->is_object()) {
        for (const auto& kv : renditions->as_object()) {
            const std::string& rendition_id = kv.first;
            const Value& rendition = kv.second;
            auto parts = split_sep(rendition_id, "_");
            if (parts.size() != 3) continue;
            std::optional<std::string> m3u8_url;
            if (const Value* bitrates = jget(rendition, "bitrates")) {
                if (auto h = jstr(*bitrates, "hls")) m3u8_url = *h;
            }
            if (m3u8_url && parsed_urls.insert(*m3u8_url).second) {
                M3u8Opts o;
                o.ext = "mp4";
                o.entry_protocol = "m3u8_native";
                o.m3u8_id = rendition_id;
                o.fatal = false;
                auto fmts = ctx.m3u8_formats(*m3u8_url, video_id, o);
                for (Value& f : fmts) {
                    f.set("language", Value(parts[0]));
                    f.set("format_note", Value(parts[1] + ", " + parts[2]));
                    formats.push_back(f);
                }
            }
            if (const Value* cc_files = jget(rendition, "ccFiles");
                cc_files && cc_files->is_array()) {
                for (const Value& cc_file : cc_files->as_array()) {
                    if (!cc_file.is_array() || cc_file.as_array().size() < 3) continue;
                    const Value& url_v = cc_file.as_array()[2];
                    if (!url_v.is_string()) continue;
                    std::string cc_url = url_v.as_string();
                    std::optional<std::string> cc_lang;
                    const Value& label_v = cc_file.as_array()[1];
                    if (label_v.is_string()) {
                        std::string lang = label_v.as_string();
                        for (auto& c : lang) {
                            if (c == ' ') c = '-';
                            else c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                        }
                        cc_lang = lang;
                    } else if (cc_file.as_array()[0].is_string()) {
                        cc_lang = cc_file.as_array()[0].as_string();
                    }
                    if (!cc_lang) continue;
                    if (!parsed_urls.insert(cc_url).second) continue;
                    Value entry = Value::object({{"url", Value(cc_url)}});
                    Value* existing = subtitles.find(*cc_lang);
                    if (existing) existing->as_array().push_back(entry);
                    else subtitles.set(*cc_lang, Value::array({entry}));
                }
            }
        }
    }
    Value out = Value::object({});
    out.set("id", Value(video_id));
    out.set("title", Value(video_id));
    out.set("subtitles", subtitles);
    out.set("formats", Value(formats));
    out.set("series", Value(title));
    if (auto s = rx_group_opt(ctx, {R"(s(\d+))"}, key, "season", "1")) {
        if (auto n = int_or_none(Value(*s))) out.set("season_number", Value(static_cast<double>(*n)));
    }
    if (auto e = rx_group_opt(ctx, {R"(e(\d+))"}, key, "episode", "1")) {
        if (auto n = int_or_none(Value(*e))) out.set("episode_number", Value(static_cast<double>(*n)));
    }
    out.set("http_headers", Value::object({{"Referer", Value(url)}}));
    return out;
IE_END

// ---- nzherald.py ----
// Deviation: BrightcoveNewIE is not ported, so its _extract_url is
// inlined here (iframe embed + a generic player-URL search + the
// embedUrl JSON fallback). The returned url_result still carries
// ie_key 'BrightcoveNew', matching Python.
std::optional<std::string> nzherald_bc_embed_url(ExtractContext& ctx, const std::string& webpage) {
    // <iframe src="...players.brightcove.net/..."> embeds.
    if (auto u = rx_group_opt(
            ctx, {R"(<iframe[^>]+src=(["'])((?:https?:)?//players\.brightcove\.net/\d+/[^/]+/index\.html.+?)\1)"},
            webpage, "url", "2")) {
        if (u->rfind("http", 0) == 0) return u;
        return "https:" + *u;
    }
    // Any Brightcove player URL in the page.
    if (auto u = rx_group_opt(
            ctx, {R"(https?://players\.brightcove\.net/\d+/[^/]+_[^/]+/index\.html\?[^"'\s<>]*(?:video|playlist)Id=(?:\d+|ref:[^&"'\s<>]+))"},
            webpage, "url", "0")) {
        return u;
    }
    return rx_group_opt(
        ctx, {R"RE((?:embedUrl)"\s*:\s*"(https?://players\.brightcove\.net/[^"]+))RE"},
        webpage, "embed_url", "1");
}

IE_CLASS(NZHeraldIE, "NZHerald",
         R"(https?://(?:www\.)?nzherald\.co\.nz/[\w\/-]+\/(?P<id>[A-Z0-9]+))")
    std::string article_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, article_id).value_or("");
    std::optional<std::string> bc_url = nzherald_bc_embed_url(ctx, webpage);
    if (!bc_url) {
        auto fusion_s = rx_fatal(ctx, {R"RE(Fusion\.globalContent\s*=\s*(\{.+?\})\s*;)RE"},
                                 webpage, "fusion metadata");
        auto fusion = parse_json_ie(fusion_s, article_id);
        if (!fusion || !fusion->is_object()) throw ExtractorError("Failed to extract fusion metadata");
        const Value* video_metadata = jget(*fusion, "video");
        if (!video_metadata) {
            const Value* custom = jget(*fusion, "customVideo");
            std::optional<std::string> custom_id;
            if (custom) {
                if (const Value* embed = jget(*custom, "embed")) custom_id = jstr(*embed, "id");
            }
            if (custom_id) {
                std::string query_json = "{\"id\": \"" + *custom_id + "\", \"site\": \"nzh\"}";
                auto fetched = ctx.json(
                    "https://www.nzherald.co.nz/pf/api/v3/content/fetch/full-content-by-id",
                    article_id, true, std::nullopt,
                    {{"query", query_json}, {"_website", "nzh"}});
                if (fetched && fetched->is_object()) {
                    Value copy = *fetched;
                    std::optional<std::string> bc_video_id = jstr(copy, "brightcoveId");
                    if (!bc_video_id) {
                        if (const Value* elements = jget(copy, "content_elements");
                            elements && elements->is_array()) {
                            for (const Value& el : elements->as_array()) {
                                if (const Value* ref = jget(el, "referent")) {
                                    if (auto rid = jstr(*ref, "id")) { bc_video_id = rid; break; }
                                }
                            }
                        }
                    }
                    if (!bc_video_id) {
                        if (copy.as_object().empty())
                            throw ExtractorError("This article does not have a video.", true);
                        throw ExtractorError("Failed to extract brightcove video id");
                    }
                    return url_result("http://players.brightcove.net/1308227299001/S1BXZn8t_default/index.html?videoId=" + *bc_video_id, "BrightcoveNew");
                }
            }
        }
        std::optional<std::string> bc_video_id;
        const Value* search_in = video_metadata ? video_metadata : (fusion ? &*fusion : nullptr);
        if (search_in && search_in->is_object()) {
            bc_video_id = jstr(*search_in, "brightcoveId");
            if (!bc_video_id) {
                if (const Value* elements = jget(*search_in, "content_elements");
                    elements && elements->is_array()) {
                    for (const Value& el : elements->as_array()) {
                        if (const Value* ref = jget(el, "referent")) {
                            if (auto rid = jstr(*ref, "id")) { bc_video_id = rid; break; }
                        }
                    }
                }
            }
        }
        if (!bc_video_id) {
            if (video_metadata && video_metadata->is_object() && video_metadata->as_object().empty())
                throw ExtractorError("This article does not have a video.", true);
            throw ExtractorError("Failed to extract brightcove video id");
        }
        bc_url = "http://players.brightcove.net/1308227299001/S1BXZn8t_default/index.html?videoId=" + *bc_video_id;
    }
    return url_result(*bc_url, "BrightcoveNew");
IE_END

// ---- gaia.py ----
// Deviation: _jwt is always null (no cookie jar / login flow in this
// port), so the media request carries no Authorization header.
IE_CLASS(GaiaIE, "Gaia",
         R"(https?://(?:www\.)?gaia\.com/video/(?P<id>[^/?]+).*?\bfullplayer=(?P<type>feature|preview))")
    std::string display_id = match_id(url).value_or("");
    std::string vtype = rx_group_opt(ctx, {valid_url()}, url, "type", "type").value_or("feature");
    auto pathinfo = ctx.json("https://brooklyn.gaia.com/pathinfo", display_id,
                             true, std::nullopt, {{"path", "video/" + display_id}});
    if (!pathinfo || !pathinfo->is_object()) throw ExtractorError("Unable to download Gaia pathinfo");
    long long node_id = 0;
    if (const Value* v = jget(*pathinfo, "id")) {
        if (auto n = int_or_none(*v)) node_id = *n;
    }
    auto node = ctx.json("https://brooklyn.gaia.com/node/" + std::to_string(node_id),
                         display_id);
    if (!node || !node->is_object()) throw ExtractorError("Unable to download Gaia node");
    const Value* vdata = jget(*node, vtype);
    if (!vdata || !vdata->is_object()) throw ExtractorError("Unable to extract Gaia video data");
    std::string media_id;
    if (const Value* nid = jget(*vdata, "nid")) {
        if (auto n = int_or_none(*nid)) media_id = std::to_string(*n);
    }
    if (media_id.empty()) throw ExtractorError("Unable to extract Gaia media id");
    auto media = ctx.json("https://brooklyn.gaia.com/media/" + media_id, media_id);
    if (!media || !media->is_object()) throw ExtractorError("Unable to download Gaia media");
    std::string bc_hls;
    if (const Value* urls = jget(*media, "mediaUrls")) bc_hls = jstr(*urls, "bcHLS").value_or("");
    M3u8Opts o;
    o.ext = "mp4";
    auto formats = ctx.m3u8_formats(bc_hls, media_id, o);
    Value subtitles = Value::object({});
    if (const Value* tracks = jget(*media, "textTracks")) {
        for (const char* kind : {"captions", "subtitles"}) {
            if (const Value* group = jget(*tracks, kind); group && group->is_object()) {
                for (const auto& kv : group->as_object()) {
                    if (!kv.second.is_string()) continue;
                    Value entry = Value::object({{"url", Value(kv.second.as_string())}});
                    Value* existing = subtitles.find(kv.first);
                    if (existing) existing->as_array().push_back(entry);
                    else subtitles.set(kv.first, Value::array({entry}));
                }
            }
        }
    }
    auto get_field = [&](const std::string& key, const std::string& value_key = "value")
        -> std::optional<std::string> {
        const Value* fields = jget(*node, "fields");
        if (!fields) return std::nullopt;
        const Value* arr = jget(*fields, key);
        if (!arr || !arr->is_array() || arr->as_array().empty()) return std::nullopt;
        const Value* first = jget(arr->as_array()[0], value_key);
        if (!first || first->is_null()) return std::nullopt;
        if (first->is_string()) return first->as_string();
        return value_to_string(*first);
    };
    Value out = Value::object({});
    out.set("id", Value(media_id));
    out.set("display_id", Value(display_id));
    if (auto t = jstr(*node, "title")) out.set("title", Value(*t));
    out.set("formats", Value(formats));
    std::optional<std::string> description;
    if (auto b = get_field("body")) description = strip_or_none(Value(*b));
    if (!description) {
        if (auto t = get_field("teaser")) description = strip_or_none(Value(*t));
    }
    if (description) out.set("description", Value(*description));
    if (const Value* v = jget(*node, "created")) {
        if (auto n = int_or_none(*v)) out.set("timestamp", Value(static_cast<double>(*n)));
    }
    out.set("subtitles", subtitles);
    if (const Value* v = jget(*vdata, "duration")) {
        if (auto n = int_or_none(*v)) out.set("duration", Value(static_cast<double>(*n)));
    }
    if (const Value* fivestar = jget(*node, "fivestar")) {
        if (const Value* up = jget(*fivestar, "up_count")) {
            if (const Value* v = jget(*up, "value")) {
                if (auto n = int_or_none(*v)) out.set("like_count", Value(static_cast<double>(*n)));
            }
        }
        if (const Value* down = jget(*fivestar, "down_count")) {
            if (const Value* v = jget(*down, "value")) {
                if (auto n = int_or_none(*v)) out.set("dislike_count", Value(static_cast<double>(*n)));
            }
        }
    }
    if (const Value* v = jget(*node, "comment_count")) {
        if (auto n = int_or_none(*v)) out.set("comment_count", Value(static_cast<double>(*n)));
    }
    if (const Value* series = jget(*node, "series")) {
        if (auto t = jstr(*series, "title")) out.set("series", Value(*t));
    }
    if (auto s = get_field("season")) {
        if (auto n = int_or_none(Value(*s))) out.set("season_number", Value(static_cast<double>(*n)));
    }
    if (auto sid = get_field("series_nid", "nid")) out.set("season_id", Value(*sid));
    if (auto e = get_field("episode")) {
        if (auto n = int_or_none(Value(*e))) out.set("episode_number", Value(static_cast<double>(*n)));
    }
    return out;
IE_END

// ---- mojevideo.py ----
IE_CLASS(MojevideoIE, "Mojevideo",
         R"(https?://(?:www\.)?mojevideo\.sk/video/(?P<id>\w+)/(?P<display_id>[\w()]+?)\.html)")
    std::string video_id = match_id(url).value_or("");
    std::string display_id = rx_group_opt(ctx, {valid_url()}, url, "display_id", "display_id").value_or("");
    auto webpage = ctx.webpage(url, video_id).value_or("");
    std::optional<std::string> video_id_dec =
        rx_group_opt(ctx, {R"(\bvId\s*=\s*(\d+))"}, webpage, "video id", "1");
    if (!video_id_dec) {
        try {
            video_id_dec = std::to_string(std::stoll(video_id, nullptr, 16));
        } catch (...) {
            video_id_dec = video_id;
        }
    }
    std::string video_exp = rx_fatal(ctx, {R"(\bvEx\s*=\s*["'](\d+))"}, webpage, "video expiry");
    Value video_hashes = search_json(
        R"(\bvHash\s*=)", webpage, "video hashes", video_id, "", R"(\[(?s:.+)\])", true,
        std::nullopt, [](const std::string& s) { return js_to_json(s); });
    static const std::vector<std::tuple<std::string, long long, std::string>> kQualities = {
        {"", 1, "normálna kvalita"},
        {"_lq", 0, "nízka kvalita"},
        {"_hd", 2, "HD-720p"},
        {"_fhd", 3, "FULL HD-1080p"},
        {"_2k", 4, "2K-1440p"},
    };
    std::vector<Value> formats;
    if (video_hashes.is_array()) {
        size_t count = std::min(video_hashes.as_array().size(), kQualities.size());
        for (size_t i = 0; i < count; ++i) {
            const auto& [suffix, quality, format_note] = kQualities[i];
            std::string hash = video_hashes.as_array()[i].is_string()
                                   ? video_hashes.as_array()[i].as_string() : "";
            std::string fmt_url = update_url_query(
                "https://cache01.mojevideo.sk/securevideos69/" + *video_id_dec + suffix + ".mp4",
                {{"md5", {hash}}, {"expires", {video_exp}}});
            formats.push_back(Value::object({
                {"format_id", Value("mp4-" + std::to_string(quality))},
                {"quality", Value(static_cast<double>(quality))},
                {"format_note", Value(format_note)},
                {"url", Value(fmt_url)},
            }));
        }
    }
    std::optional<std::string> title = og_search_title(webpage);
    if (!title) {
        if (auto t = rx_group_opt(ctx, {R"(<title>([^<]+)</title>)"}, webpage, "title", "1"))
            title = remove_end(*t, " - Mojevideo");
    }
    Value out = Value::object({});
    out.set("id", Value(video_id));
    out.set("display_id", Value(display_id));
    out.set("formats", Value(formats));
    if (title) out.set("title", Value(*title));
    if (auto d = og_search_description(webpage)) out.set("description", Value(*d));
    Value json_ld = search_json_ld(webpage, video_id, false);
    if (json_ld.is_object()) {
        for (const auto& kv : json_ld.as_object()) out.set(kv.first, kv.second);
    }
    return out;
IE_END

// ---- eroprofile.py ----
// Deviation: login is skipped (no credential flow in this port); pages
// that demand login raise the expected login error instead.
IE_CLASS(EroProfileIE, "EroProfile",
         R"(https?://(?:www\.)?eroprofile\.com/m/videos/view/(?P<id>[^/]+))")
    std::string display_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, display_id).value_or("");
    if (webpage.find("You must be logged in to view this video.") != std::string::npos)
        throw ExtractorError("This video requires login", true);
    std::optional<std::string> video_id = rx_group_opt(
        ctx, {R"(glbUpdViews\s*\(\s*'\d*','(\d+))", R"(p/report/video/(\d+))"},
        webpage, "video id", "1");
    std::optional<std::string> title = html_rx_opt(
        ctx, {R"(Title:</th><td>([^<]+)</td>)", R"(<h1[^>]*>(.+?)</h1>)"},
        webpage, "title");
    auto entries = ctx.html5_entries(url, webpage, video_id);
    if (entries.empty()) throw ExtractorError("Unable to extract EroProfile video");
    Value out = entries[0];
    if (video_id) out.set("id", Value(*video_id));
    out.set("display_id", Value(display_id));
    if (title) out.set("title", Value(*title));
    out.set("age_limit", Value(18.0));
    return out;
IE_END

IE_CLASS(EroProfileAlbumIE, "EroProfileAlbum",
         R"(https?://(?:www\.)?eroprofile\.com/m/videos/album/(?P<id>[^/]+))")
    std::string playlist_id = match_id(url).value_or("");
    auto first_page = ctx.webpage(url, playlist_id).value_or("");
    std::string playlist_title = rx_fatal(
        ctx, {R"(<title>Album: (.*) - EroProfile</title>)"}, first_page, "playlist_title");
    auto extract_from_page = [&](const std::string& page, Value& entries) {
        for (const auto& m : findall_regex(R"(href=".*?(/m/videos/view/[^"]+))", page)) {
            if (m.size() < 2) continue;
            entries.as_array().push_back(
                url_result("https://www.eroprofile.com" + m[1], "EroProfile"));
        }
    };
    Value entries = Value::array({});
    extract_from_page(first_page, entries);
    std::string page_pat = "href=\".*?(/m/videos/album/" + playlist_id + "\\?pnum=(\\d+))\"";
    long long max_page = 1;
    for (const auto& m : findall_regex(page_pat, first_page)) {
        if (m.size() < 3) continue;
        try {
            max_page = std::max(max_page, std::stoll(m[2]));
        } catch (...) {}
    }
    for (long long n = 2; n <= max_page; ++n) {
        std::string page_url = "https://www.eroprofile.com/m/videos/album/" + playlist_id +
                               "?pnum=" + std::to_string(n);
        auto page = ctx.webpage(page_url, playlist_id).value_or("");
        extract_from_page(page, entries);
    }
    return playlist_result(entries, playlist_id, playlist_title);
IE_END

// ---- streamcz.py ----
IE_CLASS(StreamCZIE, "StreamCZ",
         R"(https?://(?:www\.)?(?:stream|televizeseznam)\.cz/[^?#]+/(?P<display_id>[^?#]+)-(?P<id>[0-9]+))")
    std::string display_id = rx_group_opt(ctx, {valid_url()}, url, "display_id", "display_id").value_or("");
    std::string video_id = match_id(url).value_or("");
    std::string gql_query =
        "\n                    query LoadEpisode($urlName : String){ episode(urlName: $urlName){ ...VideoDetailFragmentOnEpisode } }\n"
        "                    fragment VideoDetailFragmentOnEpisode on Episode {\n"
        "                        id\n"
        "                        spl\n"
        "                        urlName\n"
        "                        name\n"
        "                        perex\n"
        "                        duration\n"
        "                        views\n"
        "                    }";
    std::string gql_body = "{\"variables\": {\"urlName\": \"" + video_id +
                           "\"}, \"query\": " + Value(gql_query).dump() + "}";
    auto gql = download_json(ctx.fetch, "https://www.televizeseznam.cz/api/graphql",
                             video_id, std::nullopt, true, gql_body,
                             {{"Content-Type", "application/json;charset=UTF-8"}});
    if (!gql || !gql->is_object()) throw ExtractorError("Unable to download StreamCZ GraphQL");
    const Value* episode = nullptr;
    if (const Value* data = jget(*gql, "data")) episode = jget(*data, "episode");
    if (!episode || !episode->is_object()) throw ExtractorError("Unable to extract StreamCZ episode");
    std::string spl_url = jstr(*episode, "spl").value_or("") + "spl2,3";
    auto metadata = ctx.json(spl_url, video_id);
    if (!metadata || !metadata->is_object()) throw ExtractorError("Unable to download StreamCZ playlist");
    if (auto loc = jstr(*metadata, "Location"); loc && !jget(*metadata, "data")) {
        spl_url = *loc;
        metadata = ctx.json(spl_url, video_id);
        if (!metadata || !metadata->is_object()) throw ExtractorError("Unable to download StreamCZ playlist");
    }
    const Value* video = jget(*metadata, "data");
    if (!video || !video->is_object()) throw ExtractorError("Unable to extract StreamCZ video");
    Value subtitles = Value::object({});
    if (const Value* subs = jget(*video, "subtitles"); subs && subs->is_object()) {
        for (const auto& kv : subs->as_object()) {
            const Value& sub = kv.second;
            auto lang = jstr(sub, "language");
            if (!lang) continue;
            const Value* urls = jget(sub, "urls");
            if (!urls || !urls->is_object()) continue;
            for (const auto& uv : urls->as_object()) {
                if (!uv.second.is_string()) continue;
                auto joined = urljoin(spl_url, uv.second.as_string());
                Value entry = Value::object({{"ext", Value(uv.first)},
                                             {"url", Value(joined.value_or(uv.second.as_string()))}});
                Value* existing = subtitles.find(*lang);
                if (existing) existing->as_array().push_back(entry);
                else subtitles.set(*lang, Value::array({entry}));
            }
        }
    }
    std::vector<Value> formats;
    auto extract_formats = [&](const std::string& ext, long long pref, const Value* streams) {
        if (!streams || !streams->is_object()) return;
        for (const auto& kv : streams->as_object()) {
            const std::string& format_id = kv.first;
            const Value& stream = kv.second;
            auto stream_url = jstr(stream, "url");
            if (!stream_url) continue;
            auto joined = urljoin(spl_url, *stream_url);
            Value f = Value::object({});
            f.set("format_id", Value(format_id + "-" + ext));
            f.set("ext", Value(ext));
            f.set("source_preference", Value(static_cast<double>(pref)));
            f.set("url", Value(joined.value_or(*stream_url)));
            if (const Value* bw = jget(stream, "bandwidth")) {
                if (auto t = float_or_none(*bw, 1000)) f.set("tbr", Value(*t));
            }
            if (const Value* dur = jget(stream, "duration")) {
                if (auto d = float_or_none(*dur, 1000)) f.set("duration", Value(*d));
            }
            if (const Value* res = jget(stream, "resolution"); res && res->is_array() && !res->as_array().empty()) {
                if (auto w = int_or_none(res->as_array()[0])) f.set("width", Value(static_cast<double>(*w)));
                if (res->as_array().size() > 1) {
                    if (auto h = int_or_none(res->as_array()[1])) f.set("height", Value(static_cast<double>(*h)));
                }
            }
            if (!f.find("height")) {
                std::string no_p = format_id;
                no_p.erase(std::remove(no_p.begin(), no_p.end(), 'p'), no_p.end());
                if (auto h = int_or_none(Value(no_p))) f.set("height", Value(static_cast<double>(*h)));
            }
            if (auto codec = jstr(stream, "codec")) {
                auto pc = parse_codecs(*codec);
                if (pc.vcodec) f.set("vcodec", Value(*pc.vcodec));
                if (pc.acodec) f.set("acodec", Value(*pc.acodec));
                if (pc.scodec) f.set("scodec", Value(*pc.scodec));
                if (pc.dynamic_range) f.set("dynamic_range", Value(*pc.dynamic_range));
            }
            formats.push_back(f);
        }
    };
    if (const Value* http_stream = jget(*video, "http_stream"))
        extract_formats("ts", -1, jget(*http_stream, "qualities"));
    extract_formats("mp4", 1, jget(*video, "mp4"));
    Value out = Value::object({});
    out.set("id", Value(video_id));
    out.set("display_id", Value(display_id));
    if (auto t = jstr(*episode, "name")) out.set("title", Value(*t));
    if (auto d = jstr(*episode, "perex")) out.set("description", Value(*d));
    if (const Value* v = jget(*episode, "duration")) {
        if (auto d = float_or_none(*v)) out.set("duration", Value(*d));
    }
    if (const Value* v = jget(*episode, "views")) {
        if (auto n = int_or_none(*v)) out.set("view_count", Value(static_cast<double>(*n)));
    }
    out.set("formats", Value(formats));
    out.set("subtitles", subtitles);
    return out;
IE_END

// ---- nhl.py ----
IE_CLASS(NHLIE, "NHL",
         R"(https?://(?:www\.)?(?P<site>nhl|wch2016)\.com/(?:[^/]+/)*c-(?P<id>\d+))")
    std::string site = rx_group_opt(ctx, {valid_url()}, url, "site", "site").value_or("nhl");
    std::string tmp_id = match_id(url).value_or("");
    std::string api_url = "https://nhl.bamcontent.com/" + site.substr(0, 3) + "/id/v1/" + tmp_id +
                          "/details/web-v1.json";
    auto video_data = ctx.json(api_url, tmp_id);
    if (!video_data || !video_data->is_object()) throw ExtractorError("Unable to download NHL JSON");
    Value data = *video_data;
    if (jstr(data, "type") != "video") {
        const Value* media = jget(data, "media");
        if (!media) throw ExtractorError("Unable to extract NHL media");
        const Value* video = jget(*media, "video");
        if (video) {
            data = *video;
        } else {
            const Value* videos = jget(*media, "videos");
            if (videos && videos->is_array() && !videos->as_array().empty())
                data = videos->as_array()[0];
            else
                throw ExtractorError("Unable to extract NHL video");
        }
    }
    std::string video_id;
    if (const Value* v = jget(data, "id")) video_id = value_to_string(*v);
    std::vector<Value> formats;
    if (const Value* playbacks = jget(data, "playbacks"); playbacks && playbacks->is_array()) {
        for (const Value& playback : playbacks->as_array()) {
            auto playback_url = jstr(playback, "url");
            if (!playback_url) continue;
            auto ext = determine_ext(*playback_url);
            if (ext && *ext == "m3u8") {
                M3u8Opts o;
                o.ext = "mp4";
                o.entry_protocol = "m3u8_native";
                o.m3u8_id = jstr(playback, "name").value_or("hls");
                o.fatal = false;
                auto fmts = ctx.m3u8_formats(*playback_url, video_id, o);
                formats.insert(formats.end(), fmts.begin(), fmts.end());
            } else {
                std::optional<long long> height;
                if (const Value* h = jget(playback, "height")) height = int_or_none(*h);
                std::optional<std::string> format_id = jstr(playback, "name");
                if (!format_id) {
                    std::optional<std::string> hp;
                    if (height) hp = std::to_string(*height) + "p";
                    format_id = join_nonempty({std::optional<std::string>("http"), hp}, "-");
                }
                Value f = Value::object({});
                f.set("format_id", Value(*format_id));
                f.set("url", Value(*playback_url));
                if (const Value* w = jget(playback, "width")) {
                    if (auto n = int_or_none(*w)) f.set("width", Value(static_cast<double>(*n)));
                }
                if (height) f.set("height", Value(static_cast<double>(*height)));
                if (auto t = rx_group_opt(ctx, {R"(_(\d+)[kK])"}, *playback_url, "bitrate", "1")) {
                    if (auto n = int_or_none(Value(*t))) f.set("tbr", Value(static_cast<double>(*n)));
                }
                formats.push_back(f);
            }
        }
    }
    Value thumbnails = Value::array({});
    if (const Value* image = jget(data, "image")) {
        const Value* cuts = jget(*image, "cuts");
        std::vector<Value> cut_list;
        if (cuts) {
            if (cuts->is_array()) cut_list = cuts->as_array();
            else if (cuts->is_object()) {
                for (const auto& kv : cuts->as_object()) cut_list.push_back(kv.second);
            }
        }
        for (const Value& thumb : cut_list) {
            auto src = jstr(thumb, "src");
            if (!src) continue;
            Value t = Value::object({{"url", Value(*src)}});
            if (const Value* w = jget(thumb, "width")) {
                if (auto n = int_or_none(*w)) t.set("width", Value(static_cast<double>(*n)));
            }
            if (const Value* h = jget(thumb, "height")) {
                if (auto n = int_or_none(*h)) t.set("height", Value(static_cast<double>(*n)));
            }
            thumbnails.as_array().push_back(t);
        }
    }
    Value out = Value::object({});
    out.set("id", Value(video_id));
    if (auto t = jstr(data, "title")) out.set("title", Value(*t));
    if (auto d = jstr(data, "description")) out.set("description", Value(*d));
    if (auto dt = jstr(data, "date")) {
        if (auto ts = parse_iso8601(*dt)) out.set("timestamp", Value(static_cast<double>(*ts)));
    }
    if (const Value* dur = jget(data, "duration")) {
        if (auto d = parse_duration(*dur)) out.set("duration", Value(*d));
    }
    out.set("thumbnails", thumbnails);
    out.set("formats", Value(formats));
    return out;
IE_END

// ---- rule34video.py ----
IE_CLASS(Rule34VideoIE, "Rule34Video",
         R"(https?://(?:www\.)?rule34video\.com/videos?/(?P<id>\d+))")
    std::string video_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, video_id).value_or("");
    std::vector<Value> formats;
    for (const auto& m : findall_regex(
             R"RE(<a[^>]+href="([^"]+download=true[^"]+)".*>([^\s]+) ([^<]+)p</a>)RE", webpage)) {
        if (m.size() < 4) continue;
        std::string ext = m[2];
        for (auto& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        Value f = Value::object({{"url", Value(m[1])}, {"ext", Value(ext)}});
        if (auto q = int_or_none(Value(m[3]))) f.set("quality", Value(static_cast<double>(*q)));
        formats.push_back(f);
    }
    std::optional<Value> categories, creators;
    std::optional<std::string> uploader, uploader_url;
    for (const std::string& col : get_elements_by_class("col", webpage)) {
        auto label = clean_html(get_element_by_class("label", col).value_or(""));
        if (!label) continue;
        if (*label == "Categories:") {
            Value arr = Value::array({});
            for (const std::string& item : get_elements_by_class("item", col)) {
                if (auto c = clean_html(item)) arr.as_array().push_back(Value(*c));
            }
            categories = arr;
        } else if (*label == "Artist:") {
            Value arr = Value::array({});
            for (const std::string& item : get_elements_by_class("item", col)) {
                if (auto c = clean_html(item)) arr.as_array().push_back(Value(*c));
            }
            creators = arr;
        } else if (*label == "Uploaded By:") {
            if (auto n = get_element_by_class("name", col)) uploader = clean_html(*n);
            if (auto html = get_element_html_by_class("name", col)) {
                Value attrs = extract_attributes(*html);
                if (const Value* href = attrs.find("href")) {
                    if (href->is_string()) uploader_url = href->as_string();
                }
            }
        }
    }
    Value out = Value::object({});
    Value json_ld = search_json_ld(webpage, video_id, false);
    if (json_ld.is_object()) {
        if (auto d = jstr(json_ld, "description")) out.set("description", Value(*d));
        if (const Value* ts = jget(json_ld, "timestamp")) {
            if (auto n = float_or_none(*ts)) out.set("timestamp", Value(*n));
        }
    }
    out.set("id", Value(video_id));
    out.set("formats", Value(formats));
    if (auto t = html_extract_title(webpage)) out.set("title", Value(*t));
    if (auto th = rx_group_opt(ctx, {R"(preview_url:\s*'([^']+)')"}, webpage, "thumbnail", "1"))
        out.set("thumbnail", Value(*th));
    if (auto d = rx_group_opt(ctx, {R"("icon-clock"></i>\s+<span>((?:\d+:?)+))"}, webpage, "duration", "1")) {
        if (auto dur = parse_duration(Value(*d))) out.set("duration", Value(*dur));
    }
    if (auto v = rx_group_opt(ctx, {R"("icon-eye"></i>\s+<span>([ \d]+))"}, webpage, "views", "1")) {
        std::string digits = *v;
        digits.erase(std::remove(digits.begin(), digits.end(), ' '), digits.end());
        if (auto n = int_or_none(Value(digits))) out.set("view_count", Value(static_cast<double>(*n)));
    }
    // The C++ class helpers match one whitespace-separated token, so
    // 'voters count' (Python) becomes 'voters' here.
    if (auto voters = get_element_by_class("voters", webpage)) {
        if (auto n = parse_count(*voters)) out.set("like_count", Value(static_cast<double>(*n)));
    }
    if (auto tab = get_element_by_attribute("href", "#tab_comments", webpage)) {
        if (auto c = rx_group_opt(ctx, {R"([^(]+\((\d+)\))"}, *tab, "comment count", "1")) {
            if (auto n = int_or_none(Value(*c))) out.set("comment_count", Value(static_cast<double>(*n)));
        }
    }
    out.set("age_limit", Value(18.0));
    if (creators) out.set("creators", *creators);
    if (uploader) out.set("uploader", Value(*uploader));
    if (uploader_url) out.set("uploader_url", Value(*uploader_url));
    if (categories) out.set("categories", *categories);
    Value tags = Value::array({});
    for (const auto& m : findall_regex(
             R"(<a class="tag_item"[^>]+href="https://rule34video\.com/tags/\d+/"[^>]*>([^>]*)</a>)", webpage)) {
        if (m.size() < 2) continue;
        tags.as_array().push_back(Value(unescape_html(m[1])));
    }
    out.set("tags", tags);
    return out;
IE_END

}  // namespace

void register_group26_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out) {
    out.push_back(std::make_shared<ComedyCentralIE>());
    out.push_back(std::make_shared<VH1IE>());
    out.push_back(std::make_shared<NickIE>());
    out.push_back(std::make_shared<SouthParkIE>());
    out.push_back(std::make_shared<SouthParkEsIE>());
    out.push_back(std::make_shared<SouthParkDeIE>());
    out.push_back(std::make_shared<SouthParkLatIE>());
    out.push_back(std::make_shared<SouthParkDkIE>());
    out.push_back(std::make_shared<SouthParkComBrIE>());
    out.push_back(std::make_shared<SouthParkCoUkIE>());
    out.push_back(std::make_shared<OnDemandChinaEpisodeIE>());
    out.push_back(std::make_shared<PokerGoIE>());
    out.push_back(std::make_shared<PokerGoCollectionIE>());
    out.push_back(std::make_shared<CBSSportsEmbedIE>());
    out.push_back(std::make_shared<CBSSportsIE>());
    out.push_back(std::make_shared<TwentyFourSevenSportsIE>());
    out.push_back(std::make_shared<R7IE>());
    out.push_back(std::make_shared<R7ArticleIE>());
    out.push_back(std::make_shared<LaracastsIE>());
    out.push_back(std::make_shared<LaracastsPlaylistIE>());
    out.push_back(std::make_shared<JojIE>());
    out.push_back(std::make_shared<NOSNLArticleIE>());
    out.push_back(std::make_shared<SkyNewsArabiaIE>());
    out.push_back(std::make_shared<SkyNewsArabiaArticleIE>());
    out.push_back(std::make_shared<EpiconIE>());
    out.push_back(std::make_shared<EpiconSeriesIE>());
    out.push_back(std::make_shared<NoicePodcastIE>());
    out.push_back(std::make_shared<FptplayIE>());
    out.push_back(std::make_shared<LiTVIE>());
    out.push_back(std::make_shared<NestIE>());
    out.push_back(std::make_shared<NestClipIE>());
    out.push_back(std::make_shared<MirrativIE>());
    out.push_back(std::make_shared<MirrativUserIE>());
    out.push_back(std::make_shared<HiDiveIE>());
    out.push_back(std::make_shared<NZHeraldIE>());
    out.push_back(std::make_shared<GaiaIE>());
    out.push_back(std::make_shared<MojevideoIE>());
    out.push_back(std::make_shared<EroProfileIE>());
    out.push_back(std::make_shared<EroProfileAlbumIE>());
    out.push_back(std::make_shared<StreamCZIE>());
    out.push_back(std::make_shared<NHLIE>());
    out.push_back(std::make_shared<Rule34VideoIE>());
}

}  // namespace ytdlp
