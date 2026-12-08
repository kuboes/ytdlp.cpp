// Site extractors, group 23: deferred leftovers + dependency-light sites.
// See extractors_group23.hpp for the list and the deferred items.
#include "extractors_group23.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <random>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "cookies.hpp"
#include "extractor_common.hpp"
#include "extractor_manifests.hpp"
#include "extractor_net.hpp"
#include "iso639_map.hpp"
#include "traversal.hpp"
#include "utils_date.hpp"
#include "utils_errors.hpp"
#include "utils_html.hpp"
#include "utils_misc.hpp"
#include "utils_parse.hpp"
#include "utils_str.hpp"
#include "utils_url.hpp"
#include "xml_mini.hpp"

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
    return v ? int_or_none(*v) : std::nullopt;
}
std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}
std::optional<double> fnum_opt(const Value* v) {
    return v ? float_or_none(*v) : std::nullopt;
}
// Python make_archive_id: f'{ie_key.lower()} {video_id}'.
std::string archive_id(const std::string& ie_key, const std::string& video_id) {
    std::string k = ie_key;
    for (auto& c : k) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return k + " " + video_id;
}
std::string random_hex(int k) {
    static const char* h = "0123456789abcdef";
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<int> dist(0, 15);
    std::string out;
    for (int i = 0; i < k; ++i) out += h[dist(gen)];
    return out;
}
// Subtitles merge (Python: _merge_subtitles into a fresh dict).
void merge_subs_into(Value& target, const Value& subs) {
    if (!subs.is_object()) return;
    if (!target.is_object()) target = Value::object({});
    for (const auto& kv : subs.as_object()) {
        const Value* existing = target.find(kv.first);
        if (existing && existing->is_array() && kv.second.is_array()) {
            Value arr = *existing;
            for (const auto& x : kv.second.as_array()) arr.as_array().push_back(x);
            target.set(kv.first, arr);
        } else {
            target.set(kv.first, kv.second);
        }
    }
}
// Python merge_dicts: the first non-None value wins (an empty string in
// the earlier dict is replaced by a later string).
Value merge_first(const Value& a, const Value& b) {
    Value out = a.deep_copy();
    if (!b.is_object()) return out;
    if (!out.is_object()) out = Value::object({});
    for (const auto& kv : b.as_object()) {
        const Value* existing = out.find(kv.first);
        if (!existing || existing->is_null() ||
            (existing->is_string() && existing->as_string().empty() && kv.second.is_string()))
            out.set(kv.first, kv.second);
    }
    return out;
}
// Python: {**a, **b} where b's non-null values win.
Value merge_over(const Value& a, const Value& b) {
    Value out = a.is_object() ? a.deep_copy() : Value::object({});
    if (b.is_object()) {
        for (const auto& kv : b.as_object()) {
            if (!kv.second.is_null()) out.set(kv.first, kv.second);
        }
    }
    return out;
}
// Append query params (already url-encoded values are passed through as
// given; keys/values here are plain and get encoded by the caller via
// update_url_query when needed). Simple join helper for manifest URLs.
std::string with_query(const std::string& url, const std::string& query) {
    if (query.empty()) return url;
    return url + (url.find('?') == std::string::npos ? "?" : "&") + query;
}

// ---- JSON-LD (copy of group6's port of common.py _search_json_ld) ----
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
            std::string tag = trim(kw->substr(
                start, comma == std::string::npos ? std::string::npos : comma - start));
            if (!tag.empty()) tags.as_array().push_back(Value(tag));
            if (comma == std::string::npos) break;
            start = comma + 1;
        }
        if (!tags.as_array().empty()) info.set("tags", tags);
    }
    if (json_ld_is_type(e, {"AudioObject"})) {
        info.set("vcodec", Value("none"));
    }
    return info;
}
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

// Boilerplate for the common one-class-per-file extractors.
#define IE_CLASS(name, key, valid)                                    \
    class name : public InfoExtractor {                              \
    public:                                                          \
        std::string ie_key() const override { return key; }         \
        std::string valid_url() const override { return valid; }    \
        Value real_extract(const std::string& url, ExtractContext& ctx) override {

#define IE_END } };

}  // namespace

// ---- dplay.py (Tele5 needs the DiscoveryPlus flavour) ----
// Copy of group21's DPlayBaseIE / DiscoveryPlusBaseIE machinery: the
// classes live in group21's anonymous namespace and cannot be reused.
// Tele5 overrides the headers Alps-style (realm-only x-disco-params,
// Alps:HyogaPlayer:0.0.0 client) and uses the v3 playback endpoint.
struct DiscoParams {
    std::string disco_host;
    std::string realm;
    std::string country;
    std::string domain;
};

class DiscoBaseIE : public InfoExtractor {
public:
    std::string get_auth(ExtractContext& ctx, const std::string& disco_base,
                         const std::optional<std::string>& display_id,
                         const std::string& realm, bool needs_device_id = true) {
        auto key = std::make_pair(disco_base, realm);
        auto it = auth_cache_.find(key);
        if (it != auth_cache_.end()) return "Bearer " + it->second;
        std::map<std::string, std::string> query = {{"realm", realm}};
        if (needs_device_id) query["deviceId"] = random_hex(32);
        auto token_json = download_json(ctx.fetch, disco_base + "token", display_id,
                                        "Downloading token", true, std::nullopt,
                                        {}, query);
        std::string token;
        if (token_json) {
            auto t = traverse_obj(*token_json, {TravKey::str_key("data"),
                                                TravKey::str_key("attributes"),
                                                TravKey::str_key("token")});
            if (t.is_string()) token = t.as_string();
        }
        if (token.empty()) throw ExtractorError("Unable to download token");
        auth_cache_[key] = token;
        return "Bearer " + token;
    }

    virtual void update_disco_api_headers(ExtractContext& ctx,
                                          std::map<std::string, std::string>& headers,
                                          const std::string& disco_base,
                                          const std::optional<std::string>& display_id,
                                          const std::string& realm) {
        headers["x-disco-params"] = "realm=" + realm;
        headers["x-disco-client"] = "Alps:HyogaPlayer:0.0.0";
        headers["Authorization"] = get_auth(ctx, disco_base, display_id, realm);
    }

    // DiscoveryPlus v3 playback: POST deviceInfo, returns the raw
    // 'streaming' list (same shape on the wire as the v1 list).
    virtual std::vector<Value> download_video_playback_info(
        ExtractContext& ctx, const std::string& disco_base, const std::string& video_id,
        const std::map<std::string, std::string>& headers) {
        std::string body = R"({"deviceInfo": {"adBlocker": false, "drmSupported": false}, "videoId": ")" +
                           video_id + R"(", "wisteriaProperties": {}})";
        auto j = download_json(ctx.fetch, disco_base + "playback/v3/videoPlaybackInfo",
                               video_id, std::nullopt, true, body, headers);
        std::vector<Value> out;
        if (!j) return out;
        auto streaming = traverse_obj(*j, {TravKey::str_key("data"),
                                           TravKey::str_key("attributes"),
                                           TravKey::str_key("streaming")});
        if (streaming.is_array()) {
            for (const auto& f : streaming.as_array()) out.push_back(f);
        }
        return out;
    }

    Value get_disco_api_info(ExtractContext& ctx, const std::string& url,
                             const std::string& display_id, const std::string& disco_host,
                             const std::string& realm, const std::string& country,
                             const std::string& domain) {
        std::string disco_base = "https://" + disco_host + "/";
        std::map<std::string, std::string> headers = {{"Referer", url}};
        update_disco_api_headers(ctx, headers, disco_base, display_id, realm);
        auto video = download_json(
            ctx.fetch, disco_base + "content/videos/" + display_id, display_id,
            std::nullopt, true, std::nullopt, headers,
            {{"fields[channel]", "name"},
             {"fields[image]", "height,src,width"},
             {"fields[show]", "name"},
             {"fields[tag]", "name"},
             {"fields[video]", "description,episodeNumber,name,publishStart,seasonNumber,videoDuration"},
             {"include", "images,primaryChannel,show,tags"}});
        if (!video) throw ExtractorError("Unable to download video metadata");
        auto data = traverse_obj(*video, {TravKey::str_key("data")});
        std::string video_id;
        {
            auto id = traverse_obj(data, {TravKey::str_key("id")});
            if (id.is_string()) video_id = id.as_string();
        }
        auto info = traverse_obj(data, {TravKey::str_key("attributes")});
        std::string title;
        {
            auto n = traverse_obj(info, {TravKey::str_key("name")});
            if (n.is_string()) title = trim(n.as_string());
        }
        std::vector<Value> formats;
        Value subtitles = Value::object({});
        auto streaming = download_video_playback_info(ctx, disco_base, video_id, headers);
        for (const auto& format_dict : streaming) {
            if (!format_dict.is_object()) continue;
            auto format_url = jstr(format_dict, "url");
            if (!format_url) continue;
            auto format_id = jstr(format_dict, "type");
            auto ext = determine_ext(*format_url);
            if (format_id == "dash" || ext == "mpd") {
                ManifestOpts o;
                o.mpd_id = "dash";
                o.fatal = false;
                auto res = ctx.mpd_formats_and_subtitles(*format_url, display_id, o);
                for (const auto& f : res.first) formats.push_back(f);
                merge_subs_into(subtitles, res.second);
            } else if (format_id == "hls" || ext == "m3u8") {
                M3u8Opts o;
                o.ext = "mp4";
                o.entry_protocol = "m3u8_native";
                o.m3u8_id = "hls";
                o.fatal = false;
                auto res = ctx.m3u8_formats_and_subtitles(*format_url, display_id, o);
                for (const auto& f : res.first) formats.push_back(f);
                merge_subs_into(subtitles, res.second);
            } else {
                formats.push_back(Value::object({{"url", Value(*format_url)},
                                                 {"format_id", str_or_null(format_id)}}));
            }
        }
        std::optional<std::string> creator, series;
        std::vector<std::string> tags;
        Value thumbnails = Value::array({});
        auto included = traverse_obj(*video, {TravKey::str_key("included")});
        if (included.is_array()) {
            for (const auto& e : included.as_array()) {
                if (!e.is_object()) continue;
                auto attributes = traverse_obj(e, {TravKey::str_key("attributes")});
                if (!attributes.is_object()) continue;
                auto e_type = jstr(e, "type");
                if (e_type == "channel") {
                    creator = jstr(attributes, "name");
                } else if (e_type == "image") {
                    auto src = jstr(attributes, "src");
                    if (src) {
                        thumbnails.as_array().push_back(Value::object({
                            {"url", Value(*src)},
                            {"width", ll_or_null(jint_opt(attributes.find("width")))},
                            {"height", ll_or_null(jint_opt(attributes.find("height")))}}));
                    }
                } else if (e_type == "show") {
                    series = jstr(attributes, "name");
                } else if (e_type == "tag") {
                    auto name = jstr(attributes, "name");
                    if (name) tags.push_back(*name);
                }
            }
        }
        Value fmts = Value::array({});
        for (const auto& f : formats) fmts.as_array().push_back(f);
        std::optional<std::string> desc, pub;
        {
            auto d = traverse_obj(info, {TravKey::str_key("description")});
            if (d.is_string()) desc = trim(d.as_string());
            auto p = traverse_obj(info, {TravKey::str_key("publishStart")});
            if (p.is_string()) pub = p.as_string();
        }
        Value season_v = traverse_obj(info, {TravKey::str_key("seasonNumber")});
        Value episode_v = traverse_obj(info, {TravKey::str_key("episodeNumber")});
        return Value::object({
            {"id", Value(video_id)},
            {"display_id", Value(display_id)},
            {"title", Value(title)},
            {"description", str_or_null(desc)},
            {"duration", num_or_null(float_or_none(
                traverse_obj(info, {TravKey::str_key("videoDuration")}), 1000))},
            {"timestamp", pub ? ll_or_null(unified_timestamp(*pub)) : Value()},
            {"series", str_or_null(series)},
            {"season_number", ll_or_null(jint_opt(season_v.is_null() ? nullptr : &season_v))},
            {"episode_number", ll_or_null(jint_opt(episode_v.is_null() ? nullptr : &episode_v))},
            {"creator", str_or_null(creator)},
            {"tags", [&] { Value a = Value::array({}); for (auto& t : tags) a.as_array().push_back(Value(t)); return a; }()},
            {"thumbnails", thumbnails},
            {"formats", fmts},
            {"subtitles", subtitles},
            {"http_headers", Value::object({{"referer", Value(domain)}})},
        });
    }

protected:
    std::map<std::pair<std::string, std::string>, std::string> auth_cache_;
};

// ---- tele5.py ----
class Tele5IE : public DiscoBaseIE {
public:
    std::string ie_key() const override { return "Tele5"; }
    std::string valid_url() const override {
        return R"RE(https?://(?:www\.)?tele5\.de/(?P<parent_slug>[\w-]+)/(?P<slug_a>[\w-]+)(?:/(?P<slug_b>[\w-]+))?)RE";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
    auto m = match_valid_url(url);
    std::string parent_slug = m.first.count("parent_slug") ? m.first.at("parent_slug") : "";
    std::string slug_a = m.first.count("slug_a") ? m.first.at("slug_a") : "";
    std::string slug_b = m.first.count("slug_b") ? m.first.at("slug_b") : "";
    std::string playlist_id = join_nonempty(
        {std::optional<std::string>(parent_slug), std::optional<std::string>(slug_a),
         slug_b.empty() ? std::nullopt : std::optional<std::string>(slug_b)}, "-");
    std::map<std::string, std::string> query = {
        {"include", "default"}, {"filter[environment]", "tele5"}, {"v", "2"}};
    std::string endpoint;
    if (slug_b.empty()) {
        endpoint = "page/" + slug_a;
        query["parent_slug"] = parent_slug;
    } else {
        endpoint = "shows/" + slug_a;
        query["filter[video.slug]"] = slug_b;
    }
    auto cms_data = download_json(ctx.fetch,
                                  "https://public.aurora.enhanced.live/site/" + endpoint + "/",
                                  playlist_id, std::nullopt, true, std::nullopt, {}, query);
    if (!cms_data) throw ExtractorError("Unable to download CMS data");
    auto video_ids = traverse_obj(*cms_data, {TravKey::str_key("blocks"),
                                              TravKey::ellipsis(),
                                              TravKey::str_key("videoId"),
                                              TravKey::types({"str"})});
    Value entries = Value::array({});
    if (video_ids.is_array()) {
        for (const auto& vid : video_ids.as_array()) {
            if (!vid.is_string()) continue;
            entries.as_array().push_back(get_disco_api_info(
                ctx, url, vid.as_string(), "eu1-prod.disco-api.com", "dmaxde", "DE", ""));
        }
    }
    return playlist_result(entries, playlist_id);
    }
};

