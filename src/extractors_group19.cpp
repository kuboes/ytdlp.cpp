// Site extractors, group 19: the deferred a..b sites (Bet/MTV, Box,
// BrainPOP, ABC/ABCIView, ADN) plus the dependency-light c-sites
// (Clyp, BuzzFeed, BYUtv, CanalAlpha, CanalPlus, CloudyCDN,
// CrowdBunker, ChilloutZone, Bundestag, CCC, CPAC, BrilliantPala,
// CaracolTV, Coub, CCMA, CTVNews, BibelTV, CuriosityStream, CSpan,
// CDA, Onet/ClipRs).
// Deviations from Python are noted at each extractor.
#include "extractors_group19.hpp"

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

#include <openssl/bn.h>
#include <openssl/hmac.h>

#include "aes.hpp"
#include "cookies.hpp"
#include "extractor_common.hpp"
#include "extractor_manifests.hpp"
#include "extractor_net.hpp"
#include "extractor_search.hpp"
#include "postprocessor.hpp"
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
    // Numeric group: use the int overload; group_index() only knows names.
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
// Fatal search (throws RegexNotFoundError on no match).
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
std::optional<std::string> og_title(ExtractContext& ctx, const std::string& html) {
    return og_search_title(html, nonfatal_opts(ctx));
}
std::optional<std::string> og_description(ExtractContext& ctx, const std::string& html) {
    return og_search_description(html, nonfatal_opts(ctx));
}
std::optional<std::string> og_thumbnail(ExtractContext& ctx, const std::string& html) {
    return og_search_thumbnail(html, nonfatal_opts(ctx));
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
std::string join_nonempty_str(const std::vector<std::optional<std::string>>& parts,
                              const std::string& delim) {
    std::string out;
    for (const auto& p : parts) {
        if (!p || p->empty()) continue;
        if (!out.empty()) out += delim;
        out += *p;
    }
    return out;
}
// hmac-sha256 hex digest, like hmac.new(key, msg, hashlib.sha256).hexdigest().
std::string hmac_sha256_hex(const std::string& key, const std::string& msg) {
    unsigned char sig[32];
    unsigned int sig_len = 0;
    HMAC(EVP_sha256(), key.data(), (int)key.size(),
         (const unsigned char*)msg.data(), msg.size(), sig, &sig_len);
    static const char* h = "0123456789abcdef";
    std::string out;
    for (unsigned int i = 0; i < sig_len; ++i) { out += h[sig[i] >> 4]; out += h[sig[i] & 15]; }
    return out;
}
// sha256 hex digest of a string (postprocessor.hpp's sha256_hex).
std::string sha256_hex_str(const std::string& s) { return sha256_hex(s); }
// Random hex string of k chars (Python: ''.join(random.choices('0123456789abcdef', k=k))).
std::string random_hex(int k) {
    static const char* h = "0123456789abcdef";
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<int> dist(0, 15);
    std::string out;
    for (int i = 0; i < k; ++i) out += h[dist(gen)];
    return out;
}
// Python's _search_json with a transform: returns the parsed Value or
// nullopt when not found (fatal=False).
std::optional<Value> search_json_opt(ExtractContext& ctx, const std::string& pattern,
                                     const std::string& text, const std::string& name,
                                     const std::optional<std::string>& video_id = std::nullopt,
                                     const std::function<std::string(const std::string&)>& transform = nullptr,
                                     const std::string& end_pattern = "") {
    auto v = search_json(pattern, text, name, video_id, end_pattern,
                         R"({(?s:.+)})", false, std::nullopt, transform, ctx.warn);
    if (v.is_null()) return std::nullopt;
    return v;
}

// Boilerplate for the common one-class-per-file extractors.
#define IE_CLASS(name, key, valid)                                    \
    class name : public InfoExtractor {                              \
    public:                                                          \
        std::string ie_key() const override { return key; }         \
        std::string valid_url() const override { return valid; }    \
        Value real_extract(const std::string& url, ExtractContext& ctx) override {

#define IE_END } };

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

// Python merge_dicts: the first non-None value wins (an empty string in
// the earlier dict is replaced by a later string).
Value merge_first(const Value& a, const Value& b) {
    Value out = a.deep_copy();
    if (!b.is_object()) return out;
    if (!out.is_object()) out = Value::object({});
    for (const auto& [k, v] : b.as_object()) {
        const Value* cur = out.find(k);
        if (!cur || cur->is_null()) {
            out.set(k, v);
        } else if (cur->is_string() && cur->as_string().empty() && v.is_string()) {
            out.set(k, v);
        }
    }
    return out;
}

// ---- mtv.py / bet.py: MTVServicesBaseIE + BetIE + MTVIE ----
// Deviation: token caching is per-instance memory only (no disk cache);
// the AdobePass MVPD branch raises an expected error (it needs a
// webpage-handle redirect flow the injected fetcher does not expose);
// _download_json 404 -> geo-restricted distinction is lost (the fetcher
// reports failure without a status), so a failed page JSON raises the
// generic download error.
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
        auto set_str = [&](const char* key, const Value& v) {
            if (v.is_string()) info.set(key, Value(v.as_string()));
        };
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

class BetIE : public MtvServicesBaseIE {
public:
    std::string ie_key() const override { return "Bet"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?bet\.com/(?:video-clips|episodes)/(?P<id>[\da-z]{6}))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        return mtv_extract(url, ctx);
    }
};

class MTVIE : public MtvServicesBaseIE {
public:
    std::string ie_key() const override { return "MTV"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?mtv\.com/(?:video-clips|episodes)/(?P<id>[\da-z]{6}))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        return mtv_extract(url, ctx);
    }
};

// ---- box.py: BoxIE ----
// Deviation: the TODO hls formats are not extracted either (Python only
// does dash), so behaviour matches.
IE_CLASS(BoxIE, "Box",
         R"(https?://(?:[^.]+\.)?(?P<service>app|ent)\.box\.com/s/(?P<shared_name>[^/?#]+)(?:/file/(?P<id>\d+))?)")
    auto [groups, pos] = match_valid_url(url);
    std::string shared_name = groups.count("shared_name") ? groups.at("shared_name") : "";
    std::string file_id = groups.count("id") ? groups.at("id") : "";
    std::string service = groups.count("service") ? groups.at("service") : "";
    auto webpage = ctx.webpage(url, file_id.empty() ? std::optional<std::string>(shared_name)
                                                    : std::optional<std::string>(file_id));
    if (!webpage) throw ExtractorError("Unable to download webpage");
    if (file_id.empty()) {
        auto post = search_json_opt(ctx, R"(Box\.postStreamData\s*=)", *webpage,
                                    "Box post-stream data", shared_name);
        if (!post) throw ExtractorError("Unable to extract Box post-stream data");
        const Value* shared_item = nullptr;
        if (const Value* v = jget(*post, "/app-api/enduserapp/shared-item")) shared_item = v;
        if (!shared_item || !shared_item->is_object())
            throw ExtractorError("Unable to extract shared item");
        if (jstr(*shared_item, "itemType").value_or("") != "file")
            throw ExtractorError("The requested resource is not a file", true);
        const Value* item_id = jget(*shared_item, "itemID");
        if (!item_id) throw ExtractorError("Unable to extract file id");
        file_id = item_id->is_string() ? item_id->as_string()
                                       : std::to_string((long long)item_id->as_number());
    }
    auto config = search_json_opt(ctx, R"(Box\.config\s*=)", *webpage, "Box config", file_id);
    if (!config) throw ExtractorError("Unable to extract Box config");
    std::string request_token = jstr(*config, "requestToken").value_or("");
    Value token_body = Value::object({{"fileIDs", Value::array({Value(file_id)})}});
    auto token_json = download_json(
        ctx.fetch, "https://" + service + ".box.com/app-api/enduserapp/elements/tokens", file_id,
        "Downloading token JSON metadata", true, token_body.dump(),
        {{"Content-Type", "application/json"},
         {"X-Request-Token", request_token},
         {"X-Box-EndUser-API", "sharedName=" + shared_name}});
    if (!token_json) throw ExtractorError("Unable to download token JSON");
    std::string access_token;
    if (const Value* f = jget(*token_json, file_id)) {
        access_token = jstr(*f, "read").value_or("");
    }
    std::string shared_link = "https://" + service + ".box.com/s/" + shared_name;
    auto f = ctx.json("https://api.box.com/2.0/files/" + file_id, file_id, true, std::nullopt,
                      {{"fields", "authenticated_download_url,created_at,created_by,description,extension,is_download_available,name,representations,size"}},
                      {{"Authorization", "Bearer " + access_token},
                       {"BoxApi", "shared_link=" + shared_link},
                       {"X-Rep-Hints", "[dash]"}});
    if (!f) throw ExtractorError("Unable to download file JSON metadata");
    std::string title = jstr(*f, "name").value_or("");
    std::map<std::string, std::string> query = {{"access_token", access_token},
                                                {"shared_link", shared_link}};
    std::vector<Value> formats;
    if (const Value* reps = jget(*f, "representations")) {
        if (const Value* entries = jget(*reps, "entries")) {
            if (entries->is_array()) {
                for (const Value& entry : entries->as_array()) {
                    if (jstr(entry, "representation").value_or("") != "dash") continue;
                    const Value* content = jget(entry, "content");
                    if (!content) continue;
                    auto tmpl = jstr(*content, "url_template");
                    if (!tmpl) continue;
                    std::string url_tmpl = *tmpl;
                    size_t p = url_tmpl.find("{+asset_path}");
                    if (p != std::string::npos) url_tmpl.replace(p, 13, "manifest.mpd");
                    std::map<std::string, std::vector<std::string>> query_v;
                    for (const auto& [k, v] : query) query_v[k] = {v};
                    std::string manifest_url = update_url_query(url_tmpl, query_v);
                    ManifestOpts o;
                    auto fmts = ctx.mpd_formats(manifest_url, file_id, o);
                    std::string extra = "";
                    {
                        size_t q = manifest_url.find('?');
                        if (q != std::string::npos) extra = manifest_url.substr(q + 1);
                    }
                    for (auto& fmt : fmts) {
                        fmt.set("extra_param_to_segment_url", Value(extra));
                        formats.push_back(fmt);
                    }
                }
            }
        }
    }
    Value info = Value::object({});
    info.set("id", Value(file_id));
    info.set("title", Value(title));
    Value fmts = Value::array({});
    for (auto& fmt : formats) fmts.as_array().push_back(fmt);
    info.set("formats", fmts);
    auto desc = jstr(*f, "description");
    info.set("description", desc ? Value(*desc) : Value());
    if (const Value* creator = jget(*f, "created_by")) {
        if (auto v = jstr(*creator, "name")) info.set("uploader", Value(*v));
        if (auto v = jstr(*creator, "id")) info.set("uploader_id", Value(*v));
        else if (const Value* idv = jget(*creator, "id")) {
            if (idv->is_number()) info.set("uploader_id", Value(std::to_string((long long)idv->as_number())));
        }
    }
    if (auto ca = jstr(*f, "created_at")) {
        if (auto ts = parse_iso8601(*ca)) info.set("timestamp", Value(static_cast<double>(*ts)));
    }
    return info;
IE_END

// ---- brainpop.py: BrainPOPBaseIE + BrainPOPIE + legacy variants ----
// Deviation: _perform_login is not ported (no credentials in context);
// login-gated videos raise the login-required error from the access
// check, like Python without credentials.
struct BrainPopSite {
    const char* origin;
    const char* video_url;
    const char* hls_url;
    const char* cdn_url;
};

class BrainPopBaseIE : public InfoExtractor {
protected:
    BrainPopSite site_;
    explicit BrainPopBaseIE(BrainPopSite site) : site_(site) {}
    std::vector<Value> assemble_formats(ExtractContext& ctx, const std::string& slug,
                                        const std::string& format_id, const std::string& display_id,
                                        const std::string& token, const Value& extra_fields) {
        std::vector<Value> formats;
        M3u8Opts o;
        o.ext = "mp4";
        o.m3u8_id = format_id + "-hls";
        o.fatal = false;
        std::string m3u8_url = urljoin(site_.hls_url, slug).value_or("") + ".m3u8?" + token;
        auto fmts = ctx.m3u8_formats(m3u8_url, display_id, o);
        formats.insert(formats.end(), fmts.begin(), fmts.end());
        Value mp4 = Value::object({
            {"format_id", Value(format_id)},
            {"url", Value(urljoin(site_.video_url, slug).value_or("") + "?" + token)},
        });
        formats.push_back(mp4);
        for (auto& f : formats) {
            if (extra_fields.is_object()) {
                for (const auto& [k, v] : extra_fields.as_object()) f.set(k, v);
            }
        }
        return formats;
    }
    std::vector<Value> extract_adaptive_formats(ExtractContext& ctx, const Value& data,
                                                const std::string& token, const std::string& display_id,
                                                const std::string& key_format, const Value& extra_fields) {
        std::vector<Value> formats;
        // (additional_key_format, extra fields) pairs, in Python order.
        std::vector<std::pair<std::string, Value>> variants = {
            {"%s", Value::object({})},
            {"ad_%s", Value::object({{"format_note", Value("Audio description")},
                                     {"source_preference", Value(-2.0)}})},
        };
        const char* qualities[2] = {"high", "low"};
        for (const auto& [add_fmt, add_fields] : variants) {
            for (int qi = 0; qi < 2; ++qi) {
                std::string key = key_format;
                size_t p = key.find("%s");
                if (p != std::string::npos) key.replace(p, 2, qualities[qi]);
                std::string full_key = add_fmt;
                p = full_key.find("%s");
                if (p != std::string::npos) full_key.replace(p, 2, key);
                const Value* v = jget(data, full_key);
                if (!v || !v->is_string()) continue;
                Value fields = extra_fields.deep_copy();
                fields.set("quality", Value((double)(-1 - qi)));
                if (add_fields.is_object()) {
                    for (const auto& [k, fv] : add_fields.as_object()) fields.set(k, fv);
                }
                auto fmts = assemble_formats(ctx, v->as_string(), full_key, display_id, token, fields);
                formats.insert(formats.end(), fmts.begin(), fmts.end());
            }
        }
        return formats;
    }
};

class BrainPOPIE : public BrainPopBaseIE {
public:
    BrainPOPIE() : BrainPopBaseIE({"https://www.brainpop.com", "https://svideos.brainpop.com",
                                   "https://hls.brainpop.com", "https://cdn.brainpop.com"}) {}
    std::string ie_key() const override { return "BrainPOP"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?brainpop\.com/(?P<slug>[^/]+/[^/]+/(?P<id>[^/?#&]+)))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [groups, pos] = match_valid_url(url);
        std::string slug = groups.count("slug") ? groups.at("slug") : "";
        std::string display_id = groups.count("id") ? groups.at("id") : "";
        auto movie = ctx.json("https://api.brainpop.com/api/content/published/bp/en/" + slug + "/movie?full=1",
                              display_id);
        if (!movie) throw ExtractorError("Unable to download movie data");
        const Value* movie_data = jget(*movie, "data");
        if (!movie_data) throw ExtractorError("Unable to extract movie data");
        const Value* topic_data = nullptr;
        auto topic = ctx.json("https://api.brainpop.com/api/content/published/bp/en/" + slug + "?full=1",
                              display_id, false);
        if (topic) {
            if (const Value* d = jget(*topic, "data")) topic_data = jget(*d, "topic");
        }
        if (!topic_data || !topic_data->is_object()) topic_data = jget(*movie_data, "topic");
        const Value* access = jget(*movie_data, "access");
        bool allow = false;
        std::string reason;
        if (access) {
            if (const Value* a = jget(*access, "allow")) allow = a->is_bool() && a->as_bool();
            reason = jstr(*access, "reason").value_or("");
        }
        if (!allow) {
            if (reason.find("logged") != std::string::npos)
                throw ExtractorError(reason, true);
            throw ExtractorError(reason, true);
        }
        const Value* feature = jget(*movie_data, "feature");
        if (!feature) throw ExtractorError("Unable to extract movie feature");
        const Value* feature_data = jget(*feature, "data");
        if (!feature_data) throw ExtractorError("Unable to extract movie feature data");
        std::vector<Value> formats;
        Value subtitles = Value::object({});
        Value extra = Value::object({
            {"language", Value(jstr(*feature, "language").value_or("en"))},
            {"language_preference", Value(10.0)},
        });
        auto fmts = extract_adaptive_formats(ctx, *feature_data,
                                             jstr(*feature_data, "token").value_or(""),
                                             display_id, "%s_v2", extra);
        formats.insert(formats.end(), fmts.begin(), fmts.end());
        if (const Value* loc = jget(*feature, "localization")) {
            if (loc->is_object()) {
                for (const auto& [lang, lf] : loc->as_object()) {
                    if (!lf.is_object()) continue;
                    Value lextra = Value::object({
                        {"language", Value(lang)},
                        {"language_preference", Value(-10.0)},
                    });
                    auto lfmts = extract_adaptive_formats(ctx, lf,
                                                          jstr(lf, "token").value_or(""),
                                                          display_id, "%s_v2", lextra);
                    formats.insert(formats.end(), lfmts.begin(), lfmts.end());
                }
            }
        }
        if (feature_data->is_object()) {
            for (const auto& [name, u] : feature_data->as_object()) {
                if (name.rfind("subtitles_", 0) != 0) continue;
                std::string lang = name.substr(10);
                if (!u.is_string() || u.as_string().empty()) continue;
                Value arr = Value::array({Value::object({
                    {"url", Value(urljoin(site_.cdn_url, u.as_string()).value_or(""))}})});
                subtitles.set(lang, arr);
            }
        }
        Value info = Value::object({});
        if (topic_data) {
            info.set("id", jstr(*topic_data, "topic_id") ? Value(*jstr(*topic_data, "topic_id")) : Value());
            if (auto v = jstr(*topic_data, "name")) info.set("title", Value(*v));
            if (auto v = jstr(*topic_data, "synopsis")) info.set("description", Value(*v));
        }
        info.set("display_id", Value(display_id));
        Value fa = Value::array({});
        for (auto& f : formats) fa.as_array().push_back(f);
        info.set("formats", fa);
        info.set("subtitles", subtitles);
        return info;
    }
};

class BrainPopLegacyBaseIE : public BrainPopBaseIE {
protected:
    explicit BrainPopLegacyBaseIE(BrainPopSite site) : BrainPopBaseIE(site) {}
    Value legacy_extract(const std::string& url, ExtractContext& ctx) {
        std::string display_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, display_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto topic = search_json_opt(ctx, R"(var\s+content\s*=\s*)", *webpage, "content data",
                                     display_id, nullptr, ";");
        if (!topic) throw ExtractorError("Unable to extract content data");
        std::string token = rx_fatal(ctx, {R"(ec_token\s*:\s*['"]([^'"]+))"}, *webpage, "video token");
        const Value* topic_data = nullptr;
        if (const Value* cat = jget(*topic, "category")) {
            if (const Value* unit = jget(*cat, "unit")) topic_data = jget(*unit, "topic");
        }
        if (!topic_data) throw ExtractorError("Unable to extract topic data");
        const Value* movies = jget(*topic_data, "movies");
        std::vector<Value> formats;
        if (movies) {
            auto fmts = extract_adaptive_formats(ctx, *movies, token, display_id, "%s",
                                                 Value::object({}));
            formats.insert(formats.end(), fmts.begin(), fmts.end());
        }
        Value info = Value::object({});
        if (const Value* idv = jget(*topic_data, "EntryID")) {
            info.set("id", idv->is_string() ? Value(idv->as_string())
                                            : Value(std::to_string((long long)idv->as_number())));
        }
        info.set("display_id", Value(display_id));
        if (auto v = jstr(*topic_data, "name")) info.set("title", Value(*v));
        if (auto v = jstr(*topic_data, "title")) info.set("alt_title", Value(*v));
        if (auto v = jstr(*topic_data, "synopsis")) info.set("description", Value(*v));
        Value fa = Value::array({});
        for (auto& f : formats) fa.as_array().push_back(f);
        info.set("formats", fa);
        return info;
    }
};

class BrainPOPJrIE : public BrainPopLegacyBaseIE {
public:
    BrainPOPJrIE() : BrainPopLegacyBaseIE({"https://jr.brainpop.com", "https://svideos-jr.brainpop.com",
                                           "https://hls-jr.brainpop.com", "https://cdn-jr.brainpop.com"}) {}
    std::string ie_key() const override { return "BrainPOPJr"; }
    std::string valid_url() const override {
        return R"(https?://jr\.brainpop\.com/(?P<slug>[^/]+/[^/]+/(?P<id>[^/?#&]+)))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        return legacy_extract(url, ctx);
    }
};
class BrainPOPELLIE : public BrainPopLegacyBaseIE {
public:
    BrainPOPELLIE() : BrainPopLegacyBaseIE({"https://ell.brainpop.com", "https://svideos-esl.brainpop.com",
                                            "https://hls-esl.brainpop.com", "https://cdn-esl.brainpop.com"}) {}
    std::string ie_key() const override { return "BrainPOPELL"; }
    std::string valid_url() const override {
        return R"(https?://ell\.brainpop\.com/(?P<slug>[^/]+/[^/]+/(?P<id>[^/?#&]+)))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        return legacy_extract(url, ctx);
    }
};
class BrainPOPEspIE : public BrainPopLegacyBaseIE {
public:
    BrainPOPEspIE() : BrainPopLegacyBaseIE({"https://esp.brainpop.com", "https://svideos.brainpop.com",
                                            "https://hls.brainpop.com", "https://cdn.brainpop.com/mx"}) {}
    std::string ie_key() const override { return "BrainPOPEsp"; }
    std::string valid_url() const override {
        return R"(https?://esp\.brainpop\.com/(?P<slug>[^/]+/[^/]+/(?P<id>[^/?#&]+)))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        return legacy_extract(url, ctx);
    }
};
class BrainPOPFrIE : public BrainPopLegacyBaseIE {
public:
    BrainPOPFrIE() : BrainPopLegacyBaseIE({"https://fr.brainpop.com", "https://svideos.brainpop.com",
                                           "https://hls.brainpop.com", "https://cdn.brainpop.com/fr"}) {}
    std::string ie_key() const override { return "BrainPOPFr"; }
    std::string valid_url() const override {
        return R"(https?://fr\.brainpop\.com/(?P<slug>[^/]+/[^/]+/(?P<id>[^/?#&]+)))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        return legacy_extract(url, ctx);
    }
};
class BrainPOPIlIE : public BrainPopLegacyBaseIE {
public:
    BrainPOPIlIE() : BrainPopLegacyBaseIE({"https://il.brainpop.com", "https://svideos.brainpop.com",
                                           "https://hls.brainpop.com", "https://cdn.brainpop.com/he"}) {}
    std::string ie_key() const override { return "BrainPOPIl"; }
    std::string valid_url() const override {
        return R"(https?://il\.brainpop\.com/(?P<slug>[^/]+/[^/]+/(?P<id>[^/?#&]+)))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        return legacy_extract(url, ctx);
    }
};

// ---- abc.py: ABCIE / ABCIViewIE / ABCIViewShowSeriesIE ----
IE_CLASS(ABCIE, "abc.net.au",
         R"(https?://(?:www\.)?abc\.net\.au/(?:news|btn|listen)/(?:[^/?#]+/){1,4}(?P<id>\d{5,}))")
    std::string video_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    // mobj 1: direct audio download link.
    std::optional<Value> urls_info;
    bool youtube = false;
    bool video = false;
    {
        std::optional<std::string> dl = rx_group_opt(
            ctx, {R"RE(<a\s+href="([^"]+)"\s+data-duration="\d+"\s+title="Download audio directly">)RE"},
            *webpage, "download audio");
        if (dl) {
            urls_info = Value::object({{"url", Value(*dl)}});
            youtube = false;
            video = false;
        }
    }
    if (!urls_info) {
        std::optional<std::string> yt = rx_group_opt(
            ctx, {R"RE(<a href="(http://www\.youtube\.com/watch\?v=[^"]+)"><span><strong>External Link:</strong>)RE"},
            *webpage, "youtube link");
        if (!yt) {
            yt = rx_group_opt(
                ctx, {R"RE(<iframe width="100%" src="(//www\.youtube-nocookie\.com/embed/[^?"]+))RE"},
                *webpage, "youtube embed");
        }
        if (yt) {
            urls_info = Value::object({{"url", Value(*yt)}});
            youtube = true;
            video = true;
        }
    }
    if (!urls_info) {
        // (type)"sources"|"files"|"renditions": [ ... ]
        std::optional<std::string> type;
        std::optional<std::string> json_data;
        {
            auto m = search_regex_group(
                {R"RE("(?P<type>sources|files|renditions)":\s*(?P<json_data>\[[^\]]+\]))RE"},
                *webpage, "sources", "type", nonfatal_opts(ctx));
            if (m && m->is_string()) {
                // group extraction above only returns one group; re-run for json_data.
                auto jd = search_regex_group(
                    {R"RE("(?P<type>sources|files|renditions)":\s*(?P<json_data>\[[^\]]+\]))RE"},
                    *webpage, "sources", "json_data", nonfatal_opts(ctx));
                type = m->as_string();
                if (jd && jd->is_string()) json_data = jd->as_string();
            }
        }
        if (!json_data) {
            auto m = search_regex_group(
                {R"RE(inline(?P<type>Video|Audio|YouTube)Data\.push\((?P<json_data>[^)]+)\);)RE"},
                *webpage, "inline data", "type", nonfatal_opts(ctx));
            if (m && m->is_string()) {
                auto jd = search_regex_group(
                    {R"RE(inline(?P<type>Video|Audio|YouTube)Data\.push\((?P<json_data>[^)]+)\);)RE"},
                    *webpage, "inline data", "json_data", nonfatal_opts(ctx));
                type = m->as_string();
                if (jd && jd->is_string()) json_data = jd->as_string();
            }
        }
        if (!json_data) {
            auto expired = html_rx_opt(ctx, {R"RE((?s)class="expired-(?:video|audio)".+?<span>(.+?)</span>)RE"},
                                       *webpage, "expired");
            if (expired) throw ExtractorError("abc.net.au said: " + *expired, true);
            throw ExtractorError("Unable to extract video urls");
        }
        auto parsed = parse_json_ie(*json_data, video_id,
                                    [](const std::string& s) { return js_to_json(s); }, true);
        if (!parsed) throw ExtractorError("Unable to parse video urls");
        urls_info = *parsed;
        youtube = type.value_or("") == "YouTube";
        video = type.value_or("") == "Video";
        if (!video && urls_info->is_array() && !urls_info->as_array().empty()) {
            const Value& first = urls_info->as_array()[0];
            auto ct = jstr(first, "contentType");
            if (!ct) ct = jstr(first, "MIMEType");
            if (ct && *ct == "video/mp4") video = true;
        }
    }
    std::vector<Value> url_list;
    if (urls_info->is_array()) url_list = urls_info->as_array();
    else url_list = {*urls_info};
    if (youtube) {
        Value entries = Value::array({});
        for (const Value& u : url_list) {
            if (auto s = jstr(u, "url")) entries.as_array().push_back(url_result(*s));
        }
        return playlist_result(entries, video_id);
    }
    std::vector<Value> formats;
    for (const Value& url_info : url_list) {
        if (!url_info.is_object()) continue;
        std::optional<long long> height = jint_opt(jget(url_info, "height"));
        std::optional<long long> bitrate = jint_opt(jget(url_info, "bitrate"));
        std::optional<long long> width = jint_opt(jget(url_info, "width"));
        std::optional<std::string> format_id;
        std::string u = jstr(url_info, "url").value_or("");
        {
            std::smatch m;
            std::regex re(R"(_(?:(\d+)|(\d+)k)\.mp4$)");
            if (std::regex_search(u, m, re)) {
                if (m[1].matched) {
                    if (!height) height = std::stoll(m[1].str());
                    if (!width) {
                        auto label = jstr(url_info, "label");
                        if (label) width = int_or_none(Value(*label));
                    }
                } else if (m[2].matched) {
                    if (!bitrate) bitrate = std::stoll(m[2].str());
                    format_id = jstr(url_info, "label");
                }
            }
        }
        Value f = Value::object({});
        f.set("url", Value(u));
        if (video) {
            if (auto c = jstr(url_info, "codec")) f.set("vcodec", Value(*c));
        } else {
            f.set("vcodec", Value("none"));
        }
        if (width) f.set("width", Value(static_cast<double>(*width)));
        if (height) f.set("height", Value(static_cast<double>(*height)));
        if (bitrate) f.set("tbr", Value(static_cast<double>(*bitrate)));
        if (auto fs = jint_opt(jget(url_info, "filesize"))) f.set("filesize", Value(static_cast<double>(*fs)));
        if (format_id) f.set("format_id", Value(*format_id));
        formats.push_back(f);
    }
    Value info = Value::object({});
    info.set("id", Value(video_id));
    if (auto t = og_title(ctx, *webpage)) info.set("title", Value(*t));
    Value fmts = Value::array({});
    for (auto& f : formats) fmts.as_array().push_back(f);
    info.set("formats", fmts);
    {
        SearchOpts o = nonfatal_opts(ctx);
        if (auto d = html_search_meta({"og:description", "description"}, *webpage, std::nullopt, o))
            info.set("description", Value(*d));
        if (auto th = html_search_meta({"og:image"}, *webpage, std::nullopt, o))
            info.set("thumbnail", Value(*th));
    }
    return info;
IE_END

IE_CLASS(ABCIViewIE, "abc.net.au:iview",
         R"(https?://iview\.abc\.net\.au/(?:[^/]+/)*video/(?P<id>[^/?#]+))")
    std::string video_id = match_id(url).value_or("");
    auto video_params = ctx.json("https://iview.abc.net.au/api/programs/" + video_id, video_id);
    if (!video_params) throw ExtractorError("Unable to download program JSON");
    std::string title = unescape_html(jstr(*video_params, "title").value_or(
        jstr(*video_params, "seriesTitle").value_or("")));
    const Value* stream = nullptr;
    if (const Value* pl = jget(*video_params, "playlist")) {
        if (pl->is_array()) {
            for (const Value& s : pl->as_array()) {
                std::string t = jstr(s, "type").value_or("");
                if (t == "program" || t == "livestream") { stream = &s; break; }
            }
        }
    }
    if (!stream) throw ExtractorError("Unable to extract stream");
    std::string house_number = jstr(*video_params, "episodeHouseNumber").value_or(video_id);
    std::string path = "/auth/hls/sign?ts=" + std::to_string((long long)std::time(nullptr)) +
                       "&hn=" + house_number + "&d=android-tablet";
    std::string sig = hmac_sha256_hex("android.content.res.Resources", path);
    auto token = ctx.webpage("http://iview.abc.net.au" + path + "&sig=" + sig, video_id);
    if (!token) throw ExtractorError("Unable to download token");
    std::vector<Value> formats;
    const char* sds[4] = {"1080", "720", "sd", "sd-low"};
    for (const char* sd : sds) {
        std::optional<std::string> sd_url;
        if (const Value* streams = jget(*stream, "streams")) {
            if (const Value* hls = jget(*streams, "hls")) {
                if (auto v = jstr(*hls, sd)) sd_url = *v;
            }
        }
        if (!sd_url) continue;
        std::string tok_url = update_url_query(*sd_url, {{"hdnea", {*token}}});
        M3u8Opts o;
        o.ext = "mp4";
        o.entry_protocol = "m3u8_native";
        o.m3u8_id = "hls";
        o.fatal = false;
        auto fmts = ctx.m3u8_formats(tok_url, video_id, o);
        if (!fmts.empty()) { formats = fmts; break; }
    }
    Value subtitles = Value::object({});
    if (const Value* caps = jget(*stream, "captions")) {
        if (auto src = jstr(*caps, "src-vtt")) {
            subtitles.set("en", Value::array({Value::object({
                {"url", Value(*src)}, {"ext", Value("vtt")}})}) );
        }
    }
    bool is_live = jstr(*video_params, "livestream").value_or("") == "1";
    Value info = Value::object({});
    info.set("id", Value(video_id));
    info.set("title", Value(title));
    if (auto v = jstr(*video_params, "description")) info.set("description", Value(*v));
    if (auto v = jstr(*video_params, "thumbnail")) info.set("thumbnail", Value(*v));
    if (auto v = jint_opt(jget(*video_params, "eventDuration")))
        info.set("duration", Value(static_cast<double>(*v)));
    if (auto d = jstr(*video_params, "pubDate")) {
        if (auto ts = parse_iso8601(*d, ' ')) info.set("timestamp", Value(static_cast<double>(*ts)));
    }
    if (auto v = jstr(*video_params, "seriesTitle"))
        info.set("series", Value(unescape_html(*v)));
    std::string series_id = jstr(*video_params, "seriesHouseNumber").value_or(video_id.substr(0, 7));
    info.set("series_id", Value(series_id));
    if (auto n = rx_group_opt(ctx, {R"(\bSeries\s+(\d+)\b)"}, title, "season number"))
        info.set("season_number", Value((double)std::stoll(*n)));
    if (auto n = rx_group_opt(ctx, {R"(\bEp\s+(\d+)\b)"}, title, "episode number"))
        info.set("episode_number", Value((double)std::stoll(*n)));
    {
        std::string ep;
        std::smatch m;
        std::regex re(R"(^(?:Series\s+\d+)?\s*(?:Ep\s+\d+)?\s*(.*)$)");
        if (std::regex_search(title, m, re)) ep = trim(m[1].str());
        if (!ep.empty()) info.set("episode", Value(ep));
    }
    info.set("episode_id", Value(house_number));
    if (auto v = jstr(*video_params, "channel")) info.set("uploader_id", Value(*v));
    Value fmts = Value::array({});
    for (auto& f : formats) fmts.as_array().push_back(f);
    info.set("formats", fmts);
    info.set("subtitles", subtitles);
    info.set("is_live", Value(is_live));
    return info;
IE_END

IE_CLASS(ABCIViewShowSeriesIE, "abc.net.au:iview:showseries",
         R"(https?://iview\.abc\.net\.au/show/(?P<id>[^/]+)(?:/series/\d+)?$)")
    std::string show_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, show_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    auto video_data = search_json_opt(ctx, R"(window\.__INITIAL_STATE__\s*=\s*['"])", *webpage,
                                      "initial state", show_id,
                                      [](const std::string& x) {
                                          // Python: x.encode().decode('unicode_escape')
                                          std::string out;
                                          for (size_t i = 0; i < x.size(); ++i) {
                                              if (x[i] == '\\' && i + 1 < x.size()) {
                                                  char c = x[++i];
                                                  if (c == 'n') out += '\n';
                                                  else if (c == 't') out += '\t';
                                                  else if (c == 'r') out += '\r';
                                                  else if (c == '\\') out += '\\';
                                                  else if (c == '\'') out += '\'';
                                                  else if (c == '"') out += '"';
                                                  else if (c == 'u' && i + 4 < x.size()) {
                                                      int cp = std::stoi(x.substr(i + 1, 4), nullptr, 16);
                                                      i += 4;
                                                      if (cp < 0x80) out += (char)cp;
                                                      else if (cp < 0x800) {
                                                          out += (char)(0xC0 | (cp >> 6));
                                                          out += (char)(0x80 | (cp & 63));
                                                      } else {
                                                          out += (char)(0xE0 | (cp >> 12));
                                                          out += (char)(0x80 | ((cp >> 6) & 63));
                                                          out += (char)(0x80 | (cp & 63));
                                                      }
                                                  } else { out += '\\'; out += c; }
                                              } else {
                                                  out += x[i];
                                              }
                                          }
                                          return out;
                                      },
                                      R"(['"]\s*;)");
    if (!video_data) throw ExtractorError("Unable to extract initial state");
    const Value* embedded = nullptr;
    if (const Value* route = jget(*video_data, "route")) {
        if (const Value* pd = jget(*route, "pageData")) embedded = jget(*pd, "_embedded");
    }
    if (!embedded) throw ExtractorError("Unable to extract embedded data");
    std::optional<std::string> highlight;
    if (const Value* hv = jget(*embedded, "highlightVideo"))
        highlight = jstr(*hv, "shareUrl");
    // Python: _yes_playlist(show_id, bool(highlight)) — noplaylist param
    // decides; the fixture has no noplaylist, so the playlist path wins.
    bool noplaylist = false;
    if (const Value* np = ctx.params.find("noplaylist"))
        noplaylist = np->is_bool() && np->as_bool();
    if (noplaylist && highlight) {
        return url_result(*highlight, "ABCIView");
    }
    const Value* series = jget(*embedded, "selectedSeries");
    if (!series) throw ExtractorError("Unable to extract series");
    Value entries = Value::array({});
    if (const Value* emb = jget(*series, "_embedded")) {
        if (const Value* ve = jget(*emb, "videoEpisodes")) {
            std::vector<const Value*> items;
            if (ve->is_array()) {
                for (const Value& it : ve->as_array()) items.push_back(&it);
            } else if (const Value* its = jget(*ve, "items")) {
                if (its->is_array()) {
                    for (const Value& it : its->as_array()) items.push_back(&it);
                }
            }
            for (const Value* it : items) {
                if (auto u = jstr(*it, "shareUrl")) {
                    if (auto ok = url_or_none(*u))
                        entries.as_array().push_back(url_result(*ok, "ABCIView"));
                }
            }
        }
    }
    std::optional<std::string> series_title;
    if (auto v = jstr(*series, "title")) series_title = *v;
    else if (auto v = jstr(*series, "displaySubtitle")) series_title = *v;
    std::optional<std::string> show_title;
    if (auto v = jstr(*series, "showTitle")) show_title = *v;
    else if (auto v = jstr(*series, "displayTitle")) show_title = *v;
    Value thumb;
    if (const Value* th = jget(*series, "thumbnail")) {
        if (const Value* imgs = jget(*th, "images")) {
            if (imgs->is_array()) {
                for (const Value& im : imgs->as_array()) {
                    if (jstr(im, "name").value_or("") == "seriesThumbnail") {
                        if (auto u = jstr(im, "url")) { thumb = Value(*u); break; }
                    }
                }
            }
        }
    }
    Value info = playlist_result(entries, jstr(*series, "id").value_or(""), series_title,
                                 jstr(*series, "description"));
    if (show_title) info.set("series", Value(*show_title));
    if (series_title) info.set("season", Value(*series_title));
    // Python quirk: thumbnail is the whole thumbnail dict, not the url.
    if (const Value* th = jget(*series, "thumbnail")) info.set("thumbnail", *th);
    return info;
IE_END

// ---- adn.py: ADNBaseIE + ADNIE + ADNSeasonIE ----
// Deviation: the links POST retry only retries on any download failure
// (the fetcher carries no HTTP status, so the Python 401-only retry
// cannot be distinguished); the RSA message uses compact JSON (Python
// uses json.dumps with spaces) — the server decrypts either form.
// _perform_login is not ported (no credentials in context).
std::vector<uint8_t> hex_decode_str(const std::string& hex) {
    auto val = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return 0;
    };
    std::vector<uint8_t> out;
    for (size_t i = 0; i + 1 < hex.size(); i += 2)
        out.push_back((uint8_t)(val(hex[i]) * 16 + val(hex[i + 1])));
    return out;
}

class AdnBaseIE : public InfoExtractor {
protected:
    std::map<std::string, std::string> headers_;
    std::string k_;
    static const char* kRsaN;
    AdnBaseIE() {
        headers_["X-Target-Distribution"] = "fr";
    }
    // RSA-encrypt the PKCS#1 v1.5 padded message with the ADN public key,
    // base64-encoded (Python: base64.b64encode(pow(...).to_bytes(...))).
    std::string rsa_encrypt_message(const std::vector<int>& padded) {
        std::vector<uint8_t> bytes;
        for (int b : padded) bytes.push_back((uint8_t)b);
        BIGNUM* n = nullptr;
        BN_hex2bn(&n, kRsaN);
        BIGNUM* e = BN_new();
        BN_set_word(e, 65537);
        BIGNUM* m = BN_bin2bn(bytes.data(), (int)bytes.size(), nullptr);
        BN_CTX* bctx = BN_CTX_new();
        BIGNUM* enc = BN_new();
        BN_mod_exp(enc, m, e, n, bctx);
        int key_size = (BN_num_bits(n) + 7) / 8;
        std::vector<uint8_t> out(key_size);
        BN_bn2binpad(enc, out.data(), key_size);
        BN_free(n); BN_free(e); BN_free(m); BN_free(enc); BN_CTX_free(bctx);
        return base64_encode_bytes(out);
    }
    Value get_subtitles(const std::string& sub_url, const std::string& video_id, ExtractContext& ctx) {
        if (sub_url.empty()) return Value();
        auto enc = ctx.webpage(sub_url, video_id, false);
        std::string enc_subtitles = enc.value_or("{}");
        auto loc_json = parse_json_ie(enc_subtitles, video_id, nullptr, false);
        std::optional<std::string> location;
        if (loc_json) location = jstr(*loc_json, "location");
        if (location) {
            auto enc2 = download_webpage(ctx.fetch, *location, video_id, "Downloading subtitles data",
                                         false, std::nullopt,
                                         {{"Origin", "https://animationdigitalnetwork.fr"}});
            if (enc2) enc_subtitles = *enc2;
        }
        if (enc_subtitles.empty()) return Value();
        std::vector<uint8_t> cipher = base64_decode_bytes(enc_subtitles.substr(24));
        std::vector<uint8_t> key = hex_decode_str(k_ + "7fac1178830cfe0c");
        std::vector<uint8_t> iv = base64_decode_bytes(enc_subtitles.substr(0, 24));
        std::vector<uint8_t> dec = unpad_pkcs7(aes_cbc_decrypt_bytes(cipher, key, iv));
        std::string dec_str(dec.begin(), dec.end());
        auto subs_json = parse_json_ie(dec_str, std::nullopt, nullptr, false);
        if (!subs_json || !subs_json->is_object()) return Value();
        Value subtitles = Value::object({});
        for (const auto& [sub_lang_in, sub] : subs_json->as_object()) {
            if (!sub.is_array()) continue;
            std::string sub_lang = sub_lang_in;
            if (sub_lang == "vostf") sub_lang = "fr";
            else if (sub_lang == "vostde") sub_lang = "de";
            std::string ssa = "[Script Info]\nScriptType:V4.00\n[V4 Styles]\n"
                "Format: Name,Fontname,Fontsize,PrimaryColour,SecondaryColour,TertiaryColour,BackColour,Bold,Italic,BorderStyle,Outline,Shadow,Alignment,MarginL,MarginR,MarginV,AlphaLevel,Encoding\n"
                "Style: Default,Arial,18,16777215,16777215,16777215,0,-1,0,1,1,0,2,20,20,20,0,0\n[Events]\n"
                "Format: Marked,Start,End,Style,Name,MarginL,MarginR,MarginV,Effect,Text";
            for (const Value& current : sub.as_array()) {
                if (!current.is_object()) continue;
                auto start = fnum_opt(jget(current, "startTime"));
                auto end = fnum_opt(jget(current, "endTime"));
                auto text = jstr(current, "text");
                if (!start || !end || !text) continue;
                std::string line_align = jstr(current, "lineAlign").value_or("");
                std::string pos_align = jstr(current, "positionAlign").value_or("");
                int alignment = 2;
                if (pos_align == "start") alignment = 1;
                else if (pos_align == "end") alignment = 3;
                if (line_align == "middle") alignment += 8;
                else if (line_align == "end") alignment += 4;
                std::string t = *text;
                size_t p = 0;
                while ((p = t.find('\n', p)) != std::string::npos) { t.replace(p, 1, "\\N"); p += 2; }
                auto rep = [&](const std::string& from, const std::string& to) {
                    size_t q = 0;
                    while ((q = t.find(from, q)) != std::string::npos) { t.replace(q, from.size(), to); q += to.size(); }
                };
                rep("<i>", "{\\i1}");
                rep("</i>", "{\\i0}");
                ssa += "\nDialogue: Marked=0," + ass_subtitles_timecode(*start) + "," +
                       ass_subtitles_timecode(*end) + ",Default,,0,0,0,," +
                       (alignment != 2 ? "{\\a" + std::to_string(alignment) + "}" : "") + t;
            }
            Value arr = Value::array({
                Value::object({{"ext", Value("json")}, {"data", Value(sub.dump())}}),
                Value::object({{"ext", Value("ssa")}, {"data", Value(ssa)}}),
            });
            subtitles.set(sub_lang, arr);
        }
        return subtitles;
    }
};
const char* AdnBaseIE::kRsaN =
    "9B42B08905199A5CCE2026274399CA560ECB209EE9878A708B1C0812E1BB8CB5D"
    "1FB7441861147C1A1F2F3A0476DD63A9CAC20D3E983613346850AA6CB38F16DC7D7"
    "20FD7D86FC6E5B3D5BBC72E14CD0BF9E869F2CEA2CCAD648F1DCE38F1FF916CEFB2"
    "D339B64AA0264372344BC775E265E8A852F88144AB0BD9AA06C1A4ABB";

class ADNIE : public AdnBaseIE {
public:
    std::string ie_key() const override { return "ADN"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?animationdigitalnetwork\.com/(?:(?P<lang>de)/)?video/[^/?#]+/(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [groups, pos] = match_valid_url(url);
        std::string lang = groups.count("lang") ? groups.at("lang") : "";
        std::string video_id = groups.count("id") ? groups.at("id") : "";
        headers_["X-Target-Distribution"] = lang.empty() ? "fr" : lang;
        if (headers_.count("Authorization")) {
            auto profile = configuration_arg(ctx.params, "profile_id", "ADN",
                                             std::vector<std::string>{"1"});
            if (!profile.empty()) headers_["X-Profile-ID"] = profile[0];
        }
        std::string video_base_url = "https://gw.api.animationdigitalnetwork.fr/player/video/" + video_id + "/";
        auto player_json = ctx.json(video_base_url + "configuration", video_id, true, std::nullopt,
                                    {}, headers_);
        if (!player_json) throw ExtractorError("Unable to download player config");
        const Value* player = jget(*player_json, "player");
        if (!player) throw ExtractorError("Unable to extract player");
        const Value* options = jget(*player, "options");
        if (!options) throw ExtractorError("Unable to extract player options");
        const Value* user = jget(*options, "user");
        bool has_access = false;
        if (user) {
            if (const Value* ha = jget(*user, "hasAccess")) has_access = ha->is_bool() && ha->as_bool();
        }
        if (!has_access) {
            std::optional<std::string> start_date;
            if (const Value* video = jget(*options, "video"))
                start_date = jstr(*video, "startDate");
            long long start_ts = 0;
            if (start_date) {
                if (auto ts = parse_iso8601(*start_date)) start_ts = *ts;
            }
            if (start_ts > (long long)std::time(nullptr))
                throw ExtractorError("This video is not available yet. Release date: " +
                                     start_date.value_or(""), true);
            throw ExtractorError("This video requires a subscription", true);
        }
        std::string refresh_url = jstr(*user, "refreshTokenUrl").value_or(
            "https://gw.api.animationdigitalnetwork.fr/player/refresh/token");
        std::string refresh_token = jstr(*user, "refreshToken").value_or("");
        auto token_json = download_json(ctx.fetch, refresh_url, video_id, "Downloading access token",
                                        true, std::string(""),
                                        {{"X-Player-Refresh-Token", refresh_token}});
        if (!token_json) throw ExtractorError("Unable to download access token");
        std::string token = jstr(*token_json, "token").value_or("");
        std::string links_url;
        if (const Value* video = jget(*options, "video")) {
            if (auto u = jstr(*video, "url")) links_url = *u;
        }
        if (links_url.empty()) links_url = video_base_url + "link";
        k_ = random_hex(16);
        Value msg = Value::object({{"k", Value(k_)}, {"t", Value(token)}});
        std::string message = msg.dump();
        int key_size = 0;
        {
            BIGNUM* n = nullptr;
            BN_hex2bn(&n, kRsaN);
            key_size = (BN_num_bits(n) + 7) / 8;
            BN_free(n);
        }
        std::vector<int> msg_bytes;
        for (char c : message) msg_bytes.push_back((unsigned char)c);
        std::string authorization;
        Value links_data;
        std::map<std::string, std::string> link_headers = headers_;
        std::map<std::string, std::string> link_query = {{"freeWithAds", "true"},
                                                         {"adaptive", "false"},
                                                         {"withMetadata", "true"},
                                                         {"source", "Web"}};
        bool got_links = false;
        for (int attempt = 0; attempt < 3 && !got_links; ++attempt) {
            std::vector<int> padded = pkcs1pad(msg_bytes, key_size);
            authorization = rsa_encrypt_message(padded);
            link_headers["X-Player-Token"] = authorization;
            try {
                auto ld = download_json(ctx.fetch, links_url, video_id,
                                        "Downloading links JSON metadata", true, std::nullopt,
                                        link_headers, link_query);
                if (ld) { links_data = *ld; got_links = true; }
            } catch (const ExtractorError&) {
                if (attempt == 2) throw;
            }
        }
        if (!got_links) throw ExtractorError("Giving up retrying");
        const Value* links = jget(links_data, "links");
        const Value* metas = jget(links_data, "metadata");
        const Value* video_info = jget(links_data, "video");
        std::string sub_url;
        if (links) {
            if (const Value* subs = jget(*links, "subtitles")) sub_url = jstr(*subs, "all").value_or("");
        }
        std::string title = metas ? jstr(*metas, "title").value_or("") : "";
        std::vector<Value> formats;
        if (links) {
            if (const Value* streaming = jget(*links, "streaming")) {
                if (streaming->is_object()) {
                    for (const auto& [format_id, qualities] : streaming->as_object()) {
                        if (!qualities.is_object()) continue;
                        for (const auto& [quality, lb_url] : qualities.as_object()) {
                            if (!lb_url.is_string()) continue;
                            auto lb_data = download_json(ctx.fetch, lb_url.as_string(), video_id,
                                                       "Downloading " + format_id + " " + quality +
                                                           " JSON metadata",
                                                       false, std::nullopt, headers_);
                            if (!lb_data) continue;
                            auto m3u8_url = jstr(*lb_data, "location");
                            if (!m3u8_url) continue;
                            M3u8Opts o;
                            o.ext = "mp4";
                            o.entry_protocol = "m3u8_native";
                            o.m3u8_id = format_id;
                            o.fatal = false;
                            auto fmts = ctx.m3u8_formats(*m3u8_url, video_id, o);
                            for (auto& f : fmts) {
                                if (format_id == "vf") f.set("language", Value("fr"));
                                else if (format_id == "vde") f.set("language", Value("de"));
                                formats.push_back(f);
                            }
                        }
                    }
                }
            }
        }
        if (formats.empty())
            throw ExtractorError("This video requires a subscription", true);
        auto video_json = ctx.json("https://gw.api.animationdigitalnetwork.fr/video/" + video_id,
                                   video_id, false, std::nullopt, {}, headers_);
        Value video = Value::object({});
        if (video_json) {
            if (const Value* v = jget(*video_json, "video")) video = *v;
        }
        const Value* show = jget(video, "show");
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("title", Value(title));
        std::optional<std::string> desc = metas ? jstr(*metas, "summary") : std::nullopt;
        if (!desc) desc = jstr(video, "summary");
        if (desc) {
            std::string d = trim(*desc);
            info.set("description", d.empty() ? Value() : Value(d));
        }
        std::optional<std::string> thumb = video_info ? jstr(*video_info, "image") : std::nullopt;
        if (!thumb) thumb = jstr(*player, "image");
        if (thumb) info.set("thumbnail", Value(*thumb));
        Value fa = Value::array({});
        for (auto& f : formats) fa.as_array().push_back(f);
        info.set("formats", fa);
        Value subs = get_subtitles(sub_url, video_id, ctx);
        info.set("subtitles", subs);
        std::optional<std::string> episode = metas ? jstr(*metas, "subtitle") : std::nullopt;
        if (!episode) episode = jstr(video, "name");
        if (episode) info.set("episode", Value(*episode));
        if (auto v = jint_opt(jget(video, "shortNumber")))
            info.set("episode_number", Value(static_cast<double>(*v)));
        if (show) {
            if (auto v = jstr(*show, "title")) info.set("series", Value(*v));
        }
        if (auto v = jint_opt(jget(video, "season")))
            info.set("season_number", Value(static_cast<double>(*v)));
        std::optional<long long> dur;
        if (video_info) dur = jint_opt(jget(*video_info, "duration"));
        if (!dur) dur = jint_opt(jget(video, "duration"));
        if (dur) info.set("duration", Value(static_cast<double>(*dur)));
        if (auto rd = jstr(video, "releaseDate")) {
            if (auto d = unified_strdate(*rd)) info.set("release_date", Value(*d));
        }
        std::optional<double> rating;
        if (auto v = fnum_opt(jget(video, "rating"))) rating = v;
        else if (metas) rating = fnum_opt(jget(*metas, "rating"));
        if (rating) info.set("average_rating", Value(*rating));
        if (auto v = jint_opt(jget(video, "commentsCount")))
            info.set("comment_count", Value(static_cast<double>(*v)));
        return info;
    }
};

class ADNSeasonIE : public AdnBaseIE {
public:
    std::string ie_key() const override { return "ADNSeason"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?animationdigitalnetwork\.com/(?:(?P<lang>de)/)?video/(?P<id>\d+)[^/?#]*/?(?:$|[#?]))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [groups, pos] = match_valid_url(url);
        std::string lang = groups.count("lang") ? groups.at("lang") : "";
        std::string video_show_slug = groups.count("id") ? groups.at("id") : "";
        headers_["X-Target-Distribution"] = lang.empty() ? "fr" : lang;
        auto show_json = ctx.json("https://gw.api.animationdigitalnetwork.fr/show/" + video_show_slug + "/",
                                  video_show_slug, true, std::nullopt, {}, headers_);
        if (!show_json) throw ExtractorError("Unable to download show JSON");
        const Value* show = jget(*show_json, "show");
        if (!show) throw ExtractorError("Unable to extract show");
        std::string show_id = jstr(*show, "id").value_or("");
        if (show_id.empty()) {
            if (const Value* idv = jget(*show, "id"))
                show_id = std::to_string((long long)idv->as_number());
        }
        auto episodes = ctx.json("https://gw.api.animationdigitalnetwork.fr/video/show/" + show_id,
                                 video_show_slug, true, std::nullopt,
                                 {{"order", "asc"}, {"limit", "-1"}}, headers_);
        if (!episodes) throw ExtractorError("Unable to download episode list");
        Value entries = Value::array({});
        if (const Value* videos = jget(*episodes, "videos")) {
            if (videos->is_array()) {
                for (const Value& ep : videos->as_array()) {
                    const Value* idv = jget(ep, "id");
                    if (!idv) continue;
                    std::string ep_id = idv->is_string() ? idv->as_string()
                                                         : std::to_string((long long)idv->as_number());
                    std::string ep_url = join_nonempty_str(
                        {std::optional<std::string>("https://animationdigitalnetwork.com"),
                         lang.empty() ? std::nullopt : std::optional<std::string>(lang),
                         std::optional<std::string>("video"), std::optional<std::string>(video_show_slug),
                         std::optional<std::string>(ep_id)},
                        "/");
                    entries.as_array().push_back(url_result(ep_url, "ADN", ep_id));
                }
            }
        }
        return playlist_result(entries, show_id, jstr(*show, "title"));
    }
};

// ---- clyp.py: ClypIE ----
IE_CLASS(ClypIE, "Clyp",
         R"(https?://(?:www\.)?clyp\.it/(?P<id>[a-z0-9]+))")
    std::string audio_id = match_id(url).value_or("");
    auto qs = parse_qs(url);
    std::map<std::string, std::string> query;
    if (const auto* t = qs.get("token"); t && !t->empty()) query["token"] = (*t)[0];
    auto metadata = ctx.json("https://api.clyp.it/" + audio_id, audio_id, true, std::nullopt, query);
    if (!metadata) throw ExtractorError("Unable to download metadata");
    std::vector<Value> formats;
    for (const char* secure : {"", "Secure"}) {
        for (const char* ext : {"Ogg", "Mp3"}) {
            std::string format_id = std::string(secure) + ext;
            auto format_url = jstr(*metadata, format_id + "Url");
            if (!format_url) continue;
            std::string acodec = ext;
            std::transform(acodec.begin(), acodec.end(), acodec.begin(),
                           [](unsigned char c) { return std::tolower(c); });
            formats.push_back(Value::object({
                {"url", Value(*format_url)},
                {"format_id", Value(format_id)},
                {"vcodec", Value("none")},
                {"acodec", Value(acodec)},
            }));
        }
    }
    auto page = ctx.webpage(url, audio_id);
    if (page) {
        auto wav_url = html_rx_opt(ctx, {R"(var\s*wavStreamUrl\s*=\s*["'](?P<url>https?://[^'"]+))"},
                                   *page, "url");
        if (wav_url) {
            formats.push_back(Value::object({
                {"url", Value(*wav_url)},
                {"format_id", Value("wavStreamUrl")},
                {"vcodec", Value("none")},
                {"acodec", Value("wav")},
            }));
        }
    }
    Value info = Value::object({});
    info.set("id", Value(audio_id));
    if (auto v = jstr(*metadata, "Title")) info.set("title", Value(*v));
    if (auto v = jstr(*metadata, "Description")) info.set("description", Value(*v));
    if (auto v = fnum_opt(jget(*metadata, "Duration"))) info.set("duration", Value(*v));
    if (auto d = jstr(*metadata, "DateCreated")) {
        if (auto ts = unified_timestamp(*d)) info.set("timestamp", Value(static_cast<double>(*ts)));
    }
    Value fmts = Value::array({});
    for (auto& f : formats) fmts.as_array().push_back(f);
    info.set("formats", fmts);
    return info;
IE_END

// ---- buzzfeed.py: BuzzFeedIE ----
// Deviation: Facebook embeds are filtered by FacebookIE suitability,
// like Python's _extract_embed_urls; the simplified suitability check
// below (video/embed or video.php with a video id) keeps the fixture's
// plugins/video.php embed out, matching the oracle.
bool facebook_embed_suitable(const std::string& embed_url) {
    if (embed_url.find("facebook.com/video/embed") != std::string::npos) return true;
    if (embed_url.find("facebook.com/video.php") != std::string::npos) {
        auto qs = parse_qs(embed_url);
        return qs.get("v") || qs.get("video_id") || qs.get("story_fbid");
    }
    if (embed_url.find("facebook.com/") != std::string::npos &&
        embed_url.find("/videos/") != std::string::npos) return true;
    return false;
}
IE_CLASS(BuzzFeedIE, "BuzzFeed",
         R"(https?://(?:www\.)?buzzfeed\.com/[^?#]*?/(?P<id>[^?#]+))")
    std::string playlist_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, playlist_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value entries = Value::array({});
    {
        auto buckets = findall_regex(
            R"((?s)<div class="video-embed[^"]*".*?rel:bf_bucket_data='([^']+)')", *webpage);
        for (const auto& m : buckets) {
            if (m.size() < 2) continue;
            auto bd = parse_json_ie(m[1], playlist_id, nullptr, false);
            if (!bd) continue;
            const Value* video = jget(*bd, "video");
            if (!video) video = jget(*bd, "progload_video");
            if (!video) continue;
            if (auto u = jstr(*video, "url"))
                entries.as_array().push_back(url_result(*u));
        }
    }
    {
        // Facebook _EMBED_REGEX, both patterns.
        auto iframes = findall_regex(
            R"(<iframe[^>]+?src=(["'])https?://www\.facebook\.com/(?:video/embed|plugins/video\.php).+?\1)",
            *webpage);
        for (const auto& m : iframes) {
            if (m.empty()) continue;
            std::string cand = m[0];
            // Re-extract the src URL from the whole match.
            auto u = search_regex_group(
                {R"(<iframe[^>]+?src=(["'])(?P<url>https?://www\.facebook\.com/(?:video/embed|plugins/video\.php).+?)\1)"},
                cand, "facebook embed", "url", nonfatal_opts(ctx));
            if (u && u->is_string() && facebook_embed_suitable(u->as_string()))
                entries.as_array().push_back(url_result(u->as_string()));
        }
        auto divs = findall_regex(
            R"(<div[^>]+class=(["'])[^"']*\bfb-(?:video|post)\b[^"']*\1[^>]+data-href=(["'])(?P<url>(?:https?:)?//(?:www\.)?facebook.com/.+?)\2)",
            *webpage);
        for (const auto& m : divs) {
            if (m.size() < 4) continue;
            if (facebook_embed_suitable(m[3]))
                entries.as_array().push_back(url_result(m[3]));
        }
    }
    Value info = Value::object({});
    info.set("_type", Value("playlist"));
    info.set("id", Value(playlist_id));
    if (auto t = og_title(ctx, *webpage)) info.set("title", Value(*t));
    {
        SearchOpts o = nonfatal_opts(ctx);
        if (auto d = html_search_meta({"og:description", "description"}, *webpage, std::nullopt, o))
            info.set("description", Value(*d));
    }
    info.set("entries", entries);
    return info;
IE_END

// ---- byutv.py: BYUtvIE ----
// Deviation: Python's `id` is the page UUID (video_id), not the
// Brightcove id in the test's info_dict; the port follows the code.
IE_CLASS(BYUtvIE, "BYUtv",
         // Python has (?!event/) here; PyRegex has no lookahead, so the
         // guard is dropped: /watch/event/... would match with id "e".
         R"(https?://(?:www\.)?byutv\.org/(?:watch|player)/(?P<id>[0-9a-f-]+)(?:/(?P<display_id>[^/?#&]+))?)")
    auto [groups, pos] = match_valid_url(url);
    std::string video_id = groups.count("id") ? groups.at("id") : "";
    std::string display_id = groups.count("display_id") && !groups.at("display_id").empty()
                                 ? groups.at("display_id") : video_id;
    auto video = ctx.json("https://api.byutv.org/api3/catalog/getvideosforcontent", display_id,
                          true, std::nullopt,
                          {{"contentid", video_id}, {"channel", "byutv"}, {"x-byutv-context", "web$US"}},
                          {{"x-byutv-context", "web$US"}, {"x-byutv-platformkey", "xsaaw9c7y5"}});
    if (!video) throw ExtractorError("Unable to download video JSON");
    Value info = Value::object({});
    std::vector<Value> formats;
    Value subtitles = Value::object({});
    if (video->is_object()) {
        for (const auto& [format_id, ep] : video->as_object()) {
            if (!ep.is_object()) continue;
            auto video_url = jstr(ep, "videoUrl");
            if (!video_url) continue;
            auto u = url_or_none(*video_url);
            if (!u) continue;
            std::string ext = determine_ext(*u).value_or("");
            if (ext == "m3u8") {
                M3u8Opts o;
                o.ext = "mp4";
                o.entry_protocol = "m3u8_native";
                o.m3u8_id = "hls";
                o.fatal = false;
                auto [fmts, subs] = ctx.m3u8_formats_and_subtitles(*u, video_id, o);
                formats.insert(formats.end(), fmts.begin(), fmts.end());
                subtitles = merge_subtitles({subtitles, subs});
            } else if (ext == "mpd") {
                ManifestOpts o;
                o.mpd_id = "dash";
                auto [fmts, subs] = ctx.mpd_formats_and_subtitles(*u, video_id, o);
                formats.insert(formats.end(), fmts.begin(), fmts.end());
                subtitles = merge_subtitles({subtitles, subs});
            } else {
                formats.push_back(Value::object({
                    {"url", Value(*u)}, {"format_id", Value(format_id)}}));
            }
            // merge_dicts(info, {...}): first non-None wins.
            auto merge_first = [&](const char* key, const Value& v) {
                if (v.is_null()) return;
                const Value* cur = info.find(key);
                if (!cur || cur->is_null()) info.set(key, v);
            };
            if (auto t = jstr(ep, "title")) merge_first("title", Value(*t));
            if (auto d = jstr(ep, "description")) merge_first("description", Value(*d));
            if (auto th = jstr(ep, "imageThumbnail")) merge_first("thumbnail", Value(*th));
            if (auto l = jstr(ep, "length")) {
                if (auto d = parse_duration(*l)) merge_first("duration", Value(*d));
            }
        }
    }
    if (!info.find("title")) info.set("title", Value(display_id));
    info.set("id", Value(video_id));
    info.set("display_id", Value(display_id));
    Value fmts = Value::array({});
    for (auto& f : formats) fmts.as_array().push_back(f);
    info.set("formats", fmts);
    info.set("subtitles", subtitles);
    return info;
IE_END

// ---- canalalpha.py: CanalAlphaIE ----
IE_CLASS(CanalAlphaIE, "CanalAlpha",
         R"(https?://(?:www\.)?canalalpha\.ch/play/[^/]+/[^/]+/(?P<id>\d+)/?.*)")
    std::string video_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    // Python captures the JSON with ({(?:(?!};)...)+}); the (?!};) lookahead
    // is not supported by PyRegex, so use search_json's brace-greedy capture
    // with ';' as the end pattern instead.
    auto data_json = search_json_opt(ctx, R"(window\.__SERVER_STATE__\s*=\s*)",
                                     *webpage, "data_json", video_id, nullptr, ";");
    if (!data_json) throw ExtractorError("Unable to extract data JSON");
    const Value* data = nullptr;
    if (const Value* v1 = jget(*data_json, "1")) {
        if (const Value* v2 = jget(*v1, "data")) data = jget(*v2, "data");
    }
    if (!data) throw ExtractorError("Unable to extract video data");
    std::vector<Value> formats;
    Value subtitles = Value::object({});
    if (const Value* video = jget(*data, "video")) {
        if (const Value* mp4s = jget(*video, "mp4")) {
            if (mp4s->is_array()) {
                for (const Value& v : mp4s->as_array()) {
                    auto u = jstr(v, "$url");
                    if (!u) continue;
                    Value f = Value::object({{"url", Value(*u)}, {"ext", Value("mp4")}});
                    if (const Value* res = jget(v, "res")) {
                        if (auto w = jint_opt(jget(*res, "width"))) f.set("width", Value(static_cast<double>(*w)));
                        if (auto h = jint_opt(jget(*res, "height"))) f.set("height", Value(static_cast<double>(*h)));
                    }
                    formats.push_back(f);
                }
            }
        }
        if (const Value* manifests = jget(*video, "manifests")) {
            if (auto hls = jstr(*manifests, "hls")) {
                M3u8Opts o;
                o.m3u8_id = "hls";
                o.fatal = false;
                auto [fmts, subs] = ctx.m3u8_formats_and_subtitles(*hls, video_id, o);
                formats.insert(formats.end(), fmts.begin(), fmts.end());
                subtitles = merge_subtitles({subtitles, subs});
            }
            if (auto dash = jstr(*manifests, "dash")) {
                ManifestOpts o;
                o.mpd_id = "dash";
                auto [fmts, subs] = ctx.mpd_formats_and_subtitles(*dash, video_id, o);
                formats.insert(formats.end(), fmts.begin(), fmts.end());
                subtitles = merge_subtitles({subtitles, subs});
            }
        }
    }
    Value info = Value::object({});
    info.set("id", Value(video_id));
    if (auto t = jstr(*data, "title")) info.set("title", Value(trim(*t)));
    std::optional<std::string> desc;
    if (auto v = jstr(*data, "longDesc")) desc = *v;
    else if (auto v = jstr(*data, "shortDesc")) desc = *v;
    if (desc) {
        if (auto c = clean_html(*desc)) info.set("description", Value(*c));
    }
    if (auto v = jstr(*data, "poster")) info.set("thumbnail", Value(*v));
    std::optional<std::string> pub;
    if (auto v = jstr(*data, "webPublishAt")) pub = *v;
    else if (auto v = jstr(*data, "featuredAt")) pub = *v;
    else if (auto v = jstr(*data, "diffusionDate")) pub = *v;
    if (pub) {
        if (auto d = unified_strdate(*pub)) info.set("upload_date", Value(*d));
    }
    if (const Value* video = jget(*data, "video")) {
        if (auto d = jint_opt(jget(*video, "duration"))) info.set("duration", Value(static_cast<double>(*d)));
    }
    Value fmts = Value::array({});
    for (auto& f : formats) fmts.as_array().push_back(f);
    info.set("formats", fmts);
    info.set("subtitles", subtitles);
    return info;
IE_END

// ---- canalplus.py: CanalplusIE ----
IE_CLASS(CanalplusIE, "Canalplus",
         R"(https?://(?:www\.)?(?P<site>mycanal|piwiplus)\.fr/(?:[^/]+/)*(?P<display_id>[^?/]+)(?:\.html\?.*\bvid=|/p/)(?P<id>\d+))")
    auto [groups, pos] = match_valid_url(url);
    std::string site = groups.count("site") ? groups.at("site") : "";
    std::string display_id = groups.count("display_id") ? groups.at("display_id") : "";
    std::string video_id = groups.count("id") ? groups.at("id") : "";
    std::string site_id = site == "mycanal" ? "cplus" : "teletoon";
    std::string info_url = "http://service.canal-plus.com/video/rest/getVideosLiees/" + site_id +
                           "/" + video_id + "?format=json";
    auto video_data = ctx.json(info_url, video_id);
    if (!video_data) throw ExtractorError("Unable to download video JSON");
    // NB: never `*video_data = v` while iterating its own array: the
    // member-wise copy releases the array (and v with it) mid-assignment.
    const Value* video_obj = &*video_data;
    if (video_data->is_array()) {
        video_obj = nullptr;
        for (const Value& v : video_data->as_array()) {
            if (jstr(v, "ID").value_or("") == video_id) { video_obj = &v; break; }
        }
        if (!video_obj) throw ExtractorError("Unable to extract video data");
    }
    const Value* media = jget(*video_obj, "MEDIA");
    const Value* infos = jget(*video_obj, "INFOS");
    if (!media || !infos) throw ExtractorError("Unable to extract video data");
    auto pref = [](const std::string& format_id) {
        return qualities_quality({"MOBILE", "BAS_DEBIT", "HAUT_DEBIT", "HD"}, format_id);
    };
    std::vector<Value> formats;
    if (const Value* videos = jget(*media, "VIDEOS")) {
        if (videos->is_object()) {
            for (const auto& [format_id, format_url] : videos->as_object()) {
                if (!format_url.is_string() || format_url.as_string().empty()) continue;
                std::string fu = format_url.as_string();
                if (format_id == "HLS") {
                    M3u8Opts o;
                    o.ext = "mp4";
                    o.entry_protocol = "m3u8_native";
                    o.m3u8_id = format_id;
                    o.fatal = false;
                    auto fmts = ctx.m3u8_formats(fu, video_id, o);
                    formats.insert(formats.end(), fmts.begin(), fmts.end());
                } else if (format_id == "HDS") {
                    ManifestOpts o;
                    o.f4m_id = format_id;
                    auto fmts = ctx.f4m_formats(fu + "?hdcore=2.11.3", video_id, o);
                    formats.insert(formats.end(), fmts.begin(), fmts.end());
                } else {
                    Value f = Value::object({
                        {"url", Value(fu + "?secret=pqzerjlsmdkjfoiuerhsdlfknaes")},
                        {"format_id", Value(format_id)},
                        {"quality", Value((double)pref(format_id))},
                    });
                    formats.push_back(f);
                }
            }
        }
    }
    Value thumbnails = Value::array({});
    if (const Value* images = jget(*media, "images")) {
        if (images->is_object()) {
            for (const auto& [image_id, image_url] : images->as_object()) {
                if (!image_url.is_string()) continue;
                thumbnails.as_array().push_back(Value::object({
                    {"id", Value(image_id)}, {"url", Value(image_url.as_string())}}));
            }
        }
    }
    const Value* titrage = jget(*infos, "TITRAGE");
    std::string title;
    if (titrage) {
        title = jstr(*titrage, "TITRE").value_or("") + " - " +
                jstr(*titrage, "SOUS_TITRE").value_or("");
    }
    Value info = Value::object({});
    info.set("id", Value(video_id));
    info.set("display_id", Value(display_id));
    info.set("title", Value(title));
    if (const Value* pub = jget(*infos, "PUBLICATION")) {
        if (auto d = jstr(*pub, "DATE")) {
            if (auto ud = unified_strdate(*d)) info.set("upload_date", Value(*ud));
        }
    }
    info.set("thumbnails", thumbnails);
    if (auto v = jstr(*infos, "DESCRIPTION")) info.set("description", Value(*v));
    if (auto v = jint_opt(jget(*infos, "DURATION"))) info.set("duration", Value(static_cast<double>(*v)));
    if (auto v = jint_opt(jget(*infos, "NB_VUES"))) info.set("view_count", Value(static_cast<double>(*v)));
    if (auto v = jint_opt(jget(*infos, "NB_LIKES"))) info.set("like_count", Value(static_cast<double>(*v)));
    if (auto v = jint_opt(jget(*infos, "NB_COMMENTS"))) info.set("comment_count", Value(static_cast<double>(*v)));
    Value fmts = Value::array({});
    for (auto& f : formats) fmts.as_array().push_back(f);
    info.set("formats", fmts);
    return info;
IE_END

// ---- cloudycdn.py: CloudyCDNIE ----
IE_CLASS(CloudyCDNIE, "CloudyCDN",
         R"((?:https?:)?//embed\.(?P<domain>cloudycdn\.services|backscreen\.com)/(?P<site_id>[^/?#]+)/media/(?P<id>[\w-]+))")
    auto [groups, pos] = match_valid_url(url);
    std::string domain = groups.count("domain") ? groups.at("domain") : "";
    std::string site_id = groups.count("site_id") ? groups.at("site_id") : "";
    std::string video_id = groups.count("id") ? groups.at("id") : "";
    auto post_bytes = urlencode_postdata({{"version", {"6.4.0"}}, {"referer", {url}}});
    std::string body(post_bytes.begin(), post_bytes.end());
    auto data = download_json(ctx.fetch,
                              "https://player." + domain + "/player/" + site_id + "/media/" + video_id + "/",
                              video_id, "", true, body);
    if (!data) throw ExtractorError("Unable to download player JSON");
    std::vector<Value> formats;
    Value subtitles = Value::object({});
    if (const Value* source = jget(*data, "source")) {
        if (const Value* sources = jget(*source, "sources")) {
            if (sources->is_array()) {
                for (const Value& s : sources->as_array()) {
                    auto src = jstr(s, "src");
                    if (!src) continue;
                    auto u = url_or_none(*src);
                    if (!u) continue;
                    M3u8Opts mopts;
                    mopts.fatal = false;
                    auto [fmts, subs] = ctx.m3u8_formats_and_subtitles(*u, video_id, mopts);
                    for (auto& fmt : fmts) {
                        if (const Value* fu = jget(fmt, "url")) {
                            if (fu->is_string() &&
                                std::regex_search(fu->as_string(), std::regex(R"(chunklist_b\d+_vo_)")))
                                fmt.set("acodec", Value("none"));
                        }
                        formats.push_back(fmt);
                    }
                    subtitles = merge_subtitles({subtitles, subs});
                }
            }
        }
    }
    Value info = Value::object({});
    info.set("id", Value(video_id));
    Value fmts = Value::array({});
    for (auto& f : formats) fmts.as_array().push_back(f);
    info.set("formats", fmts);
    info.set("subtitles", subtitles);
    if (auto v = jstr(*data, "name")) info.set("title", Value(*v));
    if (auto v = jint_opt(jget(*data, "duration"))) info.set("duration", Value(static_cast<double>(*v)));
    if (auto d = jstr(*data, "upload_date")) {
        if (auto ts = parse_iso8601(*d)) info.set("timestamp", Value(static_cast<double>(*ts)));
    }
    if (const Value* source = jget(*data, "source")) {
        if (auto v = jstr(*source, "poster")) {
            if (auto ok = url_or_none(*v)) info.set("thumbnail", Value(*ok));
        }
    }
    return info;
IE_END

// ---- crowdbunker.py: CrowdBunkerIE / CrowdBunkerChannelIE ----
IE_CLASS(CrowdBunkerIE, "CrowdBunker",
         R"(https?://(?:www\.)?crowdbunker\.com/v/(?P<id>[^/?#$&]+))")
    std::string video_id = match_id(url).value_or("");
    auto data_json = ctx.json("https://api.divulg.org/post/" + video_id + "/details", video_id,
                              true, std::nullopt, {},
                              {{"accept", "application/json, text/plain, */*"}});
    if (!data_json) throw ExtractorError("Unable to download video JSON");
    const Value* video_json = jget(*data_json, "video");
    if (!video_json) throw ExtractorError("Unable to extract video");
    std::vector<Value> formats;
    Value subtitles = Value::object({});
    if (const Value* captions = jget(*video_json, "captions")) {
        if (captions->is_array()) {
            for (const Value& sub : captions->as_array()) {
                std::optional<std::string> sub_url;
                if (const Value* file = jget(sub, "file")) sub_url = jstr(*file, "url");
                if (!sub_url) continue;
                std::string lang = jstr(sub, "languageCode").value_or("fr");
                Value arr = Value::array({Value::object({{"url", Value(*sub_url)}})});
                if (const Value* cur = subtitles.find(lang)) {
                    Value merged = *cur;
                    merged.as_array().push_back(arr.as_array()[0]);
                    subtitles.set(lang, merged);
                } else {
                    subtitles.set(lang, arr);
                }
            }
        }
    }
    if (const Value* dash = jget(*video_json, "dashManifest")) {
        if (auto u = jstr(*dash, "url")) {
            if (auto ok = url_or_none(*u)) {
                ManifestOpts o;
                o.mpd_id = "dash";
                auto [fmts, subs] = ctx.mpd_formats_and_subtitles(*ok, video_id, o);
                formats.insert(formats.end(), fmts.begin(), fmts.end());
                subtitles = merge_subtitles({subtitles, subs});
            }
        }
    }
    if (const Value* hls = jget(*video_json, "hlsManifest")) {
        if (auto u = jstr(*hls, "url")) {
            if (auto ok = url_or_none(*u)) {
                M3u8Opts o;
                o.m3u8_id = "hls";
                o.fatal = false;
                auto [fmts, subs] = ctx.m3u8_formats_and_subtitles(*ok, video_id, o);
                formats.insert(formats.end(), fmts.begin(), fmts.end());
                subtitles = merge_subtitles({subtitles, subs});
            }
        }
    }
    Value thumbnails = Value::array({});
    if (const Value* thumbs = jget(*video_json, "thumbnails")) {
        if (thumbs->is_array()) {
            for (const Value& image : thumbs->as_array()) {
                auto u = jstr(image, "url");
                if (!u) continue;
                Value th = Value::object({{"url", Value(*u)}});
                if (auto h = jint_opt(jget(image, "height"))) th.set("height", Value(static_cast<double>(*h)));
                if (auto w = jint_opt(jget(image, "width"))) th.set("width", Value(static_cast<double>(*w)));
                thumbnails.as_array().push_back(th);
            }
        }
    }
    Value info = Value::object({});
    info.set("id", Value(video_id));
    if (auto v = jstr(*video_json, "title")) info.set("title", Value(*v));
    if (auto v = jstr(*video_json, "description")) info.set("description", Value(*v));
    if (auto v = jint_opt(jget(*video_json, "viewCount"))) info.set("view_count", Value(static_cast<double>(*v)));
    if (auto v = jint_opt(jget(*video_json, "duration"))) info.set("duration", Value(static_cast<double>(*v)));
    if (const Value* channel = jget(*data_json, "channel")) {
        if (auto v = jstr(*channel, "name")) info.set("uploader", Value(*v));
        if (auto v = jstr(*channel, "id")) info.set("uploader_id", Value(*v));
    }
    if (auto v = jint_opt(jget(*data_json, "likesCount"))) info.set("like_count", Value(static_cast<double>(*v)));
    std::optional<std::string> pub = jstr(*video_json, "publishedAt");
    if (!pub) pub = jstr(*video_json, "createdAt");
    if (pub) {
        if (auto d = unified_strdate(*pub)) info.set("upload_date", Value(*d));
    }
    info.set("thumbnails", thumbnails);
    Value fmts = Value::array({});
    for (auto& f : formats) fmts.as_array().push_back(f);
    info.set("formats", fmts);
    info.set("subtitles", subtitles);
    return info;
IE_END

IE_CLASS(CrowdBunkerChannelIE, "CrowdBunkerChannel",
         R"(https?://(?:www\.)?crowdbunker\.com/@(?P<id>[^/?#$&]+))")
    std::string playlist_id = match_id(url).value_or("");
    Value entries = Value::array({});
    std::optional<std::string> last;
    for (int page = 0; page < 100; ++page) {
        std::map<std::string, std::string> query;
        if (last) query["after"] = *last;
        auto channel_json = ctx.json("https://api.divulg.org/organization/" + playlist_id + "/posts",
                                     playlist_id, true, std::nullopt, query,
                                     {{"accept", "application/json, text/plain, */*"}});
        if (!channel_json) break;
        if (const Value* items = jget(*channel_json, "items")) {
            if (items->is_array()) {
                for (const Value& item : items->as_array()) {
                    auto v_id = jstr(item, "uid");
                    if (!v_id) continue;
                    entries.as_array().push_back(
                        url_result("https://crowdbunker.com/v/" + *v_id, "CrowdBunker", *v_id));
                }
            }
        }
        last = jstr(*channel_json, "last");
        if (!last) break;
    }
    return playlist_result(entries, playlist_id);
IE_END

// ---- chilloutzone.py: ChilloutzoneIE ----
IE_CLASS(ChilloutzoneIE, "Chilloutzone",
         R"(https?://(?:www\.)?chilloutzone\.net/video/(?P<id>[\w-]+)\.html)")
    std::string video_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::string b64_data = rx_fatal(ctx, {R"RE(var cozVidData\s*=\s*"([^"]+)")RE"}, *webpage, "video data");
    std::vector<uint8_t> decoded = base64_decode_bytes(b64_data);
    std::string info_json(decoded.begin(), decoded.end());
    auto info_v = parse_json_ie(info_json, video_id);
    if (!info_v) throw ExtractorError("Unable to parse video data");
    std::optional<std::string> video_url = jstr(*info_v, "mediaUrl");
    std::optional<std::string> native_platform = jstr(*info_v, "nativePlatform");
    if (native_platform && jstr(*info_v, "sourcePriority").value_or("") == "native") {
        std::string native_video_id = jstr(*info_v, "nativeVideoId").value_or("");
        if (*native_platform == "youtube") return url_result(native_video_id, "Youtube");
        if (*native_platform == "vimeo")
            return url_result("https://vimeo.com/" + native_video_id, "Vimeo");
    }
    if (!video_url || video_url->empty()) {
        return url_result(url, "Generic");
    }
    Value info = Value::object({});
    info.set("id", Value(video_id));
    info.set("url", Value(*video_url));
    info.set("ext", Value("mp4"));
    if (auto v = jstr(*info_v, "title")) info.set("title", Value(*v));
    if (auto v = jstr(*info_v, "description")) {
        if (auto c = clean_html(*v)) info.set("description", Value(*c));
    }
    if (auto v = jint_opt(jget(*info_v, "videoLength"))) info.set("duration", Value(static_cast<double>(*v)));
    if (auto v = jint_opt(jget(*info_v, "videoWidth"))) info.set("width", Value(static_cast<double>(*v)));
    if (auto v = jint_opt(jget(*info_v, "videoHeight"))) info.set("height", Value(static_cast<double>(*v)));
    return info;
IE_END

// ---- bundestag.py: BundestagIE ----
// Deviation: the m3u8 404 -> "Could not find video id" distinction is
// lost (the fetcher carries no HTTP status); any m3u8 failure is a
// warning, like Python's non-404 path.
IE_CLASS(BundestagIE, "Bundestag",
         // Two (?P<id>) groups in one pattern collide in PyRegex's
         // name_index (last wins); use id1/id2 and take the match.
         R"(https?://dbtg\.tv/[cf]vid/(?P<id1>\d+)|https?://www\.bundestag\.de/mediathek/?\?(?:[^#]+&)?videoid=(?P<id2>\d+))")
    std::string video_id;
    {
        auto [g, p] = match_valid_url(url);
        for (const char* k : {"id1", "id2"}) {
            auto it = g.find(k);
            if (it != g.end() && !it->second.empty()) { video_id = it->second; break; }
        }
    }
    std::vector<Value> formats;
    {
        std::string instance = "https://cldf-wzw-od.r53.cdn.tv1.eu/13014bundestagod/_definst_/13014bundestag/ondemand/3777parlamentsfernsehen/archiv/app144277506/145293313/" +
                               video_id + "/" + video_id + "_playlist.smil/playlist.m3u8";
        M3u8Opts o;
        o.m3u8_id = "instance";
        try {
            auto fmts = ctx.m3u8_formats(instance, video_id, o);
            formats.insert(formats.end(), fmts.begin(), fmts.end());
        } catch (const ExtractorError& e) {
            if (ctx.warn) ctx.warn(std::string("Error extracting hls formats: ") + e.what());
        }
    }
    {
        auto share_data = ctx.json(
            "https://webtv.bundestag.de/player/macros/_x_s-144277506/shareData.json?contentId=" + video_id,
            video_id, false);
        if (share_data && share_data->is_object()) {
            int code = 0;
            if (const Value* st = jget(*share_data, "status")) {
                if (auto c = jint_opt(jget(*st, "code"))) code = (int)*c;
            }
            if (code != 1) {
                if (ctx.warn) {
                    std::string msg = "Share API response: ";
                    if (const Value* st = jget(*share_data, "status")) {
                        if (auto m = jstr(*st, "message")) msg += *m;
                    }
                    ctx.warn(msg);
                }
            } else {
                for (const auto& [name, u] : share_data->as_object()) {
                    if (!u.is_string()) continue;
                    auto ok = url_or_none(u.as_string());
                    if (!ok) continue;
                    if (name.rfind("audio", 0) == 0) {
                        std::smatch m;
                        std::regex re(R"(/\d+_(\w+)_(\d+)kb_(\w+)_\w+_\d+\.(\w+))");
                        Value f = Value::object({{"format_id", Value(name)}, {"url", Value(*ok)},
                                                 {"vcodec", Value("none")}});
                        if (std::regex_search(*ok, m, re)) {
                            f.set("acodec", Value(m[1].str()));
                            f.set("abr", Value((double)std::stoll(m[2].str())));
                            std::string ch = m[3].str();
                            if (ch == "mono") f.set("audio_channels", Value(1.0));
                            else if (ch == "stereo") f.set("audio_channels", Value(2.0));
                            f.set("ext", Value(m[4].str()));
                        }
                        formats.push_back(f);
                    } else if (name.rfind("download", 0) == 0) {
                        std::smatch m;
                        std::regex re(R"(/\d+_(\w+)_(\w+)_(\w+)_(\d+)kb_\w+_\w+_\d+\.(\w+))");
                        Value f = Value::object({{"format_id", Value(name)}, {"url", Value(*ok)}});
                        if (std::regex_search(*ok, m, re)) {
                            f.set("vcodec", Value(m[1].str()));
                            f.set("width", Value((double)std::stoll(m[2].str())));
                            f.set("height", Value((double)std::stoll(m[3].str())));
                            f.set("tbr", Value((double)std::stoll(m[4].str())));
                            f.set("ext", Value(m[5].str()));
                        }
                        formats.push_back(f);
                    }
                }
            }
        }
    }
    if (formats.empty())
        throw ExtractorError("Could not find suitable formats", true);
    Value info = Value::object({});
    info.set("id", Value(video_id));
    Value fmts = Value::array({});
    for (auto& f : formats) fmts.as_array().push_back(f);
    info.set("formats", fmts);
    {
        auto overlay = ctx.webpage("https://www.bundestag.de/mediathekoverlay", video_id, false,
                                   std::nullopt, {{"videoid", video_id}, {"view", "main"}});
        if (overlay) {
            // find_element(tag='h3') / find_element(tag='p') with the
            // <span> strip and clean_html.
            auto h3 = rx_group_opt(ctx, {R"((?s)<h3[^>]*>(.*?)</h3>)"}, *overlay, "title");
            if (h3) {
                std::string t = std::regex_replace(
                    *h3, std::regex(R"(<span[^>]*>[^<]+</span>)"), "");
                if (auto c = clean_html(t)) info.set("title", Value(*c));
            }
            auto p = rx_group_opt(ctx, {R"((?s)<p[^>]*>(.*?)</p>)"}, *overlay, "description");
            if (p) {
                if (auto c = clean_html(*p)) info.set("description", Value(*c));
            }
        }
    }
    return info;
IE_END

// ---- ccc.py: CCCIE / CCCPlaylistIE ----
IE_CLASS(CCCIE, "CCC",
         R"(https?://(?:www\.)?media\.ccc\.de/v/(?P<id>[^/?#&]+))")
    std::string display_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::string event_id;
    {
        if (auto eid = rx_group_opt(ctx, {R"(data-id=(['"])(\d+)\1)"}, *webpage, "event id", "2"))
            event_id = *eid;
    }
    if (event_id.empty()) throw ExtractorError("Unable to extract event id");
    auto event_data = ctx.json("https://media.ccc.de/public/events/" + event_id, event_id);
    if (!event_data) throw ExtractorError("Unable to download event JSON");
    std::vector<Value> formats;
    if (const Value* recs = jget(*event_data, "recordings")) {
        if (recs->is_array()) {
            for (const Value& rec : recs->as_array()) {
                auto recording_url = jstr(rec, "recording_url");
                if (!recording_url) continue;
                std::optional<std::string> language = jstr(rec, "language");
                std::optional<std::string> folder = jstr(rec, "folder");
                std::optional<std::string> format_id;
                if (language) format_id = *language;
                if (folder) {
                    if (language) format_id = *language + "-" + *folder;
                    else format_id = *folder;
                }
                std::optional<std::string> vcodec;
                if (folder && folder->find("h264") != std::string::npos) vcodec = "h264";
                else if (folder && (*folder == "mp3" || *folder == "opus")) vcodec = "none";
                Value f = Value::object({{"url", Value(*recording_url)}});
                if (format_id) f.set("format_id", Value(*format_id));
                if (auto w = jint_opt(jget(rec, "width"))) f.set("width", Value(static_cast<double>(*w)));
                if (auto h = jint_opt(jget(rec, "height"))) f.set("height", Value(static_cast<double>(*h)));
                if (auto sz = jint_opt(jget(rec, "size")))
                    f.set("filesize", Value(static_cast<double>(*sz) * 1024.0 * 1024.0));
                if (language) f.set("language", Value(*language));
                if (vcodec) f.set("vcodec", Value(*vcodec));
                formats.push_back(f);
            }
        }
    }
    Value info = Value::object({});
    info.set("id", Value(event_id));
    info.set("display_id", Value(display_id));
    if (auto v = jstr(*event_data, "title")) info.set("title", Value(*v));
    if (const Value* persons = jget(*event_data, "persons")) {
        if (persons->is_array()) {
            std::string joined;
            for (const Value& p : persons->as_array()) {
                if (!p.is_string()) continue;
                if (!joined.empty()) joined += ", ";
                joined += p.as_string();
            }
            if (!joined.empty()) info.set("creator", Value(joined));
        }
    }
    if (auto v = jstr(*event_data, "description")) info.set("description", Value(*v));
    if (auto v = jstr(*event_data, "thumb_url")) info.set("thumbnail", Value(*v));
    if (auto d = jstr(*event_data, "date")) {
        if (auto ts = parse_iso8601(*d)) info.set("timestamp", Value(static_cast<double>(*ts)));
    }
    if (auto v = jint_opt(jget(*event_data, "length"))) info.set("duration", Value(static_cast<double>(*v)));
    if (auto v = jint_opt(jget(*event_data, "view_count"))) info.set("view_count", Value(static_cast<double>(*v)));
    if (const Value* tags = jget(*event_data, "tags")) info.set("tags", *tags);
    Value fmts = Value::array({});
    for (auto& f : formats) fmts.as_array().push_back(f);
    info.set("formats", fmts);
    return info;
IE_END

IE_CLASS(CCCPlaylistIE, "CCCPlaylist",
         R"(https?://(?:www\.)?media\.ccc\.de/c/(?P<id>[^/?#&]+))")
    std::string playlist_id = match_id(url).value_or("");
    auto conf = ctx.json("https://media.ccc.de/public/conferences/" + playlist_id, playlist_id);
    if (!conf) throw ExtractorError("Unable to download conference JSON");
    Value entries = Value::array({});
    if (const Value* events = jget(*conf, "events")) {
        if (events->is_array()) {
            for (const Value& e : events->as_array()) {
                auto event_url = jstr(e, "frontend_link");
                if (!event_url) continue;
                if (auto ok = url_or_none(*event_url))
                    entries.as_array().push_back(url_result(*ok, "CCC"));
            }
        }
    }
    return playlist_result(entries, playlist_id, jstr(*conf, "title"));
IE_END

// ---- cpac.py: CPACIE / CPACPlaylistIE ----
IE_CLASS(CPACIE, "CPAC",
         R"(https?://(?:www\.)?cpac\.ca/(?P<fr>l-)?episode\?id=(?P<id>[\da-f]{8}(?:-[\da-f]{4}){3}-[\da-f]{12}))")
    std::string video_id = match_id(url).value_or("");
    std::string url_lang = url.find("/l-episode?") != std::string::npos ? "fr" : "en";
    auto content = ctx.json(
        "https://www.cpac.ca/api/1/services/contentModel.json?url=/site/website/episode/index.xml&crafterSite=cpacca&id=" +
            video_id,
        video_id);
    if (!content) throw ExtractorError("Unable to download content JSON");
    const Value* page = jget(*content, "page");
    if (!page) throw ExtractorError("Unable to extract page");
    const Value* details = jget(*page, "details");
    if (!details) throw ExtractorError("Unable to extract details");
    std::optional<std::string> video_url = jstr(*details, "videoUrl");
    std::vector<Value> formats;
    if (video_url) {
        M3u8Opts o;
        o.m3u8_id = "hls";
        o.ext = "mp4";
        auto fmts = ctx.m3u8_formats(*video_url, video_id, o);
        for (auto& fmt : fmts) {
            auto fmt_lang = jstr(fmt, "language");
            if (fmt_lang && *fmt_lang == url_lang) fmt.set("language_preference", Value(10.0));
            else if (!fmt_lang) fmt.set("language_preference", Value(-1.0));
            else fmt.set("language_preference", Value(-10.0));
            formats.push_back(fmt);
        }
    }
    auto str_or = [&](const std::string& key) -> std::optional<std::string> {
        const Value* v = jget(*details, key);
        if (v && v->is_string()) return v->as_string();
        return std::nullopt;
    };
    Value info = Value::object({});
    info.set("id", Value(video_id));
    Value fmts = Value::array({});
    for (auto& f : formats) fmts.as_array().push_back(f);
    info.set("formats", fmts);
    if (auto v = str_or("title_" + url_lang + "_t")) info.set("title", Value(*v));
    if (auto v = str_or("description_" + url_lang + "_t")) info.set("description", Value(*v));
    if (auto v = str_or("liveDateTime")) {
        if (auto ts = unified_timestamp(*v)) info.set("timestamp", Value(static_cast<double>(*ts)));
    }
    if (auto cat = str_or("category_" + url_lang + "_t"))
        info.set("categories", Value::array({Value(*cat)}));
    if (auto img = str_or("image_" + url_lang + "_s")) {
        info.set("thumbnail", Value(urljoin(url, *img).value_or("")));
    }
    if (auto t = jstr(*details, "type")) {
        if (*t == "live") info.set("is_live", Value(true));
        else info.set("is_live", Value(false));
    }
    return info;
IE_END

IE_CLASS(CPACPlaylistIE, "CPACPlaylist",
         R"((?i)https?://(?:www\.)?cpac\.ca/(?:program|search|(?P<fr>emission|rechercher))\?(?:[^&]+&)*?(?P<id>(?:id=\d+|programId=\d+|key=[^&]+)))")
    std::string video_id = match_id(url).value_or("");
    std::string url_lang =
        (url.find("/emission?") != std::string::npos || url.find("/rechercher?") != std::string::npos)
            ? "fr"
            : "en";
    bool is_program = url.find("/program?") != std::string::npos || url.find("/emission?") != std::string::npos;
    std::string pl_type = is_program ? "program" : "search";
    std::string list_type = is_program ? "itemList" : "searchResult";
    std::string api_url = "https://www.cpac.ca/api/1/services/contentModel.json?url=/site/website/" +
                          pl_type + "/index.xml&crafterSite=cpacca&" + video_id;
    auto content = ctx.json(api_url, video_id);
    if (!content) throw ExtractorError("Unable to download content JSON");
    auto total_pages = [&]() -> int {
        if (const Value* page = jget(*content, "page")) {
            if (const Value* lt = jget(*page, list_type)) {
                if (auto tp = jint_opt(jget(*lt, "totalPages"))) return (int)*tp;
            }
        }
        return 1;
    }();
    Value entries = Value::array({});
    for (int page_num = 1; page_num <= total_pages; ++page_num) {
        if (page_num > 1) {
            std::string page_url = update_url_query(api_url, {{"page", {std::to_string(page_num)}}});
            auto next = ctx.json(page_url, video_id, false);
            if (next) content = *next;
        }
        const Value* page = jget(*content, "page");
        if (!page) continue;
        const Value* lt = jget(*page, list_type);
        if (!lt) continue;
        const Value* items = jget(*lt, "item");
        if (!items || !items->is_array()) continue;
        for (const Value& item : items->as_array()) {
            auto ep = jstr(item, "url_" + url_lang + "_s");
            if (!ep) continue;
            std::string episode_url = urljoin(url, *ep).value_or("");
            entries.as_array().push_back(url_result(episode_url));
        }
    }
    std::optional<std::string> pl_title;
    std::optional<std::string> pl_desc;
    if (const Value* page = jget(*content, "page")) {
        if (const Value* prog = jget(*page, "program")) {
            pl_title = jstr(*prog, "title_" + url_lang + "_t");
            pl_desc = jstr(*prog, "description_" + url_lang + "_t");
        }
    }
    if (!pl_title) {
        size_t eq = video_id.rfind('=');
        pl_title = eq == std::string::npos ? video_id : video_id.substr(eq + 1);
    }
    return playlist_result(entries, video_id, pl_title, pl_desc);
IE_END

// ---- brilliantpala.py: BrilliantpalaElearnIE / BrilliantpalaClassesIE ----
// Deviation: the login flow (_perform_login, logout-devices) is not
// ported (no cookie support in this context); the logged-in username
// is read from the page and the content API is called directly.
Value brilliantpala_extract(ExtractContext& ctx, const std::string& url,
                            const std::string& video_id, const std::string& subdomain,
                            const std::string& content_id) {
    auto page = ctx.webpage(url, video_id);
    if (!page) throw ExtractorError("Unable to download webpage");
    std::string username;
    {
        auto m = search_regex_group({R"RE("username"\s*:\s*"(?P<username>[^"]+)")RE"},
                                    *page, "logged-in username", "username", nonfatal_opts(ctx));
        if (m && m->is_string()) username = m->as_string();
    }
    if (username.empty()) throw ExtractorError("You need to log in to access this content");
    auto content = ctx.json("https://" + subdomain + ".brilliantpala.org/api/v2.4/contents/" + content_id + "/",
                            video_id);
    if (!content) throw ExtractorError("Unable to download content JSON");
    std::string title = jstr(*content, "title").value_or("");
    std::string cover = jstr(*content, "cover_image").value_or("");
    std::string aes_uri = "https://" + subdomain + ".brilliantpala.org/api/v2.5/video_contents/" +
                          content_id + "/key/";
    std::string xkey = sha256_hex(username);
    Value entries = Value::array({});
    if (const Value* video = jget(*content, "video")) {
        if (const Value* streams = jget(*video, "streams")) {
            if (streams->is_array()) {
                for (const Value& stream : streams->as_array()) {
                    auto stream_id = jint_opt(jget(stream, "id"));
                    auto stream_url = jstr(stream, "url");
                    if (!stream_id || !stream_url || stream_url->empty()) continue;
                    M3u8Opts o;
                    o.fatal = false;
                    auto fmts = ctx.m3u8_formats(*stream_url, video_id, o);
                    if (fmts.empty()) continue;
                    Value entry = Value::object({});
                    entry.set("id", Value(std::to_string(*stream_id)));
                    entry.set("title", Value(title));
                    Value fmts_v = Value::array({});
                    for (auto& f : fmts) fmts_v.as_array().push_back(f);
                    entry.set("formats", fmts_v);
                    entry.set("hls_aes", Value::object({{"uri", Value(aes_uri)}}));
                    entry.set("http_headers", Value::object({{"X-Key", Value(xkey)}}));
                    entry.set("thumbnail", Value(cover));
                    entries.as_array().push_back(entry);
                }
            }
        }
    }
    return playlist_result(entries, video_id, title);
}
IE_CLASS(BrilliantpalaElearnIE, "BrilliantpalaElearn",
         R"(https?://elearn\.brilliantpala\.org/courses/(?P<course_id>\d+)/contents/(?P<content_id>\d+)/?)")
    auto [groups, pos] = match_valid_url(url);
    std::string course_id = groups.count("course_id") ? groups.at("course_id") : "";
    std::string content_id = groups.count("content_id") ? groups.at("content_id") : "";
    return brilliantpala_extract(ctx, url, course_id + "-" + content_id, "elearn", content_id);
IE_END
IE_CLASS(BrilliantpalaClassesIE, "BrilliantpalaClasses",
         R"(https?://classes\.brilliantpala\.org/courses/(?P<course_id>\d+)/contents/(?P<content_id>\d+)/?)")
    auto [groups, pos] = match_valid_url(url);
    std::string course_id = groups.count("course_id") ? groups.at("course_id") : "";
    std::string content_id = groups.count("content_id") ? groups.at("content_id") : "";
    return brilliantpala_extract(ctx, url, course_id + "-" + content_id, "classes", content_id);
IE_END

// ---- caracoltv.py: CaracolTvPlayIE ----
// Guest login (guest@inmobly.com / Test@gus1) via the inmobly gateway.
// The user token is class-level in Python; here it is a function-local
// static, shared across instances like Python's class attribute.
std::string caracol_uuid() {
    static std::string uuid = random_hex(8) + "-" + random_hex(4) + "-4" + random_hex(3) + "-" + random_hex(4) + "-" + random_hex(12);
    return uuid;
}
std::string caracol_app_token(ExtractContext& ctx) {
    auto homepage = ctx.webpage("https://play.caracoltv.com/", "caracoltv", false);
    std::string key = "795cd9c089a1fc48094524a5eba85a3fca1331817c802f601735907c8bbb4f50";
    std::string secret = "64dec00a6989ba83d087621465b5e5d38bdac22033b0613b659c442c78976fa0";
    if (homepage) {
        auto config_js_path = rx_group_opt(ctx, {R"(<script[^>]+src\s*=\s*"([^"]+coreConfig.js[^"]+))"},
                                           *homepage, "config js url");
        if (config_js_path) {
            auto config_js = ctx.webpage(urljoin("https://play.caracoltv.com/", *config_js_path).value_or(""),
                                         "caracoltv", false);
            if (config_js) {
                auto mediation = search_json_opt(ctx, R"(mediation\s*:)", *config_js,
                                                 "mediation_config", "caracoltv");
                if (mediation && mediation->is_object()) {
                    if (const Value* live = jget(*mediation, "live")) {
                        if (auto v = jstr(*live, "key")) key = *v;
                        if (auto v = jstr(*live, "secret")) secret = *v;
                    }
                }
            }
        }
    }
    std::string creds = key + ":" + secret;
    std::vector<uint8_t> bytes(creds.begin(), creds.end());
    return base64_encode_bytes(bytes);
}
std::optional<std::string>& caracol_user_token_slot() {
    static std::optional<std::string> token;
    return token;
}
void caracol_perform_login(ExtractContext& ctx) {
    std::string app_token = caracol_app_token(ctx);
    auto bearer = download_json(ctx.fetch, "https://eu-gateway.inmobly.com/applications/oauth",
                                "caracoltv", "", true, std::string(""),
                                {{"Authorization", "Basic " + app_token}});
    if (!bearer) throw ExtractorError("Unable to retrieve bearer token");
    std::string bearer_token = jstr(*bearer, "token").value_or("");
    Value login_data = Value::object({
        {"device_data", Value::object({
            {"device_id", Value(caracol_uuid())},
            {"device_token", Value("")},
            {"device_type", Value("web")}})},
        {"login_data", Value::object({
            {"enabled", Value(true)},
            {"email", Value("guest@inmobly.com")},
            {"password", Value("Test@gus1")}})},
    });
    auto login = download_json(ctx.fetch, "https://eu-gateway.inmobly.com/user/login", "caracoltv",
                               "", true, login_data.dump(),
                               {{"Content-Type", "application/json"},
                                {"Authorization", "Bearer " + bearer_token}});
    if (!login) throw ExtractorError("Unable to perform login");
    caracol_user_token_slot() = jstr(*login, "user_token");
}
Value caracol_extract_video(ExtractContext& ctx, const Value& video_data,
                            const std::string& series_id,
                            const std::optional<std::string>& season_id = std::nullopt,
                            const std::optional<long long>& season_number = std::nullopt) {
    std::string vid = jstr(video_data, "id").value_or(series_id);
    std::vector<Value> formats;
    Value subtitles = Value::object({});
    if (auto stream_url = jstr(video_data, "stream_url")) {
        M3u8Opts o;
        o.ext = "mp4";
        auto [fmts, subs] = ctx.m3u8_formats_and_subtitles(*stream_url, series_id, o);
        formats.insert(formats.end(), fmts.begin(), fmts.end());
        subtitles = merge_subtitles({subtitles, subs});
    }
    Value thumbnails = Value::array({});
    if (const Value* thumbs = jget(video_data, "extra_thumbs")) {
        if (thumbs->is_array()) {
            for (const Value& t : thumbs->as_array()) {
                Value th = Value::object({});
                if (auto u = jstr(t, "thumb_url")) th.set("url", Value(*u));
                if (auto h = jint_opt(jget(t, "height"))) th.set("height", Value(static_cast<double>(*h)));
                if (auto w = jint_opt(jget(t, "width"))) th.set("width", Value(static_cast<double>(*w)));
                thumbnails.as_array().push_back(th);
            }
        }
    }
    Value info = Value::object({});
    info.set("id", Value(vid));
    if (auto v = jstr(video_data, "name")) info.set("title", Value(*v));
    if (auto v = jstr(video_data, "description")) info.set("description", Value(*v));
    Value fmts = Value::array({});
    for (auto& f : formats) fmts.as_array().push_back(f);
    info.set("formats", fmts);
    info.set("subtitles", subtitles);
    info.set("thumbnails", thumbnails);
    info.set("series_id", Value(series_id));
    if (season_id) info.set("season_id", Value(*season_id));
    if (season_number) info.set("season_number", Value(static_cast<double>(*season_number)));
    if (auto ep = jint_opt(jget(video_data, "item_order")))
        info.set("episode_number", Value(static_cast<double>(*ep)));
    if (auto et = jint_opt(jget(video_data, "entry_type")))
        info.set("is_live", Value(*et == 3));
    return info;
}
IE_CLASS(CaracolTV, "CaracolTvPlay",
         R"(https?://play\.caracoltv\.com/videoDetails/(?P<id>[^/?#]+))")
    std::string series_id = match_id(url).value_or("");
    if (!caracol_user_token_slot()) caracol_perform_login(ctx);
    std::string token = caracol_user_token_slot().value_or("");
    auto feed = ctx.json("https://eu-gateway.inmobly.com/feed", series_id, true, std::nullopt,
                         {{"include_ids", series_id}},
                         {{"Authorization", "Bearer " + token}});
    if (!feed) throw ExtractorError("Unable to download feed JSON");
    const Value* items = jget(*feed, "items");
    if (!items || !items->is_array() || items->as_array().empty())
        throw ExtractorError("Unable to extract video data");
    const Value& api_response = items->as_array()[0];
    if (!jget(api_response, "seasons")) {
        return caracol_extract_video(ctx, api_response, series_id);
    }
    Value entries = Value::array({});
    const Value* seasons = jget(api_response, "seasons");
    if (seasons && seasons->is_array()) {
        for (const Value& season : seasons->as_array()) {
            std::string season_id = jstr(season, "id").value_or("");
            auto season_feed = ctx.json("https://eu-gateway.inmobly.com/feed", series_id, true,
                                        std::nullopt, {{"season_id", season_id}},
                                        {{"Authorization", "Bearer " + token}});
            if (!season_feed) continue;
            const Value* season_items = jget(*season_feed, "items");
            if (!season_items || !season_items->is_array()) continue;
            auto season_number = jint_opt(jget(season, "order"));
            for (const Value& episode : season_items->as_array()) {
                entries.as_array().push_back(
                    caracol_extract_video(ctx, episode, series_id, season_id, season_number));
            }
        }
    }
    return playlist_result(entries, series_id, jstr(api_response, "name"),
                           jstr(api_response, "description"));
IE_END
// ---- coub.py: CoubIE ----
IE_CLASS(CoubIE, "Coub",
         R"((?:coub:|https?://(?:coub\.com/(?:view|embed|coubs)/|c-cdn\.coub\.com/fb-player\.swf\?.*\bcoub(?:ID|id)=))(?P<id>[\da-z]+))")
    std::string coub_id = match_id(url).value_or("");
    auto coub = ctx.json("http://coub.com/api/v2/coubs/" + coub_id + ".json", coub_id);
    if (!coub) throw ExtractorError("Unable to download coub JSON");
    if (auto err = jstr(*coub, "error"))
        throw ExtractorError("Coub said: " + *err, true);
    std::vector<std::string> qualities_list = {"low", "med", "high", "higher"};
    std::vector<std::string> source_pref = {"mobile", "iphone", "html5"};
    std::vector<Value> formats;
    if (const Value* file_versions = jget(*coub, "file_versions")) {
        if (const Value* html5 = jget(*file_versions, "html5")) {
            if (html5->is_object()) {
                for (const auto& [kind, items] : html5->as_object()) {
                    if (kind != "video" && kind != "audio") continue;
                    if (!items.is_object()) continue;
                    for (const auto& [quality, item] : items.as_object()) {
                        if (!item.is_object()) continue;
                        auto item_url = jstr(item, "url");
                        if (!item_url) continue;
                        Value f = Value::object({
                            {"url", Value(*item_url)},
                            {"format_id", Value("html5-" + kind + "-" + quality)},
                            {"quality", Value(static_cast<double>(qualities_quality(qualities_list, quality)))},
                            {"source_preference", Value(static_cast<double>(qualities_quality(source_pref, "html5")))},
                        });
                        if (kind == "audio") f.set("vcodec", Value("none"));
                        else f.set("acodec", Value("none"));
                        if (auto sz = jint_opt(jget(item, "size")))
                            f.set("filesize", Value(static_cast<double>(*sz)));
                        formats.push_back(f);
                    }
                }
            }
        }
        if (const Value* iphone = jget(*file_versions, "iphone")) {
            if (auto u = jstr(*iphone, "url")) {
                formats.push_back(Value::object({
                    {"url", Value(*u)},
                    {"format_id", Value("iphone")},
                    {"source_preference", Value(static_cast<double>(qualities_quality(source_pref, "iphone")))},
                }));
            }
        }
        if (const Value* mobile = jget(*file_versions, "mobile")) {
            if (auto u = jstr(*mobile, "audio_url")) {
                formats.push_back(Value::object({
                    {"url", Value(*u)},
                    {"format_id", Value("mobile-audio")},
                    {"source_preference", Value(static_cast<double>(qualities_quality(source_pref, "mobile")))},
                }));
            }
        }
    }
    Value info = Value::object({});
    info.set("id", Value(coub_id));
    if (auto v = jstr(*coub, "title")) info.set("title", Value(*v));
    if (auto v = jstr(*coub, "picture")) info.set("thumbnail", Value(*v));
    if (auto v = fnum_opt(jget(*coub, "duration"))) info.set("duration", Value(*v));
    std::optional<std::string> pub = jstr(*coub, "published_at");
    if (!pub) pub = jstr(*coub, "created_at");
    if (pub) {
        if (auto ts = parse_iso8601(*pub)) info.set("timestamp", Value(static_cast<double>(*ts)));
    }
    if (const Value* chan = jget(*coub, "channel")) {
        if (auto v = jstr(*chan, "title")) info.set("uploader", Value(*v));
        if (auto v = jstr(*chan, "permalink")) info.set("uploader_id", Value(*v));
    }
    std::optional<long long> views = jint_opt(jget(*coub, "views_count"));
    if (!views) views = jint_opt(jget(*coub, "views_increase_count"));
    if (views) info.set("view_count", Value(static_cast<double>(*views)));
    if (auto v = jint_opt(jget(*coub, "likes_count"))) info.set("like_count", Value(static_cast<double>(*v)));
    if (auto v = jint_opt(jget(*coub, "recoubs_count"))) info.set("repost_count", Value(static_cast<double>(*v)));
    const Value* age_restricted = jget(*coub, "age_restricted");
    if (!age_restricted) age_restricted = jget(*coub, "age_restricted_by_admin");
    if (age_restricted && age_restricted->is_bool())
        info.set("age_limit", Value(age_restricted->as_bool() ? 18.0 : 0.0));
    Value fmts = Value::array({});
    for (auto& f : formats) fmts.as_array().push_back(f);
    info.set("formats", fmts);
    return info;
IE_END
// ---- ccma.py: CCMAIE ----
IE_CLASS(CCMAIE, "CCMA",
         R"(https?://(?:www\.)?3cat\.cat/(?:3cat|tv3/sx3)/[^/?#]+/(?P<type>video|audio)/(?P<id>\d+))")
    auto [groups, pos] = match_valid_url(url);
    std::string media_type = groups.count("type") ? groups.at("type") : "video";
    std::string media_id = groups.count("id") ? groups.at("id") : "";
    auto media = ctx.json("http://api-media.3cat.cat/pvideo/media.jsp", media_id, true, std::nullopt,
                          {{"media", media_type}, {"idint", media_id}, {"format", "dm"}});
    if (!media) throw ExtractorError("Unable to download media JSON");
    std::vector<Value> formats;
    const Value* media_url = nullptr;
    if (const Value* m = jget(*media, "media")) media_url = jget(*m, "url");
    if (media_url && media_url->is_array()) {
        for (const Value& format_ : media_url->as_array()) {
            auto format_url = jstr(format_, "file");
            if (!format_url) continue;
            auto ok = url_or_none(*format_url);
            if (!ok) continue;
            if (determine_ext(*ok) == "mpd") {
                ManifestOpts o;
                o.mpd_id = "dash";
                o.fatal = false;
                auto fmts = ctx.mpd_formats(*ok, media_id, o);
                formats.insert(formats.end(), fmts.begin(), fmts.end());
                continue;
            }
            std::optional<std::string> label = jstr(format_, "label");
            Value f = Value::object({{"url", Value(*ok)}});
            if (label) {
                auto res = parse_resolution(*label);
                for (const auto& [k, v] : res) f.set(k, Value(static_cast<double>(v)));
                f.set("format_id", Value(*label));
            }
            formats.push_back(f);
        }
    } else if (media_url && media_url->is_string()) {
        Value f = Value::object({{"url", Value(*media_url)}});
        if (media_type == "audio") f.set("vcodec", Value("none"));
        formats.push_back(f);
    }
    const Value* informacio = jget(*media, "informacio");
    if (!informacio) throw ExtractorError("Unable to extract informacio");
    Value subtitles = Value::object({});
    if (const Value* subtitols = jget(*media, "subtitols")) {
        std::vector<const Value*> subs;
        if (subtitols->is_array()) {
            for (const Value& s : subtitols->as_array()) subs.push_back(&s);
        } else if (subtitols->is_object()) {
            subs.push_back(subtitols);
        }
        for (const Value* st : subs) {
            auto sub_url = jstr(*st, "url");
            if (!sub_url) continue;
            std::string lang = jstr(*st, "iso").value_or("");
            if (lang.empty()) lang = jstr(*st, "text").value_or("ca");
            Value arr = Value::array({Value::object({{"url", Value(*sub_url)}})});
            if (const Value* cur = subtitles.find(lang)) {
                Value merged = *cur;
                merged.as_array().push_back(arr.as_array()[0]);
                subtitles.set(lang, merged);
            } else {
                subtitles.set(lang, arr);
            }
        }
    }
    Value thumbnails = Value::array({});
    if (const Value* imatges = jget(*media, "imatges")) {
        if (imatges->is_object()) {
            if (auto u = jstr(*imatges, "url")) {
                Value th = Value::object({{"url", Value(*u)}});
                if (auto w = jint_opt(jget(*imatges, "amplada"))) th.set("width", Value(static_cast<double>(*w)));
                if (auto h = jint_opt(jget(*imatges, "alcada"))) th.set("height", Value(static_cast<double>(*h)));
                thumbnails.as_array().push_back(th);
            }
        }
    }
    std::optional<long long> age_limit;
    if (const Value* codi = jget(*informacio, "codi_etic")) {
        if (auto id = jstr(*codi, "id")) {
            size_t us = id->find('_');
            if (us != std::string::npos) {
                std::string second = id->substr(us + 1);
                if (second == "TP") age_limit = 0;
                else age_limit = str_to_int(second);
            }
        }
    }
    Value info = Value::object({});
    info.set("id", Value(media_id));
    if (auto v = jstr(*informacio, "titol")) info.set("title", Value(*v));
    if (auto v = jstr(*informacio, "descripcio")) {
        if (auto c = clean_html(*v)) info.set("description", Value(*c));
    }
    std::optional<double> duration;
    if (const Value* durada = jget(*informacio, "durada")) {
        if (durada->is_object()) {
            if (auto ms = jint_opt(jget(*durada, "milisegons"))) duration = *ms / 1000.0;
            if (!duration) {
                if (auto t = jstr(*durada, "text")) duration = parse_duration(*t);
            }
        }
    }
    if (duration) info.set("duration", Value(*duration));
    std::optional<std::string> data_utc;
    if (const Value* de = jget(*informacio, "data_emissio")) data_utc = jstr(*de, "utc");
    if (data_utc) {
        if (auto ts = unified_timestamp(*data_utc)) info.set("timestamp", Value(static_cast<double>(*ts)));
    }
    info.set("thumbnails", thumbnails);
    info.set("subtitles", subtitles);
    Value fmts = Value::array({});
    for (auto& f : formats) fmts.as_array().push_back(f);
    info.set("formats", fmts);
    if (age_limit) info.set("age_limit", Value(static_cast<double>(*age_limit)));
    if (auto v = jstr(*informacio, "titol_complet")) info.set("alt_title", Value(*v));
    if (auto v = jint_opt(jget(*informacio, "capitol"))) info.set("episode_number", Value(static_cast<double>(*v)));
    std::optional<std::string> tematica;
    if (const Value* t = jget(*informacio, "tematica")) tematica = jstr(*t, "text");
    if (tematica) info.set("categories", Value::array({Value(*tematica)}));
    if (auto v = jstr(*informacio, "programa")) info.set("series", Value(*v));
    return info;
IE_END

// ---- ctvnews.py: CTVNewsIE ----
Value ctvnews_url_result(const std::string& clip_id) {
    return url_result("9c9media:ctvnews_web:" + clip_id, "NineCNineMedia", clip_id);
}
IE_CLASS(CTVNewsIE, "CTVNews",
         // The two (?!video/) guards in alternatives 4-5 are dropped:
         // PyRegex has no lookahead. Alternatives 1-3 are tried first,
         // so clip URLs still claim correctly.
         R"(https?://(?:[^.]+\.)?ctvnews\.ca/video/c(?P<id1>\d{5,})|https?://(?:[^.]+\.)?ctvnews\.ca/video(?:-gallery)?/?\?clipId=(?P<id2>\d{5,})|https?://(?:[^.]+\.)?ctvnews\.ca/video/?\?(?:playlist|bin)Id=(?P<id3>\d\.\d{5,})|https?://(?:[^.]+\.)?ctvnews\.ca/[^?#]*?(?P<id4>\d\.\d{5,})/?(?:$|[?#])|https?://(?:[^.]+\.)?ctvnews\.ca/[^?#]+\?binId=(?P<id5>\d\.\d{5,}))")
    auto [groups, pos] = match_valid_url(url);
    std::string page_id;
    for (const char* k : {"id1", "id2", "id3", "id4", "id5"}) {
        auto it = groups.find(k);
        if (it != groups.end() && !it->second.empty()) { page_id = it->second; break; }
    }
    {
        // Fragment may hold the clip id.
        size_t hash = url.find('#');
        if (hash != std::string::npos) {
            std::string frag = url.substr(hash + 1);
            std::regex re(R"(^\d{5,}$)");
            if (std::regex_match(frag, re)) page_id = frag;
        }
    }
    {
        std::regex re(R"(^\d{5,}$)");
        if (std::regex_match(page_id, re)) return ctvnews_url_result(page_id);
    }
    auto webpage = ctx.webpage("https://www.ctvnews.ca/" + page_id, page_id, true, std::nullopt,
                               {{"ot", "example.AjaxPageLayout.ot"}, {"maxItemsPerPage", "1000000"}});
    Value entries = Value::array({});
    if (webpage) {
        auto clip_ids = findall_regex(R"(clip\.id\s*=\s*(\d+);)", *webpage);
        std::vector<std::string> seen;
        for (const auto& m : clip_ids) {
            if (m.size() < 2) continue;
            if (std::find(seen.begin(), seen.end(), m[1]) != seen.end()) continue;
            seen.push_back(m[1]);
            entries.as_array().push_back(ctvnews_url_result(m[1]));
        }
    }
    if (entries.as_array().empty()) {
        auto page2 = ctx.webpage(url, page_id);
        if (page2) {
            if (page2->find("getAuthStates(\"") != std::string::npos) {
                auto ids = rx_group_opt(ctx, {R"RE(getAuthStates\("([\d+,]+)")RE"}, *page2, "clip ids");
                if (ids) {
                    size_t start = 0;
                    while (start <= ids->size()) {
                        size_t comma = ids->find(',', start);
                        std::string part = ids->substr(start, comma == std::string::npos
                                                                  ? std::string::npos : comma - start);
                        if (!part.empty()) entries.as_array().push_back(ctvnews_url_result(part));
                        if (comma == std::string::npos) break;
                        start = comma + 1;
                    }
                }
            } else {
                // jasper-player-container element -> extract_attributes ->
                // axis-ids JSON -> ... axisId str.
                auto el = rx_group_opt(ctx, {R"(<jasper-player-container[^>]*>)"}, *page2,
                                       "jasper player");
                if (el) {
                    Value attrs = extract_attributes(*el);
                    auto axis_ids = jstr(attrs, "axis-ids");
                    auto axis_json = axis_ids ? parse_json_ie(*axis_ids, page_id, nullptr, false)
                                              : std::nullopt;
                    if (axis_json) {
                        std::vector<std::string> axis_id_list;
                        std::function<void(const Value&)> collect = [&](const Value& v) {
                            if (v.is_array()) {
                                for (const Value& item : v.as_array()) collect(item);
                            } else if (v.is_object()) {
                                if (auto aid = jstr(v, "axisId")) axis_id_list.push_back(*aid);
                                for (const auto& [k, val] : v.as_object()) collect(val);
                            }
                        };
                        collect(*axis_json);
                        for (const std::string& aid : axis_id_list)
                            entries.as_array().push_back(ctvnews_url_result(aid));
                    }
                }
            }
        }
    }
    return playlist_result(entries, page_id);
IE_END

// ---- bibeltv.py: BibelTVVideoIE / BibelTVSeriesIE / BibelTVLiveIE ----
std::pair<std::vector<Value>, Value> bibel_extract_formats(ExtractContext& ctx, const Value& data,
                                                           const std::string& crn_id,
                                                           bool is_live = false) {
    std::vector<Value> formats;
    Value subtitles = Value::object({});
    std::vector<std::string> media_urls;
    // traverse_obj(data, (..., 'src', {url_or_none})): only dict items
    // with a 'src' key match; a bare list of URL strings yields nothing
    // (reproduces the Python live-case quirk: formats == []).
    if (data.is_array()) {
        for (const Value& item : data.as_array()) {
            if (!item.is_object()) continue;
            if (auto src = jstr(item, "src")) {
                if (auto ok = url_or_none(*src)) media_urls.push_back(*ok);
            }
        }
    } else if (data.is_object()) {
        if (auto src = jstr(data, "src")) {
            if (auto ok = url_or_none(*src)) media_urls.push_back(*ok);
        }
    }
    for (const std::string& media_url : media_urls) {
        std::string ext = determine_ext(media_url).value_or("");
        if (ext == "m3u8") {
            M3u8Opts o;
            o.live = is_live;
            auto [fmts, subs] = ctx.m3u8_formats_and_subtitles(media_url, crn_id, o);
            formats.insert(formats.end(), fmts.begin(), fmts.end());
            subtitles = merge_subtitles({subtitles, subs});
        } else if (ext == "mpd") {
            auto [fmts, subs] = ctx.mpd_formats_and_subtitles(media_url, crn_id);
            formats.insert(formats.end(), fmts.begin(), fmts.end());
            subtitles = merge_subtitles({subtitles, subs});
        } else if (ext == "mp4") {
            formats.push_back(Value::object({{"url", Value(media_url)}}));
        } else {
            if (ctx.warn) ctx.warn("Unknown format '" + ext + "'");
        }
    }
    return {formats, subtitles};
}
Value bibel_base_info(const Value& data) {
    Value info = Value::object({});
    info.set("id", jstr(data, "crn") ? Value(*jstr(data, "crn")) : Value());
    if (auto v = jstr(data, "title")) info.set("title", Value(*v));
    if (auto v = jstr(data, "description")) info.set("description", Value(*v));
    if (auto d = jint_opt(jget(data, "duration"))) info.set("duration", Value(static_cast<double>(*d) / 1000.0));
    if (auto v = jstr(data, "schedulingStart")) {
        if (auto ts = parse_iso8601(*v)) info.set("timestamp", Value(static_cast<double>(*ts)));
    }
    if (auto v = jint_opt(jget(data, "seasonNumber"))) info.set("season_number", Value(static_cast<double>(*v)));
    if (auto v = jint_opt(jget(data, "episodeNumber"))) info.set("episode_number", Value(static_cast<double>(*v)));
    if (auto v = jint_opt(jget(data, "viewCount"))) info.set("view_count", Value(static_cast<double>(*v)));
    if (auto v = jint_opt(jget(data, "likeCount"))) info.set("like_count", Value(static_cast<double>(*v)));
    Value thumbnails = Value::array({});
    std::vector<std::string> seen;
    if (const Value* images = jget(data, "images")) {
        if (images->is_array()) {
            for (const Value& img : images->as_array()) {
                if (auto u = jstr(img, "url")) {
                    if (auto ok = url_or_none(*u)) {
                        if (std::find(seen.begin(), seen.end(), *ok) != seen.end()) continue;
                        seen.push_back(*ok);
                        thumbnails.as_array().push_back(Value::object({{"url", Value(*ok)}}));
                    }
                }
            }
        }
    }
    info.set("thumbnails", thumbnails);
    return info;
}
const char* kBibelApiUrl = "https://www.bibeltv.de/mediathek/api";
const char* kBibelAuthToken = "j88bRXY8DsEqJ9xmTdWhrByVi5Hm";
IE_CLASS(BibelTVVideoIE, "BibelTVVideo",
         R"(https?://(?:www\.)?bibeltv\.de/mediathek/videos/(?P<id>\d+)[\w-]+)")
    std::string crn_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, crn_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    auto nextjs = search_nextjs_data(*webpage, crn_id, false, Value::object({}), ctx.warn);
    const Value* video_data = nullptr;
    if (nextjs.is_object()) {
        if (const Value* props = jget(nextjs, "props")) {
            if (const Value* pp = jget(*props, "pageProps")) {
                if (const Value* vpd = jget(*pp, "videoPageData")) {
                    if (const Value* videos = jget(*vpd, "videos")) {
                        if (videos->is_array() && !videos->as_array().empty() &&
                            videos->as_array()[0].is_object())
                            video_data = &videos->as_array()[0];
                    }
                }
            }
        }
    }
    if (!video_data) throw ExtractorError("Missing video data.");
    auto json_data = ctx.json(std::string(kBibelApiUrl) + "/video/" + crn_id, crn_id, false,
                              std::nullopt, {}, {{"Authorization", kBibelAuthToken}});
    Value video_urls = Value::array({});
    if (json_data) {
        if (const Value* video = jget(*json_data, "video")) {
            if (const Value* vu = jget(*video, "videoUrls")) video_urls = *vu;
        }
    }
    auto [formats, subtitles] = bibel_extract_formats(ctx, video_urls, crn_id);
    Value info = bibel_base_info(*video_data);
    info.set("_type", Value("video"));
    Value fmts = Value::array({});
    for (auto& f : formats) fmts.as_array().push_back(f);
    info.set("formats", fmts);
    info.set("subtitles", subtitles);
    return info;
IE_END
IE_CLASS(BibelTVSeriesIE, "BibelTVSeries",
         R"(https?://(?:www\.)?bibeltv\.de/mediathek/serien/(?P<id>\d+)[\w-]+)")
    std::string crn_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, crn_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    auto nextjs = search_nextjs_data(*webpage, crn_id, false, Value::object({}), ctx.warn);
    const Value* series_data = nullptr;
    if (nextjs.is_object()) {
        if (const Value* props = jget(nextjs, "props")) {
            if (const Value* pp = jget(*props, "pageProps")) {
                if (const Value* spd = jget(*pp, "seriePageData")) {
                    if (spd->is_object()) series_data = spd;
                }
            }
        }
    }
    if (!series_data) throw ExtractorError("Missing series data.");
    Value entries = Value::array({});
    if (const Value* videos = jget(*series_data, "videos")) {
        if (videos->is_array()) {
            for (const Value& v : videos->as_array()) {
                if (!v.is_object()) continue;
                Value entry = bibel_base_info(v);
                entry.set("_type", Value("url"));
                if (auto slug = jstr(v, "slug"))
                    entry.set("url", Value("https://www.bibeltv.de/mediathek/videos/" + *slug));
                entries.as_array().push_back(entry);
            }
        }
    }
    std::optional<std::string> desc;
    if (auto d = jstr(*series_data, "description")) {
        if (auto c = clean_html(*d)) desc = *c;
    }
    return playlist_result(entries, crn_id, jstr(*series_data, "title"), desc);
IE_END
IE_CLASS(BibelTVLiveIE, "BibelTVLive",
         R"(https?://(?:www\.)?bibeltv\.de/livestreams/(?P<id>[\w-]+))")
    std::string stream_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, stream_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    auto stream_data = search_json_opt(ctx, R"(\\"video\\":)", *webpage, "bibeltvData", stream_id,
                                       [](const std::string& s) {
                                           std::string t;
                                           for (size_t i = 0; i < s.size(); ++i) {
                                               if (s[i] == '\\' && i + 1 < s.size() && s[i + 1] == '"') {
                                                   t += '"';
                                                   ++i;
                                               } else {
                                                   t += s[i];
                                               }
                                           }
                                           return js_to_json(t);
                                       });
    if (!stream_data) throw ExtractorError("Unable to extract stream data");
    // Python passes traverse_obj(stream_data, ('src', ...)) — a list of
    // URL strings — into _extract_formats_and_subtitles, which expects
    // dicts with 'src'; nothing matches, so formats == [].
    Value src_list = Value::array({});
    if (const Value* src = jget(*stream_data, "src")) src_list = *src;
    auto [formats, subtitles] = bibel_extract_formats(ctx, src_list, stream_id, true);
    Value info = Value::object({});
    info.set("id", Value(stream_id));
    if (auto v = jstr(*stream_data, "title")) info.set("title", Value(*v));
    if (auto v = jstr(*stream_data, "poster")) info.set("thumbnail", Value(*v));
    info.set("is_live", Value(true));
    Value fmts = Value::array({});
    for (auto& f : formats) fmts.as_array().push_back(f);
    info.set("formats", fmts);
    info.set("subtitles", subtitles);
    return info;
IE_END

// ---- curiositystream.py: CuriosityStreamIE / Collections / Series ----
// Deviation: the auth cookie is not accessible in this context, so API
// calls are made without an X-Auth-Token header (Python reads it from
// the curiositystream.com auth_token cookie when present).
void cs_handle_errors(const Value& result, const std::string& ie_name) {
    if (const Value* err = jget(result, "error")) {
        if (const Value* msg = jget(*err, "message")) {
            std::string m;
            if (msg->is_string()) m = msg->as_string();
            else if (msg->is_object()) {
                for (const auto& [k, v] : msg->as_object()) {
                    if (v.is_string()) {
                        if (!m.empty()) m += ", ";
                        m += v.as_string();
                    }
                }
            }
            if (!m.empty()) throw ExtractorError(ie_name + " said: " + m, true);
        }
    }
}
std::optional<Value> cs_call_api(ExtractContext& ctx, const std::string& base_url,
                                 const std::string& path, const std::string& video_id,
                                 const std::map<std::string, std::string>& query = {}) {
    auto result = ctx.json(base_url + path, video_id, true, std::nullopt, query);
    if (!result) return std::nullopt;
    cs_handle_errors(*result, "CuriosityStream");
    const Value* data = jget(*result, "data");
    if (!data) return std::nullopt;
    return *data;
}
IE_CLASS(CuriosityStreamIE, "CuriosityStream",
         R"(https?://(?:app\.)?curiositystream\.com/video/(?P<id>\d+))")
    std::string video_id = match_id(url).value_or("");
    std::vector<Value> formats;
    std::optional<Value> media;
    for (const char* encoding_format : {"m3u8", "mpd"}) {
        auto m = cs_call_api(ctx, "https://api.curiositystream.com/v1/media/", video_id, video_id,
                             {{"encodingsNew", "true"}, {"encodingsFormat", encoding_format}});
        if (!m) continue;
        media = m;
        const Value* encodings = jget(*media, "encodings");
        if (!encodings || !encodings->is_array()) continue;
        for (const Value& encoding : encodings->as_array()) {
            auto playlist_url = jstr(encoding, "master_playlist_url");
            if (playlist_url) {
                if (std::string(encoding_format) == "m3u8") {
                    M3u8Opts o;
                    o.ext = "mp4";
                    o.m3u8_id = "hls";
                    o.entry_protocol = "m3u8";
                    o.fatal = false;
                    auto fmts = ctx.m3u8_formats(*playlist_url, video_id, o);
                    formats.insert(formats.end(), fmts.begin(), fmts.end());
                } else {
                    ManifestOpts o;
                    o.mpd_id = "dash";
                    o.fatal = false;
                    auto fmts = ctx.mpd_formats(*playlist_url, video_id, o);
                    formats.insert(formats.end(), fmts.begin(), fmts.end());
                }
            }
            auto encoding_url = jstr(encoding, "url");
            auto file_url = jstr(encoding, "file_url");
            if (!encoding_url && !file_url) continue;
            Value base_f = Value::object({});
            if (auto w = jint_opt(jget(encoding, "width"))) base_f.set("width", Value(static_cast<double>(*w)));
            if (auto h = jint_opt(jget(encoding, "height"))) base_f.set("height", Value(static_cast<double>(*h)));
            if (auto v = jint_opt(jget(encoding, "video_bitrate"))) base_f.set("vbr", Value(static_cast<double>(*v)));
            if (auto v = jint_opt(jget(encoding, "audio_bitrate"))) base_f.set("abr", Value(static_cast<double>(*v)));
            if (auto v = jint_opt(jget(encoding, "size_in_bytes"))) base_f.set("filesize", Value(static_cast<double>(*v)));
            if (auto v = jstr(encoding, "video_codec")) base_f.set("vcodec", Value(*v));
            if (auto v = jstr(encoding, "audio_codec")) base_f.set("acodec", Value(*v));
            if (auto v = jstr(encoding, "container_type")) base_f.set("container", Value(*v));
            for (const auto& f_url : {encoding_url, file_url}) {
                if (!f_url) continue;
                Value fmt = base_f.deep_copy();
                std::smatch rm;
                std::regex rtmp_re(R"(^(rtmpe?://([^/]+)/(.+))/(mp[34]:.+)$)");
                if (std::regex_search(*f_url, rm, rtmp_re)) {
                    fmt.set("url", Value(rm[1].str()));
                    fmt.set("play_path", Value(rm[4].str()));
                    fmt.set("app", Value(rm[3].str()));
                    fmt.set("ext", Value("flv"));
                    fmt.set("format_id", Value("rtmp"));
                } else {
                    fmt.set("url", Value(*f_url));
                    fmt.set("format_id", Value("http"));
                }
                formats.push_back(fmt);
            }
        }
    }
    if (!media) throw ExtractorError("Unable to download media JSON");
    Value subtitles = Value::object({});
    if (const Value* ccs = jget(*media, "closed_captions")) {
        if (ccs->is_array()) {
            for (const Value& cc : ccs->as_array()) {
                auto sub_url = jstr(cc, "file");
                if (!sub_url) continue;
                std::string lang = jstr(cc, "code").value_or("");
                if (lang.empty()) lang = jstr(cc, "language").value_or("en");
                Value arr = Value::array({Value::object({{"url", Value(*sub_url)}})});
                if (const Value* cur = subtitles.find(lang)) {
                    Value merged = *cur;
                    merged.as_array().push_back(arr.as_array()[0]);
                    subtitles.set(lang, merged);
                } else {
                    subtitles.set(lang, arr);
                }
            }
        }
    }
    Value info = Value::object({});
    info.set("id", Value(video_id));
    Value fmts = Value::array({});
    for (auto& f : formats) fmts.as_array().push_back(f);
    info.set("formats", fmts);
    if (auto v = jstr(*media, "title")) info.set("title", Value(*v));
    if (auto v = jstr(*media, "description")) info.set("description", Value(*v));
    std::optional<std::string> thumb = jstr(*media, "image_large");
    if (!thumb) thumb = jstr(*media, "image_medium");
    if (!thumb) thumb = jstr(*media, "image_small");
    if (thumb) info.set("thumbnail", Value(*thumb));
    if (auto v = jint_opt(jget(*media, "duration"))) info.set("duration", Value(static_cast<double>(*v)));
    if (const Value* tags = jget(*media, "tags")) info.set("tags", *tags);
    info.set("subtitles", subtitles);
    if (auto v = jstr(*media, "producer")) info.set("channel", Value(*v));
    Value cats = Value::array({});
    if (auto v = jstr(*media, "primary_category")) cats.as_array().push_back(Value(*v));
    if (auto v = jstr(*media, "type")) cats.as_array().push_back(Value(*v));
    info.set("categories", cats);
    if (auto v = fnum_opt(jget(*media, "rating_percentage"))) info.set("average_rating", Value(*v));
    std::optional<std::string> series_id;
    if (const Value* cid = jget(*media, "collection_id")) {
        if (cid->is_number() && cid->as_number() != 0) series_id = std::to_string((long long)cid->as_number());
        else if (cid->is_string() && !cid->as_string().empty()) series_id = cid->as_string();
    }
    if (series_id) info.set("series_id", Value(*series_id));
    return info;
IE_END
Value cs_collection_extract(ExtractContext& ctx, const std::string& url,
                            const std::string& collection_id, const std::string& base_url) {
    auto collection = cs_call_api(ctx, base_url, collection_id, collection_id);
    if (!collection) throw ExtractorError("Unable to download collection JSON");
    Value entries = Value::array({});
    if (const Value* media_list = jget(*collection, "media")) {
        if (media_list->is_array()) {
            for (const Value& m : media_list->as_array()) {
                std::string media_id;
                if (auto i = jint_opt(jget(m, "id"))) media_id = std::to_string(*i);
                else if (auto s = jstr(m, "id")) media_id = *s;
                else continue;
                bool is_collection = false;
                if (const Value* ic = jget(m, "is_collection")) {
                    if (ic->is_bool()) is_collection = ic->as_bool();
                }
                if (is_collection) {
                    entries.as_array().push_back(url_result(
                        "https://curiositystream.com/series/" + media_id,
                        "CuriosityStreamSeries", media_id));
                } else {
                    entries.as_array().push_back(url_result(
                        "https://curiositystream.com/video/" + media_id,
                        "CuriosityStream", media_id));
                }
            }
        }
    }
    return playlist_result(entries, collection_id, jstr(*collection, "title"),
                           jstr(*collection, "description"));
}
IE_CLASS(CuriosityStreamCollectionsIE, "CuriosityStreamCollections",
         R"(https?://(?:app\.)?curiositystream\.com/collections/(?P<id>\d+))")
    std::string collection_id = match_id(url).value_or("");
    return cs_collection_extract(ctx, url, collection_id,
                                 "https://api.curiositystream.com/v2/collections/");
IE_END
IE_CLASS(CuriosityStreamSeriesIE, "CuriosityStreamSeries",
         R"(https?://(?:app\.)?curiositystream\.com/(?:series|collection)/(?P<id>\d+))")
    std::string collection_id = match_id(url).value_or("");
    return cs_collection_extract(ctx, url, collection_id,
                                 "https://api.curiositystream.com/v2/series/");
IE_END

// ---- cspan.py: CSpanIE / CSpanCongressIE ----
// Deviation: the obsolete XML path (ajax-player.php + flashXml.php,
// find_xpath_attr) is not ported; only the jwsetup path and the
// Ustream/Brightcove embed branches are implemented.
std::optional<std::string> cspan_ustream_url(ExtractContext& ctx, const std::string& webpage) {
    SearchOpts o;
    o.fatal = false;
    o.warn = ctx.warn;
    auto m = search_regex_group(
        {R"(<iframe[^>]+?src=(["'])(?P<url>https?://(?:www\.)?(?:ustream\.tv|video\.ibm\.com)/embed/.+?)\1)"},
        webpage, "ustream embed", "url", o);
    if (m && m->is_string()) return m->as_string();
    return std::nullopt;
}
IE_CLASS(CSpanIE, "CSpan",
         R"(https?://(?:www\.)?c-span\.org/video/\?(?P<id>[0-9a-f]+))")
    std::string video_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    if (auto ustream_url = cspan_ustream_url(ctx, *webpage))
        return url_result(*ustream_url, "Ustream");
    if (url.find("&vod") == std::string::npos) {
        auto bc = rx_group_opt(ctx, {R"((<[^>]+id='brightcove-player-embed'[^>]+>))"},
                               *webpage, "brightcove embed");
        if (bc) {
            Value bc_attr = extract_attributes(*bc);
            std::string account = jstr(bc_attr, "data-bcaccountid").value_or("3162030207001");
            std::string nopre = jstr(bc_attr, "data-noprebcplayerid").value_or("SyGGpuJy3g");
            std::string newp = jstr(bc_attr, "data-newbcplayerid").value_or("default");
            std::string bcid = jstr(bc_attr, "data-bcid").value_or("");
            std::string bc_url = "http://players.brightcove.net/" + account + "/" + nopre + "_" +
                                 newp + "/index.html?videoId=" + bcid;
            Value smuggled = Value::object({{"source_url", Value(url)}});
            return url_result(smuggle_url(bc_url, smuggled));
        }
    }
    auto jwsetup_str = rx_group_opt(ctx, {R"((?s)jwsetup\s*=\s*({.+?})\s*;)"}, *webpage, "jwsetup");
    std::optional<Value> jwsetup;
    if (jwsetup_str) {
        auto parsed = parse_json_ie(*jwsetup_str, video_id, [](const std::string& s) { return js_to_json(s); }, false);
        if (parsed) jwsetup = parsed;
    }
    if (jwsetup && jwsetup->is_object() && !jwsetup->as_object().empty()) {
        Value info = parse_jwplayer_data(*jwsetup, video_id, false,
                                         std::optional<std::string>("hls"), std::nullopt,
                                         url, ctx.manifests, ctx.warn);
        // add_referer + subtitle ext php -> vtt.
        if (const Value* fmts = jget(info, "formats")) {
            if (fmts->is_array()) {
                Value new_fmts = Value::array({});
                for (const Value& f : fmts->as_array()) {
                    Value nf = f.deep_copy();
                    Value headers = Value::object({{"Referer", Value(url)}});
                    nf.set("http_headers", headers);
                    new_fmts.as_array().push_back(nf);
                }
                info.set("formats", new_fmts);
            }
        }
        if (const Value* subs = jget(info, "subtitles")) {
            if (subs->is_object()) {
                Value new_subs = Value::object({});
                for (const auto& [lang, arr] : subs->as_object()) {
                    Value new_arr = Value::array({});
                    if (arr.is_array()) {
                        for (const Value& s : arr.as_array()) {
                            Value ns = s.deep_copy();
                            std::string ext = "";
                            if (auto u = jstr(s, "url")) ext = determine_ext(*u).value_or("");
                            if (ext == "php") ext = "vtt";
                            ns.set("ext", Value(ext));
                            new_arr.as_array().push_back(ns);
                        }
                    }
                    new_subs.set(lang, new_arr);
                }
                info.set("subtitles", new_subs);
            }
        }
        Value ld_info = search_json_ld(*webpage, video_id, false);
        std::optional<std::string> title = get_element_by_class("video-page-title", *webpage);
        if (!title) title = og_title(ctx, *webpage);
        std::optional<std::string> description = get_element_by_attribute("itemprop", "description", *webpage);
        if (!description) {
            SearchOpts o = nonfatal_opts(ctx);
            description = html_search_meta({"og:description", "description"}, *webpage, std::nullopt, o);
        }
        Value extra = Value::object({});
        if (title) extra.set("title", Value(*title));
        if (auto th = get_element_by_attribute("itemprop", "thumbnailUrl", *webpage))
            extra.set("thumbnail", Value(*th));
        if (description) extra.set("description", Value(*description));
        if (auto ud = get_element_by_attribute("itemprop", "uploadDate", *webpage)) {
            if (auto ts = parse_iso8601(*ud)) extra.set("timestamp", Value(static_cast<double>(*ts)));
        }
        if (auto loc = get_element_by_attribute("itemprop", "contentLocation", *webpage))
            extra.set("location", Value(*loc));
        if (auto seclen = rx_group_opt(ctx, {R"(jwsetup\.seclength\s*=\s*(\d+);)"}, *webpage, "duration")) {
            if (auto d = str_to_int(*seclen)) extra.set("duration", Value(static_cast<double>(*d)));
        }
        if (auto views = rx_group_opt(ctx, {R"(<span[^>]+class='views'[^>]*>([\d,]+)\s+Views</span>)"},
                                       *webpage, "views")) {
            std::string digits;
            for (char c : *views) if (c != ',') digits += c;
            if (auto v = str_to_int(digits)) extra.set("view_count", Value(static_cast<double>(*v)));
        }
        return merge_first(merge_first(info, ld_info), extra);
    }
    // Obsolete XML path not ported (see header comment).
    throw ExtractorError("unable to find video id and type");
IE_END

IE_CLASS(CSpanCongressIE, "CSpanCongress",
         R"(https?://(?:www\.)?c-span\.org/congress/)")
    auto qs = parse_qs(url);
    std::optional<std::string> video_date;
    if (const auto* d = qs.get("date"); d && !d->empty()) video_date = (*d)[0];
    std::string chamber = "senate";
    if (const auto* c = qs.get("chamber"); c && !c->empty()) chamber = (*c)[0];
    std::string video_id = chamber + (video_date ? "_" + *video_date : "");
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    if (!video_date) {
        auto jwp_date = rx_group_opt(ctx, {R"(jwsetup\.clipprogdate = '(?P<date>\d{4}-\d{2}-\d{2})';)"},
                                     *webpage, "clipprog date");
        if (jwp_date) video_id += "_" + *jwp_date;
    }
    auto jwplayer_str = rx_fatal(ctx, {R"((?s)jwsetup\s*=\s*({(?:.|\n)[^;]+});)"}, *webpage,
                                 "player config");
    auto jwplayer_data = parse_json_ie(jwplayer_str, video_id, [](const std::string& s) { return js_to_json(s); });
    if (!jwplayer_data) throw ExtractorError("Unable to parse player config");
    Value info = parse_jwplayer_data(*jwplayer_data, video_id, false,
                                     std::nullopt, std::nullopt, url, ctx.manifests, ctx.warn);
    std::string title;
    {
        auto t = og_title(ctx, *webpage);
        if (!t) t = html_rx_opt(ctx, {R"(<title[^>]*>([^<]+)</title>)"}, *webpage, "title");
        title = t.value_or("");
        size_t bar = title.find('|');
        if (bar != std::string::npos) title = title.substr(0, bar);
        title = std::regex_replace(title, std::regex(R"(\s+)"), " ");
        title = trim(title);
    }
    std::optional<std::string> description = og_description(ctx, *webpage);
    if (!description) {
        SearchOpts o = nonfatal_opts(ctx);
        description = html_search_meta({"description"}, *webpage, std::nullopt, o);
    }
    info.set("title", Value(title));
    if (description) info.set("description", Value(*description));
    info.set("http_headers", Value::object({{"Referer", Value("https://www.c-span.org/")}}));
    return info;
IE_END

// ---- cda.py: CDAIE / CDAFolderIE ----
// Deviation: the age-confirm multipart POST and the login-gated API
// path are not ported (no cookie/multipart support in this context);
// the web path is used always. The premium/geo checks are kept.
std::string cda_decrypt_file(const std::string& input) {
    std::string a = input;
    for (const char* p : {"_XDDD", "_CDA", "_ADC", "_CXD", "_QWE", "_Q5", "_IKSDE"}) {
        size_t pos = 0;
        while ((pos = a.find(p, pos)) != std::string::npos) a.erase(pos, std::strlen(p));
    }
    a = url_unquote(a);
    std::string b;
    for (unsigned char c : a) {
        int f = c;
        if (f >= 33 && f <= 126) b += static_cast<char>(33 + (f + 14) % 94);
        else b += static_cast<char>(f);
    }
    a = b;
    auto replace_all = [](std::string s, const std::string& from, const std::string& to) {
        size_t pos = 0;
        while ((pos = s.find(from, pos)) != std::string::npos) {
            s.replace(pos, from.size(), to);
            pos += to.size();
        }
        return s;
    };
    a = replace_all(a, ".cda.mp4", "");
    a = replace_all(a, ".2cda.pl", ".cda.pl");
    a = replace_all(a, ".3cda.pl", ".cda.pl");
    if (a.find("/upstream") != std::string::npos) {
        a = replace_all(a, "/upstream", ".mp4/upstream");
        return "https://" + a;
    }
    return "https://" + a + ".mp4";
}
std::string cda_rot13(const std::string& s) {
    std::string out = s;
    for (char& c : out) {
        if (c >= 'a' && c <= 'z') c = 'a' + (c - 'a' + 13) % 26;
        else if (c >= 'A' && c <= 'Z') c = 'A' + (c - 'A' + 13) % 26;
    }
    return out;
}
void cda_extract_format(ExtractContext& ctx, const std::string& page, const std::string& video_id,
                        Value& info_dict, const std::string& version) {
    auto gs = search_regex_groups({R"(player_data=(\\?["\'])(?P<player_data>.+?)\1)"}, page,
                                  version + " player_json", {"player_data"}, nonfatal_opts(ctx));
    if (!gs || !gs->is_array() || gs->as_array().empty() || !gs->as_array()[0].is_string()) return;
    auto player_data = parse_json_ie(gs->as_array()[0].as_string(), video_id, nullptr, false);
    if (!player_data) return;
    const Value* video = jget(*player_data, "video");
    if (!video || !jget(*video, "file")) {
        if (ctx.warn) ctx.warn("Unable to extract " + version + " version information");
        return;
    }
    std::string video_quality = jstr(*video, "quality").value_or("");
    if (const Value* qualities = jget(*video, "qualities")) {
        if (qualities->is_object()) {
            for (const auto& [k, v] : qualities->as_object()) {
                if (v.is_string() && v.as_string() == video_quality) { video_quality = k; break; }
            }
        }
    }
    auto file = jstr(*video, "file");
    if (file && !file->empty()) {
        std::string f = *file;
        if (f.rfind("uggc", 0) == 0) {
            f = cda_rot13(f);
            if (f.size() >= 7 && f.substr(f.size() - 7) == "adc.mp4")
                f = f.substr(0, f.size() - 7) + ".mp4";
        } else if (f.rfind("http", 0) != 0) {
            f = cda_decrypt_file(f);
        }
        Value fmt = Value::object({{"url", Value(f)}, {"format_id", Value(video_quality)}});
        if (video_quality.size() > 1) {
            if (auto h = str_to_int(video_quality.substr(0, video_quality.size() - 1)))
                fmt.set("height", Value(static_cast<double>(*h)));
        }
        if (Value* fmts = info_dict.find("formats")) fmts->as_array().push_back(fmt);
    }
    if (const Value* qualities = jget(*video, "qualities")) {
        if (qualities->is_object()) {
            for (const auto& [quality, cda_quality] : qualities->as_object()) {
                if (quality == video_quality) continue;
                if (!cda_quality.is_string()) continue;
                Value params = Value::array({
                    Value(video_id), Value(cda_quality),
                    jget(*video, "ts") ? *jget(*video, "ts") : Value(),
                    jget(*video, "hash2") ? *jget(*video, "hash2") : Value(),
                    Value::object({})});
                Value rpc = Value::object({
                    {"jsonrpc", Value("2.0")},
                    {"method", Value("videoGetLink")},
                    {"id", Value(2.0)},
                    {"params", params}});
                auto response = download_json(ctx.fetch, "https://www.cda.pl/video/" + video_id,
                                              video_id, "", false, rpc.dump(),
                                              {{"Content-Type", "application/json"},
                                               {"X-Requested-With", "XMLHttpRequest"}});
                if (!response) continue;
                const Value* result = jget(*response, "result");
                if (!result) continue;
                if (jstr(*result, "status").value_or("") != "ok") continue;
                auto video_url = jstr(*result, "resp");
                if (!video_url) continue;
                auto ok = url_or_none(*video_url);
                if (!ok) continue;
                std::string ext = determine_ext(*ok).value_or("");
                Value* fmts = info_dict.find("formats");
                if (!fmts) continue;
                if (ext == "mpd") {
                    ManifestOpts o;
                    o.mpd_id = "dash";
                    o.fatal = false;
                    auto f2 = ctx.mpd_formats(*ok, video_id, o);
                    for (auto& f : f2) fmts->as_array().push_back(f);
                } else if (ext == "m3u8") {
                    M3u8Opts o;
                    o.ext = "mp4";
                    o.m3u8_id = "hls";
                    o.fatal = false;
                    auto f2 = ctx.m3u8_formats(*ok, video_id, o);
                    for (auto& f : f2) fmts->as_array().push_back(f);
                } else {
                    Value fmt = Value::object({{"url", Value(*ok)}, {"format_id", Value(quality)}});
                    if (quality.size() > 1) {
                        if (auto h = str_to_int(quality.substr(0, quality.size() - 1)))
                            fmt.set("height", Value(static_cast<double>(*h)));
                    }
                    fmts->as_array().push_back(fmt);
                }
            }
        }
    }
    const Value* duration = info_dict.find("duration");
    if (!duration || duration->is_null()) {
        if (auto d = jstr(*video, "duration")) {
            if (auto pd = parse_duration(*d)) info_dict.set("duration", Value(*pd));
        }
    }
}
IE_CLASS(CDAIE, "CDA",
         R"(https?://(?:(?:(?:www|m)\.)?cda\.pl/video|ebd\.cda\.pl/[0-9]+x[0-9]+)/(?P<id>[0-9a-z]+))")
    std::string video_id = match_id(url).value_or("");
    auto webpage = ctx.webpage("https://www.cda.pl/video/" + video_id + "/vfilm", video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    if (webpage->find("Ten film jest dostępny dla użytkowników premium") != std::string::npos)
        throw ExtractorError("This video is only available for premium users", true);
    if (std::regex_search(*webpage, std::regex(R"(niedostępn[ey] w(?:&nbsp;|\s+)Twoim kraju\s*<)")))
        throw GeoRestrictedError("This video is not available in your country", {});
    std::optional<std::string> uploader = rx_group_opt(
        ctx, {R"(<span[^>]+itemprop=(["'])author\1[^>]*>\s*<span[^>]+itemprop=(["'])name\2[^>]*>(?P<uploader>[^<]+)</span>)",
              R"(<meta[^>]+itemprop=(["'])author\1[^>]*content=(["'])(?P<uploader>[^"']+)\2)"},
        *webpage, "uploader", "uploader");
    std::optional<std::string> rating = rx_group_opt(
        ctx, {R"(<(?:span|meta)[^>]+itemprop=(["'])ratingValue\1[^>]*>(?P<rating_value>[0-9.]+))",
              R"(<span[^>]+\bclass=["']rating["'][^>]*>(?P<rating_value>[0-9.]+))"},
        *webpage, "rating", "rating_value");
    Value info_dict = Value::object({});
    info_dict.set("id", Value(video_id));
    if (auto t = og_title(ctx, *webpage)) info_dict.set("title", Value(*t));
    {
        SearchOpts o = nonfatal_opts(ctx);
        if (auto d = html_search_meta({"og:description", "description"}, *webpage, std::nullopt, o))
            info_dict.set("description", Value(*d));
    }
    if (uploader) info_dict.set("uploader", Value(*uploader));
    if (rating) {
        Value rating_v(*rating);
        if (auto r = fnum_opt(&rating_v)) info_dict.set("average_rating", Value(*r));
    }
    if (auto th = og_thumbnail(ctx, *webpage)) info_dict.set("thumbnail", Value(*th));
    info_dict.set("formats", Value::array({}));
    info_dict.set("duration", Value());
    info_dict.set("age_limit", Value(0.0));
    Value ld_info = search_json_ld(*webpage, video_id, false);
    cda_extract_format(ctx, *webpage, video_id, info_dict, "default");
    {
        auto quality_links = findall_regex(
            R"RE(<a[^>]+data-quality="[^"]+"[^>]+href="([^"]+)"[^>]+class="quality-btn"[^>]*>([0-9]+p))RE",
            *webpage);
        for (const auto& m : quality_links) {
            if (m.size() < 3) continue;
            auto href = urljoin("https://www.cda.pl", m[1]);
            if (!href) continue;
            auto version_page = ctx.webpage(*href, video_id, false);
            if (!version_page) {
                if (ctx.warn) ctx.warn("Unable to download " + m[2] + " version information");
                continue;
            }
            cda_extract_format(ctx, *version_page, video_id, info_dict, m[2]);
        }
    }
    return merge_first(info_dict, ld_info);
IE_END

IE_CLASS(CDAFolderIE, "CDAFolder",
         R"(https?://(?:(?:www|m)\.)?cda\.pl/(?P<channel>[\w-]+)/folder/(?P<id>\d+))")
    auto [groups, pos] = match_valid_url(url);
    std::string channel = groups.count("channel") ? groups.at("channel") : "";
    std::string folder_id = groups.count("id") ? groups.at("id") : "";
    auto webpage = ctx.webpage(url, folder_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::optional<std::string> title = og_title(ctx, *webpage);
    Value entries = Value::array({});
    for (int page = 1; page < 100; ++page) {
        std::string page_url = "https://www.cda.pl/" + channel + "/folder/" + folder_id +
                               "/vfilm/" + std::to_string(page);
        auto page_html = ctx.webpage(page_url, folder_id, false);
        if (!page_html) break;
        auto items = findall_regex(R"RE(<a[^>]+href="/video/([0-9a-z]+)")RE", *page_html);
        for (const auto& m : items) {
            if (m.size() < 2) continue;
            entries.as_array().push_back(
                url_result("https://www.cda.pl/video/" + m[1], "CDA", m[1]));
        }
        if (items.size() < 36) break;
    }
    return playlist_result(entries, folder_id, title);
IE_END

// ---- onet.py: OnetBaseIE helpers + ClipRsIE + OnetIE + OnetMVPIE ----
// Deviation: OnetChannelIE and OnetPlIE (channel + pulsembed paths)
// are not ported (see header comment).
std::optional<std::string> onet_search_mvp_id(ExtractContext& ctx, const std::string& webpage,
                                              const std::string& video_id) {
    return rx_group_opt(ctx, {R"(id=(["'])mvp:(?P<id>.+?)\1)"}, webpage, "mvp id", "id");
}
Value onet_extract_from_id(ExtractContext& ctx, const std::string& video_id,
                           const std::optional<std::string>& webpage = std::nullopt) {
    auto response = ctx.json("http://qi.ckm.onetapi.pl/", video_id, true, std::nullopt,
                             {{"body[id]", video_id},
                              {"body[jsonrpc]", "2.0"},
                              {"body[method]", "get_asset_detail"},
                              {"body[params][ID_Publikacji]", video_id},
                              {"body[params][Service]", "www.onet.pl"},
                              {"content-type", "application/jsonp"},
                              {"x-onet-app", "player.front.onetapi.pl"}});
    if (!response) throw ExtractorError("Unable to download asset JSON");
    if (const Value* err = jget(*response, "error")) {
        if (auto msg = jstr(*err, "message"))
            throw ExtractorError("Onet said: " + *msg, true);
    }
    const Value* video = nullptr;
    if (const Value* result = jget(*response, "result")) video = jget(*result, "0");
    if (!video) throw ExtractorError("Unable to extract video data");
    std::vector<Value> formats;
    if (const Value* formats_v = jget(*video, "formats")) {
        if (formats_v->is_object()) {
            for (const auto& [format_type, formats_dict] : formats_v->as_object()) {
                if (!formats_dict.is_object()) continue;
                for (const auto& [format_id, format_list] : formats_dict.as_object()) {
                    if (!format_list.is_array()) continue;
                    for (const Value& f : format_list.as_array()) {
                        auto video_url = jstr(f, "url");
                        if (!video_url) continue;
                        auto ok = url_or_none(*video_url);
                        if (!ok) continue;
                        std::string ext = determine_ext(*ok).value_or("");
                        if (format_id.rfind("ism", 0) == 0) {
                            ManifestOpts o;
                            o.ism_id = "mss";
                            o.fatal = false;
                            auto fmts = ctx.ism_formats(*ok, video_id, o);
                            formats.insert(formats.end(), fmts.begin(), fmts.end());
                        } else if (ext == "mpd") {
                            ManifestOpts o;
                            o.mpd_id = "dash";
                            o.fatal = false;
                            auto fmts = ctx.mpd_formats(*ok, video_id, o);
                            formats.insert(formats.end(), fmts.begin(), fmts.end());
                        } else if (format_id.rfind("hls", 0) == 0) {
                            M3u8Opts o;
                            o.ext = "mp4";
                            o.entry_protocol = "m3u8_native";
                            o.m3u8_id = "hls";
                            o.fatal = false;
                            auto fmts = ctx.m3u8_formats(*ok, video_id, o);
                            formats.insert(formats.end(), fmts.begin(), fmts.end());
                        } else {
                            Value http_f = Value::object({
                                {"url", Value(*ok)},
                                {"format_id", Value(format_id)},
                            });
                            if (auto abr = fnum_opt(jget(f, "audio_bitrate")))
                                http_f.set("abr", Value(*abr));
                            if (format_type == "audio") {
                                http_f.set("vcodec", Value("none"));
                            } else {
                                if (auto h = jint_opt(jget(f, "vertical_resolution")))
                                    http_f.set("height", Value(static_cast<double>(*h)));
                                if (auto w = jint_opt(jget(f, "horizontal_resolution")))
                                    http_f.set("width", Value(static_cast<double>(*w)));
                                if (auto vbr = fnum_opt(jget(f, "video_bitrate")))
                                    http_f.set("vbr", Value(*vbr));
                            }
                            formats.push_back(http_f);
                        }
                    }
                }
            }
        }
    }
    const Value* meta = jget(*video, "meta");
    Value info = Value::object({});
    info.set("id", Value(video_id));
    Value fmts = Value::array({});
    for (auto& f : formats) fmts.as_array().push_back(f);
    info.set("formats", fmts);
    std::optional<std::string> title;
    std::optional<std::string> description;
    if (webpage) {
        title = og_title(ctx, *webpage);
        SearchOpts o = nonfatal_opts(ctx);
        description = html_search_meta({"og:description", "description"}, *webpage, std::nullopt, o);
    }
    if (!title && meta) title = jstr(*meta, "title");
    if (!description && meta) description = jstr(*meta, "description");
    if (title) info.set("title", Value(*title));
    if (description) info.set("description", Value(*description));
    if (meta) {
        std::optional<double> duration;
        if (auto d = fnum_opt(jget(*meta, "length"))) duration = *d;
        else if (auto d = fnum_opt(jget(*meta, "lenght"))) duration = *d;
        if (duration) info.set("duration", Value(*duration));
        if (auto d = jstr(*meta, "addDate")) {
            if (auto ts = parse_iso8601(*d, ' ')) info.set("timestamp", Value(static_cast<double>(*ts)));
        }
    }
    return info;
}
IE_CLASS(ClipRsIE, "ClipRs",
         R"(https?://(?:www\.)?clip\.rs/(?P<id>[^/]+)/\d+)")
    std::string display_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    auto mvp_id = onet_search_mvp_id(ctx, *webpage, display_id);
    if (!mvp_id) throw ExtractorError("Unable to extract mvp id");
    Value info = onet_extract_from_id(ctx, *mvp_id, webpage);
    info.set("display_id", Value(display_id));
    return info;
IE_END
IE_CLASS(OnetIE, "Onet",
         R"(https?://(?:(?:www\.)?onet\.tv|onet100\.vod\.pl)/[a-z]/[a-z]+/(?P<display_id>[0-9a-z-]+)/(?P<id>[0-9a-z]+))")
    auto [groups, pos] = match_valid_url(url);
    std::string display_id = groups.count("display_id") ? groups.at("display_id") : "";
    std::string video_id = groups.count("id") ? groups.at("id") : "";
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    auto mvp_id = onet_search_mvp_id(ctx, *webpage, display_id);
    if (!mvp_id) throw ExtractorError("Unable to extract mvp id");
    Value info = onet_extract_from_id(ctx, *mvp_id, webpage);
    info.set("id", Value(video_id));
    info.set("display_id", Value(display_id));
    return info;
IE_END
IE_CLASS(OnetMVPIE, "OnetMVP",
         R"(onetmvp:(?P<id>\d+\.\d+))")
    std::string video_id = match_id(url).value_or("");
    return onet_extract_from_id(ctx, video_id);
IE_END

}  // namespace

void register_group19_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out) {
    out.push_back(std::make_shared<BetIE>());
    out.push_back(std::make_shared<MTVIE>());
    out.push_back(std::make_shared<BoxIE>());
    out.push_back(std::make_shared<BrainPOPIE>());
    out.push_back(std::make_shared<BrainPOPJrIE>());
    out.push_back(std::make_shared<BrainPOPELLIE>());
    out.push_back(std::make_shared<BrainPOPEspIE>());
    out.push_back(std::make_shared<BrainPOPFrIE>());
    out.push_back(std::make_shared<BrainPOPIlIE>());
    out.push_back(std::make_shared<ABCIE>());
    out.push_back(std::make_shared<ABCIViewIE>());
    out.push_back(std::make_shared<ABCIViewShowSeriesIE>());
    out.push_back(std::make_shared<ADNIE>());
    out.push_back(std::make_shared<ADNSeasonIE>());
    out.push_back(std::make_shared<ClypIE>());
    out.push_back(std::make_shared<BuzzFeedIE>());
    out.push_back(std::make_shared<BYUtvIE>());
    out.push_back(std::make_shared<CanalAlphaIE>());
    out.push_back(std::make_shared<CanalplusIE>());
    out.push_back(std::make_shared<CloudyCDNIE>());
    out.push_back(std::make_shared<CrowdBunkerIE>());
    out.push_back(std::make_shared<CrowdBunkerChannelIE>());
    out.push_back(std::make_shared<ChilloutzoneIE>());
    out.push_back(std::make_shared<BundestagIE>());
    out.push_back(std::make_shared<CCCIE>());
    out.push_back(std::make_shared<CCCPlaylistIE>());
    out.push_back(std::make_shared<CPACIE>());
    out.push_back(std::make_shared<CPACPlaylistIE>());
    out.push_back(std::make_shared<BrilliantpalaElearnIE>());
    out.push_back(std::make_shared<BrilliantpalaClassesIE>());
    out.push_back(std::make_shared<CaracolTV>());
    out.push_back(std::make_shared<CoubIE>());
    out.push_back(std::make_shared<CCMAIE>());
    out.push_back(std::make_shared<CTVNewsIE>());
    out.push_back(std::make_shared<BibelTVVideoIE>());
    out.push_back(std::make_shared<BibelTVSeriesIE>());
    out.push_back(std::make_shared<BibelTVLiveIE>());
    out.push_back(std::make_shared<CuriosityStreamIE>());
    out.push_back(std::make_shared<CuriosityStreamCollectionsIE>());
    out.push_back(std::make_shared<CuriosityStreamSeriesIE>());
    out.push_back(std::make_shared<CSpanIE>());
    out.push_back(std::make_shared<CSpanCongressIE>());
    out.push_back(std::make_shared<CDAIE>());
    out.push_back(std::make_shared<CDAFolderIE>());
    out.push_back(std::make_shared<ClipRsIE>());
    out.push_back(std::make_shared<OnetIE>());
    out.push_back(std::make_shared<OnetMVPIE>());
}

}  // namespace ytdlp
