// Site extractors, group 21: the remaining d-sites (DPlay / Discovery*,
// Dailymotion, DreiSat, Duoplay, DetikEmbed, DigitalConcertHall,
// DangalPlay, Dropout).
// Deviations from Python are noted at each extractor.
#include "extractors_group21.hpp"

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
#include <openssl/sha.h>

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
// Python _search_regex returns group 1 when the pattern has groups and
// group 0 otherwise; search_regex only returns the first group, so fall
// back to group 0 for group-less patterns.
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
    if (v && v->is_string()) return v->as_string();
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
SearchOpts nonfatal_opts(ExtractContext& ctx) {
    SearchOpts o;
    o.fatal = false;
    o.warn = ctx.warn;
    return o;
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
std::optional<double> fnum_opt(const Value* v) {
    return v ? float_or_none(*v) : std::nullopt;
}
std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}
Value arr_from(const std::vector<std::string>& strs) {
    Value out = Value::array({});
    for (const auto& s : strs) out.as_array().push_back(Value(s));
    return out;
}
// md5 hex digest, like hashlib.md5(s.encode()).hexdigest().
std::string md5_hex(const std::string& s) {
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int len = 0;
    EVP_Digest(s.data(), s.size(), digest, &len, EVP_md5(), nullptr);
    static const char* h = "0123456789abcdef";
    std::string out;
    for (unsigned int i = 0; i < len; ++i) {
        out += h[digest[i] >> 4];
        out += h[digest[i] & 15];
    }
    return out;
}
// Random hex string of k chars (Python: uuid.uuid4().hex / random choices).
std::string random_hex(int k) {
    static const char* h = "0123456789abcdef";
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<int> dist(0, 15);
    std::string out;
    for (int i = 0; i < k; ++i) out += h[dist(gen)];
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
// Python's _search_json with a transform: returns the parsed Value or
// nullopt when not found (fatal=False).
std::optional<Value> search_json_opt(ExtractContext& ctx, const std::string& pattern,
                                     const std::string& text, const std::string& name,
                                     const std::optional<std::string>& video_id = std::nullopt,
                                     const JsonTransform& transform = nullptr) {
    try {
        Value v = search_json(pattern, text, name, video_id, "", R"({(?s:.+)})", false,
                              std::nullopt, transform, ctx.warn);
        if (v.is_null()) return std::nullopt;
        return v;
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

// ---- JSON-LD (verbatim copy of the group6/group11 port) ----

bool json_ld_is_type(const Value& e, const std::string& type) {
    if (!e.is_object()) return false;
    const Value* t = e.find("@type");
    if (!t) return false;
    if (t->is_string()) return t->as_string() == type;
    if (t->is_array()) {
        for (const auto& x : t->as_array()) {
            if (x.is_string() && x.as_string() == type) return true;
        }
    }
    return false;
}
Value json_ld_thumbnails(const Value& e) {
    Value out = Value::array({});
    auto add_url = [&out](const std::string& u) {
        if (!u.empty())
            out.as_array().push_back(Value::object({{"url", Value(u)}}));
    };
    for (const char* k : {"thumbnailUrl", "thumbnailURL", "thumbnail_url"}) {
        const Value* v = e.find(k);
        if (v && v->is_string()) add_url(v->as_string());
        else if (v && v->is_array()) {
            for (const auto& x : v->as_array()) {
                if (x.is_string()) add_url(x.as_string());
                else if (x.is_object()) {
                    const Value* u = x.find("url");
                    if (u && u->is_string()) add_url(u->as_string());
                }
            }
        }
    }
    const Value* thumb = e.find("thumbnail");
    if (thumb && thumb->is_string()) {
        out.as_array().push_back(Value::object({{"url", Value(thumb->as_string())}}));
    } else if (thumb && thumb->is_object()) {
        Value t = Value::object({{"url", jval_or_null(thumb->find("url"))},
                                 {"width", jval_or_null(thumb->find("width"))},
                                 {"height", jval_or_null(thumb->find("height"))}});
        out.as_array().push_back(t);
    }
    const Value* thumbs = e.find("thumbnails");
    if (thumbs && thumbs->is_array()) {
        for (const auto& th : thumbs->as_array()) {
            if (th.is_string()) {
                out.as_array().push_back(Value::object({{"url", Value(th.as_string())}}));
            } else if (th.is_object()) {
                Value t = Value::object({{"url", jval_or_null(th.find("url"))},
                                         {"width", jval_or_null(th.find("width"))},
                                         {"height", jval_or_null(th.find("height"))}});
                out.as_array().push_back(t);
            }
        }
    }
    return out;
}
Value json_ld_video_object(const Value& e) {
    Value info = Value::object({});
    auto add = [&info](const std::string& k, const Value& v) {
        if (!v.is_null()) info.set(k, v);
    };
    const Value* name = e.find("name");
    if (name) add("title", *name);
    const Value* desc = e.find("description");
    if (desc) add("description", *desc);
    const Value* dur = e.find("duration");
    if (dur) add("duration", num_or_null(parse_duration(*dur)));
    const Value* up = e.find("uploadDate");
    if (up && up->is_string()) add("timestamp", ll_or_null(parse_iso8601(up->as_string())));
    const Value* author = e.find("author");
    if (author && author->is_object()) {
        const Value* an = author->find("name");
        if (an) add("uploader", *an);
    } else if (author && author->is_string()) {
        add("uploader", *author);
    }
    const Value* inter = e.find("interactionStatistic");
    if (inter && inter->is_object()) {
        const Value* cnt = inter->find("userInteractionCount");
        if (cnt) add("view_count", ll_or_null(int_or_none(*cnt)));
    } else if (inter && inter->is_array()) {
        for (const auto& st : inter->as_array()) {
            if (st.is_object()) {
                const Value* cnt = st.find("userInteractionCount");
                if (cnt) {
                    add("view_count", ll_or_null(int_or_none(*cnt)));
                    break;
                }
            }
        }
    }
    Value thumbs = json_ld_thumbnails(e);
    if (!thumbs.as_array().empty()) add("thumbnails", thumbs);
    return info;
}
std::vector<Value> yield_json_ld(const std::string& webpage, const std::string& video_id) {
    std::vector<Value> out;
    std::vector<std::string> pats = {
        R"(<script[^>]+type=([\"'])application/ld\+json\1[^>]*>(?P<json_ld>.+?)</script>)"};
    std::string rest = webpage;
    while (true) {
        SearchOpts o;
        o.fatal = false;
        o.dotall = true;
        auto v = search_regex_group(pats, rest, "json ld", "json_ld", o);
        if (!v || !v->is_string()) break;
        std::string js = v->as_string();
        size_t adv = rest.find(js);
        if (adv == std::string::npos) break;
        rest = rest.substr(adv + js.size());
        auto parsed = parse_json_ie(js, video_id, nullptr, false);
        if (!parsed) continue;
        if (parsed->is_array()) {
            for (const auto& el : parsed->as_array()) out.push_back(el);
        } else {
            out.push_back(*parsed);
        }
    }
    return out;
}
Value search_json_ld(const std::string& webpage, const std::string& video_id, bool fatal = true) {
    for (const auto& e : yield_json_ld(webpage, video_id)) {
        if (json_ld_is_type(e, "VideoObject")) return json_ld_video_object(e);
    }
    if (fatal) throw ExtractorError("Unable to extract JSON-LD");
    return Value::object({});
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

// ---- dplay.py ----
// DPlayBaseIE._get_auth caches the token per (disco_base, realm); the
// C++ port keeps that cache on the extractor instance (Python keeps it
// on the class). No cookie jar exists here, so the 'st' cookie path is
// skipped and the token is always downloaded (then cached).
// _process_errors needs the HTTP error body, which the injected fetcher
// does not carry; a failed download just throws ExtractorError.

struct DiscoParams {
    std::string disco_host;
    std::string realm;
    std::string country;
    std::string domain;
};

class DPlayBaseIE : public InfoExtractor {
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
        headers["Authorization"] = get_auth(ctx, disco_base, display_id, realm, false);
    }

    // Python: _download_video_playback_info (v1 API) returns a list of
    // {'type': ..., 'url': ...}; the v3 override returns the raw
    // 'streaming' value, which is the same shape on the wire.
    virtual std::vector<Value> download_video_playback_info(
        ExtractContext& ctx, const std::string& disco_base, const std::string& video_id,
        const std::map<std::string, std::string>& headers) {
        auto j = download_json(ctx.fetch, disco_base + "playback/videoPlaybackInfo/" + video_id,
                               video_id, std::nullopt, true, std::nullopt, headers);
        std::vector<Value> out;
        if (!j) return out;
        auto streaming = traverse_obj(*j, {TravKey::str_key("data"),
                                           TravKey::str_key("attributes"),
                                           TravKey::str_key("streaming")});
        if (!streaming.is_object()) return out;
        for (const auto& kv : streaming.as_object()) {
            const Value* u = kv.second.is_object() ? kv.second.find("url") : nullptr;
            out.push_back(Value::object({{"type", Value(kv.first)},
                                         {"url", u ? *u : Value()}}));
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
            {"tags", arr_from(tags)},
            {"thumbnails", thumbnails},
            {"formats", fmts},
            {"subtitles", subtitles},
            {"http_headers", Value::object({{"referer", Value(domain)}})},
        });
    }

protected:
    std::map<std::pair<std::string, std::string>, std::string> auth_cache_;
};

class DPlayIE : public DPlayBaseIE {
public:
    std::string ie_key() const override { return "DPlay"; }
    std::string valid_url() const override {
        // Python's (?x) verbose pattern, flattened (PyRegex has no (?x)).
        return R"(https?://(?P<domain>(?:www\.)?(?P<host>d(?:play\.(?P<country>dk|fi|jp|se|no)|iscoveryplus\.(?P<plus_country>dk|es|fi|it|se|no)))|(?P<subdomain_country>es|it)\.dplay\.com)/[^/]+/(?P<id>[^/]+/[^/?#]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto m = match_valid_url(url);
        std::string display_id = m.first.at("id");
        std::string domain = remove_start(m.first.at("domain"), "www.");
        std::string country;
        for (const char* k : {"country", "subdomain_country", "plus_country"}) {
            auto it = m.first.find(k);
            if (it != m.first.end() && !it->second.empty()) { country = it->second; break; }
        }
        std::string host = !domain.empty() && domain[0] == 'd' ? "disco-api." + domain
                                                                : "eu2-prod.disco-api.com";
        return get_disco_api_info(ctx, url, display_id, host, "dplay" + country, country, domain);
    }
};

// DiscoveryPlusBaseIE: subclasses set _PRODUCT / _DISCO_API_PARAMS.
class DiscoveryPlusBaseIE : public DPlayBaseIE {
public:
    static constexpr const char* kDiscoClientVer = "27.43.0";
    virtual std::string product() const { return ""; }
    virtual DiscoParams disco_api_params() const { return {}; }
    virtual std::string disco_params_header(const std::string& realm) const {
        return "realm=" + realm + ",siteLookupKey=" + product();
    }
    virtual std::string disco_client() const {
        return "WEB:UNKNOWN:" + product() + ":" + kDiscoClientVer;
    }
    void update_disco_api_headers(ExtractContext& ctx,
                                  std::map<std::string, std::string>& headers,
                                  const std::string& disco_base,
                                  const std::optional<std::string>& display_id,
                                  const std::string& realm) override {
        headers["x-disco-params"] = disco_params_header(realm);
        headers["x-disco-client"] = disco_client();
        headers["Authorization"] = get_auth(ctx, disco_base, display_id, realm);
    }
    std::vector<Value> download_video_playback_info(
        ExtractContext& ctx, const std::string& disco_base, const std::string& video_id,
        const std::map<std::string, std::string>& headers) override {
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
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto p = disco_api_params();
        return get_disco_api_info(ctx, url, match_id(url).value_or(""), p.disco_host,
                                  p.realm, p.country, p.domain);
    }
};

#define DISCOVERY_IE(CLASS, KEY, URLPAT, PRODUCT, HOST, REALM, COUNTRY) \
    class CLASS : public DiscoveryPlusBaseIE { \
    public: \
        std::string ie_key() const override { return KEY; } \
        std::string valid_url() const override { return URLPAT; } \
        std::string product() const override { return PRODUCT; } \
        DiscoParams disco_api_params() const override { \
            return {HOST, REALM, COUNTRY, ""}; \
        } \
    };

DISCOVERY_IE(GoDiscoveryIE, "GoDiscovery",
             R"(https?://(?:go\.)?discovery\.com/video/(?P<id>[^/]+/[^/?#]+))",
             "dsc", "us1-prod-direct.go.discovery.com", "go", "us")
DISCOVERY_IE(TravelChannelIE, "TravelChannel",
             R"(https?://(?:watch\.)?travelchannel\.com/video/(?P<id>[^/]+/[^/?#]+))",
             "trav", "us1-prod-direct.watch.travelchannel.com", "go", "us")
DISCOVERY_IE(CookingChannelIE, "CookingChannel",
             R"(https?://(?:watch\.)?cookingchanneltv\.com/video/(?P<id>[^/]+/[^/?#]+))",
             "cook", "us1-prod-direct.watch.cookingchanneltv.com", "go", "us")
DISCOVERY_IE(HGTVUsaIE, "HGTVUsa",
             R"(https?://(?:watch\.)?hgtv\.com/video/(?P<id>[^/]+/[^/?#]+))",
             "hgtv", "us1-prod-direct.watch.hgtv.com", "go", "us")
DISCOVERY_IE(FoodNetworkIE, "FoodNetwork",
             R"(https?://(?:watch\.)?foodnetwork\.com/video/(?P<id>[^/]+/[^/?#]+))",
             "food", "us1-prod-direct.watch.foodnetwork.com", "go", "us")
DISCOVERY_IE(DestinationAmericaIE, "DestinationAmerica",
             R"(https?://(?:www\.)?destinationamerica\.com/video/(?P<id>[^/]+/[^/?#]+))",
             "dam", "us1-prod-direct.destinationamerica.com", "go", "us")
DISCOVERY_IE(InvestigationDiscoveryIE, "InvestigationDiscovery",
             R"(https?://(?:www\.)?investigationdiscovery\.com/video/(?P<id>[^/]+/[^/?#]+))",
             "ids", "us1-prod-direct.investigationdiscovery.com", "go", "us")
DISCOVERY_IE(AmHistoryChannelIE, "AmHistoryChannel",
             R"(https?://(?:www\.)?ahctv\.com/video/(?P<id>[^/]+/[^/?#]+))",
             "ahc", "us1-prod-direct.ahctv.com", "go", "us")
DISCOVERY_IE(ScienceChannelIE, "ScienceChannel",
             R"(https?://(?:www\.)?sciencechannel\.com/video/(?P<id>[^/]+/[^/?#]+))",
             "sci", "us1-prod-direct.sciencechannel.com", "go", "us")
DISCOVERY_IE(DiscoveryLifeIE, "DiscoveryLife",
             R"(https?://(?:www\.)?discoverylife\.com/video/(?P<id>[^/]+/[^/?#]+))",
             "dlf", "us1-prod-direct.discoverylife.com", "go", "us")
DISCOVERY_IE(AnimalPlanetIE, "AnimalPlanet",
             R"(https?://(?:www\.)?animalplanet\.com/video/(?P<id>[^/]+/[^/?#]+))",
             "apl", "us1-prod-direct.animalplanet.com", "go", "us")
DISCOVERY_IE(TLCIE, "TLC",
             R"(https?://(?:go\.)?tlc\.com/video/(?P<id>[^/]+/[^/?#]+))",
             "tlc", "us1-prod-direct.tlc.com", "go", "us")
DISCOVERY_IE(DiscoveryPlusItalyIE, "DiscoveryPlusItaly",
             R"(https?://(?:www\.)?discoveryplus\.com/it/video(?:/sport|/olympics)?/(?P<id>[^/]+/[^/?#]+))",
             "dplus_it", "eu1-prod-direct.discoveryplus.com", "dplay", "it")

#undef DISCOVERY_IE

// HGTVDeIE overrides the header style (Alps client, realm-only params).
class HGTVDeIE : public DiscoveryPlusBaseIE {
public:
    std::string ie_key() const override { return "HGTVDe"; }
    std::string valid_url() const override {
        return R"(https?://de\.hgtv\.com/sendungen/(?P<id>[^/]+/[^/?#]+))";
    }
    std::string product() const override { return "hgtv"; }
    DiscoParams disco_api_params() const override {
        return {"eu1-prod.disco-api.com", "hgtv", "de", ""};
    }
    std::string disco_params_header(const std::string& realm) const override {
        return "realm=" + realm;
    }
    std::string disco_client() const override { return "Alps:HyogaPlayer:0.0.0"; }
};

// DiscoveryPlusIE picks product/host/realm from the URL country.
class DiscoveryPlusIE : public DiscoveryPlusBaseIE {
public:
    std::string ie_key() const override { return "DiscoveryPlus"; }
    std::string valid_url() const override {
        // Python's (?!it/) is expressed by excluding 'it' from the
        // two-letter country (PyRegex has no lookahead).
        return R"(https?://(?:www\.)?discoveryplus\.com/(?:(?P<country>(?:[a-hj-z][a-z]|i[a-su-z]))/)?video(?:/sport|/olympics)?/(?P<id>[^/]+/[^/?#]+))";
    }
    std::string product() const override { return product_; }
    DiscoParams disco_api_params() const override { return params_; }
    std::string disco_client() const override {
        return "WEB:UNKNOWN:dplus_us:" + std::string(kDiscoClientVer);
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto m = match_valid_url(url);
        std::string video_id = m.first.at("id");
        std::string country;
        auto it = m.first.find("country");
        if (it != m.first.end()) country = it->second;
        if (country.empty()) country = "us";
        product_ = "dplus_" + country;
        if (country == "br" || country == "ca" || country == "us") {
            params_ = {"us1-prod-direct.discoveryplus.com", "go", country, ""};
        } else {
            params_ = {"eu1-prod-direct.discoveryplus.com", "dplay", country, ""};
        }
        return get_disco_api_info(ctx, url, video_id, params_.disco_host,
                                  params_.realm, params_.country, params_.domain);
    }

private:
    std::string product_;
    DiscoParams params_;
};

class DiscoveryPlusIndiaIE : public DiscoveryPlusBaseIE {
public:
    std::string ie_key() const override { return "DiscoveryPlusIndia"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?discoveryplus\.in/videos?/(?P<id>[^/]+/[^/?#]+))";
    }
    std::string product() const override { return "dplus-india"; }
    DiscoParams disco_api_params() const override {
        return {"ap2-prod-direct.discoveryplus.in", "dplusindia", "in",
                "https://www.discoveryplus.in/"};
    }
    std::string disco_params_header(const std::string& realm) const override {
        return "realm=" + realm;
    }
    std::string disco_client() const override {
        return "WEB:UNKNOWN:dplus-india:17.0.0";
    }
};

class DiscoveryNetworksDeIE : public DiscoveryPlusBaseIE {
public:
    std::string ie_key() const override { return "DiscoveryNetworksDe"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?(?P<domain>(?:tlc|dmax)\.de)/(?:programme|show|sendungen)/(?P<programme>[^/?#]+)/(?:video/)?(?P<alternate_id>[^/?#]+))";
    }
    std::string product() const override { return ""; }
    DiscoParams disco_api_params() const override { return {}; }
    std::string disco_params_header(const std::string& realm) const override {
        return "realm=" + realm;
    }
    std::string disco_client() const override { return "Alps:HyogaPlayer:0.0.0"; }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto m = match_valid_url(url);
        std::string domain = m.first.at("domain");
        std::string programme = m.first.at("programme");
        std::string alternate_id = m.first.at("alternate_id");
        std::string display_id = programme + "/" + alternate_id;
        std::string env = domain.substr(0, domain.find('.'));
        auto meta = download_json(ctx.fetch,
                                  "https://de-api.loma-cms.com/feloma/videos/" + alternate_id + "/",
                                  display_id, std::nullopt, false, std::nullopt, {},
                                  {{"environment", env},
                                   {"v", "2"},
                                   {"filter[show.slug]", programme}});
        std::string video_id = display_id;
        if (meta) {
            auto uid = traverse_obj(*meta, {TravKey::str_key("uid")});
            if (uid.is_string() && uid.as_string().size() >= 7) {
                video_id = uid.as_string().substr(uid.as_string().size() - 7);
            }
        }
        std::string realm;
        for (char c : domain) {
            if (c != '.') realm += c;
        }
        Value info = get_disco_api_info(ctx, url, video_id, "eu1-prod.disco-api.com",
                                        realm, "DE", "");
        info.set("display_id", Value(display_id));
        Value categories = Value::array({});
        if (meta) {
            auto tax = traverse_obj(*meta, {TravKey::str_key("taxonomies")});
            if (tax.is_array()) {
                for (const auto& t : tax.as_array()) {
                    if (!t.is_object()) continue;
                    auto cat = jstr(t, "category");
                    if (cat != "genre") continue;
                    auto title = jstr(t, "title");
                    if (!title) continue;
                    std::string s = trim(*title);
                    if (!s.empty()) categories.as_array().push_back(Value(s));
                }
            }
        }
        info.set("categories", categories);
        return info;
    }
};

// DiscoveryPlusShowBaseIE: show pages list seasons/episodes eagerly
// (Python yields lazily through OnDemandPagedList; same entries).
class DiscoveryPlusShowBaseIE : public DPlayBaseIE {
public:
    virtual std::string base_api() const { return ""; }
    virtual std::string domain_url() const { return ""; }
    virtual std::string x_client() const { return ""; }
    virtual std::string realm() const { return ""; }
    virtual std::string show_str() const { return ""; }
    virtual int show_index() const { return 0; }
    virtual std::string video_ie_key() const { return ""; }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto m = match_valid_url(url);
        std::string show_name = m.first.at("show_name");
        std::map<std::string, std::string> headers = {
            {"x-disco-client", x_client()},
            {"x-disco-params", "realm=" + realm()},
            {"referer", domain_url()},
            {"Authentication", get_auth(ctx, base_api(), std::nullopt, realm())},
        };
        auto show_json = download_json(
            ctx.fetch, base_api() + "cms/routes/" + show_str() + "/" + show_name + "?include=default",
            show_name, std::nullopt, true, std::nullopt, headers);
        if (!show_json) throw ExtractorError("Unable to download show metadata");
        auto included = traverse_obj(*show_json, {TravKey::str_key("included")});
        Value component;
        if (included.is_array() && show_index() < static_cast<int>(included.as_array().size())) {
            component = traverse_obj(included.as_array()[show_index()],
                                     {TravKey::str_key("attributes"),
                                      TravKey::str_key("component")});
        }
        std::string show_id;
        {
            auto mp = traverse_obj(component, {TravKey::str_key("mandatoryParams")});
            if (mp.is_string()) {
                size_t eq = mp.as_string().rfind('=');
                if (eq != std::string::npos) show_id = mp.as_string().substr(eq + 1);
            }
        }
        Value entries = Value::array({});
        auto filters = traverse_obj(component, {TravKey::str_key("filters")});
        Value options;
        if (filters.is_array() && !filters.as_array().empty()) {
            options = traverse_obj(filters.as_array()[0], {TravKey::str_key("options")});
        }
        if (options.is_array()) {
            for (const auto& season : options.as_array()) {
                auto season_id_v = traverse_obj(season, {TravKey::str_key("id")});
                std::string season_id;
                if (season_id_v.is_string()) season_id = season_id_v.as_string();
                else if (season_id_v.is_number()) {
                    season_id = std::to_string(static_cast<long long>(season_id_v.as_number()));
                }
                int total_pages = 1, page_num = 0;
                while (page_num < total_pages) {
                    std::string u = base_api() + "content/videos?sort=episodeNumber&filter[seasonNumber]=" +
                        season_id + "&filter[show.id]=" + show_id +
                        "&page[size]=100&page[number]=" + std::to_string(page_num + 1);
                    auto season_json = download_json(ctx.fetch, u, show_name, std::nullopt,
                                                     true, std::nullopt, headers);
                    if (!season_json) break;
                    if (page_num == 0) {
                        auto tp = traverse_obj(*season_json, {TravKey::str_key("meta"),
                                                              TravKey::str_key("totalPages")});
                        if (tp.is_number()) total_pages = static_cast<int>(tp.as_number());
                    }
                    auto data = traverse_obj(*season_json, {TravKey::str_key("data")});
                    if (data.is_array()) {
                        for (const auto& episode : data.as_array()) {
                            auto path = traverse_obj(episode, {TravKey::str_key("attributes"),
                                                               TravKey::str_key("path")});
                            if (!path.is_string()) continue;
                            std::string vid;
                            auto idv = traverse_obj(episode, {TravKey::str_key("id")});
                            if (idv.is_string()) vid = idv.as_string();
                            else if (idv.is_number()) {
                                vid = std::to_string(static_cast<long long>(idv.as_number()));
                            } else {
                                vid = path.as_string();
                            }
                            entries.as_array().push_back(url_result(
                                domain_url() + "videos/" + path.as_string(),
                                video_ie_key(), vid));
                        }
                    }
                    ++page_num;
                }
            }
        }
        return playlist_result(entries, show_name);
    }
};

class DiscoveryPlusItalyShowIE : public DiscoveryPlusShowBaseIE {
public:
    std::string ie_key() const override { return "DiscoveryPlusItalyShow"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?discoveryplus\.it/programmi/(?P<show_name>[^/]+)/?(?:[?#]|$))";
    }
    std::string base_api() const override { return "https://disco-api.discoveryplus.it/"; }
    std::string domain_url() const override { return "https://www.discoveryplus.it/"; }
    std::string x_client() const override { return "WEB:UNKNOWN:dplay-client:2.6.0"; }
    std::string realm() const override { return "dplayit"; }
    std::string show_str() const override { return "programmi"; }
    int show_index() const override { return 1; }
    std::string video_ie_key() const override { return "DPlay"; }
};

class DiscoveryPlusIndiaShowIE : public DiscoveryPlusShowBaseIE {
public:
    std::string ie_key() const override { return "DiscoveryPlusIndiaShow"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?discoveryplus\.in/show/(?P<show_name>[^/]+)/?(?:[?#]|$))";
    }
    std::string base_api() const override { return "https://ap2-prod-direct.discoveryplus.in/"; }
    std::string domain_url() const override { return "https://www.discoveryplus.in/"; }
    std::string x_client() const override { return "WEB:UNKNOWN:dplus-india:prod"; }
    std::string realm() const override { return "dplusindia"; }
    std::string show_str() const override { return "show"; }
    int show_index() const override { return 4; }
    std::string video_ie_key() const override { return "DiscoveryPlusIndia"; }
};

// ---- dailymotion.py ----
// _real_initialize sets the 'ff' cookie from the age limit; there is no
// cookie store here, so _FAMILY_FILTER is computed from the params
// directly (age_restricted(18, age_limit)) and never persisted.
// _get_token caches the token in the 'access_token'/'client_token'
// cookie in Python; here it is kept on the instance.
// _extract_dailymotion_m3u8_formats_and_subtitles retries with
// randomized headers and Chrome/Firefox impersonation in Python; the
// injected fetcher cannot impersonate, so the manifest is fetched once.

class DailymotionBaseIE : public InfoExtractor {
public:
    std::string get_token(ExtractContext& ctx, const std::optional<std::string>& xid) {
        if (token_) return *token_;
        std::vector<std::pair<std::string, std::vector<std::string>>> data = {
            {"client_id", {"f1a362d288c1b98099c7"}},
            {"client_secret", {"eea605b96e01c796ff369935357eca920c5da4c5"}},
        };
        const Value* username = ctx.params.find("username");
        const Value* password = ctx.params.find("password");
        if (username && username->is_string() && !username->as_string().empty()) {
            data.push_back({"grant_type", {"password"}});
            data.push_back({"password", {password && password->is_string() ? password->as_string() : ""}});
            data.push_back({"username", {username->as_string()}});
        } else {
            data.push_back({"grant_type", {"client_credentials"}});
        }
        auto bytes = urlencode_postdata(data);
        std::string body(bytes.begin(), bytes.end());
        auto j = download_json(ctx.fetch, "https://graphql.api.dailymotion.com/oauth/token",
                               std::nullopt, "Downloading Access Token", true, body);
        std::string token;
        if (j) {
            auto t = traverse_obj(*j, {TravKey::str_key("access_token")});
            if (t.is_string()) token = t.as_string();
        }
        if (token.empty()) throw ExtractorError("Unable to download access token");
        token_ = token;
        return token;
    }

    bool family_filter(ExtractContext& ctx) {
        const Value* age_limit = ctx.params.find("age_limit");
        if (age_limit && age_limit->is_number()) {
            return 18 > static_cast<long long>(age_limit->as_number());
        }
        return false;
    }

    Value call_api(ExtractContext& ctx, const std::string& object_type,
                   const std::string& xid, const std::string& object_fields,
                   const std::string& note,
                   const std::optional<std::string>& filter_extra = std::nullopt) {
        std::string query = "{\n  " + object_type + "(xid: \"" + xid + "\"" +
                            (filter_extra ? ", " + *filter_extra : "") + ") {\n    " +
                            object_fields + "\n  }\n}";
        Value body = Value::object({{"query", Value(query)}});
        auto j = download_json(ctx.fetch, "https://graphql.api.dailymotion.com/", xid, note,
                               true, body.dump(),
                               {{"Content-Type", "application/json"},
                                {"Origin", "https://www.dailymotion.com"},
                                {"Authorization", "Bearer " + get_token(ctx, xid)}});
        if (!j) throw ExtractorError("Unable to download " + note);
        auto obj = traverse_obj(*j, {TravKey::str_key("data"),
                                     TravKey::str_key(object_type)});
        if (obj.is_null()) {
            auto msg = traverse_obj(*j, {TravKey::str_key("errors"), TravKey::int_key(0),
                                         TravKey::str_key("message")});
            throw ExtractorError(msg.is_string() ? msg.as_string() : "Could not fetch data",
                                true);
        }
        return obj;
    }

protected:
    std::optional<std::string> token_;
};

const char* kDmCommonMediaFields = R"(description
      geoblockedCountries {
        allowed
      }
      xid)";

class DailymotionIE : public DailymotionBaseIE {
public:
    std::string ie_key() const override { return "Dailymotion"; }
    std::string valid_url() const override {
        // Python's (?ix) verbose pattern, flattened (PyRegex has no (?x));
        // the swf/(?!video) lookahead is dropped (no lookahead support),
        // so dailymotion.com/swf/video also matches here.
        return R"((?i)(?:https?:)?//(?:dai\.ly/|(?:(?:(?:www|touch|geo)\.)?dailymotion\.[a-z]{2,3}|(?:www\.)?lequipe\.fr)/(?:swf/|(?:(?:crawler|embed|swf)/)?video/|player(?:/[\da-z]+)?\.html\?(?:video|(?P<is_playlist>playlist))=))(?P<id>[^/?_&#]+)(?:[\w-]*\?playlist=(?P<playlist_id>x[0-9a-z]+))?)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto sm = unsmuggle_url(url, std::nullopt);
        std::string clean_url = sm.first;
        std::optional<Value> smuggled_data = sm.second;
        auto m = match_valid_url(clean_url);
        std::string video_id;
        {
            auto it = m.first.find("id");
            if (it != m.first.end()) video_id = it->second;
        }
        std::optional<std::string> playlist_id;
        {
            auto it = m.first.find("playlist_id");
            if (it != m.first.end() && !it->second.empty()) playlist_id = it->second;
        }
        bool is_playlist = m.first.find("is_playlist") != m.first.end() &&
                           !m.first.at("is_playlist").empty();
        if (is_playlist) {
            playlist_id = video_id;
            video_id.clear();
        }
        if (yes_playlist(ctx.params, playlist_id, video_id.empty() ? std::nullopt
                                                                    : std::optional<std::string>(video_id))) {
            return url_result("http://www.dailymotion.com/playlist/" + *playlist_id,
                              "DailymotionPlaylist", playlist_id);
        }
        const Value* pw = ctx.params.find("videopassword");
        std::optional<std::string> filter_extra;
        if (pw && pw->is_string() && !pw->as_string().empty()) {
            filter_extra = "password: \"" + pw->as_string() + "\"";
        }
        std::string fields = std::string("... on Video {\n      ") + kDmCommonMediaFields +
            R"(
      stats {
        likes {
          total
        }
        views {
          total
        }
      }
    }
    ... on Live {
      )" + kDmCommonMediaFields + R"(
      audienceCount
      isOnAir
    })";
        Value media = call_api(ctx, "media", video_id, fields,
                               "Downloading media JSON metadata", filter_extra);
        std::string xid;
        {
            auto x = traverse_obj(media, {TravKey::str_key("xid")});
            if (x.is_string()) xid = x.as_string();
        }
        std::map<std::string, std::string> query = {{"app", "com.dailymotion.neon"}};
        if (smuggled_data) {
            auto q = traverse_obj(*smuggled_data, {TravKey::str_key("query")});
            if (q.is_object()) {
                query.clear();
                for (const auto& kv : q.as_object()) {
                    if (kv.second.is_string()) query[kv.first] = kv.second.as_string();
                }
            }
        }
        auto metadata = ctx.json("https://www.dailymotion.com/player/metadata/video/" + xid,
                                 xid, true, std::nullopt, query);
        if (!metadata) throw ExtractorError("Unable to download metadata JSON");
        auto error = traverse_obj(*metadata, {TravKey::str_key("error")});
        if (error.is_object()) {
            auto title_v = traverse_obj(error, {TravKey::str_key("title")});
            auto raw_v = traverse_obj(error, {TravKey::str_key("raw_message")});
            std::string title = title_v.is_string() ? title_v.as_string()
                                : raw_v.is_string() ? raw_v.as_string() : "";
            auto code = traverse_obj(error, {TravKey::str_key("code")});
            if (code.is_string() && code.as_string() == "DM007") {
                std::vector<std::string> countries;
                auto allowed = traverse_obj(media, {TravKey::str_key("geoblockedCountries"),
                                                    TravKey::str_key("allowed")});
                if (allowed.is_array()) {
                    for (const auto& c : allowed.as_array()) {
                        if (c.is_string()) countries.push_back(c.as_string());
                    }
                }
                throw GeoRestrictedError(title, countries);
            }
            throw ExtractorError("Dailymotion said: " + title, true);
        }
        std::string title;
        {
            auto t = traverse_obj(*metadata, {TravKey::str_key("title")});
            if (t.is_string()) title = t.as_string();
        }
        bool is_live = false;
        {
            auto v = traverse_obj(media, {TravKey::str_key("isOnAir")});
            if (v.is_bool()) is_live = v.as_bool();
        }
        std::vector<Value> formats;
        Value subtitles = Value::object({});
        std::optional<std::string> expected_error;
        auto qualities = traverse_obj(*metadata, {TravKey::str_key("qualities")});
        if (qualities.is_object()) {
            for (const auto& qkv : qualities.as_object()) {
                if (!qkv.second.is_array()) continue;
                for (const auto& mm : qkv.second.as_array()) {
                    auto media_url = jstr(mm, "url");
                    auto media_type = jstr(mm, "type");
                    if (!media_url || (media_type && *media_type == "application/vnd.lumberjack.manifest")) {
                        continue;
                    }
                    if (media_type && *media_type == "application/x-mpegURL") {
                        M3u8Opts o;
                        o.ext = "mp4";
                        o.m3u8_id = "hls";
                        o.live = is_live;
                        o.fatal = false;
                        auto res = ctx.m3u8_formats_and_subtitles(*media_url, video_id, o);
                        for (const auto& f : res.first) formats.push_back(f);
                        merge_subs_into(subtitles, res.second);
                        if (res.first.empty()) {
                            // The fetcher cannot report the download error;
                            // keep the Python shape (no formats -> error).
                            expected_error = "Unable to download m3u8 information";
                        }
                    } else {
                        Value f = Value::object({{"url", Value(*media_url)},
                                                 {"format_id", Value("http-" + qkv.first)}});
                        SearchOpts so;
                        so.fatal = false;
                        so.warn = ctx.warn;
                        auto groups = search_regex_groups(
                            {R"(/H264-(\d+)x(\d+)(?:-(60)/)?)"}, *media_url, "resolution",
                            {"1", "2", "3"}, so);
                        if (groups && groups->is_array() && groups->as_array().size() == 3) {
                            auto& ga = groups->as_array();
                            if (!ga[0].is_null()) f.set("width", ll_or_null(int_or_none(ga[0])));
                            if (!ga[1].is_null()) f.set("height", ll_or_null(int_or_none(ga[1])));
                            if (!ga[2].is_null()) f.set("fps", ll_or_null(int_or_none(ga[2])));
                        }
                        formats.push_back(f);
                    }
                }
            }
        }
        if (formats.empty() && expected_error) {
            throw ExtractorError("Dailymotion said: " + *expected_error, true);
        }
        for (auto& f : formats) {
            auto u = jstr(f, "url");
            if (u) {
                size_t h = u->find('#');
                if (h != std::string::npos) f.set("url", Value(u->substr(0, h)));
            }
            auto fid = jstr(f, "format_id");
            if (fid && fid->size() >= 3 && fid->substr(fid->size() - 3) == "@60") {
                if (!f.find("fps") || f.find("fps")->is_null()) f.set("fps", Value(60.0));
            }
        }
        auto subs_data = traverse_obj(*metadata, {TravKey::str_key("subtitles"),
                                                  TravKey::str_key("data")});
        if (subs_data.is_object()) {
            for (const auto& skv : subs_data.as_object()) {
                auto urls = traverse_obj(skv.second, {TravKey::str_key("urls")});
                Value arr = Value::array({});
                if (urls.is_array()) {
                    for (const auto& u : urls.as_array()) {
                        if (u.is_string()) {
                            arr.as_array().push_back(
                                Value::object({{"url", Value(u.as_string())}}));
                        }
                    }
                }
                subtitles.set(skv.first, arr);
            }
        }
        Value thumbnails = Value::array({});
        auto collect_thumbs = [&thumbnails](const Value& dict) {
            if (!dict.is_object()) return;
            for (const auto& kv : dict.as_object()) {
                if (!kv.second.is_string()) continue;
                Value t = Value::object({
                    {"height", ll_or_null(int_or_none(Value(kv.first)))},
                    {"id", Value(kv.first)},
                    {"url", Value(kv.second.as_string())}});
                thumbnails.as_array().push_back(t);
            }
        };
        collect_thumbs(traverse_obj(*metadata, {TravKey::str_key("posters")}));
        collect_thumbs(traverse_obj(*metadata, {TravKey::str_key("thumbnails")}));
        auto owner = traverse_obj(*metadata, {TravKey::str_key("owner")});
        auto stats = traverse_obj(media, {TravKey::str_key("stats")});
        auto get_count = [&](const char* what) -> std::optional<long long> {
            std::string key = std::string(what) + "s";
            auto v = traverse_obj(stats, {TravKey::str_key(key),
                                          TravKey::str_key("total")});
            return jint_opt(v.is_null() ? nullptr : &v);
        };
        std::optional<std::string> desc, uploader, uploader_id;
        {
            auto d = traverse_obj(media, {TravKey::str_key("description")});
            if (d.is_string()) {
                auto c = clean_html(d.as_string());
                if (c) desc = *c;
            }
            uploader = jstr(owner, "screenname");
            uploader_id = jstr(owner, "id");
            if (!uploader_id) {
                auto sn = traverse_obj(*metadata, {TravKey::str_key("screenname")});
                if (sn.is_string()) uploader_id = sn.as_string();
            }
        }
        auto duration_v = traverse_obj(*metadata, {TravKey::str_key("duration")});
        std::optional<long long> duration;
        if (!duration_v.is_null()) {
            auto d = int_or_none(duration_v);
            duration = d;
        }
        auto created_v = traverse_obj(*metadata, {TravKey::str_key("created_time")});
        auto explicit_v = traverse_obj(*metadata, {TravKey::str_key("explicit")});
        auto tags_v = traverse_obj(*metadata, {TravKey::str_key("tags")});
        auto audience_v = traverse_obj(media, {TravKey::str_key("audienceCount")});
        std::optional<long long> view_count = get_count("view");
        if (!view_count) view_count = jint_opt(audience_v.is_null() ? nullptr : &audience_v);
        Value fmts = Value::array({});
        for (const auto& f : formats) fmts.as_array().push_back(f);
        return Value::object({
            {"id", Value(video_id)},
            {"title", Value(title)},
            {"description", str_or_null(desc)},
            {"thumbnails", thumbnails},
            {"duration", duration ? Value(static_cast<double>(*duration)) : Value()},
            {"timestamp", ll_or_null(jint_opt(created_v.is_null() ? nullptr : &created_v))},
            {"uploader", str_or_null(uploader)},
            {"uploader_id", str_or_null(uploader_id)},
            {"age_limit", Value((explicit_v.is_bool() && explicit_v.as_bool()) ? 18.0 : 0.0)},
            {"tags", jval_or_null(tags_v.is_null() ? nullptr : &tags_v)},
            {"view_count", ll_or_null(view_count)},
            {"like_count", ll_or_null(get_count("like"))},
            {"formats", fmts},
            {"subtitles", subtitles},
            {"is_live", Value(is_live)},
        });
    }
};

class DailymotionPlaylistBaseIE : public DailymotionBaseIE {
public:
    virtual std::string object_type() const { return ""; }
    virtual int page_size() const { return 100; }
    std::vector<Value> fetch_page(ExtractContext& ctx, const std::string& playlist_id,
                                  int page) {
        page += 1;
        std::string fields = "videos(allowExplicit: " +
                             std::string(family_filter(ctx) ? "false" : "true") +
                             ", first: " + std::to_string(page_size()) +
                             ", page: " + std::to_string(page) + ") {\n      edges {\n        node {\n          xid\n          url\n        }\n      }\n    }";
        Value videos = call_api(ctx, object_type(), playlist_id, fields,
                                "Downloading page " + std::to_string(page));
        std::vector<Value> out;
        auto edges = traverse_obj(videos, {TravKey::str_key("videos"),
                                           TravKey::str_key("edges")});
        if (edges.is_array()) {
            for (const auto& edge : edges.as_array()) {
                auto node = traverse_obj(edge, {TravKey::str_key("node")});
                auto xid = jstr(node, "xid");
                auto node_url = jstr(node, "url");
                if (xid && node_url) {
                    out.push_back(url_result(*node_url, "Dailymotion", xid));
                }
            }
        }
        return out;
    }
    Value playlist_from_pages(ExtractContext& ctx, const std::string& playlist_id,
                              const std::optional<std::string>& title = std::nullopt) {
        Value entries = Value::array({});
        int page = 0;
        while (true) {
            auto items = fetch_page(ctx, playlist_id, page);
            for (const auto& e : items) entries.as_array().push_back(e);
            if (static_cast<int>(items.size()) < page_size()) break;
            ++page;
        }
        return playlist_result(entries, playlist_id, title);
    }
};

class DailymotionPlaylistIE : public DailymotionPlaylistBaseIE {
public:
    std::string ie_key() const override { return "DailymotionPlaylist"; }
    std::string valid_url() const override {
        return R"((?:https?://)?(?:www\.)?dailymotion\.[a-z]{2,3}/playlist/(?P<id>x[0-9a-z]+))";
    }
    std::string object_type() const override { return "collection"; }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        return playlist_from_pages(ctx, match_id(url).value_or(""));
    }
};

class DailymotionSearchIE : public DailymotionPlaylistBaseIE {
public:
    std::string ie_key() const override { return "DailymotionSearch"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?dailymotion\.[a-z]{2,3}/search/(?P<id>[^/?#]+)/videos)";
    }
    std::string object_type() const override { return ""; }
    int page_size() const override { return 20; }
    Value call_search_api(ExtractContext& ctx, const std::string& term, int page,
                          const std::string& note) {
        std::string query =
            "query SEARCH_QUERY( $query: String! $page: Int $limit: Int ) { search { videos( query: $query first: $limit page: $page ) { edges { node { xid } } } } } ";
        Value body = Value::object({
            {"operationName", Value("SEARCH_QUERY")},
            {"query", Value(query)},
            {"variables", Value::object({
                {"limit", Value(20.0)},
                {"page", Value(static_cast<double>(page))},
                {"query", Value(term)}})}});
        auto j = download_json(ctx.fetch, "https://graphql.api.dailymotion.com/", std::nullopt,
                               note, true, body.dump(),
                               {{"Content-Type", "application/json"},
                                {"Origin", "https://www.dailymotion.com"},
                                {"Authorization", "Bearer " + get_token(ctx, term)}});
        if (!j) throw ExtractorError("Could not fetch search data");
        auto obj = traverse_obj(*j, {TravKey::str_key("data"),
                                     TravKey::str_key("search")});
        if (!obj.is_object()) {
            auto msg = traverse_obj(*j, {TravKey::str_key("errors"), TravKey::int_key(0),
                                         TravKey::str_key("message")});
            throw ExtractorError(msg.is_string() ? msg.as_string() : "Could not fetch search data");
        }
        return obj;
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string term = match_id(url).value_or("");
        // Python: urllib.parse.unquote_plus(term).
        {
            std::string decoded;
            for (size_t i = 0; i < term.size(); ++i) {
                if (term[i] == '+') decoded += ' ';
                else if (term[i] == '%' && i + 2 < term.size()) {
                    auto hex = [](char c) -> int {
                        if (c >= '0' && c <= '9') return c - '0';
                        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                        return -1;
                    };
                    int h1 = hex(term[i + 1]), h2 = hex(term[i + 2]);
                    if (h1 >= 0 && h2 >= 0) {
                        decoded += static_cast<char>(h1 * 16 + h2);
                        i += 2;
                    } else {
                        decoded += term[i];
                    }
                } else {
                    decoded += term[i];
                }
            }
            term = decoded;
        }
        Value entries = Value::array({});
        int page = 0;
        while (true) {
            Value response = call_search_api(ctx, term, page + 1,
                                             "Searching \"" + term + "\" page " +
                                                 std::to_string(page + 1));
            std::vector<Value> items;
            auto edges = traverse_obj(response, {TravKey::str_key("videos"),
                                                TravKey::str_key("edges")});
            if (edges.is_array()) {
                for (const auto& edge : edges.as_array()) {
                    auto xid = traverse_obj(edge, {TravKey::str_key("node"),
                                                   TravKey::str_key("xid")});
                    if (xid.is_string()) {
                        items.push_back(url_result("https://www.dailymotion.com/video/" + xid.as_string(),
                                                   "Dailymotion", xid.as_string()));
                    }
                }
            }
            for (const auto& e : items) entries.as_array().push_back(e);
            if (static_cast<int>(items.size()) < page_size()) break;
            ++page;
        }
        return playlist_result(entries, term, term);
    }
};

class DailymotionUserIE : public DailymotionPlaylistBaseIE {
public:
    std::string ie_key() const override { return "DailymotionUser"; }
    std::string valid_url() const override {
        // Python's (?!(?:embed|swf|#|video|playlist|search|crawler)/) is
        // dropped (PyRegex has no lookahead); DailymotionIE/Playlist/
        // Search are registered before this extractor and claim those
        // paths first, so only malformed URLs are affected.
        return R"(https?://(?:www\.)?dailymotion\.[a-z]{2,3}/(?:(?:old/)?user/)?(?P<id>[^/?#]+))";
    }
    std::string object_type() const override { return "channel"; }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        return playlist_from_pages(ctx, match_id(url).value_or(""));
    }
};

// ---- zdf.py (ZDFBaseIE, minimal subset for DreiSat) ----
// Only the helpers DreiSatIE needs are ported: _call_api,
// _parse_aspect_ratio, _extract_chapters, _extract_subtitles,
// _expand_ptmd_template, _extract_ptmd, _extract_thumbnails.
// _get_api_token / _download_graphql and ZDFIE/ZDFChannelIE are not
// ported (DreiSat takes its token from the webpage player JSON).

Value zdf_call_api(ExtractContext& ctx, const std::string& url,
                   const std::optional<std::string>& video_id, const std::string& item,
                   const std::optional<std::string>& api_token = std::nullopt) {
    std::map<std::string, std::string> headers;
    if (api_token) headers["Api-Auth"] = *api_token;
    auto j = download_json(ctx.fetch, url, video_id, "Failed to download " + item,
                           true, std::nullopt, headers);
    if (!j) throw ExtractorError("Failed to download " + item);
    return *j;
}
std::optional<double> zdf_parse_aspect_ratio(const std::optional<std::string>& aspect_ratio) {
    if (!aspect_ratio) return std::nullopt;
    SearchOpts o;
    o.fatal = false;
    auto groups = search_regex_groups({R"((\d+):(\d+))"}, *aspect_ratio, "aspect ratio",
                                      {"1", "2"}, o);
    if (!groups || !groups->is_array() || groups->as_array().size() != 2) return std::nullopt;
    auto& ga = groups->as_array();
    auto w = int_or_none(ga[0]);
    auto h = int_or_none(ga[1]);
    if (!w || !h || *h == 0) return std::nullopt;
    return static_cast<double>(*w) / static_cast<double>(*h);
}
Value zdf_extract_chapters(const Value& data) {
    // traverse_obj(data, (lambda _, v: v['anchorOffset'], {...})):
    // the lambda keeps items whose anchorOffset is truthy (0.0 drops).
    Value out = Value::array({});
    if (!data.is_array()) return Value();
    for (const auto& item : data.as_array()) {
        if (!item.is_object()) continue;
        const Value* off = item.find("anchorOffset");
        bool truthy = false;
        if (off) {
            if (off->is_number()) truthy = off->as_number() != 0;
            else if (off->is_string()) truthy = !off->as_string().empty();
            else if (off->is_bool()) truthy = off->as_bool();
            else truthy = !off->is_null();
        }
        if (!truthy) continue;
        Value ch = Value::object({});
        if (off && off->is_number()) ch.set("start_time", Value(off->as_number()));
        const Value* label = item.find("anchorLabel");
        if (label && label->is_string()) ch.set("title", Value(label->as_string()));
        out.as_array().push_back(ch);
    }
    if (out.as_array().empty()) return Value();
    return out;
}
Value zdf_extract_subtitles(const Value& src) {
    Value subtitles = Value::object({});
    std::set<std::string> seen;
    if (!src.is_array()) return subtitles;
    for (const auto& caption : src.as_array()) {
        if (!caption.is_object()) continue;
        auto url = jstr(caption, "uri");
        if (!url || !url_or_none(*url)) continue;
        if (!seen.insert(*url).second) continue;
        std::string lang = jstr(caption, "language").value_or("deu");
        Value arr = Value::array({Value::object({{"url", Value(*url)}})});
        const Value* existing = subtitles.find(lang);
        if (existing && existing->is_array()) {
            Value merged = *existing;
            merged.as_array().push_back(Value::object({{"url", Value(*url)}}));
            subtitles.set(lang, merged);
        } else {
            subtitles.set(lang, arr);
        }
    }
    return subtitles;
}
std::string zdf_expand_ptmd_template(const std::string& api_base_url,
                                     const std::string& templ) {
    std::string t = templ;
    const std::string from = "{playerId}";
    size_t pos = 0;
    while ((pos = t.find(from, pos)) != std::string::npos) {
        t.replace(pos, from.size(), "android_native_6");
        pos += 16;
    }
    auto joined = urljoin(api_base_url, t);
    return joined.value_or(t);
}
Value zdf_extract_ptmd(ExtractContext& ctx, const Value& ptmd_urls,
                       const std::optional<std::string>& video_id,
                       const std::optional<std::string>& api_token = std::nullopt,
                       const std::optional<double>& aspect_ratio = std::nullopt) {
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
    Value src_captions = Value::array({});
    std::set<std::string> seen_urls;
    for (const auto& ptmd_url_in : urls) {
        auto sm = unsmuggle_url(ptmd_url_in, std::nullopt);
        std::string ptmd_url = sm.first;
        bool is_dgs = false;
        if (sm.second) {
            auto v = traverse_obj(*sm.second, {TravKey::str_key("vod_media_type")});
            if (v.is_string() && v.as_string() == "DGS") is_dgs = true;
        }
        Value ptmd = zdf_call_api(ctx, ptmd_url, video_id, "PTMD data", api_token);
        std::optional<std::string> basename = jstr(ptmd, "basename");
        if (!basename) {
            basename = rx_group_opt(ctx, {R"(/vod/ptmd/[^/?#]+/(\w+))"}, ptmd_url,
                                    "content ID");
        }
        if (!content_id && !is_dgs) content_id = basename;
        if (!duration) {
            auto d = traverse_obj(ptmd, {TravKey::str_key("attributes"),
                                         TravKey::str_key("duration"),
                                         TravKey::str_key("value")});
            if (!d.is_null()) duration = float_or_none(d, 1000);
        }
        auto caps = traverse_obj(ptmd, {TravKey::str_key("captions")});
        if (caps.is_array()) {
            for (const auto& c : caps.as_array()) {
                if (c.is_object()) src_captions.as_array().push_back(c);
            }
        }
        auto priorities = traverse_obj(ptmd, {TravKey::str_key("priorityList")});
        if (!priorities.is_array()) continue;
        for (const auto& stream : priorities.as_array()) {
            if (!stream.is_object()) continue;
            auto formitaeten = traverse_obj(stream, {TravKey::str_key("formitaeten")});
            if (!formitaeten.is_array()) continue;
            for (const auto& form : formitaeten.as_array()) {
                if (!form.is_object()) continue;
                auto qualities = traverse_obj(form, {TravKey::str_key("qualities")});
                if (!qualities.is_array()) continue;
                for (const auto& quality : qualities.as_array()) {
                    if (!quality.is_object()) continue;
                    auto tracks = traverse_obj(quality, {TravKey::str_key("audio"),
                                                         TravKey::str_key("tracks")});
                    if (!tracks.is_array()) continue;
                    for (const auto& variant : tracks.as_array()) {
                        if (!variant.is_object()) continue;
                        auto uri = jstr(variant, "uri");
                        if (!uri || !url_or_none(*uri)) continue;
                        std::string format_url = *uri;
                        if (!seen_urls.insert(format_url).second) continue;
                        auto ext = determine_ext(format_url);
                        std::vector<Value> fmts;
                        if (ext == "m3u8") {
                            M3u8Opts o;
                            o.ext = "mp4";
                            o.m3u8_id = "hls";
                            o.fatal = false;
                            fmts = ctx.m3u8_formats(format_url, video_id, o);
                        } else if (ext == "mp4" || ext == "webm") {
                            Value hv = traverse_obj(quality, {TravKey::str_key("highestVerticalResolution")});
                            auto height = jint_opt(hv.is_null() ? nullptr : &hv);
                            std::optional<long long> width;
                            if (aspect_ratio && height) {
                                width = static_cast<long long>(
                                    std::llround(*aspect_ratio * static_cast<double>(*height)));
                            }
                            auto codecs = parse_codecs(
                                jstr(quality, "mimeCodec").value_or(""));
                            auto filesize_v = traverse_obj(variant, {TravKey::str_key("filesize")});
                            auto tbr_s = rx_group_opt(ctx, {R"(_(\d+)k_)"}, format_url, "tbr");
                            Value f = Value::object({
                                {"url", Value(format_url)},
                                {"vcodec", str_or_null(codecs.vcodec)},
                                {"acodec", str_or_null(codecs.acodec)},
                                {"height", height ? Value(static_cast<double>(*height)) : Value()},
                                {"width", width ? Value(static_cast<double>(*width)) : Value()},
                                {"filesize", ll_or_null(jint_opt(filesize_v.is_null() ? nullptr : &filesize_v))},
                                {"format_id", Value(join_nonempty(
                                    {std::optional<std::string>("http"),
                                     jstr(form, "type")}, "-"))},
                                {"tbr", tbr_s ? ll_or_null(int_or_none(Value(*tbr_s))) : Value()},
                            });
                            fmts.push_back(f);
                        } else {
                            if (ctx.warn) {
                                ctx.warn("Skipping unsupported extension \"" + ext.value_or("") + "\"");
                            }
                            continue;
                        }
                        std::string f_class = jstr(variant, "class").value_or("");
                        for (auto& f : fmts) {
                            std::string f_lang_raw;
                            {
                                auto fl = jstr(f, "language");
                                if (fl) f_lang_raw = *fl;
                                else {
                                    auto vl = jstr(variant, "language");
                                    if (vl) f_lang_raw = *vl;
                                }
                            }
                            std::string f_lang;
                            if (!f_lang_raw.empty()) {
                                std::string lower = f_lang_raw;
                                std::transform(lower.begin(), lower.end(), lower.begin(),
                                               [](unsigned char c) { return std::tolower(c); });
                                f_lang = iso639_short2long(lower);
                            }
                            auto vcodec = jstr(f, "vcodec");
                            bool is_audio_only = vcodec && *vcodec == "none";
                            auto fid = jstr(f, "format_id").value_or("");
                            std::string new_fid = join_nonempty(
                                {std::optional<std::string>(fid.empty() ? std::nullopt
                                                                        : std::optional<std::string>(fid)),
                                 is_dgs ? std::optional<std::string>("dgs") : std::nullopt},
                                "-");
                            f.set("format_id", Value(new_fid));
                            auto fnote = jstr(f, "format_note");
                            std::string new_note = join_nonempty(
                                {(!is_audio_only && !f_class.empty())
                                     ? std::optional<std::string>(f_class) : std::nullopt,
                                 is_dgs ? std::optional<std::string>("German Sign Language")
                                        : std::nullopt,
                                 fnote},
                                ", ");
                            if (!new_note.empty()) f.set("format_note", Value(new_note));
                            f.set("preference", Value(is_dgs ? -2.0 : -1.0));
                            f.set("language", f_lang.empty() ? Value() : Value(f_lang));
                            double lang_pref;
                            bool audio_desc = is_audio_only && fnote &&
                                              *fnote == "Audiodeskription";
                            if (audio_desc || (!is_audio_only && f_class == "ad")) lang_pref = -10;
                            else if (f_lang == "deu" && f_class == "main") lang_pref = 10;
                            else if (f_lang == "deu") lang_pref = 5;
                            else if (f_class == "main") lang_pref = 1;
                            else lang_pref = -1;
                            f.set("language_preference", Value(lang_pref));
                            formats.push_back(f);
                        }
                    }
                }
            }
        }
    }
    Value fmts = Value::array({});
    for (const auto& f : formats) fmts.as_array().push_back(f);
    return Value::object({
        {"id", content_id ? Value(*content_id)
                          : (video_id ? Value(*video_id) : Value())},
        {"duration", num_or_null(duration)},
        {"formats", fmts},
        {"subtitles", zdf_extract_subtitles(src_captions)},
    });
}
Value zdf_extract_thumbnails(const Value& source) {
    Value out = Value::array({});
    if (!source.is_object()) return out;
    for (const auto& kv : source.as_object()) {
        if (!kv.second.is_string()) continue;
        if (!url_or_none(kv.second.as_string())) continue;
        SearchOpts o;
        o.fatal = false;
        auto groups = search_regex_groups(
            {R"((\d+|auto)[Xx](\d+|auto))"}, kv.first, "thumbnail size",
            {"1", "2"}, o);
        Value t = Value::object({
            {"id", Value(kv.first)},
            {"url", Value(kv.second.as_string())},
            {"preference", Value(kv.first == "original" ? 1.0 : 0.0)}});
        if (groups && groups->is_array() && groups->as_array().size() == 2) {
            auto& ga = groups->as_array();
            if (!ga[0].is_null()) t.set("width", ll_or_null(int_or_none(ga[0])));
            if (!ga[1].is_null()) t.set("height", ll_or_null(int_or_none(ga[1])));
        }
        out.as_array().push_back(t);
    }
    return out;
}

// ---- dreisat.py ----
class DreiSatIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "DreiSat"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?3sat\.de/(?:[^/?#]+/)*(?P<id>[^/?#&]+)\.html)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto player = search_json_opt(ctx, R"(data-zdfplayer-jsb=(["\']))", *webpage,
                                      "player JSON", video_id);
        if (!player) throw ExtractorError("Unable to extract player JSON");
        std::string player_url = jstr(*player, "content").value_or("");
        std::string api_token = "Bearer " + jstr(*player, "apiToken").value_or("");
        Value content = zdf_call_api(ctx, player_url, video_id, "video metadata", api_token);
        auto video_target = traverse_obj(content, {TravKey::str_key("mainVideoContent"),
                                                  TravKey::str_key("http://zdf.de/rels/target")});
        // ptmd path: (streams.default | self) -> ptmd / ptmd-template.
        Value ptmd_path;
        {
            Value base = traverse_obj(video_target, {TravKey::str_key("streams"),
                                                     TravKey::str_key("default")});
            if (base.is_null()) base = video_target;
            for (const char* k : {"http://zdf.de/rels/streams/ptmd",
                                  "http://zdf.de/rels/streams/ptmd-template"}) {
                auto v = traverse_obj(base, {TravKey::str_key(k)});
                if (v.is_string() && !v.as_string().empty()) { ptmd_path = v; break; }
            }
        }
        if (ptmd_path.is_null()) throw ExtractorError("Unable to extract ptmd path");
        std::string ptmd_url = zdf_expand_ptmd_template(player_url, ptmd_path.as_string());
        auto aspect_ratio = zdf_parse_aspect_ratio(jstr(video_target, "aspectRatio"));
        Value info = zdf_extract_ptmd(ctx, Value(ptmd_url), video_id, api_token, aspect_ratio);
        Value out = info.deep_copy();
        auto get_str = [&](const Value& obj, const std::vector<std::string>& keys) {
            for (const auto& k : keys) {
                auto v = traverse_obj(obj, {TravKey::str_key(k)});
                if (v.is_string() && !v.as_string().empty()) return v.as_string();
            }
            return std::string();
        };
        std::string title = get_str(content, {"title", "teaserHeadline"});
        if (!title.empty()) out.set("title", Value(title));
        std::string episode = get_str(content, {"title", "teaserHeadline"});
        if (!episode.empty()) out.set("episode", Value(episode));
        std::string description = get_str(content, {"leadParagraph", "teasertext"});
        if (!description.empty()) out.set("description", Value(description));
        auto editorial = traverse_obj(content, {TravKey::str_key("editorialDate")});
        if (editorial.is_string()) {
            out.set("timestamp", ll_or_null(parse_iso8601(editorial.as_string())));
        }
        auto dur_v = traverse_obj(video_target, {TravKey::str_key("duration")});
        if (!dur_v.is_null()) {
            auto d = int_or_none(dur_v);
            if (d) out.set("duration", Value(static_cast<double>(*d)));
        }
        auto anchors = traverse_obj(video_target, {TravKey::str_key("streamAnchorTag")});
        Value chapters = zdf_extract_chapters(anchors);
        if (!chapters.is_null()) out.set("chapters", chapters);
        auto layouts = traverse_obj(content, {TravKey::str_key("teaserImageRef"),
                                             TravKey::str_key("layouts")});
        out.set("thumbnails", zdf_extract_thumbnails(layouts));
        auto programme = traverse_obj(content, {TravKey::str_key("programmeItem"),
                                                TravKey::int_key(0),
                                                TravKey::str_key("http://zdf.de/rels/target")});
        if (programme.is_object()) {
            auto cmdm_series = traverse_obj(programme, {TravKey::str_key("http://zdf.de/rels/cmdm/series")});
            auto cmdm_season = traverse_obj(programme, {TravKey::str_key("http://zdf.de/rels/cmdm/season")});
            auto s = jstr(cmdm_series, "seriesUuid");
            if (s) out.set("series_id", Value(*s));
            s = jstr(cmdm_series, "seriesTitle");
            if (s) out.set("series", Value(*s));
            s = jstr(cmdm_season, "seasonTitle");
            if (s) out.set("season", Value(*s));
            Value sn = traverse_obj(cmdm_season, {TravKey::str_key("seasonNumber")});
            if (!sn.is_null()) out.set("season_number", ll_or_null(int_or_none(sn)));
            s = jstr(cmdm_season, "seasonUuid");
            if (s) out.set("season_id", Value(*s));
            Value en = traverse_obj(programme, {TravKey::str_key("episodeNumber")});
            if (!en.is_null()) out.set("episode_number", ll_or_null(int_or_none(en)));
            s = jstr(programme, "contentId");
            if (s) out.set("episode_id", Value(*s));
        }
        return out;
    }
};

// ---- duoplay.py ----
class DuoplayIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Duoplay"; }
    std::string valid_url() const override {
        return R"(https?://duoplay\.ee/(?P<id>\d+)(?:[/?#]|$))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string telecast_id = match_id(url).value_or("");
        std::optional<std::string> episode;
        {
            auto qs = parse_qs(url);
            const auto* ep = qs.get("ep");
            if (ep && !ep->empty()) {
                auto n = int_or_none(Value((*ep)[0]));
                if (n) episode = std::to_string(*n);
            }
        }
        std::string video_id = join_nonempty(
            {std::optional<std::string>(telecast_id), episode}, "_");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto el = get_element_text_and_html_by_tag("video-player", *webpage);
        Value video_player = extract_attributes(el.second);
        auto manifest_url = jstr(video_player, "manifest-url");
        if (!manifest_url) throw ExtractorError("No video found", true);
        auto session_json = download_json(
            ctx.fetch, "https://sts.euddn.net/session/register", video_id,
            "Unable to register session", true, std::nullopt,
            {{"Accept", "application/json"}, {"X-Original-URI", *manifest_url}});
        std::string session_token;
        if (session_json) {
            auto s = traverse_obj(*session_json, {TravKey::str_key("session")});
            if (s.is_string()) session_token = s.as_string();
        }
        Value episode_attr = Value::object({});
        {
            auto ep_s = jstr(video_player, ":episode");
            if (ep_s) {
                auto parsed = parse_json_ie(*ep_s, video_id, nullptr, false);
                if (parsed && parsed->is_object()) episode_attr = *parsed;
            }
        }
        std::string m3u8_url = *manifest_url + "?s=" + session_token;
        M3u8Opts o;
        o.ext = "mp4";
        auto formats = ctx.m3u8_formats(m3u8_url, video_id, o);
        for (auto& f : formats) {
            auto vcodec = jstr(f, "vcodec");
            if (vcodec && *vcodec == "none") {
                auto fid = jstr(f, "format_id").value_or("");
                size_t dash = fid.find('-');
                std::string first = dash == std::string::npos ? fid : fid.substr(0, dash);
                auto n = int_or_none(Value(first));
                if (n) f.set("quality", Value(static_cast<double>(*n)));
            } else {
                auto u = jstr(f, "url");
                if (u && u->find("_vo.m3u8") != std::string::npos) {
                    if (!f.find("acodec") || f.find("acodec")->is_null()) {
                        f.set("acodec", Value("none"));
                    }
                }
            }
        }
        Value info = Value::object({{"id", Value(video_id)}});
        Value fmts = Value::array({});
        for (const auto& f : formats) fmts.as_array().push_back(f);
        info.set("formats", fmts);
        // traverse_obj(episode_attr, {...}) — first block.
        {
            auto title = jstr(episode_attr, "title");
            if (title) info.set("title", Value(*title));
            auto syn = jstr(episode_attr, "synopsis");
            if (syn) info.set("description", Value(*syn));
            auto thumb = traverse_obj(episode_attr, {TravKey::str_key("images"),
                                                     TravKey::str_key("original")});
            if (thumb.is_string()) info.set("thumbnail", thumb);
            auto airtime = jstr(episode_attr, "airtime");
            if (airtime) {
                auto ts = unified_timestamp(*airtime + " +0200");
                if (ts) info.set("timestamp", Value(static_cast<double>(*ts)));
            }
            auto cast = jstr(episode_attr, "cast");
            if (cast) {
                Value arr = Value::array({});
                size_t pos = 0;
                while (true) {
                    size_t comma = cast->find(", ", pos);
                    if (comma == std::string::npos) {
                        arr.as_array().push_back(Value(cast->substr(pos)));
                        break;
                    }
                    arr.as_array().push_back(Value(cast->substr(pos, comma - pos)));
                    pos = comma + 2;
                }
                info.set("cast", arr);
            }
            Value year = traverse_obj(episode_attr, {TravKey::str_key("year")});
            if (!year.is_null()) info.set("release_year", ll_or_null(int_or_none(year)));
        }
        // Second block, skipped when category == 'movies'.
        {
            auto category = jstr(episode_attr, "category");
            if (category != "movies") {
                std::optional<std::string> title2;
                auto subtitle = jstr(episode_attr, "subtitle");
                if (subtitle && !subtitle->empty()) title2 = subtitle;
                else if (episode) title2 = "Episode " + *episode;
                if (title2) info.set("title", Value(*title2));
                auto series = jstr(episode_attr, "title");
                if (series) info.set("series", Value(*series));
                auto sid = jstr(episode_attr, "telecast_id");
                if (!sid) {
                    auto v = traverse_obj(episode_attr, {TravKey::str_key("telecast_id")});
                    if (v.is_number()) sid = std::to_string(static_cast<long long>(v.as_number()));
                }
                if (sid) info.set("series_id", Value(*sid));
                Value season_v = traverse_obj(episode_attr, {TravKey::str_key("season_id")});
                if (!season_v.is_null()) {
                    info.set("season_number", ll_or_null(int_or_none(season_v)));
                }
                auto subtitle2 = jstr(episode_attr, "subtitle");
                if (subtitle2 && !subtitle2->empty()) info.set("episode", Value(*subtitle2));
                Value epnr = traverse_obj(episode_attr, {TravKey::str_key("episode_nr")});
                if (!epnr.is_null()) info.set("episode_number", ll_or_null(int_or_none(epnr)));
                auto epid = jstr(episode_attr, "episode_id");
                if (!epid) {
                    auto v = traverse_obj(episode_attr, {TravKey::str_key("episode_id")});
                    if (v.is_number()) epid = std::to_string(static_cast<long long>(v.as_number()));
                }
                if (epid) info.set("episode_id", Value(*epid));
            }
        }
        return info;
    }
};

// ---- detik.py ----
// DetikEmbedIE has _VALID_URL=False in Python; only the webpage hook is
// ported, as a free function like the other embed-only extractors.
// ---- digitalconcerthall.py ----
// Login tokens are kept on the instance. Python also caches them to
// disk (self.cache); there is no cache store here, so the 'cache'
// username cannot restore a token and raises instead. The OAuth
// refresh flow is ported, but the fetcher carries no HTTP status, so
// the 401-specific "tokens have been invalidated" branch cannot be
// told apart from other download failures.

const std::map<std::string, std::string> kDchOauthHeaders = {
    {"Accept", "application/json"},
    {"Content-Type", "application/x-www-form-urlencoded;charset=UTF-8"},
    {"Origin", "https://www.digitalconcerthall.com"},
    {"Referer", "https://www.digitalconcerthall.com/"},
    {"User-Agent", "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/17.5 Safari/605.1.15"},
};

class DigitalConcertHallIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "DigitalConcertHall"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?digitalconcerthall\.com/(?P<language>[a-z]+)/(?P<type>film|concert|work)/(?P<id>[0-9]+)-?(?P<part>[0-9]+)?)";
    }

    void set_access_token(const std::optional<std::string>& value) {
        access_token_ = value;
        access_token_expiry_ = 0;
        if (value) {
            Value payload = jwt_decode_hs256(*value);
            if (payload.is_object()) {
                auto exp = payload.find("exp");
                if (exp) {
                    auto e = int_or_none(*exp);
                    if (e) access_token_expiry_ = *e;
                }
            }
        }
    }
    bool access_token_expired() const {
        return access_token_expiry_ - 30 <= static_cast<long long>(std::time(nullptr));
    }
    void fetch_new_tokens(ExtractContext& ctx, bool invalidate = false) {
        if (invalidate) {
            if (ctx.warn) ctx.warn("Access token has been invalidated");
            set_access_token(std::nullopt);
        }
        if (!access_token_expired()) return;
        if (!refresh_token_) {
            set_access_token(std::nullopt);
            throw ExtractorError(
                "Access token has expired or been invalidated. Get a new "
                "\"access_token_production\" value from your browser and try again, "
                "or else use a \"refresh_token\" with  --username refresh --password REFRESH_TOKEN",
                true);
        }
        std::string bearer_token;
        if (access_token_) {
            bearer_token = *access_token_;
        } else {
            auto bytes = urlencode_postdata({
                {"affiliate", {"none"}},
                {"grant_type", {"device"}},
                {"device_vendor", {"unknown"}},
                {"device_model", {"unknown"}},
                {"app_id", {"dch.webapp"}},
                {"app_distributor", {"berlinphil"}},
                {"app_version", {"1.95.0"}},
                {"client_secret", {"2ySLN+2Fwb"}},
            });
            std::string body(bytes.begin(), bytes.end());
            auto j = download_json(ctx.fetch, "https://api.digitalconcerthall.com/v2/oauth2/token",
                                   std::nullopt, "Unable to obtain initial token",
                                   true, body, kDchOauthHeaders);
            if (!j) throw ExtractorError("Unable to obtain initial token");
            auto t = traverse_obj(*j, {TravKey::str_key("access_token")});
            if (t.is_string()) bearer_token = t.as_string();
        }
        auto headers = kDchOauthHeaders;
        headers["Authorization"] = "Bearer " + bearer_token;
        auto bytes = urlencode_postdata({
            {"grant_type", {"refresh_token"}},
            {"refresh_token", {*refresh_token_}},
            {"client_id", {"dch.webapp"}},
            {"client_secret", {"2ySLN+2Fwb"}},
        });
        std::string body(bytes.begin(), bytes.end());
        auto response = download_json(ctx.fetch, "https://api.digitalconcerthall.com/v2/oauth2/token",
                                      std::nullopt, "Unable to refresh token",
                                      true, body, headers);
        if (!response) throw ExtractorError("Unable to refresh token");
        auto at = traverse_obj(*response, {TravKey::str_key("access_token")});
        if (at.is_string()) set_access_token(at.as_string());
        auto rt = traverse_obj(*response, {TravKey::str_key("refresh_token")});
        if (rt.is_string()) refresh_token_ = rt.as_string();
    }
    void perform_login(ExtractContext& ctx) {
        const Value* username = ctx.params.find("username");
        const Value* password = ctx.params.find("password");
        if (!username || !username->is_string() || username->as_string().empty()) return;
        std::string user = username->as_string();
        std::string pass = (password && password->is_string()) ? password->as_string() : "";
        if (user == "refresh") {
            refresh_token_ = pass;
            fetch_new_tokens(ctx);
        } else if (user == "token") {
            Value payload = jwt_decode_hs256(pass);
            if (payload.is_null()) {
                throw ExtractorError(
                    "The access token passed to yt-dlp is not valid. Use  --username token "
                    "--password ACCESS_TOKEN  where ACCESS_TOKEN is the "
                    "\"access_token_production\" from your browser local storage",
                    true);
            }
            set_access_token(pass);
        } else if (user == "cache") {
            throw ExtractorError(
                "No cached token is available in this build (token caching is not ported)",
                true);
        } else {
            throw ExtractorError(
                "Login with username and password is no longer supported for this site. "
                "Use  --username token --password ACCESS_TOKEN  where ACCESS_TOKEN is the "
                "\"access_token_production\" from your browser local storage, or else use a "
                "\"refresh_token\" with  --username refresh --password REFRESH_TOKEN",
                true);
        }
    }

    std::vector<Value> entries(ExtractContext& ctx, const Value& items,
                               const std::string& language, const std::string& type_,
                               const std::optional<std::string>& thumbnail,
                               const Value& album_artists) {
        std::vector<Value> out;
        if (!items.is_array()) return out;
        for (const auto& item : items.as_array()) {
            if (!item.is_object()) continue;
            std::string video_id = jstr(item, "id").value_or("");
            Value stream_info;
            for (bool should_retry : {true, false}) {
                fetch_new_tokens(ctx, !should_retry);
                std::string streams_href;
                {
                    auto h = traverse_obj(item, {TravKey::str_key("_links"),
                                                 TravKey::str_key("streams"),
                                                 TravKey::str_key("href")});
                    if (h.is_string()) streams_href = h.as_string();
                }
                std::string streams_url = streams_href;
                if (streams_url.rfind("//", 0) == 0) streams_url = "https:" + streams_url;
                try {
                    auto j = download_json(ctx.fetch, streams_url, video_id, std::nullopt,
                                           true, std::nullopt,
                                           {{"Accept", "application/json"},
                                            {"Authorization", "Bearer " + access_token_.value_or("")},
                                            {"Accept-Language", language},
                                            {"User-Agent", "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/17.5 Safari/605.1.15"}});
                    if (!j) throw ExtractorError("Unable to download stream info");
                    stream_info = *j;
                    break;
                } catch (const ExtractorError&) {
                    if (should_retry) continue;
                    throw;
                }
            }
            std::vector<Value> formats;
            auto urls = traverse_obj(stream_info, {TravKey::str_key("channel"),
                                                   TravKey::ellipsis(),
                                                   TravKey::str_key("stream"),
                                                   TravKey::ellipsis(),
                                                   TravKey::str_key("url")});
            // traverse_obj with ellipsis collects; fall back to a manual walk
            // when the path shape differs.
            std::vector<std::string> fmt_urls;
            if (urls.is_array()) {
                for (const auto& u : urls.as_array()) {
                    if (u.is_string()) fmt_urls.push_back(u.as_string());
                }
            }
            if (fmt_urls.empty()) {
                auto channel = traverse_obj(stream_info, {TravKey::str_key("channel")});
                if (channel.is_array()) {
                    for (const auto& ch : channel.as_array()) {
                        auto streams = traverse_obj(ch, {TravKey::str_key("stream")});
                        if (streams.is_array()) {
                            for (const auto& s : streams.as_array()) {
                                auto u = jstr(s, "url");
                                if (u && url_or_none(*u)) fmt_urls.push_back(*u);
                            }
                        }
                    }
                }
            }
            for (const auto& fmt_url : fmt_urls) {
                auto ext = determine_ext(fmt_url);
                if (ext == "m3u8") {
                    M3u8Opts o;
                    o.ext = "mp4";
                    o.m3u8_id = "hls";
                    o.fatal = false;
                    auto fmts = ctx.m3u8_formats(fmt_url, video_id, o);
                    for (auto fmt : fmts) {
                        auto note = jstr(fmt, "format_note");
                        auto vcodec = jstr(fmt, "vcodec");
                        if (note && vcodec && *vcodec == "none") {
                            auto codecs = parse_codecs(*note);
                            if (codecs.vcodec) fmt.set("vcodec", Value(*codecs.vcodec));
                            if (codecs.acodec) fmt.set("acodec", Value(*codecs.acodec));
                        }
                        formats.push_back(fmt);
                    }
                } else if (ext == "mpd") {
                    ManifestOpts o;
                    o.mpd_id = "dash";
                    o.fatal = false;
                    auto fmts = ctx.mpd_formats(fmt_url, video_id, o);
                    for (const auto& f : fmts) formats.push_back(f);
                } else {
                    if (ctx.warn) {
                        ctx.warn("Skipping unsupported format extension \"" + ext.value_or("") + "\"");
                    }
                }
            }
            Value entry = Value::object({
                {"id", Value(video_id)},
                {"title", jval_or_null(item.find("title"))},
                {"composer", jval_or_null(item.find("name_composer"))},
                {"formats", [&] {
                    Value a = Value::array({});
                    for (const auto& f : formats) a.as_array().push_back(f);
                    return a;
                }()},
                {"duration", jval_or_null(item.find("duration_total"))},
                {"timestamp", [&] {
                    auto t = traverse_obj(item, {TravKey::str_key("date"),
                                                 TravKey::str_key("published")});
                    return jval_or_null(t.is_null() ? nullptr : &t);
                }()},
                {"description", [&] {
                    auto d = jstr(item, "short_description");
                    if (d) return Value(*d);
                    auto sd = traverse_obj(stream_info, {TravKey::str_key("short_description")});
                    return jval_or_null(sd.is_null() ? nullptr : &sd);
                }()},
                {"thumbnail", str_or_null(thumbnail)},
                {"album_artists", album_artists},
                {"chapters", [&] {
                    auto cue = traverse_obj(item, {TravKey::str_key("cuepoints")});
                    if (!cue.is_array() || type_ != "concert") return Value();
                    Value chs = Value::array({});
                    for (const auto& chapter : cue.as_array()) {
                        auto time_v = traverse_obj(chapter, {TravKey::str_key("time")});
                        auto dur_v = traverse_obj(chapter, {TravKey::str_key("duration")});
                        auto text = jstr(chapter, "text");
                        Value ch = Value::object({});
                        ch.set("start_time", jval_or_null(time_v.is_null() ? nullptr : &time_v));
                        if (!time_v.is_null() && !dur_v.is_null()) {
                            auto t = float_or_none(time_v);
                            auto d = float_or_none(dur_v);
                            if (t && d) ch.set("end_time", Value(*t + *d));
                        }
                        if (text) ch.set("title", Value(*text));
                        chs.as_array().push_back(ch);
                    }
                    return chs;
                }()},
            });
            out.push_back(entry);
        }
        return out;
    }

    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        perform_login(ctx);
        if (!access_token_) {
            throw ExtractorError(
                "All content on this site is only available for registered users. "
                "Use  --username token --password ACCESS_TOKEN  where ACCESS_TOKEN is the "
                "\"access_token_production\" from your browser local storage, or else use a "
                "\"refresh_token\" with  --username refresh --password REFRESH_TOKEN",
                true);
        }
        auto m = match_valid_url(url);
        std::string language = m.first.at("language");
        if (language.empty()) language = "en";
        std::string type_ = m.first.at("type");
        std::string video_id = m.first.at("id");
        std::optional<std::string> part;
        {
            auto it = m.first.find("part");
            if (it != m.first.end() && !it->second.empty()) part = it->second;
        }
        std::string api_type = type_ == "work" ? "concert" : type_;
        auto vid_info = download_json(
            ctx.fetch, "https://api.digitalconcerthall.com/v2/" + api_type + "/" + video_id,
            video_id, std::nullopt, true, std::nullopt,
            {{"Accept", "application/json"},
             {"Accept-Language", language},
             {"User-Agent", "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/17.5 Safari/605.1.15"}});
        if (!vid_info) throw ExtractorError("Unable to download video metadata");
        Value videos;
        if (type_ == "film") {
            videos = Value::array({*vid_info});
        } else {
            videos = traverse_obj(*vid_info, {TravKey::str_key("_embedded"),
                                              TravKey::ellipsis(),
                                              TravKey::ellipsis()});
        }
        if (type_ == "work" && part) {
            auto idx = int_or_none(Value(*part));
            Value one = Value::array({});
            if (idx && videos.is_array() && *idx >= 1 &&
                *idx <= static_cast<long long>(videos.as_array().size())) {
                one.as_array().push_back(videos.as_array()[static_cast<size_t>(*idx - 1)]);
            }
            videos = one;
        }
        Value album_artists = Value::array({});
        {
            auto artists = traverse_obj(*vid_info, {TravKey::str_key("_links"),
                                                    TravKey::str_key("artist")});
            if (artists.is_array()) {
                for (const auto& a : artists.as_array()) {
                    auto n = jstr(a, "name");
                    if (n) album_artists.as_array().push_back(Value(*n));
                }
            }
        }
        std::optional<std::string> thumbnail;
        {
            auto image = traverse_obj(*vid_info, {TravKey::str_key("image")});
            if (image.is_object()) {
                for (const auto& kv : image.as_object()) {
                    if (!kv.second.is_string()) continue;
                    std::string u = kv.second.as_string();
                    if (u.rfind("//", 0) == 0) u = "https:" + u;
                    if (!url_or_none(u)) continue;
                    std::string formatted = u;
                    size_t pos = 0;
                    while ((pos = formatted.find("{width}", pos)) != std::string::npos) {
                        formatted.replace(pos, 7, "0");
                        pos += 1;
                    }
                    pos = 0;
                    while ((pos = formatted.find("{height}", pos)) != std::string::npos) {
                        formatted.replace(pos, 8, "0");
                        pos += 1;
                    }
                    thumbnail = formatted;
                    break;
                }
            }
        }
        auto entry_list = entries(ctx, videos, language, type_, thumbnail, album_artists);
        Value entries_v = Value::array({});
        for (const auto& e : entry_list) entries_v.as_array().push_back(e);
        std::string title = jstr(*vid_info, "title").value_or("");
        return playlist_result(entries_v, video_id, title, std::nullopt, false,
                               Value::object({
                                   {"thumbnail", str_or_null(thumbnail)},
                                   {"album_artists", album_artists},
                               }));
    }

