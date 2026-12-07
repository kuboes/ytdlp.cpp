#include "extractors_group10.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <map>
#include <regex>
#include <set>
#include <string>

#include "extractor_common.hpp"
#include "extractor_manifests.hpp"
#include "extractor_net.hpp"
#include "iso639_map.hpp"
#include "pp_metadataparser.hpp"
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
    if (!v || !v->is_string()) return std::nullopt;
    return v->as_string();
}
std::optional<std::string> html_rx_opt(ExtractContext& ctx, const std::vector<std::string>& pats,
                                       const std::string& text, const std::string& name) {
    SearchOpts o;
    o.fatal = false;
    o.warn = ctx.warn;
    auto v = html_search_regex(pats, text, name, o);
    if (!v || !v->is_string()) return std::nullopt;
    return v->as_string();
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
std::optional<std::string> og_desc(ExtractContext& ctx, const std::string& html) {
    return og_search_description(html, nonfatal_opts(ctx));
}
std::optional<std::string> og_thumb(ExtractContext& ctx, const std::string& html) {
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
    if (f->is_number()) {
        double d = f->as_number();
        if (d == std::trunc(d)) return std::to_string(static_cast<long long>(d));
        return std::to_string(d);
    }
    return std::nullopt;
}
std::optional<long long> jint_opt(const Value* v) {
    return v ? int_or_none(*v) : std::nullopt;
}
std::optional<double> fnum_opt(const Value* v) {
    return v ? float_or_none(*v) : std::nullopt;
}
Value jval_or_null(const Value* v) {
    return v ? *v : Value();
}
// First non-null string among several keys of an object (Python:
// dict_get(..., (keys...)) / traverse_obj alternatives).
std::optional<std::string> dict_get_str(const Value& v, const std::vector<std::string>& keys) {
    for (const auto& k : keys) {
        auto s = jstr(v, k);
        if (s) return s;
    }
    return std::nullopt;
}
// Python: str(obj) for a string-or-number JSON value.
std::optional<std::string> value_to_py_str(const Value* v) {
    if (!v) return std::nullopt;
    if (v->is_string()) return v->as_string();
    if (v->is_number()) {
        double d = v->as_number();
        if (d == std::trunc(d)) return std::to_string(static_cast<long long>(d));
        return std::to_string(d);
    }
    return std::nullopt;
}
std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}
// Python: urlparse(url).path (scheme+host stripped, query/fragment dropped).
std::string url_path_only(const std::string& url) {
    size_t scheme = url.find("://");
    size_t start = scheme == std::string::npos ? 0 : scheme + 3;
    size_t slash = url.find('/', start);
    if (slash == std::string::npos) return "/";
    size_t end = url.find_first_of("?#", slash);
    return url.substr(slash, end == std::string::npos ? std::string::npos : end - slash);
}
// Python: update_url(url, query=None) — drop the query string.
std::string strip_query(const std::string& url) {
    size_t q = url.find('?');
    return q == std::string::npos ? url : url.substr(0, q);
}
// Python: '{w}x{h}bb.{f}'.format(...) style template substitution.
std::string format_template(const std::string& tmpl,
                            const std::map<std::string, std::string>& fields) {
    std::string out = tmpl;
    for (const auto& kv : fields) {
        std::string ph = "{" + kv.first + "}";
        size_t pos = 0;
        while ((pos = out.find(ph, pos)) != std::string::npos) {
            out.replace(pos, ph.size(), kv.second);
            pos += kv.second.size();
        }
    }
    return out;
}

// ---- JSON-LD (verbatim copy of the group6 port) ----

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
        R"(<script[^>]+type=(["\'])application/ld\+json\1[^>]*>(?P<json_ld>.+?)</script>)"};
    // findall equivalent: repeatedly search from the end of the last match.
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
// Python: merge_dicts(a, b) — first non-null wins, empty string replaced.
Value merge_first(const Value& a, const Value& b) {
    Value out = Value::object({});
    if (b.is_object()) {
        for (const auto& kv : b.as_object()) out.set(kv.first, kv.second);
    }
    if (a.is_object()) {
        for (const auto& kv : a.as_object()) {
            const Value* cur = out.find(kv.first);
            if (!cur || cur->is_null() ||
                (cur->is_string() && cur->as_string().empty())) {
                out.set(kv.first, kv.second);
            }
        }
    }
    return out;
}

// ---- AMP feed helper (amp.py _extract_feed_info) ----

Value extract_amp_feed(ExtractContext& ctx, const std::string& url) {
    auto feed = download_json(ctx.fetch, url, std::nullopt, std::nullopt, true, std::nullopt, {},
                              {}, [](const std::string& s) { return strip_jsonp(s); }, ctx.warn);
    if (!feed) throw ExtractorError("Unable to download AMP feed");
    const Value* channel = jget(*feed, "channel");
    const Value* item = channel ? jget(*channel, "item") : nullptr;
    if (!item) {
        std::string err;
        const Value* e = feed->find("error");
        if (e && e->is_string()) err = e->as_string();
        throw ExtractorError("AMP feed said: " + err);
    }
    auto get_media_node = [item](const std::string& name,
                                 const std::string& media_name) -> const Value* {
        const Value* media_group = jget(*item, "media-group");
        const Value* node = nullptr;
        if (media_group) node = jget(*media_group, media_name);
        if (!node) node = jget(*item, media_name);
        if (!node) node = jget(*item, name);
        return node;
    };
    // media-content: dict or list of dicts
    const Value* media_content = get_media_node("content", "media-content");
    std::vector<Value> contents;
    if (media_content) {
        if (media_content->is_array()) {
            for (const auto& c : media_content->as_array()) contents.push_back(c);
        } else {
            contents.push_back(*media_content);
        }
    }
    std::vector<Value> formats;
    for (const auto& mc : contents) {
        const Value* attrs = jget(mc, "@attributes");
        if (!attrs) continue;
        auto murl = jstr(*attrs, "url");
        if (!murl) continue;
        auto ext = determine_ext(*murl, std::nullopt);
        if (ext && *ext == "f4m") {
            auto fs = ctx.f4m_formats(*murl + "?hdcore=3.4.0&plugin=aasp-3.4.0.132.124",
                                      std::nullopt, ManifestOpts{std::nullopt, std::nullopt,
                                                                 std::string("hds"), std::nullopt,
                                                                 std::nullopt, std::nullopt, false});
            formats.insert(formats.end(), fs.begin(), fs.end());
        } else if (ext && *ext == "m3u8") {
            M3u8Opts o;
            o.ext = std::string("mp4");
            o.m3u8_id = std::string("hls");
            o.fatal = false;
            auto fs = ctx.m3u8_formats(*murl, std::nullopt, o);
            formats.insert(formats.end(), fs.begin(), fs.end());
        } else {
            const Value* cat = get_media_node("category", "media-category");
            std::optional<std::string> label;
            if (cat) {
                const Value* ca = jget(*cat, "@attributes");
                if (ca) label = jstr(*ca, "label");
            }
            Value f = Value::object({});
            f.set("format_id", str_or_null(label));
            f.set("url", Value(*murl));
            f.set("tbr", jval_or_null(attrs->find("bitrate")));
            f.set("filesize", jval_or_null(attrs->find("fileSize")));
            f.set("ext", str_or_null(ext));
            formats.push_back(f);
        }
    }
    Value thumbnails = Value::array({});
    const Value* media_thumbnail = get_media_node("thumbnail", "media-thumbnail");
    std::vector<Value> thumbs;
    if (media_thumbnail) {
        if (media_thumbnail->is_array()) {
            for (const auto& t : media_thumbnail->as_array()) thumbs.push_back(t);
        } else {
            thumbs.push_back(*media_thumbnail);
        }
    }
    for (const auto& th : thumbs) {
        const Value* attrs = jget(th, "@attributes");
        if (!attrs) continue;
        auto turl = jstr(*attrs, "url");
        if (!turl) continue;
        Value t = Value::object({});
        t.set("url", Value(proto_relative_url(*turl, "http:")));
        t.set("width", ll_or_null(int_or_none(jval_or_null(attrs->find("width")))));
        t.set("height", ll_or_null(int_or_none(jval_or_null(attrs->find("height")))));
        thumbnails.as_array().push_back(t);
    }
    Value subtitles = Value::object({});
    const Value* media_subtitle = get_media_node("subTitle", "media-subTitle");
    std::vector<Value> subs;
    if (media_subtitle) {
        if (media_subtitle->is_array()) {
            for (const auto& s : media_subtitle->as_array()) subs.push_back(s);
        } else {
            subs.push_back(*media_subtitle);
        }
    }
    for (const auto& sub : subs) {
        const Value* attrs = jget(sub, "@attributes");
        if (!attrs) continue;
        auto href = jstr(*attrs, "href");
        if (!href) continue;
        std::string lang = jstr(*attrs, "lang").value_or("en");
        auto ext = mimetype2ext(jstr(*attrs, "type"));
        if (!ext) ext = determine_ext(*href, std::nullopt);
        Value entry = Value::object({});
        entry.set("url", Value(*href));
        entry.set("ext", str_or_null(ext));
        Value arr = Value::array({});
        const Value* cur = subtitles.find(lang);
        if (cur && cur->is_array()) arr = *cur;
        arr.as_array().push_back(entry);
        subtitles.set(lang, arr);
    }
    std::optional<long long> timestamp;
    auto pub_date = jstr(*item, "pubDate");
    if (pub_date) timestamp = unified_timestamp(*pub_date);
    if (!timestamp) {
        auto dc = jstr(*item, "dc-date");
        if (dc) timestamp = parse_iso8601(*dc);
    }
    std::optional<long long> duration;
    if (!contents.empty()) {
        const Value* attrs = jget(contents[0], "@attributes");
        if (attrs) duration = int_or_none(jval_or_null(attrs->find("duration")));
    }
    Value info = Value::object({});
    info.set("id", jval_or_null(item->find("guid")));
    info.set("title", jval_or_null(item->find("title")));
    info.set("description", jval_or_null(item->find("description")));
    info.set("thumbnails", thumbnails);
    info.set("timestamp", ll_or_null(timestamp));
    info.set("duration", ll_or_null(duration));
    info.set("subtitles", subtitles);
    Value fmt_arr = Value::array({});
    for (auto& f : formats) fmt_arr.as_array().push_back(f);
    info.set("formats", fmt_arr);
    return info;
}

// ---- Nuxt function-data parse returning the raw object (AmadeusTV) ----
// Same regex/parse as extractor_net::search_nuxt_data, but returns the
// whole parsed object instead of traversing ('data', 0).
Value search_nuxt_raw(const std::string& webpage, const std::optional<std::string>& video_id,
                      bool fatal, WarnFn2 warn) {
    std::string rectx = py_re_escape("__NUXT__");
    std::string function_re =
        R"(\(function\((?P<arg_keys>.*?)\){.*?\breturn\s+(?P<js>{.*?})\s*;?\s*}\((?P<arg_vals>.*?)\))";
    SearchOpts o;
    o.fatal = fatal;
    o.warn = warn;
    auto groups = search_regex_groups(
        {R"(<script>\s*window\.)" + rectx + "=" + function_re + R"(\s*\)\s*;?\s*</script>)",
         rectx + R"(\(.*?)" + function_re},
        webpage, "__NUXT__", {"js", "arg_keys", "arg_vals"}, o);
    if (!groups || !groups->is_array() || groups->as_array().size() != 3)
        return Value::object({});
    const auto& g = groups->as_array();
    if (g[0].is_null()) return Value::object({});
    std::string js = g[0].as_string();
    std::string arg_keys = g[1].is_string() ? g[1].as_string() : "";
    std::string arg_vals = g[2].is_string() ? g[2].as_string() : "";
    auto parsed_vals = parse_json_ie(
        "[" + arg_vals + "]", video_id,
        [](const std::string& s) { return js_to_json(s); }, fatal, "", false, warn);
    std::vector<std::string> keys;
    {
        size_t start = 0;
        while (start <= arg_keys.size()) {
            size_t comma = arg_keys.find(',', start);
            std::string k = arg_keys.substr(start, comma == std::string::npos ? std::string::npos
                                                                                : comma - start);
            size_t kb = k.find_first_not_of(" \t");
            size_t ke = k.find_last_not_of(" \t");
            if (kb != std::string::npos) keys.push_back(k.substr(kb, ke - kb + 1));
            if (comma == std::string::npos) break;
            start = comma + 1;
        }
    }
    std::map<std::string, std::string> args;
    if (parsed_vals && parsed_vals->is_array()) {
        const auto& vals = parsed_vals->as_array();
        for (size_t i = 0; i < keys.size() && i < vals.size(); ++i) {
            args[keys[i]] = vals[i].dump();
        }
    }
    auto ret = parse_json_ie(
        js, video_id,
        [args](const std::string& s) { return js_to_json(s, args); }, fatal, "", false, warn);
    return ret ? *ret : Value::object({});
}

}  // namespace

// ---- AbcNewsVideoIE / AbcNewsIE (amp.py helper above) ----

class AbcNewsVideoIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "AbcNewsVideo"; }
    std::string valid_url() const override {
        return R"(https?://(?:abcnews\.go\.com/(?:(?:[^/]+/)*video/(?P<display_id>[0-9a-z-]+)-|video/(?:embed|itemfeed)\?.*?\bid=)|fivethirtyeight\.abcnews\.go\.com/video/embed/\d+/)(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto m = match_valid_url(url);
        auto video_id = m.first.at("id");
        Value info = extract_amp_feed(ctx, "http://abcnews.go.com/video/itemfeed?id=" + video_id);
        info.set("id", Value(video_id));
        auto it = m.first.find("display_id");
        info.set("display_id", it != m.first.end() ? Value(it->second) : Value());
        return info;
    }
};

class AbcNewsIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "AbcNews"; }
    std::string valid_url() const override {
        return R"(https?://abcnews\.go\.com/(?:[^/]+/)+(?P<display_id>[0-9a-z-]+)/story\?id=(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string story_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, story_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        SearchOpts o;
        o.warn = ctx.warn;
        auto story_json = ctx.search({R"(window\['__abcnews__'\]\s*=\s*({.+?});)"}, *webpage,
                                     "__abcnews__", o);
        if (!story_json || !story_json->is_string())
            throw ExtractorError("Unable to extract story data");
        auto story_parsed = parse_json_ie(story_json->as_string(), story_id);
        if (!story_parsed) throw ExtractorError("Unable to parse story data");
        const Value* story = nullptr;
        {
            const Value* page = jget(*story_parsed, "page");
            const Value* content = page ? jget(*page, "content") : nullptr;
            const Value* st = content ? jget(*content, "story") : nullptr;
            const Value* ev = st ? jget(*st, "everscroll") : nullptr;
            if (ev && ev->is_array() && !ev->as_array().empty()) story = &ev->as_array()[0];
        }
        if (!story) throw ExtractorError("Unable to extract story");
        const Value* contents = jget(*story, "articleContents");
        Value entries = Value::array({});
        const Value* fv = jget(*story, "featuredVideo");
        if (fv) {
            const Value* video = jget(*fv, "video");
            auto feed = video ? jstr(*video, "feed") : std::nullopt;
            if (feed) {
                Value extra = Value::object({});
                extra.set("thumbnail", jval_or_null(fv->find("images")));
                extra.set("description", jval_or_null(fv->find("description")));
                const Value* up = fv->find("uploadDate");
                extra.set("timestamp",
                          up && up->is_string() ? ll_or_null(parse_iso8601(up->as_string()))
                                                : Value());
                extra.set("duration", jval_or_null(fv->find("duration")));
                // duration is a string like "180" in the fixture; parse it.
                const Value* d = fv->find("duration");
                if (d) extra.set("duration", num_or_null(parse_duration(*d)));
                entries.as_array().push_back(url_result(
                    *feed, std::string("AbcNewsVideo"), jstr_or_num(*fv, "id"),
                    jstr(*fv, "name"), false, extra));
            }
        }
        if (contents) {
            const Value* inlines = jget(*contents, "inlines");
            if (inlines && inlines->is_array()) {
                for (const auto& inl : inlines->as_array()) {
                    std::string type = jstr(inl, "type").value_or("");
                    if (type == "iframe") {
                        const Value* attrs = jget(inl, "attrs");
                        auto src = attrs ? jstr(*attrs, "src") : std::nullopt;
                        if (src) entries.as_array().push_back(url_result(*src));
                    } else if (type == "video") {
                        auto vid = jstr_or_num(inl, "id");
                        auto desc = jstr(inl, "description");
                        Value extra = Value::object({});
                        std::string thumb;
                        auto img_src = jstr(inl, "imgSrc");
                        auto img_def = jstr(inl, "imgDefault");
                        if (img_src) thumb = *img_src;
                        else if (img_def) thumb = *img_def;
                        extra.set("thumbnail", thumb.empty() ? Value() : Value(thumb));
                        extra.set("description", str_or_null(desc));
                        const Value* d = inl.find("duration");
                        extra.set("duration", d ? num_or_null(parse_duration(*d)) : Value());
                        if (vid) {
                            entries.as_array().push_back(url_result(
                                "http://abcnews.go.com/video/embed?id=" + *vid,
                                std::string("AbcNewsVideo"), vid, desc, false, extra));
                        }
                    }
                }
            }
        }
        std::optional<std::string> headline, subhead;
        if (contents) {
            headline = jstr(*contents, "headline");
            subhead = jstr(*contents, "subHead");
        }
        return playlist_result(entries, story_id, headline, subhead);
    }
};