// ---- zdf.py (Phoenix needs ZDFBaseIE._extract_ptmd) ----
// Minimal copy of group17's ZDFBaseIE helpers: Phoenix calls
// _extract_ptmd with api_token=None, so no Api-Auth header is sent and
// no ZDF token is fetched.
Value phoenix_call_api(ExtractContext& ctx, const std::string& url,
                       const std::optional<std::string>& video_id, const std::string& item) {
    auto r = download_json(ctx.fetch, url, video_id,
                           "Failed to download " + item, true, std::nullopt, {});
    if (!r) throw ExtractorError("Failed to download " + item, false, "", video_id);
    return *r;
}
Value phoenix_extract_subtitles(const Value& src) {
    Value subs = Value::object({});
    std::set<std::string> seen;
    if (!src.is_array()) return subs;
    for (const auto& caption : src.as_array()) {
        if (!caption.is_object()) continue;
        auto u = jstr(caption, "uri");
        if (!u) continue;
        auto url = url_or_none(*u);
        if (!url || seen.count(*url)) continue;
        seen.insert(*url);
        std::string lang = jstr(caption, "language").value_or("deu");
        Value* arr = subs.find(lang);
        if (!arr) {
            subs.set(lang, Value::array({}));
            arr = subs.find(lang);
        }
        Value e = Value::object({});
        e.set("url", Value(*url));
        arr->as_array().push_back(e);
    }
    return subs;
}
void phoenix_apply_codecs(Value& f, const ParseCodecsResult& c) {
    if (!c.present) return;
    f.set("vcodec", Value(c.vcodec.value_or("none")));
    f.set("acodec", Value(c.acodec.value_or("none")));
    if (c.scodec) f.set("scodec", Value(*c.scodec));
    f.set("dynamic_range", c.dynamic_range ? Value(*c.dynamic_range) : Value());
}
Value phoenix_extract_ptmd(ExtractContext& ctx, const Value& ptmd_urls,
                           const std::optional<std::string>& video_id,
                           std::optional<double> aspect_ratio = std::nullopt) {
    std::vector<std::string> urls;
    if (ptmd_urls.is_string()) urls.push_back(ptmd_urls.as_string());
    else if (ptmd_urls.is_array()) {
        for (const auto& u : ptmd_urls.as_array()) {
            if (u.is_string()) urls.push_back(u.as_string());
        }
    }
    std::optional<std::string> content_id;
    std::optional<double> duration;
    std::vector<Value> formats;
    std::vector<Value> src_captions;
    std::set<std::string> seen_urls;
    for (const auto& ptmd_url_raw : urls) {
        auto un = unsmuggle_url(ptmd_url_raw, Value());
        std::string ptmd_url = un.first;
        bool is_dgs = false;
        if (un.second && un.second->is_object()) {
            auto vmt = jstr(*un.second, "vod_media_type");
            is_dgs = vmt && *vmt == "DGS";
        }
        auto ptmd = phoenix_call_api(ctx, ptmd_url, video_id, "PTMD data");
        if (!content_id && !is_dgs) {
            auto bn = jstr(ptmd, "basename");
            if (bn) content_id = bn;
            else {
                auto g = rx_opt(ctx, {R"(/vod/ptmd/[^/?#]+/(\w+))"}, ptmd_url, "content ID");
                if (g) content_id = g;
            }
        }
        if (!duration) {
            const Value* attrs = jget(ptmd, "attributes");
            if (attrs) {
                const Value* dur = jget(*attrs, "duration");
                if (dur) {
                    const Value* val = jget(*dur, "value");
                    if (val) {
                        auto d = fnum_opt(val);
                        if (d) duration = *d / 1000.0;
                    }
                }
            }
        }
        const Value* captions = jget(ptmd, "captions");
        if (captions && captions->is_array()) {
            for (const auto& c : captions->as_array()) {
                if (c.is_object()) src_captions.push_back(c);
            }
        }
        std::vector<const Value*> streams;
        const Value* pl = jget(ptmd, "priorityList");
        if (pl && pl->is_array()) {
            for (const auto& s : pl->as_array()) {
                if (!s.is_object()) continue;
                const Value* fm = jget(s, "formitaeten");
                if (!fm || !fm->is_array()) continue;
                for (const auto& q : fm->as_array()) {
                    if (q.is_object()) streams.push_back(&q);
                }
            }
        }
        for (const Value* stream : streams) {
            const Value* qualities = jget(*stream, "qualities");
            if (!qualities || !qualities->is_array()) continue;
            for (const auto& quality : qualities->as_array()) {
                if (!quality.is_object()) continue;
                const Value* audio = jget(quality, "audio");
                if (!audio) continue;
                const Value* tracks = jget(*audio, "tracks");
                if (!tracks || !tracks->is_array()) continue;
                for (const auto& variant : tracks->as_array()) {
                    if (!variant.is_object()) continue;
                    auto uri = jstr(variant, "uri");
                    if (!uri) continue;
                    auto format_url = url_or_none(*uri);
                    if (!format_url) continue;
                    if (seen_urls.count(*format_url)) continue;
                    seen_urls.insert(*format_url);
                    auto ext = determine_ext(*format_url);
                    std::vector<Value> fmts;
                    if (ext && *ext == "m3u8") {
                        M3u8Opts o;
                        o.ext = "mp4";
                        o.m3u8_id = "hls";
                        o.fatal = false;
                        auto p = ctx.m3u8_formats_and_subtitles(*format_url, video_id, o);
                        fmts = p.first;
                    } else if (ext && (*ext == "mp4" || *ext == "webm")) {
                        Value f = Value::object({});
                        f.set("url", Value(*format_url));
                        auto mc = jstr(quality, "mimeCodec").value_or("");
                        phoenix_apply_codecs(f, parse_codecs(mc));
                        auto height = jint_opt(jget(quality, "highestVerticalResolution"));
                        if (height) f.set("height", Value(static_cast<double>(*height)));
                        else f.set("height", Value());
                        if (aspect_ratio && height)
                            f.set("width", Value(static_cast<double>(std::llround(*aspect_ratio * *height))));
                        else f.set("width", Value());
                        auto filesize = jint_opt(jget(variant, "filesize"));
                        if (filesize) f.set("filesize", Value(static_cast<double>(*filesize)));
                        else f.set("filesize", Value());
                        auto stype = jstr(*stream, "type").value_or("");
                        f.set("format_id", Value(join_nonempty({"http", stype}, "-")));
                        auto tbr = rx_opt(ctx, {R"(_(\d+)k_)"}, *format_url, "tbr");
                        if (tbr) {
                            auto n = int_or_none(*tbr);
                            if (n) f.set("tbr", Value(static_cast<double>(*n)));
                            else f.set("tbr", Value());
                        } else {
                            f.set("tbr", Value());
                        }
                        fmts.push_back(f);
                    } else {
                        if (ctx.warn && ext)
                            ctx.warn("Skipping unsupported extension \"" + *ext + "\"");
                        continue;
                    }
                    auto f_class = jstr(variant, "class");
                    for (auto& f : fmts) {
                        std::string lang_raw;
                        auto fl = jget(f, "language");
                        if (fl && fl->is_string()) lang_raw = fl->as_string();
                        if (lang_raw.empty()) {
                            auto vl = jstr(variant, "language");
                            if (vl) lang_raw = *vl;
                        }
                        for (auto& c : lang_raw) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                        std::string f_lang = iso639_short2long(lang_raw);
                        auto vc = jstr(f, "vcodec");
                        bool is_audio_only = vc && *vc == "none";
                        std::string orig_note = jstr(f, "format_note").value_or("");
                        std::vector<std::optional<std::string>> note_parts;
                        if (!is_audio_only && f_class) note_parts.push_back(*f_class);
                        if (is_dgs) note_parts.push_back("German Sign Language");
                        if (!orig_note.empty()) note_parts.push_back(orig_note);
                        std::string format_note = join_nonempty(note_parts, ", ");
                        long long lang_pref;
                        if ((is_audio_only && orig_note == "Audiodeskription") ||
                            (!is_audio_only && f_class && *f_class == "ad")) {
                            lang_pref = -10;
                        } else if (f_lang == "deu" && f_class && *f_class == "main") {
                            lang_pref = 10;
                        } else if (f_lang == "deu") {
                            lang_pref = 5;
                        } else if (f_class && *f_class == "main") {
                            lang_pref = 1;
                        } else {
                            lang_pref = -1;
                        }
                        auto fid = jstr(f, "format_id").value_or("");
                        f.set("format_id", Value(join_nonempty({fid, is_dgs ? "dgs" : ""}, "-")));
                        f.set("format_note", Value(format_note));
                        f.set("preference", Value(is_dgs ? -2.0 : -1.0));
                        if (f_lang.empty()) f.set("language", Value());
                        else f.set("language", Value(f_lang));
                        f.set("language_preference", Value(static_cast<double>(lang_pref)));
                        formats.push_back(f);
                    }
                }
            }
        }
    }
    Value out = Value::object({});
    if (content_id) out.set("id", Value(*content_id));
    else if (video_id) out.set("id", Value(*video_id));
    if (duration) out.set("duration", Value(*duration));
    Value fmts_v = Value::array({});
    for (auto& f : formats) fmts_v.as_array().push_back(f);
    out.set("formats", fmts_v);
    Value caps = Value::array({});
    for (auto& c : src_captions) caps.as_array().push_back(c);
    out.set("subtitles", phoenix_extract_subtitles(caps));
    return out;
}
// ZDFBaseIE._extract_thumbnails: {format_id: url} dict -> thumbnail list.
Value phoenix_extract_thumbnails(const Value& source) {
    Value thumbs = Value::array({});
    if (!source.is_object()) return thumbs;
    for (const auto& kv : source.as_object()) {
        auto url = url_or_none(kv.second.is_string() ? kv.second.as_string() : "");
        if (!url) continue;
        Value t = Value::object({{"id", Value(kv.first)},
                                 {"url", Value(*url)},
                                 {"preference", Value(kv.first == "original" ? 1.0 : 0.0)}});
        try {
            std::regex re(R"((\d+|auto)[Xx](\d+|auto))");
            std::smatch m;
            if (std::regex_search(kv.first, m, re)) {
                auto w = int_or_none(m[1].str());
                auto h = int_or_none(m[2].str());
                if (w) t.set("width", Value(static_cast<double>(*w)));
                if (h) t.set("height", Value(static_cast<double>(*h)));
            }
        } catch (const std::regex_error&) {
        }
        thumbs.as_array().push_back(t);
    }
    return thumbs;
}

// ---- phoenix.py ----
IE_CLASS(PhoenixIE, "phoenix.de",
         R"RE(https?://(?:www\.)?phoenix\.de/(?:[^/?#]+/)*[^/?#&]*-a-(?P<id>\d+)\.html)RE")
    std::string article_id = match_id(url).value_or("");
    auto article = download_json(ctx.fetch,
                                 "https://www.phoenix.de/response/id/" + article_id,
                                 article_id, "Downloading article JSON");
    if (!article) throw ExtractorError("Unable to download article JSON");
    const Value* absaetze = jget(*article, "absaetze");
    if (!absaetze || !absaetze->is_array() || absaetze->as_array().empty())
        throw ExtractorError("Unable to extract article video");
    const Value& video = absaetze->as_array()[0];
    auto title = jstr(video, "titel");
    if (!title) title = jstr(*article, "subtitel");
    if (jstr(video, "typ") == "video-youtube") {
        std::string video_id = jstr(video, "id").value_or("");
        return url_result(video_id, std::string("Youtube"), video_id, title);
    }
    std::string video_id = jstr_or_num(video, "basename").value_or(jstr_or_num(video, "content").value_or(""));
    auto details = download_json(
        ctx.fetch, "https://www.phoenix.de/php/mediaplayer/data/beitrags_details.php",
        video_id, "Downloading details JSON", true, std::nullopt, {},
        {{"ak", "web"}, {"ptmd", "true"}, {"id", video_id}, {"profile", "player2"}});
    if (!details) throw ExtractorError("Unable to download details JSON");
    if (!title) title = jstr(*details, "title");
    auto content_id = traverse_obj(*details, {TravKey::str_key("tracking"),
                                              TravKey::str_key("nielsen"),
                                              TravKey::str_key("content"),
                                              TravKey::str_key("assetid")});
    std::string cid = content_id.is_string() ? content_id.as_string() : video_id;
    Value info = phoenix_extract_ptmd(
        ctx, Value("https://tmd.phoenix.de/tmd/2/android_native_6/vod/ptmd/phoenix/" + cid),
        cid);
    std::optional<long long> duration;
    {
        auto d = traverse_obj(*details, {TravKey::str_key("tracking"),
                                         TravKey::str_key("nielsen"),
                                         TravKey::str_key("content"),
                                         TravKey::str_key("length")});
        duration = jint_opt(d.is_null() ? nullptr : &d);
    }
    std::optional<long long> timestamp;
    if (auto ed = jstr(*details, "editorialDate")) timestamp = unified_timestamp(*ed);
    auto series = traverse_obj(*details, {TravKey::str_key("tracking"),
                                          TravKey::str_key("nielsen"),
                                          TravKey::str_key("content"),
                                          TravKey::str_key("program")});
    std::string series_s = series.is_string() ? series.as_string() : "";
    auto teaser = traverse_obj(*details, {TravKey::str_key("teaserImageRef"),
                                          TravKey::str_key("layouts")});
    Value extra = Value::object({
        {"id", Value(cid)},
        {"title", str_or_null(title)},
        {"description", str_or_null(jstr(*details, "leadParagraph"))},
        {"duration", duration ? Value(static_cast<double>(*duration)) : Value()},
        {"thumbnails", phoenix_extract_thumbnails(teaser)},
        {"timestamp", timestamp ? Value(static_cast<double>(*timestamp)) : Value()},
        {"uploader", str_or_null(jstr(*details, "tvService"))},
        {"series", series_s.empty() ? Value() : Value(series_s)},
        {"episode", (jstr(*details, "contentType") == "episode" && title) ? Value(*title) : Value()},
    });
    return merge_first(info, extra);
IE_END