private:
    std::optional<std::string> access_token_;
    long long access_token_expiry_ = 0;
    std::optional<std::string> refresh_token_;
};

// ---- dangalplay.py ----
// _perform_login / _real_initialize run from real_extract here (the
// C++ base has no initialize() hook): without a token@REGION username
// and a 32-hex user id in ctx.params, extraction raises login-required.
// The 422 error-code mapping in _real_extract needs the HTTP status,
// which the fetcher does not carry, so any playback-details failure
// is rethrown as-is.

const char* kDangalLoginHint =
    "Pass credentials as -u \"token\" -p \"USER_ID\" (where USER_ID is the value of "
    "\"otv_user_id\" in your browser local storage). Your login region can be "
    "optionally suffixed to the username as @REGION (where REGION is the two-letter "
    "\"region\" code found in your browser local storage), e.g.: -u \"token@IN\" -p \"USER_ID\"";

class DangalPlayBaseIE : public InfoExtractor {
public:
    void perform_login(ExtractContext& ctx) {
        if (otv_user_id_) return;
        const Value* username = ctx.params.find("username");
        const Value* password = ctx.params.find("password");
        std::string user = (username && username->is_string()) ? username->as_string() : "";
        std::string pass = (password && password->is_string()) ? password->as_string() : "";
        SearchOpts o;
        o.fatal = false;
        auto m = search_regex_groups({R"(token(?:@([A-Z]{2}))?)"}, user, "login", {"1"}, o);
        bool user_ok = false;
        std::optional<std::string> region;
        // Full-match the username shape: 'token' or 'token@XX'.
        if (user == "token" || (user.size() == 8 && user.rfind("token@", 0) == 0)) {
            user_ok = true;
            if (user.size() == 8) region = user.substr(6, 2);
        }
        (void)m;
        bool pass_ok = pass.size() == 32 &&
                       std::all_of(pass.begin(), pass.end(), [](unsigned char c) {
                           return std::isxdigit(c) && (std::isdigit(c) || (c >= 'a' && c <= 'f'));
                       });
        if (!user_ok || !pass_ok) {
            throw ExtractorError(kDangalLoginHint, true);
        }
        if (region) region_ = *region;
        otv_user_id_ = pass;
    }
    void require_login() {
        if (!otv_user_id_) {
            throw ExtractorError(std::string("Login required. ") + kDangalLoginHint, true);
        }
    }
    Value extract_episode_info(const Value& metadata, const std::string& episode_slug,
                               const std::string& series_slug) {
        Value info = Value::object({
            {"display_id", Value(episode_slug)},
            {"episode_number", [&] {
                auto n = rx_group_opt(*ctx_ptr_, {R"(ep-(?:number-)?(\d+))"}, episode_slug,
                                      "episode number");
                return n ? ll_or_null(int_or_none(Value(*n))) : Value();
            }()},
            {"season_number", [&] {
                auto n = rx_group_opt(*ctx_ptr_, {R"(season-(\d+))"}, series_slug,
                                      "season number");
                if (!n) return Value(1.0);
                auto v = int_or_none(Value(*n));
                return v ? Value(static_cast<double>(*v)) : Value(1.0);
            }()},
            {"series", Value(series_slug)},
        });
        auto set_from = [&](const char* out_key, const char* meta_key) {
            const Value* v = metadata.is_object() ? metadata.find(meta_key) : nullptr;
            if (!v || v->is_null()) return;
            if (std::string(out_key) == "id" || std::string(out_key) == "series_id") {
                if (v->is_string()) info.set(out_key, Value(*v));
                return;
            }
            if (std::string(out_key) == "duration" ||
                std::string(out_key) == "release_timestamp") {
                auto n = int_or_none(*v);
                if (n) info.set(out_key, Value(static_cast<double>(*n)));
                return;
            }
            if (v->is_string()) {
                if (std::string(out_key) == "series" && v->as_string().empty()) return;
                info.set(out_key, Value(*v));
            }
        };
        set_from("id", "content_id");
        set_from("title", "display_title");
        set_from("episode", "title");
        set_from("series", "show_name");
        set_from("series_id", "catalog_id");
        set_from("duration", "duration");
        set_from("release_timestamp", "release_date_uts");
        return info;
    }
    Value call_api(ExtractContext& ctx, const std::string& path, const std::string& display_id,
                   const std::string& note = "Downloading JSON metadata", bool fatal = true,
                   const std::map<std::string, std::string>& extra_query = {}) {
        std::map<std::string, std::string> query = {
            {"auth_token", "jqeGWxRKK7FK5zEk3xCM"},
            {"region", region_},
        };
        for (const auto& kv : extra_query) query[kv.first] = kv.second;
        auto j = download_json(ctx.fetch, "https://ottapi.dangalplay.com/" + path, display_id,
                               note, fatal, std::nullopt,
                               {{"Accept", "application/json"}}, query);
        if (!j) {
            if (fatal) throw ExtractorError(note);
            return Value();
        }
        return *j;
    }

protected:
    std::string region_ = "IN";
    std::optional<std::string> otv_user_id_;
    // extract_episode_info needs a context for the (non-fatal) regex
    // helpers; set by real_extract before use.
    ExtractContext* ctx_ptr_ = nullptr;
};