// ---- ABCOTVSIE / ABCOTVSClipsIE ----

class ABCOTVSIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "ABCOTVS"; }
    std::string valid_url() const override {
        return R"(https?://(?P<site>abc7news|abc7|abc13|abc11|abc15|abc30)\.com/(?:[^/]+/)+(?P<display_id>[^/]+)/(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto m = match_valid_url(url);
        std::string site = m.second.size() > 1 ? m.second[1] : "";
        std::string display_id = m.second.size() > 2 ? m.second[2] : "";
        std::string video_id = m.second.size() > 3 ? m.second[3] : "";
        if (display_id.empty()) display_id = video_id;
        static const std::map<std::string, std::string> kStations = {
            {"abc7news", "kgo"}, {"abc7", "kgo"}, {"abc13", "ktrk"}, {"abc11", "wtvd"},
            {"abc15", "knxv"}, {"abc30", "kfsn"}, {"kabc", "kabc"}, {"ktrk", "ktrk"},
            {"wtvd", "wtvd"}, {"wls", "wls"}, {"wpvi", "wpvi"}, {"kfsn", "kfsn"},
        };
        auto st = kStations.find(site);
        if (st == kStations.end()) throw ExtractorError("Unknown ABCOTVS station: " + site);
        std::string station = st->second;
        auto resp = ctx.json("https://api.abcotvs.com/v2/content", display_id, true, std::nullopt,
                             {{"id", video_id},
                              {"key", "otv.web." + station + ".story"},
                              {"station", station}});
        if (!resp) throw ExtractorError("Unable to download video data");
        const Value* data = jget(*resp, "data");
        if (!data) throw ExtractorError("Unable to extract video data");
        const Value* video = data;
        const Value* fm = jget(*data, "featuredMedia");
        if (fm) {
            const Value* fv = jget(*fm, "video");
            if (fv) video = fv;
        }
        std::string vid = jstr_or_num(*video, "id").value_or(
            jstr_or_num(*video, "publishedKey").value_or(video_id));
        std::string title = jstr(*video, "title").value_or("");
        if (title.empty()) title = jstr(*video, "linkText").value_or("");
        std::vector<Value> formats;
        auto m3u8_url = jstr(*video, "m3u8");
        if (m3u8_url) {
            M3u8Opts o;
            o.ext = std::string("mp4");
            o.m3u8_id = std::string("hls");
            o.fatal = false;
            auto fs = ctx.m3u8_formats(m3u8_url->substr(0, m3u8_url->find('?')), display_id, o);
            formats.insert(formats.end(), fs.begin(), fs.end());
        }
        auto mp4_url = jstr(*video, "mp4");
        if (mp4_url) {
            Value f = Value::object({});
            f.set("abr", Value(128.0));
            f.set("format_id", Value("https"));
            f.set("height", Value(360.0));
            f.set("url", Value(*mp4_url));
            f.set("width", Value(640.0));
            formats.push_back(f);
        }
        const Value* image = jget(*video, "image");
        std::optional<std::string> thumbnail;
        if (image) {
            thumbnail = jstr(*image, "source");
            if (!thumbnail) thumbnail = jstr(*image, "dynamicSource");
        }
        std::optional<std::string> description = jstr(*video, "description");
        if (!description) description = jstr(*video, "caption");
        if (!description) {
            const Value* meta = jget(*data, "meta");
            if (meta) description = jstr(*meta, "description");
        }
        Value info = Value::object({});
        info.set("id", Value(vid));
        info.set("display_id", Value(display_id));
        info.set("title", Value(title));
        info.set("description", str_or_null(description));
        info.set("thumbnail", str_or_null(thumbnail));
        const Value* date = video->find("date");
        info.set("timestamp", date ? ll_or_null(int_or_none(*date)) : Value());
        const Value* len = video->find("length");
        info.set("duration", len ? ll_or_null(int_or_none(*len)) : Value());
        Value fmt_arr = Value::array({});
        for (auto& f : formats) fmt_arr.as_array().push_back(f);
        info.set("formats", fmt_arr);
        return info;
    }
};

class ABCOTVSClipsIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "ABCOTVSClips"; }
    std::string valid_url() const override {
        return R"(https?://clips\.abcotvs\.com/(?:[^/]+/)*video/(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto resp = ctx.json("https://clips.abcotvs.com/vogo/video/getByIds?ids=" + video_id,
                             video_id);
        if (!resp) throw ExtractorError("Unable to download video data");
        const Value* results = jget(*resp, "results");
        if (!results || !results->is_array() || results->as_array().empty())
            throw ExtractorError("Unable to extract video data");
        const Value& vd = results->as_array()[0];
        std::vector<Value> formats;
        auto vurl = jstr(vd, "videoURL");
        if (vurl) {
            M3u8Opts o;
            o.ext = std::string("mp4");
            o.fatal = false;
            auto fs = ctx.m3u8_formats(vurl->substr(0, vurl->find('?')), video_id, o);
            formats.insert(formats.end(), fs.begin(), fs.end());
        }
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("title", jval_or_null(vd.find("title")));
        info.set("description", jval_or_null(vd.find("description")));
        info.set("thumbnail", jval_or_null(vd.find("thumbnailURL")));
        const Value* dur = vd.find("duration");
        info.set("duration", dur ? ll_or_null(int_or_none(*dur)) : Value());
        const Value* pub = vd.find("pubDate");
        info.set("timestamp", pub ? ll_or_null(int_or_none(*pub)) : Value());
        Value fmt_arr = Value::array({});
        for (auto& f : formats) fmt_arr.as_array().push_back(f);
        info.set("formats", fmt_arr);
        return info;
    }
};

// ---- AdobeTVVideoIE ----

class AdobeTVVideoIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "AdobeTVVideo"; }
    std::string valid_url() const override {
        return R"(https?://video\.tv\.adobe\.com/v/(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        Value video_data = search_json(R"(var\s+bridge\s*=)", *webpage, "bridged data", video_id,
                                       "", R"({(?s:.+)})", true, std::nullopt, nullptr, ctx.warn);
        std::vector<Value> formats;
        const Value* sources = jget(video_data, "sources");
        if (sources && sources->is_array()) {
            for (const auto& source : sources->as_array()) {
                auto fmt = jstr(source, "format");
                auto src = jstr(source, "src");
                if (!fmt || *fmt == "playlist") continue;
                auto source_url = src ? url_or_none(*src) : std::nullopt;
                if (!source_url) continue;
                std::vector<Value> fmts;
                auto ext = determine_ext(*source_url, std::nullopt);
                if (ext && *ext == "m3u8") {
                    M3u8Opts o;
                    o.ext = std::string("mp4");
                    o.m3u8_id = std::string("hls");
                    o.fatal = false;
                    fmts = ctx.m3u8_formats(*source_url, video_id, o);
                } else {
                    Value f = Value::object({});
                    f.set("url", Value(*source_url));
                    fmts.push_back(f);
                }
                for (auto& f : fmts) {
                    const Value* dur = source.find("duration");
                    f.set("duration", dur ? num_or_null(float_or_none(*dur, 1000)) : Value());
                    auto kb = int_or_none(jval_or_null(source.find("kilobytes")));
                    f.set("filesize", kb ? Value(static_cast<double>(*kb * 1000)) : Value());
                    f.set("format_id",
                          Value(join_nonempty({jstr(source, "format"), jstr(source, "label")})));
                    const Value* h = source.find("height");
                    f.set("height", h ? ll_or_null(int_or_none(*h)) : Value());
                    const Value* tbr = source.find("bitrate");
                    f.set("tbr", tbr ? ll_or_null(int_or_none(*tbr)) : Value());
                    const Value* w = source.find("width");
                    f.set("width", w ? ll_or_null(int_or_none(*w)) : Value());
                    formats.push_back(f);
                }
            }
        }
        Value subtitles = Value::object({});
        const Value* translations = jget(video_data, "translations");
        if (translations && translations->is_array()) {
            for (const auto& tr : translations->as_array()) {
                std::string lang = jstr(tr, "language_w3c").value_or("");
                if (lang.empty()) {
                    auto lm = jstr(tr, "language_medium");
                    if (lm) lang = iso639_long2short(*lm);
                }
                if (lang.empty()) lang = "und";
                auto vtt = jstr(tr, "vttPath");
                if (!vtt) continue;
                Value entry = Value::object({});
                entry.set("ext", Value("vtt"));
                entry.set("url", Value(proto_relative_url(*vtt)));
                Value arr = Value::array({});
                const Value* cur = subtitles.find(lang);
                if (cur && cur->is_array()) arr = *cur;
                arr.as_array().push_back(entry);
                subtitles.set(lang, arr);
            }
        }
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("formats", Value::array({}));
        for (auto& f : formats) info.find("formats")->as_array().push_back(f);
        info.set("subtitles", subtitles);
        auto title = jstr(video_data, "title");
        info.set("title", title ? Value(*clean_html(title)) : Value());
        auto desc = jstr(video_data, "description");
        std::optional<std::string> clean_desc;
        if (desc) clean_desc = clean_html(desc);
        if (clean_desc && !clean_desc->empty()) info.set("description", Value(*clean_desc));
        else info.set("description", Value());
        const Value* video = jget(video_data, "video");
        std::optional<std::string> poster;
        if (video) {
            auto p = jstr(*video, "poster");
            if (p) poster = proto_relative_url(*p);
        }
        info.set("thumbnail", str_or_null(poster));
        return info;
    }
};

// ---- AeonCoIE ----

class AeonCoIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "AeonCo"; }
    std::string valid_url() const override {
        return R"(https?://aeon\.co/(?:videos|essays|films|ideas|videos?)/(?P<id>[\w-]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        std::optional<std::string> embed_url;
        for (const auto& e : yield_json_ld(*webpage, video_id)) {
            if (!json_ld_is_type(e, "VideoObject")) continue;
            auto eu = jstr(e, "embedUrl");
            if (eu) {
                auto checked = url_or_none(*eu);
                if (checked) {
                    embed_url = checked;
                    break;
                }
            }
        }
        if (!embed_url) throw ExtractorError("No embed URL found in webpage");
        std::string final_url = *embed_url;
        if (final_url.find("player.vimeo.com") != std::string::npos) {
            final_url = smuggle_url(final_url, Value::object({{"referer", Value("https://aeon.co/")}}));
        }
        return url_result(final_url);
    }
};

// ---- AGalegaIE ----

class AGalegaIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "AGalega"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?agalega\.gal/videos/(?P<id>\d+)-[\w-]+)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto content_data = call_api(ctx, "content/" + video_id + "/", video_id,
                                     "Downloading content data", false,
                                     {{"optional_fields", "image,is_premium,short_description,has_subtitle"}});
        auto resource_data = call_api(ctx, "content_resources/" + video_id + "/", video_id,
                                      "Downloading resource data", true,
                                      {{"optional_fields", "media_url"}});
        std::vector<Value> formats;
        Value subtitles = Value::object({});
        if (resource_data) {
            const Value* results = jget(*resource_data, "results");
            if (results && results->is_array()) {
                for (const auto& r : results->as_array()) {
                    auto murl = jstr(r, "media_url");
                    auto checked = murl ? url_or_none(*murl) : std::nullopt;
                    if (!checked) continue;
                    M3u8Opts o;
                    o.ext = std::string("mp4");
                    o.m3u8_id = std::string("hls");
                    auto pair = ctx.m3u8_formats_and_subtitles(*checked, video_id, o);
                    formats.insert(formats.end(), pair.first.begin(), pair.first.end());
                    subtitles = merge_subtitles({subtitles, pair.second});
                }
            }
        }
        Value info = Value::object({});
        info.set("id", Value(video_id));
        Value fmt_arr = Value::array({});
        for (auto& f : formats) fmt_arr.as_array().push_back(f);
        info.set("formats", fmt_arr);
        info.set("subtitles", subtitles);
        if (content_data) {
            info.set("title", jval_or_null(content_data->find("name")));
            info.set("description", str_or_null(dict_get_str(*content_data, {"description", "short_description"})));
            auto img = jstr(*content_data, "image");
            info.set("thumbnail", img ? str_or_null(url_or_none(*img)) : Value());
        } else {
            info.set("title", Value());
            info.set("description", Value());
            info.set("thumbnail", Value());
        }
        return info;
    }

private:
    static std::string& token() {
        static std::string tok;
        return tok;
    }
    static bool jwt_expired(const std::string& tok) {
        try {
            Value payload = jwt_decode_hs256(tok);
            auto exp = int_or_none(jval_or_null(payload.find("exp")));
            if (!exp) return true;
            return (*exp - static_cast<long long>(std::time(nullptr))) < 120;
        } catch (...) {
            return true;
        }
    }
    static void refresh_token(ExtractContext& ctx, const std::string& video_id) {
        std::string body =
            R"({"username": null, "password": null, "client": "crtvg", "checkExistsCookies": false})";
        auto resp = download_json(ctx.fetch, "https://www.agalega.gal/api/fetch-api/jwt/token",
                                  video_id, std::nullopt, true, body,
                                  {{"Content-Type", "application/json"}});
        if (!resp) throw ExtractorError("Unable to download access token");
        auto access = jstr(*resp, "access");
        if (!access) throw ExtractorError("Unable to extract access token");
        token() = *access;
    }
    static std::optional<Value> call_api(ExtractContext& ctx, const std::string& endpoint,
                                         const std::string& display_id, const std::string& note,
                                         bool fatal,
                                         const std::map<std::string, std::string>& query = {}) {
        if (token().empty() || jwt_expired(token())) refresh_token(ctx, display_id);
        return download_json(ctx.fetch,
                             "https://api-agalega.interactvty.com/api/2.0/contents/" + endpoint,
                             display_id, note, fatal, std::nullopt,
                             {{"Authorization", "jwtok " + token()}}, query);
    }
};

// ---- AlJazeeraIE ----

class AlJazeeraIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "AlJazeera"; }
    std::string valid_url() const override {
        return R"(https?://(?P<base>\w+\.aljazeera\.\w+)/(?P<type>programs?/[^/]+|(?:feature|video|new)s)?/\d{4}/\d{1,2}/\d{1,2}/(?P<id>[^/?&#]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto m = match_valid_url(url);
        std::string base = m.first.at("base");
        std::string type = m.first.count("type") ? m.first.at("type") : "";
        std::string display_id = m.first.at("id");
        std::string post_type;
        {
            std::string first = type.substr(0, type.find('/'));
            static const std::map<std::string, std::string> kMap = {
                {"features", "post"}, {"program", "episode"}, {"programs", "episode"},
                {"videos", "video"}, {"news", "news"},
            };
            auto it = kMap.find(first);
            if (it == kMap.end()) throw ExtractorError("Unknown AlJazeera post type: " + first);
            post_type = it->second;
        }
        std::string vars = Value::object({{"name", Value(display_id)},
                                          {"postType", Value(post_type)}}).dump();
        auto video_json = ctx.json("https://" + base + "/graphql", display_id, true, std::nullopt,
                                   {{"wp-site", base},
                                    {"operationName", "GetArticleVideo"},
                                    {"variables", vars}},
                                   {{"wp-site", base}});
        Value video = Value::object({});
        if (video_json) {
            const Value* data = jget(*video_json, "data");
            const Value* article = data ? jget(*data, "article") : nullptr;
            const Value* v = article ? jget(*article, "video") : nullptr;
            if (v && v->is_object()) video = *v;
        }
        auto video_id = jstr(video, "id");
        std::string account = jstr(video, "accountId").value_or("911432371001");
        std::string player_id = jstr(video, "playerId").value_or("csvTfAlKW");
        std::string embed = "default";
        if (!video_id) {
            auto webpage = ctx.webpage(url, display_id);
            SearchOpts o;
            o.fatal = false;
            o.warn = ctx.warn;
            o.default_value = Value::array({Value(), Value(), Value(), Value()});
            auto g = search_regex_groups(
                {R"(<iframe[^>]+src=["']https://players\.brightcove\.net/(?P<account>\d+)/(?P<player_id>[^_]+)_(?P<embed>[^/]+)/index\.html\?videoId=(?P<video_id>\d+))"},
                webpage, "brightcove video", {"account", "player_id", "embed", "video_id"}, o);
            if (g && g->is_array() && g->as_array().size() == 4) {
                const auto& arr = g->as_array();
                if (arr[3].is_string()) {
                    account = arr[0].is_string() ? arr[0].as_string() : account;
                    player_id = arr[1].is_string() ? arr[1].as_string() : player_id;
                    embed = arr[2].is_string() ? arr[2].as_string() : embed;
                    video_id = arr[3].as_string();
                }
            }
        }
        if (!video_id) {
            return url_result(url, std::string("Generic"), std::nullopt, std::nullopt, true);
        }
        std::string bc_url = "https://players.brightcove.net/" + account + "/" + player_id +
                             "_" + embed + "/index.html?videoId=" + *video_id;
        return url_result(bc_url, std::string("BrightcoveNew"), std::nullopt, std::nullopt, true);
    }
};

// ---- AllocineIE ----

class AllocineIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Allocine"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?allocine\.fr/(?:article|video|film)/(?:fichearticle_gen_carticle=|player_gen_cmedia=|fichefilm_gen_cfilm=|video-)(?P<id>[0-9]+)(?:\.html)?)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string display_id = match_id(url).value_or("");
        std::string video_id = display_id;
        auto webpage = ctx.webpage(url, display_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        std::string title;
        std::vector<Value> formats;
        std::optional<long long> duration, view_count, timestamp;
        static const std::vector<std::string> kQualities = {"ld", "md", "hd"};
        if (display_id.rfind("18", 0) == 0) {
            auto model = html_search_regex({R"RE(data-model="([^"]+)")RE"}, *webpage, "data model",
                                           nonfatal_opts(ctx));
            if (!model || !model->is_string()) throw ExtractorError("Unable to extract data model");
            auto model_data = parse_json_ie(model->as_string(), display_id);
            if (!model_data) throw ExtractorError("Unable to parse data model");
            const Value* videos = jget(*model_data, "videos");
            if (!videos || !videos->is_array() || videos->as_array().empty())
                throw ExtractorError("Unable to extract video");
            const Value& video = videos->as_array()[0];
            title = jstr(video, "title").value_or("");
            const Value* sources = jget(video, "sources");
            if (sources && sources->is_object()) {
                for (const auto& kv : sources->as_object()) {
                    if (!kv.second.is_string()) continue;
                    std::string video_url = kv.second.as_string();
                    std::string base = url_basename(video_url);
                    std::vector<std::string> parts;
                    size_t start = 0;
                    while (true) {
                        size_t us = base.find('_', start);
                        if (us == std::string::npos) {
                            parts.push_back(base.substr(start));
                            break;
                        }
                        parts.push_back(base.substr(start, us - start));
                        start = us + 1;
                    }
                    video_id = parts.empty() ? "" : parts[0];
                    std::string format_id = parts.size() > 1 ? parts[1] : "";
                    Value f = Value::object({});
                    f.set("format_id", Value(format_id));
                    f.set("quality", Value(static_cast<double>(qualities_quality(kQualities, format_id))));
                    f.set("url", Value(video_url));
                    formats.push_back(f);
                }
            }
            const Value* d = video.find("duration");
            duration = d ? int_or_none(*d) : std::nullopt;
            const Value* vc = video.find("view_count");
            view_count = vc ? int_or_none(*vc) : std::nullopt;
            const Value* added = jget(video, "added_at");
            if (added) {
                auto ds = jstr(*added, "date");
                if (ds) timestamp = unified_timestamp(*ds);
            }
        } else {
            auto media_data = ctx.json(
                "http://www.allocine.fr/ws/AcVisiondataV5.ashx?media=" + video_id, display_id);
            if (!media_data) throw ExtractorError("Unable to download video data");
            auto t = html_extract_title(*webpage);
            title = t ? remove_end(trim(*t), " - AlloCiné") : "";
            const Value* video = jget(*media_data, "video");
            if (video && video->is_object()) {
                for (const auto& kv : video->as_object()) {
                    if (kv.first.size() < 4 ||
                        kv.first.substr(kv.first.size() - 4) != "Path")
                        continue;
                    if (!kv.second.is_string()) continue;
                    std::string format_id = kv.first.substr(0, kv.first.size() - 4);
                    Value f = Value::object({});
                    f.set("format_id", Value(format_id));
                    f.set("quality", Value(static_cast<double>(qualities_quality(kQualities, format_id))));
                    f.set("url", Value(kv.second.as_string()));
                    formats.push_back(f);
                }
            }
        }
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("display_id", Value(display_id));
        info.set("title", Value(title));
        info.set("description", str_or_null(og_desc(ctx, *webpage)));
        info.set("thumbnail", str_or_null(og_thumb(ctx, *webpage)));
        info.set("duration", ll_or_null(duration));
        info.set("timestamp", ll_or_null(timestamp));
        info.set("view_count", ll_or_null(view_count));
        Value fmt_arr = Value::array({});
        for (auto& f : formats) fmt_arr.as_array().push_back(f);
        info.set("formats", fmt_arr);
        return info;
    }
};

// ---- AltCensoredIE / AltCensoredChannelIE ----

class AltCensoredIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "AltCensored"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?altcensored\.com/watch\?v=(?P<id>[\w-]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto cat_v = html_search_regex({R"(<a href="/category/\d+">([^<]+)</a>)"}, *webpage,
                                       "category", nonfatal_opts(ctx));
        std::optional<std::string> category;
        if (cat_v && cat_v->is_string()) category = clean_html(cat_v->as_string());
        auto vc_v = html_search_regex({R"(YouTube Views:(?:\s|&nbsp;)*([\d,]+))"}, *webpage,
                                      "view count", nonfatal_opts(ctx));
        std::optional<long long> view_count;
        if (vc_v && vc_v->is_string()) view_count = str_to_int(*vc_v);
        Value extra = Value::object({});
        extra.set("view_count", ll_or_null(view_count));
        if (category) {
            Value cats = Value::array({});
            cats.as_array().push_back(Value(*category));
            extra.set("categories", cats);
        } else {
            extra.set("categories", Value());
        }
        return url_result("https://archive.org/details/youtube-" + video_id,
                          std::string("ArchiveOrg"), std::nullopt, std::nullopt, true, extra);
    }
};

class AltCensoredChannelIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "AltCensoredChannel"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?altcensored\.com/channel/(?P<id>[\w-]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string channel_id = match_id(url).value_or("");
        auto webpage = ctx.webpage("https://altcensored.com/channel/" + channel_id, channel_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto title = html_search_meta({"altcen_title"}, *webpage, "title", nonfatal_opts(ctx));
        SearchOpts pc_opts = nonfatal_opts(ctx);
        pc_opts.default_value = Value("1");
        auto pc_v = html_search_regex(
            {R"RE(<a[^>]+href="/channel/[\w-]+/page/(\d+)">(?:\1)</a>)RE"}, *webpage, "page count",
            pc_opts);
        long long page_count = 1;
        if (pc_v) {
            auto n = int_or_none(*pc_v);
            if (n) page_count = *n;
        }
        std::vector<std::string> paths;
        std::set<std::string> seen;
        for (long long p = 1; p <= page_count; ++p) {
            auto page = ctx.webpage("https://altcensored.com/channel/" + channel_id + "/page/" +
                                        std::to_string(p),
                                    channel_id);
            if (!page) continue;
            for (const auto& m : findall_regex(R"RE(<a[^>]+href="(/watch\?v=[^"]+)")RE", *page)) {
                if (m.size() < 2) continue;
                if (seen.insert(m[1]).second) paths.push_back(m[1]);
            }
        }
        Value entries = Value::array({});
        for (const auto& path : paths) {
            auto full = urljoin("https://www.altcensored.com", path);
            if (!full) continue;
            entries.as_array().push_back(url_result(*full, std::string("AltCensored")));
        }
        return playlist_result(entries, channel_id, title);
    }
};

// ---- AluraIE / AluraCourseIE ----

class AluraIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Alura"; }
    std::string valid_url() const override {
        return R"(https?://(?:cursos\.)?alura\.com\.br/course/(?P<course>[^/]+)/task/(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto m = match_valid_url(url);
        std::string course = m.first.at("course");
        std::string video_id = m.first.at("id");
        std::string video_url = "https://cursos.alura.com.br/course/" + course + "/task/" +
                                video_id + "/video";
        auto video_dict = ctx.json(video_url, video_id);
        if (!video_dict || !video_dict->is_array() || video_dict->as_array().empty())
            return Value();
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto title_v = ctx.search_group(
            {R"(<span[^>]+class=(["\'])task-body-header-title-text\1[^>]*>(?P<title>[^<]+))"},
            *webpage, "title", "title");
        std::optional<std::string> title;
        if (title_v) title = clean_html(title_v);
        std::vector<Value> formats;
        for (const auto& video : video_dict->as_array()) {
            auto m3u8_url = jstr(video, "mp4");
            if (!m3u8_url) continue;
            M3u8Opts o;
            o.ext = std::string("mp4");
            o.entry_protocol = "m3u8_native";
            o.m3u8_id = std::string("hls");
            o.fatal = false;
            auto fmts = ctx.m3u8_formats(*m3u8_url, std::nullopt, o);
            for (auto& f : fmts) {
                const Value* h = f.find("height");
                if (!h || h->is_null()) {
                    auto furl = jstr(f, "url");
                    if (furl) {
                        auto res = ctx.search_group(
                            {R"(^[\w \W]*-(?P<res>\w*).mp4[\W \w]*)"}, *furl, "resolution",
                            "res", nonfatal_opts(ctx));
                        if (res) f.set("height", Value(*res == "hd" ? 720.0 : 480.0));
                    }
                }
                formats.push_back(f);
            }
        }
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("title", str_or_null(title));
        Value fmt_arr = Value::array({});
        for (auto& f : formats) fmt_arr.as_array().push_back(f);
        info.set("formats", fmt_arr);
        return info;
    }
};

class AluraCourseIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "AluraCourse"; }
    std::string valid_url() const override {
        return R"(https?://(?:cursos\.)?alura\.com\.br/course/(?P<id>[^/]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string course_path = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, course_path);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        SearchOpts title_opts;
        title_opts.warn = ctx.warn;
        title_opts.default_value = Value(course_path);
        auto course_title = ctx.search_group(
            {R"(<h1.*?>(.*?)<strong>(?P<course_title>.*?)</strong></h[0-9]>)"}, *webpage,
            "course title", "course_title", title_opts);
        Value entries = Value::array({});
        // PyRegex throws on lookarounds, so the lookbehind in Python's
        // findall is replaced by a class-before-href pattern.
        for (const auto& m : findall_regex(
                 R"RE(<a[^>]*class="[^"]*courseSectionList-section[^"]*"[^>]*href="([^"]*)")RE",
                 *webpage)) {
            if (m.size() < 2) continue;
            auto page_url = urljoin(url, m[1]);
            if (!page_url) continue;
            auto section = ctx.webpage(*page_url, course_path);
            if (!section) continue;
            auto chapter = ctx.search_group(
                {R"(<h3[^>]+class=(["\'])task-menu-section-title-text\1[^>]*>(?P<chapter>[^<]+))"},
                *section, "chapter", "chapter");
            auto chapter_number_v = ctx.search_group(
                {R"(<span[^>]+class=(["\'])task-menu-section-title-number[^>]*>(.*?)<strong>(?P<chapter_number>[^<]+)</strong>)"},
                *section, "chapter number", "chapter_number");
            std::optional<long long> chapter_number;
            if (chapter_number_v) chapter_number = int_or_none(Value(*chapter_number_v));
            for (const auto& vm : findall_regex(
                     R"RE(<a[^>]*class="[^"]*task-menu-nav-item-link-VIDEO[^"]*"[^>]*href="([^"]*)")RE",
                     *section)) {
                if (vm.size() < 2) continue;
                auto video_url = urljoin(url, vm[1]);
                if (!video_url) continue;
                Value entry = Value::object({});
                entry.set("_type", Value("url_transparent"));
                entry.set("id", str_or_null(match_id(*video_url)));
                entry.set("url", Value(*video_url));
                entry.set("ie_key", Value("AluraCourse"));
                entry.set("chapter", str_or_null(chapter));
                entry.set("chapter_number", ll_or_null(chapter_number));
                entries.as_array().push_back(entry);
            }
        }
        return playlist_result(entries, course_path, course_title);
    }
};

// ---- AmadeusTVIE ----

class AmadeusTVIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "AmadeusTV"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?amadeus\.tv/library/(?P<id>[\da-f]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string display_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, display_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        Value nuxt = search_nuxt_raw(*webpage, display_id, true, ctx.warn);
        nuxt = traverse_obj(nuxt, {TravPath{TravKey::str_key("fetch"), TravKey::str_key("0")}});
        const Value* item = jget(nuxt, "item");
        auto video_id = item ? jstr(*item, "video") : std::nullopt;
        if (!video_id) throw ExtractorError("Unable to extract actual video ID");
        auto video_data = ctx.json("http://playvideo.qcloud.com/getplayinfo/v2/1253584441/" +
                                       *video_id,
                                   *video_id, true, std::nullopt, {},
                                   {{"Referer", "http://www.amadeus.tv/"}});
        if (!video_data) throw ExtractorError("Unable to download video data");
        // traverse_obj(video_data, ('videoInfo', ('sourceVideo',
        // ('transcodeList', ...)), {dict})): the tuple is a branch of
        // alternatives, so a sourceVideo dict (no 'url') is returned as-is
        // and skipped below — formats end up empty, like Python.
        TravKey::SetItem dict_only;
        dict_only.is_type = true;
        dict_only.type_name = "dict";
        Value videos = traverse_obj(*video_data,
                                    {TravPath{TravKey::str_key("videoInfo"),
                                              TravKey::branch({{TravKey::str_key("sourceVideo")},
                                                               {TravKey::str_key("transcodeList"),
                                                                TravKey::ellipsis()}}),
                                              TravKey::set_key({dict_only})}});
        std::vector<Value> formats;
        if (videos.is_array()) {
            for (const auto& video : videos.as_array()) {
                auto vurl = jstr(video, "url");
                auto checked = vurl ? url_or_none(*vurl) : std::nullopt;
                if (!checked) continue;
                Value f = Value::object({});
                f.set("url", Value(*checked));
                auto definition = video.find("definition");
                std::string def_str = definition ? value_to_py_str(definition).value_or("0") : "0";
                f.set("format_id", Value("http-" + def_str));
                const Value* w = video.find("width");
                f.set("width", w ? ll_or_null(int_or_none(*w)) : Value());
                const Value* h = video.find("height");
                f.set("height", h ? ll_or_null(int_or_none(*h)) : Value());
                const Value* fs = video.find("totalSize");
                if (!fs) fs = video.find("size");
                f.set("filesize", fs ? ll_or_null(int_or_none(*fs)) : Value());
                const Value* vsl = video.find("videoStreamList");
                std::optional<std::string> vcodec;
                std::optional<double> fps;
                if (vsl && vsl->is_array() && !vsl->as_array().empty()) {
                    vcodec = jstr(vsl->as_array()[0], "codec");
                    const Value* fp = vsl->as_array()[0].find("fps");
                    fps = fp ? float_or_none(*fp) : std::nullopt;
                }
                const Value* asl = video.find("audioStreamList");
                std::optional<std::string> acodec;
                if (asl && asl->is_array() && !asl->as_array().empty()) {
                    acodec = jstr(asl->as_array()[0], "codec");
                }
                f.set("vcodec", str_or_null(vcodec));
                f.set("acodec", str_or_null(acodec));
                f.set("fps", num_or_null(fps));
                f.set("http_headers",
                      Value::object({{"Referer", Value("http://www.amadeus.tv/")}}));
                formats.push_back(f);
            }
        }
        Value info = Value::object({});
        info.set("id", Value(*video_id));
        info.set("display_id", Value(display_id));
        Value fmt_arr = Value::array({});
        for (auto& f : formats) fmt_arr.as_array().push_back(f);
        info.set("formats", fmt_arr);
        // videoInfo-derived fields (overridden by the Nuxt item below).
        const Value* vi = jget(*video_data, "videoInfo");
        if (vi) {
            const Value* bi = jget(*vi, "basicInfo");
            if (bi) info.set("title", jval_or_null(bi->find("name")));
            const Value* ci = jget(*vi, "coverInfo");
            if (ci) {
                auto cu = jstr(*ci, "coverUrl");
                info.set("thumbnail", cu ? str_or_null(url_or_none(*cu)) : Value());
            }
            const Value* sv = jget(*vi, "sourceVideo");
            if (sv) {
                const Value* dur = sv->find("floatDuration");
                if (!dur) dur = sv->find("duration");
                info.set("duration", dur ? num_or_null(float_or_none(*dur)) : Value());
            }
        }
        if (item) {
            for (const char* k : {"title", "title_en", "title_cn"}) {
                auto s = jstr(*item, k);
                if (s) {
                    info.set("title", Value(*s));
                    break;
                }
            }
            for (const char* k : {"description", "description_en", "description_cn"}) {
                auto s = jstr(*item, k);
                if (s) {
                    info.set("description", Value(*s));
                    break;
                }
            }
            auto date = jstr(*item, "date");
            if (date) info.set("timestamp", ll_or_null(parse_iso8601(*date)));
            const Value* view = item->find("view");
            info.set("view_count", view ? ll_or_null(int_or_none(*view)) : Value());
        }
        return info;
    }
};

// ---- AmaraIE ----

class AmaraIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Amara"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?amara\.org/(?:en/)?videos/(?P<id>[a-zA-Z0-9]+)/)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto meta = ctx.json("https://amara.org/api/videos/" + video_id + "/", video_id, true,
                             std::nullopt, {{"format", "json"}});
        if (!meta) throw ExtractorError("Unable to download video metadata");
        std::string title = jstr(*meta, "title").value_or("");
        if (title.empty()) throw ExtractorError("Unable to extract title");
        const Value* all_urls = jget(*meta, "all_urls");
        if (!all_urls || !all_urls->is_array() || all_urls->as_array().empty() ||
            !all_urls->as_array()[0].is_string())
            throw ExtractorError("Unable to extract video URL");
        std::string video_url = all_urls->as_array()[0].as_string();
        Value subtitles = Value::object({});
        const Value* languages = jget(*meta, "languages");
        if (languages && languages->is_array()) {
            for (const auto& language : languages->as_array()) {
                auto uri = jstr(language, "subtitles_uri");
                const Value* pub = language.find("published");
                bool published = pub && pub->is_bool() && pub->as_bool();
                if (!uri || !published) continue;
                std::string code = jstr(language, "code").value_or("en");
                for (const char* fmt : {"json", "srt", "vtt"}) {
                    Value entry = Value::object({});
                    entry.set("ext", Value(fmt));
                    entry.set("url", Value(update_url_query(*uri, {{"format", {fmt}}})));
                    Value arr = Value::array({});
                    const Value* cur = subtitles.find(code);
                    if (cur && cur->is_array()) arr = *cur;
                    arr.as_array().push_back(entry);
                    subtitles.set(code, arr);
                }
            }
        }
        Value extra = Value::object({});
        extra.set("title", Value(title));
        extra.set("description", jval_or_null(meta->find("description")));
        extra.set("thumbnail", jval_or_null(meta->find("thumbnail")));
        const Value* dur = meta->find("duration");
        extra.set("duration", dur ? ll_or_null(int_or_none(*dur)) : Value());
        auto created = jstr(*meta, "created");
        extra.set("timestamp", created ? ll_or_null(parse_iso8601(*created)) : Value());
        extra.set("subtitles", subtitles);
        if (video_url.find("youtube.com") != std::string::npos ||
            video_url.find("youtu.be") != std::string::npos) {
            return url_result(video_url, std::string("Youtube"), video_id, std::nullopt, true,
                              extra);
        }
        if (video_url.find("vimeo.com") != std::string::npos) {
            return url_result(video_url, std::string("Vimeo"), video_id, std::nullopt, true,
                              extra);
        }
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("url", Value(video_url));
        for (const auto& kv : extra.as_object()) info.set(kv.first, kv.second);
        return info;
    }
};