// ---- theplatform.py (minimal: SMIL + metadata parse, for TWC/NBC) ----
// ThePlatformIE._extract_theplatform_smil, without geo_verification
// headers (no cookie/geo support in the injected fetcher) and without
// the hdnea2 cookie rewrite; transform_rtmp_url is not supported by
// the shared SMIL parser (see extractor_manifests.hpp).
std::pair<std::vector<Value>, Value> theplatform_smil(ExtractContext& ctx,
                                                      const std::string& smil_url,
                                                      const std::string& video_id) {
    auto doc = download_xml_doc(ctx.fetch, with_query(smil_url, "format=SMIL"),
                                video_id, true, false);
    if (!doc) throw ExtractorError("Unable to download SMIL data");
    const XmlNode& meta = doc->first;
    // Error <ref>: check for a GeoLocationBlocked / Unavailable param.
    std::function<const XmlNode*(const XmlNode&)> find_ref = [&](const XmlNode& n) -> const XmlNode* {
        for (const auto& c : n.children) {
            if (c.tag == "ref" || c.tag == "{http://www.w3.org/2005/SMIL21/Language}ref") return &c;
            if (auto r = find_ref(c)) return r;
        }
        return nullptr;
    };
    if (const XmlNode* ref = find_ref(meta)) {
        std::function<const XmlNode*(const XmlNode&)> find_param = [&](const XmlNode& n) -> const XmlNode* {
            for (const auto& c : n.children) {
                if (c.tag == "param" || c.tag == "{http://www.w3.org/2005/SMIL21/Language}param") {
                    auto name = c.attr("name");
                    if (name && *name == "exception") return &c;
                }
                if (auto r = find_param(c)) return r;
            }
            return nullptr;
        };
        if (const XmlNode* exc = find_param(*ref)) {
            auto val = exc->attr("value");
            if (val && *val == "GeoLocationBlocked")
                throw ExtractorError("Geo-restricted content", false, "", video_id);
            auto src = ref->attr("src");
            if (src && src->rfind("http://link.theplatform.com/s/errorFiles/Unavailable.", 0) == 0) {
                auto abs_ = ref->attr("abstract");
                throw ExtractorError(abs_.value_or("Content unavailable"), true, "", video_id);
            }
        }
    }
    ManifestDeps deps{ctx.fetch, ctx.warn};
    ManifestOpts opts;
    opts.f4m_params = {{"g", "UXWGVKRWHFSP"}, {"hdcore", "3.0.3"}};
    return parse_smil_formats_and_subtitles(meta, smil_url, video_id, deps, opts);
}
bool theplatform_suitable(const std::string& url) {
    return url.rfind("https://link.theplatform.com/s/", 0) == 0 ||
           url.rfind("http://link.theplatform.com/s/", 0) == 0 ||
           url.rfind("https://player.theplatform.com/", 0) == 0 ||
           url.rfind("http://player.theplatform.com/", 0) == 0 ||
           url.rfind("theplatform:", 0) == 0;
}
std::optional<Value> theplatform_metadata(ExtractContext& ctx, const std::string& path,
                                          const std::string& video_id, bool fatal = true) {
    return download_json(ctx.fetch, "https://link.theplatform.com/s/" + path, video_id,
                         std::nullopt, fatal, std::nullopt, {},
                         {{"format", "preview"}});
}
// Split a string on ';' or ',' (Python: re.split(r'[;,]\s?', x)).
std::vector<std::string> split_keywords(const std::string& s) {
    std::vector<std::string> out;
    size_t start = 0;
    for (size_t i = 0; i <= s.size(); ++i) {
        if (i == s.size() || s[i] == ';' || s[i] == ',') {
            std::string part = trim(s.substr(start, i - start));
            if (!part.empty()) out.push_back(part);
            start = i + 1;
            while (start < s.size() && s[start] == ' ') ++start;
        }
    }
    return out;
}
Value parse_theplatform_metadata(const Value& tp) {
    Value info = Value::object({});
    if (!tp.is_object()) return info;
    auto set_str = [&](const std::string& key, const std::string& field) {
        if (auto v = jstr(tp, field)) info.set(key, Value(*v));
    };
    set_str("title", "title");
    set_str("episode", "title");
    set_str("description", "description");
    if (auto t = jstr(tp, "defaultThumbnailUrl")) {
        if (auto ok = url_or_none(*t)) info.set("thumbnail", Value(*ok));
    }
    if (auto d = float_or_none(jval_or_null(jget(tp, "duration")), 1000))
        info.set("duration", Value(*d));
    if (auto t = float_or_none(jval_or_null(jget(tp, "pubDate")), 1000))
        info.set("timestamp", Value(*t));
    set_str("uploader", "billingCode");
    if (auto a = jstr(tp, "author")) {
        if (!a->empty()) info.set("creators", Value::array({Value(*a)}));
    }
    if (const Value* cats = jget(tp, "categories")) {
        if (cats->is_array()) {
            Value out = Value::array({});
            for (const auto& c : cats->as_array()) {
                if (!c.is_object()) continue;
                auto label = jstr(c, "label");
                if (label && *label != "category") continue;
                if (auto n = jstr(c, "name")) out.as_array().push_back(Value(*n));
            }
            if (!out.as_array().empty()) info.set("categories", out);
        }
    }
    if (auto kw = jstr(tp, "keywords")) {
        auto parts = split_keywords(*kw);
        Value tags = Value::array({});
        for (auto& p : parts) tags.as_array().push_back(Value(p));
        if (!tags.as_array().empty()) info.set("tags", tags);
    }
    if (const Value* ratings = jget(tp, "ratings")) {
        if (ratings->is_array()) {
            for (const auto& r : ratings->as_array()) {
                if (!r.is_object()) continue;
                if (auto al = parse_age_limit(jval_or_null(jget(r, "rating")))) {
                    info.set("age_limit", Value(static_cast<double>(*al)));
                    break;
                }
            }
        }
    }
    // site_specific_filter: keys ending with '$<field>'.
    auto site_field = [&](const std::vector<std::string>& fields) -> const Value* {
        for (const auto& kv : tp.as_object()) {
            for (const auto& f : fields) {
                if (kv.first.size() > f.size() + 1 &&
                    kv.first.compare(kv.first.size() - f.size() - 1, f.size() + 1, "$" + f) == 0)
                    return &kv.second;
            }
        }
        return nullptr;
    };
    if (const Value* v = site_field({"seasonNumber"})) {
        if (auto n = int_or_none(*v)) info.set("season_number", Value(static_cast<double>(*n)));
    }
    if (const Value* v = site_field({"episodeNumber", "airOrder"})) {
        if (auto n = int_or_none(*v)) info.set("episode_number", Value(static_cast<double>(*n)));
    }
    if (const Value* v = site_field({"show", "seriesTitle", "seriesShortTitle"})) {
        if (v->is_string()) info.set("series", Value(v->as_string()));
        else if (v->is_array()) {
            for (const auto& e : v->as_array()) {
                if (e.is_string()) { info.set("series", Value(e.as_string())); break; }
            }
        }
    }
    if (const Value* v = site_field({"region"})) {
        if (v->is_string()) info.set("location", Value(v->as_string()));
    }
    if (const Value* v = site_field({"programmingType", "type"})) {
        if (v->is_string()) info.set("media_type", Value(v->as_string()));
    }
    if (const Value* chapters = jget(tp, "chapters")) {
        if (chapters->is_array()) {
            Value out = Value::array({});
            for (const auto& c : chapters->as_array()) {
                if (!c.is_object()) continue;
                Value e = Value::object({});
                if (auto s = float_or_none(jval_or_null(jget(c, "startTime")), 1000))
                    e.set("start_time", Value(*s));
                if (auto en = float_or_none(jval_or_null(jget(c, "endTime")), 1000))
                    e.set("end_time", Value(*en));
                out.as_array().push_back(e);
            }
            bool keep = out.as_array().size() > 1;
            if (!keep && !out.as_array().empty()) {
                const Value* en = jget(out.as_array()[0], "end_time");
                keep = en && !en->is_null();
            }
            if (keep) info.set("chapters", out);
        }
    }
    Value subs = Value::object({});
    if (const Value* caps = jget(tp, "captions")) {
        if (caps->is_array()) {
            for (const auto& cap : caps->as_array()) {
                if (!cap.is_object()) continue;
                auto src = jstr(cap, "src");
                if (!src || !url_or_none(*src)) continue;
                std::string lang = jstr(cap, "lang").value_or("en");
                Value* arr = subs.find(lang);
                if (!arr) {
                    subs.set(lang, Value::array({}));
                    arr = subs.find(lang);
                }
                Value e = Value::object({{"url", Value(*src)}});
                if (auto mt = jstr(cap, "type")) {
                    if (auto ext = mimetype2ext(*mt)) e.set("ext", Value(*ext));
                }
                arr->as_array().push_back(e);
            }
        }
    }
    info.set("subtitles", subs);
    return info;
}

// ---- theweatherchannel.py ----
IE_CLASS(TheWeatherChannelIE, "TheWeatherChannel",
         R"RE(https?://(?:www\.)?weather\.com(?P<asset_name>(?:/(?P<locale>[a-z]{2}-[A-Z]{2}))?/(?:[^/]+/)*video/(?P<id>[^/?#]+)))RE")
    auto m = match_valid_url(url);
    std::string asset_name = m.second.size() > 1 ? m.second[1] : "";
    std::string locale = m.second.size() > 2 ? m.second[2] : "";
    std::string display_id = m.second.size() > 3 ? m.second[3] : "";
    if (locale.empty()) locale = "en-US";
    std::string lang = locale;
    std::replace(lang.begin(), lang.end(), '-', '_');
    std::string body = "[{\"name\": \"getCMSAssetsUrlConfig\", \"params\": {\"language\": \"" + lang +
                       "\", \"query\": {\"assetName\": {\"$in\": \"" + asset_name + "\"}}}}]";
    auto resp = download_json(ctx.fetch, "https://weather.com/api/v1/p/redux-dal", display_id,
                              std::nullopt, true, body,
                              {{"Content-Type", "application/json"}});
    if (!resp) throw ExtractorError("Unable to download video data");
    auto cfg = traverse_obj(*resp, {TravKey::str_key("dal"),
                                    TravKey::str_key("getCMSAssetsUrlConfig")});
    if (!cfg.is_object() || cfg.as_object().empty())
        throw ExtractorError("Unable to extract video data");
    const Value& first = cfg.as_object().begin()->second;
    auto data_arr = traverse_obj(first, {TravKey::str_key("data")});
    if (!data_arr.is_array() || data_arr.as_array().empty())
        throw ExtractorError("Unable to extract video data");
    const Value& video_data = data_arr.as_array()[0];
    std::string video_id = jstr(video_data, "id").value_or(display_id);
    auto seo_meta = traverse_obj(video_data, {TravKey::str_key("seometa")});
    std::optional<std::string> title = jstr(video_data, "title");
    if (!title && seo_meta.is_object()) title = jstr(seo_meta, "title");
    std::vector<Value> formats;
    Value thumbnails = Value::array({});
    std::set<std::string> seen_urls;
    if (const Value* variants = jget(video_data, "variants")) {
        if (variants->is_object()) {
            for (const auto& kv : variants->as_object()) {
                std::string variant_url = kv.second.is_string() ? trim(kv.second.as_string()) : "";
                if (variant_url.empty() || seen_urls.count(variant_url)) continue;
                seen_urls.insert(variant_url);
                auto ext = determine_ext(variant_url);
                if (ext && *ext == "jpg") {
                    thumbnails.as_array().push_back(Value::object({
                        {"url", Value(variant_url)}, {"id", Value(kv.first)}}));
                } else if (theplatform_suitable(variant_url)) {
                    auto res = theplatform_smil(ctx, variant_url, video_id);
                    for (const auto& f : res.first) formats.push_back(f);
                } else if (ext && *ext == "m3u8") {
                    M3u8Opts o;
                    o.ext = "mp4";
                    o.entry_protocol = "m3u8_native";
                    o.m3u8_id = kv.first;
                    o.fatal = false;
                    auto res = ctx.m3u8_formats_and_subtitles(variant_url, video_id, o);
                    for (const auto& f : res.first) formats.push_back(f);
                } else if (ext && *ext == "f4m") {
                    ManifestOpts o;
                    o.f4m_id = kv.first;
                    o.fatal = false;
                    for (const auto& f : ctx.f4m_formats(variant_url, video_id, o)) formats.push_back(f);
                } else {
                    formats.push_back(Value::object({
                        {"url", Value(variant_url)}, {"format_id", Value(kv.first)}}));
                }
            }
        }
    }
    Value fmts = Value::array({});
    for (const auto& f : formats) fmts.as_array().push_back(f);
    Value subs = Value();
    if (auto cc = jstr(video_data, "cc_url")) {
        subs = Value::object({{locale.substr(0, 2),
                               Value::array({Value::object({{"url", Value(*cc)}})})}});
    }
    std::optional<std::string> desc = jstr(video_data, "description");
    if (!desc && seo_meta.is_object()) desc = jstr(seo_meta, "description");
    if (!desc && seo_meta.is_object()) desc = jstr(seo_meta, "og:description");
    return Value::object({
        {"id", Value(video_id)},
        {"display_id", Value(display_id)},
        {"title", str_or_null(title)},
        {"description", str_or_null(desc)},
        {"duration", num_or_null(parse_duration(jval_or_null(jget(video_data, "duration"))))},
        {"uploader", str_or_null(jstr(video_data, "providername"))},
        {"uploader_id", str_or_null(jstr(video_data, "providerid"))},
        {"timestamp", [&] { auto p = jstr(video_data, "publishdate"); return p ? ll_or_null(unified_timestamp(*p)) : Value(); }()},
        {"subtitles", subs},
        {"thumbnails", thumbnails},
        {"formats", fmts},
    });
IE_END

// ---- nbc.py (NBCUniversalBaseIE + NBCIE) ----
std::string nbcu_smil_m3u8_url(ExtractContext& ctx, const std::string& tp_path,
                               const std::string& video_id,
                               const std::map<std::string, std::string>& query) {
    std::string q = "format=SMIL&manifest=m3u&switch=HLSServiceSecure";
    for (const auto& kv : query) q += "&" + kv.first + "=" + kv.second;
    auto doc = download_xml_doc(ctx.fetch,
                                with_query("https://link.theplatform.com/s/" + tp_path, q),
                                video_id, true, false);
    if (!doc) throw ExtractorError("Failed to download SMIL manifest");
    const XmlNode& smil = doc->first;
    std::function<const XmlNode*(const XmlNode&)> find_video = [&](const XmlNode& n) -> const XmlNode* {
        for (const auto& c : n.children) {
            if (c.tag == "video" || c.tag == "{http://www.w3.org/2005/SMIL21/Language}video") {
                auto src = c.attr("src");
                if (src && determine_ext(*src) == "m3u8") return &c;
            }
            if (auto r = find_video(c)) return r;
        }
        return nullptr;
    };
    if (const XmlNode* v = find_video(smil)) {
        auto src = v->attr("src");
        if (src) return *src;
    }
    // Exception param?
    std::function<std::optional<std::string>(const XmlNode&)> find_exc = [&](const XmlNode& n) -> std::optional<std::string> {
        for (const auto& c : n.children) {
            if (c.tag == "param" || c.tag == "{http://www.w3.org/2005/SMIL21/Language}param") {
                auto name = c.attr("name");
                if (name && *name == "exception") return c.attr("value");
            }
            if (auto r = find_exc(c)) return r;
        }
        return std::nullopt;
    };
    auto exc = find_exc(smil);
    if (exc && *exc == "GeoLocationBlocked")
        throw ExtractorError("Geo-restricted content", false, "", video_id);
    throw ExtractorError("Unable to extract m3u8 URL from SMIL", false, "", video_id);
}
std::pair<std::vector<Value>, Value> nbcu_formats_and_subtitles(
    ExtractContext& ctx, const std::string& tp_path, const std::string& video_id,
    std::map<std::string, std::string> query) {
    query["formats"] = "m3u+none,mpeg4";
    std::string orig_m3u8_url = nbcu_smil_m3u8_url(ctx, tp_path, video_id, query);
    std::string m3u8_url = orig_m3u8_url;
    try {
        std::regex re(R"(https?://[^/?#]+/prod/[\w-]+/([^?#]+/)cmaf/mpeg_(?:cbcs|cenc)\w*/master_cmaf\w*\.m3u8)");
        std::smatch m;
        if (std::regex_match(m3u8_url, m, re)) {
            query["formats"] = "mpeg4";
            std::string tmpl = nbcu_smil_m3u8_url(ctx, tp_path, video_id, query);
            if (tmpl.find("{folders}") != std::string::npos) {
                std::string folders = m[1].str();
                size_t p = 0;
                while ((p = tmpl.find("{folders}", p)) != std::string::npos) {
                    tmpl.replace(p, 9, folders);
                    p += folders.size();
                }
            }
            m3u8_url = tmpl;
        }
    } catch (const std::regex_error&) {
    }
    M3u8Opts o;
    o.ext = "mp4";
    o.m3u8_id = "hls";
    o.fatal = false;
    auto res = ctx.m3u8_formats_and_subtitles(m3u8_url, video_id, o);
    if (res.first.empty() && m3u8_url != orig_m3u8_url) {
        auto orig = ctx.m3u8_formats_and_subtitles(orig_m3u8_url, video_id, o);
        std::vector<Value> kept;
        for (const auto& f : orig.first) {
            const Value* drm = jget(f, "has_drm");
            if (!drm || !drm->is_bool() || !drm->as_bool()) kept.push_back(f);
        }
        res.first = kept;
        res.second = orig.second;
    }
    return res;
}

