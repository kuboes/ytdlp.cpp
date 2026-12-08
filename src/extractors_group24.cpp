// Site extractors, group 24: Spreaker, Audiomack, Art19, AltCensored,
// Jamendo, Bandlab, IMDb, KhanAcademy, Genius, Brightcove, ThePlatform,
// SpankBang, Txxx (+ PornTop).
// See extractors_group24.hpp for the list and the deferred items.
#include "extractors_group24.hpp"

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

#include <openssl/sha.h>

#include "cookies.hpp"
#include "extractor_common.hpp"
#include "extractor_manifests.hpp"
#include "extractor_net.hpp"
#include "pp_metadataparser.hpp"  // PyRegex (re.sub)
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
std::string with_query(const std::string& url, const std::string& query) {
    if (query.empty()) return url;
    return url + (url.find('?') == std::string::npos ? "?" : "&") + query;
}
// Python re.sub via PyRegex (replacement uses $1-style backrefs).
std::string py_sub(const std::string& pattern, const std::string& replacement,
                   const std::string& text) {
    PyRegex re(pattern);
    return re.subn(replacement, text).first;
}
std::string sha1_hex(const std::string& s) {
    unsigned char digest[SHA_DIGEST_LENGTH];
    SHA1(reinterpret_cast<const unsigned char*>(s.data()), s.size(), digest);
    static const char* h = "0123456789abcdef";
    std::string out;
    for (int i = 0; i < SHA_DIGEST_LENGTH; ++i) {
        out += h[digest[i] >> 4];
        out += h[digest[i] & 0xF];
    }
    return out;
}
std::optional<std::string> qs_first(const QueryParams& qs, const std::string& key) {
    const auto* v = qs.get(key);
    if (v && !v->empty()) return (*v)[0];
    return std::nullopt;
}

