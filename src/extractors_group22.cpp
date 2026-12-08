// Site extractors, group 22: small standalone sites.
// See extractors_group22.hpp for the list and the deferred items.
#include "extractors_group22.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <openssl/evp.h>

#include "aes.hpp"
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
    // Python _html_search_regex strips HTML tags and unescapes entities.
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

// ---- JSON-LD (fixed copy: the group6/group11 pattern
// 'application/ld\\+json\\1' is double-escaped and never matches;
// this one uses a single backslash, like group21) ----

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

// Boilerplate for the common one-class-per-file extractors.
#define IE_CLASS(name, key, valid)                                    \
    class name : public InfoExtractor {                              \
    public:                                                          \
        std::string ie_key() const override { return key; }         \
        std::string valid_url() const override { return valid; }    \
        Value real_extract(const std::string& url, ExtractContext& ctx) override {

#define IE_END } };

}  // namespace

// ---- jixie.py ----
// JixieBaseIE._extract_data_from_jixie_id(display_id, video_id, webpage).
Value jixie_extract(ExtractContext& ctx, const std::string& display_id,
                    const std::string& video_id, const std::string& webpage) {
    auto j = download_json(ctx.fetch, "https://apidam.jixie.io/api/public/stream", display_id,
                           std::nullopt, true, std::nullopt, {},
                           {{"metadata", "full"}, {"video_id", video_id}});
    const Value* data = j ? j->find("data") : nullptr;
    if (!data || !data->is_object()) throw ExtractorError("Unable to extract jixie data");
    Value formats = Value::array({});
    Value subtitles = Value::object({});
    const Value* streams = data->find("streams");
    if (streams && streams->is_array()) {
        for (const auto& stream : streams->as_array()) {
            if (!stream.is_object()) continue;
            auto surl = jstr(stream, "url");
            if (!surl) continue;
            if (jstr(stream, "type") == "HLS") {
                M3u8Opts o;
                o.ext = "mp4";
                auto [fmts, subs] = ctx.m3u8_formats_and_subtitles(*surl, display_id, o);
                const Value* drm = data->find("drm");
                if (drm && !drm->is_null() && !(drm->is_bool() && !drm->as_bool())) {
                    for (auto& f : fmts) f.set("has_drm", Value(true));
                }
                for (auto& f : fmts) formats.as_array().push_back(f);
                merge_subs_into(subtitles, subs);
            } else {
                Value f = Value::object({{"url", Value(*surl)}, {"ext", Value("mp4")}});
                const Value* w = stream.find("width");
                if (w) f.set("width", *w);
                const Value* h = stream.find("height");
                if (h) f.set("height", *h);
                formats.as_array().push_back(f);
            }
        }
    }
    Value out = Value::object({{"id", Value(video_id)},
                               {"display_id", Value(display_id)},
                               {"formats", formats},
                               {"subtitles", subtitles}});
    const Value* title = data->find("title");
    std::optional<std::string> t;
    if (title && title->is_string() && !title->as_string().empty()) t = title->as_string();
    if (!t) t = og_search_title(webpage);
    if (t) out.set("title", Value(*t));
    const Value* meta = data->find("metadata");
    std::optional<std::string> desc;
    if (meta && meta->is_object()) {
        const Value* d = meta->find("description");
        if (d && d->is_string()) {
            auto c = clean_html(d->as_string());
            if (c) desc = c;
        }
    }
    if (!desc) {
        auto m = html_search_meta({"description", "og:description", "twitter:description"}, webpage,
                                  "description", SearchOpts{false});
        if (m) desc = m;
    }
    if (desc) out.set("description", Value(*desc));
    if (meta && meta->is_object()) {
        const Value* th = meta->find("thumbnails");
        if (th) out.set("thumbnails", *th);
        const Value* dur = meta->find("duration");
        if (dur) out.set("duration", num_or_null(float_or_none(*dur)));
        const Value* kw = meta->find("keywords");
        if (kw && kw->is_string() && !kw->as_string().empty()) {
            std::vector<std::string> tags;
            std::stringstream ss(kw->as_string());
            std::string tok;
            while (std::getline(ss, tok, ',')) tags.push_back(tok);
            out.set("tags", arr_from(tags));
        }
        const Value* cat = meta->find("categories");
        if (cat && cat->is_string() && !cat->as_string().empty()) {
            std::vector<std::string> cats;
            std::stringstream ss(cat->as_string());
            std::string tok;
            while (std::getline(ss, tok, ',')) cats.push_back(tok);
            out.set("categories", arr_from(cats));
        }
    }
    const Value* owner = data->find("owner_id");
    if (owner) out.set("uploader_id", *owner);
    return out;
}

IE_CLASS(KompasVideoIE, "KompasVideo",
         R"RE(https?://video\.kompas\.com/\w+/(?P<id>\d+)/(?P<slug>[\w-]+))RE")
    auto [named, groups] = match_valid_url(url);
    std::string video_id = named.count("id") ? named.at("id") : "";
    std::string display_id = named.count("slug") ? named.at("slug") : "";
    auto webpage = ctx.webpage(url, display_id);
    return jixie_extract(ctx, display_id, video_id, webpage.value_or(""));
IE_END

// ---- medialaan.py ----
class MedialaanBaseIE : public InfoExtractor {
public:
    Value extract_from_mychannels_api(ExtractContext& ctx, const std::string& mychannels_id) {
        auto webpage = ctx.webpage("https://mychannels.video/embed/" + mychannels_id, mychannels_id);
        Value brand_config = search_json(R"(window\.mychannels\.brand_config\s*=)", webpage,
                                         "brand config", mychannels_id);
        std::string brand = "";
        if (brand_config.is_object()) {
            auto b = jstr(brand_config, "brand");
            if (b) brand = *b;
        }
        auto response = download_json(
            ctx.fetch, "https://api.mychannels.world/v1/embed/video/" + mychannels_id,
            mychannels_id, std::nullopt, true, std::nullopt, {{"X-Mychannels-Brand", brand}});
        if (!response || !response->is_object())
            throw ExtractorError("Unable to extract mychannels data");
        Value formats = Value::array({});
        const Value* streams = response->find("streams");
        if (streams && streams->is_array()) {
            for (const auto& stream : streams->as_array()) {
                if (!stream.is_object()) continue;
                auto surl = jstr(stream, "url");
                if (!surl || surl->empty()) continue;
                if (determine_ext(*surl) == "m3u8") {
                    M3u8Opts o;
                    o.ext = "mp4";
                    o.m3u8_id = "hls";
                    o.fatal = false;
                    for (auto& f : ctx.m3u8_formats(*surl, mychannels_id, o))
                        formats.as_array().push_back(f);
                } else {
                    Value f = Value::object({{"url", Value(*surl)},
                                             {"ext", Value(determine_ext(*surl).value_or(""))}});
                    auto q = jstr(stream, "quality");
                    if (q) {
                        f.set("format_id", Value(*q));
                        auto res = parse_resolution(*q);
                        for (auto& kv : res) f.set(kv.first, Value(static_cast<double>(kv.second)));
                    }
                    formats.as_array().push_back(f);
                }
            }
        }
        Value out = Value::object({{"id", Value(mychannels_id)}, {"formats", formats}});
        auto set_str = [&out](const char* key, const std::optional<std::string>& v) {
            if (v && !v->empty()) out.set(key, Value(*v));
        };
        // traverse_obj(response, {...}) for the scalar fields.
        if (auto t = jstr(*response, "title")) {
            auto c = clean_html(*t);
            if (c) out.set("title", Value(*c));
        }
        if (auto d = jstr(*response, "description")) {
            auto c = clean_html(*d);
            if (c && !c->empty()) out.set("description", Value(*c));
        }
        const Value* dur = response->find("durationMs");
        if (dur) {
            auto v = int_or_none(*dur, 1000);
            if (v && *v >= 0) out.set("duration", Value(static_cast<double>(*v)));
        }
        const Value* genre = response->find("genre");
        if (genre && genre->is_object()) {
            auto gt = jstr(*genre, "title");
            if (gt) out.set("genres", arr_from({*gt}));
        }
        const Value* live = response->find("live");
        if (live && live->is_bool()) out.set("is_live", Value(live->as_bool()));
        const Value* pub = response->find("publicationTimestampMs");
        if (pub) {
            auto v = int_or_none(*pub, 1000);
            if (v) out.set("release_timestamp", Value(static_cast<double>(*v)));
        }
        const Value* tags = response->find("tags");
        if (tags && tags->is_array()) {
            std::vector<std::string> ts;
            for (const auto& t : tags->as_array()) {
                auto s = jstr(t, "title");
                if (s) ts.push_back(*s);
            }
            if (!ts.empty()) out.set("tags", arr_from(ts));
        }
        const Value* image = response->find("image");
        if (image && image->is_object()) {
            auto bu = jstr(*image, "baseUrl");
            if (bu) {
                auto u = url_or_none(*bu);
                if (u) out.set("thumbnail", Value(*u));
            }
        }
        auto sub = [&out, &response](const char* section, const char* k1, const char* k2) {
            const Value* s = response->find(section);
            if (!s || !s->is_object()) return;
            auto v1 = jstr(*s, "title");
            if (v1) {
                auto c = clean_html(*v1);
                if (c) out.set(k1, Value(*c));
            }
            const Value* idv = s->find("id");
            if (idv) {
                auto s2 = str_or_none(*idv);
                if (s2) out.set(k2, Value(*s2));
            }
        };
        sub("channel", "channel", "channel_id");
        sub("organisation", "uploader", "uploader_id");
        sub("show", "series", "series_id");
        return out;
    }
};

class MedialaanIE : public MedialaanBaseIE {
public:
    std::string ie_key() const override { return "Medialaan"; }
    std::string valid_url() const override {
        return R"RE(https?://(?:(?:embed\.)?mychannels\.video/embed/|embed\.mychannels\.video/(?:s(?:dk|cript)/)?production/|(?:www\.)?(?:(?:7sur7|demorgen|hln|joe|qmusic)\.be|(?:[abe]d|bndestem|destentor|gelderlander|pzc|tubantia|volkskrant)\.nl)/videos?/(?:[^/?#]+/)*[^/?&#]+(?:-|~p))(?P<id>\d+))RE";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        return extract_from_mychannels_api(ctx, match_id(url).value_or(""));
    }
};

class VTMIE : public MedialaanBaseIE {
public:
    std::string ie_key() const override { return "VTM"; }
    std::string valid_url() const override {
        return R"RE(https?://(?:www\.)?vtm\.be/[^/?#]+~v(?P<id>[\da-f]{8}(?:-[\da-f]{4}){3}-[\da-f]{12}))RE";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        // Python _real_initialize raises login-required without an authId
        // cookie; the injected fetcher has no cookie jar, so the check is
        // skipped here (deviation, see README).
        std::string video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        Value apollo = search_json(R"(window\.__APOLLO_STATE__\s*=)", webpage, "apollo state",
                                   video_id);
        std::string key = "Video:{\"uuid\":\"" + video_id + "\"}";
        const Value* entry = apollo.is_object() ? apollo.find(key) : nullptr;
        const Value* mc = entry ? entry->find("myChannelsVideo") : nullptr;
        if (!mc) throw ExtractorError("Unable to extract mychannels ID");
        std::string mychannels_id;
        if (mc->is_string()) mychannels_id = mc->as_string();
        else if (mc->is_number()) mychannels_id = std::to_string(static_cast<long long>(mc->as_number()));
        else throw ExtractorError("Unable to extract mychannels ID");
        return extract_from_mychannels_api(ctx, mychannels_id);
    }
};

// ---- radiocanada.py ----
class RadioCanadaIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "RadioCanada"; }
    std::string valid_url() const override {
        return R"RE((?:radiocanada:|https?://ici\.radio-canada\.ca/widgets/mediaconsole/)(?P<app_code>[^:/]+)[:/](?P<id>[0-9]+))RE";
    }
    std::optional<Value> call_api(ExtractContext& ctx, const std::string& path,
                                  const std::optional<std::string>& video_id,
                                  const std::optional<std::string>& app_code,
                                  std::map<std::string, std::string> query = {}) {
        query["client_key"] = "773aea60-0e80-41bb-9c7f-e6d7c3ad17fb";
        query["output"] = "json";
        if (video_id) {
            query["appCode"] = app_code.value_or("");
            query["idMedia"] = *video_id;
        }
        // _access_token is None upstream; no access_token is sent.
        // The 401/422 error-body branch needs the HTTP error body, which
        // the injected fetcher does not carry; a failed download throws.
        return download_json(ctx.fetch, "https://services.radio-canada.ca/media/" + path,
                             video_id, std::nullopt, true, std::nullopt, {}, query);
    }
    std::optional<std::string> get_meta(const Value& metas, const std::string& name) {
        if (!metas.is_array()) return std::nullopt;
        for (const auto& m : metas.as_array()) {
            if (!m.is_object()) continue;
            if (jstr(m, "name") == name) {
                auto t = jstr(m, "text");
                if (t && !t->empty()) return t;
            }
        }
        return std::nullopt;
    }
    Value extract_info(ExtractContext& ctx, const std::string& app_code,
                       const std::string& video_id) {
        auto meta_j = call_api(ctx, "meta/v1/index.ashx", video_id, app_code);
        const Value* metas = meta_j ? meta_j->find("Metas") : nullptr;
        Value metas_v = metas ? *metas : Value::array({});
        if (get_meta(metas_v, "protectionType") && ctx.warn)
            ctx.warn("This video is probably DRM protected.");
        std::map<std::string, std::string> q = {{"connectionType", "hd"},
                                                {"deviceType", "ipad"},
                                                {"multibitrate", "true"}};
        auto v_data = call_api(ctx, "validation/v2/", video_id, app_code, q);
        auto v_url = v_data ? jstr(*v_data, "url") : std::nullopt;
        if (!v_url) {
            std::string error = v_data ? (jstr(*v_data, "message").value_or("")) : "";
            if (error == "Le contenu sélectionné n'est pas disponible dans votre pays")
                throw GeoRestrictedError(error);
            if (error == "Le contenu sélectionné est disponible seulement en premium")
                throw ExtractorError(error, true);
            throw ExtractorError("RadioCanada said: " + error, true);
        }
        M3u8Opts o;
        o.ext = "mp4";
        Value formats = Value::array({});
        for (auto& f : ctx.m3u8_formats(*v_url, video_id, o)) formats.as_array().push_back(f);
        Value subtitles = Value::object({});
        auto cc = get_meta(metas_v, "closedCaption");
        if (!cc) cc = get_meta(metas_v, "closedCaptionHTML5");
        if (cc) {
            Value entry = Value::object(
                {{"url", Value(*cc)},
                 {"ext", Value(determine_ext(*cc, "vtt").value_or("vtt"))}});
            subtitles.set("fr", Value::array({entry}));
        }
        Value out = Value::object({{"id", Value(video_id)}, {"formats", formats},
                                   {"subtitles", subtitles}});
        auto set_s = [&out](const char* k, const std::optional<std::string>& v) {
            if (v) out.set(k, Value(*v));
        };
        auto title = get_meta(metas_v, "Title");
        if (!title) title = get_meta(metas_v, "AV-nomEmission");
        set_s("title", title);
        auto desc = get_meta(metas_v, "Description");
        if (!desc) desc = get_meta(metas_v, "ShortDescription");
        set_s("description", desc);
        auto thumb = get_meta(metas_v, "imageHR");
        if (!thumb) thumb = get_meta(metas_v, "imageMR");
        if (!thumb) thumb = get_meta(metas_v, "imageBR");
        set_s("thumbnail", thumb);
        auto len = get_meta(metas_v, "length");
        if (len) {
            auto v = int_or_none(Value(*len));
            if (v) out.set("duration", Value(static_cast<double>(*v)));
        }
        set_s("series", get_meta(metas_v, "Emission"));
        auto season = get_meta(metas_v, "SrcSaison");
        if (season) {
            auto v = int_or_none(Value(*season));
            if (v) out.set("season_number", Value(static_cast<double>(*v)));
        }
        auto ep = get_meta(metas_v, "SrcEpisode");
        if (ep) {
            auto v = int_or_none(Value(*ep));
            if (v) out.set("episode_number", Value(static_cast<double>(*v)));
        }
        auto date = get_meta(metas_v, "Date");
        if (date) {
            auto d = unified_strdate(*date);
            if (d) out.set("upload_date", Value(*d));
        }
        return out;
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [named, groups] = match_valid_url(url);
        std::string app_code = named.count("app_code") ? named.at("app_code") : "";
        std::string id = named.count("id") ? named.at("id") : "";
        return extract_info(ctx, app_code, id);
    }
};

IE_CLASS(RadioCanadaAudioVideoIE, "RadioCanadaAudioVideo",
         R"RE(https?://ici\.radio-canada\.ca/([^/]+/)*media-(?P<id>[0-9]+))RE")
    return url_result("radiocanada:medianet:" + match_id(url).value_or(""));
IE_END

// ---- toutv.py ----
class TouTvIE : public RadioCanadaIE {
public:
    std::string ie_key() const override { return "TouTv"; }
    std::string valid_url() const override {
        return R"RE(https?://ici\.tou\.tv/(?P<id>[a-zA-Z0-9_-]+(?:/S[0-9]+[EC][0-9]+)?))RE";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        // _perform_login is only used with credentials; not ported.
        std::string path = match_id(url).value_or("");
        auto metadata = download_json(
            ctx.fetch, "https://services.radio-canada.ca/toutv/presentation/" + path, path,
            std::nullopt, true, std::nullopt, {},
            {{"client_key", "90505c8d-9c34-4f34-8da1-3a85bdc6d4f4"},
             {"device", "web"},
             {"version", "4"}});
        if (!metadata || !metadata->is_object())
            throw ExtractorError("Unable to extract toutv data");
        const Value* drm = metadata->find("IsDrm");
        if (drm && drm->is_bool() && drm->as_bool()) {
            bool allow = false;
            const Value* p = ctx.params.find("allow_unplayable_formats");
            if (p && p->is_bool()) allow = p->as_bool();
            if (!allow && ctx.warn) ctx.warn("This video is probably DRM protected.");
        }
        std::string video_id = jstr_or_num(*metadata, "IdMedia").value_or("");
        const Value* details = metadata->find("Details");
        Value first = Value::object({{"id", Value(video_id)}});
        if (details && details->is_object()) {
            auto set_s = [&first](const char* k, const Value* v) {
                if (v && v->is_string()) first.set(k, *v);
            };
            set_s("title", details->find("OriginalTitle"));
            set_s("description", details->find("Description"));
            set_s("thumbnail", details->find("ImageUrl"));
            const Value* len = details->find("LengthInSeconds");
            if (len) {
                auto v = int_or_none(*len);
                if (v) first.set("duration", Value(static_cast<double>(*v)));
            }
        }
        auto set_meta = [&first, &metadata](const char* k, const char* src) {
            const Value* v = metadata->find(src);
            if (v && v->is_string()) first.set(k, *v);
        };
        set_meta("series", "ProgramTitle");
        set_meta("season", "SeasonTitle");
        set_meta("episode", "EpisodeTitle");
        auto set_int = [&first, &metadata](const char* k, const char* src) {
            const Value* v = metadata->find(src);
            if (v) {
                auto n = int_or_none(*v);
                if (n) first.set(k, Value(static_cast<double>(*n)));
            }
        };
        set_int("season_number", "SeasonNumber");
        set_int("episode_number", "EpisodeNumber");
        std::string app_code = jstr(*metadata, "AppCode").value_or("toutv");
        return merge_dicts({first, extract_info(ctx, app_code, video_id)});
    }
};