class DangalPlayIE : public DangalPlayBaseIE {
public:
    std::string ie_key() const override { return "DangalPlay"; }
    std::string valid_url() const override {
        // Python's (?!episodes) is expressed as an alternation that
        // matches any segment except exactly "episodes" (PyRegex has no
        // lookahead).
        return R"(https?://(?:www\.)?dangalplay\.com/shows/(?P<series>[^/?#]+)/(?P<id>(?:e|ep|epi|epis|episo|episod|episode|[^/?#e][^/?#]*|e[^/?#p][^/?#]*|ep[^/?#i][^/?#]*|epi[^/?#s][^/?#]*|epis[^/?#o][^/?#]*|episo[^/?#d][^/?#]*|episod[^/?#e][^/?#]*|episode[^/?#s][^/?#]*|episodes[^/?#][^/?#]*))/?(?:$|[?#]))";
    }
    std::string generate_api_data(const Value& data) {
        std::string catalog_id = jstr(data, "catalog_id").value_or("");
        std::string content_id = jstr(data, "content_id").value_or("");
        std::string timestamp = std::to_string(static_cast<long long>(std::time(nullptr)));
        std::string unhashed = catalog_id + content_id + otv_user_id_.value_or("") +
                               timestamp + "f53d31a4377e4ef31fa0";
        Value body = Value::object({
            {"catalog_id", Value(catalog_id)},
            {"content_id", Value(content_id)},
            {"category", Value("")},
            {"region", Value(region_)},
            {"auth_token", Value("jqeGWxRKK7FK5zEk3xCM")},
            {"id", Value(otv_user_id_.value_or(""))},
            {"md5", Value(md5_hex(unhashed))},
            {"ts", Value(timestamp)},
        });
        return body.dump();
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        perform_login(ctx);
        require_login();
        ctx_ptr_ = &ctx;
        auto m = match_valid_url(url);
        std::string series_slug = m.first.at("series");
        std::string episode_slug = m.first.at("id");
        Value meta = call_api(ctx, "catalogs/shows/" + series_slug + "/episodes/" + episode_slug + ".gzip",
                              episode_slug, "Downloading JSON metadata", true,
                              {{"item_language", ""}});
        Value metadata = traverse_obj(meta, {TravKey::str_key("data")});
        std::string body = generate_api_data(metadata);
        auto details_j = download_json(ctx.fetch,
                                       "https://ottapi.dangalplay.com/v2/users/get_all_details.gzip",
                                       episode_slug, "Downloading playback details JSON", true,
                                       body,
                                       {{"Accept", "application/json"},
                                        {"Content-Type", "application/json"}});
        if (!details_j) throw ExtractorError("Unable to download playback details JSON");
        Value details = traverse_obj(*details_j, {TravKey::str_key("data")});
        std::optional<std::string> m3u8_url;
        {
            auto u = traverse_obj(details, {TravKey::str_key("adaptive_url")});
            if (u.is_string()) m3u8_url = u.as_string();
            if (!m3u8_url) {
                auto urls = traverse_obj(details, {TravKey::str_key("adaptive_urls"),
                                                   TravKey::str_key("hd"),
                                                   TravKey::str_key("hls"),
                                                   TravKey::ellipsis(),
                                                   TravKey::str_key("playback_url")});
                if (urls.is_array()) {
                    for (const auto& x : urls.as_array()) {
                        if (x.is_string() && url_or_none(x.as_string())) {
                            m3u8_url = x.as_string();
                            break;
                        }
                    }
                }
            }
        }
        if (!m3u8_url) throw ExtractorError("Unable to extract m3u8 URL");
        M3u8Opts o;
        o.ext = "mp4";
        auto res = ctx.m3u8_formats_and_subtitles(*m3u8_url, episode_slug, o);
        Value info = extract_episode_info(metadata, episode_slug, series_slug);
        Value fmts = Value::array({});
        for (const auto& f : res.first) fmts.as_array().push_back(f);
        info.set("formats", fmts);
        info.set("subtitles", res.second);
        return info;
    }
};