// Shared by NBCIE and USANetworkIE (Python: USANetworkIE inherits
// NBCIE._real_extract, only _VALID_URL differs).
Value nbc_universal_extract(ExtractContext& ctx, const std::string& url,
                            const InfoExtractor& self) {
    auto m = self.match_valid_url(url);
    std::string permalink = m.first.count("permalink") ? m.first.at("permalink") : "";
    std::string video_id = m.first.count("id") ? m.first.at("id") : "";
    permalink = "http" + url_unquote(permalink);
    static const char* kQuery =
        "query bonanzaPage(\n"
        "  $app: NBCUBrands! = nbc\n"
        "  $name: String!\n"
        "  $oneApp: Boolean\n"
        "  $platform: SupportedPlatforms! = web\n"
        "  $type: EntityPageType! = VIDEO\n"
        "  $userId: String!\n"
        ") {\n"
        "  bonanzaPage(\n"
        "    app: $app\n"
        "    name: $name\n"
        "    oneApp: $oneApp\n"
        "    platform: $platform\n"
        "    type: $type\n"
        "    userId: $userId\n"
        "  ) {\n"
        "    metadata {\n"
        "      ... on VideoPageData {\n"
        "        description\n"
        "        episodeNumber\n"
        "        keywords\n"
        "        locked\n"
        "        mpxAccountId\n"
        "        mpxGuid\n"
        "        rating\n"
        "        resourceId\n"
        "        seasonNumber\n"
        "        secondaryTitle\n"
        "        seriesShortTitle\n"
        "      }\n"
        "    }\n"
        "  }\n"
        "}";
    std::string variables = "{\"name\": \"" + permalink + "\", \"oneApp\": true, \"userId\": \"0\"}";
    auto gql = download_json(ctx.fetch, "https://friendship.nbc.co/v2/graphql", video_id,
                             std::nullopt, true, std::nullopt, {},
                             {{"query", kQuery}, {"variables", variables}});
    Value video_data;
    if (gql) {
        video_data = traverse_obj(*gql, {TravKey::str_key("data"),
                                         TravKey::str_key("bonanzaPage"),
                                         TravKey::str_key("metadata")});
    }
    if (!video_data.is_object()) {
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        std::string path;
        {
            size_t s = url.find("://");
            size_t p = s == std::string::npos ? std::string::npos : url.find('/', s + 3);
            path = p == std::string::npos ? "/" : url.substr(p);
            size_t q = path.find_first_of("?#");
            if (q != std::string::npos) path = path.substr(0, q);
        }
        Value pre = search_json(R"(<script>\s*PRELOAD\s*=)", *webpage, "video data", video_id);
        video_data = traverse_obj(pre, {TravKey::str_key("pages"),
                                        TravKey::str_key(path),
                                        TravKey::str_key("base"),
                                        TravKey::str_key("metadata")});
    }
    if (!video_data.is_object()) throw ExtractorError("Unable to extract video data");
    std::string guid = jstr(video_data, "mpxGuid").value_or(video_id);
    std::string account = jstr(video_data, "mpxAccountId").value_or("NnzsPC");
    std::string tp_path = "NnzsPC/media/guid/" + account + "/" + guid;
    auto tpm = theplatform_metadata(ctx, tp_path, guid, false);
    std::optional<std::string> title = jstr(*tpm, "title");
    if (!title) title = jstr(video_data, "secondaryTitle");
    std::map<std::string, std::string> q;
    if (const Value* locked = jget(video_data, "locked")) {
        if (locked->is_bool() && locked->as_bool())
            throw ExtractorError("Locked videos need AdobePass MVPD auth (not ported)",
                                 true, "", guid);
    }
    auto fmts_subs = nbcu_formats_and_subtitles(ctx, tp_path, guid, q);
    Value parsed_info = parse_theplatform_metadata(*tpm);
    Value subtitles = fmts_subs.second;
    if (const Value* tp_subs = jget(parsed_info, "subtitles"))
        subtitles = merge_subtitles({*tp_subs}, subtitles);
    Value base = Value::object({});
    if (auto d = jstr(video_data, "description")) base.set("description", Value(*d));
    if (auto e = jstr(video_data, "secondaryTitle")) base.set("episode", Value(*e));
    if (auto n = jint_opt(jget(video_data, "episodeNumber")))
        base.set("episode_number", Value(static_cast<double>(*n)));
    if (auto n = jint_opt(jget(video_data, "seasonNumber")))
        base.set("season_number", Value(static_cast<double>(*n)));
    if (auto a = parse_age_limit(jval_or_null(jget(video_data, "rating"))))
        base.set("age_limit", Value(static_cast<double>(*a)));
    if (auto kw = jstr(video_data, "keywords")) {
        auto parts = split_keywords(*kw);
        Value tags = Value::array({});
        for (auto& p : parts) tags.as_array().push_back(Value(p));
        if (!tags.as_array().empty()) base.set("tags", tags);
    }
    if (auto s = jstr(video_data, "seriesShortTitle")) base.set("series", Value(*s));
    Value out = merge_over(base, parsed_info);
    Value fmts = Value::array({});
    for (const auto& f : fmts_subs.first) fmts.as_array().push_back(f);
    out.set("id", Value(guid));
    out.set("title", str_or_null(title));
    out.set("formats", fmts);
    out.set("subtitles", subtitles);
    out.set("_old_archive_ids", Value::array({Value(archive_id("ThePlatform", guid))}));
    return out;
}

IE_CLASS(NBCIE, "NBC",
         R"RE(https?(?P<permalink>://(?:www\.)?nbc\.com/(?:classic-tv/)?[^/?#]+/video/[^/?#]+/(?P<id>\w+)))RE")
    return nbc_universal_extract(ctx, url, *this);
IE_END

// ---- usanetwork.py (NBCIE with a different _VALID_URL) ----
IE_CLASS(USANetworkIE, "USANetwork",
         R"RE(https?(?P<permalink>://(?:www\.)?usanetwork\.com/(?:[^/]+/videos?|movies?)/(?:[^/]+/)?(?P<id>\d+)))RE")
    return nbc_universal_extract(ctx, url, *this);
IE_END

// ---- ciscowebex.py ----
// Deviations: _download_json_handle's expected_status (403/429) flow
// cannot be reproduced — the injected fetcher has no HTTP status, so
// only the happy path is ported. No video password support (the
// injected fetcher has no password parameter); accessPwd is never sent.
IE_CLASS(CiscoWebexIE, "CiscoWebex",
         R"RE((?P<url>https?://(?P<subdomain>[^/#?]*)\.webex\.com/(?:(?P<siteurl_1>[^/#?]*)/(?:ldr|lsr)\.php\?(?:[^#]*&)*RCID=(?P<rcid>[0-9a-f]{32})|(?:recordingservice|webappng)/sites/(?P<siteurl_2>[^/#?]*)/recording/(?:playback/|play/)?(?P<id>[0-9a-f]{32}))))RE")
    std::string cur_url = url;
    auto m = match_valid_url(cur_url);
    std::string rcid = m.first.count("rcid") ? m.first.at("rcid") : "";
    if (!rcid.empty()) {
        auto webpage = ctx.webpage(cur_url, std::nullopt);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto redir = rx_opt(ctx, {valid_url()}, *webpage, "redirection url");
        if (!redir) throw ExtractorError("Unable to extract redirection url");
        cur_url = *redir;
    }
    {
        auto res = ctx.fetch(FetchRequest{cur_url});
        if (!res) throw ExtractorError("Unable to resolve final URL");
        cur_url = res->final_url;
    }
    m = match_valid_url(cur_url);
    std::string subdomain = m.first.count("subdomain") ? m.first.at("subdomain") : "";
    std::string siteurl = m.first.count("siteurl_1") ? m.first.at("siteurl_1") : "";
    if (siteurl.empty() && m.first.count("siteurl_2")) siteurl = m.first.at("siteurl_2");
    std::string video_id = m.first.count("id") ? m.first.at("id") : "";
    auto stream = download_json(ctx.fetch,
                                "https://" + subdomain + ".webex.com/webappng/api/v1/recordings/" +
                                    video_id + "/stream",
                                video_id, std::nullopt, true, std::nullopt,
                                {{"Accept", "application/json"}},
                                {{"siteurl", siteurl}});
    if (!stream) throw ExtractorError("Unable to download stream info");
    std::string vid = jstr(*stream, "recordUUID").value_or(video_id);
    std::vector<Value> formats;
    formats.push_back(Value::object({
        {"format_id", Value("video")},
        {"url", Value(jstr(*stream, "fallbackPlaySrc").value_or(""))},
        {"ext", Value("mp4")},
        {"vcodec", Value("avc1.640028")},
        {"acodec", Value("mp4a.40.2")},
    }));
    const Value* prevent = jget(*stream, "preventDownload");
    if (prevent && prevent->is_bool() && !prevent->as_bool()) {
        auto mp4 = traverse_obj(*stream, {TravKey::str_key("downloadRecordingInfo"),
                                          TravKey::str_key("downloadInfo"),
                                          TravKey::str_key("mp4URL")});
        if (mp4.is_string() && !mp4.as_string().empty()) {
            formats.push_back(Value::object({
                {"format_id", Value("video")},
                {"url", Value(mp4.as_string())},
                {"ext", Value("mp4")},
                {"vcodec", Value("avc1.640028")},
                {"acodec", Value("mp4a.40.2")},
            }));
        }
        auto audio = traverse_obj(*stream, {TravKey::str_key("downloadRecordingInfo"),
                                            TravKey::str_key("downloadInfo"),
                                            TravKey::str_key("audioURL")});
        if (audio.is_string() && !audio.as_string().empty()) {
            formats.push_back(Value::object({
                {"format_id", Value("audio")},
                {"url", Value(audio.as_string())},
                {"ext", Value("mp3")},
                {"vcodec", Value("none")},
                {"acodec", Value("mp3")},
            }));
        }
    }
    Value fmts = Value::array({});
    for (const auto& f : formats) fmts.as_array().push_back(f);
    std::optional<std::string> uploader_id = jstr(*stream, "ownerUserName");
    if (!uploader_id) uploader_id = jstr(*stream, "ownerId");
    return Value::object({
        {"id", Value(vid)},
        {"title", str_or_null(jstr(*stream, "recordName"))},
        {"description", str_or_null(jstr(*stream, "description"))},
        {"uploader", str_or_null(jstr(*stream, "ownerDisplayName"))},
        {"uploader_id", str_or_null(uploader_id)},
        {"timestamp", [&] { auto c = jstr(*stream, "createTime"); return c ? ll_or_null(unified_timestamp(*c)) : Value(); }()},
        {"duration", [&] { auto n = int_or_none(jval_or_null(jget(*stream, "duration")), 1000); return n ? Value(static_cast<double>(*n)) : Value(); }()},
        {"webpage_url", Value("https://" + subdomain + ".webex.com/recordingservice/sites/" +
                              siteurl + "/recording/playback/" + vid)},
        {"formats", fmts},
    });
IE_END

// ---- radioradicale.py ----
// The subtitles loop is dead code upstream in this yt-dlp version:
// traverse_obj(video, ('subtitles', ..., lambda _, v: url_or_none(v['src'])))
// returns [] because the bare lambda acts as a dict-key filter and
// v['src'] on a string raises (swallowed). TravKey::func_key has the
// same semantics, so the port reproduces the empty subtitles.
IE_CLASS(RadioRadicaleIE, "RadioRadicale",
         R"RE(https?://(?:www\.)?radioradicale\.it/scheda/(?P<id>[0-9]+))RE")
    std::string page_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, page_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value videos_info = search_json(R"(jQuery\.extend\(Drupal\.settings\s*,)", *webpage,
                                    "videos_info", page_id);
    videos_info = traverse_obj(videos_info, {TravKey::str_key("RRscheda")});
    Value videos = traverse_obj(videos_info, {
        TravKey::str_key("playlist"),
        TravKey::func_key([](const Value&, const Value& v) {
            return v.is_object() && jget(v, "sources") != nullptr;
        }),
    });
    std::vector<Value> entries;
    if (videos.is_array()) {
        int idx = 0;
        for (const auto& video : videos.as_array()) {
            std::string video_id = page_id + "-" + std::to_string(idx++);
            std::vector<Value> formats;
            Value subtitles = Value::object({});
            Value srcs = traverse_obj(video, {TravKey::str_key("sources"),
                                              TravKey::ellipsis(),
                                              TravKey::str_key("src")});
            if (srcs.is_array()) {
                for (const auto& u : srcs.as_array()) {
                    if (!u.is_string()) continue;
                    auto ok = url_or_none(u.as_string());
                    if (!ok) continue;
                    auto res = ctx.m3u8_formats_and_subtitles(*ok, video_id);
                    for (const auto& f : res.first) formats.push_back(f);
                    subtitles = merge_subtitles({res.second}, subtitles);
                }
            }
            // Dead-code subtitles loop (see header comment): the same
            // traversal yields [] upstream, so subtitles stay {}.
            Value dead = traverse_obj(video, {TravKey::str_key("subtitles"),
                                              TravKey::ellipsis(),
                                              TravKey::func_key([](const Value&, const Value& v) {
                                                  if (!v.is_object()) return false;
                                                  auto s = jstr(v, "src");
                                                  return s && url_or_none(*s).has_value();
                                              })});
            (void)dead;
            Value fmts = Value::array({});
            for (const auto& f : formats) fmts.as_array().push_back(f);
            entries.push_back(Value::object({
                {"id", Value(video_id)},
                {"title", str_or_null(jstr(video, "title"))},
                {"formats", fmts},
                {"subtitles", subtitles},
            }));
        }
    }
    Value base = Value::object({
        {"id", Value(page_id)},
        {"title", str_or_null(og_search_title(*webpage))},
        {"description", str_or_null(og_search_description(*webpage))},
        {"location", str_or_null(jstr(videos_info, "luogo"))},
    });
    Value ld = search_json_ld(*webpage, page_id, false);
    Value common_info = merge_over(base, ld);
    if (entries.size() == 1) {
        return merge_over(entries[0], common_info);
    }
    Value ents = Value::array({});
    for (const auto& e : entries) ents.as_array().push_back(e);
    return playlist_result(ents, page_id, std::nullopt, std::nullopt, true, common_info);
IE_END

// ---- flickr.py ----
Value flickr_call_api(ExtractContext& ctx, const std::string& method,
                      const std::string& video_id, const std::string& api_key,
                      const std::string& note,
                      const std::optional<std::string>& secret = std::nullopt) {
    std::map<std::string, std::string> query = {
        {"photo_id", video_id},
        {"method", "flickr." + method},
        {"api_key", api_key},
        {"format", "json"},
        {"nojsoncallback", "1"},
    };
    if (secret) query["secret"] = *secret;
    auto data = download_json(ctx.fetch, "https://api.flickr.com/services/rest?", video_id,
                              note, true, std::nullopt, {}, query);
    if (!data) throw ExtractorError("Unable to download " + note);
    if (jstr(*data, "stat") != "ok")
        throw ExtractorError(jstr(*data, "message").value_or("Flickr API error"), true, "", video_id);
    return *data;
}
IE_CLASS(FlickrIE, "Flickr",
         R"RE(https?://(?:www\.|secure\.)?flickr\.com/photos/[\w\-_@]+/(?P<id>\d+))RE")
    std::string video_id = match_id(url).value_or("");
    // The api_key is fetched at runtime from flickr.com (no hardcoded
    // secret in either the Python original or this port).
    auto key_resp = download_json(ctx.fetch, "https://www.flickr.com/hermes_error_beacon.gne",
                                  video_id, "Downloading api key");
    if (!key_resp) throw ExtractorError("Unable to download api key");
    std::string api_key = jstr(*key_resp, "site_key").value_or("");
    auto info_resp = flickr_call_api(ctx, "photos.getInfo", video_id, api_key,
                                     "Downloading video info");
    const Value& video_info = *jget(info_resp, "photo");
    if (jstr(video_info, "media") != "video")
        throw ExtractorError("not a video", true, "", video_id);
    auto streams = flickr_call_api(ctx, "video.getStreamInfo", video_id, api_key,
                                   "Downloading streams info",
                                   jstr(video_info, "secret"));
    const Value* stream_list = nullptr;
    if (const Value* s = jget(streams, "streams")) stream_list = jget(*s, "stream");
    static const std::vector<std::string> kQualities = {
        "288p", "iphone_wifi", "100", "300", "700", "360p", "appletv", "720p", "1080p", "orig"};
    std::vector<Value> formats;
    if (stream_list && stream_list->is_array()) {
        for (const auto& stream : stream_list->as_array()) {
            std::string stream_type = jstr(stream, "type").value_or("");
            formats.push_back(Value::object({
                {"format_id", Value(stream_type)},
                {"url", Value(jstr(stream, "_content").value_or(""))},
                {"quality", Value(static_cast<double>(qualities_quality(kQualities, stream_type)))},
            }));
        }
    }
    const Value* owner = jget(video_info, "owner");
    std::optional<std::string> uploader_id = owner ? jstr(*owner, "nsid") : std::nullopt;
    std::optional<std::string> uploader_path = owner ? jstr(*owner, "path_alias") : std::nullopt;
    if (!uploader_path) uploader_path = uploader_id;
    std::optional<std::string> uploader_url;
    if (uploader_path)
        uploader_url = "https://www.flickr.com/photos/" + *uploader_path + "/";
    std::string license;
    if (auto lic = jstr(video_info, "license")) {
        static const std::map<std::string, std::string> kLicenses = {
            {"0", "All Rights Reserved"},
            {"1", "Attribution-NonCommercial-ShareAlike"},
            {"2", "Attribution-NonCommercial"},
            {"3", "Attribution-NonCommercial-NoDerivs"},
            {"4", "Attribution"},
            {"5", "Attribution-ShareAlike"},
            {"6", "Attribution-NoDerivs"},
            {"7", "No known copyright restrictions"},
            {"8", "United States government work"},
            {"9", "Public Domain Dedication (CC0)"},
            {"10", "Public Domain Work"},
        };
        auto it = kLicenses.find(*lic);
        if (it != kLicenses.end()) license = it->second;
    }
    Value tags = Value::array({});
    if (const Value* t = jget(video_info, "tags")) {
        if (const Value* tag_list = jget(*t, "tag")) {
            if (tag_list->is_array()) {
                for (const auto& tag : tag_list->as_array()) {
                    if (auto c = jstr(tag, "_content")) tags.as_array().push_back(Value(*c));
                }
            }
        }
    }
    Value fmts = Value::array({});
    for (const auto& f : formats) fmts.as_array().push_back(f);
    std::optional<long long> duration;
    if (const Value* v = jget(video_info, "video")) duration = jint_opt(jget(*v, "duration"));
    std::optional<long long> comment_count;
    if (const Value* c = jget(video_info, "comments")) comment_count = jint_opt(jget(*c, "_content"));
    std::optional<std::string> flickr_title;
    std::optional<std::string> flickr_desc;
    if (const Value* t = jget(video_info, "title")) flickr_title = jstr(*t, "_content");
    if (const Value* d = jget(video_info, "description")) flickr_desc = jstr(*d, "_content");
    return Value::object({
        {"id", Value(video_id)},
        {"title", str_or_null(flickr_title)},
        {"description", str_or_null(flickr_desc)},
        {"formats", fmts},
        {"timestamp", [&] { auto d = jstr(video_info, "dateuploaded"); return d ? ll_or_null(int_or_none(*d)) : Value(); }()},
        {"duration", duration ? Value(static_cast<double>(*duration)) : Value()},
        {"uploader_id", str_or_null(uploader_id)},
        {"uploader", str_or_null(owner ? jstr(*owner, "realname") : std::nullopt)},
        {"uploader_url", str_or_null(uploader_url)},
        {"comment_count", comment_count ? Value(static_cast<double>(*comment_count)) : Value()},
        {"view_count", [&] { auto v = jstr(video_info, "views"); return v ? ll_or_null(int_or_none(*v)) : Value(); }()},
        {"tags", tags},
        {"license", license.empty() ? Value() : Value(license)},
    });