// ---- JSON-LD (copy of group23's port of common.py _search_json_ld) ----
std::vector<Value> yield_json_ld(const std::string& html,
                                 const std::optional<std::string>& video_id) {
    std::vector<Value> out;
    try {
        std::regex re(R"RE(<script[^>]+type=([\"'])application/ld\+json\1[^>]*>([\s\S]*?)</script>)RE");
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

// ---- theplatform.py (copy of group23's minimal port: SMIL + metadata) ----
// ThePlatformIE._extract_theplatform_smil, without geo_verification
// headers and without the hdnea2 cookie rewrite; transform_rtmp_url is
// not supported by the shared SMIL parser (see extractor_manifests.hpp).
std::pair<std::vector<Value>, Value> theplatform_smil(ExtractContext& ctx,
                                                      const std::string& smil_url,
                                                      const std::string& video_id) {
    auto doc = download_xml_doc(ctx.fetch, with_query(smil_url, "format=SMIL"),
                                video_id, true, false);
    if (!doc) throw ExtractorError("Unable to download SMIL data");
    const XmlNode& meta = doc->first;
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
    // site_specific_filter: keys ending with '$<field>' (Python:
    // k.endswith('$' + field), so a bare '$seasonNumber' matches too).
    auto site_field = [&](const std::vector<std::string>& fields) -> const Value* {
        for (const auto& kv : tp.as_object()) {
            for (const auto& f : fields) {
                if (kv.first.size() >= f.size() + 1 &&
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

// Boilerplate for the common one-class-per-file extractors.
#define IE_CLASS(name, key, valid)                                    \
    class name : public InfoExtractor {                              \
    public:                                                          \
        std::string ie_key() const override { return key; }         \
        std::string valid_url() const override { return valid; }    \
        Value real_extract(const std::string& url, ExtractContext& ctx) override {

#define IE_END } };

}  // namespace

// ---- spreaker.py ----
Value spreaker_extract_episode(const Value& data,
                               const std::optional<std::string>& episode_id) {
    auto title = jstr(data, "title");
    auto download_url = jstr(data, "download_url");
    if (!title || !download_url) throw ExtractorError("Unable to extract episode data");
    Value info = Value::object({});
    std::string id;
    if (episode_id) id = *episode_id;
    else if (auto s = jstr_or_num(data, "episode_id")) id = *s;
    else throw ExtractorError("Unable to extract episode id");
    info.set("id", Value(id));
    info.set("url", Value(*download_url));
    info.set("title", Value(*title));
    if (auto d = jstr(data, "permalink")) info.set("display_id", Value(*d));
    if (auto d = jstr(data, "description")) info.set("description", Value(*d));
    if (auto p = jstr(data, "published_at")) {
        if (auto ts = unified_timestamp(*p)) info.set("timestamp", Value(static_cast<double>(*ts)));
    }
    std::optional<std::string> uploader;
    if (const Value* a = jget(data, "author")) uploader = jstr(*a, "fullname");
    if (uploader) {
        info.set("uploader", Value(*uploader));
        info.set("creator", Value(*uploader));
    }
    if (auto s = jstr_or_num(data, "author_id")) info.set("uploader_id", Value(*s));
    auto dur = float_or_none(jval_or_null(jget(data, "duration")), 1000);
    if (!dur) dur = float_or_none(jval_or_null(jget(data, "length")), 1000);
    if (dur) info.set("duration", Value(*dur));
    auto stat = [&](const std::string& key, const std::string& plural) {
        if (auto v = jint_opt(jget(data, key + "s_count"))) return v;
        if (const Value* st = jget(data, "stats")) return jint_opt(jget(*st, plural));
        return std::optional<long long>{};
    };
    if (auto v = stat("play", "plays")) info.set("view_count", Value(static_cast<double>(*v)));
    if (auto v = stat("like", "likes")) info.set("like_count", Value(static_cast<double>(*v)));
    if (auto v = stat("message", "messages")) info.set("comment_count", Value(static_cast<double>(*v)));
    info.set("format", Value("MPEG Layer 3"));
    info.set("format_id", Value("mp3"));
    info.set("container", Value("mp3"));
    info.set("ext", Value("mp3"));
    Value thumbs = Value::array({});
    for (const char* k : {"image_original_url", "image_medium_url", "image_url"}) {
        if (auto u = jstr(data, k)) {
            if (auto ok = url_or_none(*u)) thumbs.as_array().push_back(
                Value::object({{"url", Value(*ok)}}));
        }
    }
    info.set("thumbnails", thumbs);
    if (const Value* sh = jget(data, "show")) {
        if (auto s = jstr(*sh, "title")) info.set("series", Value(*s));
    }
    info.set("extractor_key", Value("Spreaker"));
    return info;
}

IE_CLASS(SpreakerIE, "Spreaker",
         R"RE((?:https?://api\.spreaker\.com/(?:(?:download/)?episode|v2/episodes)/(?P<id>\d+)|https?://(?:www\.)?spreaker\.com/episode/[^#?/]*?(?P<id2>\d+)/?(?:[?#]|$)))RE")
    auto episode_id = match_id(url);
    if (!episode_id) {
        auto m = match_valid_url(url);
        auto it = m.first.find("id2");
        if (it != m.first.end()) episode_id = it->second;
    }
    if (!episode_id) throw ExtractorError("Unable to extract episode id");
    std::map<std::string, std::string> query;
    if (auto k = qs_first(parse_qs(url), "key")) query["key"] = *k;
    auto data = ctx.json("https://api.spreaker.com/v2/episodes/" + *episode_id, episode_id,
                         true, std::nullopt, query);
    if (!data) throw ExtractorError("Unable to download episode data");
    const Value* ep = jget(*data, "response");
    if (ep) ep = jget(*ep, "episode");
    if (!ep) throw ExtractorError("Unable to extract episode data");
    return spreaker_extract_episode(*ep, episode_id);
IE_END

IE_CLASS(SpreakerShowIE, "SpreakerShow",
         R"RE((?:https?://api\.spreaker\.com/show/(?P<id>\d+)|https?://(?:www\.)?spreaker\.com/podcast/[\w-]+--(?P<id2>[\d]+)|https?://(?:www\.)?spreaker\.com/show/(?P<id3>\d+)/episodes/feed))RE")
    auto show_id = match_id(url);
    if (!show_id) {
        auto m = match_valid_url(url);
        for (const char* k : {"id2", "id3"}) {
            auto it = m.first.find(k);
            if (it != m.first.end()) { show_id = it->second; break; }
        }
    }
    if (!show_id) throw ExtractorError("Unable to extract show id");
    std::optional<std::string> key = qs_first(parse_qs(url), "key");
    Value entries = Value::array({});
    for (int page_num = 1;; ++page_num) {
        std::map<std::string, std::string> query;
        query["page"] = std::to_string(page_num);
        query["max_per_page"] = "100";
        if (key) query["key"] = *key;
        auto data = ctx.json("https://api.spreaker.com/show/" + *show_id + "/episodes", show_id,
                             true, std::nullopt, query);
        if (!data) break;
        const Value* pager = jget(*data, "response");
        if (pager) pager = jget(*pager, "pager");
        if (!pager || !pager->is_object()) break;
        const Value* results = jget(*pager, "results");
        if (!results || !results->is_array() || results->as_array().empty()) break;
        for (const Value& r : results->as_array()) {
            if (!r.is_object()) continue;
            entries.as_array().push_back(spreaker_extract_episode(r, std::nullopt));
        }
        auto last = jint_opt(jget(*pager, "last_page"));
        if (last && page_num == *last) break;
        if (page_num > 10000) break;
    }
    return playlist_result(entries, show_id);
IE_END

// ---- art19.py ----
Value art19_parse_episode(ExtractContext& ctx, const Value& player, const Value& rss,
                          const std::string& video_id) {
    // formats: direct mp3 + content.media entries except waveform_bin.
    Value formats = Value::array({});
    Value direct = Value::object({});
    direct.set("url", Value("https://rss.art19.com/episodes/" + video_id + ".mp3"));
    direct.set("format_id", Value("direct"));
    direct.set("acodec", Value("mp3"));
    direct.set("vcodec", Value("none"));
    formats.as_array().push_back(direct);
    if (const Value* content = jget(rss, "content")) {
        if (const Value* media = jget(*content, "media")) {
            if (media->is_object()) {
                int i = 1;
                for (const auto& kv : media->as_object()) {
                    if (kv.first == "waveform_bin") continue;
                    if (!kv.second.is_object()) continue;
                    auto mu = jstr(kv.second, "url");
                    if (!mu) continue;
                    Value f = Value::object({});
                    f.set("url", Value(*mu));
                    f.set("format_id", Value(kv.first));
                    f.set("acodec", Value(kv.first));
                    f.set("vcodec", Value("none"));
                    f.set("quality", Value(static_cast<double>(-i)));
                    formats.as_array().push_back(f);
                    ++i;
                }
            }
        }
    }
    // Player fields, then RSS fields override on merge.
    Value info = Value::object({});
    info.set("id", Value(video_id));
    if (auto t = jstr(player, "title")) info.set("title", Value(*t));
    if (auto d = jstr(player, "description_plain")) info.set("description", Value(*d));
    if (auto n = jint_opt(jget(player, "episode_number")))
        info.set("episode_number", Value(static_cast<double>(*n)));
    if (auto s = jstr(player, "season_id")) info.set("season_id", Value(*s));
    if (auto s = jstr(player, "series_id")) info.set("series_id", Value(*s));
    if (auto c = jstr(player, "created_at")) {
        if (auto ts = parse_iso8601(*c)) info.set("timestamp", Value(static_cast<double>(*ts)));
    }
    if (auto r = jstr(player, "released_at")) {
        if (auto ts = parse_iso8601(*r)) info.set("release_timestamp", Value(static_cast<double>(*ts)));
    }
    if (auto u = jstr(player, "updated_at")) {
        if (auto ts = parse_iso8601(*u)) info.set("modified_timestamp", Value(static_cast<double>(*ts)));
    }
    if (const Value* content = jget(rss, "content")) {
        if (auto t = jstr(*content, "episode_title")) info.set("title", Value(*t));
        if (auto d = jstr(*content, "episode_description_plain")) info.set("description", Value(*d));
        if (auto e = jstr(*content, "episode_id")) info.set("episode_id", Value(*e));
        if (auto n = jint_opt(jget(*content, "episode_number")))
            info.set("episode_number", Value(static_cast<double>(*n)));
        if (auto s = jstr(*content, "season_title")) info.set("season", Value(*s));
        if (auto s = jstr(*content, "season_id")) info.set("season_id", Value(*s));
        if (auto n = jint_opt(jget(*content, "season_number")))
            info.set("season_number", Value(static_cast<double>(*n)));
        if (auto s = jstr(*content, "series_title")) info.set("series", Value(*s));
        if (auto s = jstr(*content, "series_id")) info.set("series_id", Value(*s));
        if (auto c = jstr(*content, "cover_image")) info.set("thumbnail", Value(*c));
        if (auto d = fnum_opt(jget(*content, "duration"))) info.set("duration", Value(*d));
    }
    info.set("formats", formats);
    return info;
}

IE_CLASS(Art19IE, "Art19",
         R"RE((?:https?://(?:www\.)?art19\.com/shows/[^/#?]+/episodes/(?P<id>[\da-f]{8}-?[\da-f]{4}-?[\da-f]{4}-?[\da-f]{4}-?[\da-f]{12})|https?://rss\.art19\.com/episodes/(?P<id2>[\da-f]{8}-?[\da-f]{4}-?[\da-f]{4}-?[\da-f]{4}-?[\da-f]{12})\.mp3))RE")
    auto video_id = match_id(url);
    if (!video_id) {
        auto m = match_valid_url(url);
        auto it = m.first.find("id2");
        if (it != m.first.end()) video_id = it->second;
    }
    if (!video_id) throw ExtractorError("Unable to extract episode id");
    auto player = ctx.json("https://art19.com/episodes/" + *video_id, video_id, true,
                           std::nullopt, {},
                           {{"Accept", "application/vnd.art19.v0+json"}});
    if (!player) throw ExtractorError("Unable to download episode data");
    auto rss = ctx.json("https://rss.art19.com/episodes/" + *video_id + ".json", video_id);
    if (!rss) throw ExtractorError("Unable to download RSS episode data");
    // The player JSON is {'episode': {...}}; the RSS JSON is {'content': {...}}.
    const Value* player_ep = jget(*player, "episode");
    if (!player_ep) throw ExtractorError("Unable to extract episode data");
    return art19_parse_episode(ctx, *player_ep, *rss, *video_id);
IE_END

IE_CLASS(Art19ShowIE, "Art19Show",
         R"RE((?:https?://(?:www\.)?art19\.com/shows/(?P<id>[^/#?]+)|https?://rss\.art19\.com/(?P<id2>[^/#?]+)))RE")
    auto series_id = match_id(url);
    if (!series_id) {
        auto m = match_valid_url(url);
        auto it = m.first.find("id2");
        if (it != m.first.end()) series_id = it->second;
    }
    if (!series_id) throw ExtractorError("Unable to extract series id");
    auto meta = ctx.json("https://art19.com/series/" + *series_id, series_id, true,
                         std::nullopt, {},
                         {{"Accept", "application/vnd.art19.v0+json"}});
    if (!meta) throw ExtractorError("Unable to download series data");
    Value entries = Value::array({});
    if (const Value* series = jget(*meta, "series")) {
        if (const Value* ids = jget(*series, "episode_ids")) {
            if (ids->is_array()) {
                for (const Value& e : ids->as_array()) {
                    if (!e.is_string()) continue;
                    entries.as_array().push_back(url_result(
                        "https://rss.art19.com/episodes/" + e.as_string() + ".mp3", "Art19"));
                }
            }
        }
    }
    Value info = Value::object({});
    info.set("_type", Value("playlist"));
    info.set("entries", entries);
    if (const Value* series = jget(*meta, "series")) {
        if (auto s = jstr_or_num(*series, "id")) info.set("id", Value(*s));
        if (auto s = jstr(*series, "slug")) info.set("display_id", Value(*s));
        if (auto s = jstr(*series, "title")) info.set("title", Value(*s));
        if (auto s = jstr(*series, "description_plain")) info.set("description", Value(*s));
        if (auto c = jstr(*series, "created_at")) {
            if (auto ts = parse_iso8601(*c)) info.set("timestamp", Value(static_cast<double>(*ts)));
        }
        if (auto u = jstr(*series, "updated_at")) {
            if (auto ts = parse_iso8601(*u)) info.set("modified_timestamp", Value(static_cast<double>(*ts)));
        }
    }
    Value tags = Value::array({});
    if (const Value* tg = jget(*meta, "tags")) {
        if (tg->is_array()) {
            for (const Value& t : tg->as_array()) {
                if (auto n = jstr(t, "name")) tags.as_array().push_back(Value(*n));
            }
        }
    }
    info.set("tags", tags);
    return info;
IE_END

// ---- jamendo.py ----
// Deviation: the thumbnail HEAD check (HEADRequest) has no equivalent in
// the injected fetcher, so every cover URL is kept with ext 'jpg'
// (Python's urlhandle_detect_ext default). The X-Jam-Call header is
// computed the same way (SHA1 of path + random) but is ignored by the
// test fetcher.
std::optional<Value> jamendo_call_api(ExtractContext& ctx, const std::string& resource,
                                      const std::string& resource_id, bool fatal = true) {
    std::string path = "/api/" + resource + "s";
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<int> dist(0, 9);
    std::string rand = "0.";
    for (int i = 0; i < 16; ++i) rand += static_cast<char>('0' + dist(gen));
    std::string header = "$" + sha1_hex(path + rand) + "*" + rand + "~";
    auto resp = ctx.json("https://www.jamendo.com" + path, resource_id, fatal,
                         std::nullopt, {{"id[]", resource_id}}, {{"X-Jam-Call", header}});
    if (!resp || !resp->is_array() || resp->as_array().empty()) {
        if (fatal) throw ExtractorError("Unable to download Jamendo data");
        return std::nullopt;
    }
    return resp->as_array()[0];
}
std::optional<long long> lstrip_size_int(const std::string& s) {
    size_t i = 0;
    while (i < s.size() && (s[i] == 's' || s[i] == 'i' || s[i] == 'z' || s[i] == 'e')) ++i;
    std::string rest = s.substr(i);
    if (rest.empty()) return std::nullopt;
    try {
        size_t used = 0;
        long long v = std::stoll(rest, &used);
        if (used != rest.size()) return std::nullopt;
        return v;
    } catch (...) {
        return std::nullopt;
    }
}

IE_CLASS(JamendoIE, "Jamendo",
         R"RE(https?://(?:licensing\.jamendo\.com/[^/]+|(?:www\.)?jamendo\.com)/track/(?P<id>[0-9]+)(?:/(?P<display_id>[^/?#&]+))?)RE")
    auto m = match_valid_url(url);
    std::string track_id;
    {
        auto it = m.first.find("id");
        if (it == m.first.end()) throw ExtractorError("Unable to extract track id");
        track_id = it->second;
    }
    std::optional<std::string> display_id;
    {
        auto it = m.first.find("display_id");
        if (it != m.first.end()) display_id = it->second;
    }
    auto track_opt = jamendo_call_api(ctx, "track", track_id);
    if (!track_opt) throw ExtractorError("Unable to download track data");
    const Value& track = *track_opt;
    Value artist = Value::object({});
    Value album = Value::object({});
    if (auto aid = jstr_or_num(track, "artistId")) {
        if (auto a = jamendo_call_api(ctx, "artist", *aid, false)) artist = *a;
    }
    if (auto aid = jstr_or_num(track, "albumId")) {
        if (auto a = jamendo_call_api(ctx, "album", *aid, false)) album = *a;
    }
    Value formats = Value::array({});
    for (const auto& spec : {std::make_tuple("mp31", "mp3l", "mp3"),
                             std::make_tuple("mp32", "mp3d", "mp3"),
                             std::make_tuple("ogg1", "ogg", "ogg"),
                             std::make_tuple("flac", "flac", "flac")}) {
        Value f = Value::object({});
        f.set("url", Value("https://" + std::string(std::get<1>(spec)) +
                           ".jamendo.com/?trackid=" + track_id + "&format=" +
                           std::get<0>(spec) + "&from=app-97dab294"));
        f.set("format_id", Value(std::get<0>(spec)));
        f.set("ext", Value(std::get<2>(spec)));
        f.set("quality", Value(static_cast<double>(formats.as_array().size())));
        formats.as_array().push_back(f);
    }
    Value thumbnails = Value::array({});
    std::set<std::string> seen_urls;
    if (const Value* cover = jget(track, "cover")) {
        if (cover->is_object()) {
            for (const auto& group : cover->as_object()) {
                if (!group.second.is_object()) continue;
                for (const auto& kv : group.second.as_object()) {
                    if (!kv.second.is_string()) continue;
                    std::string cover_url = kv.second.as_string();
                    if (cover_url.empty() || seen_urls.count(cover_url)) continue;
                    seen_urls.insert(cover_url);
                    Value t = Value::object({});
                    t.set("id", Value(kv.first));
                    t.set("ext", Value("jpg"));
                    t.set("url", Value(cover_url));
                    if (auto size = lstrip_size_int(kv.first)) {
                        t.set("width", Value(static_cast<double>(*size)));
                        t.set("height", Value(static_cast<double>(*size)));
                    }
                    thumbnails.as_array().push_back(t);
                }
            }
        }
    }
    Value tags = Value::array({});
    if (const Value* tg = jget(track, "tags")) {
        if (tg->is_array()) {
            for (const Value& t : tg->as_array()) {
                if (auto n = jstr(t, "name")) tags.as_array().push_back(Value(*n));
            }
        }
    }
    Value info = Value::object({});
    info.set("id", Value(track_id));
    if (display_id) info.set("display_id", Value(*display_id));
    info.set("thumbnails", thumbnails);
    if (auto t = jstr(track, "name")) {
        info.set("title", Value(*t));
        info.set("track", Value(*t));
    }
    if (auto d = jstr(track, "description")) info.set("description", Value(*d));
    if (auto d = jint_opt(jget(track, "duration"))) info.set("duration", Value(static_cast<double>(*d)));
    if (auto a = jstr(artist, "name")) info.set("artist", Value(*a));
    if (auto a = jstr(album, "name")) info.set("album", Value(*a));
    info.set("formats", formats);
    if (const Value* lic = jget(track, "licenseCC")) {
        if (lic->is_array() && !lic->as_array().empty()) {
            std::string joined;
            for (const Value& l : lic->as_array()) {
                if (!l.is_string()) continue;
                if (!joined.empty()) joined += "-";
                joined += l.as_string();
            }
            if (!joined.empty()) info.set("license", Value(joined));
        }
    }
    if (auto t = jint_opt(jget(track, "dateCreated"))) info.set("timestamp", Value(static_cast<double>(*t)));
    if (const Value* stats = jget(track, "stats")) {
        if (auto v = jint_opt(jget(*stats, "listenedAll"))) info.set("view_count", Value(static_cast<double>(*v)));
        if (auto v = jint_opt(jget(*stats, "favorited"))) info.set("like_count", Value(static_cast<double>(*v)));
        if (auto v = jint_opt(jget(*stats, "averageNote"))) info.set("average_rating", Value(static_cast<double>(*v)));
    }
    info.set("tags", tags);
    return info;
IE_END

IE_CLASS(JamendoAlbumIE, "JamendoAlbum",
         R"RE(https?://(?:www\.)?jamendo\.com/album/(?P<id>[0-9]+))RE")
    auto album_id = match_id(url);
    if (!album_id) throw ExtractorError("Unable to extract album id");
    auto album_opt = jamendo_call_api(ctx, "album", *album_id);
    if (!album_opt) throw ExtractorError("Unable to download album data");
    const Value& album = *album_opt;
    std::optional<std::string> album_name = jstr(album, "name");
    Value entries = Value::array({});
    if (const Value* tracks = jget(album, "tracks")) {
        if (tracks->is_array()) {
            for (const Value& t : tracks->as_array()) {
                auto tid = jstr_or_num(t, "id");
                if (!tid) continue;
                Value extra = Value::object({});
                extra.set("id", Value(*tid));
                if (album_name) extra.set("album", Value(*album_name));
                entries.as_array().push_back(url_result(
                    "https://www.jamendo.com/track/" + *tid, "Jamendo",
                    std::nullopt, std::nullopt, true, extra));
            }
        }
    }
    std::optional<std::string> description;
    if (const Value* desc = jget(album, "description")) {
        if (auto en = jstr(*desc, "en")) {
            auto c = clean_html(*en);
            description = c ? c : *en;
        }
    }
    return playlist_result(entries, album_id, album_name, description);
IE_END

// ---- bandlab.py ----
std::optional<Value> bandlab_call_api(ExtractContext& ctx, const std::string& endpoint,
                                      const std::string& asset_id,
                                      const std::map<std::string, std::string>& query = {},
                                      bool fatal = true) {
    return ctx.json("https://www.bandlab.com/api/v1.3/" + endpoint + "/" + asset_id, asset_id,
                    fatal, std::nullopt, query,
                    {{"accept", "application/json"},
                     {"referer", "https://www.bandlab.com/"},
                     {"x-client-id", "BandLab-Web"},
                     {"x-client-version", "10.1.124"}});
}
// traverse ('original', 'url') then {url_or_none}: the value at either key
// must itself be a URL string (a dict does not count).
std::optional<std::string> bandlab_picture_url(const Value& picture) {
    if (!picture.is_object()) return std::nullopt;
    for (const char* k : {"original", "url"}) {
        const Value* v = jget(picture, k);
        if (v && v->is_string()) return url_or_none(v->as_string());
    }
    return std::nullopt;
}
void bandlab_set_counts(Value& info, const Value& data, const std::string& prefix = "") {
    const Value* counters = jget(data, "counters");
    if (!counters) return;
    if (auto v = jint_opt(jget(*counters, "plays"))) info.set("view_count", Value(static_cast<double>(*v)));
    if (auto v = jint_opt(jget(*counters, "likes"))) info.set("like_count", Value(static_cast<double>(*v)));
    if (auto v = jint_opt(jget(*counters, "comments"))) info.set("comment_count", Value(static_cast<double>(*v)));
    (void)prefix;
}
void bandlab_set_creator(Value& info, const Value& data) {
    if (const Value* c = jget(data, "creator")) {
        if (auto n = jstr(*c, "name")) info.set("uploader", Value(*n));
        if (auto u = jstr(*c, "username")) info.set("uploader_id", Value(*u));
    }
}
std::optional<std::string> bandlab_webpage_url(const Value& data, const std::optional<std::string>& url,
                                               const std::string& tmpl) {
    if (url) return url;
    if (auto id = jstr(data, "id")) return tmpl + *id;
    return std::nullopt;
}
Value bandlab_parse_revision(const Value& data, const std::optional<std::string>& url) {
    Value info = Value::object({});
    info.set("vcodec", Value("none"));
    info.set("media_type", Value("revision"));
    info.set("extractor_key", Value("Bandlab"));
    info.set("extractor", Value("Bandlab"));
    if (auto w = bandlab_webpage_url(data, url, "https://www.bandlab.com/revision/"))
        info.set("webpage_url", Value(*w));
    std::optional<std::string> id;
    if (auto r = jstr(data, "revisionId")) id = r;
    else if (auto i = jstr(data, "id")) id = i;
    if (id) info.set("id", Value(*id));
    if (const Value* song = jget(data, "song")) {
        if (auto n = jstr(*song, "name")) {
            info.set("title", Value(*n));
            info.set("track", Value(*n));
        }
        if (const Value* pic = jget(*song, "picture")) {
            if (auto u = jstr(*pic, "url")) {
                if (auto ok = url_or_none(*u)) info.set("thumbnail", Value(*ok));
            }
        }
    }
    if (const Value* mix = jget(data, "mixdown")) {
        if (auto u = jstr(*mix, "file")) {
            if (auto ok = url_or_none(*u)) info.set("url", Value(*ok));
        }
        if (auto d = fnum_opt(jget(*mix, "duration"))) info.set("duration", Value(*d));
    }
    if (auto d = jstr(data, "description")) info.set("description", Value(*d));
    bandlab_set_creator(info, data);
    if (auto c = jstr(data, "createdOn")) {
        if (auto ts = parse_iso8601(*c)) info.set("timestamp", Value(static_cast<double>(*ts)));
    }
    bandlab_set_counts(info, data);
    if (const Value* genres = jget(data, "genres")) {
        if (genres->is_array()) {
            Value out = Value::array({});
            for (const Value& g : genres->as_array()) {
                if (auto n = jstr(g, "name")) out.as_array().push_back(Value(*n));
            }
            if (!out.as_array().empty()) info.set("genres", out);
        }
    }
    return info;
}
Value bandlab_parse_track(const Value& data, const std::optional<std::string>& url) {
    Value info = Value::object({});
    info.set("vcodec", Value("none"));
    info.set("media_type", Value("track"));
    info.set("extractor_key", Value("Bandlab"));
    info.set("extractor", Value("Bandlab"));
    if (auto w = bandlab_webpage_url(data, url, "https://www.bandlab.com/post/"))
        info.set("webpage_url", Value(*w));
    std::optional<std::string> id;
    if (auto r = jstr(data, "revisionId")) id = r;
    else if (auto i = jstr(data, "id")) id = i;
    if (id) info.set("id", Value(*id));
    if (const Value* track = jget(data, "track")) {
        if (auto n = jstr(*track, "name")) {
            info.set("title", Value(*n));
            info.set("track", Value(*n));
        }
        if (const Value* sample = jget(*track, "sample")) {
            if (auto u = jstr(*sample, "audioUrl")) {
                if (auto ok = url_or_none(*u)) info.set("url", Value(*ok));
            }
            if (auto d = fnum_opt(jget(*sample, "duration"))) info.set("duration", Value(*d));
        }
        if (const Value* pic = jget(*track, "picture")) {
            if (auto u = bandlab_picture_url(*pic)) info.set("thumbnail", Value(*u));
        }
    }
    if (auto d = jstr(data, "caption")) info.set("description", Value(*d));
    bandlab_set_creator(info, data);
    if (auto c = jstr(data, "createdOn")) {
        if (auto ts = parse_iso8601(*c)) info.set("timestamp", Value(static_cast<double>(*ts)));
    }
    bandlab_set_counts(info, data);
    return info;
}
Value bandlab_parse_video(const Value& data, const std::optional<std::string>& url) {
    Value info = Value::object({});
    info.set("media_type", Value("video"));
    info.set("extractor_key", Value("Bandlab"));
    info.set("extractor", Value("Bandlab"));
    if (auto w = bandlab_webpage_url(data, url, "https://www.bandlab.com/post/"))
        info.set("webpage_url", Value(*w));
    if (auto i = jstr(data, "id")) info.set("id", Value(*i));
    std::optional<std::string> caption = jstr(data, "caption");
    if (caption) {
        std::string title = *caption;
        for (auto& c : title) if (c == '\n') c = ' ';
        info.set("title", Value(truncate_string(title, 72)));
        info.set("description", Value(*caption));
    }
    if (const Value* video = jget(data, "video")) {
        if (auto u = jstr(*video, "url")) {
            if (auto ok = url_or_none(*u)) info.set("url", Value(*ok));
        }
        if (const Value* pic = jget(*video, "picture")) {
            if (auto u = jstr(*pic, "url")) {
                if (auto ok = url_or_none(*u)) info.set("thumbnail", Value(*ok));
            }
        }
        if (const Value* vc = jget(*video, "counters")) {
            if (auto v = jint_opt(jget(*vc, "plays"))) info.set("view_count", Value(static_cast<double>(*v)));
            if (auto v = jint_opt(jget(*vc, "likes"))) info.set("like_count", Value(static_cast<double>(*v)));
        }
        if (auto d = fnum_opt(jget(*video, "duration"))) info.set("duration", Value(*d));
    }
    if (const Value* counters = jget(data, "counters")) {
        if (auto v = jint_opt(jget(*counters, "comments"))) info.set("comment_count", Value(static_cast<double>(*v)));
    }
    bandlab_set_creator(info, data);
    return info;
}

IE_CLASS(BandlabIE, "Bandlab",
         R"RE((?:https?://(?:www\.)?bandlab\.com/(?P<url_type>track|post|revision)/(?P<id>[\da-f_-]+)|https?://(?:www\.)?bandlab\.com/(?P<url_type2>embed)/\?(?:[^#]*&)?id=(?P<id2>[\da-f-]+)))RE")
    auto m = match_valid_url(url);
    std::string display_id;
    std::string url_type;
    {
        auto it = m.first.find("id");
        auto it2 = m.first.find("id2");
        if (it != m.first.end()) display_id = it->second;
        else if (it2 != m.first.end()) display_id = it2->second;
        else throw ExtractorError("Unable to extract post id");
        auto t = m.first.find("url_type");
        auto t2 = m.first.find("url_type2");
        if (t != m.first.end()) url_type = t->second;
        else if (t2 != m.first.end()) url_type = t2->second;
    }
    auto qs = parse_qs(url);
    std::optional<std::string> revision_id = qs_first(qs, "revId");
    if (!revision_id) revision_id = qs_first(qs, "id");
    if (url_type == "revision") revision_id = display_id;
    std::optional<Value> revision_data;
    if (!revision_id) {
        std::map<std::string, std::string> query;
        if (auto sk = qs_first(qs, "sharedKey")) query["sharedKey"] = *sk;
        auto post_data = bandlab_call_api(ctx, "posts", display_id, query);
        if (!post_data) throw ExtractorError("Unable to download post data");
        if (auto r = jstr(*post_data, "revisionId")) revision_id = r;
        else if (const Value* rev = jget(*post_data, "revision")) {
            if (auto i = jstr(*rev, "id")) revision_id = i;
        }
        if (const Value* rev = jget(*post_data, "revision")) {
            if (rev->is_object()) revision_data = *rev;
        }
        if (!revision_data && !revision_id) {
            std::string post_type = jstr(*post_data, "type").value_or("");
            if (post_type == "Video") return bandlab_parse_video(*post_data, url);
            if (post_type == "Track") return bandlab_parse_track(*post_data, url);
            throw ExtractorError("Could not extract data for post type '" + post_type + "'");
        }
    }
    if (!revision_data) {
        revision_data = bandlab_call_api(ctx, "revisions", *revision_id, {{"edit", "false"}});
        if (!revision_data) throw ExtractorError("Unable to download revision data");
    }
    return bandlab_parse_revision(*revision_data, url);
IE_END

IE_CLASS(BandlabPlaylistIE, "BandlabPlaylist",
         R"RE((?:https?://(?:www\.)?bandlab\.com/(?:[\w]+/)?(?P<type>albums|collections)/(?P<id>[\da-f-]+)|https?://(?:www\.)?bandlab\.com/(?P<type2>embed)/collection/\?(?:[^#]*&)?id=(?P<id2>[\da-f-]+)))RE")
    auto m = match_valid_url(url);
    std::string playlist_id;
    std::string playlist_type;
    {
        auto it = m.first.find("id");
        auto it2 = m.first.find("id2");
        if (it != m.first.end()) playlist_id = it->second;
        else if (it2 != m.first.end()) playlist_id = it2->second;
        else throw ExtractorError("Unable to extract playlist id");
        auto t = m.first.find("type");
        auto t2 = m.first.find("type2");
        if (t != m.first.end()) playlist_type = t->second;
        else if (t2 != m.first.end()) playlist_type = t2->second;
    }
    std::vector<std::string> endpoints;
    if (playlist_type == "albums") endpoints = {"albums"};
    else if (playlist_type == "collections") endpoints = {"collections"};
    else endpoints = {"collections", "albums"};
    std::optional<Value> playlist_data;
    std::string resolved_type = playlist_type;
    for (const auto& endpoint : endpoints) {
        auto data = bandlab_call_api(ctx, endpoint, playlist_id, {}, false);
        if (!data) data = Value::object({});
        if (!jget(*data, "errorCode")) {
            playlist_data = *data;
            resolved_type = endpoint;
            break;
        }
        playlist_data = *data;
    }
    if (!playlist_data) throw ExtractorError("Unable to download playlist data");
    if (auto ec = jget(*playlist_data, "errorCode")) {
        if (!ec->is_null()) throw ExtractorError("Could not find playlist data");
    }
    Value entries = Value::array({});
    if (const Value* posts = jget(*playlist_data, "posts")) {
        if (posts->is_array()) {
            for (const Value& post : posts->as_array()) {
                if (!post.is_object()) continue;
                std::string pt = jstr(post, "type").value_or("");
                if (pt == "Revision") {
                    if (const Value* rev = jget(post, "revision"))
                        entries.as_array().push_back(bandlab_parse_revision(*rev, std::nullopt));
                } else if (pt == "Track") {
                    entries.as_array().push_back(bandlab_parse_track(post, std::nullopt));
                } else if (pt == "Video") {
                    entries.as_array().push_back(bandlab_parse_video(post, std::nullopt));
                }
            }
        }
    }
    Value extra = Value::object({});
    if (const Value* c = jget(*playlist_data, "creator")) {
        if (auto n = jstr(*c, "name")) extra.set("uploader", Value(*n));
        if (auto u = jstr(*c, "username")) extra.set("uploader_id", Value(*u));
    }
    if (auto c = jstr(*playlist_data, "createdOn")) {
        if (auto ts = parse_iso8601(*c)) extra.set("timestamp", Value(static_cast<double>(*ts)));
    }
    if (auto r = jstr(*playlist_data, "releaseDate")) {
        std::string rd = *r;
        rd.erase(std::remove(rd.begin(), rd.end(), '-'), rd.end());
        extra.set("release_date", Value(rd));
    }
    if (const Value* pic = jget(*playlist_data, "picture")) {
        if (auto u = bandlab_picture_url(*pic)) extra.set("thumbnail", Value(*u));
    }
    if (const Value* counters = jget(*playlist_data, "counters")) {
        if (auto v = jint_opt(jget(*counters, "likes"))) extra.set("like_count", Value(static_cast<double>(*v)));
        if (auto v = jint_opt(jget(*counters, "comments"))) extra.set("comment_count", Value(static_cast<double>(*v)));
        if (auto v = jint_opt(jget(*counters, "plays"))) extra.set("view_count", Value(static_cast<double>(*v)));
    }
    if (resolved_type == "albums") {
        if (auto n = jstr(*playlist_data, "name")) extra.set("album", Value(*n));
        if (auto t = jstr(*playlist_data, "type")) extra.set("album_type", Value(*t));
    }
    return playlist_result(entries, playlist_id, jstr(*playlist_data, "name"),
                           jstr(*playlist_data, "description"), false, extra);
IE_END

// ---- imdb.py ----
IE_CLASS(ImdbIE, "Imdb",
         R"RE(https?://(?:www|m)\.imdb\.com/(?:video|title|list).*?[/-]vi(?P<id>\d+))RE")
    auto video_id = match_id(url);
    if (!video_id) throw ExtractorError("Unable to extract video id");
    auto webpage = ctx.webpage("https://www.imdb.com/video/vi" + *video_id, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value nextjs = search_nextjs_data(*webpage, video_id);
    Value video_info = Value::object({});
    {
        const Value* p = jget(nextjs, "props");
        if (p) p = jget(*p, "pageProps");
        if (p) p = jget(*p, "videoPlaybackData");
        if (p) p = jget(*p, "video");
        if (p && p->is_object()) video_info = *p;
    }
    std::optional<std::string> title;
    if (const Value* n = jget(video_info, "name")) title = jstr(*n, "value");
    if (!title) {
        if (const Value* pt = jget(video_info, "primaryTitle")) {
            if (const Value* tt = jget(*pt, "titleText")) title = jstr(*tt, "text");
        }
    }
    if (!title) title = og_search_property({"og:title", "twitter:title"}, *webpage);
    if (!title) title = html_extract_title(*webpage);
    Value data = Value::array({});
    if (const Value* pu = jget(video_info, "playbackURLs")) {
        if (pu->is_array()) data = *pu;
    }
    if (!data.is_array() || data.as_array().empty()) {
        std::string key_json = "{\"type\": \"VIDEO_PLAYER\", \"subType\": \"FORCE_LEGACY\", \"id\": \"vi" +
                               *video_id + "\"}";
        Bytes key_bytes(key_json.begin(), key_json.end());
        std::string key = base64_encode_bytes(key_bytes);
        auto resp = ctx.json("https://www.imdb.com/ve/data/VIDEO_PLAYBACK_DATA", video_id, true,
                             std::nullopt, {{"key", key}});
        if (resp && resp->is_array() && !resp->as_array().empty()) {
            const Value* enc = jget(resp->as_array()[0], "videoLegacyEncodings");
            if (enc && enc->is_array()) data = *enc;
        }
    }
    Value formats = Value::array({});
    Value subtitles = Value::object({});
    static const std::vector<std::string> kImdbQualities = {"SD", "480p", "720p", "1080p"};
    for (const Value& encoding : data.as_array()) {
        if (!encoding.is_object()) continue;
        auto video_url = jstr(encoding, "url");
        if (!video_url) continue;
        if (!url_or_none(*video_url)) continue;
        std::optional<std::string> ext = mimetype2ext(jstr(encoding, "mimeType"));
        if (!ext) ext = determine_ext(*video_url);
        if (ext && *ext == "m3u8") {
            M3u8Opts opts;
            opts.ext = "mp4";
            opts.entry_protocol = "m3u8_native";
            opts.preference = 1;
            opts.m3u8_id = "hls";
            opts.fatal = false;
            auto [fmts, subs] = ctx.m3u8_formats_and_subtitles(*video_url, video_id, opts);
            subtitles = merge_subtitles({subtitles, subs});
            for (const auto& f : fmts) formats.as_array().push_back(f);
            continue;
        }
        std::optional<std::string> format_id;
        if (const Value* dn = jget(encoding, "displayName")) format_id = jstr(*dn, "value");
        if (!format_id) format_id = jstr(encoding, "definition");
        Value f = Value::object({});
        if (format_id) f.set("format_id", Value(*format_id));
        f.set("url", Value(*video_url));
        if (ext) f.set("ext", Value(*ext));
        if (format_id) f.set("quality", Value(static_cast<double>(qualities_quality(kImdbQualities, *format_id))));
        formats.as_array().push_back(f);
    }
    Value info = Value::object({});
    info.set("id", Value(*video_id));
    if (title) info.set("title", Value(*title));
    info.set("alt_title", jval_or_null(jget(nextjs, "videoSubTitle")));
    info.set("formats", formats);
    if (const Value* d = jget(video_info, "description")) {
        if (auto v = jstr(*d, "value")) info.set("description", Value(*v));
    }
    if (const Value* t = jget(video_info, "thumbnail")) {
        if (auto u = jstr(*t, "url")) {
            if (auto ok = url_or_none(*u)) info.set("thumbnail", Value(*ok));
        }
    }
    if (const Value* r = jget(video_info, "runtime")) {
        if (auto v = jint_opt(jget(*r, "value"))) info.set("duration", Value(static_cast<double>(*v)));
    }
    info.set("subtitles", subtitles);
    return info;
IE_END

IE_CLASS(ImdbListIE, "ImdbList",
         R"RE(https?://(?:www\.)?imdb\.com/list/ls(?P<id>\d{9}))RE")
    auto list_id = match_id(url);
    if (!list_id) throw ExtractorError("Unable to extract list id");
    auto webpage = ctx.webpage(url, list_id);
    if (!webpage) throw ExtractorError("Unable to download list webpage");
    Value entries = Value::array({});
    std::string pat = R"RE(href="(/list/ls)RE" + *list_id + R"RE(/videoplayer/vi[^"]+)")RE";
    for (const auto& m : findall_regex(pat, *webpage)) {
        if (m.size() < 2) continue;
        entries.as_array().push_back(url_result("http://www.imdb.com" + m[1], "Imdb"));
    }
    auto title = html_rx_opt(ctx, {R"RE(<h1[^>]+class="[^"]*header[^"]*"[^>]*>(.*?)</h1>)RE"},
                             *webpage, "list title");
    auto description = html_rx_opt(
        ctx, {R"RE(<div[^>]+class="[^"]*list-description[^"]*"[^>]*><p>(.*?)</p>)RE"},
        *webpage, "list description");
    return playlist_result(entries, list_id, title, description);
IE_END

// ---- khanacademy.py ----
const char* kKhanPcv = "dc34750f0572c80f5effe7134082fe351143c1e4";
std::optional<Value> khanacademy_content(ExtractContext& ctx, const std::string& display_id) {
    std::string variables = "{\"path\": \"" + display_id +
                            "\", \"countryCode\": \"US\", \"kaLocale\": \"en\", \"clientPublishedContentVersion\": \"" +
                            kKhanPcv + "\"}";
    return ctx.json("https://www.khanacademy.org/api/internal/graphql/ContentForPath", display_id,
                    true, std::nullopt,
                    {{"fastly_cacheable", "persist_until_publish"},
                     {"pcv", kKhanPcv},
                     {"hash", "3712657851"},
                     {"variables", variables},
                     {"lang", "en"}});
}
Value khanacademy_parse_video(const Value& video) {
    std::string youtube_id = jstr(video, "youtubeId").value_or("");
    Value extra = Value::object({});
    if (auto d = jstr_or_num(video, "id")) extra.set("display_id", Value(*d));
    if (auto t = jstr(video, "translatedTitle")) extra.set("title", Value(*t));
    if (const Value* thumbs = jget(video, "thumbnailUrls")) {
        if (thumbs->is_array() && !thumbs->as_array().empty()) {
            if (auto u = jstr(thumbs->as_array()[0], "url")) {
                if (auto ok = url_or_none(*u)) extra.set("thumbnail", Value(*ok));
            }
        }
    }
    if (auto d = jint_opt(jget(video, "duration"))) extra.set("duration", Value(static_cast<double>(*d)));
    if (auto d = jstr(video, "description")) extra.set("description", Value(*d));
    return url_result(youtube_id, "Youtube", youtube_id, std::nullopt, true, extra);
}

IE_CLASS(KhanAcademyIE, "KhanAcademy",
         R"RE(https?://(?:www\.)?khanacademy\.org/(?P<id>(?:[^/]+/){4}v/[^?#/&]+))RE")
    auto display_id = match_id(url);
    if (!display_id) throw ExtractorError("Unable to extract video id");
    auto content = khanacademy_content(ctx, *display_id);
    if (!content) throw ExtractorError("Unable to download content data");
    const Value* listed = jget(*content, "data");
    if (listed) listed = jget(*listed, "contentRoute");
    if (listed) listed = jget(*listed, "listedPathData");
    if (!listed) throw ExtractorError("Unable to extract content data");
    const Value* video = jget(*listed, "content");
    if (!video) throw ExtractorError("Unable to extract video data");
    Value info = khanacademy_parse_video(*video);
    Value extra = Value::object({});
    if (const Value* authors = jget(*video, "authorNames")) {
        if (authors->is_array()) {
            Value creators = Value::array({});
            for (const Value& a : authors->as_array()) {
                if (a.is_string()) creators.as_array().push_back(a);
            }
            if (!creators.as_array().empty()) extra.set("creators", creators);
        }
    }
    if (auto d = jstr(*video, "dateAdded")) {
        if (auto ts = parse_iso8601(*d)) extra.set("timestamp", Value(static_cast<double>(*ts)));
    }
    if (auto l = jstr(*video, "kaUserLicense")) extra.set("license", Value(*l));
    return merge_over(info, extra);
IE_END

IE_CLASS(KhanAcademyUnitIE, "KhanAcademyUnit",
         R"RE(https?://(?:www\.)?khanacademy\.org/(?P<id>(?:[^/]+/){1,2}[^?#/&]+)/?(?:[?#&]|$))RE")
    auto display_id = match_id(url);
    if (!display_id) throw ExtractorError("Unable to extract unit id");
    auto content = khanacademy_content(ctx, *display_id);
    if (!content) throw ExtractorError("Unable to download content data");
    const Value* listed = jget(*content, "data");
    if (listed) listed = jget(*listed, "contentRoute");
    if (listed) listed = jget(*listed, "listedPathData");
    if (!listed) throw ExtractorError("Unable to extract content data");
    const Value* course = jget(*listed, "course");
    if (!course) throw ExtractorError("Unable to extract course data");
    const Value* selected_unit = course;
    if (const Value* children = jget(*course, "unitChildren")) {
        if (children->is_array()) {
            for (const Value& c : children->as_array()) {
                if (jstr(c, "relativeUrl").value_or("") == "/" + *display_id) {
                    selected_unit = &c;
                    break;
                }
            }
        }
    }
    Value entries = Value::array({});
    auto add_ordered = [&](const Value& unit) {
        if (const Value* ordered = jget(unit, "allOrderedChildren")) {
            if (!ordered->is_array()) return;
            for (const Value& oc : ordered->as_array()) {
                const Value* curated = jget(oc, "curatedChildren");
                if (!curated || !curated->is_array()) continue;
                for (const Value& e : curated->as_array()) {
                    if (!e.is_object()) continue;
                    if (jstr(e, "contentKind").value_or("") != "Video") continue;
                    auto curl = jstr(e, "canonicalUrl");
                    if (!curl) continue;
                    auto joined = urljoin("https://www.khanacademy.org", *curl);
                    if (!joined) continue;
                    entries.as_array().push_back(url_result(
                        *joined, "KhanAcademy", std::nullopt, jstr(e, "translatedTitle")));
                }
            }
        }
    };
    if (const Value* children = jget(*selected_unit, "unitChildren")) {
        if (children->is_array()) {
            for (const Value& c : children->as_array()) add_ordered(c);
        } else {
            add_ordered(*selected_unit);
        }
    } else {
        add_ordered(*selected_unit);
    }
    Value extra = Value::object({});
    extra.set("display_id", Value(*display_id));
    if (auto slug = jstr(*selected_unit, "slug")) {
        Value old_ids = Value::array({Value(archive_id("KhanAcademyUnit", *slug))});
        extra.set("_old_archive_ids", old_ids);
    }
    return playlist_result(entries, jstr_or_num(*selected_unit, "id"),
                           jstr(*selected_unit, "translatedTitle"),
                           jstr(*selected_unit, "translatedDescription"), false, extra);
IE_END

// ---- genius.py ----
std::optional<std::string> genius_brightcove_id(const Value& metadata) {
    auto from_media = [](const Value& media) -> std::optional<std::string> {
        if (!media.is_array()) return std::nullopt;
        for (const Value& m : media.as_array()) {
            if (!m.is_object()) continue;
            if (auto p = jstr(m, "provider_id")) return p;
            if (const Value* kv = jget(m, "dfp_kv")) {
                if (kv->is_array()) {
                    for (const Value& e : kv->as_array()) {
                        if (jstr(e, "name").value_or("") == "brightcove_video_id") {
                            if (const Value* vals = jget(e, "values")) {
                                if (vals->is_array() && !vals->as_array().empty() &&
                                    vals->as_array()[0].is_string())
                                    return vals->as_array()[0].as_string();
                            }
                        }
                    }
                }
            }
        }
        return std::nullopt;
    };
    if (const Value* article = jget(metadata, "article")) {
        if (const Value* media = jget(*article, "media")) {
            if (auto id = from_media(*media)) return id;
        }
    }
    if (const Value* video = jget(metadata, "video")) {
        if (auto p = jstr(*video, "provider_id")) return p;
        if (const Value* kv = jget(*video, "dfp_kv")) {
            if (kv->is_array()) {
                for (const Value& e : kv->as_array()) {
                    if (jstr(e, "name").value_or("") == "brightcove_video_id") {
                        if (const Value* vals = jget(e, "values")) {
                            if (vals->is_array() && !vals->as_array().empty() &&
                                vals->as_array()[0].is_string())
                                return vals->as_array()[0].as_string();
                        }
                    }
                }
            }
        }
    }
    return std::nullopt;
}

IE_CLASS(GeniusIE, "Genius",
         R"RE(https?://(?:www\.)?genius\.com/(?:videos|(?P<article>a))/(?P<id>[^?/#]+))RE")
    auto m = match_valid_url(url);
    std::string display_id;
    {
        auto it = m.first.find("id");
        if (it == m.first.end()) throw ExtractorError("Unable to extract video id");
        display_id = it->second;
    }
    bool is_article = m.first.count("article") != 0;
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value metadata = search_json(R"RE(<meta content=")RE", *webpage, "metadata", display_id,
                                 R"RE("\s+itemprop="page_data")RE", R"RE({(?s:.+)})RE", true,
                                 std::nullopt, unescape_html, ctx.warn);
    auto video_id = genius_brightcove_id(metadata);
    if (!video_id)
        throw ExtractorError("Brightcove video ID not found in webpage");
    Value config = search_json(R"RE(var\s*APP_CONFIG\s*=)RE", *webpage, "config", *video_id, "",
                               R"RE({(?s:.+)})RE", false, Value::object({}), nullptr, ctx.warn);
    std::string account_id = jstr(config, "brightcove_account_id").value_or("4863540648001");
    std::string player_id = "S1ZcmcOC1x";
    for (const char* k : {"brightcove_standard_web_player_id",
                          "brightcove_standard_no_autoplay_web_player_id",
                          "brightcove_modal_web_player_id",
                          "brightcove_song_story_web_player_id"}) {
        if (auto p = jstr(config, k)) { player_id = *p; break; }
    }
    (void)is_article;
    Value smuggle = Value::object({{"referrer", Value(url)}});
    return url_result(smuggle_url("https://players.brightcove.net/" + account_id + "/" +
                                      player_id + "_default/index.html?videoId=" + *video_id,
                                  smuggle),
                      "BrightcoveNew", video_id);
IE_END

IE_CLASS(GeniusLyricsIE, "GeniusLyrics",
         R"RE(https?://(?:www\.)?genius\.com/(?P<id>[^?/#]+)-lyrics(?:[?/#]|$))RE")
    auto display_id = match_id(url);
    if (!display_id) throw ExtractorError("Unable to extract song id");
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value json_string = search_json(R"RE(window\.__PRELOADED_STATE__\s*=\s*JSON\.parse\()RE",
                                    *webpage, "json string", display_id, "",
                                    R"RE(\'{(?s:.+)}\')RE", true, std::nullopt, [](const std::string& s) { return js_to_json(s); },
                                    ctx.warn);
    std::optional<Value> song_info;
    if (json_string.is_string()) song_info = parse_json_ie(json_string.as_string(), display_id);
    if (!song_info) throw ExtractorError("Unable to extract song data");
    std::optional<std::string> song_id;
    if (const Value* sp = jget(*song_info, "songPage")) song_id = jstr_or_num(*sp, "song");
    if (!song_id) throw ExtractorError("Song id not found in webpage");
    std::string title = "untitled";
    std::string artist = "unknown artist";
    if (const Value* sp = jget(*song_info, "songPage")) {
        if (const Value* td = jget(*sp, "trackingData")) {
            if (td->is_array()) {
                for (const Value& e : td->as_array()) {
                    if (jstr(e, "key").value_or("") == "Title") {
                        if (auto v = jstr(e, "value")) title = *v;
                    }
                    if (jstr(e, "key").value_or("") == "Primary Artist") {
                        if (auto v = jstr(e, "value")) artist = *v;
                    }
                }
            }
        }
    }
    Value entries = Value::array({});
    const Value* media = nullptr;
    if (const Value* ent = jget(*song_info, "entities")) {
        if (const Value* songs = jget(*ent, "songs")) {
            if (const Value* song = jget(*songs, *song_id)) media = jget(*song, "media");
        }
    }
    if (media && media->is_array()) {
        for (const Value& e : media->as_array()) {
            if (!e.is_object()) continue;
            std::string type = jstr(e, "type").value_or("");
            if (type != "video" && type != "audio") continue;
            auto u = jstr(e, "url");
            if (!u) continue;
            if (jstr(e, "provider").value_or("") == "spotify") continue;
            entries.as_array().push_back(url_result(*u));
        }
    }
    return playlist_result(entries, *song_id, title, title + " by " + artist);
IE_END

// ---- brightcove.py ----
// Deviation: the 401/403 policy-key retry and the TVE/adobepass branch
// of BrightcoveNewIE are not ported (the injected fetcher has no HTTP
// status and no AdobePass support). The policy key is re-extracted on
// every call (no persistent cache).
std::string brightcove_sub_qs(const std::string& url) {
    std::string out = url;
    out = std::regex_replace(out, std::regex(R"(([?&])(videoI[dD]|idVideo|bctid))"),
                             "$1%40videoPlayer");
    out = std::regex_replace(out, std::regex(R"(([?&])bckey)"), "$1playerKey");
    return out;
}
bool brightcove_is_digit(const std::string& s) {
    return !s.empty() &&
           std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isdigit(c); });
}
std::optional<unsigned long long> brightcove_publisher_from_key(const std::string& player_key) {
    size_t comma = player_key.find(',');
    if (comma == std::string::npos) return std::nullopt;
    std::string enc = player_key.substr(comma + 1);
    for (auto& c : enc) if (c == '~') c = '=';
    for (auto& c : enc) {
        if (c == '-') c = '+';
        else if (c == '_') c = '/';
    }
    try {
        Bytes bytes = base64_decode_bytes(enc);
        if (bytes.size() != 8) return std::nullopt;
        unsigned long long v = 0;
        for (int i = 0; i < 8; ++i) v = (v << 8) | bytes[i];
        return v;
    } catch (...) {
        return std::nullopt;
    }
}

IE_CLASS(BrightcoveLegacyIE, "BrightcoveLegacy",
         R"RE((?:https?://.*brightcove\.com/(services|viewer).*?\?|brightcove:)(?P<query>.*))RE")
    auto [clean_url, smuggled] = unsmuggle_url(url, Value::object({}));
    std::string sub_url = brightcove_sub_qs(clean_url);
    auto m = match_valid_url(sub_url);
    std::string query_str;
    {
        auto it = m.first.find("query");
        if (it == m.first.end()) throw UnsupportedError(url);
        query_str = it->second;
    }
    QueryParams query = parse_qs("http://x/?" + query_str);
    auto video_player = query.get("@videoPlayer");
    if (video_player && !video_player->empty()) {
        std::optional<std::string> referer = qs_first(query, "linkBaseURL");
        if (!referer && smuggled && smuggled->is_object())
            referer = jstr(*smuggled, "Referer");
        if (!referer) referer = sub_url;
        std::string video_id = (*video_player)[0];
        if (!query.get("playerID")) {
            auto pid = rx_group_opt(ctx, {R"RE(/bcpid(\d+))RE"}, sub_url, "player id", "1");
            if (pid) query.set("playerID", {*pid});
        }
        std::optional<std::string> publisher_id;
        if (auto p = qs_first(query, "publisherId")) {
            if (brightcove_is_digit(*p)) publisher_id = *p;
        }
        if (!publisher_id) {
            std::optional<std::string> player_key = qs_first(query, "playerKey");
            if (player_key && player_key->find(',') == std::string::npos) player_key = std::nullopt;
            if (!player_key) {
                if (auto pid = qs_first(query, "playerID")) {
                    if (brightcove_is_digit(*pid)) {
                        std::map<std::string, std::string> headers;
                        if (referer) headers["Referer"] = *referer;
                        auto page = ctx.webpage(
                            "https://link.brightcove.com/services/player/bcpid" + *pid,
                            video_id, false, std::nullopt, {}, headers);
                        if (page) {
                            player_key = rx_group_opt(
                                ctx, {R"RE(<param\s+name="playerKey"\s+value="([\w~,-]+)")RE"},
                                *page, "player key", "1");
                        }
                    }
                }
            }
            if (player_key) {
                if (auto pub = brightcove_publisher_from_key(*player_key))
                    publisher_id = std::to_string(*pub);
            }
        }
        if (publisher_id) {
            std::string new_url = "https://players.brightcove.net/" + *publisher_id +
                                  "/default_default/index.html?videoId=" + video_id;
            if (referer) {
                new_url = smuggle_url(new_url,
                                      Value::object({{"referrer", Value(*referer)}}));
            }
            return url_result(new_url, "BrightcoveNew", video_id);
        }
    }
    throw UnsupportedError(url);
IE_END

Value brightcove_parse_metadata(const Value& json_data, const std::string& video_id,
                                const std::map<std::string, std::string>& headers,
                                ExtractContext& ctx) {
    Value formats = Value::array({});
    Value subtitles = Value::object({});
    const Value* sources = jget(json_data, "sources");
    if (sources && sources->is_array()) {
        for (const Value& source : sources->as_array()) {
            if (!source.is_object()) continue;
            std::optional<std::string> container = jstr(source, "container");
            std::optional<std::string> ext = mimetype2ext(jstr(source, "type"));
            auto src = jstr(source, "src");
            if (ext == "m3u8" || container == "M2TS") {
                if (!src) continue;
                M3u8Opts opts;
                opts.ext = "mp4";
                opts.entry_protocol = "m3u8_native";
                opts.m3u8_id = "hls";
                opts.fatal = false;
                auto [fmts, subs] = ctx.m3u8_formats_and_subtitles(*src, video_id, opts);
                subtitles = merge_subtitles({subtitles, subs});
                for (const auto& f : fmts) formats.as_array().push_back(f);
            } else if (ext == "mpd") {
                if (!src) continue;
                ManifestOpts opts;
                opts.mpd_id = "dash";
                opts.fatal = false;
                auto [fmts, subs] = ctx.mpd_formats_and_subtitles(*src, video_id, opts);
                subtitles = merge_subtitles({subtitles, subs});
                for (const auto& f : fmts) formats.as_array().push_back(f);
            } else {
                auto streaming_src = jstr(source, "streaming_src");
                auto stream_name = jstr(source, "stream_name");
                auto app_name = jstr(source, "app_name");
                if (!src && !streaming_src && (!stream_name || !app_name)) continue;
                auto tbr = float_or_none(jval_or_null(jget(source, "avg_bitrate")), 1000);
                auto height = jint_opt(jget(source, "height"));
                auto width = jint_opt(jget(source, "width"));
                Value f = Value::object({});
                if (tbr) f.set("tbr", Value(*tbr));
                if (auto sz = jint_opt(jget(source, "size")))
                    f.set("filesize", Value(static_cast<double>(*sz)));
                if (container) f.set("container", Value(*container));
                std::string fext = ext.value_or("");
                if (fext.empty() && container) {
                    fext = *container;
                    for (auto& c : fext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                }
                f.set("ext", Value(fext));
                auto build_id = [&](const std::string& kind) {
                    std::vector<std::optional<std::string>> parts;
                    parts.push_back(kind);
                    if (tbr) parts.push_back(std::to_string(static_cast<long long>(*tbr)) + "k");
                    if (height) parts.push_back(std::to_string(*height) + "p");
                    return join_nonempty(parts);
                };
                if (width && height && *width == 0 && *height == 0) {
                    f.set("vcodec", Value("none"));
                } else {
                    if (width) f.set("width", Value(static_cast<double>(*width)));
                    if (height) f.set("height", Value(static_cast<double>(*height)));
                    if (auto codec = jstr(source, "codec")) f.set("vcodec", Value(*codec));
                }
                if (src || streaming_src) {
                    f.set("url", Value(src.value_or(*streaming_src)));
                    f.set("format_id", Value(build_id(src ? "http" : "http-streaming")));
                    f.set("source_preference", Value(static_cast<double>(src ? 0 : -1)));
                } else {
                    f.set("url", Value(*app_name));
                    f.set("play_path", Value(*stream_name));
                    f.set("format_id", Value(build_id("rtmp")));
                }
                bool drm = container == "WVM" || jget(source, "key_systems") || ext == "ism";
                if (drm) f.set("has_drm", Value(true));
                formats.as_array().push_back(f);
            }
        }
    }
    if (formats.as_array().empty()) {
        if (const Value* errors = jget(json_data, "errors")) {
            if (errors->is_array() && !errors->as_array().empty()) {
                const Value& err = errors->as_array()[0];
                std::string msg = jstr(err, "message").value_or("");
                if (msg.empty()) msg = jstr(err, "error_subcode").value_or("");
                if (msg.empty()) msg = jstr(err, "error_code").value_or("No formats found");
                throw ExtractorError(msg, true);
            }
        }
    }
    Value headers_v = Value::object({});
    for (const auto& kv : headers) {
        if (kv.first == "Authorization") continue;
        headers_v.set(kv.first, Value(kv.second));
    }
    for (auto& f : formats.as_array()) {
        if (!f.is_object()) continue;
        const Value* existing = jget(f, "http_headers");
        if (existing && existing->is_object()) {
            f.set("http_headers", merge_over(*existing, headers_v));
        } else {
            f.set("http_headers", headers_v.deep_copy());
        }
    }
    if (const Value* tracks = jget(json_data, "text_tracks")) {
        if (tracks->is_array()) {
            for (const Value& t : tracks->as_array()) {
                if (!t.is_object()) continue;
                if (jstr(t, "kind").value_or("") != "captions") continue;
                auto turl = jstr(t, "src");
                if (!turl || !url_or_none(*turl)) continue;
                std::string lang = jstr(t, "srclang").value_or("");
                if (lang.empty()) lang = jstr(t, "label").value_or("en");
                if (lang.empty()) lang = "en";
                for (auto& c : lang) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                Value* arr = subtitles.find(lang);
                if (!arr) {
                    subtitles.set(lang, Value::array({}));
                    arr = subtitles.find(lang);
                }
                arr->as_array().push_back(Value::object({{"url", Value(*turl)}}));
            }
        }
    }
    bool is_live = false;
    auto duration = float_or_none(jval_or_null(jget(json_data, "duration")), 1000);
    if (duration && *duration <= 0) is_live = true;
    Value info = Value::object({});
    info.set("id", Value(video_id));
    std::optional<std::string> thumb_base;
    if (auto p = jstr(json_data, "poster")) thumb_base = p;
    else if (auto t = jstr(json_data, "thumbnail")) thumb_base = t;
    if (thumb_base) {
        Value thumbs = Value::array({});
        static const std::vector<std::pair<int, int>> kRes = {
            {160, 90}, {320, 180}, {480, 720}, {640, 360}, {768, 432},
            {1024, 576}, {1280, 720}, {1366, 768}, {1920, 1080}};
        for (const auto& wh : kRes) {
            std::string u = std::regex_replace(
                *thumb_base, std::regex(R"(\d+x\d+)"),
                std::to_string(wh.first) + "x" + std::to_string(wh.second));
            Value t = Value::object({});
            t.set("url", Value(u));
            t.set("width", Value(static_cast<double>(wh.first)));
            t.set("height", Value(static_cast<double>(wh.second)));
            thumbs.as_array().push_back(t);
        }
        info.set("thumbnails", thumbs);
    }
    if (duration) info.set("duration", Value(*duration));
    info.set("formats", formats);
    info.set("subtitles", subtitles);
    info.set("is_live", Value(is_live));
    if (auto n = jstr(json_data, "name")) {
        auto c = clean_html(*n);
        info.set("title", Value(c ? *c : *n));
    }
    if (auto d = jstr(json_data, "description")) {
        auto c = clean_html(*d);
        info.set("description", Value(c ? *c : *d));
    }
    if (const Value* tags = jget(json_data, "tags")) {
        if (tags->is_array()) {
            Value out = Value::array({});
            for (const Value& t : tags->as_array()) {
                if (t.is_string()) out.as_array().push_back(t);
            }
            if (!out.as_array().empty()) info.set("tags", out);
        }
    }
    if (auto p = jstr(json_data, "published_at")) {
        if (auto ts = parse_iso8601(*p)) info.set("timestamp", Value(static_cast<double>(*ts)));
    }
    if (auto a = jstr(json_data, "account_id")) info.set("uploader_id", Value(*a));
    return info;
}

IE_CLASS(BrightcoveNewIE, "BrightcoveNew",
         R"RE(https?://players\.brightcove\.net/(?P<account_id>\d+)/(?P<player_id>[^/]+)_(?P<embed>[^/]+)/index\.html\?.*(?P<content_type>video|playlist)Id=(?P<video_id>\d+|ref:[^&]+))RE")
    auto [clean_url, smuggled] = unsmuggle_url(url, Value::object({}));
    auto m = match_valid_url(clean_url);
    std::string account_id = m.first.count("account_id") ? m.first.at("account_id") : "";
    std::string player_id = m.first.count("player_id") ? m.first.at("player_id") : "";
    std::string embed = m.first.count("embed") ? m.first.at("embed") : "";
    std::string content_type = m.first.count("content_type") ? m.first.at("content_type") : "";
    std::string video_id = m.first.count("video_id") ? m.first.at("video_id") : "";
    if (account_id.empty() || video_id.empty()) throw ExtractorError("Unable to extract video id");
    std::string base_url = "https://players.brightcove.net/" + account_id + "/" + player_id +
                           "_" + embed + "/";
    std::optional<std::string> policy_key;
    auto config = ctx.json(base_url + "config.json", video_id, false);
    if (config) {
        if (const Value* vc = jget(*config, "video_cloud")) policy_key = jstr(*vc, "policy_key");
    }
    if (!policy_key) {
        auto webpage = ctx.webpage(base_url + "index.min.js", video_id);
        if (webpage) {
            auto catalog = rx_group_opt(ctx, {R"RE(catalog\((\{.+?\})\);)RE"}, *webpage,
                                        "catalog", "1");
            if (catalog) {
                auto parsed = parse_json_ie(js_to_json(*catalog), video_id, nullptr, false);
                if (parsed) policy_key = jstr(*parsed, "policyKey");
            }
            if (!policy_key) {
                policy_key = rx_group_opt(ctx, {R"RE(policyKey\s*:\s*(["'])(?P<pk>.+?)\1)RE"},
                                          *webpage, "policy key", "pk");
            }
        }
    }
    std::string api_url = "https://edge.api.brightcove.com/playback/v1/accounts/" + account_id +
                          "/" + content_type + "s/" + video_id;
    std::map<std::string, std::string> headers;
    std::optional<std::string> referrer;
    if (smuggled && smuggled->is_object()) referrer = jstr(*smuggled, "referrer");
    if (referrer) {
        headers["Referer"] = *referrer;
        auto origin = rx_group_opt(ctx, {R"RE(https?://[^/]+)RE"}, *referrer, "origin", "0");
        if (origin) headers["Origin"] = *origin;
    }
    if (policy_key) headers["Accept"] = "application/json;pk=" + *policy_key;
    auto json_data = ctx.json(api_url, video_id, true, std::nullopt, {}, headers);
    if (!json_data) throw ExtractorError("Unable to download video data");
    if (content_type == "playlist") {
        Value entries = Value::array({});
        if (const Value* videos = jget(*json_data, "videos")) {
            if (videos->is_array()) {
                for (const Value& vid : videos->as_array()) {
                    if (!vid.is_object()) continue;
                    auto vid_id = jstr(vid, "id");
                    if (!vid_id) continue;
                    entries.as_array().push_back(
                        brightcove_parse_metadata(vid, *vid_id, headers, ctx));
                }
            }
        }
        return playlist_result(entries, jstr_or_num(*json_data, "id"),
                               jstr(*json_data, "name"), jstr(*json_data, "description"));
    }
    return brightcove_parse_metadata(*json_data, video_id, headers, ctx);
IE_END

// ---- theplatform.py ----
// Deviation: the HLS HEAD check in ThePlatformIE is skipped (the
// injected fetcher has no HEAD); SMIL-derived hls formats are used as
// they come. The _sign_url (sig) branch is not ported.
const std::string kThePlatformValid =
    R"RE((?:https?://(?:link|player)\.theplatform\.com/[sp]/(?P<provider_id>[^/]+)/(?:(?:(?:[^/]+/)+select/)?(?P<media>media/(?:guid/\d+/)?)?|(?P<config>(?:[^/\?]+/(?:swf|config)|onsite)/select/))?|theplatform:)(?P<id>[^/\?&]+))RE";
std::optional<std::string> theplatform_match_id(const std::string& url) {
    try {
        PyRegex rx(kThePlatformValid);
        std::map<std::string, std::string> groups;
        if (!rx.search(url, groups)) return std::nullopt;
        auto it = groups.find("id");
        if (it != groups.end()) return it->second;
    } catch (...) {
    }
    return std::nullopt;
}
std::string str_replace_all(std::string s, const std::string& from, const std::string& to) {
    size_t p = 0;
    while ((p = s.find(from, p)) != std::string::npos) {
        s.replace(p, from.size(), to);
        p += to.size();
    }
    return s;
}

IE_CLASS(ThePlatformIE, "ThePlatform", kThePlatformValid)
    auto [clean_url, smuggled] = unsmuggle_url(url, Value::object({}));
    auto m = match_valid_url(clean_url);
    std::string provider_id = m.first.count("provider_id") ? m.first.at("provider_id") : "dJ5BDC";
    std::string video_id = m.first.count("id") ? m.first.at("id") : "";
    if (video_id.empty()) throw ExtractorError("Unable to extract video id");
    std::string path = provider_id + "/";
    if (m.first.count("media")) path += m.first.at("media");
    path += video_id;
    auto qs = parse_qs(clean_url);
    if (qs.get("guid")) {
        auto webpage = ctx.webpage(clean_url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto scripts = findall_regex(R"RE(<script[^>]+src="([^"]+)")RE", *webpage);
        std::optional<std::string> feed_id;
        for (auto it = scripts.rbegin(); it != scripts.rend(); ++it) {
            if (it->size() < 2) continue;
            auto feed_script = ctx.webpage(proto_relative_url((*it)[1], "http:"), video_id);
            if (!feed_script) continue;
            feed_id = rx_group_opt(ctx, {R"RE(defaultFeedId\s*:\s*"([^"]+)")RE"},
                                   *feed_script, "default feed id", "1");
            if (feed_id) break;
        }
        if (!feed_id) throw ExtractorError("Unable to find feed id");
        return url_result("http://feed.theplatform.com/f/" + provider_id + "/" + *feed_id +
                          "?byGuid=" + qs.get("guid")->at(0));
    }
    std::string smil_url;
    bool force_smil = smuggled && smuggled->is_object() &&
                      jget(*smuggled, "force_smil_url") &&
                      jget(*smuggled, "force_smil_url")->is_bool() &&
                      jget(*smuggled, "force_smil_url")->as_bool();
    if (force_smil) {
        smil_url = clean_url;
    } else if (clean_url.find("/guid/") != std::string::npos) {
        auto webpage = ctx.webpage(clean_url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        smil_url = rx_group_opt(ctx,
                                {R"RE(<link[^>]+href=["']([^"']+)["'][^>]+type=["']application/smil\+xml)RE"},
                                *webpage, "smil url", "1").value_or("");
        if (smil_url.empty()) throw RegexNotFoundError("Unable to extract smil url");
        auto new_path = rx_group_opt(ctx,
                                     {R"RE(link\.theplatform\.com/s/((?:[^/?#&]+/)+[^/?#&]+))RE"},
                                     smil_url, "path", "1");
        if (new_path) path = *new_path;
        smil_url += (smil_url.find('?') == std::string::npos) ? "?" : "&formats=m3u,mpeg4";
    } else if (m.first.count("config")) {
        std::string config_url = clean_url + "&form=json";
        config_url = str_replace_all(config_url, "swf/", "config/");
        config_url = str_replace_all(config_url, "onsite/", "onsite/config/");
        auto config = ctx.json(config_url, video_id);
        std::optional<std::string> release_url;
        if (config) release_url = jstr(*config, "releaseUrl");
        if (!release_url)
            release_url = "http://link.theplatform.com/s/" + path + "?mbr=true";
        smil_url = *release_url + "&formats=MPEG4&manifest=f4m";
    } else {
        smil_url = "http://link.theplatform.com/s/" + path + "?mbr=true";
    }
    auto [formats_v, smil_subs] = theplatform_smil(ctx, smil_url, video_id);
    Value formats = Value::array({});
    for (const auto& f : formats_v) formats.as_array().push_back(f);
    auto meta = theplatform_metadata(ctx, path, video_id);
    Value ret = Value::object({});
    if (meta) ret = parse_theplatform_metadata(*meta);
    Value ret_subs = Value::object({});
    if (const Value* s = jget(ret, "subtitles")) ret_subs = *s;
    Value combined_subs = merge_subtitles({ret_subs, smil_subs});
    Value over = Value::object({});
    over.set("id", Value(video_id));
    over.set("formats", formats);
    over.set("subtitles", combined_subs);
    return merge_over(ret, over);
IE_END

IE_CLASS(ThePlatformFeedIE, "ThePlatformFeed",
         R"RE(https?://feed\.theplatform\.com/f/(?P<provider_id>[^/]+)/(?P<feed_id>[^?/]+)\?(?:[^&]+&)*(?P<filter>by(?:Gui|I)d=(?P<id>[^&]+)))RE")
    auto m = match_valid_url(url);
    std::string video_id = m.first.count("id") ? m.first.at("id") : "";
    std::string provider_id = m.first.count("provider_id") ? m.first.at("provider_id") : "";
    std::string feed_id = m.first.count("feed_id") ? m.first.at("feed_id") : "";
    std::string filter_query = m.first.count("filter") ? m.first.at("filter") : "";
    if (video_id.empty()) throw ExtractorError("Unable to extract video id");
    std::string real_url = "https://feed.theplatform.com/f/" + provider_id + "/" + feed_id +
                           "?form=json&" + filter_query;
    auto feed = ctx.json(real_url, video_id);
    if (!feed) throw ExtractorError("Unable to download feed data");
    const Value* entries = jget(*feed, "entries");
    if (!entries || !entries->is_array() || entries->as_array().empty())
        throw ExtractorError("Unable to extract feed entry");
    const Value& entry = entries->as_array()[0];
    std::optional<std::string> main_smil_url = jstr(entry, "plmedia$publicUrl");
    Value formats = Value::array({});
    Value subtitles = Value::object({});
    std::optional<std::string> first_video_id;
    std::optional<double> duration;
    std::vector<std::string> asset_types;
    if (const Value* items = jget(entry, "media$content")) {
        if (items->is_array()) {
            for (const Value& item : items->as_array()) {
                if (!item.is_object()) continue;
                auto smil_url = jstr(item, "plfile$url");
                if (!smil_url) continue;
                auto cur_video_id = theplatform_match_id(*smil_url);
                if (!first_video_id) {
                    first_video_id = cur_video_id;
                    duration = fnum_opt(jget(item, "plfile$duration"));
                }
                std::vector<std::string> file_asset_types;
                if (const Value* at = jget(item, "plfile$assetTypes")) {
                    if (at->is_array()) {
                        for (const Value& a : at->as_array()) {
                            if (a.is_string()) file_asset_types.push_back(a.as_string());
                        }
                    }
                }
                if (file_asset_types.empty()) {
                    auto qs = parse_qs(*smil_url);
                    if (auto v = qs.get("assetTypes")) file_asset_types = *v;
                }
                for (const auto& asset_type : file_asset_types) {
                    if (std::find(asset_types.begin(), asset_types.end(), asset_type) !=
                        asset_types.end())
                        continue;
                    asset_types.push_back(asset_type);
                    std::map<std::string, std::vector<std::string>> query;
                    query["mbr"] = {"true"};
                    query["formats"] = {jstr(item, "plfile$format").value_or("")};
                    query["assetTypes"] = {asset_type};
                    std::string base = main_smil_url.value_or(*smil_url);
                    auto [cur_fmts, cur_subs] =
                        theplatform_smil(ctx, update_url_query(base, query), video_id);
                    for (const auto& f : cur_fmts) formats.as_array().push_back(f);
                    subtitles = merge_subtitles({subtitles, cur_subs});
                }
            }
        }
    }
    Value thumbnails = Value::array({});
    if (const Value* thumbs = jget(entry, "media$thumbnails")) {
        if (thumbs->is_array()) {
            for (const Value& t : thumbs->as_array()) {
                if (!t.is_object()) continue;
                Value th = Value::object({});
                if (auto u = jstr(t, "plfile$url")) th.set("url", Value(*u));
                if (auto w = jint_opt(jget(t, "plfile$width"))) th.set("width", Value(static_cast<double>(*w)));
                if (auto h = jint_opt(jget(t, "plfile$height"))) th.set("height", Value(static_cast<double>(*h)));
                thumbnails.as_array().push_back(th);
            }
        }
    }
    std::optional<long long> timestamp;
    if (auto v = jint_opt(jget(entry, "media$availableDate"))) timestamp = *v / 1000;
    Value categories = Value::array({});
    if (const Value* cats = jget(entry, "media$categories")) {
        if (cats->is_array()) {
            for (const Value& c : cats->as_array()) {
                if (auto n = jstr(c, "media$name")) categories.as_array().push_back(Value(*n));
            }
        }
    }
    Value ret = Value::object({});
    if (first_video_id) {
        auto meta = theplatform_metadata(ctx, provider_id + "/" + *first_video_id, video_id);
        if (meta) ret = parse_theplatform_metadata(*meta);
    }
    Value ret_subs = Value::object({});
    if (const Value* s = jget(ret, "subtitles")) ret_subs = *s;
    Value over = Value::object({});
    over.set("id", Value(video_id));
    over.set("formats", formats);
    over.set("subtitles", merge_subtitles({subtitles, ret_subs}));
    over.set("thumbnails", thumbnails);
    if (duration) over.set("duration", Value(*duration));
    if (timestamp) over.set("timestamp", Value(static_cast<double>(*timestamp)));
    over.set("categories", categories);
    return merge_over(ret, over);
IE_END

// ---- spankbang.py ----
// Deviation: the stream_url_ / data-streamkey finditer patterns drop
// Python's (?!\\1) backrefs (unsupported by std::regex); the simplified
// patterns match the same values because URLs never contain quotes.
void spankbang_extract_format(ExtractContext& ctx, Value& formats, const std::string& format_id,
                              const std::string& format_url, const std::string& video_id) {
    auto f_url = url_or_none(format_url);
    if (!f_url) return;
    auto res = parse_resolution(format_id);
    auto ext = determine_ext(*f_url);
    auto starts_with = [](const std::string& s, const std::string& p) {
        return s.rfind(p, 0) == 0;
    };
    if (starts_with(format_id, "m3u8") || (ext && *ext == "m3u8")) {
        M3u8Opts opts;
        opts.ext = "mp4";
        opts.entry_protocol = "m3u8_native";
        opts.m3u8_id = "hls";
        opts.fatal = false;
        auto fmts = ctx.m3u8_formats(*f_url, video_id, opts);
        for (const auto& f : fmts) formats.as_array().push_back(f);
    } else if (starts_with(format_id, "mpd") || (ext && *ext == "mpd")) {
        ManifestOpts opts;
        opts.mpd_id = "dash";
        opts.fatal = false;
        auto fmts = ctx.mpd_formats(*f_url, video_id, opts);
        for (const auto& f : fmts) formats.as_array().push_back(f);
    } else if ((ext && *ext == "mp4") || res.count("width") || res.count("height")) {
        Value f = Value::object({});
        f.set("url", Value(*f_url));
        f.set("format_id", Value(format_id));
        if (res.count("width")) f.set("width", Value(static_cast<double>(res.at("width"))));
        if (res.count("height")) f.set("height", Value(static_cast<double>(res.at("height"))));
        formats.as_array().push_back(f);
    }
}

IE_CLASS(SpankBangIE, "SpankBang",
         R"RE(https?://(?:[^/]+\.)?spankbang\.com/(?:(?P<id>[\da-z]+)/(?:video|play|embed)\b|[\da-z]+-(?P<id_2>[\da-z]+)/playlist/[^/?#&]+))RE")
    auto m = match_valid_url(url);
    std::string video_id;
    {
        auto it = m.first.find("id");
        auto it2 = m.first.find("id_2");
        if (it != m.first.end()) video_id = it->second;
        else if (it2 != m.first.end()) video_id = it2->second;
        else throw ExtractorError("Unable to extract video id");
    }
    std::string page_url = url;
    {
        std::string needle = "/" + video_id + "/embed";
        size_t p = page_url.find(needle);
        if (p != std::string::npos) page_url.replace(p, needle.size(), "/" + video_id + "/video");
    }
    auto webpage = ctx.webpage(page_url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    if (rx_opt(ctx, {R"RE(<[^>]+\b(?:id|class)=["']video_removed)RE"}, *webpage, "removed"))
        throw ExtractorError("Video " + video_id + " is not available", true);
    Value formats = Value::array({});
    for (const auto& mm : findall_regex(
             R"RE(stream_url_([^\s=]+)\s*=\s*["']([^"']+)["'])RE", *webpage)) {
        if (mm.size() < 3) continue;
        spankbang_extract_format(ctx, formats, mm[1], mm[2], video_id);
    }
    if (formats.as_array().empty()) {
        auto stream_key = rx_group_opt(ctx, {R"RE(data-streamkey\s*=\s*["']([^"']+)["'])RE"},
                                       *webpage, "stream key", "1");
        if (!stream_key) throw RegexNotFoundError("Unable to extract stream key");
        auto body_bytes = urlencode_postdata({{"id", {*stream_key}}, {"data", {"0"}}});
        std::string body(body_bytes.begin(), body_bytes.end());
        auto stream = download_json(ctx.fetch, "https://spankbang.com/api/videos/stream",
                                    video_id, std::nullopt, true, body,
                                    {{"Referer", url},
                                     {"X-Requested-With", "XMLHttpRequest"}});
        if (!stream || !stream->is_object()) throw ExtractorError("Unable to download stream JSON");
        for (const auto& kv : stream->as_object()) {
            std::string furl;
            if (kv.second.is_string()) furl = kv.second.as_string();
            else if (kv.second.is_array() && !kv.second.as_array().empty() &&
                     kv.second.as_array()[0].is_string())
                furl = kv.second.as_array()[0].as_string();
            else continue;
            spankbang_extract_format(ctx, formats, kv.first, furl, video_id);
        }
    }
    Value info = search_json_ld(*webpage, video_id, false);
    Value first = Value::object({});
    first.set("id", Value(video_id));
    auto title = html_rx_opt(ctx, {R"RE((?s)<h1[^>]+\btitle=["']([^"]+)["']>)RE"}, *webpage, "title");
    first.set("title", Value(title.value_or(video_id)));
    auto description = rx_opt(ctx, {R"RE(<div[^>]+\bclass=["']bottom[^>]+>\s*<p>[^<]*</p>\s*<p>([^<]+))RE"},
                              *webpage, "description");
    if (description) first.set("description", Value(*description));
    if (auto thumb = og_search_thumbnail(*webpage)) first.set("thumbnail", Value(*thumb));
    auto uploader = html_rx_opt(ctx, {R"RE((?s)<svg[^>]+\bclass="(?:[^"]*?user[^"]*?)">.*?</svg>([^<]+))RE"},
                                *webpage, "uploader");
    if (uploader) first.set("uploader", Value(trim(*uploader)));
    auto uploader_id = rx_group_opt(ctx, {R"RE(<a[^>]+href="/profile/([^"]+)")RE"}, *webpage,
                                    "uploader_id", "1");
    if (uploader_id) first.set("uploader_id", Value(*uploader_id));
    auto dur_s = rx_opt(ctx, {R"RE(<div[^>]+\bclass=["']right_side[^>]+>\s*<span>([^<]+))RE"},
                        *webpage, "duration");
    if (dur_s) {
        if (auto d = parse_duration(*dur_s)) first.set("duration", Value(*d));
    }
    auto views_s = rx_opt(ctx, {R"RE(([\d,.]+)\s+plays)RE"}, *webpage, "view count");
    if (views_s) {
        if (auto n = str_to_int(*views_s)) first.set("view_count", Value(static_cast<double>(*n)));
    }
    first.set("formats", formats);
    if (auto al = rta_search(*webpage)) first.set("age_limit", Value(static_cast<double>(*al)));
    return merge_first(first, info);
IE_END

IE_CLASS(SpankBangPlaylistIE, "SpankBangPlaylist",
         R"RE(https?://(?:[^/]+\.)?spankbang\.com/(?P<id>[\da-z]+)/playlist/(?P<display_id>[^/]+))RE")
    auto playlist_id = match_id(url);
    if (!playlist_id) throw ExtractorError("Unable to extract playlist id");
    auto webpage = ctx.webpage(url, playlist_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value entries = Value::array({});
    for (const auto& mm : findall_regex(
             R"RE(<a[^>]+\bhref=["'](/?[\da-z]+-([\da-z]+)/playlist/[^"']+)["'])RE", *webpage)) {
        if (mm.size() < 3) continue;
        auto joined = urljoin(url, mm[1]);
        if (joined) entries.as_array().push_back(url_result(*joined, "SpankBang", mm[2]));
    }
    std::optional<std::string> title;
    auto elem = find_element("h1", std::nullopt, std::nullopt, "data-testid", "playlist-title");
    if (auto el = elem(Value(*webpage))) {
        if (el->is_string()) {
            auto c = clean_html(el->as_string());
            std::string t = c ? *c : el->as_string();
            const std::string suffix = " Playlist";
            if (t.size() >= suffix.size() &&
                t.compare(t.size() - suffix.size(), suffix.size(), suffix) == 0)
                t.resize(t.size() - suffix.size());
            title = trim(t);
        }
    }
    return playlist_result(entries, playlist_id, title);
IE_END

// ---- txxx.py ----
std::string txxx_decode_base64(const std::string& text) {
    static const std::vector<std::pair<std::string, std::string>> kSubs = {
        {"\xD0\x85", "S"}, {"\xD0\x86", "I"}, {"\xD0\x88", "J"}, {"\xD0\x90", "A"},
        {"\xD0\x92", "B"}, {"\xD0\x95", "E"}, {"\xD0\x9A", "K"}, {"\xD0\x9C", "M"},
        {"\xD0\x9D", "H"}, {"\xD0\x9E", "O"}, {"\xD0\xA0", "P"}, {"\xD0\xA1", "C"},
        {"\xD0\xA5", "X"},
    };
    std::string s = text;
    for (const auto& kv : kSubs) s = str_replace_all(s, kv.first, kv.second);
    for (auto& c : s) {
        if (c == ',') c = '/';
        else if (c == '.') c = '+';
        else if (c == '~') c = '=';
    }
    try {
        Bytes bytes = base64_decode_bytes(s);
        return std::string(bytes.begin(), bytes.end());
    } catch (...) {
        return "";
    }
}
std::string lstrip_underscores(const std::string& s) {
    size_t i = 0;
    while (i < s.size() && s[i] == '_') ++i;
    return s.substr(i);
}
Value txxx_get_formats(const std::string& host, const Value& video_file) {
    Value formats = Value::array({});
    if (!video_file.is_array()) return formats;
    int index = 0;
    for (const Value& video : video_file.as_array()) {
        auto vurl = jstr(video, "video_url");
        if (vurl && !vurl->empty()) {
            std::string decoded = txxx_decode_base64(*vurl);
            auto joined = urljoin("https://" + host, decoded);
            if (joined) {
                std::optional<std::string> format_id;
                const Value* fmt = jget(video, "format");
                if (fmt) {
                    if (fmt->is_string()) format_id = lstrip_underscores(fmt->as_string());
                    else if (fmt->is_array() && !fmt->as_array().empty() &&
                             fmt->as_array()[0].is_string())
                        format_id = lstrip_underscores(fmt->as_array()[0].as_string());
                }
                Value f = Value::object({});
                f.set("url", Value(*joined));
                if (format_id) f.set("format_id", Value(*format_id));
                f.set("quality", Value(static_cast<double>(index)));
                formats.as_array().push_back(f);
            }
        }
        ++index;
    }
    return formats;
}

IE_CLASS(TxxxIE, "Txxx",
         R"RE(https?://(?:www\.)?(?P<host>hclips\.com|hdzog\.com|hdzog\.tube|hotmovs\.com|hotmovs\.tube|inporn\.com|privatehomeclips\.com|tubepornclassic\.com|txxx\.com|txxx\.tube|upornia\.com|upornia\.tube|vjav\.com|vjav\.tube|vxxx\.com|voyeurhit\.com|voyeurhit\.tube)/(?:videos?[/-]|embed/)(?P<id>\d+)(?:/(?P<display_id>[^/?#]+))?)RE")
    auto m = match_valid_url(url);
    std::string host = m.first.count("host") ? m.first.at("host") : "";
    std::string video_id = m.first.count("id") ? m.first.at("id") : "";
    if (host.empty() || video_id.empty()) throw ExtractorError("Unable to extract video id");
    std::optional<std::string> display_id;
    if (m.first.count("display_id")) display_id = m.first.at("display_id");
    std::map<std::string, std::string> headers = {{"Referer", url},
                                                   {"X-Requested-With", "XMLHttpRequest"}};
    auto video_file = ctx.json("https://" + host + "/api/videofile.php?video_id=" + video_id +
                                   "&lifetime=8640000",
                               video_id, true, std::nullopt, {}, headers);
    if (!video_file) throw ExtractorError("Unable to download video file info");
    long long id_num = 0;
    try { id_num = std::stoll(video_id); } catch (...) {}
    std::string slug = std::to_string(1000000 * (id_num / 1000000)) + "/" +
                       std::to_string(1000 * (id_num / 1000));
    auto video_info = ctx.json("https://" + host + "/api/json/video/86400/" + slug + "/" +
                                   video_id + ".json",
                               video_id, true, std::nullopt, {}, headers);
    if (!video_info) throw ExtractorError("Unable to download video info");
    Value info = Value::object({});
    info.set("id", Value(video_id));
    if (display_id) info.set("display_id", Value(*display_id));
    if (const Value* video = jget(*video_info, "video")) {
        if (auto t = jstr(*video, "title")) info.set("title", Value(*t));
        if (const Value* user = jget(*video, "user")) {
            if (auto u = jstr(*user, "username")) info.set("uploader", Value(*u));
        }
        if (auto d = parse_duration(jval_or_null(jget(*video, "duration"))))
            info.set("duration", Value(*d));
        if (const Value* stats = jget(*video, "statistics")) {
            if (auto v = jint_opt(jget(*stats, "viewed"))) info.set("view_count", Value(static_cast<double>(*v)));
            if (auto v = jint_opt(jget(*stats, "likes"))) info.set("like_count", Value(static_cast<double>(*v)));
            if (auto v = jint_opt(jget(*stats, "dislikes"))) info.set("dislike_count", Value(static_cast<double>(*v)));
        }
        if (auto t = jstr(*video, "thumbsrc")) {
            if (auto ok = url_or_none(*t)) info.set("thumbnail", Value(*ok));
        }
    }
    info.set("age_limit", Value(18.0));
    info.set("formats", txxx_get_formats(host, *video_file));
    return info;
IE_END

IE_CLASS(PornTopIE, "PornTop",
         R"RE(https?://(?P<host>(?:www\.)?porntop\.com)/video/(?P<id>\d+)(?:/(?P<display_id>[^/?]+))?)RE")
    auto m = match_valid_url(url);
    std::string host = m.first.count("host") ? m.first.at("host") : "";
    std::string video_id = m.first.count("id") ? m.first.at("id") : "";
    if (host.empty() || video_id.empty()) throw ExtractorError("Unable to extract video id");
    std::optional<std::string> display_id;
    if (m.first.count("display_id")) display_id = m.first.at("display_id");
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value ld = search_json(R"RE(\bschemaJson\s*=)RE", *webpage, "JSON-LD", video_id, "",
                           R"RE({[^<]+?VideoObject[^<]+};)RE", true, std::nullopt, [](const std::string& s) { return js_to_json(s); },
                           ctx.warn);
    Value json_ld = json_ld_video_object(ld);
    auto b64c = rx_group_opt(ctx, {R"RE(window\.initPlayer\(.*}}},\s*'([^']+)')RE"}, *webpage,
                             "json_urls", "1");
    if (!b64c) throw RegexNotFoundError("Unable to extract json_urls");
    auto video_file = parse_json_ie(txxx_decode_base64(*b64c), video_id);
    Value first = Value::object({});
    first.set("id", Value(video_id));
    if (display_id) first.set("display_id", Value(*display_id));
    first.set("age_limit", Value(18.0));
    first.set("formats", txxx_get_formats(host, video_file.value_or(Value::array({}))));
    return merge_first(first, json_ld);
IE_END

void register_group24_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out) {
    out.push_back(std::make_shared<SpreakerIE>());
    out.push_back(std::make_shared<SpreakerShowIE>());
    out.push_back(std::make_shared<Art19IE>());
    out.push_back(std::make_shared<Art19ShowIE>());
    out.push_back(std::make_shared<JamendoIE>());
    out.push_back(std::make_shared<JamendoAlbumIE>());
    out.push_back(std::make_shared<BandlabIE>());
    out.push_back(std::make_shared<BandlabPlaylistIE>());
    out.push_back(std::make_shared<ImdbIE>());
    out.push_back(std::make_shared<ImdbListIE>());
    out.push_back(std::make_shared<KhanAcademyIE>());
    out.push_back(std::make_shared<KhanAcademyUnitIE>());
    out.push_back(std::make_shared<GeniusIE>());
    out.push_back(std::make_shared<GeniusLyricsIE>());
    out.push_back(std::make_shared<BrightcoveLegacyIE>());
    out.push_back(std::make_shared<BrightcoveNewIE>());
    out.push_back(std::make_shared<ThePlatformIE>());
    out.push_back(std::make_shared<ThePlatformFeedIE>());
    out.push_back(std::make_shared<SpankBangIE>());
    out.push_back(std::make_shared<SpankBangPlaylistIE>());
    out.push_back(std::make_shared<TxxxIE>());
    out.push_back(std::make_shared<PornTopIE>());
}

}  // namespace ytdlp