class DangalPlaySeasonIE : public DangalPlayBaseIE {
public:
    std::string ie_key() const override { return "DangalPlaySeason"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?dangalplay\.com/shows/(?P<id>[^/?#]+)(?:/(?P<sub>ep-[^/?#]+)/episodes)?/?(?:$|[?#]))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        perform_login(ctx);
        require_login();
        ctx_ptr_ = &ctx;
        auto m = match_valid_url(url);
        std::string series_slug = m.first.at("id");
        std::optional<std::string> subcategory;
        {
            auto it = m.first.find("sub");
            if (it != m.first.end() && !it->second.empty()) subcategory = it->second;
        }
        std::vector<std::string> subcategories;
        if (subcategory) {
            subcategories.push_back(*subcategory);
        } else {
            Value info = call_api(ctx, "catalogs/shows/items/" + series_slug + ".gzip",
                                  series_slug, "Downloading season info JSON", true,
                                  {{"item_language", ""}});
            auto subs = traverse_obj(info, {TravKey::str_key("data"),
                                            TravKey::str_key("subcategories")});
            if (subs.is_array()) {
                for (const auto& s : subs.as_array()) {
                    auto f = jstr(s, "friendly_id");
                    if (f) subcategories.push_back(*f);
                }
            }
        }
        Value entries = Value::array({});
        for (const auto& sub : subcategories) {
            Value data = call_api(ctx, "catalogs/shows/items/" + series_slug + "/subcategories/" +
                                  sub + "/episodes.gzip",
                                  series_slug, "Downloading episodes JSON for " + sub, false,
                                  {{"order_by", "asc"}, {"status", "published"}});
            auto items = traverse_obj(data, {TravKey::str_key("data"),
                                             TravKey::str_key("items")});
            if (!items.is_array()) continue;
            for (const auto& ep : items.as_array()) {
                auto friendly = jstr(ep, "friendly_id");
                if (!friendly) continue;
                std::string episode_slug = *friendly;
                Value extra = extract_episode_info(ep, episode_slug, series_slug);
                entries.as_array().push_back(url_result(
                    "https://www.dangalplay.com/shows/" + series_slug + "/" + episode_slug,
                    "DangalPlay", std::nullopt, std::nullopt, false, extra));
            }
        }
        std::string playlist_id = join_nonempty(
            {std::optional<std::string>(series_slug), subcategory}, "-");
        return playlist_result(entries, playlist_id);
    }
};

// ---- dropout.py ----
// _login needs cookies and a POST login form; without credentials the
// fixture path (no _session cookie, no username) just downloads the
// page, which is what the C++ port does. The VHXEmbed target is not
// ported, so the result is a url_transparent url_result to 'VHXEmbed'.

std::string title_case_words(const std::string& s) {
    std::string out;
    bool start = true;
    for (char c : s) {
        if (c == ' ' || c == '-') {
            out += c;
            start = true;
        } else if (start) {
            out += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            start = false;
        } else {
            out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
    }
    return out;
}

class DropoutIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Dropout"; }
    std::string valid_url() const override {
        return R"(https?://(?:watch\.)?dropout\.tv/(?:[^/?#]+/)*videos/(?P<id>[^/?#]+)/?(?:[?#]|$))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string display_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, display_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        if (webpage->find("<div id=\"watch-unauthorized\"") != std::string::npos) {
            throw ExtractorError("Login required", true);
        }
        std::string embed_url = rx_fatal(ctx, {R"(embed_url:\s*["'](.+?)["'])"}, *webpage,
                                         "embed url");
        std::string thumbnail;
        {
            auto t = og_search_thumbnail(*webpage, nonfatal_opts(ctx));
            if (t) {
                size_t q = t->find('?');
                thumbnail = q == std::string::npos ? *t : t->substr(0, q);
            }
        }
        std::string watch_info = get_element_by_id("watch-info", *webpage).value_or("");
        std::optional<std::string> title;
        {
            auto t = get_element_by_class("video-title", watch_info);
            if (t) title = clean_html(*t);
        }
        std::string season_episode;
        {
            auto text_el = get_element_by_class("text", watch_info);
            if (text_el) {
                auto se = get_element_by_class("site-font-secondary-color", *text_el);
                if (se) season_episode = *se;
            }
        }
        std::optional<long long> episode_number;
        {
            auto n = rx_group_opt(ctx, {R"(Episode (\d+))"}, season_episode, "episode");
            if (n) episode_number = int_or_none(Value(*n));
        }
        std::optional<long long> season_number;
        {
            auto n = rx_group_opt(ctx, {R"(Season (\d+),)"}, season_episode, "season");
            if (n) season_number = int_or_none(Value(*n));
        }
        std::optional<std::string> release_date;
        {
            auto d = rx_group_opt(
                ctx,
                {R"(data-meta-field-name=["']release_dates["'] data-meta-field-value=["'](.+?)["'])"},
                watch_info, "release date");
            if (d) release_date = unified_strdate(*d);
        }
        std::optional<std::string> series;
        {
            auto s = get_element_by_class("series-title", watch_info);
            if (s) series = clean_html(*s);
        }
        std::optional<std::string> description = html_search_meta(
            {"description"}, *webpage, std::nullopt, nonfatal_opts(ctx));
        std::string vid;
        {
            auto v = rx_group_opt(ctx, {R"(embed\.vhx\.tv/videos/(.+?)\?)"}, embed_url, "id");
            if (v) vid = *v;
        }
        std::string smuggled = smuggle_url(
            embed_url, Value::object({{"referer", Value("https://watch.dropout.tv")}}));
        Value extra = Value::object({
            {"id", Value(vid)},
            {"display_id", Value(display_id)},
            {"title", str_or_null(title)},
            {"description", str_or_null(description)},
            {"thumbnail", thumbnail.empty() ? Value() : Value(thumbnail)},
            {"series", str_or_null(series)},
            {"episode_number", ll_or_null(episode_number)},
            {"episode", (episode_number && title) ? Value(*title) : Value()},
            {"season_number", ll_or_null(season_number)},
            {"release_date", str_or_null(release_date)},
        });
        return url_result(smuggled, "VHXEmbed", vid, std::nullopt, true, extra);
    }
};

class DropoutSeasonIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "DropoutSeason"; }
    std::string valid_url() const override {
        return R"(https?://(?:watch\.)?dropout\.tv/(?P<id>[^\/$&?#]+)(?:/?$|/season:(?P<season>[0-9]+)/?$))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string season_id = match_id(url).value_or("");
        std::string season_num = "1";
        {
            auto m = match_valid_url(url);
            auto it = m.first.find("season");
            if (it != m.first.end() && !it->second.empty()) season_num = it->second;
        }
        std::string season_title = title_case_words(season_id);
        // Python title() on a hyphenated slug: str.replace('-', ' ').title()
        {
            std::string spaced;
            for (char c : season_id) spaced += (c == '-') ? ' ' : c;
            season_title = title_case_words(spaced);
        }
        Value entries = Value::array({});
        int page = 0;
        while (true) {
            std::string page_url = url + "?page=" + std::to_string(page + 1);
            auto webpage = ctx.webpage(page_url, season_id, false);
            if (!webpage) break;
            auto links = get_elements_html_by_class("browse-item-link", *webpage);
            std::vector<Value> items;
            for (const auto& link_html : links) {
                Value attrs = extract_attributes(link_html);
                auto href = jstr(attrs, "href");
                if (href) items.push_back(url_result(*href, "Dropout"));
            }
            for (const auto& e : items) entries.as_array().push_back(e);
            if (static_cast<int>(items.size()) < 24) break;
            ++page;
        }
        return playlist_result(entries, season_id + "-season-" + season_num,
                               season_title + " - Season " + season_num);
    }
};

}  // namespace