// ---- AolIE ----

class AolIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Aol"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?aol\.com/(?:[^/]+/)*(?P<id>[0-9]+|[0-9a-z]{8}-[0-9a-z]{4}-[0-9a-z]{4}-[0-9a-z]{4}-[0-9a-z]{12}))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        // Dash IDs need YahooIE._extract_yahoo_video, which is not ported.
        if (video_id.find('-') != std::string::npos)
            throw ExtractorError("Yahoo video extraction is not ported");
        auto resp = ctx.json("https://feedapi.b2c.on.aol.com/v1.0/app/videos/aolon/" + video_id +
                                 "/details",
                             video_id);
        if (!resp) throw ExtractorError("Unable to download video data");
        const Value* response = jget(*resp, "response");
        if (!response) throw ExtractorError("Unable to extract response");
        std::string status = jstr(*response, "statusText").value_or("");
        if (status != "Ok") throw ExtractorError("Aol said: " + status, true);
        const Value* video_data = jget(*response, "data");
        if (!video_data) throw ExtractorError("Unable to extract video data");
        std::vector<Value> formats;
        auto m3u8_url = jstr(*video_data, "videoMasterPlaylist");
        auto checked_m3u8 = m3u8_url ? url_or_none(*m3u8_url) : std::nullopt;
        if (checked_m3u8) {
            M3u8Opts o;
            o.ext = std::string("mp4");
            o.m3u8_id = std::string("hls");
            o.fatal = false;
            auto fs = ctx.m3u8_formats(*checked_m3u8, video_id, o);
            formats.insert(formats.end(), fs.begin(), fs.end());
        }
        const Value* renditions = jget(*video_data, "renditions");
        if (renditions && renditions->is_array()) {
            for (const auto& rendition : renditions->as_array()) {
                auto rurl = jstr(rendition, "url");
                auto checked = rurl ? url_or_none(*rurl) : std::nullopt;
                if (!checked) continue;
                std::string fmt = jstr(rendition, "format").value_or("");
                if (fmt == "m3u8") {
                    M3u8Opts o;
                    o.ext = std::string("mp4");
                    o.m3u8_id = std::string("hls");
                    o.fatal = false;
                    auto fs = ctx.m3u8_formats(*checked, video_id, o);
                    formats.insert(formats.end(), fs.begin(), fs.end());
                    continue;
                }
                Value f = Value::object({});
                f.set("url", Value(*checked));
                f.set("format_id", jval_or_null(rendition.find("quality")));
                bool got_res = false;
                for (const auto& m : findall_regex(R"((\d+)x(\d+))", *checked)) {
                    if (m.size() < 3) continue;
                    auto w = int_or_none(Value(m[1]));
                    auto h = int_or_none(Value(m[2]));
                    if (w) f.set("width", Value(static_cast<double>(*w)));
                    if (h) f.set("height", Value(static_cast<double>(*h)));
                    got_res = true;
                    break;
                }
                if (!got_res) {
                    auto qs = parse_qs(*checked);
                    const auto* w = qs.get("w");
                    const auto* h = qs.get("h");
                    if (w && !w->empty()) {
                        auto wi = int_or_none(Value((*w)[0]));
                        if (wi) f.set("width", Value(static_cast<double>(*wi)));
                    }
                    if (h && !h->empty()) {
                        auto hi = int_or_none(Value((*h)[0]));
                        if (hi) f.set("height", Value(static_cast<double>(*hi)));
                    }
                }
                formats.push_back(f);
            }
        }
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("title", jval_or_null(video_data->find("title")));
        const Value* dur = video_data->find("duration");
        info.set("duration", dur ? ll_or_null(int_or_none(*dur)) : Value());
        const Value* ts = video_data->find("publishDate");
        info.set("timestamp", ts ? ll_or_null(int_or_none(*ts)) : Value());
        const Value* vc = video_data->find("views");
        info.set("view_count", vc ? ll_or_null(int_or_none(*vc)) : Value());
        info.set("description", jval_or_null(video_data->find("description")));
        info.set("uploader", jval_or_null(video_data->find("videoOwner")));
        Value fmt_arr = Value::array({});
        for (auto& f : formats) fmt_arr.as_array().push_back(f);
        info.set("formats", fmt_arr);
        return info;
    }
};

// ---- APAIE ----

class APAIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "APA"; }
    std::string valid_url() const override {
        return R"((?P<base_url>https?://[^/]+\.apa\.at)/embed/(?P<id>[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto m = match_valid_url(url);
        std::string base_url = m.first.at("base_url");
        std::string video_id = m.first.at("id");
        auto webpage = ctx.webpage(base_url + "/player/" + video_id, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto jw_id = ctx.search_group(
            {R"(media[iI]d\s*:\s*["\'](?P<id>[a-zA-Z0-9]{8}))"}, *webpage, "jwplatform id",
            "id", nonfatal_opts(ctx));
        if (jw_id) {
            return url_result("jwplatform:" + *jw_id, std::string("JWPlatform"), video_id);
        }
        auto extract = [&](const std::string& field) -> std::optional<std::string> {
            return ctx.search_group(
                {std::string(R"(\b)") + field + R"(["']\s*:\s*["'](?P<value>[^"']+)["'])"},
                *webpage, field, "value", nonfatal_opts(ctx));
        };
        std::string title = extract("title").value_or(video_id);
        std::vector<Value> formats;
        for (const char* format_id : {"hls", "progressive"}) {
            auto src = extract(format_id);
            auto source_url = src ? url_or_none(*src) : std::nullopt;
            if (!source_url) continue;
            auto ext = determine_ext(*source_url, std::nullopt);
            if (ext && *ext == "m3u8") {
                M3u8Opts o;
                o.ext = std::string("mp4");
                o.entry_protocol = "m3u8_native";
                o.m3u8_id = std::string("hls");
                o.fatal = false;
                auto fs = ctx.m3u8_formats(*source_url, video_id, o);
                formats.insert(formats.end(), fs.begin(), fs.end());
            } else {
                auto h = ctx.search_group({R"((?P<height>\d+)\.mp4)"}, *source_url, "height",
                                          "height", nonfatal_opts(ctx));
                Value f = Value::object({});
                f.set("url", Value(*source_url));
                f.set("format_id", Value(format_id));
                f.set("height", h ? ll_or_null(int_or_none(Value(*h))) : Value());
                formats.push_back(f);
            }
        }
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("title", Value(title));
        info.set("description", str_or_null(extract("description")));
        info.set("thumbnail", str_or_null(extract("poster")));
        Value fmt_arr = Value::array({});
        for (auto& f : formats) fmt_arr.as_array().push_back(f);
        info.set("formats", fmt_arr);
        return info;
    }
};

// ---- AparatIE ----

class AparatIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Aparat"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?aparat\.com/v/(?P<id>[\w-]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id, false);
        std::string page = webpage.value_or("");
        Value options = parse_options(ctx, page, video_id);
        if (!options.is_object() || options.as_object().empty()) {
            auto webpage2 = ctx.webpage(
                "http://www.aparat.com/video/video/embed/vt/frame/showvideo/yes/videohash/" +
                    video_id,
                video_id);
            if (webpage2) {
                page = *webpage2;
                options = parse_options(ctx, page, video_id);
            }
        }
        std::vector<Value> formats;
        const Value* multi = jget(options, "multiSRC");
        if (multi && multi->is_array()) {
            for (const auto& sources : multi->as_array()) {
                if (!sources.is_array()) continue;
                for (const auto& item : sources.as_array()) {
                    if (!item.is_object()) continue;
                    auto file_url = jstr(item, "src");
                    auto checked = file_url ? url_or_none(*file_url) : std::nullopt;
                    if (!checked) continue;
                    std::string item_type = jstr(item, "type").value_or("");
                    if (item_type == "application/vnd.apple.mpegurl") {
                        M3u8Opts o;
                        o.ext = std::string("mp4");
                        o.entry_protocol = "m3u8_native";
                        o.m3u8_id = std::string("hls");
                        o.fatal = false;
                        auto fs = ctx.m3u8_formats(*checked, video_id, o);
                        formats.insert(formats.end(), fs.begin(), fs.end());
                        continue;
                    }
                    auto ext = mimetype2ext(item_type);
                    auto label = jstr(item, "label");
                    std::optional<long long> height;
                    if (label) {
                        auto h = ctx.search_group({R"((?P<height>\d+)[pP])"}, *label, "height",
                                                  "height", nonfatal_opts(ctx));
                        if (h) height = int_or_none(Value(*h));
                    }
                    Value f = Value::object({});
                    f.set("url", Value(*checked));
                    f.set("ext", str_or_null(ext));
                    std::string fid = "http-" + (label ? *label : ext.value_or(""));
                    f.set("format_id", Value(fid));
                    f.set("height", ll_or_null(height));
                    formats.push_back(f);
                }
            }
        }
        Value info = search_json_ld(page, video_id, false);
        if (!info.find("title") || info.find("title")->is_null()) {
            auto el = get_element_by_id("videoTitle", page);
            if (!el) {
                el = html_search_meta({"og:title", "twitter:title", "DC.Title", "title"}, page);
            }
            if (el) info.set("title", Value(*el));
        }
        Value overrides = Value::object({});
        overrides.set("id", Value(video_id));
        auto poster = jstr(options, "poster");
        overrides.set("thumbnail", poster ? str_or_null(url_or_none(*poster)) : Value());
        const Value* dur = options.find("duration");
        overrides.set("duration", dur ? ll_or_null(int_or_none(*dur)) : Value());
        Value fmt_arr = Value::array({});
        for (auto& f : formats) fmt_arr.as_array().push_back(f);
        overrides.set("formats", fmt_arr);
        return merge_first(info, overrides);
    }

private:
    static Value parse_options(ExtractContext& ctx, const std::string& page,
                               const std::string& video_id) {
        auto v = ctx.search({R"(options\s*=\s*({.+?})\s*;)"}, page, "options",
                            nonfatal_opts(ctx));
        if (!v || !v->is_string()) return Value::object({});
        auto p = parse_json_ie(v->as_string(), video_id, nullptr, false);
        return p ? *p : Value::object({});
    }
};

// ---- Apple shared token (AppleConnectIE / ApplePodcastsIE) ----

// Python: jwt_encode({}, '', headers={'typ':'JWT','alg':'ES256','kid':kid})
// .split('.')[0]. C++ jwt_encode only supports HS256, so the header is
// built literally (Python json.dumps separators) and base64url-encoded.
std::string b64url_encode_str(const std::string& s) {
    static const char* kAlphabet =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string out;
    for (size_t i = 0; i < s.size(); i += 3) {
        unsigned char b0 = static_cast<unsigned char>(s[i]);
        unsigned char b1 = i + 1 < s.size() ? static_cast<unsigned char>(s[i + 1]) : 0;
        unsigned char b2 = i + 2 < s.size() ? static_cast<unsigned char>(s[i + 2]) : 0;
        out += kAlphabet[b0 >> 2];
        out += kAlphabet[((b0 & 0x3) << 4) | (b1 >> 4)];
        if (i + 1 < s.size()) out += kAlphabet[((b1 & 0xf) << 2) | (b2 >> 6)];
        if (i + 2 < s.size()) out += kAlphabet[b2 & 0x3f];
    }
    return out;
}
bool apple_token_expired(const std::string& token) {
    try {
        Value payload = jwt_decode_hs256(token);
        auto exp = int_or_none(jval_or_null(payload.find("exp")));
        if (!exp) return true;
        return (*exp - static_cast<long long>(std::time(nullptr))) < 120;
    } catch (...) {
        return true;
    }
}
std::string apple_get_token(ExtractContext& ctx, const std::string& base_url,
                            const std::string& kid, const std::string& webpage,
                            const std::string& video_id) {
    static std::map<std::string, std::string> cache;
    auto it = cache.find(base_url);
    if (it != cache.end() && !apple_token_expired(it->second)) return it->second;
    auto js_path = ctx.search_group(
        {R"RE(<script [^>]*\bsrc="(?P<js_path>/assets/index~[0-9a-f]+\.js)">)RE"}, webpage,
        "JS asset path", "js_path");
    if (!js_path) throw ExtractorError("Unable to extract JS asset path");
    auto js_url = urljoin(base_url, *js_path);
    if (!js_url) throw ExtractorError("Unable to build JS asset URL");
    auto js_code = ctx.webpage(*js_url, video_id);
    if (!js_code) throw ExtractorError("Unable to download JS asset");
    std::string header_json =
        "{\"typ\": \"JWT\", \"alg\": \"ES256\", \"kid\": \"" + kid + "\"}";
    std::string header = b64url_encode_str(header_json);
    auto token = ctx.search_group(
        {std::string(R"(["'](?P<jwt>)") + header + R"((?:\.[\w-]+){2})["'])"}, *js_code,
        "JSON Web Token", "jwt");
    if (!token) throw ExtractorError("Unable to extract JSON Web Token");
    if (apple_token_expired(*token))
        throw ExtractorError("The fetched token is already expired");
    cache[base_url] = *token;
    return *token;
}

class AppleConnectIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "AppleConnect"; }
    std::string valid_url() const override {
        return R"(https?://music\.apple\.com/(?P<country>[a-z]{2})/post/(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        std::string token = apple_get_token(ctx, "https://music.apple.com", "WebPlayKid",
                                            *webpage, video_id);
        auto videos = ctx.json("https://amp-api.music.apple.com/v1/catalog/us/uploaded-videos",
                               video_id, true, std::nullopt, {{"ids", video_id}, {"l", "en-US"}},
                               {{"Authorization", "Bearer " + token},
                                {"Origin", "https://music.apple.com"}});
        if (!videos) throw ExtractorError("Unable to download video data");
        const Value* data = jget(*videos, "data");
        const Value* attributes = nullptr;
        if (data && data->is_array() && !data->as_array().empty())
            attributes = jget(data->as_array()[0], "attributes");
        if (!attributes) throw ExtractorError("Unable to extract video attributes");
        static const std::vector<std::string> kQualities = {
            "provisionalUploadVideo", "sdVideo", "sdVideoWithPlusAudio",
            "sd480pVideo", "720pHdVideo", "1080pHdVideo",
        };
        static const std::map<std::string, long long> kHeights = {
            {"sdVideo", 480}, {"sdVideoWithPlusAudio", 480}, {"sd480pVideo", 480},
            {"720pHdVideo", 720}, {"1080pHdVideo", 1080},
        };
        std::vector<Value> formats;
        const Value* asset_tokens = jget(*attributes, "assetTokens");
        for (const auto& format_id : kQualities) {
            auto src = asset_tokens ? jstr(*asset_tokens, format_id) : std::nullopt;
            if (!src) continue;
            auto checked = url_or_none(*src);
            if (!checked) continue;
            Value f = Value::object({});
            f.set("ext", Value("m4v"));
            f.set("format_id", Value(format_id));
            auto hit = kHeights.find(format_id);
            f.set("height", hit != kHeights.end() ? Value(static_cast<double>(hit->second))
                                                   : Value());
            f.set("quality",
                  Value(static_cast<double>(qualities_quality(kQualities, format_id))));
            f.set("url", Value(*checked));
            auto res = parse_resolution(strip_query(*checked), true);
            auto wit = res.find("width");
            if (wit != res.end()) f.set("width", Value(static_cast<double>(wit->second)));
            auto hit2 = res.find("height");
            if (hit2 != res.end()) f.set("height", Value(static_cast<double>(hit2->second)));
            formats.push_back(f);
        }
        Value info = Value::object({});
        info.set("id", Value(video_id));
        Value fmt_arr = Value::array({});
        for (auto& f : formats) fmt_arr.as_array().push_back(f);
        info.set("formats", fmt_arr);
        auto thumb = html_search_meta({"og:image", "og:image:secure_url", "twitter:image"},
                                      *webpage);
        info.set("thumbnail", str_or_null(thumb));
        info.set("title", jval_or_null(attributes->find("name")));
        const Value* dur = attributes->find("durationInMilliseconds");
        info.set("duration", dur ? num_or_null(float_or_none(*dur, 1000)) : Value());
        auto up_date = jstr(*attributes, "uploadDate");
        info.set("upload_date", up_date ? str_or_null(unified_strdate(*up_date)) : Value());
        auto uploader = jstr(*attributes, "artistName");
        if (!uploader) uploader = jstr(*attributes, "uploadingArtistName");
        info.set("uploader", str_or_null(uploader));
        auto post_url = jstr(*attributes, "postUrl");
        info.set("webpage_url", post_url ? str_or_null(url_or_none(*post_url)) : Value());
        return info;
    }
};