// ---- popcorntimes.py ----
IE_CLASS(PopcorntimesIE, "Popcorntimes",
         R"RE(https?://popcorntimes\.tv/[^/]+/m/(?P<id>[^/]+)/(?P<display_id>[^/?#&]+))RE")
    auto [named, groups] = match_valid_url(url);
    std::string video_id = named.count("id") ? named.at("id") : "";
    std::string display_id = named.count("display_id") ? named.at("display_id") : "";
    std::string webpage = ctx.webpage(url, display_id).value_or("");
    auto title = rx_opt(ctx, {R"RE(<h1>([^<]+))RE"}, webpage, "title");
    if (!title) {
        title = html_search_meta({"ya:ovs:original_name"}, webpage, "title", SearchOpts{});
    }
    std::string loc = rx_group_opt(
        ctx, {R"RE(PCTMLOC\s*=\s*(["'])(?P<value>.*?)\1)RE"}, webpage, "loc", "value")
                          .value_or("");
    // ROT13, letters only (Python: chr(ord(c) + 13) with wraparound).
    std::string loc_b64;
    for (char c : loc) {
        int o = static_cast<unsigned char>(c);
        if ((o >= 'a' && o <= 'z') || (o >= 'A' && o <= 'Z')) {
            int upper = o <= 'Z' ? 'Z' : 'z';
            o += 13;
            if (upper < o) o -= 26;
        }
        loc_b64 += static_cast<char>(o);
    }
    std::string video_url = base64_decode_str(loc_b64);
    auto description = html_rx_opt(
        ctx, {R"RE((?s)<div[^>]+class=["']pt-movie-desc[^>]+>(.+?)</div>)RE"}, webpage, "description");
    auto thumbnail = rx_group_opt(
        ctx, {R"RE(<img[^>]+class=["']video-preview[^>]+\bsrc=(["'])(?P<value>.*?)\1)RE"},
        webpage, "thumbnail", "value");
    if (!thumbnail) thumbnail = og_search_thumbnail(webpage, SearchOpts{false});
    auto creator = html_search_meta({"video:director"}, webpage, "creator", SearchOpts{false});
    auto release_date = html_search_meta({"video:release_date"}, webpage, "release date",
                                         SearchOpts{false});
    if (release_date) release_date->erase(
        std::remove(release_date->begin(), release_date->end(), '-'), release_date->end());
    auto int_meta = [&](const char* name) -> std::optional<long long> {
        auto v = html_search_meta({name}, webpage, name, SearchOpts{false});
        if (!v) return std::nullopt;
        return int_or_none(Value(*v));
    };
    Value out = Value::object(
        {{"id", Value(video_id)},
         {"display_id", Value(display_id)},
         {"url", Value(video_url)},
         {"http_headers", Value::object({{"Referer", Value(url)}})}});
    if (title) out.set("title", Value(*title));
    if (description) out.set("description", Value(*description));
    if (thumbnail) out.set("thumbnail", Value(*thumbnail));
    if (creator) out.set("creator", Value(*creator));
    if (release_date) out.set("release_date", Value(*release_date));
    if (auto v = int_meta("video:duration")) out.set("duration", Value(static_cast<double>(*v)));
    if (auto v = int_meta("ya:ovs:bitrate")) out.set("tbr", Value(static_cast<double>(*v)));
    if (auto v = int_meta("og:video:width")) out.set("width", Value(static_cast<double>(*v)));
    if (auto v = int_meta("og:video:height")) out.set("height", Value(static_cast<double>(*v)));
    return out;
IE_END

// ---- nzonscreen.py ----
IE_CLASS(NZOnScreenIE, "NZOnScreen",
         R"RE(https?://www\.nzonscreen\.com/title/(?P<id>[^/?#]+))RE")
    std::string video_id = match_id(url).value_or("");
    std::string webpage = ctx.webpage(url, video_id).value_or("");
    auto cfg_str = html_rx_opt(ctx, {R"RE(data-video-config='([^']+)')RE"}, webpage, "media data");
    if (!cfg_str) throw RegexNotFoundError("Unable to extract media data");
    auto playlist = parse_json_ie(*cfg_str, video_id);
    if (!playlist || !playlist->is_object()) throw ExtractorError("Unable to parse media data");
    Value formats = Value::array({});
    const Value* h264 = playlist->find("h264");
    int quality = 0;
    for (auto [id_, key] : std::vector<std::pair<std::string, std::string>>{
             {"lo", "lo_res"}, {"hi", "hi_res"}}) {
        const Value* u = h264 ? h264->find(key) : nullptr;
        if (u && u->is_string()) {
            auto uu = url_or_none(u->as_string());
            if (uu) {
                Value f = Value::object({{"url", Value(*uu)},
                                         {"format_id", Value(id_)},
                                         {"ext", Value("mp4")},
                                         {"quality", Value(static_cast<double>(quality))}});
                if (id_ == "hi") {
                    const Value* h = playlist->find("height");
                    if (h) {
                        auto v = int_or_none(*h);
                        if (v) f.set("height", Value(static_cast<double>(*v)));
                    }
                    const Value* w = playlist->find("width");
                    if (w) {
                        auto v = int_or_none(*w);
                        if (v) f.set("width", Value(static_cast<double>(*v)));
                    }
                }
                const Value* mb = h264->find(id_ + "_res_mb");
                if (mb) {
                    // Python quirk: float_or_none(mb, invscale=1024**2) divides.
                    auto fv = float_or_none(*mb, 1, 1048576);
                    if (fv) f.set("filesize_approx", Value(*fv));
                }
                formats.as_array().push_back(f);
            }
        }
        ++quality;
    }
    Value out = Value::object(
        {{"id", Value(jstr_or_num(*playlist, "uuid").value_or(""))},
         {"display_id", Value(video_id)},
         {"formats", formats},
         {"http_headers",
          Value::object({{"Referer", Value("https://www.nzonscreen.com/")},
                         {"Origin", Value("https://www.nzonscreen.com/")}})}});
    auto strip_s = [](const Value* v) -> std::optional<std::string> {
        if (!v || !v->is_string()) return std::nullopt;
        return strip_or_none(v->as_string());
    };
    if (auto t = strip_s(playlist->find("label"))) out.set("title", Value(*t));
    if (auto d = strip_s(playlist->find("description"))) out.set("description", Value(*d));
    auto html_title = html_extract_title(webpage, "title", SearchOpts{false});
    std::optional<std::string> og_title = og_search_title(webpage, SearchOpts{false});
    std::string alt = html_title.value_or(og_title.value_or(""));
    alt = remove_end(alt, " | NZ On Screen");
    if (auto a = strip_or_none(alt)) out.set("alt_title", Value(*a));
    const Value* thumb = playlist->find("thumbnail");
    if (thumb && thumb->is_object()) {
        auto p = jstr(*thumb, "path");
        if (p) out.set("thumbnail", Value(*p));
    }
    const Value* dur = playlist->find("duration");
    if (dur) {
        auto v = float_or_none(*dur);
        if (v) out.set("duration", Value(*v));
    }
    return out;
IE_END

// ---- pinkbike.py ----
IE_CLASS(PinkbikeIE, "Pinkbike",
         R"RE(https?://(?:(?:www\.)?pinkbike\.com/video/|es\.pinkbike\.org/i/kvid/kvid-y5\.swf\?id=)(?P<id>[0-9]+))RE")
    std::string video_id = match_id(url).value_or("");
    std::string webpage = ctx.webpage("http://www.pinkbike.com/video/" + video_id, video_id)
                              .value_or("");
    Value formats = Value::array({});
    for (auto& m : findall_regex(
             R"RE(data-quality=((?:\\)?["'])(.+?)\1[^>]+src=\1(.+?)\1)RE", webpage)) {
        if (m.size() < 4) continue;
        std::string format_id = m[2];
        Value f = Value::object({{"url", Value(m[3])}, {"format_id", Value(format_id)}});
        auto h = rx_opt(ctx, {R"RE(^(\d+)[pP]$)RE"}, format_id, "height");
        if (h) {
            auto hv = int_or_none(Value(*h));
            if (hv) f.set("height", Value(static_cast<double>(*hv)));
        }
        formats.as_array().push_back(f);
    }
    std::string title =
        remove_end(og_search_title(webpage, SearchOpts{false}).value_or(""), " Video - Pinkbike");
    auto description = html_rx_opt(
        ctx, {R"RE((?s)id="media-description"[^>]*>(.+?)<)RE"}, webpage, "description");
    if (!description) {
        auto ogd = og_search_description(webpage, SearchOpts{false});
        if (ogd) description = remove_start(*ogd, title + ". ");
    }
    auto duration = int_or_none(Value(html_search_meta({"video:duration"}, webpage, "duration",
                                                       SearchOpts{false})
                                        .value_or("")));
    auto uploader = rx_opt(ctx, {R"RE(<a[^>]+\brel=["']author[^>]+>([^<]+))RE"}, webpage,
                           "uploader");
    auto upload_date_raw = rx_opt(
        ctx, {R"RE(class="fullTime"[^>]+title="([^"]+)")RE"}, webpage, "upload date");
    auto location = html_rx_opt(ctx, {R"RE((?s)<dt>Location</dt>\s*<dd>(.+?)<)RE"}, webpage,
                                "location");
    auto extract_count = [&](const std::string& label) -> std::optional<long long> {
        auto v = rx_opt(ctx,
                        {R"RE(<span[^>]+class="stat-num"[^>]*>([\d,.]+)</span>\s*<span[^>]+class="stat-label"[^>]*>)RE" +
                         label},
                        webpage, label);
        if (!v) return std::nullopt;
        return str_to_int(*v);
    };
    Value out = Value::object({{"id", Value(video_id)},
                               {"title", Value(title)},
                               {"formats", formats}});
    if (description) out.set("description", Value(*description));
    if (auto t = og_search_thumbnail(webpage, SearchOpts{false})) out.set("thumbnail", Value(*t));
    if (duration) out.set("duration", Value(static_cast<double>(*duration)));
    if (upload_date_raw) {
        auto d = unified_strdate(*upload_date_raw);
        if (d) out.set("upload_date", Value(*d));
    }
    if (uploader) out.set("uploader", Value(*uploader));
    if (location) out.set("location", Value(*location));
    if (auto v = extract_count("Views")) out.set("view_count", Value(static_cast<double>(*v)));
    if (auto v = extract_count("Comments"))
        out.set("comment_count", Value(static_cast<double>(*v)));
    return out;
IE_END

// ---- on24.py ----
IE_CLASS(On24IE, "On24",
         R"RE(https?://event\.on24\.com/(?:wcc/r/\d{7}/[0-9A-F]{32}|eventRegistration/console/(?:EventConsoleApollo\.jsp|apollox/mainEvent/?)\?(?:[^#]*&)?eventid=\d{7}&(?:[^#]+&)?key=[0-9A-F]{32}|eventRegistration/EventLobbyServlet/?\?(?:[^#]*&)?eventid=\d{7}&(?:[^#]+&)?key=[0-9A-F]{32}))RE")
    SearchOpts o;
    o.fatal = false;
    o.warn = ctx.warn;
    auto g = search_regex_groups(
        {R"RE(wcc/r/(?P<id>\d{7})/(?P<key>[0-9A-F]{32}))RE",
         R"RE(eventid=(?P<id>\d{7})&(?:[^#]+&)?key=(?P<key>[0-9A-F]{32}))RE"},
        url, "event", {"id", "key"}, o);
    if (!g || !g->is_array() || g->as_array().size() != 2)
        throw ExtractorError("Unable to extract event id/key");
    std::string event_id = g->as_array()[0].as_string();
    std::string event_key = g->as_array()[1].as_string();
    auto event_data = download_json(
        ctx.fetch, "https://event.on24.com/apic/utilApp/EventConsoleCachedServlet", event_id,
        std::nullopt, true, std::nullopt, {},
        {{"eventId", event_id},
         {"displayProfile", "player"},
         {"key", event_key},
         {"contentType", "A"}});
    if (!event_data || !event_data->is_object())
        throw ExtractorError("Unable to extract event data");
    const Value* pli = event_data->find("presentationLogInfo");
    if (pli && pli->is_object()) {
        auto eid = jstr_or_num(*pli, "eventid");
        if (eid && !eid->empty()) event_id = *eid;
    }
    auto language = jstr(*event_data, "localelanguagecode");
    Value formats = Value::array({});
    const Value* media = event_data->find("mediaUrlInfo");
    if (media && media->is_array()) {
        for (const auto& m : media->as_array()) {
            if (!m.is_object()) continue;
            auto murl = jstr(m, "url");
            if (!murl) continue;
            std::string media_url = urljoin("https://event.on24.com/media/news/corporatevideo/events/",
                                              *murl)
                                          .value_or("");
            if (media_url.empty()) continue;
            auto code = jstr(m, "code");
            if (code == "fhvideo1") {
                Value f = Value::object({{"format_id", Value("video")},
                                         {"url", Value(media_url)},
                                         {"ext", Value("mp4")},
                                         {"vcodec", Value("avc1.640020")},
                                         {"acodec", Value("mp4a.40.2")}});
                if (language) f.set("language", Value(*language));
                formats.as_array().push_back(f);
            } else if (code == "audio") {
                Value f = Value::object({{"format_id", Value("audio")},
                                         {"url", Value(media_url)},
                                         {"ext", Value("wav")},
                                         {"vcodec", Value("none")},
                                         {"acodec", Value("wav")}});
                if (language) f.set("language", Value(*language));
                formats.as_array().push_back(f);
            }
        }
    }
    Value out = Value::object(
        {{"id", Value(event_id)},
         {"formats", formats},
         {"webpage_url", Value("https://event.on24.com/wcc/r/" + event_id + "/" + event_key)}});
    if (auto t = jstr(*event_data, "description")) {
        auto s = strip_or_none(*t);
        if (s) out.set("title", Value(*s));
    }
    const Value* session = event_data->find("session");
    if (session && session->is_object()) {
        const Value* sd = session->find("startdate");
        if (sd) {
            auto v = int_or_none(*sd, 1000);
            if (v) out.set("timestamp", Value(static_cast<double>(*v)));
        }
    }
    const Value* rc = event_data->find("registrantcount");
    if (rc) out.set("view_count", *rc);
    return out;
IE_END

// ---- mzaalo.py ----
IE_CLASS(MzaaloIE, "Mzaalo",
         R"RE((?i)https?://(?:www\.)?mzaalo\.com/(?:play|watch)/(?P<type>movie|original|clip)/(?P<id>[a-f0-9-]+)/[\w-]+)RE")
    auto [named, groups] = match_valid_url(url);
    std::string video_id = named.count("id") ? named.at("id") : "";
    std::string type_ = named.count("type") ? named.at("type") : "";
    std::string type_lower = type_;
    for (auto& c : type_lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    std::string path;
    if (type_lower == "clip") {
        path = "partner/streamurl?&assetId=" + video_id + "&getClipDetails=YES";
    } else {
        std::string up = type_;
        for (auto& c : up) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        path = "api/v2/player/details?assetType=" + up + "&assetId=" + video_id;
    }
    auto j = download_json(
        ctx.fetch, "https://production.mzaalo.com/platform/" + path, video_id, std::nullopt,
        true, std::nullopt, {{"Ocp-Apim-Subscription-Key", "1d0caac2702049b89a305929fdf4cbae"}});
    const Value* data = j ? j->find("data") : nullptr;
    if (!data || !data->is_object()) throw ExtractorError("Unable to extract mzaalo data");
    auto stream_url = jstr(*data, "streamURL");
    if (!stream_url) throw ExtractorError("Unable to extract stream URL");
    Value formats = Value::array({});
    for (auto& f : ctx.m3u8_formats(*stream_url, video_id)) formats.as_array().push_back(f);
    Value subtitles = Value::object({});
    const Value* subs = data->find("subtitles");
    if (subs && subs->is_object()) {
        for (const auto& kv : subs->as_object()) {
            if (kv.second.is_string()) {
                auto u = url_or_none(kv.second.as_string());
                if (u) {
                    subtitles.set(kv.first,
                                  Value::array({Value::object(
                                      {{"url", Value(*u)}, {"ext", Value("vtt")}})}));
                }
            }
        }
    }
    std::optional<std::string> lang;
    const Value* lang_v = data->find("language");
    if (lang_v && lang_v->is_string()) {
        lang = lang_v->as_string();
        for (auto& c : *lang) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    if (lang) {
        for (auto& f : formats.as_array()) f.set("language", Value(*lang));
    }
    Value out = Value::object({{"id", Value(video_id)}, {"formats", formats},
                               {"subtitles", subtitles}});
    if (auto t = jstr(*data, "title")) out.set("title", Value(*t));
    if (auto d = jstr(*data, "description")) out.set("description", Value(*d));
    const Value* dur = data->find("duration");
    if (dur) {
        auto v = parse_duration(*dur);
        if (v) out.set("duration", Value(*v));
    }
    const Value* mr = data->find("maturity_rating");
    if (mr) {
        auto v = parse_age_limit(*mr);
        if (v) out.set("age_limit", Value(static_cast<double>(*v)));
    }
    // Python: ('images', ..., {'url': {url_or_none}}) applies url_or_none
    // to each image value itself, not to image['url']: string images yield
    // {'url': ...}, object images yield nothing and the key is dropped.
    const Value* images = data->find("images");
    if (images && images->is_array()) {
        Value thumbs = Value::array({});
        for (const auto& img : images->as_array()) {
            if (img.is_string()) {
                auto uu = url_or_none(img.as_string());
                if (uu) thumbs.as_array().push_back(Value::object({{"url", Value(*uu)}}));
            }
        }
        if (!thumbs.as_array().empty()) out.set("thumbnails", thumbs);
    }
    const Value* genre = data->find("genre");
    if (genre && genre->is_array()) {
        std::vector<std::string> cats;
        for (const auto& g : genre->as_array()) {
            if (g.is_string()) cats.push_back(g.as_string());
        }
        if (!cats.empty()) out.set("categories", arr_from(cats));
    }
    return out;
IE_END

// ---- expressen.py ----
IE_CLASS(ExpressenIE, "Expressen",
         R"RE(https?://(?:www\.)?(?:expressen|di)\.se/(?:(?:tvspelare/video|video-?player/embed)/)?(?:tv|nyheter)/(?:[^/?#]+/)*(?P<id>[^/?#&]+))RE")
    std::string display_id = match_id(url).value_or("");
    std::string webpage = ctx.webpage(url, display_id).value_or("");
    auto extract_data = [&](const std::string& name) -> Value {
        auto s = rx_group_opt(ctx, {"data-" + name + R"RE(=(["'])(?P<value>.*?)\1)RE"},
                              webpage, "info", "value");
        if (!s) throw RegexNotFoundError("Unable to extract info");
        auto v = parse_json_ie(unescape_html(*s), display_id);
        if (!v) throw ExtractorError("Unable to parse info");
        return *v;
    };
    Value info = extract_data("video-tracking-info");
    std::string video_id = jstr(info, "contentId").value_or("");
    Value data = extract_data("article-data");
    std::string stream = jstr(data, "stream").value_or("");
    Value formats = Value::array({});
    if (determine_ext(stream) == "m3u8") {
        M3u8Opts o;
        o.ext = "mp4";
        o.entry_protocol = "m3u8_native";
        o.m3u8_id = "hls";
        for (auto& f : ctx.m3u8_formats(stream, display_id, o)) formats.as_array().push_back(f);
    } else {
        formats.as_array().push_back(Value::object({{"url", Value(stream)}}));
    }
    Value out = Value::object({{"id", Value(video_id)},
                               {"display_id", Value(display_id)},
                               {"formats", formats}});
    auto title = jstr(info, "titleRaw");
    if (!title) title = jstr(data, "title");
    if (title) out.set("title", Value(*title));
    if (auto d = jstr(info, "descriptionRaw")) out.set("description", Value(*d));
    auto thumb = jstr(info, "socialMediaImage");
    if (!thumb) thumb = jstr(data, "image");
    if (thumb) out.set("thumbnail", Value(*thumb));
    const Value* dur = info.find("videoTotalSecondsDuration");
    if (!dur || dur->is_null()) dur = data.find("totalSecondsDuration");
    if (dur) {
        auto v = int_or_none(*dur);
        if (v) out.set("duration", Value(static_cast<double>(*v)));
    }
    auto pub = jstr(info, "publishDate");
    if (pub) {
        auto ts = unified_timestamp(*pub);
        if (ts) out.set("timestamp", Value(static_cast<double>(*ts)));
    }
    return out;
IE_END

// ---- monstercat.py ----
// Python find_element(cls='table table-small') matches the class attribute
// as a substring; the C++ get_element_by_class matches a single token, so
// the distinctive token of each multi-word class is used instead.
IE_CLASS(MonstercatIE, "Monstercat",
         R"RE(https?://www\.monstercat\.com/release/(?P<id>\d{12}|MC[A-Z]+\d+))RE")
    std::string url_id = match_id(url).value_or("");
    std::string html = ctx.webpage(url, url_id).value_or("");
    std::string table = get_element_by_class("table-small", html).value_or("");
    auto title = clean_html(get_element_text_and_html_by_tag("h1", html).first);
    Value album_artists = Value::array({});
    {
        auto v = get_element_by_class("h-normal", html);
        if (v) {
            auto c = clean_html(*v);
            if (c) album_artists.as_array().push_back(Value(*c));
        }
    }
    std::optional<std::string> release_date;
    {
        auto v = get_element_by_class("font-italic", html);
        if (v) {
            size_t p = v->find("Released ");
            if (p != std::string::npos) {
                auto s = strip_or_none(v->substr(p + 9));
                if (s) release_date = unified_strdate(*s);
            }
        }
    }
    Value album_meta = Value::object({});
    if (title) {
        album_meta.set("title", Value(*title));
        album_meta.set("album", Value(*title));
    }
    album_meta.set("thumbnail",
                   Value("https://www.monstercat.com/release/" + url_id + "/cover"));
    album_meta.set("album_artists", album_artists);
    if (release_date) album_meta.set("release_date", Value(*release_date));
    Value entries = Value::array({});
    // Python: re.findall(r'<tr[^<]*>((?:(?!</tr>)[\w\W])+)', table)
    for (auto& m : findall_regex(R"RE(<tr[^<]*>([\s\S]+?)</tr>)RE", table)) {
        if (m.size() < 2) continue;
        std::string td = m[1];
        std::optional<std::string> track_title;
        {
            auto v = get_element_by_class("d-inline-flex", td);
            if (v) {
                size_t p = v->find(" <span");
                std::string head = p == std::string::npos ? *v : v->substr(0, p);
                track_title = clean_html(head);
            }
        }
        std::string track_id, release_id;
        {
            auto btn = get_element_html_by_class("btn-play", td);
            if (btn) {
                Value attrs = extract_attributes(*btn);
                auto t = jstr(attrs, "data-track-id");
                auto r = jstr(attrs, "data-release-id");
                if (t) track_id = *t;
                if (r) release_id = *r;
            }
        }
        std::optional<long long> track_number;
        {
            auto v = get_element_by_class("py-xsmall", td);
            if (v) track_number = int_or_none(Value(*v));
        }
        if (track_id.empty() || release_id.empty()) {
            if (ctx.warn) {
                ctx.warn("Skipping track " + (track_number ? std::to_string(*track_number) : "?") +
                             ", ID(s) not found");
            }
            continue;
        }
        Value entry = album_meta.deep_copy();
        if (track_title) {
            entry.set("title", Value(*track_title));
            entry.set("track", Value(*track_title));
        }
        if (track_number)
            entry.set("track_number", Value(static_cast<double>(*track_number)));
        Value artists = Value::array({});
        {
            auto v = get_element_by_class("d-block", td);
            if (v) {
                auto c = clean_html(*v);
                if (c) artists.as_array().push_back(Value(*c));
            }
        }
        entry.set("artists", artists);
        entry.set("url", Value("https://www.monstercat.com/api/release/" + release_id +
                               "/track-stream/" + track_id));
        entry.set("id", Value(track_id));
        entry.set("ext", Value("mp3"));
        entries.as_array().push_back(entry);
    }
    return playlist_result(entries, url_id, title, std::nullopt, false, album_meta);
IE_END

// ---- philharmoniedeparis.py ----
IE_CLASS(PhilharmonieDeParisIE, "PhilharmonieDeParis",
         R"RE(https?://(?:live\.philharmoniedeparis\.fr/(?:[Cc]oncert/|embed(?:app)?/|misc/Playlist\.ashx\?id=)|pad\.philharmoniedeparis\.fr/(?:doc/CIMU/|player\.aspx\?id=)|philharmoniedeparis\.fr/fr/live/concert/|otoplayer\.philharmoniedeparis\.fr/fr/embed/)(?P<id>\d+))RE")
    std::string video_id = match_id(url).value_or("");
    auto config = download_json(
        ctx.fetch, "https://otoplayer.philharmoniedeparis.fr/fr/config/" + video_id + ".json",
        video_id, std::nullopt, true, std::nullopt, {},
        {{"id", video_id}, {"lang", "fr-FR"}});
    if (!config || !config->is_object()) throw ExtractorError("Unable to extract config");
    auto extract_entry = [&](const Value& source) -> std::optional<Value> {
        if (!source.is_object()) return std::nullopt;
        auto title = jstr(source, "title");
        if (!title || title->empty()) return std::nullopt;
        const Value* files = source.find("files");
        if (!files || !files->is_object()) return std::nullopt;
        std::set<std::string> seen;
        Value formats = Value::array({});
        for (const char* fid : {"mobile", "desktop"}) {
            const Value* f = files->find(fid);
            const Value* fu = f && f->is_object() ? f->find("file") : nullptr;
            if (!fu || !fu->is_string() || fu->as_string().empty()) continue;
            if (seen.count(fu->as_string())) continue;
            seen.insert(fu->as_string());
            M3u8Opts o;
            o.ext = "mp4";
            o.entry_protocol = "m3u8_native";
            o.m3u8_id = "hls";
            o.fatal = false;
            for (auto& fmt : ctx.m3u8_formats(fu->as_string(), video_id, o))
                formats.as_array().push_back(fmt);
        }
        bool ignore_no_formats = false;
        const Value* p = ctx.params.find("ignore_no_formats");
        if (p && p->is_bool()) ignore_no_formats = p->as_bool();
        if (formats.as_array().empty() && !ignore_no_formats) return std::nullopt;
        Value entry = Value::object({{"title", Value(*title)}, {"formats", formats}});
        auto thumb = jstr(*files, "thumbnail");
        if (thumb) entry.set("thumbnail", Value(*thumb));
        return entry;
    };
    if (auto info = extract_entry(*config)) {
        info->set("id", Value(video_id));
        return *info;
    }
    Value entries = Value::array({});
    const Value* chapters = config->find("chapters");
    if (chapters && chapters->is_array()) {
        int num = 1;
        for (const auto& chapter : chapters->as_array()) {
            auto entry = extract_entry(chapter);
            if (!entry) {
                ++num;
                continue;
            }
            entry->set("id", Value(video_id + "-" + std::to_string(num)));
            entries.as_array().push_back(*entry);
            ++num;
        }
    }
    return playlist_result(entries, video_id, jstr(*config, "title"));
IE_END

// ---- rtl2.py ----
IE_CLASS(RTL2IE, "RTL2",
         R"RE(https?://(?:www\.)?rtl2\.de/sendung/[^/]+/(?:video/(?P<vico_id>\d+)[^/]+/(?P<vivi_id>\d+)-|folge/)(?P<id>[^/?#]+))RE")
    auto [named, groups] = match_valid_url(url);
    std::string vico_id = named.count("vico_id") ? named.at("vico_id") : "";
    std::string vivi_id = named.count("vivi_id") ? named.at("vivi_id") : "";
    std::string display_id = named.count("id") ? named.at("id") : "";
    if (vico_id.empty()) {
        std::string webpage = ctx.webpage(url, display_id).value_or("");
        SearchOpts o;
        o.fatal = false;
        o.warn = ctx.warn;
        auto g = search_regex_groups(
            {R"RE(data-collection="(?P<vico_id>\d+)"[^>]+data-video="(?P<vivi_id>\d+)")RE"},
            webpage, "video ids", {"vico_id", "vivi_id"}, o);
        if (g && g->is_array() && g->as_array().size() == 2) {
            vico_id = g->as_array()[0].as_string();
            vivi_id = g->as_array()[1].as_string();
        } else {
            vico_id = rx_opt(ctx, {R"RE(vico_id\s*:\s*([0-9]+))RE"}, webpage, "vico_id")
                          .value_or("");
            vivi_id = rx_opt(ctx, {R"RE(vivi_id\s*:\s*([0-9]+))RE"}, webpage, "vivi_id")
                          .value_or("");
        }
    }
    auto info = download_json(ctx.fetch, "https://service.rtl2.de/api-player-vipo/video.php",
                              display_id, std::nullopt, true, std::nullopt, {},
                              {{"vico_id", vico_id}, {"vivi_id", vivi_id}});
    if (!info || !info->is_object()) throw ExtractorError("Unable to extract video info");
    const Value* video_info = info->find("video");
    if (!video_info || !video_info->is_object())
        throw ExtractorError("Unable to extract video info");
    Value formats = Value::array({});
    auto rtmp_url = jstr(*video_info, "streamurl");
    if (rtmp_url) {
        std::string rtmp = *rtmp_url;
        rtmp.erase(std::remove(rtmp.begin(), rtmp.end(), '\\'), rtmp.end());
        auto stream_path = rx_opt(ctx, {R"RE(/ondemand/(.+))RE"}, rtmp, "stream URL");
        Value f = Value::object(
            {{"format_id", Value("rtmp")},
             {"url", Value(rtmp)},
             {"play_path", Value("mp4:" + stream_path.value_or(""))},
             {"player_url",
              Value("https://www.rtl2.de/sites/default/modules/rtl2/jwplayer/jwplayer-7.6.0/"
                    "jwplayer.flash.swf")},
             {"page_url", Value(url)},
             {"flash_version", Value("LNX 11,2,202,429")},
             {"rtmp_conn",
              Value::array({Value("S:connect"), Value("O:1"), Value("NS:pageUrl:" + url),
                            Value("NB:fpad:0"), Value("NN:videoFunction:1"), Value("O:0")})},
             {"no_resume", Value(true)},
             {"quality", Value(1.0)}});
        formats.as_array().push_back(f);
    }
    auto m3u8_url = jstr(*video_info, "streamurl_hls");
    if (m3u8_url) {
        ManifestOpts o;
        for (auto& f : ctx.akamai_formats(*m3u8_url, display_id, {}, o))
            formats.as_array().push_back(f);
    }
    Value out = Value::object({{"id", Value(display_id)}, {"formats", formats}});
    if (auto t = jstr(*video_info, "titel")) out.set("title", Value(*t));
    if (auto t = jstr(*video_info, "image")) out.set("thumbnail", Value(*t));
    if (auto d = jstr(*video_info, "beschreibung")) out.set("description", Value(*d));
    const Value* dur = video_info->find("duration");
    if (dur) {
        auto v = int_or_none(*dur);
        if (v) out.set("duration", Value(static_cast<double>(*v)));
    }
    return out;
IE_END

// ---- cnbc.py ----
IE_CLASS(CNBCVideoIE, "CNBCVideo",
         R"RE(https?://(?:www\.)?cnbc\.com/video/(?:[^/?#]+/)+(?P<id>[^./?#&]+)\.html)RE")
    std::string display_id = match_id(url).value_or("");
    std::string webpage = ctx.webpage(url, display_id).value_or("");
    Value data = search_json(R"(window\.__s_data=)", webpage, "video data", display_id);
    // traverse_obj(data, ('page','page','layout', ..., 'columns', ...,
    // 'modules', lambda _, v: v['name'] == 'clipPlayer', 'data', {dict}),
    // get_all=False)
    Value player_data = Value();
    {
        std::vector<const Value*> layouts;
        const Value* page = data.is_object() ? data.find("page") : nullptr;
        const Value* page2 = page && page->is_object() ? page->find("page") : nullptr;
        const Value* layout = page2 && page2->is_object() ? page2->find("layout") : nullptr;
        if (layout && layout->is_array()) {
            for (const auto& l : layout->as_array()) layouts.push_back(&l);
        } else if (layout) {
            layouts.push_back(layout);
        }
        bool found = false;
        for (const Value* l : layouts) {
            if (!l->is_object() || found) break;
            const Value* cols = l->find("columns");
            if (!cols) continue;
            std::vector<const Value*> col_list;
            if (cols->is_array()) {
                for (const auto& c : cols->as_array()) col_list.push_back(&c);
            } else {
                col_list.push_back(cols);
            }
            for (const Value* c : col_list) {
                if (!c->is_object() || found) break;
                const Value* mods = c->find("modules");
                if (!mods) continue;
                std::vector<const Value*> mod_list;
                if (mods->is_array()) {
                    for (const auto& m : mods->as_array()) mod_list.push_back(&m);
                } else {
                    mod_list.push_back(mods);
                }
                for (const Value* m : mod_list) {
                    if (!m->is_object()) continue;
                    if (jstr(*m, "name") == "clipPlayer") {
                        const Value* d = m->find("data");
                        if (d && d->is_object()) {
                            player_data = *d;
                            found = true;
                            break;
                        }
                    }
                }
            }
        }
    }
    if (!player_data.is_object()) throw ExtractorError("Unable to extract player data");
    auto playback_url = jstr(player_data, "playbackURL");
    if (!playback_url) throw ExtractorError("Unable to extract playback URL");
    Value out = Value::object({{"id", Value(display_id)}, {"display_id", Value(display_id)}});
    Value formats = Value::array({});
    {
        ManifestOpts o;
        for (auto& f : ctx.akamai_formats(*playback_url, display_id, {}, o))
            formats.as_array().push_back(f);
    }
    out.set("formats", formats);
    // **search_json_ld (fatal=False), then **traverse_obj(player_data, {...}).
    // Later non-null values win (merge_over), matching Python's ** unpacking.
    out = merge_over(out, search_json_ld(webpage, display_id, false));
    Value pd = Value::object({});
    auto pd_str = [&](const char* key, const char* src) {
        auto v = jstr(player_data, src);
        if (v) pd.set(key, Value(*v));
    };
    pd_str("title", "title");
    pd_str("description", "description");
    {
        const Value* sec = player_data.find("section");
        if (sec && sec->is_object()) {
            auto t = jstr(*sec, "title");
            if (t) pd.set("channel", Value(*t));
        }
    }
    {
        const Value* idv = player_data.find("id");
        if (idv) {
            auto s = str_or_none(*idv);
            if (s) pd.set("id", Value(*s));
        }
    }
    {
        const Value* authors = player_data.find("author");
        if (authors && authors->is_array()) {
            Value creators = Value::array({});
            for (const auto& a : authors->as_array()) {
                auto n = jstr(a, "name");
                if (n) creators.as_array().push_back(Value(*n));
            }
            if (!creators.as_array().empty()) pd.set("creators", creators);
        }
    }
    auto pd_ts = [&](const char* key, const char* src) {
        auto v = jstr(player_data, src);
        if (v) {
            auto ts = parse_iso8601(*v);
            if (ts) pd.set(key, Value(static_cast<double>(*ts)));
        }
    };
    pd_ts("timestamp", "datePublished");
    pd_ts("release_timestamp", "uploadDate");
    pd_ts("modified_timestamp", "dateLastPublished");
    {
        auto t = jstr(player_data, "thumbnail");
        if (t) {
            auto u = url_or_none(*t);
            if (u) pd.set("thumbnail", Value(*u));
        }
    }
    const Value* dur = player_data.find("duration");
    if (dur) {
        auto v = int_or_none(*dur);
        if (v) pd.set("duration", Value(static_cast<double>(*v)));
    }
    out = merge_over(out, pd);
    return out;
IE_END

// ---- gaskrank.py ----
IE_CLASS(GaskrankIE, "Gaskrank",
         R"RE(https?://(?:www\.)?gaskrank\.tv/tv/(?P<categories>[^/]+)/(?P<id>[^/]+)\.htm)RE")
    auto [named, groups] = match_valid_url(url);
    std::string display_id = named.count("id") ? named.at("id") : "";
    std::string categories = named.count("categories") ? named.at("categories") : "";
    std::string webpage = ctx.webpage(url, display_id).value_or("");
    std::string title = og_search_title(webpage, SearchOpts{false}).value_or("");
    if (title.empty())
        title = html_search_meta({"title"}, webpage, "title", SearchOpts{}).value_or("");
    std::optional<std::string> uploader_id, upload_date;
    {
        SearchOpts o;
        o.fatal = false;
        o.warn = ctx.warn;
        auto g = search_regex_groups(
            {R"RE(Video von:\s*(?P<uploader_id>[^|]*?)\s*\|\s*vom:\s*(?P<upload_date>[0-9][0-9]\.[0-9][0-9]\.[0-9][0-9][0-9][0-9]))RE"},
            webpage, "uploader", {"uploader_id", "upload_date"}, o);
        if (g && g->is_array() && g->as_array().size() == 2) {
            uploader_id = trim(g->as_array()[0].as_string());
            upload_date = unified_strdate(g->as_array()[1].as_string());
        }
    }
    auto uploader_url = rx_group_opt(
        ctx, {R"RE(Homepage:\s*<[^>]*>(?P<uploader_url>[^<]*))RE"}, webpage, "uploader_url",
        "uploader_url");
    std::vector<std::string> tags;
    for (auto& m : findall_regex(R"RE(/tv/tags/[^/]+/"\s*>(?P<tag>[^<]*?)<)RE", webpage)) {
        if (m.size() >= 2) tags.push_back(m[1]);
    }
    std::optional<long long> view_count;
    {
        auto v = rx_group_opt(
            ctx,
            {R"RE(class\s*=\s*"gkRight"(?:[^>]*>\s*<[^>]*)*icon-eye-open(?:[^>]*>\s*<[^>]*)*>\s*(?P<view_count>[0-9\.]*))RE"},
            webpage, "view count", "view_count");
        if (v) {
            std::string digits = *v;
            digits.erase(std::remove(digits.begin(), digits.end(), '.'), digits.end());
            view_count = int_or_none(Value(digits));
        }
    }
    std::optional<double> average_rating;
    {
        auto v = rx_group_opt(
            ctx, {R"RE(itemprop\s*=\s*"ratingValue"[^>]*>\s*(?P<average_rating>[0-9,]+))RE"},
            webpage, "average rating", "average_rating");
        if (v) {
            std::string s = *v;
            std::replace(s.begin(), s.end(), ',', '.');
            average_rating = float_or_none(Value(s));
        }
    }
    std::string video_id =
        rx_opt(ctx, {R"RE(https?://movies\.gaskrank\.tv/([^-]*?)(-[^\.]*)?\.mp4)RE"}, webpage,
               "video id")
            .value_or(display_id);
    auto entries = ctx.html5_entries(url, webpage, video_id);
    if (entries.empty()) throw ExtractorError("Unable to extract video", true);
    Value entry = entries[0];
    entry.set("id", Value(video_id));
    entry.set("title", Value(title));
    entry.set("categories", arr_from({categories}));
    entry.set("display_id", Value(display_id));
    if (uploader_id) entry.set("uploader_id", Value(*uploader_id));
    if (upload_date) entry.set("upload_date", Value(*upload_date));
    if (uploader_url) entry.set("uploader_url", Value(*uploader_url));
    entry.set("tags", arr_from(tags));
    if (view_count) entry.set("view_count", Value(static_cast<double>(*view_count)));
    if (average_rating) entry.set("average_rating", Value(*average_rating));
    return entry;
IE_END

// ---- moviepilot.py ----
IE_CLASS(MoviepilotIE, "Moviepilot",
         R"RE(https?://(?:www\.)?moviepilot\.de/movies/(?P<id>[^/]+))RE")
    std::string video_id = match_id(url).value_or("");
    std::string webpage =
        ctx.webpage("https://www.moviepilot.de/movies/" + video_id + "/trailer", video_id)
            .value_or("");
    Value nextjs = search_nextjs_data(webpage, video_id);
    const Value* clip = nullptr;
    const Value* props = nextjs.is_object() ? nextjs.find("props") : nullptr;
    const Value* initial = props && props->is_object() ? props->find("initialProps") : nullptr;
    const Value* page_props =
        initial && initial->is_object() ? initial->find("pageProps") : nullptr;
    if (page_props) clip = page_props;
    if (!clip || !clip->is_object()) throw ExtractorError("Unable to extract clip");
    const Value* video = clip->find("video");
    std::string remote_id =
        video && video->is_object() ? jstr(*video, "remoteId").value_or("") : "";
    Value extra = Value::object({{"display_id", Value(video_id)}});
    auto desc = jstr(*clip, "summary");
    if (desc) extra.set("description", Value(*desc));
    return url_result("https://www.dailymotion.com/video/" + remote_id, "Dailymotion",
                      std::nullopt, jstr(*clip, "title"), true, extra);
IE_END

// ---- startv.py ----
IE_CLASS(StarTVIE, "StarTV",
         R"RE(https?://(?:www\.)?startv\.com\.tr/(?:(?:dizi|program)/(?:[^/?#&]+)/(?:bolumler|fragmanlar|ekstralar)|video/arsiv/(?:dizi|program)/(?:[^/?#&]+))/(?P<id>[^/?#&]+))RE")
    std::string display_id = match_id(url).value_or("");
    std::string webpage = ctx.webpage(url, display_id).value_or("");
    std::string info_url =
        rx_group_opt(ctx, {R"RE((["'])videoUrl\1\s*:\s*\1(?P<url>.*?)\1\s*)RE"}, webpage,
                     "video info url", "url")
            .value_or("");
    if (info_url.empty()) throw RegexNotFoundError("Unable to extract video info url");
    auto info_j = download_json(ctx.fetch, info_url, display_id);
    const Value* info = info_j ? info_j->find("data") : nullptr;
    if (!info || !info->is_object()) throw ExtractorError("Failed to extract API data", true);
    std::string video_id = jstr_or_num(*info, "id").value_or("");
    std::optional<std::string> title = jstr(*info, "title");
    if (!title) title = og_search_title(webpage, SearchOpts{false});
    std::optional<std::string> description;
    if (auto d = jstr(*info, "description")) {
        description = clean_html(*d);
    }
    if (!description) description = og_search_description(webpage, SearchOpts{false});
    std::optional<std::string> thumbnail;
    if (auto t = og_search_thumbnail(webpage, SearchOpts{false}))
        thumbnail = proto_relative_url(*t, "http:");
    Value formats = Value::array({});
    {
        const Value* flavors = info->find("flavors");
        const Value* hls = flavors && flavors->is_object() ? flavors->find("hls") : nullptr;
        if (hls && hls->is_string()) {
            M3u8Opts o;
            o.entry_protocol = "m3u8_native";
            o.m3u8_id = "hls";
            o.fatal = false;
            for (auto& f : ctx.m3u8_formats(hls->as_string(), video_id, o))
                formats.as_array().push_back(f);
        }
    }
    Value out = Value::object({{"id", Value(video_id)},
                               {"display_id", Value(display_id)},
                               {"formats", formats}});
    if (title) out.set("title", Value(*title));
    if (description) out.set("description", Value(*description));
    if (thumbnail) out.set("thumbnail", Value(*thumbnail));
    const Value* rd = info->find("release_date");
    if (rd) {
        auto v = int_or_none(*rd);
        if (v) out.set("timestamp", Value(static_cast<double>(*v)));
    }
    return out;
IE_END

// ---- streetvoice.py ----
IE_CLASS(StreetVoiceIE, "StreetVoice",
         R"RE(https?://(?:.+?\.)?streetvoice\.com/[^/]+/songs/(?P<id>[0-9]+))RE")
    std::string song_id = match_id(url).value_or("");
    std::string base_url = "https://streetvoice.com/api/v4/song/" + song_id + "/";
    auto song = download_json(
        ctx.fetch, base_url, song_id, std::nullopt, true, std::nullopt, {},
        {{"fields",
          "album,comments_count,created_at,id,image,length,likes_count,name,nickname,plays_count,"
          "profile,share_count,synopsis,user,username"}});
    if (!song || !song->is_object()) throw ExtractorError("Unable to extract song");
    std::string title = jstr(*song, "name").value_or("");
    Value formats = Value::array({});
    for (auto [suffix, format_id] :
         std::vector<std::pair<std::string, std::string>>{{"hls/file", "hls"},
                                                          {"file", "http"},
                                                          {"file/original", "original"}}) {
        auto fj = download_json(ctx.fetch, base_url + suffix + "/", song_id,
                                "Downloading " + format_id + " format URL", false,
                                std::string(""));
        auto f_url = fj ? jstr(*fj, "file") : std::nullopt;
        if (!f_url || f_url->empty()) continue;
        Value f = Value::object({{"ext", Value("mp3")},
                                 {"format_id", Value(format_id)},
                                 {"url", Value(*f_url)},
                                 {"vcodec", Value("none")}});
        if (format_id == "hls") f.set("protocol", Value("m3u8_native"));
        auto abr = rx_opt(ctx, {R"RE(\.mp3\.(\d+)k)RE"}, *f_url, "bitrate");
        if (abr) {
            auto v = int_or_none(Value(*abr));
            if (v) {
                f.set("abr", Value(static_cast<double>(*v)));
                f.set("tbr", Value(static_cast<double>(*v)));
            }
        }
        formats.as_array().push_back(f);
    }
    const Value* user_v = song->find("user");
    Value user = user_v && user_v->is_object() ? *user_v : Value::object({});
    auto username = jstr(user, "username");
    auto get_count = [&](const char* x) -> std::optional<long long> {
        const Value* v = song->find(std::string(x) + "_count");
        return v ? int_or_none(*v) : std::nullopt;
    };
    Value out = Value::object({{"id", Value(song_id)},
                               {"formats", formats},
                               {"title", Value(title)},
                               {"track", Value(title)},
                               {"track_id", Value(song_id)}});
    if (auto d = jstr(*song, "synopsis")) {
        auto s = strip_or_none(*d);
        if (s) out.set("description", Value(*s));
    }
    if (auto t = jstr(*song, "image")) out.set("thumbnail", Value(*t));
    const Value* len = song->find("length");
    if (len) {
        auto v = int_or_none(*len);
        if (v) out.set("duration", Value(static_cast<double>(*v)));
    }
    if (auto ca = jstr(*song, "created_at")) {
        auto ts = parse_iso8601(*ca);
        if (ts) out.set("timestamp", Value(static_cast<double>(*ts)));
    }
    const Value* profile = user.find("profile");
    if (profile && profile->is_object()) {
        auto nick = jstr(*profile, "nickname");
        if (nick) out.set("uploader", Value(*nick));
    }
    if (auto uid = user.find("id")) {
        auto s = str_or_none(*uid);
        if (s) out.set("uploader_id", Value(*s));
    }
    if (username)
        out.set("uploader_url", Value(urljoin(url, "/" + *username + "/").value_or("")));
    if (auto v = get_count("plays")) out.set("view_count", Value(static_cast<double>(*v)));
    if (auto v = get_count("likes")) out.set("like_count", Value(static_cast<double>(*v)));
    if (auto v = get_count("comments"))
        out.set("comment_count", Value(static_cast<double>(*v)));
    if (auto v = get_count("share")) out.set("repost_count", Value(static_cast<double>(*v)));
    const Value* album = song->find("album");
    if (album && album->is_object()) {
        auto an = jstr(*album, "name");
        if (an) out.set("album", Value(*an));
    }
    return out;
IE_END

// ---- mirrorcouk.py ----
IE_CLASS(MirrorCoUKIE, "MirrorCoUK",
         R"RE(https?://(?:www\.)?mirror\.co\.uk/[/+\[\w-]+-(?P<id>\d+))RE")
    std::string display_id = match_id(url).value_or("");
    std::string webpage = ctx.webpage(url, display_id).value_or("");
    Value data = search_json(R"(div\s+class="json-placeholder"\s+data-json=")", webpage, "data",
                             display_id, "", R"({(?s:.+)})", true, std::nullopt,
                             [](const std::string& s) { return unescape_html(s); }, ctx.warn);
    const Value* vd = data.is_object() ? data.find("videoData") : nullptr;
    std::string jw_id = vd && vd->is_object() ? jstr(*vd, "videoId").value_or("") : "";
    Value extra = Value::object({{"display_id", Value(display_id)}});
    return url_result("jwplatform:" + jw_id, "JWPlatform", std::nullopt, std::nullopt, true,
                      extra);
IE_END

// ---- jwplatform.py ----
IE_CLASS(JWPlatformIE, "JWPlatform",
         R"RE((?:https?://(?:content\.jwplatform|cdn\.jwplayer)\.com/(?:(?:feed|player|thumb|preview|manifest)s|jw6|v2/media)/|jwplatform:)(?P<id>[a-zA-Z0-9]{8}))RE")
    auto [clean_url, smuggled] = unsmuggle_url(url, std::nullopt);
    // _initialize_geo_bypass from smuggled geo_countries is not ported;
    // it only affects request headers.
    std::string video_id = match_id(clean_url).value_or("");
    auto json_data = download_json(ctx.fetch, "https://cdn.jwplayer.com/v2/media/" + video_id,
                                   video_id);
    if (!json_data) throw ExtractorError("Unable to extract jwplayer data");
    return parse_jwplayer_data(*json_data, video_id, true, std::nullopt, std::nullopt,
                               std::nullopt, ctx.manifests, ctx.warn);
IE_END

// ---- nubilesporn.py ----
IE_CLASS(NubilesPornIE, "NubilesPorn",
         R"RE(https://members\.nubiles-porn\.com/video/watch/(?P<id>\d+)(?:/(?P<display_id>[\w\-]+-s(?P<season>\d+)e(?P<episode>\d+)))?)RE")
    auto [named, groups] = match_valid_url(url);
    std::string video_id = named.count("id") ? named.at("id") : "";
    std::string page = ctx.webpage(url, video_id).value_or("");
    auto wrapper = get_element_by_class("watch-page-video-wrapper", page);
    auto entries = ctx.html5_entries(url, wrapper.value_or(""), video_id);
    if (entries.empty()) throw ExtractorError("Unable to extract video", true);
    Value media = entries[0];
    std::string channel_id, channel_name;
    {
        std::string site_link = get_element_html_by_class("site-link", page).value_or("");
        SearchOpts o;
        o.fatal = false;
        o.warn = ctx.warn;
        auto g = search_regex_groups({R"RE(/video/website/(?P<id>\d+).+>(?P<name>\w+).com)RE"},
                                    site_link, "channel", {"id", "name"}, o);
        if (g && g->is_array() && g->as_array().size() == 2) {
            channel_id = g->as_array()[0].as_string();
            channel_name = g->as_array()[1].as_string();
        }
    }
    Value out = Value::object({{"id", Value(video_id)}});
    auto title = rx_opt(ctx, {R"RE(<h2>([^<]+)</h2>)RE"}, page, "title");
    if (title) out.set("title", Value(*title));
    const Value* fmts = media.find("formats");
    if (fmts) out.set("formats", *fmts);
    if (named.count("display_id")) out.set("display_id", Value(named.at("display_id")));
    const Value* thumb = media.find("thumbnail");
    if (thumb) out.set("thumbnail", *thumb);
    auto desc = clean_html(get_element_html_by_class("content-pane-description", page));
    if (desc) out.set("description", Value(*desc));
    if (auto d = get_element_by_class("date", page)) {
        auto ts = unified_timestamp(*d);
        if (ts) out.set("timestamp", Value(static_cast<double>(*ts)));
    }
    if (!channel_name.empty()) {
        // Python: re.sub(r'([^A-Z]+)([A-Z]+)', r'\1 \2', channel_name)
        std::string channel = std::regex_replace(
            channel_name, std::regex(R"(([^A-Z]+)([A-Z]+))"), "$1 $2");
        out.set("channel", Value(channel));
        out.set("series", Value(channel_name));
    }
    if (!channel_id.empty()) {
        out.set("channel_id", Value(channel_id));
        out.set("channel_url",
                Value("https://members.nubiles-porn.com/video/website/" + channel_id));
        out.set("series_id", Value(channel_id));
    }
    if (auto lc = get_element_by_id("likecount", page)) {
        auto v = int_or_none(Value(*lc));
        if (v) out.set("like_count", Value(static_cast<double>(*v)));
    }
    if (auto sc = get_element_by_class("score", page)) {
        auto v = float_or_none(Value(*sc));
        if (v) out.set("average_rating", Value(*v));
    }
    out.set("age_limit", Value(18.0));
    {
        Value cats = Value::array({});
        auto cats_el = get_element_by_class("categories", page);
        if (cats_el) {
            for (const auto& b : get_elements_by_class("btn", *cats_el)) {
                auto c = clean_html(b);
                if (c) cats.as_array().push_back(Value(*c));
            }
        }
        out.set("categories", cats);
    }
    {
        // Python traverse with an Ellipsis yields [] when the index-1
        // branch matches nothing.
        Value tags = Value::array({});
        auto tags_els = get_elements_by_class("tags", page);
        if (tags_els.size() > 1) {
            for (const auto& b : get_elements_by_class("btn", tags_els[1])) {
                auto c = clean_html(b);
                if (c) tags.as_array().push_back(Value(*c));
            }
        }
        out.set("tags", tags);
    }
    out.set("cast", arr_from(get_elements_by_class("content-pane-performer", page)));
    out.set("availability", Value("needs_auth"));
    if (named.count("season")) {
        auto v = int_or_none(Value(named.at("season")));
        if (v) out.set("season_number", Value(static_cast<double>(*v)));
    }
    if (named.count("episode")) {
        auto v = int_or_none(Value(named.at("episode")));
        if (v) out.set("episode_number", Value(static_cast<double>(*v)));
    }
    return out;
IE_END

// ---- sportbox.py ----
IE_CLASS(SportBoxIE, "SportBox",
         R"RE(https?://(?:news\.sportbox|matchtv)\.ru/vdl/player(?:/[^/]+/|\?.*?\bn?id=)(?P<id>\d+))RE")
    std::string video_id = match_id(url).value_or("");
    std::string webpage = ctx.webpage(url, video_id).value_or("");
    auto sources_str = rx_opt(
        ctx, {R"RE((?s)playerOptions\.sources(?:WithRes)?\s*=\s*(\[.+?\])\s*;\s*\n)RE"}, webpage,
        "sources");
    if (!sources_str) throw RegexNotFoundError("Unable to extract sources");
    auto sources = parse_json_ie(js_to_json(*sources_str), video_id);
    Value formats = Value::array({});
    if (sources && sources->is_array()) {
        for (const auto& source : sources->as_array()) {
            if (!source.is_object()) continue;
            auto src = jstr(source, "src");
            if (!src || src->empty()) continue;
            if (determine_ext(*src) == "m3u8") {
                M3u8Opts o;
                o.ext = "mp4";
                o.entry_protocol = "m3u8_native";
                o.m3u8_id = "hls";
                o.fatal = false;
                for (auto& f : ctx.m3u8_formats(*src, video_id, o))
                    formats.as_array().push_back(f);
            } else {
                formats.as_array().push_back(Value::object({{"url", Value(*src)}}));
            }
        }
    }
    auto player_str = rx_opt(
        ctx, {R"RE((?s)playerOptions\s*=\s*({.+?})\s*;\s*\n)RE"}, webpage, "player options");
    auto player = parse_json_ie(js_to_json(player_str.value_or("{}")), video_id);
    if (!player) player = Value::object({});
    std::string media_id =
        player->is_object() ? jstr_or_num(*player, "mediaId").value_or("") : "";
    Value info = search_json_ld(webpage, media_id, false);
    std::optional<long long> view_count;
    {
        auto v = rx_opt(ctx, {R"RE(Просмотров\s*:\s*(\d+))RE"}, webpage, "view count");
        if (v) view_count = int_or_none(Value(*v));
    }
    Value second = Value::object({{"id", Value(media_id)}, {"formats", formats}});
    auto og_title = og_search_title(webpage, SearchOpts{false});
    second.set("title", Value(og_title.value_or(media_id)));
    if (player->is_object()) {
        auto poster = jstr(*player, "poster");
        if (poster) second.set("thumbnail", Value(*poster));
        const Value* dur = player->find("duration");
        if (dur) {
            auto v = int_or_none(*dur);
            if (v) second.set("duration", Value(static_cast<double>(*v)));
        }
    }
    if (view_count) second.set("view_count", Value(static_cast<double>(*view_count)));
    return merge_dicts({info, second});
IE_END

// ---- meipai.py ----
IE_CLASS(MeipaiIE, "Meipai",
         R"RE(https?://(?:www\.)?meipai\.com/media/(?P<id>[0-9]+))RE")
    std::string video_id = match_id(url).value_or("");
    std::string webpage = ctx.webpage(url, video_id).value_or("");
    auto title = generic_title("", webpage);
    Value formats = Value::array({});
    auto m3u8_url = rx_group_opt(
        ctx, {R"RE(file:\s*encodeURIComponent\((["'])(?P<url>.*?)\1\))RE"}, webpage,
        "m3u8 url", "url");
    if (m3u8_url) {
        M3u8Opts o;
        o.ext = "mp4";
        o.entry_protocol = "m3u8_native";
        o.m3u8_id = "hls";
        o.fatal = false;
        for (auto& f : ctx.m3u8_formats(*m3u8_url, video_id, o))
            formats.as_array().push_back(f);
    }
    if (formats.as_array().empty()) {
        auto video_url = rx_group_opt(
            ctx, {R"RE(data-video=(["'])(?P<url>.*?)\1)RE"}, webpage, "video url", "url");
        if (video_url) {
            formats.as_array().push_back(
                Value::object({{"url", Value(*video_url)}, {"format_id", Value("http")}}));
        }
    }
    Value out = Value::object({{"id", Value(video_id)}, {"formats", formats}});
    if (title) out.set("title", Value(*title));
    if (auto d = og_search_description(webpage, SearchOpts{false}))
        out.set("description", Value(*d));
    if (auto t = og_search_thumbnail(webpage, SearchOpts{false}))
        out.set("thumbnail", Value(*t));
    auto dur = html_search_meta({"duration"}, webpage, "duration", SearchOpts{false});
    if (dur) {
        auto v = parse_duration(*dur);
        if (v) out.set("duration", Value(*v));
    }
    auto rel = og_search_property({"video:release_date"}, webpage, "release date",
                                  SearchOpts{false});
    if (rel) {
        auto ts = unified_timestamp(*rel);
        if (ts) out.set("timestamp", Value(static_cast<double>(*ts)));
    }
    auto vc = html_search_meta({"interactionCount"}, webpage, "view count", SearchOpts{false});
    if (vc) {
        auto v = int_or_none(Value(*vc));
        if (v) out.set("view_count", Value(static_cast<double>(*v)));
    }
    auto creator = og_search_property({"video:director"}, webpage, "creator",
                                      SearchOpts{false});
    if (creator) out.set("creator", Value(*creator));
    {
        SearchOpts o;
        o.fatal = false;
        o.default_value = Value("");
        auto tags_s = og_search_property({"video:tag"}, webpage, "tags", o);
        std::vector<std::string> tags;
        std::stringstream ss(tags_s.value_or(""));
        std::string tok;
        while (std::getline(ss, tok, ',')) tags.push_back(tok);
        out.set("tags", arr_from(tags));
    }
    return out;
IE_END

// ---- nuvid.py ----
IE_CLASS(NuvidIE, "Nuvid",
         R"RE(https?://(?:www|m)\.nuvid\.com/video/(?P<id>[0-9]+))RE")
    std::string video_id = match_id(url).value_or("");
    std::map<std::string, std::string> qualities = {{"lq", "360p"}, {"hq", "720p"}};
    std::string json_url = "https://www.nuvid.com/player_config_json/?vid=" + video_id +
                           "&aid=0&domain_id=0&embed=0&check_speed=0";
    auto video_data = download_json(
        ctx.fetch, json_url, video_id, std::nullopt, true, std::nullopt,
        {{"Accept", "application/json, text/javascript, */*; q = 0.01"},
         {"Content-Type", "application/x-www-form-urlencoded; charset=utf-8"}});
    if (!video_data || !video_data->is_object())
        throw ExtractorError("Unable to extract video data");
    std::string webpage = ctx.webpage("http://m.nuvid.com/video/" + video_id, video_id, false)
                              .value_or("");
    std::optional<std::string> title;
    if (auto t = jstr(*video_data, "title")) title = strip_or_none(*t);
    if (!title) {
        // Python's title patterns use (?P<q>...) backreferences; the C++
        // equivalents match the quoted forms.
        auto t = rx_opt(ctx,
                        {R"RE(<span\s[^>]*?\btitle\s*=\s*"([^"]+)")RE",
                         R"RE(class\s*=\s*"thumb-holder video"[^>]*>\s*<h5\b[^>]*>([^<]+)</h5)RE",
                         R"RE(class\s*=\s*"title_thumb"[^>]*>([^<]+)</span)RE"},
                        webpage, "title");
        if (t) title = strip_or_none(*t);
    }
    Value formats = Value::array({});
    const Value* files = video_data->find("files");
    if (files && files->is_object()) {
        for (const auto& kv : files->as_object()) {
            if (!kv.second.is_string() || kv.second.as_string().empty()) continue;
            Value f = Value::object({{"url", Value(kv.second.as_string())}});
            auto it = qualities.find(kv.first);
            if (it != qualities.end()) {
                f.set("format_id", Value(it->second));
                auto h = int_or_none(Value(it->second.substr(0, it->second.size() - 1)));
                if (h) f.set("height", Value(static_cast<double>(*h)));
            }
            formats.as_array().push_back(f);
        }
    }
    // Python calls _check_formats here; there is no C++ equivalent, so the
    // formats are returned unchecked (deviation, see README).
    std::optional<double> duration;
    {
        auto d = jstr(*video_data, "duration");
        if (!d) d = jstr(*video_data, "duration_format");
        if (d) duration = parse_duration(*d);
    }
    Value thumbnails = Value::array({});
    for (auto& m : findall_regex(
             R"RE(<div\s+class\s*=\s*"video-tmb-wrap"\s*>\s*<img\s+src\s*=\s*"([^"]+)"\s*/>)RE",
             webpage)) {
        if (m.size() < 2) continue;
        auto u = url_or_none(m[1]);
        if (u) thumbnails.as_array().push_back(Value::object({{"url", Value(*u)}}));
    }
    if (auto poster = jstr(*video_data, "poster")) {
        auto u = url_or_none(*poster);
        if (u) {
            thumbnails.as_array().push_back(
                Value::object({{"url", Value(*u)}, {"preference", Value(1.0)}}));
        }
    }
    Value out = Value::object({{"id", Value(video_id)}, {"formats", formats},
                               {"thumbnails", thumbnails}, {"age_limit", Value(18.0)}});
    if (title) out.set("title", Value(*title));
    if (duration) out.set("duration", Value(*duration));
    return out;
IE_END

// ---- shemaroome.py ----
IE_CLASS(ShemarooMeIE, "ShemarooMe",
         R"RE(https?://(?:www\.)?shemaroome\.com/(?:movies|shows)/(?P<id>[^?#]+))RE")
    std::string video_id = match_id(url).value_or("");
    std::replace(video_id.begin(), video_id.end(), '/', '_');
    std::string webpage = ctx.webpage(url, video_id).value_or("");
    std::string title = rx_fatal(ctx, {R"SH(id="ma_title" value="([^"]+))SH"}, webpage, "title");
    auto thumbnail = og_search_thumbnail(webpage, SearchOpts{false});
    std::string content_def =
        rx_fatal(ctx, {R"SH(id="content_definition" value="([^"]+))SH"}, webpage, "content_def");
    std::string catalog_id =
        rx_fatal(ctx, {R"SH(id="catalog_id" value="([^"]+))SH"}, webpage, "catalog_id");
    std::string item_category =
        rx_fatal(ctx, {R"SH(id="item_category" value="([^"]+))SH"}, webpage, "item_category");
    std::string content_id =
        rx_fatal(ctx, {R"SH(id="content_id" value="([^"]+))SH"}, webpage, "content_id");
    std::string data = "catalog_id=" + catalog_id + "&content_id=" + content_id +
                       "&category=" + item_category + "&content_def=" + content_def;
    auto data_json = download_json(ctx.fetch, "https://www.shemaroome.com/users/user_all_lists",
                                   video_id, std::nullopt, true, data);
    if (!data_json || !data_json->is_object())
        throw ExtractorError("Unable to extract play data");
    const Value* status = data_json->find("status");
    if (!status || status->is_null() || (status->is_bool() && !status->as_bool()))
        throw ExtractorError("Premium videos cannot be downloaded yet.", true);
    Bytes url_data = base64_decode_bytes(jstr(*data_json, "new_play_url").value_or(""));
    Bytes key = base64_decode_bytes(jstr(*data_json, "key").value_or(""));
    Bytes iv(16, 0);
    Bytes plain = unpad_pkcs7(aes_cbc_decrypt_bytes(url_data, key, iv));
    std::string m3u8_url(plain.begin(), plain.end());
    std::string stream_key = jstr(*data_json, "stream_key").value_or("");
    M3u8Opts o;
    o.fatal = false;
    auto [formats_v, m3u8_subs] = ctx.m3u8_formats_and_subtitles(m3u8_url, video_id, o);
    Value formats = Value::array({});
    for (auto& f : formats_v) {
        f.set("http_headers",
              Value::object({{"stream_key", Value(stream_key)}}));
        formats.as_array().push_back(f);
    }
    auto release_date = html_rx_opt(
        ctx, {R"RE(itemprop="uploadDate">\s*([\d-]+))RE", R"RE(id="release_date" value="([\d-]+))RE"},
        webpage, "release date");
    Value subtitles = Value::object({});
    if (auto sub_url = jstr(*data_json, "subtitle")) {
        subtitles.set("EN", Value::array({Value::object(
                                  {{"url", Value(proto_relative_url(*sub_url))}})}));
    }
    merge_subs_into(subtitles, m3u8_subs);
    auto description = html_rx_opt(ctx, {R"RE((?s)>Synopsis(</.+?)</)RE"}, webpage, "description");
    Value out = Value::object({{"id", Value(video_id)},
                               {"formats", formats},
                               {"title", Value(title)},
                               {"subtitles", subtitles}});
    if (thumbnail) out.set("thumbnail", Value(*thumbnail));
    if (release_date) {
        auto d = unified_strdate(*release_date);
        if (d) out.set("release_date", Value(*d));
    }
    if (description) out.set("description", Value(*description));
    return out;
IE_END

// ---- holodex.py ----
IE_CLASS(HolodexIE, "Holodex",
         R"RE(https?://(?:www\.|staging\.)?holodex\.net/(?:api/v2/playlist/(?P<playlist>\d+)|watch/(?P<id>[\w-]{11})(?:\?(?:[^#]+&)?playlist=(?P<playlist2>\d+))?))RE")
    auto [named, groups] = match_valid_url(url);
    std::string video_id = named.count("id") ? named.at("id") : "";
    std::string playlist_id;
    if (named.count("playlist")) playlist_id = named.at("playlist");
    else if (named.count("playlist2")) playlist_id = named.at("playlist2");
    std::optional<std::string> pl_opt = playlist_id.empty()
                                            ? std::nullopt
                                            : std::optional<std::string>(playlist_id);
    std::optional<std::string> vid_opt =
        video_id.empty() ? std::nullopt : std::optional<std::string>(video_id);
    if (!yes_playlist(ctx.params, pl_opt, vid_opt))
        return url_result("https://www.youtube.com/watch?v=" + video_id, "Youtube");
    auto data = download_json(ctx.fetch,
                              "https://holodex.net/api/v2/playlist/" + playlist_id, playlist_id);
    if (!data || !data->is_object()) throw ExtractorError("Unable to extract playlist");
    std::vector<std::string> matches;
    const Value* videos = data->find("videos");
    if (videos && videos->is_array()) {
        for (const auto& v : videos->as_array()) {
            auto id = jstr(v, "id");
            if (id) matches.push_back(*id);
        }
    }
    return playlist_from_matches(matches, playlist_id, jstr(*data, "name"), "Youtube");
IE_END

// ---- scrolller.py ----
IE_CLASS(ScrolllerIE, "Scrolller",
         R"RE(https?://(?:www\.)?scrolller\.com/(?P<id>[\w-]+))RE")
    std::string video_id = match_id(url).value_or("");
    std::string query = "{\n                getSubredditPost(url:\"/" + video_id +
                        "\"){\n                    id\n                    title\n                    isNsfw\n                    "
                        "mediaSources{\n                        url\n                        width\n                        height\n "
                        "                   }\n                }\n            }";
    Value body = Value::object({{"query", Value(query)}});
    auto j = download_json(ctx.fetch, "https://api.scrolller.com/api/v2/graphql", video_id,
                           std::nullopt, true, body.dump(),
                           {{"Content-Type", "application/json"}});
    const Value* data = j ? j->find("data") : nullptr;
    const Value* post = data && data->is_object() ? data->find("getSubredditPost") : nullptr;
    if (!post || !post->is_object()) throw ExtractorError("Unable to extract post");
    Value formats = Value::array({});
    Value thumbnails = Value::array({});
    const Value* sources = post->find("mediaSources");
    if (sources && sources->is_array()) {
        for (const auto& source : sources->as_array()) {
            if (!source.is_object()) continue;
            auto surl = jstr(source, "url");
            if (!surl || surl->empty()) continue;
            Value entry = Value::object({{"url", Value(*surl)}});
            const Value* w = source.find("width");
            if (w) {
                auto v = int_or_none(*w);
                if (v) entry.set("width", Value(static_cast<double>(*v)));
            }
            const Value* h = source.find("height");
            if (h) {
                auto v = int_or_none(*h);
                if (v) entry.set("height", Value(static_cast<double>(*v)));
            }
            auto ext = determine_ext(*surl);
            if (ext == "jpg" || ext == "png") thumbnails.as_array().push_back(entry);
            else formats.as_array().push_back(entry);
        }
    }
    if (formats.as_array().empty())
        throw ExtractorError("There is no video.", true);
    Value out = Value::object({{"id", Value(video_id)},
                               {"thumbnails", thumbnails},
                               {"formats", formats}});
    if (auto t = jstr(*post, "title")) out.set("title", Value(*t));
    const Value* nsfw = post->find("isNsfw");
    out.set("age_limit", Value((nsfw && nsfw->is_bool() && nsfw->as_bool()) ? 18.0 : 0.0));
    return out;
IE_END

// ---- mediaworksnz.py ----
IE_CLASS(MediaWorksNZVODIE, "MediaWorksNZVOD",
         R"RE(https?://vodupload-api\.mediaworks\.nz/library/asset/published/(?P<id>[A-Za-z0-9-]+))RE")
    std::string video_id = match_id(url).value_or("");
    auto j = download_json(ctx.fetch, url, video_id);
    const Value* asset = j ? j->find("asset") : nullptr;
    if (!asset || !asset->is_object()) throw ExtractorError("Unable to extract asset");
    auto drm = jstr(*asset, "drm");
    if (drm && *drm != "NonDRM" && ctx.warn) ctx.warn("DRM protected");
    auto ctype = jstr(*asset, "type");
    if (ctype && *ctype != "video" && ctx.warn)
        ctx.warn("Unknown content type: " + *ctype);
    std::string stream_url = jstr(*asset, "streamingUrl").value_or("");
    auto [formats_v, subtitles] = ctx.m3u8_formats_and_subtitles(stream_url, video_id);
    Value formats = Value::array({});
    for (auto& f : formats_v) formats.as_array().push_back(f);
    std::optional<std::string> audio_url;
    for (const char* k : {"palyoutPathAudio", "playoutpathaudio"}) {
        auto v = jstr(*asset, k);
        if (v && !v->empty()) {
            audio_url = v;
            break;
        }
    }
    if (audio_url) {
        M3u8Opts o;
        o.fatal = false;
        o.ext = "mp3";
        for (auto& f : ctx.m3u8_formats(*audio_url, video_id, o)) {
            if (!f.find("vcodec")) f.set("vcodec", Value("none"));
            if (!f.find("acodec")) f.set("acodec", Value("aac"));
            formats.as_array().push_back(f);
        }
    }
    Value out = Value::object({{"id", Value(video_id)},
                               {"formats", formats},
                               {"subtitles", subtitles}});
    if (auto t = jstr(*asset, "title")) out.set("title", Value(*t));
    if (auto d = jstr(*asset, "description")) out.set("description", Value(*d));
    const Value* dur = asset->find("duration");
    if (dur) {
        auto v = float_or_none(*dur);
        if (v) out.set("duration", Value(*v));
    }
    if (auto da = jstr(*asset, "dateadded")) {
        auto ts = unified_timestamp(*da);
        if (ts) out.set("timestamp", Value(static_cast<double>(*ts)));
    }
    if (auto b = jstr(*asset, "brand")) out.set("channel", Value(*b));
    Value thumbs = Value::array({});
    const Value* th = asset->find("thumbnails");
    if (th && th->is_array()) {
        for (const auto& t : th->as_array()) {
            if (t.is_string())
                thumbs.as_array().push_back(Value::object({{"url", Value(t.as_string())}}));
        }
    }
    out.set("thumbnails", thumbs);
    return out;
IE_END

// ---- pornovoisines.py ----
IE_CLASS(PornoVoisinesIE, "PornoVoisines",
         R"RE(https?://(?:www\.)?pornovoisines\.com/videos/show/(?P<id>\d+)/(?P<display_id>[^/.]+))RE")
    auto [named, groups] = match_valid_url(url);
    std::string video_id = named.count("id") ? named.at("id") : "";
    std::string display_id = named.count("display_id") ? named.at("display_id") : "";
    auto settings_url_j = download_json(
        ctx.fetch, "http://www.pornovoisines.com/api/video/" + video_id + "/getsettingsurl/",
        video_id, "Getting settings URL");
    std::string settings_url =
        settings_url_j ? jstr(*settings_url_j, "video_settings_url").value_or("") : "";
    auto settings_j = download_json(ctx.fetch, settings_url, video_id);
    const Value* settings = settings_j ? settings_j->find("data") : nullptr;
    if (!settings || !settings->is_object())
        throw ExtractorError("Unable to extract settings");
    Value formats = Value::array({});
    const Value* variants = settings->find("variants");
    if (variants && variants->is_object()) {
        for (const auto& kv : variants->as_object()) {
            if (kv.first == "HLS" && kv.second.is_string()) {
                M3u8Opts o;
                o.ext = "mp4";
                o.entry_protocol = "m3u8_native";
                o.m3u8_id = "hls";
                for (auto& f : ctx.m3u8_formats(kv.second.as_string(), video_id, o))
                    formats.as_array().push_back(f);
            } else if (kv.first == "MP4" && kv.second.is_array()) {
                for (const auto& item : kv.second.as_array()) {
                    if (!item.is_object()) continue;
                    auto u = jstr(item, "url");
                    if (!u) continue;
                    Value f = Value::object({{"url", Value(*u)}});
                    const Value* h = item.find("height");
                    if (h && !h->is_null()) f.set("height", *h);
                    const Value* b = item.find("bitrate");
                    if (b && !b->is_null()) f.set("bitrate", *b);
                    formats.as_array().push_back(f);
                }
            }
        }
    }
    std::string webpage = ctx.webpage(url, video_id).value_or("");
    Value out = Value::object({{"id", Value(video_id)},
                               {"display_id", Value(display_id)},
                               {"formats", formats},
                               {"age_limit", Value(18.0)}});
    if (auto t = og_search_title(webpage, SearchOpts{false})) out.set("title", Value(*t));
    if (auto d = og_search_description(webpage, SearchOpts{false}))
        out.set("description", Value(*d));
    auto thumbnail = rx_group_opt(
        ctx, {R"RE(<img[^>]+class=(['"])thumb\1[^>]*src=(['"])(?P<url>[^"]+)\2)RE"}, webpage,
        "thumbnail", "url");
    if (thumbnail) out.set("thumbnail", Value(*thumbnail));
    auto upload_raw = rx_opt(ctx, {R"RE(Le\s*<b>([\d/]+))RE"}, webpage, "upload date");
    if (upload_raw) {
        auto d = unified_strdate(*upload_raw);
        if (d) out.set("upload_date", Value(*d));
    }
    const Value* main_v = settings->find("main");
    if (main_v && main_v->is_object()) {
        const Value* dur = main_v->find("duration");
        if (dur && !dur->is_null()) out.set("duration", *dur);
    }
    auto vc = rx_opt(ctx, {R"RE((\d+) vues)RE"}, webpage, "view count");
    if (vc) {
        auto v = int_or_none(Value(*vc));
        if (v) out.set("view_count", Value(static_cast<double>(*v)));
    }
    auto ar = rx_opt(ctx, {R"RE(Note\s*:\s*(\d+(?:,\d+)?))RE"}, webpage, "average rating");
    if (ar) {
        std::string s = *ar;
        std::replace(s.begin(), s.end(), ',', '.');
        auto v = float_or_none(Value(s));
        if (v) out.set("average_rating", Value(*v));
    }
    auto cats = html_rx_opt(ctx, {R"RE((?s)Catégories\s*:\s*<b>(.+?)</b>)RE"}, webpage,
                            "categories");
    if (cats) {
        std::vector<std::string> cs;
        std::stringstream ss(*cats);
        std::string tok;
        while (std::getline(ss, tok, ',')) {
            auto t = trim(tok);
            if (!t.empty()) cs.push_back(t);
        }
        out.set("categories", arr_from(cs));
    }
    Value subtitles = Value::object({});
    {
        Value fr = Value::array({});
        if (main_v && main_v->is_object()) {
            const Value* vt = main_v->find("vtt_tracks");
            if (vt && vt->is_object()) {
                for (const auto& kv : vt->as_object()) {
                    if (kv.second.is_string())
                        fr.as_array().push_back(
                            Value::object({{"url", Value(kv.second.as_string())}}));
                }
            }
        }
        subtitles.set("fr", fr);
    }
    out.set("subtitles", subtitles);
    return out;
IE_END

// ---- streamable.py ----
IE_CLASS(StreamableIE, "Streamable",
         R"RE(https?://streamable\.com/(?:[es]/)?(?P<id>\w+))RE")
    std::string video_id = match_id(url).value_or("");
    auto video = download_json(ctx.fetch, "https://ajax.streamable.com/videos/" + video_id,
                               video_id);
    if (!video || !video->is_object()) throw ExtractorError("Unable to extract video");
    const Value* status = video->find("status");
    long long st = status ? int_or_none(*status).value_or(0) : 0;
    if (st != 2)
        throw ExtractorError(
            "This video is currently unavailable. It may still be uploading or processing.",
            true);
    std::string title = jstr(*video, "reddit_title").value_or("");
    if (title.empty()) title = jstr(*video, "title").value_or("");
    Value formats = Value::array({});
    const Value* files = video->find("files");
    if (files && files->is_object()) {
        for (const auto& kv : files->as_object()) {
            const Value& info = kv.second;
            if (!info.is_object()) continue;
            auto furl = jstr(info, "url");
            if (!furl || furl->empty()) continue;
            Value f = Value::object({{"format_id", Value(kv.first)},
                                     {"url", Value(proto_relative_url(*furl))}});
            const Value* w = info.find("width");
            if (w) {
                auto v = int_or_none(*w);
                if (v) f.set("width", Value(static_cast<double>(*v)));
            }
            const Value* h = info.find("height");
            if (h) {
                auto v = int_or_none(*h);
                if (v) f.set("height", Value(static_cast<double>(*v)));
            }
            const Value* sz = info.find("size");
            if (sz) {
                auto v = int_or_none(*sz);
                if (v) f.set("filesize", Value(static_cast<double>(*v)));
            }
            const Value* fr = info.find("framerate");
            if (fr) {
                auto v = int_or_none(*fr);
                if (v) f.set("fps", Value(static_cast<double>(*v)));
            }
            const Value* br = info.find("bitrate");
            if (br) {
                auto v = float_or_none(*br, 1000);
                if (v) f.set("vbr", Value(*v));
            }
            const Value* im = info.find("input_metadata");
            if (im && im->is_object()) {
                auto vc = jstr(*im, "video_codec_name");
                if (vc) {
                    auto pc = parse_codecs(*vc);
                    if (pc.vcodec) f.set("vcodec", Value(*pc.vcodec));
                }
                auto ac = jstr(*im, "audio_codec_name");
                if (ac) {
                    auto pc = parse_codecs(*ac);
                    if (pc.acodec) f.set("acodec", Value(*pc.acodec));
                }
            }
            formats.as_array().push_back(f);
        }
    }
    Value out = Value::object({{"id", Value(video_id)},
                               {"title", Value(title)},
                               {"formats", formats}});
    if (auto d = jstr(*video, "description")) out.set("description", Value(*d));
    if (auto t = jstr(*video, "thumbnail_url"))
        out.set("thumbnail", Value(proto_relative_url(*t)));
    const Value* owner = video->find("owner");
    if (owner && owner->is_object()) {
        auto un = jstr(*owner, "user_name");
        if (un) out.set("uploader", Value(*un));
    }
    const Value* da = video->find("date_added");
    if (da) {
        auto v = float_or_none(*da);
        if (v) out.set("timestamp", Value(*v));
    }
    const Value* dur = video->find("duration");
    if (dur) {
        auto v = float_or_none(*dur);
        if (v) out.set("duration", Value(*v));
    }
    const Value* plays = video->find("plays");
    if (plays) {
        auto v = int_or_none(*plays);
        if (v) out.set("view_count", Value(static_cast<double>(*v)));
    }
    return out;
IE_END

// ---- gopro.py ----
IE_CLASS(GoProIE, "GoPro",
         R"RE(https?://(www\.)?gopro\.com/v/(?P<id>[A-Za-z0-9]+))RE")
    std::string video_id = match_id(url).value_or("");
    std::string webpage = ctx.webpage(url, video_id).value_or("");
    Value metadata = search_json(R"(window\.__reflectData\s*=)", webpage, "metadata", video_id);
    const Value* cm = metadata.is_object() ? metadata.find("collectionMedia") : nullptr;
    const Value* video_info =
        cm && cm->is_array() && !cm->as_array().empty() ? &cm->as_array()[0] : nullptr;
    if (!video_info || !video_info->is_object())
        throw ExtractorError("Unable to extract video info");
    std::string media_id = jstr_or_num(*video_info, "id").value_or("");
    auto media_data = download_json(
        ctx.fetch, "https://api.gopro.com/media/" + media_id + "/download", video_id);
    Value formats = Value::array({});
    const Value* emb = media_data ? media_data->find("_embedded") : nullptr;
    const Value* variations = emb && emb->is_object() ? emb->find("variations") : nullptr;
    if (variations && variations->is_array()) {
        for (const auto& fmt : variations->as_array()) {
            if (!fmt.is_object()) continue;
            auto furl = jstr(fmt, "url");
            if (!furl) continue;
            auto uu = url_or_none(*furl);
            if (!uu) continue;
            Value f = Value::object({{"url", Value(*uu)}});
            if (auto v = jstr(fmt, "quality")) f.set("format_id", Value(*v));
            if (auto v = jstr(fmt, "label")) f.set("format_note", Value(*v));
            if (auto v = jstr(fmt, "type")) f.set("ext", Value(*v));
            const Value* w = fmt.find("width");
            if (w) {
                auto v = int_or_none(*w);
                if (v) f.set("width", Value(static_cast<double>(*v)));
            }
            const Value* h = fmt.find("height");
            if (h) {
                auto v = int_or_none(*h);
                if (v) f.set("height", Value(static_cast<double>(*v)));
            }
            formats.as_array().push_back(f);
        }
    }
    std::optional<std::string> title;
    const Value* coll = metadata.is_object() ? metadata.find("collection") : nullptr;
    if (coll && coll->is_object()) {
        auto t = jstr(*coll, "title");
        if (t) title = str_or_none(Value(*t));
    }
    if (!title) title = html_search_meta({"og:title", "twitter:title"}, webpage, "title",
                                         SearchOpts{false});
    if (!title) {
        auto t = rx_opt(ctx, {R"RE(<title[^>]*>([^<]+)</title>)RE"}, webpage, "title");
        if (t) title = remove_end(*t, " | GoPro");
    }
    if (title) {
        std::string t = *title;
        size_t p = 0;
        while ((p = t.find("\\n", p)) != std::string::npos) t.replace(p, 2, " ");
        title = t;
    }
    Value out = Value::object({{"id", Value(video_id)}, {"formats", formats}});
    if (title) out.set("title", Value(*title));
    auto thumb = html_search_meta({"og:image", "twitter:image"}, webpage, "thumbnail",
                                  SearchOpts{false});
    if (thumb) {
        auto u = url_or_none(*thumb);
        if (u) out.set("thumbnail", Value(*u));
    }
    if (coll && coll->is_object()) {
        auto ca = jstr(*coll, "created_at");
        if (ca) {
            auto ts = unified_timestamp(*ca);
            if (ts) out.set("timestamp", Value(static_cast<double>(*ts)));
        }
    }
    const Value* account = metadata.is_object() ? metadata.find("account") : nullptr;
    if (account && account->is_object()) {
        auto nick = jstr(*account, "nickname");
        if (nick) {
            auto s = str_or_none(Value(*nick));
            if (s) out.set("uploader_id", Value(*s));
        }
    }
    const Value* sd = video_info->find("source_duration");
    if (sd) {
        auto v = int_or_none(*sd);
        if (v) out.set("duration", Value(static_cast<double>(*v)));
    }
    auto artist = jstr(*video_info, "music_track_artist");
    if (artist && !artist->empty()) out.set("artist", Value(*artist));
    auto track = jstr(*video_info, "music_track_name");
    if (track && !track->empty()) out.set("track", Value(*track));
    return out;
IE_END

// ---- ndtv.py ----
IE_CLASS(NDTVIE, "NDTV",
         R"RE(https?://(?:[^/]+\.)?ndtv\.com/(?:[^/]+/)*videos?/?(?:[^/]+/)*[^/?^&]+-(?P<id>\d+))RE")
    std::string video_id = match_id(url).value_or("");
    std::string webpage = ctx.webpage(url, video_id).value_or("");
    auto title_raw = rx_opt(ctx, {R"RE(__title\s*=\s*'([^']+)')RE"}, webpage, "title");
    std::string title = url_unquote_plus(
        title_raw.value_or(og_search_title(webpage, SearchOpts{false}).value_or("")));
    std::string filename =
        rx_fatal(ctx, {R"RE((?:__)?filename\s*[:=]\s*'([^']+)')RE"}, webpage, "video filename");
    std::string stripped = filename;
    stripped.erase(0, stripped.find_first_not_of('/'));
    std::string video_url =
        urljoin("https://ndtvod.bc-ssl.cdn.bitgravity.com/23372/ndtv/", stripped).value_or("");
    std::optional<double> duration;
    if (auto d = rx_opt(ctx, {R"RE((?:__)?duration\s*[:=]\s*'([^']+)')RE"}, webpage, "duration"))
        duration = parse_duration(*d);
    std::optional<std::string> upload_date;
    {
        auto pd = html_search_meta({"publish-date"}, webpage, "upload date", SearchOpts{false});
        if (!pd) pd = html_search_meta({"uploadDate"}, webpage, "upload date", SearchOpts{false});
        if (!pd)
            pd = rx_opt(ctx, {R"RE(datePublished"\s*:\s*"([^"]+)")RE"}, webpage, "upload date");
        if (pd) upload_date = unified_strdate(*pd);
    }
    std::string description =
        remove_end(og_search_description(webpage, SearchOpts{false}).value_or(""), " (Read more)");
    Value out = Value::object({{"id", Value(video_id)},
                               {"url", Value(video_url)},
                               {"title", Value(title)},
                               {"description", Value(description)}});
    if (auto t = og_search_thumbnail(webpage, SearchOpts{false}))
        out.set("thumbnail", Value(*t));
    if (duration) out.set("duration", Value(*duration));
    if (upload_date) out.set("upload_date", Value(*upload_date));
    return out;
IE_END

// ---- manyvids.py ----
IE_CLASS(ManyVidsIE, "ManyVids",
         R"RE((?i)https?://(?:www\.)?manyvids\.com/video/(?P<id>\d+))RE")
    std::string video_id = match_id(url).value_or("");
    const std::string api_base = "https://www.manyvids.com/bff/store/video";
    auto private_j = download_json(ctx.fetch, api_base + "/" + video_id + "/private", video_id);
    const Value* video_data = private_j ? private_j->find("data") : nullptr;
    if (!video_data || !video_data->is_object())
        throw ExtractorError("Unable to extract video data");
    Value formats = Value::array({});
    bool preview_only = true;
    for (auto [format_id, path] : std::vector<std::pair<std::string, std::vector<std::string>>>{
             {"preview", {"teaser", "filepath"}},
             {"transcoded", {"transcodedFilepath"}},
             {"filepath", {"filepath"}}}) {
        const Value* cur = video_data;
        for (const auto& k : path) {
            cur = cur && cur->is_object() ? cur->find(k) : nullptr;
            if (!cur) break;
        }
        std::optional<std::string> format_url;
        if (cur && cur->is_string()) format_url = url_or_none(cur->as_string());
        if (!format_url) continue;
        if (determine_ext(*format_url) == "m3u8") {
            M3u8Opts o;
            o.ext = "mp4";
            o.m3u8_id = format_id;
            for (auto& f : ctx.m3u8_formats(*format_url, video_id, o))
                formats.as_array().push_back(f);
        } else {
            Value f = Value::object({{"url", Value(*format_url)},
                                     {"format_id", Value(format_id)}});
            if (format_id == "preview") f.set("preference", Value(-10.0));
            if (format_id == "filepath") f.set("quality", Value(10.0));
            auto h = rx_opt(ctx, {R"RE(_(\d{2,3}[02468])_)RE"}, *format_url, "height");
            if (h) {
                auto hv = int_or_none(Value(*h));
                if (hv) f.set("height", Value(static_cast<double>(*hv)));
            }
            formats.as_array().push_back(f);
        }
        if (format_id != "preview") preview_only = false;
    }
    auto public_j = download_json(ctx.fetch, api_base + "/" + video_id, video_id, std::nullopt,
                                  false);
    const Value* metadata = public_j ? public_j->find("data") : nullptr;
    std::optional<std::string> title;
    if (metadata && metadata->is_object()) {
        auto t = jstr(*metadata, "title");
        if (t) {
            auto c = clean_html(*t);
            if (c) title = c;
        }
    }
    if (preview_only) {
        std::string t = title.value_or("");
        if (!t.empty()) t += " ";
        t += "(Preview)";
        title = t;
        video_id += "-preview";
        if (ctx.warn)
            ctx.warn("Only extracting preview. Video may be paid or subscription only.");
    }
    Value out = Value::object({{"id", Value(video_id)}, {"formats", formats}});
    if (title) out.set("title", Value(*title));
    if (metadata && metadata->is_object()) {
        if (auto d = jstr(*metadata, "description")) {
            auto c = clean_html(*d);
            if (c) out.set("description", Value(*c));
        }
        const Value* model = metadata->find("model");
        if (model && model->is_object()) {
            auto dn = jstr(*model, "displayName");
            if (dn) {
                auto c = clean_html(*dn);
                if (c) out.set("uploader", Value(*c));
            }
        }
        std::optional<std::string> thumb;
        for (const char* k : {"screenshot", "thumbnail"}) {
            auto v = jstr(*metadata, k);
            if (v) {
                auto u = url_or_none(*v);
                if (u) {
                    thumb = u;
                    break;
                }
            }
        }
        if (thumb) out.set("thumbnail", Value(*thumb));
        const Value* views = metadata->find("views");
        if (views) {
            auto v = views->is_number()
                         ? int_or_none(*views)
                         : (views->is_string() ? parse_count(views->as_string()) : std::nullopt);
            if (v) out.set("view_count", Value(static_cast<double>(*v)));
        }
        const Value* likes = metadata->find("likes");
        if (likes) {
            auto v = likes->is_number()
                         ? int_or_none(*likes)
                         : (likes->is_string() ? parse_count(likes->as_string()) : std::nullopt);
            if (v) out.set("like_count", Value(static_cast<double>(*v)));
        }
        if (auto ld = jstr(*metadata, "launchDate")) {
            auto ts = parse_iso8601(*ld);
            if (ts) out.set("release_timestamp", Value(static_cast<double>(*ts)));
        }
        const Value* vd = metadata->find("videoDuration");
        if (vd) {
            auto v = parse_duration(*vd);
            if (v) out.set("duration", Value(*v));
        }
        const Value* tag_list = metadata->find("tagList");
        if (tag_list && tag_list->is_array()) {
            std::vector<std::string> tags;
            for (const auto& t : tag_list->as_array()) {
                auto l = jstr(t, "label");
                if (l) tags.push_back(*l);
            }
            if (!tags.empty()) out.set("tags", arr_from(tags));
        }
    }
    return out;
IE_END

// ---- sina.py ----
// The token branch (HEAD redirect to find the video id) is not ported:
// it needs _download_webpage_handle with a HEAD request.
IE_CLASS(SinaIE, "Sina",
         R"RE(https?://(?:[^/?#]+\.)?video\.sina\.com\.cn/(?:(?:view/|.*\#)(?P<id>\d+)|.+?/(?P<pseudo_id>[^/?#]+)(?:\.s?html)|api/sinawebApi/outplay\.php/(?P<token>.+?)\.swf))RE")
    auto [named, groups] = match_valid_url(url);
    std::string video_id = named.count("id") ? named.at("id") : "";
    if (video_id.empty()) {
        if (named.count("token"))
            throw ExtractorError("Sina token URLs are not supported", true);
        std::string pseudo_id = named.count("pseudo_id") ? named.at("pseudo_id") : "";
        std::string webpage = ctx.webpage(url, pseudo_id).value_or("");
        auto error = get_element_by_attribute("class", "errtitle", webpage);
        if (error) {
            auto c = clean_html(*error);
            throw ExtractorError("Sina said: " + c.value_or(""), true);
        }
        video_id = rx_fatal(ctx, {R"RE(video_id\s*:\s*'(\d+)')RE"}, webpage, "video id");
    }
    auto video_data_j = download_json(ctx.fetch, "http://s.video.sina.com.cn/video/h5play",
                                      video_id, std::nullopt, true, std::nullopt, {},
                                      {{"video_id", video_id}});
    if (!video_data_j || !video_data_j->is_object())
        throw ExtractorError("Unable to extract video data");
    const Value* code = video_data_j->find("code");
    long long code_v = code ? int_or_none(*code).value_or(0) : 0;
    if (code_v != 1) {
        std::string msg = jstr(*video_data_j, "message").value_or("");
        throw ExtractorError("Sina said: " + msg, true);
    }
    const Value* video_data = video_data_j->find("data");
    if (!video_data || !video_data->is_object())
        throw ExtractorError("Unable to extract video data");
    std::string title = jstr(*video_data, "title").value_or("");
    std::optional<std::string> description = jstr(*video_data, "description");
    if (description) description = strip_or_none(*description);
    Value formats = Value::array({});
    const Value* videos = video_data->find("videos");
    const Value* mp4s = videos && videos->is_object() ? videos->find("mp4") : nullptr;
    if (mp4s && mp4s->is_object()) {
        for (const auto& kv : mp4s->as_object()) {
            if (!kv.second.is_object()) continue;
            auto file_api = jstr(kv.second, "file_api");
            auto file_id = jstr(kv.second, "file_id");
            if (!file_api || !file_id) continue;
            Value f = Value::object(
                {{"format_id", Value(kv.first)},
                 {"url", Value(update_url_query(*file_api, {{"vid", {*file_id}}}))},
                 {"quality", Value(static_cast<double>(
                                  qualities_quality({"cif", "sd", "hd", "fhd", "ffd"},
                                                    kv.first)))},
                 {"ext", Value("mp4")}});
            formats.as_array().push_back(f);
        }
    }
    Value out = Value::object({{"id", Value(video_id)},
                               {"title", Value(title)},
                               {"formats", formats}});
    if (description) out.set("description", Value(*description));
    if (auto t = jstr(*video_data, "image")) out.set("thumbnail", Value(*t));
    const Value* len = video_data->find("length");
    if (len) {
        auto v = int_or_none(*len);
        if (v) out.set("duration", Value(static_cast<double>(*v)));
    }
    const Value* ct = video_data->find("create_time");
    if (ct) {
        auto v = int_or_none(*ct);
        if (v) out.set("timestamp", Value(static_cast<double>(*v)));
    }
    return out;
IE_END

// ---- embedly.py ----
IE_CLASS(EmbedlyIE, "Embedly",
         R"RE(https?://(?:www|cdn\.)?embedly\.com/widgets/media\.html\?(?:[^#]*?&)?(?:src|url)=(?:[^#&]+))RE")
    auto qs = parse_qs(url);
    const std::vector<std::string>* url_vals = qs.get("url");
    const std::vector<std::string>* src_vals = qs.get("src");
    std::optional<std::string> src;
    if (url_vals && !url_vals->empty()) src = url_unquote((*url_vals)[0]);
    else if (src_vals && !src_vals->empty()) src = url_unquote((*src_vals)[0]);
    if (src && src->find("youtube.com") != std::string::npos &&
        src->find("list=") != std::string::npos)
        return url_result(*src, "YoutubeTab");
    std::optional<std::string> smuggle_src;
    if (src_vals && !src_vals->empty()) smuggle_src = url_unquote((*src_vals)[0]);
    else if (url_vals && !url_vals->empty()) smuggle_src = url_unquote((*url_vals)[0]);
    if (!smuggle_src) throw ExtractorError("Unable to extract embed URL");
    return url_result(smuggle_url(*smuggle_src,
                                  Value::object({{"referer", Value(url)}})));
IE_END

// ---- libsyn.py ----
IE_CLASS(LibsynIE, "Libsyn",
         R"RE((?P<mainurl>https?://html5-player\.libsyn\.com/embed/episode/id/(?P<id>[0-9]+)))RE")
    std::string video_id = match_id(url).value_or("");
    std::string webpage = ctx.webpage(url, video_id).value_or("");
    auto data_opt = parse_json_ie(rx_fatal(ctx, {R"RE(var\s+playlistItem\s*=\s*(\{.+?\});)RE"},
                                                webpage, "playlist item"),
                                        video_id);
    if (!data_opt) throw ExtractorError("Unable to extract playlist item");
    Value data = *data_opt;
    std::optional<std::string> episode_title = jstr(data, "item_title");
    if (!episode_title) episode_title = get_element_by_class("episode-title", webpage);
    if (!episode_title) {
        auto t = rx_opt(ctx, {R"RE(data-title="([^"]+)")RE", R"RE(<title>(.+?)</title>)RE"},
                        webpage, "episode title");
        if (t) episode_title = t;
    }
    if (episode_title) episode_title = strip_or_none(*episode_title);
    if (!episode_title) throw ExtractorError("Unable to extract episode title");
    std::optional<std::string> podcast_title;
    {
        auto h3 = rx_opt(ctx, {R"RE(<h3>([^<]+)</h3>)RE"}, webpage, "podcast title");
        if (!h3) h3 = get_element_by_class("podcast-title", webpage);
        if (h3) {
            auto c = clean_html(*h3);
            if (c) podcast_title = strip_or_none(*c);
        }
    }
    std::string title = podcast_title ? (*podcast_title + " - " + *episode_title) : *episode_title;
    Value formats = Value::array({});
    for (auto [key, format_id] : std::vector<std::pair<std::string, std::string>>{
             {"media_url_libsyn", "libsyn"}, {"media_url", "main"}, {"download_link", "download"}}) {
        auto u = jstr(data, key);
        if (!u || u->empty()) continue;
        formats.as_array().push_back(Value::object(
            {{"url", Value(*u)}, {"format_id", Value(format_id)}}));
    }
    std::optional<std::string> description;
    {
        auto d = html_rx_opt(ctx, {R"RE(<p\s+id="info_text_body">(.+?)</p>)RE"}, webpage,
                             "description");
        if (d) {
            std::string s = *d;
            std::string nbsp = "\u00A0";
            size_t p = 0;
            while ((p = s.find(nbsp, p)) != std::string::npos) s.replace(p, nbsp.size(), " ");
            description = strip_or_none(s);
        }
    }
    std::optional<std::string> release_date;
    {
        auto d = rx_opt(ctx, {R"RE(<div class="release_date">Released: ([^<]+)<)RE"}, webpage,
                        "release date");
        if (!d) d = jstr(data, "release_date");
        if (d) release_date = unified_strdate(*d);
    }
    Value out = Value::object({{"id", Value(video_id)},
                               {"title", Value(title)},
                               {"formats", formats}});
    if (description) out.set("description", Value(*description));
    if (auto t = jstr(data, "thumbnail_url")) out.set("thumbnail", Value(*t));
    if (release_date) out.set("upload_date", Value(*release_date));
    if (auto d = jstr(data, "duration")) {
        auto v = parse_duration(*d);
        if (v) out.set("duration", Value(*v));
    }
    return out;
IE_END

// ---- museai.py ----
IE_CLASS(MuseAIIE, "MuseAI",
         R"RE(https?://(?:www\.)?muse\.ai/(?:v|embed)/(?P<id>\w+))RE")
    std::string video_id = match_id(url).value_or("");
    std::string webpage = ctx.webpage("https://muse.ai/embed/" + video_id, video_id).value_or("");
    Value data = search_json(R"(player\.setData\()", webpage, "player data", video_id, "",
                             R"({(?s:.+)})", true, std::nullopt,
                             [](const std::string& s) { return js_to_json(s); });
    auto source_url = jstr(data, "url");
    if (!source_url || !url_or_none(*source_url))
        throw ExtractorError("Unable to extract video URL");
    Value formats = Value::array({});
    {
        Value f = Value::object({{"url", Value(*source_url)},
                                 {"format_id", Value("source")},
                                 {"quality", Value(1.0)}});
        auto fn = jstr(data, "filename");
        if (fn) {
            auto e = determine_ext(*fn);
            if (e && !e->empty()) f.set("ext", Value(*e));
        }
        const Value* w = data.find("width");
        if (w) {
            auto v = int_or_none(*w);
            if (v) f.set("width", Value(static_cast<double>(*v)));
        }
        const Value* h = data.find("height");
        if (h) {
            auto v = int_or_none(*h);
            if (v) f.set("height", Value(static_cast<double>(*v)));
        }
        const Value* sz = data.find("size");
        if (sz) {
            auto v = int_or_none(*sz);
            if (v) f.set("filesize", Value(static_cast<double>(*v)));
        }
        formats.as_array().push_back(f);
    }
    if (source_url->size() >= 5 && source_url->substr(source_url->size() - 5) == "/data") {
        std::string base = source_url->substr(0, source_url->size() - 5) + "/videos";
        M3u8Opts o;
        o.fatal = false;
        o.m3u8_id = "hls";
        for (auto& f : ctx.m3u8_formats(base + "/hls.m3u8", video_id, o))
            formats.as_array().push_back(f);
        ManifestOpts mo;
        mo.fatal = false;
        mo.mpd_id = "dash";
        for (auto& f : ctx.mpd_formats(base + "/dash.mpd", video_id, mo))
            formats.as_array().push_back(f);
    }
    Value out = Value::object({{"id", Value(video_id)}, {"formats", formats}});
    if (auto t = jstr(data, "title")) out.set("title", Value(*t));
    if (auto d = jstr(data, "description")) out.set("description", Value(*d));
    const Value* dur = data.find("duration");
    if (dur) {
        auto v = float_or_none(*dur);
        if (v) out.set("duration", Value(*v));
    }
    const Value* tc = data.find("tcreated");
    if (tc) {
        auto v = int_or_none(*tc);
        if (v) out.set("timestamp", Value(static_cast<double>(*v)));
    }
    if (auto u = jstr(data, "owner_name")) out.set("uploader", Value(*u));
    if (auto u = jstr(data, "owner_username")) out.set("uploader_id", Value(*u));
    const Value* views = data.find("views");
    if (views) {
        auto v = int_or_none(*views);
        if (v) out.set("view_count", Value(static_cast<double>(*v)));
    }
    const Value* mature = data.find("mature");
    if (mature && mature->is_bool() && mature->as_bool()) out.set("age_limit", Value(18.0));
    auto vis = jstr(data, "visibility");
    if (vis && (*vis == "private" || *vis == "unlisted")) out.set("availability", Value(*vis));
    else out.set("availability", Value("public"));
    return out;
IE_END

// ---- piapro.py ----
IE_CLASS(PiaproIE, "Piapro",
         R"RE(https?://piapro\.jp/(?:t|content)/(?P<id>[\w-]+)/?)RE")
    std::string video_id = match_id(url).value_or("");
    std::string webpage = ctx.webpage(url, video_id).value_or("");
    std::string category_id = rx_fatal(ctx, {R"RE(categoryId=(.+)">)RE"}, webpage, "category");
    if (category_id != "1" && category_id != "2" && category_id != "21" && category_id != "22" &&
        category_id != "23" && category_id != "24" && category_id != "25")
        throw ExtractorError("The URL does not contain audio.", true);
    auto extract_info = [&](const std::string& name) -> std::optional<std::string> {
        // [：:] (full-width colon in a bracket class) never matches in
        // std::regex; try the two literal colons as separate patterns.
        return rx_opt(ctx,
                      {name + R"RE(：\s*([\d\s,:/]+)\s*</p>)RE",
                       name + R"RE(:\s*([\d\s,:/]+)\s*</p>)RE"},
                      webpage, "info");
    };
    std::string audio_url = rx_fatal(ctx, {R"RE(\"url\":\s*\"(.*?)\")RE"}, webpage, "audio url");
    Value out = Value::object({{"id", Value(video_id)},
                               {"url", Value(audio_url)},
                               {"ext", Value("mp3")},
                               {"vcodec", Value("none")}});
    if (auto t = get_element_by_class("contents_title", webpage)) {
        auto c = clean_html(*t);
        if (c) out.set("title", Value(*c));
    }
    if (auto d = get_element_by_class("contents_description", webpage)) {
        auto c = clean_html(*d);
        if (c) out.set("description", Value(*c));
    }
    if (auto u = get_element_by_class("contents_creator_txt", webpage)) {
        auto c = clean_html(*u);
        if (c) out.set("uploader", Value(*c));
    }
    if (auto creator = get_element_by_class("contents_creator", webpage)) {
        auto uid = rx_opt(ctx, {R"RE(<a\s+href="/([^"]+)")RE"}, *creator, "uploader id");
        if (uid) out.set("uploader_id", Value(*uid));
    }
    if (auto d = extract_info("投稿日")) {
        auto ts = unified_timestamp(*d, false);
        if (ts) out.set("timestamp", Value(static_cast<double>(*ts)));
    }
    if (auto d = extract_info("長さ")) {
        auto v = parse_duration(*d);
        if (v) out.set("duration", Value(*v));
    }
    if (auto v = extract_info("閲覧数")) {
        auto n = str_to_int(*v);
        if (n) out.set("view_count", Value(static_cast<double>(*n)));
    }
    if (auto t = html_search_meta({"twitter:image"}, webpage, "thumbnail", SearchOpts{false}))
        out.set("thumbnail", Value(*t));
    if (auto s = extract_info("サイズ")) {
        std::string ss = *s;
        ss.erase(std::remove(ss.begin(), ss.end(), ','), ss.end());
        auto fs = parse_filesize(ss);
        if (fs) out.set("filesize_approx", Value(static_cast<double>(*fs)));
    }
    return out;
IE_END

// ---- gbnews.py ----
IE_CLASS(GBNewsIE, "GBNews",
         R"RE(https?://(?:www\.)?gbnews\.(?:uk|com)/(?:\w+/)?(?P<id>[^#?]+))RE")
    auto [named, groups] = match_valid_url(url);
    std::string video_id = named.count("id") ? named.at("id") : "";
    std::string display_id = video_id;
    {
        size_t p = display_id.rfind('/');
        if (p != std::string::npos) display_id = display_id.substr(p + 1);
    }
    std::string webpage = ctx.webpage(url, video_id).value_or("");
    std::optional<std::string> data_id;
    std::optional<std::string> data_env;
    std::optional<std::string> data_uvid;
    std::optional<std::string> data_key;
    std::optional<std::string> data_type;
    for (const auto& el : get_elements_html_by_class("simplestream", webpage)) {
        if (el.find("sidebar") != std::string::npos) continue;
        Value attrs = extract_attributes(el);
        data_id = jstr(attrs, "data-id");
        data_env = jstr(attrs, "data-env");
        data_uvid = jstr(attrs, "data-uvid");
        data_key = jstr(attrs, "data-key");
        data_type = jstr(attrs, "data-type");
    }
    if (!data_id) throw ExtractorError("Could not find video element", true);
    std::string endpoint_id = data_id.value_or("GB003");
    std::string env = data_env.value_or("production");
    auto endpoint_j = download_json(ctx.fetch, "https://mm-v2.simplestream.com/ssmp/api.php",
                                    video_id, std::nullopt, true, std::nullopt, {},
                                    {{"id", endpoint_id}, {"env", env}});
    std::optional<std::string> endpoint;
    if (endpoint_j) {
        const Value* resp = endpoint_j->find("response");
        const Value* host = resp && resp->is_object() ? resp->find("api_hostname") : nullptr;
        if (host && host->is_string()) endpoint = url_or_none(host->as_string());
    }
    if (!endpoint) throw ExtractorError("No API host found");
    std::string uvid = data_uvid.value_or("");
    std::string video_type = data_type.value_or("vod");
    if (video_type.empty()) video_type = "vod";
    std::map<std::string, std::string> stream_q;
    if (data_key) stream_q["key"] = *data_key;
    stream_q["platform"] = "safari";
    auto stream_data = download_json(ctx.fetch,
                                     *endpoint + "/api/" + video_type + "/stream/" + uvid, uvid,
                                     std::nullopt, true, std::nullopt, {}, stream_q);
    const Value* resp2 = stream_data ? stream_data->find("response") : nullptr;
    const Value* drm = resp2 && resp2->is_object() ? resp2->find("drm") : nullptr;
    if (drm && !drm->is_null() && ctx.warn) ctx.warn("DRM protected");
    std::optional<std::string> stream_url;
    if (resp2 && resp2->is_object()) {
        auto s = jstr(*resp2, "stream");
        if (s) stream_url = url_or_none(*s);
    }
    Value formats = Value::array({});
    if (stream_url) {
        for (auto& f : ctx.m3u8_formats(*stream_url, uvid, M3u8Opts{.ext = "mp4"}))
            formats.as_array().push_back(f);
    }
    Value out = Value::object({{"id", Value(uvid)},
                               {"display_id", Value(display_id)},
                               {"formats", formats},
                               {"is_live", Value(video_type == "live")}});
    if (auto t = og_search_title(webpage, SearchOpts{false})) out.set("title", Value(*t));
    if (auto d = og_search_description(webpage, SearchOpts{false}))
        out.set("description", Value(*d));
    if (auto t = og_search_thumbnail(webpage, SearchOpts{false})) out.set("thumbnail", Value(*t));
    return out;
IE_END

// ---- mediaklikk.py ----
IE_CLASS(MediaKlikkIE, "MediaKlikk",
         R"RE(https?://(?:www\.)?(?:mediaklikk|m4sport|hirado)\.hu/.*?(?:videok?|cikk)/(?:(?P<year>[0-9]{4})/(?P<month>[0-9]{1,2})/(?P<day>[0-9]{1,2})/)?(?P<id>[^/#?_]+))RE")
    auto [named, groups] = match_valid_url(url);
    std::string video_id = named.count("id") ? named.at("id") : "";
    std::string webpage = ctx.webpage(url, video_id).value_or("");
    Value player_data = search_json(R"(loadPlayer\((?:\s*["\'][^"\']+["\']\s*,)?)", webpage,
                                    "player data", video_id);
    std::string player_id = jstr_or_num(player_data, "contentId").value_or("");
    std::optional<std::string> title = jstr(player_data, "title");
    if (!title || title->empty())
        title = og_search_title(webpage, SearchOpts{false});
    if (!title || title->empty())
        title = html_rx_opt(ctx, {R"RE(<h\d+\b[^>]+\bclass="article_title">([^<]+)<)RE"}, webpage,
                            "title");
    std::optional<std::string> upload_date;
    if (named.count("year")) {
        upload_date = unified_strdate(named.at("year") + "-" + named.at("month") + "-" +
                                      named.at("day"));
    }
    if (!upload_date) {
        auto d = html_rx_opt(ctx, {R"RE(<p+\b[^>]+\\bclass="article_date">([^<]+)<)RE"}, webpage,
                             "upload date");
        if (d) upload_date = unified_strdate(*d);
    }
    auto token = jstr(player_data, "video");
    if (token) token = url_unquote(*token);
    Value pd = player_data;
    pd.set("video", Value(token.value_or("")));
    std::map<std::string, std::string> pq;
    for (const auto& kv : pd.as_object()) {
        if (kv.second.is_string()) pq[kv.first] = kv.second.as_string();
        else if (kv.second.is_number())
            pq[kv.first] = std::to_string((long long)kv.second.as_number());
    }
    std::string player_page =
        ctx.webpage("https://player.mediaklikk.hu/playernew/player.php", player_id, true,
                    std::nullopt, pq, {{"Referer", url}})
            .value_or("");
    Value player_json = search_json(R"(\bpl\.setup\s*\()", player_page, "player setup",
                                    player_id, R"(\);)");
    std::optional<std::string> playlist_url;
    const Value* playlist = player_json.is_object() ? player_json.find("playlist") : nullptr;
    if (playlist && playlist->is_array()) {
        for (const auto& item : playlist->as_array()) {
            if (!item.is_object()) continue;
            auto type = jstr(item, "type");
            if (type && *type == "hls") {
                auto f = jstr(item, "file");
                if (f) {
                    playlist_url = url_or_none(*f);
                    break;
                }
            }
        }
    }
    if (!playlist_url) throw ExtractorError("Unable to extract playlist url");
    auto [formats_v, subtitles] = ctx.m3u8_formats_and_subtitles(*playlist_url, player_id);
    Value formats = Value::array({});
    for (auto& f : formats_v) formats.as_array().push_back(f);
    Value out = Value::object({{"id", Value(player_id)},
                               {"display_id", Value(video_id)},
                               {"formats", formats},
                               {"subtitles", subtitles}});
    if (title) out.set("title", Value(*title));
    if (upload_date) out.set("upload_date", Value(*upload_date));
    auto bg = jstr(player_data, "bgImage");
    if (bg) out.set("thumbnail", Value(*bg));
    else if (auto t = og_search_thumbnail(webpage, SearchOpts{false}))
        out.set("thumbnail", Value(*t));
    return out;
IE_END

// ---- pornbox.py ----
IE_CLASS(PornboxIE, "Pornbox",
         R"RE(https?://(?:www\.)?pornbox\.com/application/watch-page/(?P<id>[0-9]+))RE")
    std::string video_id = match_id(url).value_or("");
    auto public_data = download_json(ctx.fetch, "https://pornbox.com/contents/" + video_id,
                                     video_id);
    if (!public_data || !public_data->is_object())
        throw ExtractorError("Unable to extract public data");
    Value subtitles = Value::object({});
    {
        const Value* subs = public_data->find("subtitles");
        if (subs && subs->is_array()) {
            for (const auto& cc : subs->as_array()) {
                if (!cc.is_string()) continue;
                subtitles.set(cc.as_string(),
                              Value::array({Value::object(
                                  {{"url", Value("https://pornbox.com/contents/" + video_id +
                                                 "/subtitles/" + cc.as_string())},
                                   {"ext", Value("srt")}})}) );
            }
        }
    }
    bool is_free_scene = false;
    {
        const Value* price = public_data->find("price");
        const Value* avail =
            price && price->is_object() ? price->find("is_available_for_free") : nullptr;
        if (avail && avail->is_bool()) is_free_scene = avail->as_bool();
    }
    const Value* is_purchased = public_data->find("is_purchased");
    bool purchased = is_purchased && is_purchased->is_bool() && is_purchased->as_bool();
    if (!purchased || !is_free_scene)
        throw ExtractorError(
            "You are either not logged in or do not have access to this scene. "
            "This video is only available to members. To access the video, please log in.",
            true);
    std::optional<long long> media_id;
    const Value* medias = public_data->find("medias");
    if (medias && medias->is_array()) {
        for (const auto& m : medias->as_array()) {
            if (!m.is_object()) continue;
            auto t = jstr(m, "title");
            if (t && *t == "Full video") {
                const Value* mid = m.find("media_id");
                if (mid) media_id = int_or_none(*mid);
                break;
            }
        }
    }
    if (!media_id) throw ExtractorError("Could not find stream id", true);
    auto stream_data = download_json(
        ctx.fetch, "https://pornbox.com/media/" + std::to_string(*media_id) + "/stream", video_id);
    Value formats = Value::array({});
    const Value* qualities_v = stream_data ? stream_data->find("qualities") : nullptr;
    if (qualities_v && qualities_v->is_array()) {
        for (const auto& q : qualities_v->as_array()) {
            if (!q.is_object()) continue;
            auto src = jstr(q, "src");
            if (!src || src->empty()) continue;
            Value f = Value::object({{"url", Value(*src)}});
            const Value* br = q.find("bitrate");
            if (br) {
                auto v = int_or_none(*br, 1000);
                if (v) f.set("vbr", Value(static_cast<double>(*v)));
            }
            auto qid = jstr(q, "quality");
            if (qid) {
                f.set("format_id", Value(*qid));
                f.set("quality", Value(static_cast<double>(
                                      qualities_quality({"web", "vga", "hd", "1080p", "4k", "8k"},
                                                        *qid))));
            }
            const Value* sz = q.find("size");
            if (sz && sz->is_string() && !sz->as_string().empty()) {
                auto num = int_or_none(Value(sz->as_string().substr(0, sz->as_string().size() - 1)));
                if (num) f.set("width", Value(static_cast<double>(*num)));
            }
            formats.as_array().push_back(f);
        }
    }
    Value out = Value::object({{"id", Value(video_id)}, {"formats", formats}, {"subtitles", subtitles},
                               {"age_limit", Value(18.0)},
                               {"availability", Value("needs_auth")}});
    if (auto t = jstr(*public_data, "scene_name")) out.set("title", Value(trim(*t)));
    if (auto d = jstr(*public_data, "small_description")) out.set("description", Value(trim(*d)));
    if (auto st = jstr(*public_data, "studio")) out.set("uploader", Value(*st));
    const Value* runtime = public_data->find("runtime");
    if (runtime) {
        auto v = parse_duration(*runtime);
        if (v) out.set("duration", Value(*v));
    }
    if (auto t = jstr(*public_data, "player_poster")) {
        auto u = url_or_none(*t);
        if (u) out.set("thumbnail", Value(*u));
    }
    const Value* studios = public_data->find("studios");
    if (studios && studios->is_object()) {
        auto rd = jstr(*studios, "release_date");
        if (rd) {
            auto ts = parse_iso8601(*rd);
            if (ts) out.set("timestamp", Value(static_cast<double>(*ts)));
        }
    }
    const Value* publish = public_data->find("publish_date");
    if (publish && publish->is_string() && !out.find("timestamp")) {
        auto ts = parse_iso8601(publish->as_string());
        if (ts) out.set("timestamp", Value(static_cast<double>(*ts)));
    }
    std::vector<std::string> cast;
    for (const char* k : {"models", "male_models"}) {
        const Value* arr = public_data->find(k);
        if (arr && arr->is_array()) {
            for (const auto& m : arr->as_array()) {
                auto n = jstr(m, "model_name");
                if (n) cast.push_back(*n);
            }
        }
    }
    if (!cast.empty()) out.set("cast", arr_from(cast));
    const Value* niches = public_data->find("niches");
    if (niches && niches->is_array()) {
        std::vector<std::string> tags;
        for (const auto& n : niches->as_array()) {
            auto t = jstr(n, "niche");
            if (t) tags.push_back(*t);
        }
        if (!tags.empty()) out.set("tags", arr_from(tags));
    }
    return out;
IE_END

// ---- podbayfm.py ----
static Value podbay_result_from_props(const Value& props) {
    Value out = Value::object({{"ext", Value("mp3")}, {"vcodec", Value("none")}});
    auto id = jstr_or_num(props, "_id");
    if (id) out.set("id", Value(*id));
    if (auto t = jstr(props, "title")) out.set("title", Value(*t));
    if (auto u = jstr(props, "mediaURL")) {
        auto uu = url_or_none(*u);
        if (uu) out.set("url", Value(*uu));
    }
    if (auto d = jstr(props, "description")) {
        auto c = clean_html(*d);
        if (c) out.set("description", Value(*c));
    }
    if (auto img = jstr(props, "image")) {
        auto dec = jwt_decode_hs256(*img);
        if (dec.is_object()) {
            auto u = jstr(dec, "url");
            if (u) {
                auto uu = url_or_none(*u);
                if (uu) out.set("thumbnail", Value(*uu));
            }
        }
    }
    const Value* ts = props.find("timestamp");
    if (ts) {
        auto v = int_or_none(*ts);
        if (v) out.set("timestamp", Value(static_cast<double>(*v)));
    }
    const Value* dur = props.find("duration");
    if (dur) {
        auto v = int_or_none(*dur);
        if (v) out.set("duration", Value(static_cast<double>(*v)));
    }
    return out;
}

IE_CLASS(PodbayFMIE, "PodbayFM",
         R"RE(https?://podbay\.fm/p/[^/?#]+/e/(?P<id>\d+))RE")
    std::string video_id = match_id(url).value_or("");
    std::string webpage = ctx.webpage(url, video_id).value_or("");
    Value data = search_nextjs_data(webpage, video_id);
    const Value* pp = data.is_object() ? data.find("props") : nullptr;
    const Value* page_props = pp && pp->is_object() ? pp->find("pageProps") : nullptr;
    const Value* episode = page_props && page_props->is_object() ? page_props->find("episode") : nullptr;
    if (!episode || !episode->is_object()) throw ExtractorError("Unable to extract episode");
    return podbay_result_from_props(*episode);
IE_END

IE_CLASS(PodbayFMChannelIE, "PodbayFMChannel",
         R"RE(https?://podbay\.fm/p/(?P<id>[^/?#]+)/?(?:$|[?#]))RE")
    std::string channel_id = match_id(url).value_or("");
    std::vector<Value> entries;
    std::string title;
    for (int page = 0;; ++page) {
        auto page_data = download_json(
            ctx.fetch,
            "https://podbay.fm/api/podcast?reverse=true&page=" + std::to_string(page) +
                "&slug=" + channel_id,
            channel_id, std::nullopt, false);
        const Value* podcast = page_data ? page_data->find("podcast") : nullptr;
        const Value* episodes = podcast && podcast->is_object() ? podcast->find("episodes") : nullptr;
        if (!episodes || !episodes->is_array() || episodes->as_array().empty()) break;
        if (page == 0 && podcast) {
            auto t = jstr(*podcast, "title");
            if (t) title = *t;
        }
        for (const auto& ep : episodes->as_array()) {
            if (!ep.is_object()) continue;
            Value entry = podbay_result_from_props(ep);
            entry.set("extractor", Value("PodbayFM"));
            entry.set("extractor_key", Value("PodbayFM"));
            const Value* ts = ep.find("timestamp");
            long long tsv = ts ? int_or_none(*ts).value_or(0) : 0;
            entry.set("webpage_url",
                      Value("https://podbay.fm/p/" + channel_id + "/e/" + std::to_string(tsv)));
            entries.push_back(entry);
        }
    }
    Value entries_v = Value::array({});
    for (auto& e : entries) entries_v.as_array().push_back(e);
    return playlist_result(entries_v, channel_id, title);
IE_END

// ---- germanupa.py ----
IE_CLASS(GermanupaIE, "Germanupa",
         R"RE(https?://germanupa\.de/mediathek/(?P<id>[\w-]+))RE")
    auto [named, groups] = match_valid_url(url);
    std::string video_id = named.count("id") ? named.at("id") : "";
    std::string webpage = ctx.webpage(url, video_id).value_or("");
    auto param_url = rx_group_opt(
        ctx, {R"RE(<iframe[^>]+data-src\s*?=(['"])(?P<url>https://germanupa\.de/media/oembed\?url=.*?)\1)RE"},
        webpage, "param url", "url");
    if (!param_url) {
        if (webpage.find("login-wrapper") != std::string::npos)
            throw ExtractorError("This video is only available for members", true);
        return url_result(url, "Generic");
    }
    auto qs = parse_qs(*param_url);
    const std::vector<std::string>* url_vals = qs.get("url");
    std::optional<std::string> real_url;
    if (url_vals && !url_vals->empty()) real_url = url_or_none((*url_vals)[0]);
    if (!real_url) throw ExtractorError("Unable to extract video URL");
    std::string vimeo_url = *real_url;
    const std::string prefix = "https://vimeo.com/";
    if (vimeo_url.rfind(prefix, 0) == 0)
        vimeo_url = "https://player.vimeo.com/video/" + vimeo_url.substr(prefix.size());
    return url_result(smuggle_url(vimeo_url,
                                  Value::object({{"referer", Value(url)}})),
                      "Vimeo", video_id);
IE_END

// ---- myspass.py ----
IE_CLASS(MySpassIE, "MySpass",
         R"RE(https?://(?:www\.)?myspass\.de/(?:[^/]+/)*(?P<id>\d+)/?[^/]*$)RE")
    std::string video_id = match_id(url).value_or("");
    auto metadata_opt = download_xml(ctx.fetch,
                                     "http://www.myspass.de/myspass/includes/apps/video/"
                                     "getvideometadataxml.php?id=" + video_id,
                                     video_id);
    if (!metadata_opt) throw ExtractorError("Unable to extract metadata");
    std::string metadata = *metadata_opt;
    auto title_opt = xml_find_text(metadata, "title");
    if (!title_opt) throw ExtractorError("Unable to extract title");
    std::string title = *title_opt;
    auto video_url_opt = xml_find_text(metadata, "url_flv");
    if (!video_url_opt) throw ExtractorError("Unable to extract video url");
    std::string video_url = *video_url_opt;
    {
        auto groups = findall_regex(R"RE(/myspass2009/\d+/(\d+)/(\d+)/(\d+)/)RE", video_url);
        long long vid = std::stoll(video_id);
        for (const auto& g : groups) {
            if (g.size() < 4) continue;
            for (size_t i = 1; i <= 3; ++i) {
                long long n = std::stoll(g[i]);
                if (n > vid) {
                    std::string from = g[i];
                    std::string to = std::to_string(n / vid);
                    size_t p = 0;
                    while ((p = video_url.find(from, p)) != std::string::npos) {
                        video_url.replace(p, from.size(), to);
                        p += to.size();
                    }
                }
            }
        }
    }
    Value out = Value::object({{"id", Value(video_id)},
                               {"url", Value(video_url)},
                               {"title", Value(title)}});
    auto put_text = [&](const char* tag, const char* key) {
        auto t = xml_find_text(metadata, tag);
        if (t) out.set(key, Value(*t));
    };
    put_text("imagePreview", "thumbnail");
    put_text("description", "description");
    put_text("format", "series");
    put_text("season_id", "season_id");
    put_text("episode", "episode");
    auto dur = xml_find_text(metadata, "duration");
    if (dur) {
        auto v = parse_duration(*dur);
        if (v) out.set("duration", Value(*v));
    }
    auto season = xml_find_text(metadata, "season");
    if (season) {
        auto v = int_or_none(Value(*season));
        if (v) out.set("season_number", Value(static_cast<double>(*v)));
    }
    auto episode_n = xml_find_text(metadata, "episode");
    if (episode_n) {
        auto v = int_or_none(Value(*episode_n));
        if (v) out.set("episode_number", Value(static_cast<double>(*v)));
    }
    return out;
IE_END

// ---- elpais.py ----
IE_CLASS(ElPaisIE, "ElPais",
         R"RE(https?://(?:[^.]+\.)?elpais\.com/.*/(?P<id>[^/#?]+)\.html(?:$|[?#]))RE")
    std::string video_id = match_id(url).value_or("");
    std::string webpage = ctx.webpage(url, video_id).value_or("");
    std::string prefix = rx_fatal(ctx, {R"RE(var\s+url_cache\s*=\s*"([^"]+)")RE"}, webpage,
                                  "url_cache");
    auto id_multimedia = rx_opt(ctx, {R"RE(id_multimedia\s*=\s*'([^']+)')RE"}, webpage,
                                "multimedia id");
    std::string video_suffix;
    if (id_multimedia) {
        auto info = download_json(ctx.fetch,
                                  "http://elpais.com/vdpep/1/?pepid=" + *id_multimedia, video_id,
                                  std::nullopt, true, std::nullopt, {}, {}, strip_jsonp);
        video_suffix = jstr(*info, "mp4").value_or("");
    } else {
        video_suffix = rx_fatal(
            ctx,
            {R"RE((?:URLMediaFile|urlVideo_\d+)\s*=\s*url_cache\s*\+\s*'([^']+)')RE"}, webpage,
            "video url");
    }
    std::string video_url = prefix + video_suffix;
    std::optional<std::string> thumbnail;
    auto thumb_suffix = rx_opt(
        ctx, {R"RE((?:URLMediaStill|urlFotogramaFijo_\d+)\s*=\s*url_cache\s*\+\s*'([^']+)')RE"},
        webpage, "thumbnail");
    if (thumb_suffix) thumbnail = prefix + *thumb_suffix;
    else thumbnail = og_search_thumbnail(webpage, SearchOpts{false});
    std::optional<std::string> title = rx_opt(
        ctx,
        {R"RE(tituloVideo\s*=\s*'([^']+)')RE",
         R"RE(<h2 class="entry-header entry-title.*?>(.*?)</h2>)RE",
         R"RE(<h1[^>]+class="titulo"[^>]*>([^<]+))RE"},
        webpage, "title");
    if (!title) title = og_search_title(webpage, SearchOpts{false});
    std::optional<std::string> upload_date;
    {
        auto d = rx_opt(ctx, {R"RE(<p class="date-header date-int updated"\s+title="([^"]+)">)RE"},
                        webpage, "upload date");
        if (!d) d = html_search_meta({"datePublished"}, webpage, "upload date", SearchOpts{false});
        if (d) upload_date = unified_strdate(*d);
    }
    Value out = Value::object({{"id", Value(video_id)},
                               {"url", Value(video_url)},
                               {"title", Value(title.value_or(""))}});
    if (auto d = og_search_description(webpage, SearchOpts{false}))
        out.set("description", Value(*d));
    if (thumbnail) out.set("thumbnail", Value(*thumbnail));
    if (upload_date) out.set("upload_date", Value(*upload_date));
    return out;
IE_END

// ---- mux.py ----
IE_CLASS(MuxIE, "Mux",
         R"RE(https?://(?:stream\.new/v|player\.mux\.com)/(?P<id>[A-Za-z0-9-]+))RE")
    auto [u, smuggled] = unsmuggle_url(url);
    std::string video_id = match_id(u).value_or("");
    auto qs = parse_qs(u);
    std::optional<std::string> token;
    const std::vector<std::string>* tok_vals = qs.get("playback-token");
    if (tok_vals && !tok_vals->empty()) token = tok_vals->back();
    std::string manifest = "https://stream.mux.com/" + video_id + ".m3u8";
    if (token) manifest = update_url_query(manifest, {{"token", {*token}}});
    M3u8Opts mopts;
    mopts.ext = "mp4";
    auto [formats_v, subtitles] = ctx.m3u8_formats_and_subtitles(manifest, video_id, mopts);
    Value formats = Value::array({});
    for (auto& f : formats_v) formats.as_array().push_back(f);
    std::string title = video_id;
    if (smuggled && smuggled->is_object()) {
        auto t = jstr(*smuggled, "title");
        if (t) title = *t;
    }
    return Value::object({{"id", Value(video_id)},
                          {"title", Value(title)},
                          {"formats", formats},
                          {"subtitles", subtitles}});
IE_END

// ---- softwhiteunderbelly.py ----
IE_CLASS(SoftWhiteUnderbellyIE, "SoftWhiteUnderbelly",
         R"RE(https?://(?:www\.)?softwhiteunderbelly\.com/videos/(?P<id>[\w-]+))RE")
    auto [named, groups] = match_valid_url(url);
    std::string video_id = named.count("id") ? named.at("id") : "";
    std::string webpage = ctx.webpage(url, video_id).value_or("");
    if (webpage.find("<div id=\"watch-unauthorized\"") != std::string::npos)
        throw ExtractorError("This video is only available for subscribers", true);
    auto embed = search_regex_groups(
        {R"RE(embed_url:\s*["'](?P<url>https?://embed\.vhx\.tv/videos/(?P<id>\d+)[^"']*))RE"},
        webpage, "embed url", {"url", "id"});
    if (!embed) throw ExtractorError("Unable to extract embed URL");
    std::string embed_url = embed->as_array()[0].is_string() ? embed->as_array()[0].as_string() : "";
    std::string embed_id = embed->as_array()[1].is_string() ? embed->as_array()[1].as_string() : "";
    std::optional<std::string> title;
    if (auto info = get_element_by_id("watch-info", webpage)) {
        if (auto t = get_element_by_class("video-title", *info)) {
            auto c = clean_html(*t);
            if (c) title = c;
        }
    }
    auto description = html_search_meta({"description"}, webpage, "description", SearchOpts{false});
    std::optional<std::string> thumbnail = og_search_thumbnail(webpage, SearchOpts{false});
    Value extra = Value::object({{"display_id", Value(video_id)}});
    if (description) extra.set("description", Value(*description));
    if (thumbnail) extra.set("thumbnail", Value(*thumbnail));
    return url_result(
        smuggle_url(embed_url,
                    Value::object({{"referer", Value("https://www.softwhiteunderbelly.com")}})),
        "VHXEmbed", embed_id, title, true, extra);
IE_END

// ---- sharepoint.py ----
IE_CLASS(SharePointIE, "SharePoint",
         R"RE(https?://[\w-]+\.sharepoint\.com/(?::v:/[a-z]/(?:[^/?#]+/)*(?P<id>[^/?#]{46})/?(?:$|[?#])|(?:[^/?#]+/)*stream\.aspx\?(?:[^#]+&)?id=[^&#]+))RE")
    auto [named, groups] = match_valid_url(url);
    std::string display_id;
    if (named.count("id")) display_id = named.at("id");
    else {
        auto qs = parse_qs(url);
        const std::vector<std::string>* id_vals = qs.get("id");
        if (id_vals && !id_vals->empty()) display_id = url_unquote((*id_vals)[0]);
    }
    display_id = url_unquote(display_id);
    auto fh_opt = request_webpage(ctx.fetch, url, display_id);
    if (!fh_opt) throw ExtractorError("Unable to download webpage");
    FetchResult fh = *fh_opt;
    std::string webpage = fh.content;
    if (fh.final_url.find("login.microsoftonline.com") != std::string::npos)
        throw ExtractorError("Session cookies are required to download from this site", true);
    Value video_data = search_json(R"(g_fileInfo\s*=)", webpage, "video data", display_id);
    std::string video_id = jstr_or_num(video_data, "VroomItemId").value_or("");
    auto transform_url = jstr(video_data, ".transformUrl");
    auto ctag = jstr(video_data, ".ctag");
    Value formats = Value::array({});
    if (transform_url && ctag) {
        std::string turl = *transform_url;
        size_t scheme = turl.find("://");
        size_t path_start = scheme == std::string::npos ? 0 : turl.find('/', scheme + 3);
        std::string origin = path_start == std::string::npos ? turl : turl.substr(0, path_start);
        size_t path_end = turl.find('?', path_start == std::string::npos ? 0 : path_start);
        std::string tpath = turl.substr(path_start == std::string::npos ? 0 : path_start,
                                        path_end == std::string::npos
                                            ? std::string::npos
                                            : path_end - (path_start == std::string::npos ? 0 : path_start));
        std::string base = urljoin(origin + tpath + "/", "../videomanifest").value_or("");
        std::map<std::string, std::vector<std::string>> q = {
            {"cTag", {*ctag}}, {"action", {"Access"}}, {"part", {"index"}}};
        auto orig_qs = parse_qs(turl);
        for (const auto& kv : orig_qs.items)
            if (q.find(kv.first) == q.end()) q[kv.first] = kv.second;
        std::string base_url = update_url_query(base, q);
        ManifestOpts mo;
        mo.fatal = false;
        mo.mpd_id = "dash";
        std::string mpd_url = update_url_query(base_url, {{"format", {"dash"}}});
        for (auto& f : ctx.mpd_formats(mpd_url, video_id, mo)) formats.as_array().push_back(f);
        for (const char* hls_type : {"hls", "hls-vnext"}) {
            M3u8Opts o;
            o.fatal = false;
            o.ext = "mp4";
            o.m3u8_id = hls_type;
            o.quality = -2;
            std::string hls_url = update_url_query(base_url, {{"format", {hls_type}}});
            for (auto& f : ctx.m3u8_formats(hls_url, video_id, o))
                formats.as_array().push_back(f);
        }
    }
    auto download_url = jstr(video_data, "downloadUrl");
    if (download_url) {
        std::optional<std::string> ext;
        auto extension = jstr(video_data, "extension");
        if (extension) ext = determine_ext(*extension);
        if (!ext || ext->empty()) {
            auto nm = jstr(video_data, "name");
            if (nm) ext = determine_ext(*nm);
        }
        Value f = Value::object({{"url", Value(*download_url)},
                                 {"ext", Value(ext.value_or(""))},
                                 {"quality", Value(1.0)},
                                 {"format_id", Value("source")}});
        const Value* size = video_data.find("size");
        if (size) {
            auto v = int_or_none(*size);
            if (v) f.set("filesize", Value(static_cast<double>(*v)));
        }
        const Value* is_audio = video_data.find("isAudio");
        if (is_audio && is_audio->is_bool() && is_audio->as_bool())
            f.set("vcodec", Value("none"));
        formats.as_array().push_back(f);
    }
    Value out = Value::object({{"id", Value(video_id)},
                               {"display_id", Value(display_id)},
                               {"formats", formats}});
    auto title = jstr(video_data, "title");
    if (!title) title = jstr(video_data, "displayName");
    if (title) out.set("title", Value(*title));
    if (auto au = jstr(video_data, "authorId")) out.set("uploader_id", Value(*au));
    const Value* fast = video_data.find("MediaServiceFastMetadata");
    if (fast && fast->is_string()) {
        auto j_opt = parse_json_ie(fast->as_string(), video_id, nullptr, false);
        if (!j_opt) throw ExtractorError("Unable to extract fast metadata");
        Value j = *j_opt;
        if (j.is_object()) {
            const Value* media = j.find("media");
            const Value* dur = media && media->is_object() ? media->find("duration") : nullptr;
            if (dur) {
                auto v = float_or_none(*dur);
                if (v) out.set("duration", Value(*v / 10000000.0));
            }
        }
    }
    if (auto t = jstr(video_data, "thumbnailUrl")) {
        auto u = url_or_none(*t);
        if (u) out.set("thumbnail", Value(*u));
    }
    return out;
IE_END

// ---- plyrembed.py ----
// PlyrEmbed has no _real_extract: it is embed-only. The embed hook is
// exposed for tests via plyr_extract_embed_urls().
std::vector<Value> plyr_extract_embed_urls(const std::string& url, const std::string& webpage) {
    std::vector<Value> results;
    auto matches = findall_regex(
        R"RE(<div[^>]+(?:data-plyr-embed-id="(?P<id1>[^"]+)"[^>]+data-plyr-provider="(?P<provider1>[^"]+)"|data-plyr-provider="(?P<provider2>[^"]+)"[^>]+data-plyr-embed-id="(?P<id2>[^"]+)")[^>]*>)RE",
        webpage);
    for (const auto& m : matches) {
        std::string embed_id = m.size() > 1 && !m[1].empty() ? m[1] : (m.size() > 4 ? m[4] : "");
        std::string provider = m.size() > 2 && !m[2].empty() ? m[2] : (m.size() > 3 ? m[3] : "");
        if (provider == "vimeo") {
            std::string eid = embed_id;
            if (eid.rfind("http://", 0) != 0 && eid.rfind("https://", 0) != 0)
                eid = "https://player.vimeo.com/video/" + eid;
            results.push_back(url_result(smuggle_url(eid, Value::object({{"referer", Value(url)}})),
                                         "Vimeo"));
        } else if (provider == "youtube") {
            std::string eid = embed_id;
            if (eid.rfind("http://", 0) != 0 && eid.rfind("https://", 0) != 0)
                eid = "https://youtube.com/watch?v=" + eid;
            results.push_back(url_result(eid, "Youtube"));
        }
    }
    return results;
}

IE_CLASS(PlyrEmbedIE, "PlyrEmbed", R"RE(^\b$)RE")
    (void)url;
    throw ExtractorError("PlyrEmbed is embed-only", true);
IE_END

void register_group22_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out) {
    out.push_back(std::make_shared<KompasVideoIE>());
    out.push_back(std::make_shared<MedialaanIE>());
    out.push_back(std::make_shared<VTMIE>());
    out.push_back(std::make_shared<RadioCanadaIE>());
    out.push_back(std::make_shared<RadioCanadaAudioVideoIE>());
    out.push_back(std::make_shared<TouTvIE>());
    out.push_back(std::make_shared<PopcorntimesIE>());
    out.push_back(std::make_shared<NZOnScreenIE>());
    out.push_back(std::make_shared<PinkbikeIE>());
    out.push_back(std::make_shared<On24IE>());
    out.push_back(std::make_shared<MzaaloIE>());
    out.push_back(std::make_shared<ExpressenIE>());
    out.push_back(std::make_shared<MonstercatIE>());
    out.push_back(std::make_shared<PhilharmonieDeParisIE>());
    out.push_back(std::make_shared<RTL2IE>());
    out.push_back(std::make_shared<CNBCVideoIE>());
    out.push_back(std::make_shared<GaskrankIE>());
    out.push_back(std::make_shared<MoviepilotIE>());
    out.push_back(std::make_shared<StarTVIE>());
    out.push_back(std::make_shared<StreetVoiceIE>());
    out.push_back(std::make_shared<MirrorCoUKIE>());
    out.push_back(std::make_shared<JWPlatformIE>());
    out.push_back(std::make_shared<NubilesPornIE>());
    out.push_back(std::make_shared<SportBoxIE>());
    out.push_back(std::make_shared<MeipaiIE>());
    out.push_back(std::make_shared<NuvidIE>());
    out.push_back(std::make_shared<ShemarooMeIE>());
    out.push_back(std::make_shared<HolodexIE>());
    out.push_back(std::make_shared<ScrolllerIE>());
    out.push_back(std::make_shared<MediaWorksNZVODIE>());
    out.push_back(std::make_shared<PornoVoisinesIE>());
    out.push_back(std::make_shared<StreamableIE>());
    out.push_back(std::make_shared<GoProIE>());
    out.push_back(std::make_shared<NDTVIE>());
    out.push_back(std::make_shared<ManyVidsIE>());
    out.push_back(std::make_shared<SinaIE>());
    out.push_back(std::make_shared<EmbedlyIE>());
    out.push_back(std::make_shared<LibsynIE>());
    out.push_back(std::make_shared<MuseAIIE>());
    out.push_back(std::make_shared<PiaproIE>());
    out.push_back(std::make_shared<GBNewsIE>());
    out.push_back(std::make_shared<MediaKlikkIE>());
    out.push_back(std::make_shared<PornboxIE>());
    out.push_back(std::make_shared<PodbayFMIE>());
    out.push_back(std::make_shared<PodbayFMChannelIE>());
    out.push_back(std::make_shared<GermanupaIE>());
    out.push_back(std::make_shared<MySpassIE>());
    out.push_back(std::make_shared<ElPaisIE>());
    out.push_back(std::make_shared<MuxIE>());
    out.push_back(std::make_shared<SoftWhiteUnderbellyIE>());
    out.push_back(std::make_shared<SharePointIE>());
    out.push_back(std::make_shared<PlyrEmbedIE>());
}

}  // namespace ytdlp