std::vector<Value> detik_extract_from_webpage(ExtractContext& ctx, const std::string& url,
                                              const std::string& webpage) {
    SearchOpts so;
    so.fatal = false;
    so.warn = ctx.warn;
    auto groups = search_regex_groups(
        {R"(<script\s*[^>]+src="https?://(aws)?cdn\.detik\.net\.id/(?P<type>flowplayer|detikVideo)[^>]+>\s*(?P<video_data>{[^}]+}))"},
        webpage, "playerjs", {"type", "video_data"}, so);
    if (!groups || !groups->is_array() || groups->as_array().size() != 2) return {};
    auto& ga = groups->as_array();
    if (ga[0].is_null() || ga[1].is_null()) return {};
    std::string player_type = ga[0].as_string();
    std::string video_data = ga[1].as_string();
    std::string display_id = url_basename(url);
    Value extra = Value::object({});
    std::string video_url;
    if (player_type == "flowplayer") {
        std::string fixed = video_data;
        std::replace(fixed.begin(), fixed.end(), '\'', '"');
        auto video_json = parse_json_ie(fixed, display_id);
        if (!video_json) return {};
        auto vu = jstr(*video_json, "videoUrl");
        if (!vu) return {};
        video_url = *vu;
        auto identifier = rx_fatal(ctx, {R"(identifier\s*:\s*'([^']+))"}, webpage, "identifier");
        extra.set("id", Value(identifier));
        auto image = jstr(*video_json, "imageUrl");
        if (image) extra.set("thumbnail", Value(*image));
    } else if (player_type == "detikVideo") {
        auto vu = rx_group_opt(ctx, {R"(videoUrl\s*:\s*['"]?([^"']+))"}, video_data, "videoUrl");
        if (!vu) return {};
        video_url = *vu;
        auto vid = html_search_meta({"video_id", "dtk:video_id"}, webpage, std::nullopt,
                                    nonfatal_opts(ctx));
        if (vid) extra.set("id", Value(*vid));
        auto image = rx_group_opt(ctx, {R"(imageUrl\s*:\s*['"]?([^"']+))"}, video_data,
                                  "videoUrl");
        if (image) extra.set("thumbnail", Value(*image));
        auto dur = html_search_meta({"duration"}, webpage, std::nullopt, nonfatal_opts(ctx));
        if (dur) {
            auto d = int_or_none(Value(*dur));
            if (d) extra.set("duration", Value(static_cast<double>(*d)));
        }
        auto rel = html_search_meta({"dtk:publishdateunix"}, webpage, std::nullopt,
                                    nonfatal_opts(ctx));
        if (rel) {
            auto ts = int_or_none(Value(*rel), 1000);
            if (ts) extra.set("release_timestamp", Value(static_cast<double>(*ts)));
        }
        auto created = html_search_meta({"dtk:createdateunix"}, webpage, std::nullopt,
                                        nonfatal_opts(ctx));
        if (created) {
            auto ts = int_or_none(Value(*created), 1000);
            if (ts) extra.set("timestamp", Value(static_cast<double>(*ts)));
        }
        auto author = html_search_meta({"dtk:author"}, webpage, std::nullopt,
                                       nonfatal_opts(ctx));
        if (author) {
            std::string stripped = trim(*author);
            auto up = rx_group_opt(ctx, {R"(([^-]+))"}, stripped, "uploader");
            if (up) extra.set("uploader", Value(*up));
        }
    } else {
        return {};
    }
    auto res = ctx.m3u8_formats_and_subtitles(video_url, display_id);
    Value fmts = Value::array({});
    for (const auto& f : res.first) fmts.as_array().push_back(f);
    Value json_ld = search_json_ld(webpage, display_id, false);
    std::optional<std::string> title, description;
    title = html_search_meta({"og:title", "originalTitle"}, webpage, std::nullopt,
                             nonfatal_opts(ctx));
    if (!title) title = html_extract_title(webpage, "title", nonfatal_opts(ctx));
    description = html_search_meta({"og:description", "twitter:description", "description"},
                                   webpage, std::nullopt, nonfatal_opts(ctx));
    Value tags = Value();
    auto kw = html_search_meta({"keywords", "keyword", "dtk:keywords"}, webpage,
                               std::nullopt, nonfatal_opts(ctx));
    if (kw) {
        Value arr = Value::array({});
        size_t pos = 0;
        while (true) {
            size_t comma = kw->find(',', pos);
            if (comma == std::string::npos) {
                arr.as_array().push_back(Value(kw->substr(pos)));
                break;
            }
            arr.as_array().push_back(Value(kw->substr(pos, comma - pos)));
            pos = comma + 1;
        }
        tags = arr;
    }
    Value tail = Value::object({
        {"display_id", Value(display_id)},
        {"title", str_or_null(title)},
        {"description", str_or_null(description)},
        {"formats", fmts},
        {"subtitles", res.second},
        {"tags", tags},
    });
    return {merge_dicts({json_ld, extra, tail})};
}


void register_group21_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out) {
    out.push_back(std::make_shared<DPlayIE>());
    out.push_back(std::make_shared<HGTVDeIE>());
    out.push_back(std::make_shared<GoDiscoveryIE>());
    out.push_back(std::make_shared<TravelChannelIE>());
    out.push_back(std::make_shared<CookingChannelIE>());
    out.push_back(std::make_shared<HGTVUsaIE>());
    out.push_back(std::make_shared<FoodNetworkIE>());
    out.push_back(std::make_shared<DestinationAmericaIE>());
    out.push_back(std::make_shared<InvestigationDiscoveryIE>());
    out.push_back(std::make_shared<AmHistoryChannelIE>());
    out.push_back(std::make_shared<ScienceChannelIE>());
    out.push_back(std::make_shared<DiscoveryLifeIE>());
    out.push_back(std::make_shared<AnimalPlanetIE>());
    out.push_back(std::make_shared<TLCIE>());
    out.push_back(std::make_shared<DiscoveryPlusItalyIE>());
    out.push_back(std::make_shared<DiscoveryPlusIE>());
    out.push_back(std::make_shared<DiscoveryPlusIndiaIE>());
    out.push_back(std::make_shared<DiscoveryNetworksDeIE>());
    out.push_back(std::make_shared<DiscoveryPlusItalyShowIE>());
    out.push_back(std::make_shared<DiscoveryPlusIndiaShowIE>());
    out.push_back(std::make_shared<DailymotionIE>());
    out.push_back(std::make_shared<DailymotionPlaylistIE>());
    out.push_back(std::make_shared<DailymotionSearchIE>());
    out.push_back(std::make_shared<DailymotionUserIE>());
    out.push_back(std::make_shared<DreiSatIE>());
    out.push_back(std::make_shared<DuoplayIE>());
    out.push_back(std::make_shared<DigitalConcertHallIE>());
    out.push_back(std::make_shared<DangalPlayIE>());
    out.push_back(std::make_shared<DangalPlaySeasonIE>());
    out.push_back(std::make_shared<DropoutIE>());
    out.push_back(std::make_shared<DropoutSeasonIE>());
}

}  // namespace ytdlp