// ---- ApplePodcastsIE ----

class ApplePodcastsIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "ApplePodcasts"; }
    std::string valid_url() const override {
        return R"(https?://podcasts\.apple\.com/(?P<country>[^/?#]+/)?podcast(?:/[^/?#]+){1,2}/?\?(?:[^#]+&)?i=(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto m = match_valid_url(url);
        std::string episode_id = m.first.at("id");
        std::string country = m.first.count("country") ? m.first.at("country") : "";
        auto webpage = ctx.webpage(url, episode_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto info = extract_from_webpage(ctx, *webpage, episode_id);
        if (info) return *info;
        return extract_from_api(ctx, *webpage, episode_id, country);
    }

private:
    static std::optional<Value> extract_from_webpage(ExtractContext& ctx,
                                                     const std::string& webpage,
                                                     const std::string& episode_id) {
        Value server_data = search_json(
            R"(<script [^>]*\bid=["']serialized-server-data["'][^>]*>)", webpage, "server data",
            episode_id, "", R"({(?s:.+)})", false, Value(), nullptr, ctx.warn);
        if (server_data.is_null()) return std::nullopt;
        const Value* model = nullptr;
        const Value* d0 = nullptr;
        {
            const Value* data = jget(server_data, "data");
            if (data && data->is_array() && !data->as_array().empty())
                d0 = jget(data->as_array()[0], "data");
            const Value* items = d0 ? jget(*d0, "headerButtonItems") : nullptr;
            if (items && items->is_array()) {
                for (const auto& item : items->as_array()) {
                    auto kind = jstr(item, "$kind");
                    auto mtype = jstr(item, "modelType");
                    if (kind && *kind == "share" && mtype && *mtype == "EpisodeLockup") {
                        const Value* mo = jget(item, "model");
                        if (mo && mo->is_object()) model = mo;
                        break;
                    }
                }
            }
        }
        if (!model) return std::nullopt;
        std::optional<std::string> stream_url;
        const Value* pa = jget(*model, "playAction");
        const Value* eo = pa ? jget(*pa, "episodeOffer") : nullptr;
        if (eo) {
            auto su = jstr(*eo, "streamUrl");
            if (su) stream_url = clean_podcast_url(*su);
        }
        Value info = Value::object({});
        info.set("id", Value(episode_id));
        info.set("title", jval_or_null(model->find("title")));
        auto summary = jstr(*model, "summary");
        std::optional<std::string> desc;
        if (summary) desc = clean_html(summary);
        info.set("description", str_or_null(desc));
        info.set("url", str_or_null(stream_url));
        auto rel = jstr(*model, "releaseDate");
        info.set("timestamp", rel ? ll_or_null(parse_iso8601(*rel)) : Value());
        const Value* dur = model->find("duration");
        info.set("duration", dur ? ll_or_null(int_or_none(*dur)) : Value());
        info.set("episode", jval_or_null(model->find("title")));
        const Value* epn = model->find("episodeNumber");
        info.set("episode_number", epn ? ll_or_null(int_or_none(*epn)) : Value());
        info.set("series", jval_or_null(model->find("showTitle")));
        info.set("thumbnail", str_or_null(og_search_thumbnail(webpage, nonfatal_opts(ctx))));
        info.set("vcodec", Value("none"));
        return info;
    }
    static Value extract_from_api(ExtractContext& ctx, const std::string& webpage,
                                  const std::string& episode_id, const std::string& country_code) {
        std::string token = apple_get_token(ctx, "https://podcasts.apple.com", "C4J7GBP74H",
                                            webpage, episode_id);
        std::string country = country_code.empty() ? "us" : country_code;
        auto data = ctx.json("https://amp-api.podcasts.apple.com/v1/catalog/" + country +
                                 "/podcast-episodes/" + episode_id,
                             episode_id, true, std::nullopt,
                             {{"extend", "fullDescription"}, {"include", "podcast"}, {"l", "en-US"}},
                             {{"Authorization", "Bearer " + token},
                              {"Origin", "https://podcasts.apple.com"}});
        if (!data) throw ExtractorError("Unable to download episode data");
        const Value* data_arr = jget(*data, "data");
        if (!data_arr || !data_arr->is_array() || data_arr->as_array().empty())
            throw ExtractorError("Unable to extract episode data");
        const Value& ep = data_arr->as_array()[0];
        const Value* attributes = jget(ep, "attributes");
        if (!attributes) throw ExtractorError("Unable to extract episode attributes");
        std::optional<std::string> thumb;
        const Value* artwork = jget(*attributes, "artwork");
        if (artwork) {
            auto turl = jstr(*artwork, "url");
            auto checked = turl ? url_or_none(*turl) : std::nullopt;
            if (checked) {
                std::map<std::string, std::string> fields = {{"f", "jpg"}};
                auto w = int_or_none(jval_or_null(artwork->find("width")));
                auto h = int_or_none(jval_or_null(artwork->find("height")));
                if (w) fields["w"] = std::to_string(*w);
                if (h) fields["h"] = std::to_string(*h);
                thumb = format_template(*checked, fields);
            }
        }
        std::optional<std::string> stream_url;
        auto asset = jstr(*attributes, "assetUrl");
        if (asset) {
            std::string u = clean_podcast_url(*asset);
            if (u.rfind("http://", 0) == 0) u = "https://" + u.substr(7);
            stream_url = u;
        }
        std::optional<std::string> series;
        const Value* rels = jget(ep, "relationships");
        const Value* podcast = rels ? jget(*rels, "podcast") : nullptr;
        const Value* pdata = podcast ? jget(*podcast, "data") : nullptr;
        if (pdata && pdata->is_array() && !pdata->as_array().empty()) {
            const Value* pattrs = jget(pdata->as_array()[0], "attributes");
            if (pattrs) series = jstr(*pattrs, "name");
        }
        Value info = Value::object({});
        info.set("id", Value(episode_id));
        info.set("title", jval_or_null(attributes->find("name")));
        auto full_desc = jstr(*attributes, "fullDescription");
        std::optional<std::string> desc;
        if (full_desc) desc = clean_html(full_desc);
        info.set("description", str_or_null(desc));
        info.set("url", str_or_null(stream_url));
        auto rel = jstr(*attributes, "releaseDateTime");
        info.set("timestamp", rel ? ll_or_null(parse_iso8601(*rel)) : Value());
        const Value* dur = attributes->find("durationInMilliseconds");
        info.set("duration", dur ? ll_or_null(int_or_none(*dur, 1000)) : Value());
        info.set("episode", jval_or_null(attributes->find("name")));
        const Value* epn = attributes->find("episodeNumber");
        info.set("episode_number", epn ? ll_or_null(int_or_none(*epn)) : Value());
        info.set("series", str_or_null(series));
        info.set("thumbnail", str_or_null(thumb));
        info.set("vcodec", Value("none"));
        return info;
    }
};

// ---- ArcPublishingIE ----

class ArcPublishingIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "ArcPublishing"; }
    std::string valid_url() const override {
        return R"(arcpublishing:(?P<org>[a-z]+):(?P<id>[0-9a-f]{8}-(?:[0-9a-f]{4}-){3}[0-9a-f]{12}))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto m = match_valid_url(url);
        std::string org = m.first.at("org");
        std::string video_id = m.first.at("id");
        std::string tmpl;
        static const std::set<std::string> kConfigProd = {"cmg", "prisa"};
        static const std::set<std::string> kVideoApiCdn = {
            "adn", "afnews", "afp", "almundo", "amny", "anchorage", "ansa", "ap", "apm",
            "arkansasonline", "azcentral", "baltimoresun", "baltsun", "barcelona", "bbc",
            "bg", "bna", "bostonglobe", "bradenton", "buenosaires", "cbslocal", "chicago",
            "chicagotribune", "cleveland", "cnet", "coloradosun", "courant", "courier",
            "cr", "ctvnews", "dallasnews", "denverpost", "desmoinesregister", "deseret",
            "detroitnews", "dispatch", "diariolasamericas", "elcomercio", "elcomerciope",
            "eldiario", "eldia", "elfinanciero", "elheraldo", "elpais", "eltiempo",
            "eluniversal", "eluniverso", "elnuevodia", "elnuevoherald", "elobservador",
            "elpaiscali", "elperiodico", "eonline", "espn", "expressnews", "fastcompany",
            "faz", "fox", "freep", "ft", "g1", "gazette", "gazettenet", "globalnews",
            "globeandmail", "gq", "guardian", "haaretz", "heraldsun", "heraldtribune",
            "hindustantimes", "huffpost", "huffpostuk", "indianexpress", "indystar",
            "infobae", "inquirer", "insider", "jacksonville", "jsonline", "kcstar",
            "ketv", "khou", "ksat", "ktvu", "larepublica", "latimes", "lavanguardia",
            "lefigaro", "lemonde", "leparisien", "lesechos", "lexpress", "mercurynews",
            "miamiherald", "mirror", "mrt", "msn", "mcall", "nbc", "nola", "nj",
            "njadvancemedia", "npr", "nytimes", "nypost", "ocregister", "oklahoman",
            "omaha", "oregonlive", "orlandosentinel", "palmbeachpost", "philadelphia",
            "philly", "postandcourier", "postgazette", "presstelegram", "providencejournal",
            "publico", "pulzo", "q13fox", "radioformula", "recordonline", "recordnet",
            "reuters", "rns", "sacbee", "sandiegouniontribune", "sfgate", "sfl",
            "sgvtribune", "sjm", "sltrib", "smh", "stltoday", "sun-sentinel", "suntimes",
            "tallahassee", "telegram", "telegraph", "tennessean", "theatlantic",
            "thedenverchannel", "thehill", "thehindu", "thestar", "time", "timesofindia",
            "tribune", "tribuneindia", "usatoday", "vanityfair", "vox", "wapo",
            "washingtonpost", "washingtontimes", "wftv", "wjz", "wkrn", "wltx", "wsj",
            "wsoc", "wtop", "wusa9", "wwlp", "yahoo", "zocalo",
        };
        if (kConfigProd.count(org)) {
            tmpl = "%s-config-prod.api.cdn.arcpublishing.com/video";
        } else if (kVideoApiCdn.count(org)) {
            tmpl = "video-api-cdn.%s.arcpublishing.com/api";
        } else {
            tmpl = "%s-prod-cdn.video-api.arcpublishing.com/api";
        }
        if (org == "wapo") org = "washpost";
        std::string base_api = tmpl;
        size_t ph = base_api.find("%s");
        if (ph != std::string::npos) base_api.replace(ph, 2, org);
        auto videos = ctx.json("https://" + base_api + "/v1/ansvideos/findByUuid", video_id,
                               true, std::nullopt, {{"uuid", video_id}});
        if (!videos || !videos->is_array() || videos->as_array().empty())
            throw ExtractorError("Unable to extract video data");
        const Value& video = videos->as_array()[0];
        std::string title;
        const Value* headlines = jget(video, "headlines");
        if (headlines) title = jstr(*headlines, "basic").value_or("");
        bool is_live = jstr(video, "status").value_or("") == "live";
        std::vector<Value> formats;
        std::set<std::string> seen;
        const Value* streams = jget(video, "streams");
        if (streams && streams->is_array()) {
            for (const auto& s : streams->as_array()) {
                auto s_url = jstr(s, "url");
                if (!s_url || !seen.insert(*s_url).second) continue;
                std::string stream_type = jstr(s, "stream_type").value_or("");
                if (stream_type == "smil") {
                    ManifestOpts mo;
                    mo.fatal = false;
                    auto smil_fmts = ctx.smil_formats(*s_url, video_id, mo);
                    for (auto& f : smil_fmts) {
                        auto furl = jstr(f, "url");
                        if (furl && furl->size() >= 7 &&
                            furl->substr(furl->size() - 7) == "/cfx/st")
                            f.set("app", Value("cfx/st"));
                        auto pp = jstr(f, "play_path");
                        if (pp && pp->rfind("mp4:", 0) != 0)
                            f.set("play_path", Value("mp4:" + *pp));
                        const Value* tbr = f.find("tbr");
                        auto tbr_d = tbr ? float_or_none(*tbr) : std::nullopt;
                        if (tbr_d && *tbr_d != std::trunc(*tbr_d)) {
                            double vbr = *tbr_d * 1000;
                            f.set("vbr", Value(vbr));
                            f.erase("tbr");
                            f.set("format_id", Value("rtmp-" + std::to_string(static_cast<long long>(vbr))));
                        }
                        formats.push_back(f);
                    }
                } else if (stream_type == "ts" || stream_type == "hls") {
                    M3u8Opts o;
                    o.ext = std::string("mp4");
                    o.live = is_live;
                    o.m3u8_id = std::string("hls");
                    o.fatal = false;
                    auto m3u8_fmts = ctx.m3u8_formats(*s_url, video_id, o);
                    bool all_none = true;
                    for (const auto& f : m3u8_fmts) {
                        auto ac = jstr(f, "acodec");
                        if (!ac || *ac != "none") {
                            all_none = false;
                            break;
                        }
                    }
                    if (all_none) continue;
                    for (auto& f : m3u8_fmts) {
                        auto h = int_or_none(jval_or_null(f.find("height")));
                        if (!h) continue;
                        auto furl = jstr(f, "url");
                        if (furl) {
                            auto vbr = ctx.search_group(
                                {std::string(R"([_x])") + std::to_string(*h) +
                                 R"([_-](?P<vbr>\d+))"},
                                *furl, "vbr", "vbr", nonfatal_opts(ctx));
                            if (vbr) f.set("vbr", ll_or_null(int_or_none(Value(*vbr))));
                        }
                        formats.push_back(f);
                    }
                } else {
                    auto vbr = int_or_none(jval_or_null(s.find("bitrate")));
                    Value f = Value::object({});
                    std::optional<std::string> vbr_str;
                    if (vbr) vbr_str = std::to_string(*vbr);
                    f.set("format_id", Value(join_nonempty({stream_type, vbr_str})));
                    f.set("vbr", ll_or_null(vbr));
                    const Value* w = s.find("width");
                    f.set("width", w ? ll_or_null(int_or_none(*w)) : Value());
                    const Value* h = s.find("height");
                    f.set("height", h ? ll_or_null(int_or_none(*h)) : Value());
                    const Value* fs = s.find("filesize");
                    f.set("filesize", fs ? ll_or_null(int_or_none(*fs)) : Value());
                    f.set("url", Value(*s_url));
                    f.set("quality", Value(-10.0));
                    formats.push_back(f);
                }
            }
        }
        Value subtitles = Value::object({});
        const Value* subs = jget(video, "subtitles");
        const Value* sub_urls = subs ? jget(*subs, "urls") : nullptr;
        if (sub_urls && sub_urls->is_array()) {
            Value arr = Value::array({});
            for (const auto& sub : sub_urls->as_array()) {
                auto u = jstr(sub, "url");
                if (!u) continue;
                Value e = Value::object({});
                e.set("url", Value(*u));
                arr.as_array().push_back(e);
            }
            if (!arr.as_array().empty()) subtitles.set("en", arr);
        }
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("title", Value(title));
        const Value* promo = jget(video, "promo_image");
        std::optional<std::string> thumb;
        if (promo) {
            auto pu = jstr(*promo, "url");
            if (pu) thumb = url_or_none(*pu);
        }
        info.set("thumbnail", str_or_null(thumb));
        const Value* subh = jget(video, "subheadlines");
        info.set("description", subh ? jval_or_null(subh->find("basic")) : Value());
        Value fmt_arr = Value::array({});
        for (auto& f : formats) fmt_arr.as_array().push_back(f);
        info.set("formats", fmt_arr);
        const Value* dur = video.find("duration");
        info.set("duration", dur ? ll_or_null(int_or_none(*dur, 100)) : Value());
        auto created = jstr(video, "created_date");
        info.set("timestamp", created ? ll_or_null(parse_iso8601(*created)) : Value());
        info.set("subtitles", subtitles);
        info.set("is_live", Value(is_live));
        return info;
    }
};

// ---- ArnesIE ----

class ArnesIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Arnes"; }
    std::string valid_url() const override {
        return R"(https?://video\.arnes\.si/(?:watch|embed)/(?P<id>[a-zA-Z0-9]+)(?:[?#&]|$))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto resp = ctx.json("https://video.arnes.si/api/public/video/" + video_id, video_id);
        if (!resp) throw ExtractorError("Unable to download video data");
        const Value* video = jget(*resp, "data");
        if (!video) throw ExtractorError("Unable to extract video data");
        std::vector<Value> formats;
        const Value* media = jget(*video, "media");
        if (media && media->is_array()) {
            for (const auto& m : media->as_array()) {
                auto murl = jstr(m, "url");
                if (!murl) continue;
                Value f = Value::object({});
                f.set("url", Value("https://video.arnes.si" + *murl));
                std::string fmt = jstr(m, "format").value_or("");
                f.set("format_id", Value(remove_start(fmt, "FORMAT_")));
                f.set("format_note", jval_or_null(m.find("formatTranslation")));
                const Value* w = m.find("width");
                f.set("width", w ? ll_or_null(int_or_none(*w)) : Value());
                const Value* h = m.find("height");
                f.set("height", h ? ll_or_null(int_or_none(*h)) : Value());
                formats.push_back(f);
            }
        }
        const Value* channel = jget(*video, "channel");
        std::optional<std::string> channel_id;
        std::optional<std::string> channel_name;
        if (channel) {
            channel_id = jstr(*channel, "url");
            channel_name = jstr(*channel, "name");
        }
        std::optional<long long> start_time;
        auto qs = parse_qs(url);
        const auto* t = qs.get("t");
        if (t && !t->empty()) start_time = int_or_none(Value((*t)[0]));
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("title", jval_or_null(video->find("title")));
        Value fmt_arr = Value::array({});
        for (auto& f : formats) fmt_arr.as_array().push_back(f);
        info.set("formats", fmt_arr);
        std::string thumb_url = jstr(*video, "thumbnailUrl").value_or("");
        info.set("thumbnail", Value("https://video.arnes.si" + thumb_url));
        info.set("description", jval_or_null(video->find("description")));
        info.set("license", jval_or_null(video->find("license")));
        info.set("creator", jval_or_null(video->find("author")));
        auto created = jstr(*video, "creationTime");
        info.set("timestamp", created ? ll_or_null(parse_iso8601(*created)) : Value());
        info.set("channel", str_or_null(channel_name));
        info.set("channel_id", str_or_null(channel_id));
        info.set("channel_url",
                  channel_id ? Value("https://video.arnes.si/?channel=" + *channel_id)
                             : Value());
        const Value* dur = video->find("duration");
        info.set("duration", dur ? num_or_null(float_or_none(*dur, 1000)) : Value());
        const Value* vc = video->find("views");
        info.set("view_count", vc ? ll_or_null(int_or_none(*vc)) : Value());
        const Value* tags = video->find("hashtags");
        info.set("tags", tags ? *tags : Value());
        info.set("start_time", ll_or_null(start_time));
        return info;
    }
};

// ---- AsobiStageIE ----

class AsobiStageIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "AsobiStage"; }
    std::string valid_url() const override {
        return R"(https?://asobistage\.asobistore\.jp/event/(?P<id>(?P<event>\w+)/(?P<type>archive|player)/(?P<slug>\w+)))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto m = match_valid_url(url);
        std::string video_id = m.first.at("id");
        std::string event = m.first.at("event");
        std::string type_ = m.first.at("type");
        std::string slug = m.first.at("slug");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        std::string video_type = type_ == "archive" ? "archives" : "broadcasts";
        Value event_data = search_nextjs_data(*webpage, video_id, false,
                                              Value::object({}), ctx.warn);
        const Value* ed = nullptr;
        {
            const Value* props = jget(event_data, "props");
            const Value* pp = props ? jget(*props, "pageProps") : nullptr;
            if (pp) ed = jget(*pp, "eventCMSData");
        }
        std::optional<std::string> event_title;
        std::optional<std::string> event_thumbnail;
        if (ed) {
            event_title = jstr(*ed, "event_name");
            auto et = jstr(*ed, "event_thumbnail_image");
            if (et) event_thumbnail = url_or_none(*et);
        }
        auto channels_json = ctx.json(
            "https://asobistage.asobistore.jp/cdn/v101/events/" + event + "/" + video_type +
                ".json",
            video_id);
        std::vector<Value> available_channels;
        if (channels_json) {
            const Value* arr = jget(*channels_json, video_type);
            if (arr && arr->is_array()) {
                for (const auto& item : arr->as_array()) {
                    if (jstr(item, "broadcast_slug").value_or("") != slug) continue;
                    const Value* channels = jget(item, "channels");
                    if (!channels || !channels->is_array()) continue;
                    for (const auto& ch : channels->as_array()) {
                        if (jstr(ch, "chennel_vspf_id").value_or("") == "00000") continue;
                        available_channels.push_back(ch);
                    }
                }
            }
        }
        Value entries = Value::array({});
        for (const auto& channel : available_channels) {
            auto channel_id = available_channel_id(ctx, channel);
            if (!channel_id) continue;
            std::optional<std::string> m3u8_url;
            std::optional<std::string> ch_title;
            std::optional<std::string> ch_thumb;
            if (video_type == "archives") {
                auto cj = ctx.json("https://survapi.channel.or.jp/proxy/v1/contents/" +
                                       *channel_id + "/get_by_cuid",
                                   *channel_id, false);
                const Value* ec = cj ? jget(*cj, "ex_content") : nullptr;
                if (ec) {
                    m3u8_url = jstr(*ec, "streaming_url");
                    ch_title = jstr(*ec, "title");
                    const Value* th = jget(*ec, "thumbnail");
                    if (th) {
                        auto tu = jstr(*th, "url");
                        if (tu) ch_thumb = url_or_none(*tu);
                    }
                }
            } else {
                auto cj = ctx.json("https://survapi.channel.or.jp/ex/events/" + *channel_id,
                                   *channel_id, true, std::nullopt, {{"embed", "channel"}});
                const Value* data = cj ? jget(*cj, "data") : nullptr;
                if (data) {
                    const Value* ch = jget(*data, "Channel");
                    if (ch) m3u8_url = jstr(*ch, "Custom_live_url");
                    ch_title = jstr(*data, "Name");
                    ch_thumb = jstr(*data, "Poster_url");
                }
            }
            std::vector<Value> fmts;
            if (m3u8_url) {
                M3u8Opts o;
                o.fatal = false;
                fmts = ctx.m3u8_formats(*m3u8_url, *channel_id, o);
            }
            Value entry = Value::object({});
            entry.set("id", Value(*channel_id));
            entry.set("title", str_or_null(ch_title));
            Value fmt_arr = Value::array({});
            for (auto& f : fmts) fmt_arr.as_array().push_back(f);
            entry.set("formats", fmt_arr);
            entry.set("is_live", Value(video_type == "broadcasts"));
            entry.set("thumbnail", str_or_null(ch_thumb));
            entries.as_array().push_back(entry);
        }
        if (entries.as_array().empty())
            throw ExtractorError("This video requires login", true);
        Value extra = Value::object({});
        extra.set("thumbnail", str_or_null(event_thumbnail));
        return playlist_result(entries, video_id, event_title, std::nullopt, false, extra);
    }

private:
    static std::optional<std::string> available_channel_id(ExtractContext& ctx,
                                                           const Value& channel) {
        auto id = jstr(channel, "chennel_vspf_id");
        if (!id) return std::nullopt;
        const Value* viewrights = jget(channel, "viewrights");
        if (viewrights && viewrights->is_array()) {
            for (const auto& vr : viewrights->as_array()) {
                auto rt = int_or_none(jval_or_null(vr.find("rights_type_id")));
                if (rt && *rt == 6) return id;
            }
        }
        // No free (rights_type_id == 6) ticket and no owned-ticket check
        // (no cookie store in the C++ port): treat as unavailable.
        if (ctx.warn) ctx.warn("You are not a ticketholder for this channel");
        return std::nullopt;
    }
};

// ---- AtresPlayerIE ----

class AtresPlayerIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "AtresPlayer"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?atresplayer\.com/(?:[^/?#]+/){4}(?P<display_id>.+?)_(?P<id>[0-9a-f]{24}))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto m = match_valid_url(url);
        std::string display_id = m.first.at("display_id");
        std::string video_id = m.first.at("id");
        auto client_resp = ctx.json("https://api.atresplayer.com/client/v1/url", video_id, true,
                                    std::nullopt, {{"href", url_path_only(url)}});
        if (!client_resp) throw ExtractorError("Unable to download client data");
        std::string metadata_url = jstr(*client_resp, "href").value_or("");
        if (metadata_url.empty()) throw ExtractorError("Unable to extract metadata URL");
        auto metadata = ctx.json(metadata_url, video_id);
        if (!metadata) throw ExtractorError("Unable to download metadata");
        std::string video_url = jstr(*metadata, "urlVideo").value_or("");
        if (video_url.empty()) throw ExtractorError("Unable to extract video URL");
        auto video_data = ctx.json(video_url, video_id);
        if (!video_data) throw ExtractorError("Unable to download video data");
        std::vector<Value> formats;
        Value subtitles = Value::object({});
        const Value* sources = jget(*video_data, "sources");
        if (sources && sources->is_array()) {
            for (const auto& source : sources->as_array()) {
                auto src_url = jstr(source, "src");
                auto checked = src_url ? url_or_none(*src_url) : std::nullopt;
                if (!checked) continue;
                std::string src_type = jstr(source, "type").value_or("");
                if (src_type.find("mpegurl") != std::string::npos ||
                    src_type.find("x-mpegURL") != std::string::npos) {
                    M3u8Opts o;
                    o.ext = std::string("mp4");
                    o.m3u8_id = std::string("hls");
                    o.fatal = false;
                    auto pair = ctx.m3u8_formats_and_subtitles(*checked, video_id, o);
                    formats.insert(formats.end(), pair.first.begin(), pair.first.end());
                    subtitles = merge_subtitles({subtitles, pair.second});
                } else if (src_type.find("dash") != std::string::npos) {
                    ManifestOpts mo;
                    mo.mpd_id = std::string("dash");
                    mo.fatal = false;
                    auto pair = ctx.mpd_formats_and_subtitles(*checked, video_id, mo);
                    formats.insert(formats.end(), pair.first.begin(), pair.first.end());
                    subtitles = merge_subtitles({subtitles, pair.second});
                }
            }
        }
        Value info = Value::object({});
        info.set("display_id", Value(display_id));
        info.set("id", Value(video_id));
        Value fmt_arr = Value::array({});
        for (auto& f : formats) fmt_arr.as_array().push_back(f);
        info.set("formats", fmt_arr);
        info.set("subtitles", subtitles);
        // video_data fields first, metadata fields override.
        auto vd_title = jstr(*video_data, "titulo");
        if (vd_title) info.set("title", Value(*vd_title));
        auto vd_desc = jstr(*video_data, "descripcion");
        if (vd_desc) info.set("description", Value(*vd_desc));
        const Value* vd_dur = video_data->find("duracion");
        if (vd_dur) info.set("duration", ll_or_null(int_or_none(*vd_dur)));
        auto poster = jstr(*video_data, "imgPoster");
        if (poster) info.set("thumbnail", Value(*poster + "1920x1080.jpg"));
        auto vd_age = parse_age_limit(jval_or_null(video_data->find("ageRating")));
        if (vd_age) info.set("age_limit", Value(static_cast<double>(*vd_age)));
        auto md_title = jstr(*metadata, "title");
        if (md_title) info.set("title", Value(*md_title));
        auto md_desc = jstr(*metadata, "description");
        if (md_desc) info.set("description", Value(*md_desc));
        const Value* md_dur = metadata->find("duration");
        if (md_dur) info.set("duration", ll_or_null(int_or_none(*md_dur)));
        const Value* tags = jget(*metadata, "tags");
        if (tags && tags->is_array()) {
            Value arr = Value::array({});
            for (const auto& t : tags->as_array()) {
                auto ts = jstr(t, "title");
                if (ts) arr.as_array().push_back(Value(*ts));
            }
            info.set("tags", arr);
        }
        auto md_age = parse_age_limit(jval_or_null(metadata->find("ageRating")));
        if (md_age) info.set("age_limit", Value(static_cast<double>(*md_age)));
        const Value* format = jget(*metadata, "format");
        if (format) {
            auto fs = jstr(*format, "title");
            if (fs) info.set("series", Value(*fs));
        }
        const Value* season = jget(*metadata, "currentSeason");
        if (season) {
            auto st = jstr(*season, "title");
            if (st) info.set("season", Value(*st));
            const Value* sn = season->find("seasonNumber");
            if (sn) info.set("season_number", ll_or_null(int_or_none(*sn)));
        }
        const Value* epn = metadata->find("numberOfEpisode");
        if (epn) info.set("episode_number", ll_or_null(int_or_none(*epn)));
        const Value* pub = metadata->find("publicationDate");
        if (pub) info.set("timestamp", ll_or_null(int_or_none(*pub, 1000)));
        const Value* channel = jget(*metadata, "channel");
        if (channel) {
            auto ct = jstr(*channel, "title");
            if (ct) info.set("channel", Value(*ct));
        }
        return info;
    }
};

// ---- AudiMediaIE ----

class AudiMediaIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "AudiMedia"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?audi-mediacenter\.com/(?:en|de)/audimediatv/(?:video/)?(?P<id>[^/?#]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string display_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, display_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto payload = ctx.search(
            {R"(class=\"amtv-embed\"[^>]+id=\"([0-9a-z-]+)\")",
             R"(class=\"amtv-embed\"[^>]+id='([0-9a-z-]+)')",
             R"(<amtv-embed[^>]+video-id=\"([0-9a-z-]+)\")",
             R"(<amtv-embed[^>]+video-id='([0-9a-z-]+)')",
             R"(amtv\.embed\.inject\((?:\"|\')([0-9a-z-]+)(?:\"|\')\))"},
            *webpage, "raw payload");
        if (!payload || !payload->is_string())
            throw ExtractorError("Unable to extract raw payload");
        std::vector<std::string> parts;
        size_t start = 0;
        while (true) {
            size_t dash = payload->as_string().find('-', start);
            if (dash == std::string::npos) {
                parts.push_back(payload->as_string().substr(start));
                break;
            }
            parts.push_back(payload->as_string().substr(start, dash - start));
            start = dash + 1;
        }
        if (parts.size() < 4) throw ExtractorError("Unable to parse embed id");
        std::string stage_mode = parts[1];
        std::string video_id = parts[2];
        if (stage_mode == "s" || stage_mode == "e") {
            // Live/ended streams: Python returns None here.
            return Value();
        }
        auto video_data = ctx.json(
            "https://www.audimedia.tv/api/video/v1/videos/" + video_id +
                "?embed[]=video_versions&embed[]=thumbnail_image",
            video_id);
        if (!video_data) throw ExtractorError("Unable to download video data");
        const Value* results = jget(*video_data, "results");
        if (!results) throw ExtractorError("Unable to extract video data");
        const Value& vd = *results;
        std::vector<Value> formats;
        auto hls_url = jstr(vd, "stream_url_hls");
        if (hls_url) {
            M3u8Opts o;
            o.ext = std::string("mp4");
            o.entry_protocol = "m3u8_native";
            o.m3u8_id = std::string("hls");
            o.fatal = false;
            auto fs = ctx.m3u8_formats(*hls_url, video_id, o);
            formats.insert(formats.end(), fs.begin(), fs.end());
        }
        auto hds_url = jstr(vd, "stream_url_hds");
        if (hds_url) {
            ManifestOpts mo;
            mo.f4m_id = std::string("hds");
            mo.fatal = false;
            auto fs = ctx.f4m_formats(*hds_url + "?hdcore=3.4.0", video_id, mo);
            formats.insert(formats.end(), fs.begin(), fs.end());
        }
        const Value* versions = jget(vd, "video_versions");
        if (versions && versions->is_array()) {
            for (const auto& vv : versions->as_array()) {
                auto vv_url = jstr(vv, "download_url");
                if (!vv_url) vv_url = jstr(vv, "stream_url");
                if (!vv_url) continue;
                Value f = Value::object({});
                f.set("url", Value(*vv_url));
                const Value* w = vv.find("width");
                f.set("width", w ? ll_or_null(int_or_none(*w)) : Value());
                const Value* h = vv.find("height");
                f.set("height", h ? ll_or_null(int_or_none(*h)) : Value());
                const Value* abr = vv.find("audio_bitrate");
                f.set("abr", abr ? ll_or_null(int_or_none(*abr)) : Value());
                const Value* vbr = vv.find("video_bitrate");
                f.set("vbr", vbr ? ll_or_null(int_or_none(*vbr)) : Value());
                auto bitrate = rx_opt(ctx, {R"((\d+)k)"}, *vv_url, "bitrate");
                if (bitrate) f.set("format_id", Value("http-" + *bitrate));
                formats.push_back(f);
            }
        }
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("title", jval_or_null(vd.find("title")));
        info.set("description", jval_or_null(vd.find("subtitle")));
        const Value* thumb = jget(vd, "thumbnail_image");
        std::optional<std::string> thumb_url;
        if (thumb) thumb_url = jstr(*thumb, "file");
        info.set("thumbnail", str_or_null(thumb_url));
        auto pub = jstr(vd, "publication_date");
        info.set("timestamp", pub ? ll_or_null(parse_iso8601(*pub)) : Value());
        const Value* dur = vd.find("duration");
        info.set("duration", dur ? ll_or_null(int_or_none(*dur)) : Value());
        const Value* vc = vd.find("view_count");
        info.set("view_count", vc ? ll_or_null(int_or_none(*vc)) : Value());
        Value fmt_arr = Value::array({});
        for (auto& f : formats) fmt_arr.as_array().push_back(f);
        info.set("formats", fmt_arr);
        return info;
    }
};

// ---- AudiomackIE / AudiomackAlbumIE ----

class AudiomackIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Audiomack"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?audiomack\.com/song/(?P<id>[\w-]+/[\w-]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string album_url_tag = match_id(url).value_or("");
        size_t pos = album_url_tag.find("/song/");
        if (pos != std::string::npos) album_url_tag.replace(pos, 6, "/");
        std::string api_url = "http://www.audiomack.com/api/music/url/song/" + album_url_tag +
                              "?extended=1&_=" + std::to_string(std::time(nullptr));
        auto api_response = ctx.json(api_url, album_url_tag);
        if (!api_response || !api_response->find("url") || api_response->find("error"))
            throw ExtractorError("Invalid url " + url);
        std::string video_url = jstr(*api_response, "url").value_or("");
        if (video_url.find("soundcloud.com") != std::string::npos)
            return url_result(video_url, std::string("Soundcloud"));
        Value info = Value::object({});
        const Value* idv = api_response->find("id");
        info.set("id", idv ? Value(value_to_py_str(idv).value_or(album_url_tag))
                           : Value(album_url_tag));
        info.set("uploader", jval_or_null(api_response->find("artist")));
        info.set("title", jval_or_null(api_response->find("title")));
        info.set("url", Value(video_url));
        return info;
    }
};

class AudiomackAlbumIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "AudiomackAlbum"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?audiomack\.com/album/(?P<id>[\w-]+/[\w-]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string album_url_tag = match_id(url).value_or("");
        size_t pos = album_url_tag.find("/album/");
        if (pos != std::string::npos) album_url_tag.replace(pos, 7, "/");
        Value result = Value::object({});
        result.set("_type", Value("playlist"));
        result.set("entries", Value::array({}));
        // Python loops forever; cap at 10000 to avoid an unbounded loop.
        for (int track_no = 0; track_no < 10000; ++track_no) {
            std::string api_url = "http://www.audiomack.com/api/music/url/album/" +
                                  album_url_tag + "/" + std::to_string(track_no) +
                                  "?extended=1&_=" + std::to_string(std::time(nullptr));
            auto api_response = ctx.json(api_url, album_url_tag);
            if (!api_response || !api_response->find("url") || api_response->find("error"))
                throw ExtractorError("Invalid url for track " + std::to_string(track_no));
            std::string song_url = jstr(*api_response, "url").value_or("");
            if (song_url.empty()) break;
            if (api_response->find("album_id") && !result.find("id")) {
                const Value* aid = api_response->find("album_id");
                result.set("id", Value(value_to_py_str(aid).value_or("")));
            }
            if (api_response->find("album_title") && !result.find("title")) {
                result.set("title", jval_or_null(api_response->find("album_title")));
            }
            std::string song_id = url_basename(song_url);
            size_t dot = song_id.rfind('.');
            if (dot != std::string::npos) song_id = song_id.substr(0, dot);
            Value entry = Value::object({});
            const Value* sid = api_response->find("id");
            entry.set("id", sid ? Value(value_to_py_str(sid).value_or(song_id))
                                : Value(song_id));
            entry.set("uploader", jval_or_null(api_response->find("artist")));
            auto stitle = jstr(*api_response, "title");
            entry.set("title", Value(stitle.value_or(song_id)));
            entry.set("url", Value(song_url));
            result.find("entries")->as_array().push_back(entry);
        }
        return result;
    }
};

// ---- BannedVideoIE ----

class BannedVideoIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "BannedVideo"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?banned\.video/watch\?id=(?P<id>[0-f]{24}))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto video_json = call_api(ctx, video_id, video_id, "GetVideoAndComments",
                                   "Downloading video metadata");
        Value video_info = Value::object({});
        if (video_json) {
            const Value* gv = jget(*video_json, "getVideo");
            if (gv && gv->is_object()) video_info = *gv;
        }
        bool is_live = false;
        const Value* live_v = video_info.find("live");
        if (live_v && live_v->is_bool()) is_live = live_v->as_bool();
        std::vector<Value> comments;
        if (video_json) {
            const Value* gc = jget(*video_json, "getVideoComments");
            if (gc && gc->is_array()) {
                for (const auto& c : gc->as_array()) comments.push_back(parse_comment(c, "root"));
                // Replies: _get_comments yields comments first, then replies.
                for (const auto& c : gc->as_array()) {
                    auto rc = int_or_none(jval_or_null(c.find("replyCount")));
                    if (!rc || *rc <= 0) continue;
                    auto cid = jstr(c, "_id");
                    if (!cid) continue;
                    auto reply_json = call_api(ctx, video_id, *cid, "GetCommentReplies",
                                               "Downloading replies for comment " + *cid);
                    if (!reply_json) continue;
                    const Value* replies = jget(*reply_json, "getCommentReplies");
                    if (!replies || !replies->is_array()) continue;
                    for (const auto& r : replies->as_array())
                        comments.push_back(parse_comment(r, *cid));
                }
            }
        }
        std::vector<Value> formats;
        auto direct_url = jstr(video_info, "directUrl");
        auto checked_direct = direct_url ? url_or_none(*direct_url) : std::nullopt;
        if (checked_direct) {
            Value f = Value::object({});
            f.set("format_id", Value("direct"));
            f.set("quality", Value(1.0));
            f.set("url", Value(*checked_direct));
            f.set("ext", Value("mp4"));
            formats.push_back(f);
        }
        auto stream_url = jstr(video_info, "streamUrl");
        auto checked_stream = stream_url ? url_or_none(*stream_url) : std::nullopt;
        if (checked_stream) {
            M3u8Opts o;
            o.ext = std::string("mp4");
            o.entry_protocol = "m3u8_native";
            o.m3u8_id = std::string("hls");
            o.live = true;
            auto fs = ctx.m3u8_formats(*checked_stream, video_id, o);
            formats.insert(formats.end(), fs.begin(), fs.end());
        }
        Value info = Value::object({});
        info.set("id", Value(video_id));
        std::string title = jstr(video_info, "title").value_or("");
        if (!title.empty()) title = title.substr(0, title.size() - 1);
        info.set("title", Value(title));
        Value fmt_arr = Value::array({});
        for (auto& f : formats) fmt_arr.as_array().push_back(f);
        info.set("formats", fmt_arr);
        info.set("is_live", Value(is_live));
        info.set("description", jval_or_null(video_info.find("summary")));
        const Value* channel = jget(video_info, "channel");
        if (channel) {
            info.set("channel", jval_or_null(channel->find("title")));
            info.set("channel_id", jval_or_null(channel->find("_id")));
        } else {
            info.set("channel", Value());
            info.set("channel_id", Value());
        }
        const Value* pc = video_info.find("playCount");
        info.set("view_count", pc ? ll_or_null(int_or_none(*pc)) : Value());
        auto thumb = jstr(video_info, "largeImage");
        info.set("thumbnail", thumb ? str_or_null(url_or_none(*thumb)) : Value());
        const Value* vdur = video_info.find("videoDuration");
        info.set("duration", vdur ? num_or_null(float_or_none(*vdur)) : Value());
        auto created = jstr(video_info, "createdAt");
        info.set("timestamp", created ? ll_or_null(unified_timestamp(*created)) : Value());
        const Value* tags = jget(video_info, "tags");
        Value tag_arr = Value::array({});
        if (tags && tags->is_array()) {
            for (const auto& t : tags->as_array()) {
                auto tn = jstr(t, "name");
                if (tn) tag_arr.as_array().push_back(Value(*tn));
            }
        }
        info.set("tags", tag_arr);
        const Value* unlisted = video_info.find("unlisted");
        std::optional<bool> is_unlisted;
        if (unlisted && unlisted->is_bool()) is_unlisted = unlisted->as_bool();
        auto avail = availability(std::nullopt, std::nullopt, std::nullopt, std::nullopt,
                                  is_unlisted);
        info.set("availability", avail ? Value(*avail) : Value());
        Value comment_arr = Value::array({});
        for (auto& c : comments) comment_arr.as_array().push_back(c);
        info.set("comments", comment_arr);
        return info;
    }

private:
    static const char* kGetVideoAndComments;
    static const char* kGetCommentReplies;
    static std::optional<Value> call_api(ExtractContext& ctx, const std::string& video_id,
                                         const std::string& id_var,
                                         const std::string& operation,
                                         const std::string& note) {
        std::string query = operation == "GetCommentReplies" ? kGetCommentReplies
                                                             : kGetVideoAndComments;
        Value data = Value::object({});
        data.set("variables", Value::object({{"id", Value(id_var)}}));
        data.set("operationName", Value(operation));
        data.set("query", Value(query));
        auto resp = download_json(ctx.fetch, "https://api.infowarsmedia.com/graphql", video_id,
                                  note, true, data.dump(),
                                  {{"Content-Type", "application/json; charset=utf-8"}});
        if (!resp) return std::nullopt;
        const Value* d = jget(*resp, "data");
        return d ? std::optional<Value>(*d) : std::nullopt;
    }
    static Value parse_comment(const Value& comment_data, const std::string& parent) {
        Value c = Value::object({});
        c.set("id", jval_or_null(comment_data.find("_id")));
        c.set("text", jval_or_null(comment_data.find("content")));
        const Value* user = jget(comment_data, "user");
        c.set("author", user ? jval_or_null(user->find("username")) : Value());
        c.set("author_id", user ? jval_or_null(user->find("_id")) : Value());
        auto created = jstr(comment_data, "createdAt");
        c.set("timestamp", created ? ll_or_null(unified_timestamp(*created)) : Value());
        c.set("parent", Value(parent));
        const Value* vc = jget(comment_data, "voteCount");
        c.set("like_count", vc ? ll_or_null(int_or_none(jval_or_null(vc->find("positive"))))
                               : Value());
        return c;
    }
};

const char* BannedVideoIE::kGetVideoAndComments = R"GRAPHQL(
query GetVideoAndComments($id: String!) {
    getVideo(id: $id) {
        streamUrl
        directUrl
        unlisted
        live
        tags {
            name
        }
        title
        summary
        playCount
        largeImage
        videoDuration
        channel {
            _id
            title
        }
        createdAt
    }
    getVideoComments(id: $id, limit: 999999, offset: 0) {
        _id
        content
        user {
            _id
            username
        }
        voteCount {
            positive
        }
        createdAt
        replyCount
    }
})GRAPHQL";

const char* BannedVideoIE::kGetCommentReplies = R"GRAPHQL(
query GetCommentReplies($id: String!) {
    getCommentReplies(id: $id, limit: 999999, offset: 0) {
        _id
        content
        user {
            _id
            username
        }
        voteCount {
            positive
        }
        createdAt
        replyCount
    }
})GRAPHQL";

// ---- BeatportIE ----

class BeatportIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Beatport"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?beatport\.com/track/(?P<display_id>[^/]+)/(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto m = match_valid_url(url);
        std::string display_id = m.first.at("display_id");
        std::string track_id = m.first.at("id");
        auto webpage = ctx.webpage(url, track_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        SearchOpts o;
        o.dotall = true;
        o.warn = ctx.warn;
        auto playables_v = ctx.search({R"(window\.Playables\s*=\s*({.+?});)"}, *webpage,
                                      "playables info", o);
        if (!playables_v || !playables_v->is_string())
            throw ExtractorError("Unable to extract playables info");
        auto playables = parse_json_ie(playables_v->as_string(), track_id);
        if (!playables) throw ExtractorError("Unable to parse playables info");
        const Value* track = nullptr;
        const Value* tracks = jget(*playables, "tracks");
        if (tracks && tracks->is_array()) {
            for (const auto& t : tracks->as_array()) {
                auto tid = int_or_none(jval_or_null(t.find("id")));
                if (tid && std::to_string(*tid) == track_id) {
                    track = &t;
                    break;
                }
            }
        }
        if (!track) throw ExtractorError("Unable to extract track");
        std::string artists;
        const Value* artists_v = jget(*track, "artists");
        if (artists_v && artists_v->is_array()) {
            bool first = true;
            for (const auto& a : artists_v->as_array()) {
                auto an = jstr(a, "name");
                if (!an) continue;
                if (!first) artists += ", ";
                artists += *an;
                first = false;
            }
        }
        std::string title = artists + " - " + jstr(*track, "name").value_or("");
        auto mix = jstr(*track, "mix");
        if (mix) title += " (" + *mix + ")";
        std::vector<Value> formats;
        const Value* preview = jget(*track, "preview");
        if (preview && preview->is_object()) {
            for (const auto& kv : preview->as_object()) {
                const Value& info = kv.second;
                auto purl = jstr(info, "url");
                if (!purl || purl->empty()) continue;
                Value f = Value::object({});
                f.set("url", Value(*purl));
                f.set("ext", Value(kv.first));
                f.set("format_id", Value(kv.first));
                f.set("vcodec", Value("none"));
                if (kv.first == "mp3") {
                    f.set("acodec", Value("mp3"));
                    f.set("abr", Value(96.0));
                    f.set("asr", Value(44100.0));
                } else if (kv.first == "mp4") {
                    f.set("acodec", Value("aac"));
                    f.set("abr", Value(96.0));
                    f.set("asr", Value(44100.0));
                }
                formats.push_back(f);
            }
        }
        Value thumbnails = Value::array({});
        const Value* images = jget(*track, "images");
        if (images && images->is_object()) {
            for (const auto& kv : images->as_object()) {
                if (kv.first == "dynamic") continue;
                const Value& info = kv.second;
                auto iurl = jstr(info, "url");
                if (!iurl) continue;
                Value t = Value::object({});
                t.set("id", Value(kv.first));
                t.set("url", Value(*iurl));
                const Value* h = info.find("height");
                t.set("height", h ? ll_or_null(int_or_none(*h)) : Value());
                const Value* w = info.find("width");
                t.set("width", w ? ll_or_null(int_or_none(*w)) : Value());
                thumbnails.as_array().push_back(t);
            }
        }
        Value info_out = Value::object({});
        const Value* tid = track->find("id");
        info_out.set("id", tid ? Value(value_to_py_str(tid).value_or(track_id)) : Value(track_id));
        auto slug = jstr(*track, "slug");
        info_out.set("display_id", Value(slug.value_or(display_id)));
        info_out.set("title", Value(title));
        Value fmt_arr = Value::array({});
        for (auto& f : formats) fmt_arr.as_array().push_back(f);
        info_out.set("formats", fmt_arr);
        info_out.set("thumbnails", thumbnails);
        return info_out;
    }
};

// ---- BeegIE ----

class BeegIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Beeg"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?beeg\.(?:com(?:/video)?)/-?(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto video = ctx.json("https://store.externulls.com/facts/file/" + video_id, video_id);
        if (!video) throw ExtractorError("Unable to download video data");
        const Value* fc_facts = jget(*video, "fc_facts");
        const Value* first_fact = nullptr;
        if (fc_facts && fc_facts->is_array()) {
            for (const auto& fact : fc_facts->as_array()) {
                if (!first_fact) {
                    first_fact = &fact;
                    continue;
                }
                auto fid = int_or_none(jval_or_null(fact.find("id")));
                auto cur = int_or_none(jval_or_null(first_fact->find("id")));
                if (fid && cur && *fid < *cur) first_fact = &fact;
            }
        }
        const Value* resources = nullptr;
        const Value* file = jget(*video, "file");
        if (file) resources = jget(*file, "hls_resources");
        if (!resources && first_fact) resources = jget(*first_fact, "hls_resources");
        std::vector<Value> formats;
        if (resources && resources->is_object()) {
            for (const auto& kv : resources->as_object()) {
                if (!kv.second.is_string() || kv.second.as_string().empty()) continue;
                std::optional<long long> height;
                auto h = ctx.search_group({R"(fl_cdn_(?P<height>\d+))"}, kv.first, "height",
                                          "height", nonfatal_opts(ctx));
                if (h) height = int_or_none(Value(*h));
                M3u8Opts o;
                o.ext = std::string("mp4");
                if (height) o.m3u8_id = std::to_string(*height);
                auto fs = ctx.m3u8_formats("https://video.beeg.com/" + kv.second.as_string(),
                                           video_id, o);
                for (auto& f : fs) {
                    f.set("height", ll_or_null(height));
                    formats.push_back(f);
                }
            }
        }
        Value info = Value::object({});
        info.set("id", Value(video_id));
        if (first_fact) {
            const Value* fid = first_fact->find("id");
            info.set("display_id", fid ? Value(value_to_py_str(fid).value_or("")) : Value());
        } else {
            info.set("display_id", Value());
        }
        std::string title, description;
        std::optional<long long> duration;
        if (file) {
            const Value* stuff = jget(*file, "stuff");
            if (stuff) {
                title = jstr(*stuff, "sf_name").value_or("");
                description = jstr(*stuff, "sf_story").value_or("");
            }
            const Value* d = file->find("fl_duration");
            duration = d ? int_or_none(*d) : std::nullopt;
        }
        info.set("title", Value(title));
        info.set("description", Value(description));
        std::optional<long long> timestamp;
        if (first_fact) {
            auto fc = jstr(*first_fact, "fc_created");
            if (fc) timestamp = unified_timestamp(*fc);
        }
        info.set("timestamp", ll_or_null(timestamp));
        info.set("duration", ll_or_null(duration));
        const Value* tags = jget(*video, "tags");
        Value tag_arr = Value::array({});
        if (tags && tags->is_array()) {
            for (const auto& t : tags->as_array()) {
                auto tn = jstr(t, "tg_name");
                if (tn) tag_arr.as_array().push_back(Value(*tn));
            }
        }
        info.set("tags", tag_arr);
        auto age = rta_search(*webpage);
        info.set("age_limit", age ? Value(static_cast<double>(*age)) : Value());
        Value fmt_arr = Value::array({});
        for (auto& f : formats) fmt_arr.as_array().push_back(f);
        info.set("formats", fmt_arr);
        return info;
    }
};

// ---- BioBioChileTVIE ----

class BioBioChileTVIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "BioBioChileTV"; }
    std::string valid_url() const override {
        return R"(https?://(?:tv|www)\.biobiochile\.cl/(?:notas|noticias)/(?:[^/]+/)+(?P<id>[^/]+)\.shtml)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto rudo_url = ctx.search_group(
            {R"(<iframe[^>]+src=["\'](?P<rudo_url>(?:https?:)?//rudo\.video/vod/[0-9a-zA-Z]+)["\'])"},
            *webpage, "embed URL", "rudo_url", nonfatal_opts(ctx));
        if (!rudo_url) throw ExtractorError("No videos found");
        auto title = og_search_title(*webpage);
        std::string title_str = title ? remove_end(*title, " - BioBioChile TV") : "";
        auto thumbnail = og_thumb(ctx, *webpage);
        auto uploader_v = html_search_regex(
            {R"(<a[^>]+href=["\'](?:https?://(?:busca|www)\.biobiochile\.cl)?/(?:lista/)?(?:author|autor)[^>]+>(.+?)</a>)"},
            *webpage, "uploader", nonfatal_opts(ctx));
        std::optional<std::string> uploader;
        if (uploader_v && uploader_v->is_string()) uploader = uploader_v->as_string();
        Value extra = Value::object({});
        extra.set("title", Value(title_str));
        extra.set("thumbnail", str_or_null(thumbnail));
        extra.set("uploader", str_or_null(uploader));
        return url_result(*rudo_url, std::nullopt, video_id, std::nullopt, true, extra);
    }
};

// ---- BitChuteIE / BitChuteChannelIE ----

class BitChuteIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "BitChute"; }
    std::string valid_url() const override {
        return R"(https?://(?:(?:www|old)\.)?bitchute\.com/(?:video|embed|torrent/[^/?#]+)/(?P<id>[^/?#&]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto media = call_api(ctx, "video/media", Value::object({{"video_id", Value(video_id)}}),
                              video_id, true);
        if (!media) throw ExtractorError("Unable to download media API JSON");
        std::string media_url = jstr(*media, "media_url").value_or("");
        if (media_url.empty()) throw ExtractorError("Unable to extract media URL");
        std::vector<Value> formats;
        if (determine_ext(media_url) == "m3u8") {
            M3u8Opts o;
            o.ext = std::string("mp4");
            o.m3u8_id = std::string("hls");
            o.live = true;
            formats = ctx.m3u8_formats(media_url, video_id, o);
        } else {
            // Python probes the URL with _check_format unless
            // check_formats is False; the probe is skipped here.
            Value f = Value::object({});
            f.set("url", Value(media_url));
            formats.push_back(f);
        }
        if (formats.empty())
            throw ExtractorError(
                "Video is unavailable. Please make sure this video is playable in the browser "
                "before reporting this issue.",
                true);
        auto video = call_api(ctx, "video", Value::object({{"video_id", Value(video_id)}}),
                              video_id, false);
        std::optional<Value> channel;
        if (video) {
            const Value* ch = jget(*video, "channel");
            auto channel_id = ch ? jstr(*ch, "channel_id") : std::nullopt;
            if (channel_id) {
                channel = call_api(ctx, "channel",
                                   Value::object({{"channel_id", Value(*channel_id)}}),
                                   video_id, false);
            }
        }
        Value info = Value::object({});
        if (video) {
            info.set("title", jval_or_null(video->find("video_name")));
            info.set("description", jval_or_null(video->find("description")));
            auto th = jstr(*video, "thumbnail_url");
            info.set("thumbnail", th ? str_or_null(url_or_none(*th)) : Value());
            const Value* ch = jget(*video, "channel");
            if (ch) {
                info.set("channel", jval_or_null(ch->find("channel_name")));
                info.set("channel_id", jval_or_null(ch->find("channel_id")));
                auto cu = jstr(*ch, "channel_url");
                if (cu) {
                    auto joined = urljoin("https://www.bitchute.com/", *cu);
                    info.set("channel_url", joined ? Value(*joined) : Value());
                }
            }
            info.set("uploader_id", jval_or_null(video->find("profile_id")));
            auto pid = jstr(*video, "profile_id");
            info.set("uploader_url",
                      pid ? Value("https://www.bitchute.com/profile/" + *pid + "/") : Value());
            auto pub = jstr(*video, "date_published");
            info.set("timestamp", pub ? ll_or_null(parse_iso8601(*pub)) : Value());
            const Value* dur = video->find("duration");
            info.set("duration", dur ? num_or_null(parse_duration(*dur)) : Value());
            const Value* tags = jget(*video, "hashtags");
            Value tag_arr = Value::array({});
            if (tags && tags->is_array()) {
                for (const auto& t : tags->as_array()) {
                    if (t.is_string()) tag_arr.as_array().push_back(t);
                }
            }
            info.set("tags", tag_arr);
            const Value* vc = video->find("view_count");
            info.set("view_count", vc ? ll_or_null(int_or_none(*vc)) : Value());
            info.set("is_live", Value(jstr(*video, "state_id").value_or("") == "live"));
        }
        if (channel && channel->is_object()) {
            info.set("channel", jval_or_null(channel->find("channel_name")));
            info.set("channel_id", jval_or_null(channel->find("channel_id")));
            auto slug = jstr(*channel, "url_slug");
            if (slug) info.set("channel_url", Value("https://www.bitchute.com/channel/" + *slug + "/"));
            info.set("uploader", jval_or_null(channel->find("profile_name")));
            info.set("uploader_id", jval_or_null(channel->find("profile_id")));
            auto pid = jstr(*channel, "profile_id");
            info.set("uploader_url",
                      pid ? Value("https://www.bitchute.com/profile/" + *pid + "/") : Value());
        }
        info.set("id", Value(video_id));
        Value fmt_arr = Value::array({});
        for (auto& f : formats) fmt_arr.as_array().push_back(f);
        info.set("formats", fmt_arr);
        return info;
    }

private:
    static std::optional<Value> call_api(ExtractContext& ctx, const std::string& endpoint,
                                         const Value& data, const std::string& display_id,
                                         bool fatal) {
        // Geo-restriction handling (403 + 'location' error) is not ported;
        // download_json throws ExtractorError on fatal failure.
        return download_json(ctx.fetch, "https://api.bitchute.com/api/beta/" + endpoint,
                             display_id, std::nullopt, fatal, data.dump(),
                             {{"Accept", "application/json"},
                              {"Content-Type", "application/json"}});
    }
};

class BitChuteChannelIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "BitChuteChannel"; }
    std::string valid_url() const override {
        return R"(https?://(?:(?:www|old)\.)?bitchute\.com/(?P<type>channel|playlist)/(?P<id>[^/?#&]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto m = match_valid_url(url);
        std::string playlist_type = m.first.at("type");
        std::string playlist_id = m.first.at("id");
        std::string playlist_url = "https://old.bitchute.com/" + playlist_type + "/" +
                                   playlist_id + "/";
        auto webpage = ctx.webpage(playlist_url, playlist_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        Value entries = Value::array({});
        for (long long page_num = 0; page_num < 1000; ++page_num) {
            bool more = fetch_page(ctx, playlist_url, playlist_type, playlist_id, page_num,
                                   entries);
            if (!more) break;
        }
        auto title = html_extract_title(*webpage, "title", nonfatal_opts(ctx));
        auto description = html_search_meta({"description", "og:description", "twitter:description"},
                                            *webpage, "description", nonfatal_opts(ctx));
        auto pc_v = html_search_regex({R"(<span>(\d+)\s+videos?</span>)"}, *webpage,
                                      "playlist count", nonfatal_opts(ctx));
        std::optional<long long> playlist_count;
        if (pc_v) playlist_count = str_to_int(*pc_v);
        Value extra = Value::object({});
        extra.set("playlist_count", ll_or_null(playlist_count));
        return playlist_result(entries, playlist_id, title, description, false, extra);
    }

private:
    static const char* kToken;
    static bool fetch_page(ExtractContext& ctx, const std::string& playlist_url,
                           const std::string& playlist_type, const std::string& playlist_id,
                           long long page_num, Value& entries) {
        std::string container_class, title_class, desc_class;
        if (playlist_type == "channel") {
            container_class = "channel-videos-container";
            title_class = "channel-videos-title";
            desc_class = "channel-videos-text";
        } else {
            container_class = "playlist-video";
            title_class = "title";
            desc_class = "description";
        }
        auto post_bytes = urlencode_postdata(
            {{"csrfmiddlewaretoken", {kToken}},
             {"name", {""}},
             {"offset", {std::to_string(page_num * 25)}}});
        std::string body(post_bytes.begin(), post_bytes.end());
        auto data = download_json(ctx.fetch, playlist_url + "extend/", playlist_id,
                                  std::nullopt, true, body,
                                  {{"Content-Type",
                                    "application/x-www-form-urlencoded; charset=UTF-8"},
                                   {"Referer", playlist_url},
                                   {"X-Requested-With", "XMLHttpRequest"},
                                   {"Cookie", std::string("csrftoken=") + kToken}});
        if (!data) return false;
        const Value* success = data->find("success");
        if (!success || !success->is_bool() || !success->as_bool()) return false;
        auto html = jstr(*data, "html");
        if (!html) return false;
        for (const auto& video_html : get_elements_html_by_class(container_class, *html)) {
            auto vid = ctx.search_group(
                {R"(<a\s[^>]*\bhref=["\']/video/(?P<vid>[^"'/]+))"}, video_html, "video id",
                "vid", nonfatal_opts(ctx));
            if (!vid) continue;
            Value extra = Value::object({});
            auto t = get_element_by_class(title_class, video_html);
            std::optional<std::string> clean_t;
            if (t) clean_t = clean_html(t);
            extra.set("title", str_or_null(clean_t));
            auto d = get_element_by_class(desc_class, video_html);
            std::optional<std::string> clean_d;
            if (d) clean_d = clean_html(d);
            extra.set("description", str_or_null(clean_d));
            auto dur_s = get_element_by_class("video-duration", video_html);
            extra.set("duration", dur_s ? num_or_null(parse_duration(*dur_s)) : Value());
            auto views_s = get_element_by_class("video-views", video_html);
            std::optional<long long> vc;
            if (views_s) {
                auto cleaned = clean_html(views_s);
                if (cleaned) vc = parse_count(*cleaned);
            }
            extra.set("view_count", ll_or_null(vc));
            entries.as_array().push_back(url_result(
                "https://www.bitchute.com/video/" + *vid, std::string("BitChute"), *vid,
                std::nullopt, true, extra));
        }
        return true;
    }
};

// Hardcoded CSRF token from the public yt-dlp source (not a user secret).
const char* BitChuteChannelIE::kToken = "N6xRzZtXrZkKcQBLiuzj2cFTsZvD9rY";

// ---- BlackboardCollaborateIE / BlackboardCollaborateLaunchIE ----

class BlackboardCollaborateIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "BlackboardCollaborate"; }
    std::string valid_url() const override {
        return R"(https?://(?P<region>[a-z]+)(?:-lti)?\.bbcollab\.com/(?:collab/ui/session/playback/load|recording)/(?P<id>[^/?#]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto m = match_valid_url(url);
        std::string region = m.first.at("region");
        std::string video_id = m.first.at("id");
        auto video_info = call_api(ctx, region, video_id, std::string("data/secure"),
                                   std::nullopt, "Trying auth token", false);
        std::optional<Value> video_extra;
        if (video_info && !video_info->is_null()) {
            video_extra = call_api(ctx, region, video_id, std::nullopt, std::nullopt,
                                   "Retrieving extra attributes", false);
        } else {
            video_info = call_api(ctx, region, video_id, std::string("data"), std::nullopt,
                                  "Trying fallback", true);
            video_extra = Value::object({});
        }
        if (!video_info) throw ExtractorError("Unable to download video data");
        std::vector<Value> formats;
        const Value* ext_streams = jget(*video_info, "extStreams");
        if (ext_streams && ext_streams->is_array()) {
            for (const auto& stream : ext_streams->as_array()) {
                auto surl = jstr(stream, "streamUrl");
                auto checked = surl ? url_or_none(*surl) : std::nullopt;
                if (!checked) continue;
                Value f = Value::object({});
                f.set("url", Value(*checked));
                auto ct = jstr(stream, "contentType");
                f.set("ext", ct ? str_or_null(mimetype2ext(ct)) : Value());
                const Value* ar = stream.find("aspectRatio");
                f.set("aspect_ratio", ar ? num_or_null(float_or_none(*ar)) : Value());
                formats.push_back(f);
            }
        }
        if (video_extra) {
            auto filesize = int_or_none(jval_or_null(video_extra->find("storageSize")));
            if (filesize) {
                for (auto& f : formats) f.set("filesize", Value(static_cast<double>(*filesize)));
            }
        }
        Value subtitles = Value::object({});
        const Value* subs = jget(*video_info, "subtitles");
        if (subs && subs->is_array()) {
            for (const auto& sub : subs->as_array()) {
                auto surl = jstr(sub, "url");
                auto checked = surl ? url_or_none(*surl) : std::nullopt;
                if (!checked) continue;
                std::string lang = jstr(sub, "lang").value_or("und");
                Value entry = Value::object({});
                entry.set("name", jval_or_null(sub.find("label")));
                entry.set("url", Value(*checked));
                Value arr = Value::array({});
                const Value* cur = subtitles.find(lang);
                if (cur && cur->is_array()) arr = *cur;
                arr.as_array().push_back(entry);
                subtitles.set(lang, arr);
            }
        }
        const Value* chats = jget(*video_info, "chats");
        if (chats && chats->is_array()) {
            Value arr = Value::array({});
            const Value* cur = subtitles.find("live_chat");
            if (cur && cur->is_array()) arr = *cur;
            for (const auto& chat : chats->as_array()) {
                auto curl = jstr(chat, "url");
                auto checked = curl ? url_or_none(*curl) : std::nullopt;
                if (!checked) continue;
                Value entry = Value::object({});
                entry.set("url", Value(*checked));
                arr.as_array().push_back(entry);
            }
            if (!arr.as_array().empty()) subtitles.set("live_chat", arr);
        }
        Value info = Value::object({});
        info.set("title", jval_or_null(video_info->find("name")));
        auto created = jstr(*video_info, "created");
        info.set("timestamp", created ? ll_or_null(parse_iso8601(*created)) : Value());
        const Value* dur = video_info->find("duration");
        info.set("duration", dur ? ll_or_null(int_or_none(*dur, 1000)) : Value());
        Value fmt_arr = Value::array({});
        for (auto& f : formats) fmt_arr.as_array().push_back(f);
        info.set("formats", fmt_arr);
        info.set("id", Value(video_id));
        info.set("subtitles", subtitles);
        return info;
    }

private:
    static std::optional<Value> call_api(ExtractContext& ctx, const std::string& region,
                                         const std::string& video_id,
                                         const std::optional<std::string>& path,
                                         const std::optional<std::string>& token,
                                         const std::string& note, bool fatal) {
        std::string url = join_nonempty(
            {std::string("https://") + region + ".bbcollab.com/collab/api/csa/recordings",
             video_id, path},
            "/");
        std::map<std::string, std::string> headers;
        if (token) headers["Authorization"] = "Bearer " + *token;
        return download_json(ctx.fetch, url, video_id, note, fatal, std::nullopt, headers);
    }
};

class BlackboardCollaborateLaunchIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "BlackboardCollaborateLaunch"; }
    std::string valid_url() const override {
        return R"(https?://[a-z]+\.bbcollab\.com/launch/(?P<id>[^/?#]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string token = match_id(url).value_or("");
        Value decoded = jwt_decode_hs256(token);
        const Value* ticket = jget(decoded, "resourceAccessTicket");
        std::string video_id;
        if (ticket) video_id = jstr(*ticket, "resourceId").value_or("");
        if (video_id.empty()) throw ExtractorError("Unable to extract video ID from token");
        auto resp = request_webpage(ctx.fetch, url, video_id);
        if (!resp) throw ExtractorError("Unable to download launch page");
        std::string redirect_url = resp->final_url;
        if (suitable(redirect_url))
            throw UnsupportedError(redirect_url);
        return url_result(redirect_url, std::string("BlackboardCollaborate"), video_id);
    }
};

void register_group10_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out) {
    auto add = [&out](InfoExtractor* ie) { out.emplace_back(ie); };
    // Registration order matters where patterns overlap: AluraIE before
    // AluraCourseIE (the course pattern prefix-matches task URLs).
    add(new AbcNewsVideoIE());
    add(new AbcNewsIE());
    add(new ABCOTVSIE());
    add(new ABCOTVSClipsIE());
    add(new AdobeTVVideoIE());
    add(new AeonCoIE());
    add(new AGalegaIE());
    add(new AlJazeeraIE());
    add(new AllocineIE());
    add(new AltCensoredIE());
    add(new AltCensoredChannelIE());
    add(new AluraIE());
    add(new AluraCourseIE());
    add(new AmadeusTVIE());
    add(new AmaraIE());
    add(new AolIE());
    add(new APAIE());
    add(new AparatIE());
    add(new AppleConnectIE());
    add(new ApplePodcastsIE());
    add(new ArcPublishingIE());
    add(new ArnesIE());
    add(new AsobiStageIE());
    add(new AtresPlayerIE());
    add(new AudiMediaIE());
    add(new AudiomackIE());
    add(new AudiomackAlbumIE());
    add(new BannedVideoIE());
    add(new BeatportIE());
    add(new BeegIE());
    add(new BioBioChileTVIE());
    add(new BitChuteIE());
    add(new BitChuteChannelIE());
    add(new BlackboardCollaborateIE());
    add(new BlackboardCollaborateLaunchIE());
}

}  // namespace ytdlp