IE_END

// ---- hbo.py / cinemax.py ----
// HBOBaseIE._extract_info. Note the upstream quirk reproduced here:
// xpath_element(video_data, 'videos', 'sources', True) returns the
// <videos> element itself; iterating it yields its <sources> child,
// whose tag is 'sources' and whose direct text is whitespace, so the
// else-branch emits {format_id: 'http-sources', url: '\n', ...}.
Value hbo_extract_info(ExtractContext& ctx, const std::string& url,
                       const std::string& display_id) {
    auto doc = download_xml_doc(ctx.fetch, url, display_id, true, false);
    if (!doc) throw ExtractorError("Unable to download video info");
    const XmlNode& video_data = doc->first;
    auto video_id = video_data.xpath_text({"id"});
    if (!video_id) throw ExtractorError("Unable to extract video ID");
    std::string episode_title = video_data.xpath_text({"title"}).value_or("");
    std::string title = episode_title;
    auto series = video_data.xpath_text({"program"});
    if (series) title = *series + " - " + title;
    static const std::map<std::string, std::pair<int, int>> kFormatsInfo = {
        {"pro7", {1280, 720}}, {"1920", {1280, 720}}, {"pro6", {768, 432}},
        {"640", {768, 432}}, {"pro5", {640, 360}}, {"highwifi", {640, 360}},
        {"high3g", {640, 360}}, {"medwifi", {400, 224}}, {"med3g", {400, 224}},
    };
    std::vector<Value> formats;
    const XmlNode* videos = video_data.find_child("videos");
    if (videos) {
        for (const auto& source : videos->children) {
            if (source.tag == "size") {
                auto path = source.xpath_text({".//path"});
                if (!path) continue;
                auto width_attr = source.attr("width");
                std::string width = width_attr.value_or("");
                auto it = kFormatsInfo.find(width);
                std::optional<int> height = it == kFormatsInfo.end() ? std::nullopt
                                                                     : std::optional<int>(it->second.second);
                Value fmt = Value::object({
                    {"url", Value(*path)},
                    {"format_id", Value(height ? ("http-" + std::to_string(*height) + "p")
                                              : std::string("http"))},
                    {"width", it == kFormatsInfo.end() ? Value() : Value(static_cast<double>(it->second.first))},
                    {"height", height ? Value(static_cast<double>(*height)) : Value()},
                });
                try {
                    std::regex rtmp_re(R"(^(rtmpe?://[^/]+/(.+))/(mp4:.+)$)");
                    std::smatch m;
                    if (std::regex_match(*path, m, rtmp_re)) {
                        std::string fid = jstr(fmt, "format_id").value_or("http");
                        size_t pos = fid.find("http");
                        if (pos != std::string::npos) fid.replace(pos, 4, "rtmp");
                        fmt.set("url", Value(m[1].str()));
                        fmt.set("play_path", Value(m[3].str()));
                        fmt.set("app", Value(m[2].str()));
                        fmt.set("ext", Value("flv"));
                        fmt.set("format_id", Value(fid));
                    }
                } catch (const std::regex_error&) {
                }
                formats.push_back(fmt);
            } else {
                // Python ElementTree .text: text before the first child
                // only (XmlNode.text concatenates all direct text).
                std::string video_url = source.text_before;
                if (video_url.empty()) continue;
                auto replace_tar = [](const std::string& u, const std::string& suffix) {
                    size_t p = u.find(".tar");
                    return p == std::string::npos ? u : u.substr(0, p) + suffix;
                };
                if (source.tag == "tarball") {
                    M3u8Opts o;
                    o.ext = "mp4";
                    o.entry_protocol = "m3u8_native";
                    o.m3u8_id = "hls";
                    o.fatal = false;
                    auto res = ctx.m3u8_formats_and_subtitles(
                        replace_tar(video_url, "/base_index_w8.m3u8"), *video_id, o);
                    for (const auto& f : res.first) formats.push_back(f);
                } else if (source.tag == "hls") {
                    M3u8Opts o;
                    o.ext = "mp4";
                    o.entry_protocol = "m3u8_native";
                    o.m3u8_id = "hls";
                    o.fatal = false;
                    auto res = ctx.m3u8_formats_and_subtitles(
                        replace_tar(video_url, "/base_index.m3u8"), *video_id, o);
                    for (auto f : res.first) {
                        const Value* vc = jget(f, "vcodec");
                        const Value* tbr = jget(f, "tbr");
                        if (vc && vc->is_string() && vc->as_string() == "none" &&
                            (!tbr || tbr->is_null())) {
                            auto fu = jstr(f, "url");
                            if (fu) {
                                auto tb = rx_opt(ctx, {R"(-(\d+)k/)"}, *fu, "tbr");
                                if (tb) {
                                    if (auto n = int_or_none(*tb))
                                        f.set("tbr", Value(static_cast<double>(*n)));
                                }
                            }
                        }
                        formats.push_back(f);
                    }
                } else if (source.tag == "dash") {
                    ManifestOpts o;
                    o.mpd_id = "dash";
                    o.fatal = false;
                    for (const auto& f : ctx.mpd_formats_and_subtitles(
                             replace_tar(video_url, "/manifest.mpd"), *video_id, o).first)
                        formats.push_back(f);
                } else {
                    auto it = kFormatsInfo.find(source.tag);
                    formats.push_back(Value::object({
                        {"format_id", Value("http-" + source.tag)},
                        {"url", Value(video_url)},
                        {"width", it == kFormatsInfo.end() ? Value() : Value(static_cast<double>(it->second.first))},
                        {"height", it == kFormatsInfo.end() ? Value() : Value(static_cast<double>(it->second.second))},
                    }));
                }
            }
        }
    }
    Value thumbnails = Value::array({});
    const XmlNode* card_sizes = video_data.find_child("titleCardSizes");
    if (card_sizes) {
        for (const auto& size : card_sizes->children) {
            auto path = size.xpath_text({"path"});
            if (!path) continue;
            auto width = size.attr("width");
            auto w = width ? int_or_none(*width) : std::nullopt;
            thumbnails.as_array().push_back(Value::object({
                {"id", w ? Value(static_cast<double>(*w)) : Value()},
                {"url", Value(*path)},
                {"width", w ? Value(static_cast<double>(*w)) : Value()},
            }));
        }
    }
    Value subtitles = Value();
    if (auto caption_url = video_data.xpath_text({"captionUrl"})) {
        subtitles = Value::object({{"en", Value::array({Value::object({
            {"url", Value(*caption_url)}, {"ext", Value("ttml")}})})}});
    }
    Value fmts = Value::array({});
    for (const auto& f : formats) fmts.as_array().push_back(f);
    return Value::object({
        {"id", Value(*video_id)},
        {"title", Value(title)},
        {"duration", [&] { auto d = video_data.xpath_text({"duration/tv14"}); return d ? num_or_null(parse_duration(*d)) : Value(); }()},
        {"series", series ? Value(*series) : Value()},
        {"episode", Value(episode_title)},
        {"formats", fmts},
        {"thumbnails", thumbnails},
        {"subtitles", subtitles},
    });
}

IE_CLASS(HBOIE, "HBO",
         R"RE(https?://(?:www\.)?hbo\.com/(?:video|embed)(?:/[^/]+)*/(?P<id>[^/?#]+))RE")
    std::string display_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    auto state = html_rx_opt(ctx, {R"RE(data-state="(\{.+?\})")RE"}, *webpage, "state");
    if (!state) throw ExtractorError("Unable to extract state");
    auto state_json = parse_json_ie(*state, display_id);
    if (!state_json) throw ExtractorError("Unable to parse state");
    auto location = traverse_obj(*state_json, {TravKey::str_key("video"),
                                              TravKey::str_key("locationUrl")});
    if (!location.is_string()) throw ExtractorError("Unable to extract locationUrl");
    return hbo_extract_info(ctx, urljoin(url, location.as_string()).value_or(url), display_id);
IE_END

// Cinemax is _WORKING=False upstream; registered anyway (group20 DW
// precedent — C++ dispatch ignores working()).
IE_CLASS(CinemaxIE, "Cinemax",
         R"RE(https?://(?:www\.)?cinemax\.com/(?P<path>[^/]+/video/[0-9a-z-]+-(?P<id>\d+)))RE")
    auto m = match_valid_url(url);
    std::string path = m.first.count("path") ? m.first.at("path") : "";
    std::string video_id = m.first.count("id") ? m.first.at("id") : "";
    Value info = hbo_extract_info(ctx, "https://www.cinemax.com/" + path + ".xml", video_id);
    info.set("id", Value(video_id));
    return info;
IE_END

// ---- floatplane.py / sauceplus.py ----
// FloatplaneIE/SaucePlusIE _real_initialize cookie checks (sails.sid /
// __Host-sp-sess) are omitted: the injected fetcher has no cookie jar,
// like VTM/CuriosityStream before. Login-gated content will fail at
// the API with an auth error instead.
struct FloatplaneParams {
    std::string base_url;
    bool impersonate = false;  // SaucePlus only
};
std::string fp_hex(const std::string& s) {
    static const char* kHex = "0123456789abcdef";
    std::string out;
    out.reserve(s.size() * 2);
    for (unsigned char c : s) {
        out += kHex[c >> 4];
        out += kHex[c & 0xf];
    }
    return out;
}
Value floatplane_extract(ExtractContext& ctx, const std::string& url,
                         const FloatplaneParams& p) {
    std::string post_id = [&] {
        // _match_id needs the caller's _VALID_URL; callers pass the id
        // via the URL's last path segment instead.
        size_t q = url.find_first_of("?#");
        std::string clean = q == std::string::npos ? url : url.substr(0, q);
        size_t slash = clean.rfind('/');
        return slash == std::string::npos ? clean : clean.substr(slash + 1);
    }();
    auto post_data = download_json(ctx.fetch, p.base_url + "/api/v3/content/post",
                                   post_id, "Downloading post data", true, std::nullopt, {},
                                   {{"id", post_id}});
    if (!post_data) throw ExtractorError("Unable to download post data");
    bool has_media = false;
    if (const Value* md = jget(*post_data, "metadata")) {
        for (const char* k : {"hasVideo", "hasAudio"}) {
            const Value* v = jget(*md, k);
            if (v && v->is_bool() && v->as_bool()) has_media = true;
        }
    }
    if (!has_media)
        throw ExtractorError("Post does not contain a video or audio track", true, "", post_id);
    std::optional<std::string> uploader_url;
    if (const Value* creator = jget(*post_data, "creator")) {
        if (auto un = jstr(*creator, "urlname"))
            uploader_url = p.base_url + "/channel/" + *un + "/home";
    }
    std::optional<std::string> channel_url;
    if (uploader_url) {
        if (const Value* channel = jget(*post_data, "channel")) {
            if (auto un = jstr(*channel, "urlname"))
                channel_url = urljoin(*uploader_url + "/", *un);
        }
    }
    Value common_info = Value::object({
        {"uploader_url", str_or_null(uploader_url)},
        {"channel_url", str_or_null(channel_url)},
        {"availability", Value(availability(std::nullopt, std::nullopt, true).value_or("subscriber_only"))},
    });
    auto set_common = [&](const std::string& key, const std::vector<std::string>& path,
                          std::function<std::optional<Value>(const Value&)> conv) {
        Value v = *post_data;
        for (const auto& seg : path) {
            const Value* next = jget(v, seg);
            if (!next) return;
            v = *next;
        }
        if (auto r = conv(v)) common_info.set(key, *r);
    };
    set_common("uploader", {"creator", "title"}, [](const Value& v) -> std::optional<Value> {
        return v.is_string() ? std::optional<Value>(Value(v.as_string())) : std::nullopt;
    });
    set_common("uploader_id", {"creator", "id"}, [](const Value& v) -> std::optional<Value> {
        return v.is_string() ? std::optional<Value>(Value(v.as_string())) : std::nullopt;
    });
    set_common("channel", {"channel", "title"}, [](const Value& v) -> std::optional<Value> {
        return v.is_string() ? std::optional<Value>(Value(v.as_string())) : std::nullopt;
    });
    set_common("channel_id", {"channel", "id"}, [](const Value& v) -> std::optional<Value> {
        return v.is_string() ? std::optional<Value>(Value(v.as_string())) : std::nullopt;
    });
    set_common("release_timestamp", {"releaseDate"}, [](const Value& v) -> std::optional<Value> {
        if (!v.is_string()) return std::nullopt;
        auto ts = parse_iso8601(v.as_string());
        return ts ? std::optional<Value>(Value(static_cast<double>(*ts))) : std::nullopt;
    });
    std::vector<Value> items;
    std::vector<const Value*> media_list;
    for (const char* key : {"videoAttachments", "audioAttachments"}) {
        if (const Value* arr = jget(*post_data, key)) {
            if (arr->is_array()) {
                for (const auto& m : arr->as_array()) media_list.push_back(&m);
            }
        }
    }
    std::map<std::string, std::string> headers = {
        {"Origin", p.base_url}, {"Referer", p.base_url + "/"},
    };
    for (const Value* media : media_list) {
        std::string media_id = jstr(*media, "id").value_or("");
        std::string media_typ = jstr(*media, "type").value_or("video");
        auto stream = download_json(ctx.fetch, p.base_url + "/api/v3/delivery/info",
                                    media_id, "Downloading " + media_typ + " stream data",
                                    true, std::nullopt, {},
                                    {{"scenario", "onDemand"}, {"entityId", media_id}});
        if (!stream) throw ExtractorError("Unable to download stream data");
        auto metadata = download_json(ctx.fetch, p.base_url + "/api/v3/content/" + media_typ,
                                      media_id, "Downloading " + media_typ + " metadata",
                                      false, std::nullopt, {},
                                      {{"id", media_id}});
        std::optional<std::string> cdn_base_url;
        if (const Value* groups = jget(*stream, "groups")) {
            if (groups->is_array() && !groups->as_array().empty()) {
                const Value& g0 = groups->as_array()[0];
                if (const Value* origins = jget(g0, "origins")) {
                    if (origins->is_array()) {
                        for (const auto& o : origins->as_array()) {
                            if (auto u = jstr(o, "url")) {
                                if (url_or_none(*u)) { cdn_base_url = *u; break; }
                            }
                        }
                    }
                }
            }
        }
        if (!cdn_base_url) throw ExtractorError("Unable to extract cdn base url", false, "", media_id);
        std::vector<Value> formats;
        const Value* variants = nullptr;
        if (const Value* groups = jget(*stream, "groups")) {
            if (groups->is_array() && !groups->as_array().empty())
                variants = jget(groups->as_array()[0], "variants");
        }
        if (variants && variants->is_array()) {
            for (const auto& variant : variants->as_array()) {
                if (!variant.is_object()) continue;
                auto vurl = jstr(variant, "url");
                if (!vurl || vurl->empty()) continue;
                std::string format_url = urljoin(*cdn_base_url, *vurl).value_or("");
                std::optional<std::string> format_id = jstr(variant, "name");
                std::optional<std::string> m3u8_data;
                std::optional<std::string> hls_key_hex;
                if (p.impersonate) {
                    auto page = ctx.fetch(FetchRequest{format_url});
                    if (!page) continue;
                    m3u8_data = page->content;
                    auto key_url = rx_opt(ctx, {R"RE(#EXT-X-KEY:METHOD=AES-128,URI="(https?://[^"]+)")RE"},
                                          *m3u8_data, "HLS AES key URI");
                    if (key_url) {
                        auto key_resp = ctx.fetch(FetchRequest{*key_url});
                        if (key_resp) hls_key_hex = fp_hex(key_resp->content);
                    }
                }
                Value fmt = Value::object({});
                auto set_f = [&](const std::string& key, const std::vector<std::string>& path,
                                 std::function<std::optional<Value>(const Value&)> conv) {
                    Value v = variant;
                    for (const auto& seg : path) {
                        const Value* next = jget(v, seg);
                        if (!next) return;
                        v = *next;
                    }
                    if (auto r = conv(v)) fmt.set(key, *r);
                };
                set_f("format_note", {"label"}, [](const Value& v) -> std::optional<Value> {
                    return v.is_string() ? std::optional<Value>(Value(v.as_string())) : std::nullopt;
                });
                set_f("width", {"meta", "video", "width"}, [](const Value& v) -> std::optional<Value> {
                    auto n = int_or_none(v);
                    return n ? std::optional<Value>(Value(static_cast<double>(*n))) : std::nullopt;
                });
                set_f("height", {"meta", "video", "height"}, [](const Value& v) -> std::optional<Value> {
                    auto n = int_or_none(v);
                    return n ? std::optional<Value>(Value(static_cast<double>(*n))) : std::nullopt;
                });
                set_f("vcodec", {"meta", "video", "codec"}, [](const Value& v) -> std::optional<Value> {
                    return v.is_string() ? std::optional<Value>(Value(v.as_string())) : std::nullopt;
                });
                set_f("acodec", {"meta", "audio", "codec"}, [](const Value& v) -> std::optional<Value> {
                    return v.is_string() ? std::optional<Value>(Value(v.as_string())) : std::nullopt;
                });
                set_f("vbr", {"meta", "video", "bitrate", "average"}, [](const Value& v) -> std::optional<Value> {
                    auto n = int_or_none(v, 1000);
                    return n ? std::optional<Value>(Value(static_cast<double>(*n))) : std::nullopt;
                });
                set_f("abr", {"meta", "audio", "bitrate", "average"}, [](const Value& v) -> std::optional<Value> {
                    auto n = int_or_none(v, 1000);
                    return n ? std::optional<Value>(Value(static_cast<double>(*n))) : std::nullopt;
                });
                set_f("audio_channels", {"meta", "audio", "channelCount"}, [](const Value& v) -> std::optional<Value> {
                    auto n = int_or_none(v);
                    return n ? std::optional<Value>(Value(static_cast<double>(*n))) : std::nullopt;
                });
                set_f("fps", {"meta", "video", "fps"}, [](const Value& v) -> std::optional<Value> {
                    auto n = float_or_none(v);
                    return n ? std::optional<Value>(Value(*n)) : std::nullopt;
                });
                std::string before = format_url;
                size_t chunk = before.find("/chunk.m3u8");
                if (chunk != std::string::npos) before = before.substr(0, chunk);
                auto ext = determine_ext(before, "mp4");
                fmt.set("url", Value(format_url));
                fmt.set("ext", Value(ext.value_or("mp4")));
                fmt.set("format_id", format_id ? Value(*format_id) : Value());
                fmt.set("hls_media_playlist_data", m3u8_data ? Value(*m3u8_data) : Value());
                if (hls_key_hex) {
                    fmt.set("hls_aes", Value::object({{"key", Value(*hls_key_hex)}}));
                } else {
                    fmt.set("hls_aes", Value());
                }
                formats.push_back(fmt);
            }
        }
        Value subtitles = Value::object({});
        Value automatic_captions = Value::object({});
        if (metadata) {
            if (const Value* tracks = jget(*metadata, "textTracks")) {
                if (tracks->is_array()) {
                    for (const auto& sub : tracks->as_array()) {
                        if (!sub.is_object()) continue;
                        auto src = jstr(sub, "src");
                        if (!src || !url_or_none(*src)) continue;
                        std::string lang = jstr(sub, "language").value_or("en");
                        Value entry = Value::object({{"url", Value(*src)}});
                        const Value* gen = jget(sub, "generated");
                        bool generated = gen && gen->is_bool() && gen->as_bool();
                        Value* arr = (generated ? automatic_captions : subtitles).find(lang);
                        if (!arr) {
                            (generated ? automatic_captions : subtitles).set(lang, Value::array({}));
                            arr = (generated ? automatic_captions : subtitles).find(lang);
                        }
                        arr->as_array().push_back(entry);
                    }
                }
            }
        }
        Value item = common_info.deep_copy();
        item.set("id", Value(media_id));
        if (metadata) {
            if (auto t = jstr(*metadata, "title")) item.set("title", Value(*t));
            if (auto d = jint_opt(jget(*metadata, "duration")))
                item.set("duration", Value(static_cast<double>(*d)));
            if (const Value* th = jget(*metadata, "thumbnail")) {
                if (auto p = jstr(*th, "path")) {
                    if (auto ok = url_or_none(*p)) item.set("thumbnail", Value(*ok));
                }
            }
        }
        Value fmts = Value::array({});
        for (const auto& f : formats) fmts.as_array().push_back(f);
        item.set("formats", fmts);
        item.set("subtitles", subtitles);
        item.set("automatic_captions", automatic_captions);
        items.push_back(item);
    }
    Value post_info = common_info.deep_copy();
    post_info.set("id", Value(post_id));
    post_info.set("display_id", Value(post_id));
    if (auto t = jstr(*post_data, "title")) post_info.set("title", Value(*t));
    if (auto txt = jstr(*post_data, "text")) {
        if (auto c = clean_html(txt)) post_info.set("description", Value(*c));
    }
    for (const char* k : {"likes", "dislikes", "comments"}) {
        std::string key = k == std::string("likes") ? "like_count"
                        : k == std::string("dislikes") ? "dislike_count" : "comment_count";
        if (auto n = jint_opt(jget(*post_data, k)))
            post_info.set(key, Value(static_cast<double>(*n)));
    }
    if (const Value* th = jget(*post_data, "thumbnail")) {
        if (auto p = jstr(*th, "path")) {
            if (auto ok = url_or_none(*p)) post_info.set("thumbnail", Value(*ok));
        }
    }
    Value hdrs = Value::object({});
    for (const auto& kv : headers) hdrs.set(kv.first, Value(kv.second));
    post_info.set("http_headers", hdrs);
    if (items.size() > 1) {
        Value ents = Value::array({});
        for (const auto& it : items) ents.as_array().push_back(it);
        return playlist_result(ents, post_id, std::nullopt, std::nullopt, false, post_info);
    }
    if (items.empty()) throw ExtractorError("No video or audio attachments found", true, "", post_id);
    return merge_over(post_info, items[0]);
}

IE_CLASS(FloatplaneIE, "Floatplane",
         R"RE(https?://(?:(?:www|beta)\.)?floatplane\.com/post/(?P<id>\w+))RE")
    return floatplane_extract(ctx, url, {"https://www.floatplane.com", false});
IE_END

IE_CLASS(SaucePlusIE, "SaucePlus",
         R"RE(https?://(?:(?:www|beta)\.)?sauceplus\.com/post/(?P<id>\w+))RE")
    return floatplane_extract(ctx, url, {"https://www.sauceplus.com", true});
IE_END

// FloatplaneChannelBaseIE._real_extract (eager paging: OnDemandPagedList
// is lazy in Python; the C++ port fetches pages until one is empty).
Value floatplane_channel_extract(ExtractContext& ctx, const std::string& creator,
                                 const std::string& channel,
                                 const std::string& base_url, const std::string& result_ie,
                                 long long page_size) {
    std::string display_id = join_nonempty({creator, channel}, "/");
    auto creator_resp = download_json(ctx.fetch, base_url + "/api/v3/creator/named",
                                      display_id, std::nullopt, true, std::nullopt, {},
                                      {{"creatorURL[0]", creator}});
    if (!creator_resp || !creator_resp->is_array() || creator_resp->as_array().empty())
        throw ExtractorError("Unable to download creator data");
    const Value& creator_data = creator_resp->as_array()[0];
    Value channel_data = Value::object({});
    if (const Value* channels = jget(creator_data, "channels")) {
        if (channels->is_array()) {
            for (const auto& c : channels->as_array()) {
                if (jstr(c, "urlname") == channel) { channel_data = c; break; }
            }
        }
    }
    std::string creator_id = jstr(creator_data, "id").value_or("");
    std::optional<std::string> channel_id = jstr(channel_data, "id");
    std::vector<Value> entries;
    for (long long page = 0;; ++page) {
        std::map<std::string, std::string> query = {
            {"id", creator_id},
            {"limit", std::to_string(page_size)},
            {"fetchAfter", std::to_string(page * page_size)},
        };
        if (channel_id) query["channel"] = *channel_id;
        auto page_data = download_json(ctx.fetch, base_url + "/api/v3/content/creator",
                                       display_id, "Downloading page " + std::to_string(page + 1),
                                       true, std::nullopt, {}, query);
        if (!page_data || !page_data->is_array() || page_data->as_array().empty()) break;
        for (const auto& post : page_data->as_array()) {
            std::string pid = jstr(post, "id").value_or("");
            std::optional<long long> ts;
            if (auto rd = jstr(post, "releaseDate")) ts = parse_iso8601(*rd);
            entries.push_back(url_result(base_url + "/post/" + pid, result_ie, pid,
                                         jstr(post, "title"),
                                         false,
                                         Value::object({{"release_timestamp",
                                                         ts ? Value(static_cast<double>(*ts)) : Value()}})));
        }
    }
    Value ents = Value::array({});
    for (const auto& e : entries) ents.as_array().push_back(e);
    std::optional<std::string> title = jstr(channel_data, "title");
    if (!title) title = jstr(creator_data, "title");
    std::optional<std::string> desc = jstr(channel_data, "about");
    if (!desc) desc = jstr(creator_data, "about");
    return playlist_result(ents, display_id, title, desc);
}

IE_CLASS(FloatplaneChannelIE, "FloatplaneChannel",
         R"RE(https?://(?:(?:www|beta)\.)?floatplane\.com/channel/(?P<id>[\w-]+)/home(?:/(?P<channel>[\w-]+))?)RE")
    auto m = match_valid_url(url);
    return floatplane_channel_extract(ctx, m.first.count("id") ? m.first.at("id") : "",
                                      m.first.count("channel") ? m.first.at("channel") : "",
                                      "https://www.floatplane.com", "Floatplane", 20);
IE_END

IE_CLASS(SaucePlusChannelIE, "SaucePlusChannel",
         R"RE(https?://(?:(?:www|beta)\.)?sauceplus\.com/channel/(?P<id>[\w-]+)/home(?:/(?P<channel>[\w-]+))?)RE")
    auto m = match_valid_url(url);
    return floatplane_channel_extract(ctx, m.first.count("id") ? m.first.at("id") : "",
                                      m.first.count("channel") ? m.first.at("channel") : "",
                                      "https://www.sauceplus.com", "SaucePlus", 20);
IE_END

// ---- rentv.py ----
// RENTVIE and RENTVArticleIE are _WORKING=False upstream; registered
// anyway (group20 DW precedent — C++ dispatch ignores working()).
IE_CLASS(RENTVIE, "RENTV",
         R"RE((?:rentv:|https?://(?:www\.)?ren\.tv/(?:player|video/epizod)/)(?P<id>\d+))RE")
    std::string video_id = match_id(url).value_or("");
    auto webpage = ctx.webpage("http://ren.tv/player/" + video_id, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    auto config_s = rx_opt(ctx, {R"(config\s*=\s*(\{.+)\s*;)"}, *webpage, "config");
    if (!config_s) throw ExtractorError("Unable to extract config");
    auto config = parse_json_ie(*config_s, video_id);
    if (!config) throw ExtractorError("Unable to parse config");
    std::string title = jstr(*config, "title").value_or("");
    std::vector<Value> formats;
    if (const Value* srcs = jget(*config, "src")) {
        if (srcs->is_array()) {
            for (const auto& video : srcs->as_array()) {
                auto src = jstr(video, "src");
                if (!src) continue;
                auto ok = url_or_none(*src);
                if (!ok) continue;
                auto ext = determine_ext(*ok);
                if (ext && *ext == "m3u8") {
                    M3u8Opts o;
                    o.ext = "mp4";
                    o.entry_protocol = "m3u8_native";
                    o.m3u8_id = "hls";
                    o.fatal = false;
                    auto res = ctx.m3u8_formats_and_subtitles(*ok, video_id, o);
                    for (const auto& f : res.first) formats.push_back(f);
                } else {
                    formats.push_back(Value::object({{"url", Value(*ok)}}));
                }
            }
        }
    }
    Value fmts = Value::array({});
    for (const auto& f : formats) fmts.as_array().push_back(f);
    return Value::object({
        {"id", Value(video_id)},
        {"title", Value(title)},
        {"description", str_or_null(jstr(*config, "description"))},
        {"thumbnail", str_or_null(jstr(*config, "image"))},
        {"duration", [&] { auto d = jint_opt(jget(*config, "duration")); return d ? Value(static_cast<double>(*d)) : Value(); }()},
        {"timestamp", [&] { auto d = jint_opt(jget(*config, "date")); return d ? Value(static_cast<double>(*d)) : Value(); }()},
        {"formats", fmts},
    });
IE_END

IE_CLASS(RENTVArticleIE, "RENTVArticle",
         R"RE(https?://(?:www\.)?ren\.tv/novosti/\d{4}-\d{2}-\d{2}/(?P<id>[^/?#]+))RE")
    std::string display_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    auto settings_s = rx_opt(ctx, {R"(jQuery\.extend\(Drupal\.settings\s*,\s*(\{.+?\})\);)"},
                             *webpage, "drupal settings");
    if (!settings_s) throw ExtractorError("Unable to extract drupal settings");
    auto settings = parse_json_ie(*settings_s, display_id);
    if (!settings) throw ExtractorError("Unable to parse drupal settings");
    std::vector<Value> entries;
    if (const Value* jw = jget(*settings, "ren_jwplayer")) {
        if (jw->is_object()) {
            for (const auto& kv : jw->as_object()) {
                const Value& profile = kv.second;
                if (!profile.is_object()) continue;
                const Value* mid = jget(profile, "mediaid");
                if (!mid) continue;
                std::string media_id = mid->is_string() ? mid->as_string()
                    : mid->is_number() ? std::to_string(static_cast<long long>(mid->as_number()))
                    : "";
                if (media_id.empty()) continue;
                entries.push_back(url_result("rentv:" + media_id, std::string("RENTV"), media_id));
            }
        }
    }
    Value ents = Value::array({});
    for (const auto& e : entries) ents.as_array().push_back(e);
    return playlist_result(ents, display_id);
IE_END

// ---- screencast.py ----
IE_CLASS(ScreencastIE, "Screencast",
         R"RE(https?://(?:www\.)?screencast\.com/t/(?P<id>[a-zA-Z0-9]+))RE")
    std::string video_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::optional<std::string> video_url = html_rx_opt(
        ctx, {R"RE(<embed name="Video".*?src="([^"]+)")RE"}, *webpage, "QuickTime embed");
    if (!video_url) {
        std::optional<std::string> flash_vars_s = html_rx_opt(
            ctx, {R"RE(<param name="flashVars" value="([^"]+)")RE"}, *webpage, "flash vars");
        if (!flash_vars_s) {
            flash_vars_s = html_rx_opt(
                ctx, {R"RE(<param name="initParams" value="([^"]+)")RE"}, *webpage, "flash vars");
            if (flash_vars_s) {
                std::string s = *flash_vars_s;
                std::replace(s.begin(), s.end(), ',', '&');
                flash_vars_s = s;
            }
        }
        if (flash_vars_s) {
            auto qs = parse_qs(*flash_vars_s);
            const auto* content = qs.get("content");
            if (content && !content->empty()) {
                std::string quoted = url_quote((*content)[0]);
                size_t p = quoted.find("http%3A");
                if (p != std::string::npos) quoted.replace(p, 7, "http:");
                video_url = quoted;
            }
        }
    }
    if (!video_url) {
        auto meta = html_search_meta({"og:video"}, *webpage);
        if (meta) {
            video_url = rx_opt(ctx, {R"(src=(.*?)(?:$|&))"}, *meta, "meta tag video URL");
        }
    }
    if (!video_url) {
        video_url = html_rx_opt(
            ctx, {R"RE(MediaContentUrl["']\s*:["'](?P<url>(?:(?!"|').)+)["'])RE"},
            *webpage, "video url");
    }
    if (!video_url) {
        video_url = html_search_meta({"og:video"}, *webpage);
    }
    if (!video_url) throw ExtractorError("Cannot find video", false, "", video_id);
    std::optional<std::string> title = og_search_title(*webpage);
    if (!title) {
        title = rx_opt(ctx, {R"(<b>Title:</b> ([^<]+)</div>)",
                             R"(class="tabSeperator">></span><span class="tabText">(.+?)<)",
                             R"(<title>([^<]+)</title>)"}, *webpage, "title");
    }
    std::optional<std::string> description = og_search_description(*webpage);
    if (!description) description = html_search_meta({"description"}, *webpage);
    return Value::object({
        {"id", Value(video_id)},
        {"url", Value(*video_url)},
        {"title", str_or_null(title)},
        {"description", str_or_null(description)},
        {"thumbnail", str_or_null(og_search_thumbnail(*webpage))},
    });
IE_END

// ---- hearthisat.py ----
IE_CLASS(HearThisAtIE, "HearThisAt",
         R"RE(https?://(?:www\.)?hearthis\.at/(?P<artist>[^/?#]+)/(?P<title>[\w.-]+))RE")
    auto m = match_valid_url(url);
    std::string artist = m.first.count("artist") ? m.first.at("artist") : "";
    std::string title_part = m.first.count("title") ? m.first.at("title") : "";
    std::string display_id = artist + " - " + title_part;
    std::string api_url = url;
    {
        size_t p = api_url.find("www.");
        if (p != std::string::npos) api_url.erase(p, 4);
    }
    {
        size_t p = api_url.find("hearthis.at");
        if (p != std::string::npos) api_url.replace(p, 11, "api-v2.hearthis.at");
    }
    auto data = download_json(ctx.fetch, api_url, display_id);
    if (!data) throw ExtractorError("Unable to download track info");
    long long track_id = 0;
    if (const Value* idv = jget(*data, "id")) {
        if (idv->is_number()) track_id = static_cast<long long>(idv->as_number());
        else if (idv->is_string()) track_id = std::stoll(idv->as_string());
    }
    std::string title = "";
    if (const Value* user = jget(*data, "user")) {
        if (auto un = jstr(*user, "username")) title = *un + " - ";
    }
    title += jstr(*data, "title").value_or("");
    std::optional<std::string> thumbnail = jstr(*data, "artwork_url");
    if (!thumbnail) thumbnail = jstr(*data, "thumb");
    std::vector<Value> formats;
    if (auto mp3 = jstr(*data, "stream_url")) {
        formats.push_back(Value::object({
            {"format_id", Value("mp3")},
            {"vcodec", Value("none")},
            {"acodec", Value("mp3")},
            {"url", Value(*mp3)},
            {"ext", Value("mp3")},
        }));
    }
    if (auto dl = jstr(*data, "download_url")) {
        auto ext = determine_ext(jstr(*data, "download_filename").value_or(""));
        static const std::set<std::string> kKnown = {
            "3gp", "aac", "flv", "m4a", "mp3", "mp4", "ogg", "wav", "webm",
        };
        if (ext && kKnown.count(*ext)) {
            formats.push_back(Value::object({
                {"format_id", Value(*ext)},
                {"vcodec", Value("none")},
                {"ext", Value(*ext)},
                {"url", Value(*dl)},
                {"acodec", Value(*ext)},
                {"quality", Value(2.0)},
            }));
        }
    }
    Value fmts = Value::array({});
    for (const auto& f : formats) fmts.as_array().push_back(f);
    return Value::object({
        {"id", Value(std::to_string(track_id))},
        {"display_id", Value(display_id)},
        {"title", Value(title)},
        {"formats", fmts},
        {"thumbnail", str_or_null(thumbnail)},
        {"description", str_or_null(jstr(*data, "description"))},
        {"duration", [&] { auto d = jstr(*data, "duration"); return d ? ll_or_null(str_to_int(*d)) : Value(); }()},
        {"timestamp", [&] { const Value* t = jget(*data, "release_timestamp"); if (!t) return Value(); if (t->is_number()) return ll_or_null(static_cast<long long>(t->as_number())); if (t->is_string()) return ll_or_null(str_to_int(*t)); return Value(); }()},
        {"view_count", [&] { auto v = jstr(*data, "playback_count"); return v ? ll_or_null(str_to_int(*v)) : Value(); }()},
        {"genre", str_or_null(jstr(*data, "genre"))},
    });
IE_END

// ---- infoq.py ----
Value infoq_cf_auth(ExtractContext& ctx, const std::string& webpage) {
    auto policy = rx_fatal(ctx, {R"(InfoQConstants\.scp\s*=\s*'([^']+)')"}, webpage, "policy");
    auto signature = rx_fatal(ctx, {R"(InfoQConstants\.scs\s*=\s*'([^']+)')"}, webpage, "signature");
    auto key_pair_id = rx_fatal(ctx, {R"(InfoQConstants\.sck\s*=\s*'([^']+)')"}, webpage, "key-pair-id");
    return Value::object({
        {"Policy", Value(policy)},
        {"Signature", Value(signature)},
        {"Key-Pair-Id", Value(key_pair_id)},
    });
}
IE_CLASS(InfoQIE, "InfoQ",
         R"RE(https?://(?:www\.)?infoq\.com/(?:[^/]+/)+(?P<id>[^/]+))RE")
    std::string video_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::string video_title = html_extract_title(*webpage).value_or("");
    auto video_description = html_search_meta({"description"}, *webpage);
    std::vector<Value> formats;
    // rtmp_video
    {
        auto encoded = rx_opt(ctx, {R"(jsclassref\s*=\s*'([^']*)')"}, *webpage, "encoded id");
        if (encoded) {
            std::string real_id;
            try {
                real_id = url_unquote(base64_decode_str(*encoded));
            } catch (...) {
                real_id = "";
            }
            std::string playpath = "mp4:" + real_id;
            formats.push_back(Value::object({
                {"format_id", Value("rtmp_video")},
                {"url", Value("rtmpe://videof.infoq.com/cfx/st/")},
                {"ext", Value(determine_ext(playpath).value_or(""))},
                {"play_path", Value(playpath)},
            }));
        }
    }
    // http_video
    {
        auto http_url = rx_fatal(ctx, {R"(P\.s\s*=\s*'([^']+)')"}, *webpage, "video URL");
        Value auth = infoq_cf_auth(ctx, *webpage);
        std::map<std::string, std::vector<std::string>> q;
        for (const auto& kv : auth.as_object()) {
            if (kv.second.is_string()) q[kv.first] = {kv.second.as_string()};
        }
        std::string full = update_url_query(http_url, q);
        Value hdrs = Value::object({{"Referer", Value("https://www.infoq.com/")}});
        formats.push_back(Value::object({
            {"format_id", Value("http_video")},
            {"url", Value(full)},
            {"http_headers", hdrs},
        }));
    }
    // http_audio (probed with _is_valid_url; missing files are skipped)
    {
        Value inputs = form_hidden_inputs("mp3Form", *webpage);
        std::optional<std::string> filename;
        if (inputs.is_object()) filename = jstr(inputs, "filename");
        if (filename && !filename->empty()) {
            std::string audio_url = urljoin("http://ress.infoq.com/downloads/mp3downloads/", *filename).value_or("");
            Value auth = infoq_cf_auth(ctx, *webpage);
            std::map<std::string, std::vector<std::string>> q;
            for (const auto& kv : auth.as_object()) {
                if (kv.second.is_string()) q[kv.first] = {kv.second.as_string()};
            }
            audio_url = update_url_query(audio_url, q);
            if (is_valid_url(ctx.fetch, audio_url, video_id)) {
                formats.push_back(Value::object({
                    {"format_id", Value("http_audio")},
                    {"url", Value(audio_url)},
                    {"vcodec", Value("none")},
                }));
            }
        }
    }
    Value fmts = Value::array({});
    for (const auto& f : formats) fmts.as_array().push_back(f);
    return Value::object({
        {"id", Value(video_id)},
        {"title", Value(video_title)},
        {"description", str_or_null(video_description)},
        {"formats", fmts},
    });
IE_END

// ---- nintendo.py ----
std::string nintendo_asset_url(const std::string& path) {
    return urljoin("https://assets.nintendo.com/", url_quote(path)).value_or("");
}
IE_CLASS(NintendoIE, "Nintendo",
         R"RE(https?://(?:www\.)?nintendo\.com/(?:(?P<locale>\w{2}(?:-\w{2})?)/)?nintendo-direct/(?P<slug>[^/?#]+))RE")
    auto m = match_valid_url(url);
    std::string locale = m.first.count("locale") ? m.first.at("locale") : "";
    std::string slug = m.first.count("slug") ? m.first.at("slug") : "";
    std::string language, country;
    {
        std::string base = locale.empty() ? "US" : locale;
        size_t dash = base.rfind('-');
        if (dash == std::string::npos) {
            language = "";
            country = base;
        } else {
            language = base.substr(0, dash);
            country = base.substr(dash + 1);
        }
    }
    std::string lang_lower = language.empty() ? "en" : language;
    for (auto& c : lang_lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (auto& c : country) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    std::string parsed_locale = lang_lower + "_" + country;
    std::string variables = "{\"locale\": \"" + parsed_locale + "\", \"slug\": \"" + slug + "\"}";
    std::string extensions = "{\"persistedQuery\": {\"version\": 1, \"sha256Hash\": "
                             "\"969b16fe9f08b686fa37bc44d1fd913b6188e65794bb5e341c54fa683a8004cb\"}}";
    auto response = download_json(ctx.fetch, "https://graph.nintendo.com/", slug,
                                  std::nullopt, true, std::nullopt, {},
                                  {{"operationName", "NintendoDirect"},
                                   {"variables", variables},
                                   {"extensions", extensions}});
    if (!response) throw ExtractorError("Unable to download Nintendo Direct info");
    Value direct_info = traverse_obj(*response, {TravKey::str_key("data"),
                                                 TravKey::str_key("direct")});
    if (!direct_info.is_object())
        throw ExtractorError("No Nintendo Direct with id " + slug + " exists", true, "", slug);
    Value errors = traverse_obj(*response, {TravKey::str_key("errors"),
                                            TravKey::ellipsis(),
                                            TravKey::str_key("message")});
    std::string errors_joined;
    if (errors.is_array()) {
        for (const auto& e : errors.as_array()) {
            if (e.is_string()) {
                if (!errors_joined.empty()) errors_joined += ", ";
                errors_joined += e.as_string();
            }
        }
    }
    if (!errors_joined.empty())
        throw ExtractorError("GraphQL API error: " + errors_joined, true, "", slug);
    Value result = Value::object({});
    if (auto v = jstr(direct_info, "id")) result.set("id", Value(*v));
    if (auto v = jstr(direct_info, "name")) result.set("title", Value(*v));
    if (auto v = jstr(direct_info, "startDate")) {
        if (auto ts = unified_timestamp(*v)) result.set("timestamp", Value(static_cast<double>(*ts)));
    }
    if (const Value* d = jget(direct_info, "description")) {
        if (auto t = jstr(*d, "text")) result.set("description", Value(*t));
    }
    if (const Value* cr = jget(direct_info, "contentRating")) {
        if (auto n = jint_opt(jget(*cr, "order")))
            result.set("age_limit", Value(static_cast<double>(*n)));
    }
    if (const Value* cds = jget(direct_info, "contentDescriptors")) {
        if (cds->is_array()) {
            Value tags = Value::array({});
            for (const auto& cd : cds->as_array()) {
                if (auto l = jstr(cd, "label")) tags.as_array().push_back(Value(*l));
            }
            if (!tags.as_array().empty()) result.set("tags", tags);
        }
    }
    if (auto th = jstr(direct_info, "thumbnail"))
        result.set("thumbnail", Value(nintendo_asset_url(*th)));
    result.set("display_id", Value(slug));
    std::optional<std::string> asset_id;
    if (const Value* v = jget(direct_info, "video")) asset_id = jstr(*v, "publicId");
    if (!asset_id) {
        std::optional<std::string> youtube_id = jstr(direct_info, "liveStream");
        if (!youtube_id)
            throw ExtractorError("Could not find any video formats", true, "", slug);
        return url_result(*youtube_id, std::nullopt, std::nullopt, std::nullopt, true, result);
    }
    if (asset_id->rfind("Legacy Videos/", 0) == 0) {
        result.set("_old_archive_ids",
                   Value::array({Value(archive_id("Nintendo", asset_id->substr(14)))}));
    }
    M3u8Opts o;
    auto fmts_subs = ctx.m3u8_formats_and_subtitles(
        nintendo_asset_url("/video/upload/sp_full_hd/v1/" + *asset_id + ".m3u8"), slug, o);
    Value fmts = Value::array({});
    for (const auto& f : fmts_subs.first) fmts.as_array().push_back(f);
    result.set("formats", fmts);
    return result;
IE_END

// ---- podchaser.py ----
Value podchaser_parse_episode(const Value& episode, const Value& podcast) {
    Value info = Value::object({});
    if (const Value* idv = jget(episode, "id")) {
        if (idv->is_number())
            info.set("id", Value(std::to_string(static_cast<long long>(idv->as_number()))));
        else if (idv->is_string())
            info.set("id", Value(idv->as_string()));
    }
    if (auto t = jstr(episode, "title")) info.set("title", Value(*t));
    if (auto d = jstr(episode, "description")) info.set("description", Value(*d));
    if (auto u = jstr(episode, "audio_url")) {
        if (auto ok = url_or_none(*u)) info.set("url", Value(*ok));
    }
    if (auto u = jstr(episode, "image_url")) {
        if (auto ok = url_or_none(*u)) info.set("thumbnail", Value(*ok));
    }
    if (auto n = jint_opt(jget(episode, "length")))
        info.set("duration", Value(static_cast<double>(*n)));
    if (auto a = jstr(episode, "air_date")) {
        if (auto ts = unified_timestamp(*a)) info.set("timestamp", Value(static_cast<double>(*ts)));
    }
    if (auto r = float_or_none(jval_or_null(jget(episode, "rating"))))
        info.set("average_rating", Value(*r));
    if (auto s = jstr(podcast, "title")) info.set("series", Value(*s));
    if (const Value* pid = jget(podcast, "id")) {
        if (pid->is_number())
            info.set("series_id", Value(std::to_string(static_cast<long long>(pid->as_number()))));
        else if (pid->is_string() && !pid->as_string().empty())
            info.set("series_id", Value(pid->as_string()));
    }
    // categories: (('summary', None), 'categories', ..., 'text', {str})
    // with filter + orderedSet dedupe.
    std::vector<std::string> cats;
    std::set<std::string> seen_cats;
    auto collect_cats = [&](const Value& holder) {
        const Value* arr = jget(holder, "categories");
        if (!arr || !arr->is_array()) return;
        for (const auto& c : arr->as_array()) {
            if (auto t = jstr(c, "text")) {
                if (!t->empty() && seen_cats.insert(*t).second) cats.push_back(*t);
            }
        }
    };
    if (const Value* summary = jget(podcast, "summary")) collect_cats(*summary);
    collect_cats(podcast);
    if (!cats.empty()) {
        Value arr = Value::array({});
        for (const auto& c : cats) arr.as_array().push_back(Value(c));
        info.set("categories", arr);
    }
    if (const Value* tags = jget(podcast, "tags")) {
        if (tags->is_array()) {
            Value arr = Value::array({});
            for (const auto& t : tags->as_array()) {
                if (auto s = jstr(t, "text")) arr.as_array().push_back(Value(*s));
            }
            info.set("tags", arr);
        }
    }
    info.set("vcodec", Value("none"));
    std::optional<std::string> series_id = jstr(info, "series_id");
    if (series_id) {
        auto trunc_rstrip = [](const std::string& s) {
            std::string out = s.substr(0, 30);
            while (!out.empty() && out.back() == '-') out.pop_back();
            return out;
        };
        std::string podcast_slug = jstr(podcast, "slug").value_or("podcast");
        std::string episode_slug = jstr(episode, "slug").value_or("episode");
        std::string id_s = jstr(info, "id").value_or("");
        info.set("webpage_url", Value("https://www.podchaser.com/podcasts/" +
                                      trunc_rstrip(podcast_slug) + "-" + *series_id + "/" +
                                      trunc_rstrip(episode_slug) + "-" + id_s));
    }
    return info;
}
IE_CLASS(PodchaserIE, "Podchaser",
         R"RE(https?://(?:www\.)?podchaser\.com/podcasts/[\w-]+-(?P<podcast_id>\d+)(?:/episodes/[\w-]+-(?P<id>\d+))?)RE")
    auto m = match_valid_url(url);
    std::string podcast_id = m.first.count("podcast_id") ? m.first.at("podcast_id") : "";
    std::string episode_id = m.first.count("id") ? m.first.at("id") : "";
    auto podcast = download_json(ctx.fetch, "https://api.podchaser.com/podcasts/" + podcast_id,
                                 episode_id.empty() ? podcast_id : episode_id);
    if (!podcast) throw ExtractorError("Unable to download podcast info");
    if (episode_id.empty()) {
        std::vector<Value> entries;
        for (long long page = 0;; ++page) {
            std::string body = "{\"start\": " + std::to_string(page * 100) +
                               ", \"count\": 100, \"sort_order\": \"SORT_ORDER_RECENT\", "
                               "\"filters\": {\"podcast_id\": " + podcast_id + "}, \"options\": {}}";
            auto resp = download_json(ctx.fetch, "https://api.podchaser.com/list/episode",
                                      podcast_id, std::nullopt, true, body,
                                      {{"Content-Type", "application/json;charset=utf-8"}});
            if (!resp) break;
            const Value* entities = jget(*resp, "entities");
            if (!entities || !entities->is_array() || entities->as_array().empty()) break;
            for (const auto& ep : entities->as_array())
                entries.push_back(podchaser_parse_episode(ep, *podcast));
        }
        Value ents = Value::array({});
        for (const auto& e : entries) ents.as_array().push_back(e);
        std::optional<std::string> pid;
        if (const Value* idv = jget(*podcast, "id")) {
            if (idv->is_number()) pid = std::to_string(static_cast<long long>(idv->as_number()));
            else if (idv->is_string()) pid = idv->as_string();
        }
        return playlist_result(ents, pid, jstr(*podcast, "title"), jstr(*podcast, "description"));
    }
    auto episode = download_json(ctx.fetch,
                                 "https://api.podchaser.com/podcasts/" + podcast_id +
                                     "/episodes/" + episode_id + "/player_ids",
                                 episode_id);
    if (!episode) throw ExtractorError("Unable to download episode info");
    return podchaser_parse_episode(*episode, *podcast);
IE_END

// ---- npr.py ----
// The SMIL transform_source (rtmp://flash.npr.org/ondemand/ ->
// https://ondemand.npr.org/) is reproduced by string-replacing the
// fetched SMIL text before parsing: parse_smil_formats_and_subtitles
// has no transform_rtmp_url support.
IE_CLASS(NprIE, "Npr",
         R"RE(https?://(?:www\.)?npr\.org/(?:sections/[^/]+/)?\d{4}/\d{2}/\d{2}/(?P<id>\d+))RE")
    std::string playlist_id = match_id(url).value_or("");
    auto resp = download_json(ctx.fetch, "http://api.npr.org/query", playlist_id,
                              std::nullopt, true, std::nullopt, {},
                              {{"id", playlist_id},
                               {"fields", "audio,multimedia,title"},
                               {"format", "json"},
                               {"apiKey", "MDAzMzQ2MjAyMDEyMzk4MTU1MDg3ZmM3MQ010"}});
    if (!resp) throw ExtractorError("Unable to download story");
    Value story = traverse_obj(*resp, {TravKey::str_key("list"),
                                       TravKey::str_key("story"),
                                       TravKey::int_key(0)});
    std::optional<std::string> playlist_title;
    if (const Value* t = jget(story, "title")) playlist_title = jstr(*t, "$text");
    static const std::vector<std::string> kKnownFormats = {
        "threegp", "m3u8", "smil", "mp4", "mp3"};
    std::vector<Value> entries;
    std::vector<const Value*> media_list;
    for (const char* key : {"audio", "multimedia"}) {
        if (const Value* arr = jget(story, key)) {
            if (arr->is_array()) {
                for (const auto& m : arr->as_array()) media_list.push_back(&m);
            }
        }
    }
    for (const Value* media : media_list) {
        std::string media_id;
        if (const Value* idv = jget(*media, "id")) {
            if (idv->is_number()) media_id = std::to_string(static_cast<long long>(idv->as_number()));
            else if (idv->is_string()) media_id = idv->as_string();
        }
        std::vector<Value> formats;
        if (const Value* fmts = jget(*media, "format")) {
            if (fmts->is_object()) {
                for (const auto& kv : fmts->as_object()) {
                    std::string format_id = kv.first;
                    const Value* entry = &kv.second;
                    Value first_entry;
                    if (entry->is_array() && !entry->as_array().empty()) {
                        first_entry = entry->as_array()[0];
                        entry = &first_entry;
                    }
                    if (!entry->is_object()) continue;
                    auto format_url = jstr(*entry, "$text");
                    if (!format_url || format_url->empty()) continue;
                    if (std::find(kKnownFormats.begin(), kKnownFormats.end(), format_id) ==
                        kKnownFormats.end())
                        continue;
                    if (format_id == "m3u8") {
                        M3u8Opts o;
                        o.ext = "mp4";
                        o.entry_protocol = "m3u8_native";
                        o.m3u8_id = "hls";
                        o.fatal = false;
                        auto res = ctx.m3u8_formats_and_subtitles(*format_url, media_id, o);
                        for (const auto& f : res.first) formats.push_back(f);
                    } else if (format_id == "smil") {
                        auto smil_resp = ctx.fetch(FetchRequest{*format_url});
                        if (smil_resp) {
                            std::string smil_text = smil_resp->content;
                            const std::string from = "rtmp://flash.npr.org/ondemand/";
                            size_t pos = 0;
                            while ((pos = smil_text.find(from, pos)) != std::string::npos) {
                                smil_text.replace(pos, from.size(), "https://ondemand.npr.org/");
                                pos += 24;
                            }
                            auto smil = parse_xml(smil_text);
                            if (smil) {
                                ManifestDeps deps{ctx.fetch, ctx.warn};
                                ManifestOpts o;
                                o.fatal = false;
                                auto res = parse_smil_formats_and_subtitles(
                                    *smil, *format_url, media_id, deps, o);
                                for (const auto& f : res.first) formats.push_back(f);
                            }
                        }
                    } else {
                        formats.push_back(Value::object({
                            {"url", Value(*format_url)},
                            {"format_id", Value(format_id)},
                            {"quality", Value(static_cast<double>(qualities_quality(kKnownFormats, format_id)))},
                        }));
                    }
                }
            }
        }
        if (const Value* streams = jget(*media, "stream")) {
            if (streams->is_object()) {
                for (const auto& kv : streams->as_object()) {
                    if (kv.first != "hlsUrl") continue;
                    if (!kv.second.is_object()) continue;
                    auto stream_url = jstr(kv.second, "$text");
                    if (!stream_url) continue;
                    auto ok = url_or_none(*stream_url);
                    if (!ok) continue;
                    M3u8Opts o;
                    o.ext = "mp4";
                    o.entry_protocol = "m3u8_native";
                    o.m3u8_id = "hls";
                    o.fatal = false;
                    auto res = ctx.m3u8_formats_and_subtitles(*ok, media_id, o);
                    for (const auto& f : res.first) formats.push_back(f);
                }
            }
        }
        if (formats.empty()) {
            auto webpage = ctx.webpage(url, playlist_id);
            if (webpage) {
                auto ld_items = yield_json_ld(*webpage, playlist_id);
                std::optional<std::string> m3u8_url;
                for (const auto& item : ld_items) {
                    Value v = traverse_obj(item, {TravKey::ellipsis(),
                                                  TravKey::str_key("subjectOf"),
                                                  TravKey::ellipsis(),
                                                  TravKey::str_key("embedUrl")});
                    if (v.is_string()) { m3u8_url = v.as_string(); break; }
                    if (v.is_array()) {
                        for (const auto& e : v.as_array()) {
                            if (e.is_string()) { m3u8_url = e.as_string(); break; }
                        }
                        if (m3u8_url) break;
                    }
                }
                if (m3u8_url) {
                    M3u8Opts o;
                    o.ext = "mp4";
                    o.m3u8_id = "hls";
                    o.fatal = false;
                    auto res = ctx.m3u8_formats_and_subtitles(*m3u8_url, media_id, o);
                    for (const auto& f : res.first) formats.push_back(f);
                }
            }
        }
        std::optional<std::string> media_title;
        if (const Value* t = jget(*media, "title")) media_title = jstr(*t, "$text");
        if (!media_title) media_title = playlist_title;
        std::optional<std::string> thumbnail;
        if (const Value* a = jget(*media, "altImageUrl")) thumbnail = jstr(*a, "$text");
        std::optional<long long> duration;
        if (const Value* d = jget(*media, "duration")) {
            if (auto s = jstr(*d, "$text")) duration = int_or_none(*s);
        }
        Value fmts = Value::array({});
        for (const auto& f : formats) fmts.as_array().push_back(f);
        entries.push_back(Value::object({
            {"id", Value(media_id)},
            {"title", str_or_null(media_title)},
            {"thumbnail", str_or_null(thumbnail)},
            {"duration", duration ? Value(static_cast<double>(*duration)) : Value()},
            {"formats", fmts},
        }));
    }
    Value ents = Value::array({});
    for (const auto& e : entries) ents.as_array().push_back(e);
    return playlist_result(ents, playlist_id, playlist_title);
IE_END

// ---- sapo.py ----
std::string sapo_text(const XmlNode& item, const std::string& tag) {
    auto v = item.xpath_text({tag});
    return v.value_or("");
}
IE_CLASS(SapoIE, "Sapo",
         R"RE(https?://(?:(?:v2|www)\.)?videos\.sapo\.(?:pt|cv|ao|mz|tl)/(?P<id>[\da-zA-Z]{20}))RE")
    std::string video_id = match_id(url).value_or("");
    auto doc = download_xml_doc(ctx.fetch, "http://rd3.videos.sapo.pt/" + video_id + "/rss2",
                                video_id, true, false);
    if (!doc) throw ExtractorError("Unable to download RSS");
    const XmlNode* item = doc->first.find_path("channel/item");
    if (!item) throw ExtractorError("Unable to extract RSS item");
    std::string title = sapo_text(*item, "title");
    std::string description = sapo_text(*item, "{http://videos.sapo.pt/mrss/}synopse");
    std::string thumbnail;
    if (const XmlNode* c = item->find_child("{http://search.yahoo.com/mrss/}content")) {
        thumbnail = c->attr("url").value_or("");
    }
    auto duration = parse_duration(sapo_text(*item, "{http://videos.sapo.pt/mrss/}time"));
    std::string uploader = sapo_text(*item, "{http://videos.sapo.pt/mrss/}author");
    auto upload_date = unified_strdate(sapo_text(*item, "pubDate"));
    long long view_count = 0;
    {
        auto s = sapo_text(*item, "{http://videos.sapo.pt/mrss/}views");
        try { view_count = std::stoll(s); } catch (...) {}
    }
    long long comment_count = 0;
    {
        auto s = sapo_text(*item, "{http://videos.sapo.pt/mrss/}comment_count");
        try { comment_count = std::stoll(s); } catch (...) {}
    }
    std::string tags = sapo_text(*item, "{http://videos.sapo.pt/mrss/}tags");
    Value categories = Value::array({});
    {
        std::istringstream ss(tags);
        std::string tok;
        while (ss >> tok) categories.as_array().push_back(Value(tok));
    }
    std::string m18 = sapo_text(*item, "{http://videos.sapo.pt/mrss/}m18");
    long long age_limit = m18 == "true" ? 18 : 0;
    std::string video_url = sapo_text(*item, "{http://videos.sapo.pt/mrss/}videoFile");
    std::string video_size = sapo_text(*item, "{http://videos.sapo.pt/mrss/}videoSize");
    long long width = 0, height = 0;
    {
        size_t x = video_size.find('x');
        if (x != std::string::npos) {
            try { width = std::stoll(video_size.substr(0, x)); } catch (...) {}
            try { height = std::stoll(video_size.substr(x + 1)); } catch (...) {}
        }
    }
    std::vector<Value> formats;
    formats.push_back(Value::object({
        {"url", Value(video_url)},
        {"ext", Value("mp4")},
        {"format_id", Value("sd")},
        {"width", Value(static_cast<double>(width))},
        {"height", Value(static_cast<double>(height))},
    }));
    std::string hd = sapo_text(*item, "{http://videos.sapo.pt/mrss/}HD");
    if (hd == "true") {
        std::string hd_url = video_url;
        const std::string tail = "/mov/1";
        if (hd_url.size() >= tail.size() &&
            hd_url.compare(hd_url.size() - tail.size(), tail.size(), tail) == 0)
            hd_url.replace(hd_url.size() - tail.size(), tail.size(), "/mov/39");
        formats.push_back(Value::object({
            {"url", Value(hd_url)},
            {"ext", Value("mp4")},
            {"format_id", Value("hd")},
            {"width", Value(1280.0)},
            {"height", Value(720.0)},
        }));
    }
    Value fmts = Value::array({});
    for (const auto& f : formats) fmts.as_array().push_back(f);
    return Value::object({
        {"id", Value(video_id)},
        {"title", Value(title)},
        {"description", Value(description)},
        {"thumbnail", Value(thumbnail)},
        {"duration", duration ? Value(*duration) : Value()},
        {"uploader", Value(uploader)},
        {"upload_date", upload_date ? Value(*upload_date) : Value()},
        {"view_count", Value(static_cast<double>(view_count))},
        {"comment_count", Value(static_cast<double>(comment_count))},
        {"categories", categories},
        {"age_limit", Value(static_cast<double>(age_limit))},
        {"formats", fmts},
    });
IE_END

void register_group23_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out) {
    out.push_back(std::make_shared<Tele5IE>());
    out.push_back(std::make_shared<PhoenixIE>());
    out.push_back(std::make_shared<TheWeatherChannelIE>());
    out.push_back(std::make_shared<CiscoWebexIE>());
    out.push_back(std::make_shared<RadioRadicaleIE>());
    out.push_back(std::make_shared<FlickrIE>());
    out.push_back(std::make_shared<NBCIE>());
    out.push_back(std::make_shared<USANetworkIE>());
    out.push_back(std::make_shared<HBOIE>());
    out.push_back(std::make_shared<CinemaxIE>());
    out.push_back(std::make_shared<FloatplaneIE>());
    out.push_back(std::make_shared<FloatplaneChannelIE>());
    out.push_back(std::make_shared<SaucePlusIE>());
    out.push_back(std::make_shared<SaucePlusChannelIE>());
    out.push_back(std::make_shared<RENTVIE>());
    out.push_back(std::make_shared<RENTVArticleIE>());
    out.push_back(std::make_shared<ScreencastIE>());
    out.push_back(std::make_shared<HearThisAtIE>());
    out.push_back(std::make_shared<InfoQIE>());
    out.push_back(std::make_shared<NintendoIE>());
    out.push_back(std::make_shared<PodchaserIE>());
    out.push_back(std::make_shared<NprIE>());
    out.push_back(std::make_shared<SapoIE>());
}

}  // namespace ytdlp
