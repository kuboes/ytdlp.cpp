#include "extractors_group11.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <map>
#include <regex>
#include <set>
#include <string>

#include "cookies.hpp"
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
    auto add_url = [&out](const std::string& u) {
        if (!u.empty())
            out.as_array().push_back(Value::object({{"url", Value(u)}}));
    };
    // Python's json_ld also reads thumbnailUrl/thumbnailURL/thumbnail_url.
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


// ---- group11-local helpers ----

std::string rx_fatal(ExtractContext& ctx, const std::vector<std::string>& pats,
                     const std::string& text, const std::string& name) {
    auto v = ctx.search(pats, text, name);
    if (!v || !v->is_string()) throw ExtractorError("Unable to extract " + name);
    return v->as_string();
}
std::string html_rx_fatal(ExtractContext& ctx, const std::vector<std::string>& pats,
                          const std::string& text, const std::string& name) {
    SearchOpts o;
    o.fatal = true;
    auto v = html_search_regex(pats, text, name, o);
    if (!v || !v->is_string()) throw ExtractorError("Unable to extract " + name);
    return v->as_string();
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
Value fmt_array(const std::vector<Value>& fmts) {
    Value out = Value::array({});
    for (const auto& f : fmts) out.as_array().push_back(f);
    return out;
}
std::vector<std::string> str_array(const Value& v) {
    std::vector<std::string> out;
    if (!v.is_array()) return out;
    for (const auto& x : v.as_array()) {
        if (x.is_string()) out.push_back(x.as_string());
    }
    return out;
}
std::string replace_all(std::string s, const std::string& from, const std::string& to) {
    size_t pos = 0;
    while ((pos = s.find(from, pos)) != std::string::npos) {
        s.replace(pos, from.size(), to);
        pos += to.size();
    }
    return s;
}
// Python: traverse_obj(data, (..., 'key')) style — collect a string field
// from every element of an array (skipping missing/null).
std::vector<std::string> collect_str_field(const Value& arr, const std::string& key) {
    std::vector<std::string> out;
    if (!arr.is_array()) return out;
    for (const auto& el : arr.as_array()) {
        auto s = jstr(el, key);
        if (s) out.push_back(*s);
    }
    return out;
}

// Python's _search_json_ld accepts AudioObject too when no expected type
// is given (Ivoox); the copied helper only takes VideoObject.
Value search_json_ld_any(const std::string& webpage, const std::string& video_id,
                         bool fatal = true) {
    for (const auto& e : yield_json_ld(webpage, video_id)) {
        if (json_ld_is_type(e, "VideoObject") || json_ld_is_type(e, "AudioObject"))
            return json_ld_video_object(e);
    }
    if (fatal) throw ExtractorError("Unable to extract JSON-LD");
    return Value::object({});
}

}  // namespace

// ---- EUScreenIE ----

class EUScreenIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "EUScreen"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?euscreen\.eu/item\.html\?id=(?P<id>[^&?$/]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        static const char* kPayload =
            "<fsxml><screen><properties><screenId>-1</screenId></properties><capabilities "
            "id=\"1\"><properties><platform>Win32</platform><appcodename>Mozilla</appcodename>"
            "<appname>Netscape</appname><appversion>5.0 (Windows NT 10.0; Win64; x64) "
            "AppleWebKit/537.36 (KHTML, like Gecko) Chrome/94.0.4606.71 Safari/537.36</appversion>"
            "<useragent>Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like "
            "Gecko) Chrome/94.0.4606.71 Safari/537.36</useragent><cookiesenabled>true</cookiesenabled>"
            "<screenwidth>784</screenwidth><screenheight>758</screenheight><orientation>undefined</orientation>"
            "<smt_browserid>Sat, 07 Oct 2021 08:56:50 GMT</smt_browserid><smt_sessionid>1633769810758</smt_sessionid>"
            "</properties></capabilities></screen></fsxml>";
        auto args = download_webpage(
            ctx.fetch,
            "https://euscreen.eu/lou/LouServlet/domain/euscreenxl/html5application/euscreenxlitem",
            video_id, std::nullopt, true, std::string(kPayload), {},
            {{"actionlist", "itempage"}, {"id", video_id}});
        if (!args) throw ExtractorError("Unable to download webpage");
        std::string args2 = replace_all(*args, "screenid", "screenId");
        auto info_js = download_webpage(
            ctx.fetch,
            "https://euscreen.eu/lou/LouServlet/domain/euscreenxl/html5application/euscreenxlitem",
            video_id, std::nullopt, true, args2);
        if (!info_js) throw ExtractorError("Unable to download webpage");
        auto video_json_s = rx_fatal(ctx, {R"(setVideo\(({.+})\)\(\$end\$\)put)"}, *info_js, "Video JSON");
        auto video_json = parse_json_ie(video_json_s, video_id,
                                        [](const std::string& s) { return js_to_json(s); });
        auto meta_json_s = rx_fatal(ctx, {R"(setData\(({.+})\)\(\$end\$\))"}, *info_js, "Metadata JSON");
        auto meta_json = parse_json_ie(meta_json_s, video_id,
                                       [](const std::string& s) { return js_to_json(s); });
        if (!video_json || !meta_json) throw ExtractorError("Unable to extract JSON");
        Value fmts = Value::array({});
        const Value* sources = jget(*video_json, "sources");
        if (sources && sources->is_array()) {
            for (const auto& src : sources->as_array()) {
                auto u = jstr(src, "src");
                if (u) fmts.as_array().push_back(Value::object({{"url", Value(*u)}}));
            }
        }
        std::string desc = jstr(*meta_json, "summaryOriginal").value_or("") + "\n" +
                           jstr(*meta_json, "summaryEnglish").value_or("");
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("title", str_or_null(jstr(*meta_json, "originalTitle")));
        info.set("alt_title", str_or_null(jstr(*meta_json, "title")));
        auto dur = jstr(*meta_json, "duration");
        info.set("duration", dur ? num_or_null(parse_duration(*dur)) : Value());
        info.set("description", Value(desc));
        auto series = jstr(*meta_json, "series");
        auto series_en = jstr(*meta_json, "seriesEnglish");
        info.set("series", str_or_null(series ? series : series_en));
        info.set("episode", str_or_null(jstr(*meta_json, "episodeNumber")));
        info.set("uploader", str_or_null(jstr(*meta_json, "provider")));
        auto thumb = jstr(*meta_json, "screenshot");
        if (!thumb) thumb = jstr(*video_json, "screenshot");
        info.set("thumbnail", str_or_null(thumb));
        info.set("formats", fmts);
        return info;
    }
};

// ---- UkColumnIE ----

class UkColumnIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "ukcolumn"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"((?i)https?://(?:www\.)?ukcolumn\.org(/index\.php)?/(?:video|ukcolumn-news)/(?P<id>[-a-z0-9]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string display_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, display_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        SearchOpts o;
        o.warn = ctx.warn;
        auto oembed = search_regex_group(
            {R"(<iframe[^>]+src=(["\'])(?P<url>/media/oembed\?url=.+?)\1)"}, *webpage,
            "OEmbed URL", "url", o);
        if (!oembed || !oembed->is_string()) throw ExtractorError("Unable to extract OEmbed URL");
        auto oembed_url = urljoin(url, oembed->as_string());
        if (!oembed_url) throw ExtractorError("Unable to extract OEmbed URL");
        auto oembed_page = ctx.webpage(*oembed_url, display_id, true, std::string("Downloading OEmbed page"));
        if (!oembed_page) throw ExtractorError("Unable to download OEmbed page");
        auto yt = rx_opt(ctx, {R"(https?://(?:www\.)?youtube\.com/embed/([A-Za-z0-9_-]{11}))",
                              R"(https?://(?:www\.)?youtube\.com/watch\?v=([A-Za-z0-9_-]{11}))"},
                         *oembed_page, "youtube url");
        std::string video_url;
        std::string ie;
        if (yt) {
            // rx_opt returns group 1 (the id); rebuild the embed URL like the oracle.
            video_url = "https://www.youtube.com/embed/" + *yt;
            ie = "Youtube";
        } else {
            auto vm = rx_opt(ctx, {R"(https?://player\.vimeo\.com/video/(\d+))"}, *oembed_page,
                             "vimeo url");
            if (!vm) throw ExtractorError("No embedded video found");
            video_url = "https://player.vimeo.com/video/" + *vm;
            ie = "Vimeo";
        }
        auto title = og_title(ctx, *webpage);
        Value info = Value::object({});
        info.set("_type", Value("url_transparent"));
        info.set("title", str_or_null(title));
        info.set("url", Value(video_url));
        info.set("ie_key", Value(ie));
        return info;
    }
};

// ---- LearningOnScreenIE ----
// Note: Python's _real_initialize raises login-required when the
// PHPSESSID-LOS-LIVE cookie is absent; ExtractContext has no cookie
// jar, so the C++ port skips that check and extracts directly.

class LearningOnScreenIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "LearningOnScreen"; }
    std::string valid_url() const override {
        return R"(https?://learningonscreen\.ac\.uk/ondemand/index\.php/prog/(?P<id>\w+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto title = html_rx_opt(ctx, {R"(<h2[^>]*>([^<]+)</h2>)"}, *webpage, "title");
        auto date_s = html_rx_opt(ctx, {R"(<span[^>]+class="broadcast-date"[^>]*>([^<]+))"}, *webpage,
                                  "broadcast date");
        std::optional<long long> timestamp;
        if (date_s) timestamp = unified_timestamp(*date_s);
        auto dur_s = html_rx_opt(ctx, {R"(<span[^>]+class="prog-running-time"[^>]*>([^<]+))"},
                                 *webpage, "running time");
        std::optional<double> duration;
        if (dur_s) {
            auto cleaned = clean_html(dur_s);
            if (cleaned) duration = parse_duration(*cleaned);
        }
        ManifestOpts mo;
        mo.m3u8_id = "hls";
        mo.mpd_id = "dash";
        mo.headers = {{"Origin", "https://learningonscreen.ac.uk"},
                      {"Referer", "https://learningonscreen.ac.uk/"}};
        auto entries = ctx.html5_entries("https://stream.learningonscreen.ac.uk", *webpage, video_id, mo);
        if (entries.empty()) throw ExtractorError("No video found");
        Value info = Value::object({});
        if (entries.size() > 1) {
            Value arr = Value::array({});
            for (size_t i = 0; i < entries.size(); ++i) {
                Value e = entries[i];
                e.set("id", Value(video_id + "-" + std::to_string(i + 1)));
                if (title) e.set("title", Value(*title + "-" + std::to_string(i + 1)));
                if (timestamp) e.set("timestamp", Value(static_cast<double>(*timestamp)));
                arr.as_array().push_back(e);
            }
            info = playlist_result(arr, video_id, title, std::nullopt, false,
                                   Value::object({{"duration", duration ? Value(*duration) : Value()}}));
            return info;
        }
        info = entries[0];
        info.set("id", Value(video_id));
        if (title) info.set("title", Value(*title));
        if (timestamp) info.set("timestamp", Value(static_cast<double>(*timestamp)));
        if (duration) info.set("duration", Value(*duration));
        return info;
    }
};

// ---- JStreamIE ----

class JStreamIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "JStream"; }
    std::string valid_url() const override {
        return R"(jstream:(?P<host>www\d+):(?P<id>(?P<publisher>[a-z0-9]+):(?P<mid>\d+)))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto m = match_valid_url(url);
        std::string host = m.first.count("host") ? m.first.at("host") : "";
        std::string publisher = m.first.count("publisher") ? m.first.at("publisher") : "";
        std::string mid = m.first.count("mid") ? m.first.at("mid") : "";
        std::string video_id = m.first.count("id") ? m.first.at("id") : "";
        auto jsonp = ctx.webpage("https://" + publisher + ".eq.webcdn.stream.ne.jp/" + host + "/" +
                                     publisher + "/jmc_pub/eq_meta/v1/" + mid + ".jsonp",
                                 video_id, true, std::string("Requesting video info"));
        if (!jsonp) throw ExtractorError("Unable to download video info");
        // Python: _parse_jsonp('metaDataResult', ...) via _search_json.
        Value parsed = search_json(R"(\s*metaDataResult\s*\()", *jsonp, "metaDataResult", video_id);
        const Value* movie = jget(parsed, "movie");
        if (!movie) throw ExtractorError("Unable to extract movie info");
        Value subtitles = Value::object({});
        std::vector<Value> formats;
        const Value* hls = jget(*movie, "movie_list_hls");
        if (hls && hls->is_array()) {
            for (const auto& value : hls->as_array()) {
                auto text = jstr(value, "text").value_or("");
                if (text.rfind("auto", 0) != 0) continue;
                std::string m3u8_id = text.substr(4);
                if (!m3u8_id.empty() && m3u8_id[0] == '_') m3u8_id = m3u8_id.substr(1);
                auto u = jstr(value, "url");
                if (!u) continue;
                M3u8Opts o;
                o.ext = "mp4";
                if (!m3u8_id.empty()) o.m3u8_id = m3u8_id;
                auto res = ctx.m3u8_formats_and_subtitles(
                    "https://" + publisher + ".eq.webcdn.stream.ne.jp/" + host + "/" + publisher +
                        "/jmc_pub/" + *u,
                    video_id, o);
                // _merge_subtitles: merge res subtitles into subtitles.
                if (res.second.is_object()) {
                    for (const auto& kv : res.second.as_object()) {
                        subtitles.set(kv.first, kv.second);
                    }
                }
                for (auto& f : res.first) formats.push_back(f);
            }
        }
        Value fmts_v = fmt_array(formats);
        remove_duplicate_formats(fmts_v);
        formats.clear();
        for (const auto& f : fmts_v.as_array()) formats.push_back(f);
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("title", str_or_null(jstr(*movie, "title")));
        auto dur = jget(*movie, "duration");
        info.set("duration", dur ? num_or_null(float_or_none(*dur)) : Value());
        info.set("thumbnail", str_or_null(jstr(*movie, "thumbnail_url")));
        info.set("formats", fmt_array(formats));
        info.set("subtitles", subtitles);
        return info;
    }
};

// ---- LaXarxaMesIE ----
// Python keeps the login token in the class attribute _TOKEN (None until
// _perform_login runs); the C++ port mirrors it as a static so tests can
// set it the same way. Without a token, _real_extract raises login-required.

class LaXarxaMesIE : public InfoExtractor {
public:
    static std::string& token() {
        static std::string t;
        return t;
    }
    static void set_token(const std::string& t) { token() = t; }    std::string ie_key() const override { return "LaXarxaMes"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?laxarxames\.cat/(?:[^/?#]+/)*?(player|movie-details)/(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        if (token().empty()) throw ExtractorError("Login required");
        std::string body = "{\"MediaId\": " + video_id + ", \"StreamType\": \"MAIN\"}";
        auto media = download_json(ctx.fetch, "https://api.laxarxames.cat/Media/GetMediaPlayInfo",
                                   video_id, std::nullopt, true, body,
                                   {{"Authorization", "Bearer " + token()},
                                    {"X-Tenantorigin", "https://laxarxames.cat"},
                                    {"Content-Type", "application/json"}});
        if (!media) throw ExtractorError("Unable to download media info");
        auto content_url = jstr(*media, "ContentUrl");
        if (!content_url) throw ExtractorError("No video found");
        return url_result("https://players.brightcove.net/5779379807001/default_default/index.html?videoId=" +
                              *content_url,
                          std::string("BrightcoveNew"), video_id, jstr(*media, "Title"));
    }
};

// ---- PornFlipIE ----

class PornFlipIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "PornFlip"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?pornflip\.com/(?:(embed|sv|v)/)?(?P<id>[^/]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage("https://www.pornflip.com/sv/" + video_id, video_id, true,
                                   std::nullopt, {}, {{"host", "www.pornflip.com"}});
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto desc = html_rx_opt(ctx, {R"(&p\[summary\]=(.*?)\s*&p)"}, *webpage, "description");
        auto dur_s = rx_opt(ctx, {R"P("duration":\s+"([^"]+)",)P"}, *webpage, "duration");
        auto views = rx_opt(ctx, {R"P("interactionCount":\s+"([^"]+)")P"}, *webpage, "view_count");
        auto title = html_rx_opt(ctx, {R"(id="mediaPlayerTitleLink"[^>]*>(.+)</a>)"}, *webpage, "title");
        auto uploader = html_rx_opt(ctx, {R"(class="title-chanel"[^>]*>[^<]*<a[^>]*>([^<]+)<)"},
                                    *webpage, "uploader");
        auto up_date = rx_opt(ctx, {R"P("uploadDate":\s+"([^"]+)",)P"}, *webpage, "upload_date");
        auto likes = html_rx_opt(
            ctx,
            {R"(class="btn btn-up-rating[^>]*>[^<]*<i[^>]*>[^<]*</i>[^>]*<span[^>]*>[^0-9]*([0-9]+)[^<0-9]*<)"},
            *webpage, "like_count");
        auto dislikes = html_rx_opt(
            ctx,
            {R"(class="btn btn-down-rating[^>]*>[^<]*<i[^>]*>[^<]*</i>[^>]*<span[^>]*>[^0-9]*([0-9]+)[^<0-9]*<)"},
            *webpage, "dislike_count");
        auto mpd_url = rx_fatal(ctx, {R"P("([^"]+userscontent.net/dash/[0-9]+/manifest.mpd[^"]*)")P"},
                                *webpage, "mpd_url");
        mpd_url = replace_all(mpd_url, "&amp;", "&");
        ManifestOpts mo;
        mo.mpd_id = "dash";
        auto formats = ctx.mpd_formats(mpd_url, video_id, mo);
        Value info = Value::object({});
        info.set("age_limit", Value(18.0));
        info.set("description", str_or_null(desc));
        info.set("dislike_count", dislikes ? ll_or_null(int_or_none(Value(*dislikes))) : Value());
        info.set("duration", dur_s ? num_or_null(parse_duration(*dur_s)) : Value());
        info.set("formats", fmt_array(formats));
        info.set("id", Value(video_id));
        info.set("like_count", likes ? ll_or_null(int_or_none(Value(*likes))) : Value());
        info.set("timestamp", up_date ? ll_or_null(parse_iso8601(*up_date)) : Value());
        info.set("thumbnail", str_or_null(og_thumb(ctx, *webpage)));
        info.set("title", str_or_null(title));
        info.set("uploader", str_or_null(uploader));
        info.set("view_count", views ? ll_or_null(int_or_none(Value(*views))) : Value());
        return info;
    }
};

// ---- PerformGroupIE ----

class PerformGroupIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "PerformGroup"; }
    std::string valid_url() const override {
        return R"(https?://player\.performgroup\.com/eplayer(?:/eplayer\.html|\.js)#/?(?P<id>[0-9a-f]{26})\.(?P<auth_token>[0-9a-z]{26}))";
    }
    std::optional<Value> call_api(ExtractContext& ctx, const std::string& service,
                                  const std::string& auth_token, const std::string& content_id,
                                  const std::string& referer) {
        return download_json(ctx.fetch,
                             "http://ep3.performfeeds.com/ep" + service + "/" + auth_token + "/" +
                                 content_id + "/",
                             content_id, std::nullopt, true, std::nullopt,
                             {{"Referer", referer}, {"Origin", "http://player.performgroup.com"}},
                             {{"_fmt", "json"}});
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto m = match_valid_url(url);
        std::string player_id = m.first.at("id");
        std::string auth_token = m.first.at("auth_token");
        auto bootstrap = call_api(ctx, "bootstrap", auth_token, player_id, url);
        if (!bootstrap) throw ExtractorError("Unable to download bootstrap");
        const Value* video = nullptr;
        const Value* cfg = jget(*bootstrap, "config");
        const Value* ds = cfg ? jget(*cfg, "dataSource") : nullptr;
        const Value* items = ds ? jget(*ds, "sourceItems") : nullptr;
        if (items && items->is_array() && !items->as_array().empty()) {
            const Value* vids = jget(items->as_array()[0], "videos");
            if (vids && vids->is_array() && !vids->as_array().empty()) video = &vids->as_array()[0];
        }
        if (!video) throw ExtractorError("Unable to extract video");
        std::string video_id = jstr(*video, "uuid").value_or("");
        auto vod = call_api(ctx, "vod", auth_token, video_id, url);
        if (!vod) throw ExtractorError("Unable to download vod");
        const Value* media = nullptr;
        const Value* videos = jget(*vod, "videos");
        const Value* vid_arr = videos ? jget(*videos, "video") : nullptr;
        if (vid_arr && vid_arr->is_array() && !vid_arr->as_array().empty())
            media = jget(vid_arr->as_array()[0], "media");
        if (!media) throw ExtractorError("Unable to extract media");
        std::vector<Value> formats;
        const Value* hls = jget(*media, "hls");
        auto hls_url = hls ? jstr(*hls, "url") : std::nullopt;
        if (hls_url) {
            M3u8Opts o;
            o.ext = "mp4";
            o.entry_protocol = "m3u8_native";
            o.m3u8_id = "hls";
            o.fatal = false;
            for (auto& f : ctx.m3u8_formats(*hls_url, video_id, o)) formats.push_back(f);
        }
        const Value* hds = jget(*media, "hds");
        auto hds_url = hds ? jstr(*hds, "url") : std::nullopt;
        if (hds_url) {
            ManifestOpts mo;
            mo.f4m_id = "hds";
            mo.fatal = false;
            for (auto& f : ctx.f4m_formats(*hds_url + "?hdcore", video_id, mo)) formats.push_back(f);
        }
        const Value* content = jget(*media, "content");
        if (content && content->is_array()) {
            for (const auto& c : content->as_array()) {
                auto c_url = jstr(c, "url");
                if (!c_url) continue;
                auto tbr = int_or_none(jval_or_null(jget(c, "bitrate")), 1000);
                Value f = Value::object({});
                f.set("format_id", Value(join_nonempty({{"http"}, {tbr ? std::to_string(*tbr) : std::string("")}})));
                f.set("url", Value(*c_url));
                f.set("tbr", tbr ? Value(static_cast<double>(*tbr)) : Value());
                f.set("width", ll_or_null(int_or_none(jval_or_null(jget(c, "width")))));
                f.set("height", ll_or_null(int_or_none(jval_or_null(jget(c, "height")))));
                f.set("filesize", ll_or_null(int_or_none(jval_or_null(jget(c, "fileSize")))));
                f.set("vcodec", str_or_null(jstr(c, "type")));
                f.set("fps", ll_or_null(int_or_none(jval_or_null(jget(c, "videoFrameRate")))));
                f.set("vbr", ll_or_null(int_or_none(jval_or_null(jget(c, "videoRate")), 1000)));
                f.set("abr", ll_or_null(int_or_none(jval_or_null(jget(c, "audioRate")), 1000)));
                formats.push_back(f);
            }
        }
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("title", str_or_null(jstr(*video, "title")));
        info.set("description", str_or_null(jstr(*video, "description")));
        info.set("thumbnail", str_or_null(jstr(*video, "poster")));
        info.set("duration", ll_or_null(int_or_none(jval_or_null(jget(*video, "duration")))));
        info.set("timestamp", ll_or_null(int_or_none(jval_or_null(jget(*video, "publishedTime")), 1000)));
        info.set("formats", fmt_array(formats));
        return info;
    }
};

// ---- CraftsyIE ----

class CraftsyIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Craftsy"; }
    std::string valid_url() const override {
        return R"(https?://www\.craftsy\.com/class/(?P<id>[\w-]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto player = get_element_html_by_class("class-video-player", *webpage);
        Value video_data = Value::object({});
        if (player) {
            Value attrs = extract_attributes(*player);
            const Value* snap = attrs.find("wire:snapshot");
            if (snap && snap->is_string()) {
                auto parsed = parse_json_ie(snap->as_string(), video_id);
                if (parsed) {
                    const Value* data = jget(*parsed, "data");
                    if (data) video_data = *data;
                }
            }
        }
        // Python: traverse_obj(video_player, ({lambda x: get_element_text_and_html_by_tag('video-js', x)}, 1, {extract_attributes}))
        Value video_js = Value::object({});
        if (player) {
            auto pair = get_element_text_and_html_by_tag("video-js", *player);
            video_js = extract_attributes(pair.second);
        }
        bool has_access = false;
        const Value* ha = jget(video_data, "userHasAccess");
        if (ha && ha->is_bool() && ha->as_bool()) has_access = true;
        // Python traverse ('lessons', ..., ..., lambda _, v: v['video_id']):
        // two Ellipsis branches, then the lambda keeps dict values that
        // themselves contain a 'video_id' key.
        struct Lesson {
            std::string video_id;
            std::optional<std::string> title;
        };
        std::vector<Lesson> lessons;
        const Value* lessons_v = jget(video_data, "lessons");
        if (lessons_v) {
            std::vector<const Value*> sections;
            if (lessons_v->is_object()) {
                for (const auto& kv : lessons_v->as_object()) sections.push_back(&kv.second);
            } else if (lessons_v->is_array()) {
                for (const auto& el : lessons_v->as_array()) sections.push_back(&el);
            }
            for (const Value* sec : sections) {
                std::vector<const Value*> items;
                if (sec->is_array()) {
                    for (const auto& el : sec->as_array()) items.push_back(&el);
                } else if (sec->is_object()) {
                    for (const auto& kv : sec->as_object()) items.push_back(&kv.second);
                }
                for (const Value* item : items) {
                    if (!item->is_object()) continue;
                    for (const auto& kv : item->as_object()) {
                        if (kv.second.is_object()) {
                            auto vid = jstr(kv.second, "video_id");
                            if (vid) {
                                Lesson l;
                                l.video_id = *vid;
                                l.title = jstr(kv.second, "title");
                                if (!l.title) l.title = jstr(*item, "title");
                                lessons.push_back(l);
                            }
                        }
                    }
                }
            }
        }
        auto preview_id = jstr(video_js, "data-video-id");
        bool preview_in_lessons = false;
        if (preview_id) {
            for (const auto& l : lessons) {
                if (l.video_id == *preview_id) preview_in_lessons = true;
            }
        }
        if (preview_id && !preview_in_lessons) {
            if (lessons.empty() && !has_access && ctx.warn) {
                ctx.warn("Only extracting preview. For the full class, pass cookies from an account that has access.");
            }
            lessons.push_back(Lesson{*preview_id, std::nullopt});
        }
        if (lessons.empty() && !has_access) throw ExtractorError("You do not have access to this class");
        std::string account_id = jstr(video_data, "accountId").value_or("");
        if (account_id.empty()) account_id = jstr(video_js, "data-account").value_or("");
        Value entries = Value::array({});
        for (const auto& lesson : lessons) {
            entries.as_array().push_back(url_result(
                "http://players.brightcove.net/" + account_id +
                    "/default_default/index.html?videoId=" + lesson.video_id,
                std::string("BrightcoveNew"), lesson.video_id, lesson.title));
        }
        SearchOpts o;
        o.fatal = false;
        auto og_title_v = html_search_meta({"og:title", "twitter:title"}, *webpage, "title", o);
        auto og_desc_v = html_search_meta({"og:description", "description"}, *webpage, "description", o);
        return playlist_result(entries, video_id, og_title_v, og_desc_v);
    }
};

// ---- FolketingetIE ----

class FolketingetIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Folketinget"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?ft\.dk/webtv/video/[^?#]*?\.(?P<id>[0-9]+)\.aspx)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto title = og_title(ctx, *webpage);
        if (!title) throw ExtractorError("Unable to extract title");
        auto desc = html_rx_opt(
            ctx, {R"((?s)<div class="video-item-agenda"[^>]*>(.*?)<)"}, *webpage, "description");
        auto params_s = rx_fatal(
            ctx, {R"P(<embed src="http://ft\.arkena\.tv/flash/ftplayer\.swf\?([^"]+)")P"}, *webpage,
            "player params");
        auto params = parse_qs("?" + params_s);
        const auto* xml_vals = params.get("xml");
        if (!xml_vals || xml_vals->empty()) throw ExtractorError("Unable to extract XML URL");
        std::string xml_url = (*xml_vals)[0];
        auto xml_text = ctx.xml(xml_url, video_id);
        if (!xml_text) throw ExtractorError("Unable to download XML");
        auto doc = parse_xml(*xml_text);
        if (!doc) throw ExtractorError("Unable to parse XML");
        auto timestamp = parse_iso8601(doc->xpath_text({".//date"}).value_or(""));
        auto duration = parse_duration(doc->xpath_text({".//duration"}).value_or(""));
        auto width = int_or_none(Value(doc->xpath_text({".//width"}).value_or("")));
        auto height = int_or_none(Value(doc->xpath_text({".//height"}).value_or("")));
        auto views = int_or_none(Value(doc->xpath_text({".//views"}).value_or("")));
        Value fmts = Value::array({});
        for (const XmlNode* n : doc->findall_path(".//streams/stream")) {
            auto bitrate = n->attr("bitrate");
            auto u = n->xpath_text({"./url"});
            if (!u) continue;
            Value f = Value::object({});
            f.set("format_id", str_or_null(bitrate));
            f.set("url", Value(*u));
            f.set("tbr", bitrate ? ll_or_null(int_or_none(Value(*bitrate))) : Value());
            fmts.as_array().push_back(f);
        }
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("title", Value(*title));
        info.set("formats", fmts);
        info.set("description", str_or_null(desc));
        info.set("timestamp", timestamp ? Value(static_cast<double>(*timestamp)) : Value());
        info.set("width", width ? Value(static_cast<double>(*width)) : Value());
        info.set("height", height ? Value(static_cast<double>(*height)) : Value());
        info.set("duration", duration ? Value(*duration) : Value());
        info.set("view_count", views ? Value(static_cast<double>(*views)) : Value());
        return info;
    }
};

// ---- InternazionaleIE ----

class InternazionaleIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Internazionale"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?internazionale\.it/video/(?:[^/]+/)*(?P<id>[^/?#&]+))";
    }
    std::optional<std::string> data_attr(ExtractContext& ctx, const std::string& webpage,
                                         const std::string& name, bool fatal = true) {
        SearchOpts o;
        o.fatal = fatal;
        o.warn = ctx.warn;
        // Python uses (?:(?!\1).)+ (lookahead); std::regex has none, so a
        // lazy match up to the matching quote is used instead.
        std::string pat = "data-" + name + R"RE(=(["\'])(?P<value>.*?)\1)RE";
        auto v = search_regex_group({pat}, webpage, name, "value", o);
        if (!v || !v->is_string()) return std::nullopt;
        return v->as_string();
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string display_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, display_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto title = data_attr(ctx, *webpage, "video-title", false);
        if (!title) title = og_title(ctx, *webpage);
        auto video_id = data_attr(ctx, *webpage, "job-id");
        auto video_path = data_attr(ctx, *webpage, "video-path");
        auto abroad = data_attr(ctx, *webpage, "video-available_abroad", false).value_or("1");
        if (!video_id || !video_path) throw ExtractorError("Unable to extract video id");
        std::string video_base = "https://video" + std::string(abroad == "1" ? "" : "-ita") +
                                 ".internazionale.it/" + *video_path + "/" + *video_id + ".";
        M3u8Opts mo;
        mo.ext = "mp4";
        mo.entry_protocol = "m3u8_native";
        mo.m3u8_id = "hls";
        mo.fatal = false;
        auto formats = ctx.m3u8_formats(video_base + "m3u8", display_id, mo);
        ManifestOpts po;
        po.mpd_id = "dash";
        po.fatal = false;
        for (auto& f : ctx.mpd_formats(video_base + "mpd", display_id, po)) formats.push_back(f);
        SearchOpts o;
        o.fatal = false;
        auto pub = html_search_meta({"article:published_time"}, *webpage, "timestamp", o);
        std::optional<long long> timestamp;
        if (pub) timestamp = unified_timestamp(*pub);
        Value info = Value::object({});
        info.set("id", Value(*video_id));
        info.set("display_id", Value(display_id));
        info.set("title", str_or_null(title));
        info.set("thumbnail", str_or_null(og_thumb(ctx, *webpage)));
        info.set("description", str_or_null(og_desc(ctx, *webpage)));
        info.set("timestamp", timestamp ? Value(static_cast<double>(*timestamp)) : Value());
        info.set("formats", fmt_array(formats));
        return info;
    }
};

// ---- DeuxMIE / DeuxMNewsIE ----

class DeuxMIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "DeuxM"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?2m\.ma/[^/]+/replay/single/(?P<id>([\w.]{1,24})+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto resp = ctx.json("https://2m.ma/api/watchDetail/" + video_id, video_id);
        if (!resp) throw ExtractorError("Unable to download video data");
        const Value* news = nullptr;
        const Value* r = jget(*resp, "response");
        if (r) news = jget(*r, "News");
        if (!news) throw ExtractorError("Unable to extract video data");
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("title", str_or_null(jstr(*news, "titre")));
        info.set("url", str_or_null(jstr(*news, "url")));
        info.set("description", str_or_null(jstr(*news, "description")));
        auto img = jstr(*news, "image");
        info.set("thumbnail", img ? str_or_null(url_or_none(*img)) : Value());
        return info;
    }
};

class DeuxMNewsIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "DeuxMNews"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?2m\.ma/(?P<lang>\w+)/news/(?P<id>[^/#?]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto m = match_valid_url(url);
        std::string article_name = m.first.at("id");
        std::string lang = m.first.at("lang");
        auto resp = ctx.json("https://2m.ma/api/articlesByUrl?lang=" + lang + "&url=/news/" + article_name,
                             article_name);
        if (!resp) throw ExtractorError("Unable to download article data");
        const Value* article = nullptr;
        const Value* r = jget(*resp, "response");
        const Value* arr = r ? jget(*r, "article") : nullptr;
        if (arr && arr->is_array() && !arr->as_array().empty()) article = &arr->as_array()[0];
        if (!article) throw ExtractorError("Unable to extract article");
        const Value* image = jget(*article, "image");
        std::optional<std::string> video_url;
        if (image && image->is_array() && !image->as_array().empty() &&
            image->as_array()[0].is_string())
            video_url = image->as_array()[0].as_string();
        Value info = Value::object({});
        info.set("id", str_or_null(jstr(*article, "id")));
        info.set("title", str_or_null(jstr(*article, "title")));
        info.set("url", str_or_null(video_url));
        info.set("description", str_or_null(jstr(*article, "content")));
        auto cover = jstr(*article, "cover");
        info.set("thumbnail", cover ? str_or_null(url_or_none(*cover)) : Value());
        return info;
    }
};

// ---- FrancaisFacileIE ----

class FrancaisFacileIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "FrancaisFacile"; }
    std::string valid_url() const override {
        return R"(https?://francaisfacile\.rfi\.fr/[a-z]{2}/(?:actualit%C3%A9|podcasts/[^/#?]+)/(?P<id>[^/#?]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string display_id = url_unquote(match_id(url).value_or(""));
        auto webpage = ctx.webpage(url, display_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        Value data = search_json(
            R"(<script[^>]+\bdata-media-id=[^>]+\btype="application/json"[^>]*>)", *webpage,
            "audio data", display_id);
        Value info = Value::object({});
        info.set("id", jval_or_null(jget(data, "mediaId")));
        info.set("display_id", Value(display_id));
        info.set("vcodec", Value("none"));
        auto html_title = html_extract_title(*webpage);
        if (html_title) info.set("title", Value(*html_title));
        info = merge_over(info, search_json_ld(*webpage, display_id, false));
        Value trav = Value::object({});
        auto t = jstr(data, "title");
        if (t) trav.set("title", Value(*t));
        const Value* sources = jget(data, "sources");
        if (sources && sources->is_array()) {
            for (const auto& s : sources->as_array()) {
                auto u = jstr(s, "url");
                if (u) {
                    auto checked = url_or_none(*u);
                    if (checked) {
                        trav.set("url", Value(*checked));
                        break;
                    }
                }
            }
            for (const auto& s : sources->as_array()) {
                const Value* d = jget(s, "duration");
                if (d) {
                    auto f = float_or_none(*d);
                    if (f) {
                        trav.set("duration", Value(*f));
                        break;
                    }
                }
            }
        }
        info = merge_over(info, trav);
        return info;
    }
};

// ---- NTSLiveIE ----

class NTSLiveIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "nts.live"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?nts\.live/shows/[^/?#]+/episodes/(?P<id>[^/?#]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        Value data = search_json(R"(window\._REACT_STATE_\s*=)", *webpage, "react state", video_id);
        const Value* episode = jget(data, "episode");
        if (!episode) throw ExtractorError("Unable to extract episode");
        Value info = Value::object({});
        info.set("_type", Value("url_transparent"));
        const Value* sources = jget(*episode, "audio_sources");
        if (sources && sources->is_array()) {
            for (const auto& s : sources->as_array()) {
                auto u = jstr(s, "url");
                if (u) {
                    auto checked = url_or_none(*u);
                    if (checked) {
                        info.set("url", Value(*checked));
                        break;
                    }
                }
            }
        }
        info.set("title", str_or_null(jstr(*episode, "name")));
        info.set("description", str_or_null(jstr(*episode, "description")));
        Value genres = Value::array({});
        const Value* g = jget(*episode, "genres");
        if (g && g->is_array()) {
            for (const auto& el : g->as_array()) {
                auto v = jstr(el, "value");
                if (v) genres.as_array().push_back(Value(*v));
            }
        }
        info.set("genres", genres);
        auto bc = jstr(*episode, "broadcast");
        info.set("timestamp", bc ? ll_or_null(parse_iso8601(*bc)) : Value());
        auto upd = jstr(*episode, "updated");
        info.set("modified_timestamp", upd ? ll_or_null(parse_iso8601(*upd)) : Value());
        return info;
    }
};

// ---- SnapchatSpotlightIE ----

class SnapchatSpotlightIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "SnapchatSpotlight"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?snapchat\.com/spotlight/(?P<id>\w+))";
    }
    static std::optional<long long> count_or_null(const Value* v) {
        if (!v) return std::nullopt;
        auto n = int_or_none(*v);
        if (n && *n == -1) return std::nullopt;
        return n;
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        Value data = search_nextjs_data(*webpage, video_id);
        const Value* page_props = nullptr;
        const Value* props = jget(data, "props");
        if (props) page_props = jget(*props, "pageProps");
        const Value* video_data = nullptr;
        if (page_props) {
            const Value* feed = jget(*page_props, "spotlightFeed");
            const Value* stories = feed ? jget(*feed, "spotlightStories") : nullptr;
            if (stories && stories->is_array()) {
                for (const auto& story : stories->as_array()) {
                    const Value* st = jget(story, "story");
                    const Value* sid = st ? jget(*st, "storyId") : nullptr;
                    auto val = sid ? jstr(*sid, "value") : std::nullopt;
                    if (val && *val == video_id) {
                        video_data = jget(story, "metadata");
                        break;
                    }
                }
            }
        }
        if (!video_data) throw ExtractorError("Unable to extract video data");
        const Value* vm = jget(*video_data, "videoMetadata");
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("ext", Value("mp4"));
        if (vm) {
            info.set("title", str_or_null(jstr(*vm, "name")));
            info.set("description", str_or_null(jstr(*vm, "description")));
            const Value* ts = jget(*vm, "uploadDateMs");
            info.set("timestamp", ts ? num_or_null(float_or_none(*ts, 1000)) : Value());
            info.set("view_count", ll_or_null(count_or_null(jget(*vm, "viewCount"))));
            info.set("repost_count", ll_or_null(count_or_null(jget(*vm, "shareCount"))));
            auto u = jstr(*vm, "contentUrl");
            info.set("url", u ? str_or_null(url_or_none(*u)) : Value());
            info.set("width", ll_or_null(int_or_none(jval_or_null(jget(*vm, "width")))));
            info.set("height", ll_or_null(int_or_none(jval_or_null(jget(*vm, "height")))));
            const Value* dur = jget(*vm, "durationMs");
            info.set("duration", dur ? num_or_null(float_or_none(*dur, 1000)) : Value());
            auto th = jstr(*vm, "thumbnailUrl");
            info.set("thumbnail", th ? str_or_null(url_or_none(*th)) : Value());
            const Value* creator = jget(*vm, "creator");
            const Value* pc = creator ? jget(*creator, "personCreator") : nullptr;
            if (pc) {
                info.set("uploader", str_or_null(jstr(*pc, "username")));
                auto uu = jstr(*pc, "url");
                info.set("uploader_url", uu ? str_or_null(url_or_none(*uu)) : Value());
            }
        }
        auto desc = jstr(*video_data, "description");
        if (desc) info.set("description", Value(*desc));
        Value tags = Value::array({});
        const Value* ht = jget(*video_data, "hashtags");
        if (ht && ht->is_array()) {
            for (const auto& t : ht->as_array()) {
                if (t.is_string()) tags.as_array().push_back(t);
            }
        }
        info.set("tags", tags);
        const Value* eng = jget(*video_data, "engagementStats");
        if (eng) {
            info.set("view_count", ll_or_null(count_or_null(jget(*eng, "viewCount"))));
            info.set("repost_count", ll_or_null(count_or_null(jget(*eng, "shareCount"))));
        }
        return info;
    }
};

// ---- StarTrekIE ----

class StarTrekIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "startrek"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?startrek\.com(?:/en-(?:ca|un))?/videos/(?P<id>[^/?#]+))";
    }
    static std::optional<std::string> rich_text(const Value* v) {
        if (!v || !v->is_array()) return std::nullopt;
        for (const auto& el : v->as_array()) {
            auto t = jstr(el, "text");
            if (t) {
                auto cleaned = clean_html(t);
                if (cleaned) return cleaned;
            }
        }
        return std::nullopt;
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        Value data = search_nextjs_data(*webpage, video_id);
        const Value* page_props = nullptr;
        const Value* props = jget(data, "props");
        if (props) page_props = jget(*props, "pageProps");
        if (!page_props) throw ExtractorError("Unable to extract page data");
        const Value* video = jget(*page_props, "video");
        const Value* video_data = video ? jget(*video, "data") : nullptr;
        if (!video_data) throw ExtractorError("Unable to extract video data");
        auto yt_id = jstr(*video_data, "youtube_video_id");
        if (yt_id && !yt_id->empty()) return url_result(*yt_id, std::string("Youtube"), *yt_id);
        std::optional<std::string> series_id;
        const Value* sam = jget(*video_data, "series_and_movies");
        if (sam && sam->is_array()) {
            for (const auto& el : sam->as_array()) {
                const Value* som = jget(el, "series_or_movie");
                auto slug = som ? jstr(*som, "slug") : std::nullopt;
                if (slug) {
                    series_id = slug;
                    break;
                }
            }
        }
        std::optional<std::string> series;
        const Value* queried = jget(*page_props, "queried");
        const Value* header = queried ? jget(*queried, "header") : nullptr;
        const Value* tab3 = header ? jget(*header, "tab3") : nullptr;
        const Value* slices = tab3 ? jget(*tab3, "slices") : nullptr;
        if (slices && slices->is_array() && series_id) {
            for (const auto& sl : slices->as_array()) {
                const Value* items = jget(sl, "items");
                if (!items || !items->is_array()) continue;
                for (const auto& item : items->as_array()) {
                    const Value* link = jget(item, "link");
                    auto slug = link ? jstr(*link, "slug") : std::nullopt;
                    if (slug && *slug == *series_id) {
                        series = jstr(item, "link_copy");
                        break;
                    }
                }
                if (series) break;
            }
        }
        std::optional<std::string> description;
        const Value* dslices = jget(*video_data, "slices");
        if (dslices && dslices->is_array()) {
            for (const auto& sl : dslices->as_array()) {
                const Value* primary = jget(sl, "primary");
                const Value* content = primary ? jget(*primary, "content") : nullptr;
                if (content && content->is_array()) {
                    for (const auto& c : content->as_array()) {
                        auto t = jstr(c, "text");
                        if (t) {
                            description = clean_html(t);
                            break;
                        }
                    }
                }
                if (description) break;
            }
        }
        std::optional<std::string> cat;
        const Value* category = jget(*video_data, "category");
        const Value* cdata = category ? jget(*category, "data") : nullptr;
        auto cname = cdata ? jstr(*cdata, "category_name") : std::nullopt;
        if (cname) {
            std::string up = *cname;
            for (auto& ch : up) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
            cat = up;
        }
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("series", str_or_null(series));
        info.set("series_id", str_or_null(series_id));
        info.set("title", str_or_null(rich_text(jget(*video_data, "title"))));
        info.set("alt_title", str_or_null(rich_text(jget(*video_data, "subhead"))));
        Value cats = Value::array({});
        if (cat) cats.as_array().push_back(Value(*cat));
        info.set("categories", cats);
        info.set("description", str_or_null(description));
        auto pub = jstr(*video_data, "published");
        info.set("release_timestamp", pub ? ll_or_null(parse_iso8601(*pub)) : Value());
        Value subs = Value::object({});
        auto sub_file = jstr(*video_data, "legacy_subtitle_file");
        if (sub_file) {
            Value arr = Value::array({Value::object({{"url", Value(*sub_file)}})});
            subs.set("en", arr);
        }
        info.set("subtitles", subs);
        auto poster = jget(*video_data, "poster_frame");
        auto poster_url = poster ? jstr(*poster, "url") : std::nullopt;
        if (poster_url) {
            auto checked = url_or_none(*poster_url);
            info.set("thumbnail", checked ? Value(strip_query(*checked)) : Value());
        } else {
            info.set("thumbnail", Value());
        }
        auto legacy = jstr(*video_data, "legacy_video_url");
        info.set("url", legacy ? str_or_null(url_or_none(*legacy)) : Value());
        return info;
    }
};

// ---- TVAIE ----

class TVAIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "tvaplus"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?tvaplus\.ca/(?:[^/?#]+/)*[\w-]+-(?P<id>\d+)(?:$|[#?]))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string entity_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, entity_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        Value data = search_nextjs_data(*webpage, entity_id);
        const Value* page_props = nullptr;
        const Value* props = jget(data, "props");
        if (props) page_props = jget(*props, "pageProps");
        const Value* entity = page_props ? jget(*page_props, "staticEntity") : nullptr;
        if (!entity) throw ExtractorError("Unable to extract entity");
        std::string video_id = jstr(*entity, "videoId").value_or("");
        auto episode = strip_or_none(jval_or_null(jget(*entity, "name")));
        std::string bc_url = smuggle_url(
            "https://players.brightcove.net/5481942443001/default_default/index.html?videoId=" + video_id,
            Value::object({{"geo_countries", Value::array({Value("CA")})}}));
        Value extra = Value::object({});
        extra.set("id", Value(video_id));
        extra.set("title", str_or_null(episode));
        extra.set("episode", str_or_null(episode));
        extra.set("description", str_or_null(jstr(*entity, "longDescription")));
        const Value* dur = jget(*entity, "durationMillis");
        extra.set("duration", dur ? num_or_null(float_or_none(*dur, 1000)) : Value());
        const Value* known = jget(*entity, "knownEntities");
        const Value* channel = known ? jget(*known, "channel") : nullptr;
        extra.set("channel", channel ? str_or_null(jstr(*channel, "name")) : Value());
        const Value* show = known ? jget(*known, "videoShow") : nullptr;
        extra.set("series", show ? str_or_null(jstr(*show, "name")) : Value());
        auto slug = jstr(*entity, "slug");
        std::optional<long long> season_number;
        if (slug) {
            auto m = rx_opt(ctx, {R"(/s(?:ai|ea)son-(\d+)/)"}, *slug, "season number");
            if (m) season_number = int_or_none(Value(*m));
        }
        extra.set("season_number", season_number ? Value(static_cast<double>(*season_number)) : Value());
        extra.set("episode_number", ll_or_null(int_or_none(jval_or_null(jget(*entity, "episodeNumber")))));
        return url_result(bc_url, std::string("BrightcoveNew"), std::nullopt, std::nullopt, true, extra);
    }
};

// ---- TwentyThreeVideoIE ----

class TwentyThreeVideoIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "23video"; }
    std::string valid_url() const override {
        return R"(https?://(?P<domain>[^.]+\.(?:twentythree\.net|23video\.com|filmweb\.no))/v\.ihtml/player\.html\?(?P<query>.*?\bphoto(?:_|%5f)id=(?P<id>\d+).*))";
    }
    void add_common(Value& list, const Value& photo, const std::string& base_url,
                    const std::string& tmpl, const std::string& id_field,
                    const std::string& id_value) {
        std::string f_base = tmpl;
        size_t pos = f_base.find("%s");
        if (pos != std::string::npos) f_base.replace(pos, 2, id_value);
        auto path = jstr(photo, f_base + "download");
        if (!path) return;
        Value item = Value::object({});
        item.set(id_field, Value(id_value));
        item.set("url", Value(base_url + *path));
        item.set("width", ll_or_null(int_or_none(jval_or_null(jget(photo, f_base + "width")))));
        item.set("height", ll_or_null(int_or_none(jval_or_null(jget(photo, f_base + "height")))));
        item.set("filesize", ll_or_null(int_or_none(jval_or_null(jget(photo, f_base + "size")))));
        list.as_array().push_back(item);
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto m = match_valid_url(url);
        std::string domain = m.first.at("domain");
        std::string query = m.first.at("query");
        std::string photo_id = m.first.at("id");
        std::string base_url = "https://" + domain;
        auto transform = [&ctx, photo_id](const std::string& s) {
            SearchOpts o;
            o.fatal = false;
            auto v = search_regex({R"P((?s)({.+})")P"}, std::optional<std::string>(s), "photo data", o);
            if (v && v->is_string()) return v->as_string();
            return s;
        };
        auto resp = download_json(ctx.fetch, base_url + "/api/photo/list?" + query, photo_id,
                                  std::nullopt, true, std::nullopt, {}, {{"format", "json"}},
                                  transform, ctx.warn);
        if (!resp) throw ExtractorError("Unable to download photo data");
        const Value* photo = jget(*resp, "photo");
        if (!photo) throw ExtractorError("Unable to extract photo data");
        Value formats = Value::array({});
        auto audio_path = jstr(*photo, "audio_download");
        if (audio_path) {
            Value f = Value::object({});
            f.set("format_id", Value("audio"));
            f.set("url", Value(base_url + *audio_path));
            f.set("filesize", ll_or_null(int_or_none(jval_or_null(jget(*photo, "audio_size")))));
            f.set("vcodec", Value("none"));
            formats.as_array().push_back(f);
        }
        for (const char* f : {"mobile_high", "medium", "hd", "1080p", "4k"}) {
            add_common(formats, *photo, base_url, "video_%s_", "format_id", f);
        }
        Value thumbnails = Value::array({});
        for (const char* t : {"quad16", "quad50", "quad75", "quad100", "small", "portrait",
                              "standard", "medium", "large", "original"}) {
            add_common(thumbnails, *photo, base_url, "%s_", "id", t);
        }
        Value info = Value::object({});
        info.set("id", Value(photo_id));
        info.set("title", str_or_null(jstr(*photo, "title")));
        info.set("timestamp", ll_or_null(int_or_none(jval_or_null(jget(*photo, "creation_date_epoch")))));
        info.set("duration", ll_or_null(int_or_none(jval_or_null(jget(*photo, "video_length")))));
        info.set("view_count", ll_or_null(int_or_none(jval_or_null(jget(*photo, "view_count")))));
        info.set("comment_count", ll_or_null(int_or_none(jval_or_null(jget(*photo, "number_of_comments")))));
        info.set("uploader_id", str_or_null(jstr(*photo, "user_id")));
        info.set("uploader", str_or_null(jstr(*photo, "display_name")));
        info.set("thumbnails", thumbnails);
        info.set("formats", formats);
        return info;
    }
};

// ---- NewsPicksIE ----

class NewsPicksIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "NewsPicks"; }
    std::string valid_url() const override {
        return R"(https?://newspicks\.com/movie-series/(?P<id>[^?/#]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string series_id = match_id(url).value_or("");
        auto qs = parse_qs(url);
        const auto* movie_ids = qs.get("movieId");
        if (!movie_ids || movie_ids->empty()) throw ExtractorError("Unable to extract movie ID");
        std::string video_id = movie_ids->back();
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        Value data = search_nextjs_data(*webpage, video_id);
        const Value* page_props = nullptr;
        const Value* props = jget(data, "props");
        if (props) page_props = jget(*props, "pageProps");
        const Value* fragment = page_props ? jget(*page_props, "fragment") : nullptr;
        if (!fragment) throw ExtractorError("Unable to extract fragment");
        const Value* movie = jget(*fragment, "movie");
        if (!movie) throw ExtractorError("Unable to extract movie");
        auto viewable = jstr(*movie, "viewable");
        const Value* can_watch = jget(*movie, "canWatch");
        if (viewable && *viewable == "PARTIAL_FREE" && (!can_watch || !can_watch->is_bool() || !can_watch->as_bool()) && ctx.warn) {
            ctx.warn("Full video is for Premium members. Without cookies, only the preview is downloaded.");
        }
        auto m3u8_url = jstr(*movie, "movieUrl");
        if (!m3u8_url) throw ExtractorError("Unable to extract m3u8 URL");
        M3u8Opts o;
        o.ext = "mp4";
        auto res = ctx.m3u8_formats_and_subtitles(*m3u8_url, video_id, o);
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("formats", fmt_array(res.first));
        const Value* series = jget(*fragment, "series");
        info.set("series", series ? str_or_null(jstr(*series, "title")) : Value());
        info.set("series_id", Value(series_id));
        info.set("subtitles", res.second);
        info.set("title", str_or_null(jstr(*movie, "title")));
        Value cast = Value::array({});
        const Value* users = jget(*movie, "relatedUsers");
        if (users && users->is_array()) {
            for (const auto& u : users->as_array()) {
                auto name = jstr(u, "displayName");
                if (name && !name->empty()) cast.as_array().push_back(Value(*name));
            }
        }
        info.set("cast", cast);
        auto expl = jstr(*movie, "explanation");
        info.set("description", expl ? str_or_null(clean_html(expl)) : Value());
        auto on_air = jstr(*movie, "onAirStartDate");
        info.set("release_timestamp", on_air ? ll_or_null(parse_iso8601(*on_air)) : Value());
        auto thumb = jstr(*movie, "image");
        if (!thumb) thumb = jstr(*movie, "coverImageUrl");
        info.set("thumbnail", thumb ? str_or_null(url_or_none(*thumb)) : Value());
        auto pub = jstr(*movie, "published");
        info.set("timestamp", pub ? ll_or_null(parse_iso8601(*pub)) : Value());
        return info;
    }
};

// ---- IvooxIE ----

class IvooxIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Ivoox"; }
    std::string valid_url() const override {
        // Python _VALID_URL is a tuple of two patterns; they share one
        // (?P<id>) group here (duplicate named groups break PyRegex).
        return R"(https?://(?:(?:www\.)?ivoox\.com/(?:\w{2}/)?[^/?#]+_rf_|go\.ivoox\.com/rf/)(?P<id>[0-9]+)(?:_1\.html)?)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string media_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, media_id, false);
        Value data = Value::object({});
        if (webpage) {
            Value nuxt = search_nuxt_data(*webpage, media_id, "__NUXT__", false, ctx.warn);
            const Value* d = jget(nuxt, "data");
            if (d) {
                const Value* audio = jget(*d, "audio");
                if (audio) data = *audio;
            }
        }
        auto direct = ctx.json("https://vcore-web.ivoox.com/v1/public/audios/" + media_id +
                                   "/download-url",
                               media_id, false, std::string("Fetching direct download link"), {},
                               {{"Referer", url}});
        std::vector<std::string> paths;
        if (direct) {
            const Value* dd = jget(*direct, "data");
            auto dl = dd ? jstr(*dd, "downloadUrl") : std::nullopt;
            if (dl) paths.push_back(*dl);
        }
        for (const char* key : {"downloadUrl", "mediaUrl"}) {
            auto p = jstr(data, key);
            if (p) paths.push_back(*p);
        }
        std::sort(paths.begin(), paths.end());
        paths.erase(std::unique(paths.begin(), paths.end()), paths.end());
        Value formats = Value::array({});
        for (const auto& path : paths) {
            auto joined = urljoin("https://ivoox.com", path);
            if (!joined) continue;
            Value f = Value::object({});
            f.set("url", Value(*joined));
            Value headers = Value::object({{"Referer", Value(url)}});
            f.set("http_headers", headers);
            formats.as_array().push_back(f);
        }
        Value info = Value::object({});
        info.set("id", Value(media_id));
        info.set("formats", formats);
        // Python's json_ld sets vcodec 'none' for AudioObject.
        info.set("vcodec", Value("none"));
        if (webpage) {
            info.set("uploader", str_or_null(html_rx_opt(
                ctx, {R"P(data-prm-author="([^"]+)")P"}, *webpage, "author")));
            auto ts_s = html_rx_opt(ctx, {R"P(data-prm-pubdate="([^"]+)")P"}, *webpage, "timestamp");
            info.set("timestamp", ts_s ? ll_or_null(parse_iso8601(*ts_s)) : Value());
            info.set("channel", str_or_null(html_rx_opt(
                ctx, {R"P(data-prm-podname="([^"]+)")P"}, *webpage, "channel")));
            info.set("title", str_or_null(html_rx_opt(
                ctx, {R"P(data-prm-title="([^"]+)")P"}, *webpage, "title")));
            info.set("thumbnail", str_or_null(og_thumb(ctx, *webpage)));
            info.set("description", str_or_null(og_desc(ctx, *webpage)));
            info = merge_over(info, search_json_ld_any(*webpage, media_id, false));
        }
        Value trav = Value::object({});
        auto t = jstr(data, "title");
        if (t) trav.set("title", Value(*t));
        auto desc = jstr(data, "description");
        if (desc) trav.set("description", Value(*desc));
        auto thumb = jstr(data, "image");
        if (thumb) {
            auto checked = url_or_none(*thumb);
            if (checked) trav.set("thumbnail", Value(*checked));
        }
        auto up_date = jstr(data, "uploadDate");
        if (up_date) {
            auto ts = parse_iso8601(*up_date, ' ');
            if (ts) trav.set("timestamp", Value(static_cast<double>(*ts)));
        }
        trav.set("duration", ll_or_null(int_or_none(jval_or_null(jget(data, "duration")))));
        Value tags = Value::array({});
        const Value* tags_v = jget(data, "tags");
        if (tags_v && tags_v->is_array()) {
            for (const auto& tag : tags_v->as_array()) {
                auto name = jstr(tag, "name");
                if (name) tags.as_array().push_back(Value(*name));
            }
        }
        if (!tags.as_array().empty()) trav.set("tags", tags);
        info = merge_over(info, trav);
        return info;
    }
};

// ---- TV24UAVideoIE ----

class TV24UAVideoIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "24tv.ua"; }
    std::string valid_url() const override {
        return R"(https?://24tv\.ua/news/showPlayer\.do.*?(?:\?|&)objectId=(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        std::vector<Value> formats;
        Value subtitles = Value::object({});
        auto matches = findall_regex(R"(vPlayConfig\.sources\s*=\s*(?P<json>\[{\s*(?s:.+?)\s*}]))", *webpage);
        for (const auto& m : matches) {
            if (m.size() < 2) continue;
            auto sources = parse_json_ie(m[1], video_id,
                                         [](const std::string& s) { return js_to_json(s); }, false,
                                         "", true, ctx.warn);
            if (!sources || !sources->is_array()) continue;
            for (const auto& source : sources->as_array()) {
                auto src = jstr(source, "src");
                if (!src) continue;
                auto type = jstr(source, "type");
                auto ext = type ? mimetype2ext(*type) : std::nullopt;
                if (ext && *ext == "m3u8") {
                    auto res = ctx.m3u8_formats_and_subtitles(*src, video_id);
                    for (auto& f : res.first) formats.push_back(f);
                    if (res.second.is_object()) {
                        for (const auto& kv : res.second.as_object()) subtitles.set(kv.first, kv.second);
                    }
                } else {
                    Value f = Value::object({});
                    f.set("url", Value(*src));
                    f.set("ext", str_or_null(determine_ext(*src)));
                    formats.push_back(f);
                }
            }
        }
        Value thumb_v = search_json(R"(var\s*vPlayConfig\s*=)", *webpage, "thumbnail", video_id,
                                    "", R"({(?s:.+)})", false, Value(),
                                    [](const std::string& s) { return js_to_json(s); }, ctx.warn);
        std::optional<std::string> thumbnail;
        if (thumb_v.is_object()) thumbnail = jstr(thumb_v, "poster");
        if (!thumbnail) thumbnail = og_thumb(ctx, *webpage);
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("formats", fmt_array(formats));
        info.set("subtitles", subtitles);
        info.set("thumbnail", str_or_null(thumbnail));
        auto title = generic_title("", *webpage);
        info.set("title", str_or_null(title));
        info.set("description", str_or_null(og_desc(ctx, *webpage)));
        return info;
    }
};

// ---- CroatianFilmIE ----

class CroatianFilmIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "croatian.film"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?croatian\.film/[a-z]{2}/[^/?#]+/(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string display_id = match_id(url).value_or("");
        auto api_data = ctx.json("https://api.croatian.film/api/videos/" + display_id, display_id);
        if (!api_data) throw ExtractorError("Unable to download video data");
        const Value* errors = jget(*api_data, "errors");
        if (errors && errors->is_array() && !errors->as_array().empty()) {
            std::vector<std::string> codes = collect_str_field(*errors, "code");
            bool geo = false;
            for (const auto& c : codes) {
                if (c == "INVALID_COUNTRY") geo = true;
            }
            if (geo) throw ExtractorError("Geo-restricted content");
            std::vector<std::string> details;
            for (const auto& e : errors->as_array()) {
                auto d = jstr(e, "details");
                if (d) details.push_back(*d);
            }
            if (details.empty()) details = codes;
            std::string msg;
            for (size_t i = 0; i < details.size(); ++i) {
                if (i) msg += "; ";
                msg += details[i];
            }
            throw ExtractorError(msg);
        }
        const Value* video = jget(*api_data, "video");
        auto vimeo_url = video ? jstr(*video, "vimeoURL") : std::nullopt;
        if (!vimeo_url) throw ExtractorError("Unable to extract vimeo URL");
        auto vimeo_id = rx_fatal(ctx, {R"(/videos/(\d+))"}, *vimeo_url, "vimeo ID");
        std::string vimeo_page = "https://player.vimeo.com/video/" + vimeo_id;
        return url_result(smuggle_url(vimeo_page, Value::object({{"referer", Value(url)}})),
                          std::string("Vimeo"), vimeo_id);
    }
};

// ---- MyVideoGeIE ----

class MyVideoGeIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "MyVideoGe"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?myvideo\.ge/v/(?P<id>[0-9]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto title = og_title(ctx, *webpage);
        if (!title) {
            auto t = get_element_by_class("my_video_title", *webpage);
            if (t) {
                auto cleaned = clean_html(t);
                if (cleaned) title = cleaned;
            }
        }
        if (!title) {
            title = html_rx_opt(ctx, {R"(<title\b[^>]*>([^<]+)</title\b)"}, *webpage, "title");
        }
        Value sources = Value::array({});
        auto sources_s = rx_opt(ctx,
                                {R"((?s)jwplayer\s*\(\s*['"]mvplayer['"]\s*\)\s*\.\s*setup\s*\(.*?\bsources\s*:\s*(\[.*?\])\s*[,});])"},
                                *webpage, "jwplayer sources");
        if (sources_s) {
            auto parsed = parse_json_ie(*sources_s, video_id,
                                        [](const std::string& s) { return js_to_json(s); }, false);
            if (parsed) sources = *parsed;
        }
        Value jw = parse_jwplayer_data(Value::object({{"sources", sources}}), video_id, false,
                                       std::nullopt, std::nullopt, std::nullopt, ctx.manifests);
        std::vector<Value> formats;
        const Value* fmts = jw.find("formats");
        if (fmts && fmts->is_array()) formats = fmts->as_array();
        // qualities(('SD', 'HD')): SD -> 0, HD -> 1.
        for (auto& f : formats) {
            auto fid = jstr(f, "format_id");
            if (fid) {
                if (*fid == "SD") f.set("quality", Value(0.0));
                else if (*fid == "HD") f.set("quality", Value(1.0));
            }
        }
        auto desc = og_desc(ctx, *webpage);
        if (!desc) {
            auto d = get_element_by_id("long_desc_holder", *webpage);
            if (d) desc = d;
        }
        if (!desc) {
            SearchOpts o;
            o.fatal = false;
            desc = html_search_meta({"description"}, *webpage, "description", o);
        }
        auto uploader = html_rx_opt(ctx, {R"(<a[^>]+class="mv_user_name"[^>]*>([^<]+)<)"}, *webpage,
                                    "uploader");
        std::optional<std::string> upload_date;
        auto date_el = get_element_by_class("mv_vid_upl_date", *webpage);
        if (date_el) {
            static const std::vector<std::string> kKa = {"იანვარი", "თებერვალი", "მარტი", "აპრილი",
                                                         "მაისი", "ივნისი", "ივლისი", "აგვისტო",
                                                         "სექტემბერი", "ოქტომბერი", "ნოემბერი", "დეკემბერი"};
            static const std::vector<std::string> kEn = {"January", "February", "March", "April",
                                                         "May", "June", "July", "August", "September",
                                                         "October", "November", "December"};
            std::string translated = *date_el;
            for (size_t i = 0; i < kKa.size(); ++i) translated = replace_all(translated, kKa[i], kEn[i]);
            upload_date = unified_strdate(translated);
        }
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("title", str_or_null(title));
        info.set("description", str_or_null(desc));
        info.set("uploader", str_or_null(uploader));
        info.set("formats", fmt_array(formats));
        info.set("thumbnail", str_or_null(og_thumb(ctx, *webpage)));
        info.set("upload_date", str_or_null(upload_date));
        auto views = get_element_by_class("mv_vid_views", *webpage);
        info.set("view_count", views ? ll_or_null(int_or_none(Value(*views))) : Value());
        auto likes = get_element_by_id("likes_count", *webpage);
        info.set("like_count", likes ? ll_or_null(int_or_none(Value(*likes))) : Value());
        auto dislikes = get_element_by_id("dislikes_count", *webpage);
        info.set("dislike_count", dislikes ? ll_or_null(int_or_none(Value(*dislikes))) : Value());
        return info;
    }
};

// ---- FifaIE ----

class FifaIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Fifa"; }
    std::string valid_url() const override {
        return R"(https?://www\.fifa\.com/fifaplus/\w{2}/watch/([^#?]+/)?(?P<id>\w+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto preconnect = rx_fatal(
            ctx, {R"P(<link\b[^>]+\brel\s*=\s*"preconnect"[^>]+href\s*=\s*"([^"]+)")P"}, *webpage,
            "Preconnect Link");
        auto details = ctx.json(preconnect + "/sections/videoDetails/" + video_id, video_id, false,
                                std::string("Downloading Video Details"));
        auto preplay_resp = ctx.json(preconnect + "/videoPlayerData/" + video_id, video_id, true,
                                     std::string("Downloading Preplay Parameters"));
        if (!preplay_resp) throw ExtractorError("Unable to download preplay parameters");
        const Value* preplay = jget(*preplay_resp, "preplayParameters");
        if (!preplay) throw ExtractorError("Unable to extract preplay parameters");
        std::string content_url = "https://content.uplynk.com/preplay/" +
                                  jstr(*preplay, "contentId").value_or("") + "/multiple.json?" +
                                  jstr(*preplay, "queryStr").value_or("") + "&sig=" +
                                  jstr(*preplay, "signature").value_or("");
        auto content = ctx.json(content_url, video_id, true, std::string("Downloading Content Data"));
        if (!content) throw ExtractorError("Unable to download content data");
        auto play_url = jstr(*content, "playURL");
        if (!play_url) throw ExtractorError("Unable to extract play URL");
        auto res = ctx.m3u8_formats_and_subtitles(*play_url, video_id);
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("title", details ? str_or_null(jstr(*details, "title")) : Value());
        info.set("description", details ? str_or_null(jstr(*details, "description")) : Value());
        info.set("duration", details ? ll_or_null(int_or_none(jval_or_null(jget(*details, "duration")))) : Value());
        std::optional<long long> rel;
        if (details) {
            auto d = jstr(*details, "dateOfRelease");
            if (d) rel = unified_timestamp(*d);
        }
        info.set("release_timestamp", rel ? Value(static_cast<double>(*rel)) : Value());
        Value cats = Value::array({});
        if (details) {
            for (const char* k : {"videoCategory", "videoSubcategory"}) {
                auto c = jstr(*details, k);
                if (c && !c->empty()) cats.as_array().push_back(Value(*c));
            }
        }
        info.set("categories", cats);
        const Value* bg = details ? jget(*details, "backgroundImage") : nullptr;
        info.set("thumbnail", bg ? str_or_null(jstr(*bg, "src")) : Value());
        info.set("formats", fmt_array(res.first));
        info.set("subtitles", res.second);
        return info;
    }
};

// ---- GabIE ----

class GabIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Gab"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?gab\.com/[^/]+/posts/(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string post_id = match_id(url).value_or("");
        auto json_data = ctx.json("https://gab.com/api/v1/statuses/" + post_id, post_id);
        if (!json_data) throw ExtractorError("Unable to download post data");
        Value entries = Value::array({});
        const Value* media_arr = jget(*json_data, "media_attachments");
        const Value* account = jget(*json_data, "account");
        if (media_arr && media_arr->is_array()) {
            int idx = 0;
            for (const auto& media : media_arr->as_array()) {
                auto type = jstr(media, "type");
                if (!type || (*type != "video" && *type != "gifv")) {
                    idx++;
                    continue;
                }
                const Value* meta = jget(media, "meta");
                Value meta_v = meta ? *meta : Value::object({});
                auto audio_encode = jstr(meta_v, "audio_encode");
                auto codecs = audio_encode ? parse_codecs(*audio_encode) : ParseCodecsResult{};
                auto audio_bitrate = jstr(meta_v, "audio_bitrate");
                std::optional<long long> asr;
                if (audio_bitrate) {
                    size_t sp = audio_bitrate->find(' ');
                    std::string first = sp == std::string::npos ? *audio_bitrate
                                                                : audio_bitrate->substr(0, sp);
                    asr = int_or_none(Value(first));
                }
                Value formats = Value::array({});
                const Value* orig = jget(meta_v, "original");
                const Value* playable = jget(meta_v, "playable");
                std::vector<std::pair<std::optional<std::string>, const Value*>> pairs = {
                    {jstr(media, "url"), orig}, {jstr(media, "source_mp4"), playable}};
                for (const auto& pr : pairs) {
                    if (!pr.first) continue;
                    Value f = Value::object({});
                    f.set("url", Value(*pr.first));
                    if (pr.second) {
                        f.set("width", ll_or_null(int_or_none(jval_or_null(jget(*pr.second, "width")))));
                        f.set("height", ll_or_null(int_or_none(jval_or_null(jget(*pr.second, "height")))));
                        f.set("tbr", ll_or_null(int_or_none(jval_or_null(jget(*pr.second, "bitrate")), 1000)));
                    }
                    f.set("acodec", str_or_null(codecs.acodec));
                    f.set("asr", asr ? Value(static_cast<double>(*asr)) : Value());
                    auto fps = jget(meta_v, "fps");
                    f.set("fps", fps ? Value(fps->as_number()) : Value());
                    formats.as_array().push_back(f);
                }
                Value entry = Value::object({});
                entry.set("id", Value(post_id + "-" + std::to_string(idx)));
                std::string title = (account ? jstr(*account, "display_name").value_or("") : "") + " on Gab";
                entry.set("title", Value(title));
                auto created = jstr(*json_data, "created_at");
                entry.set("timestamp", created ? ll_or_null(unified_timestamp(*created)) : Value());
                entry.set("formats", formats);
                auto content = jstr(*json_data, "content");
                entry.set("description", content ? str_or_null(clean_html(content)) : Value());
                const Value* duration_v = jget(meta_v, "duration");
                std::optional<double> duration;
                if (duration_v && !duration_v->is_null()) {
                    auto d = float_or_none(*duration_v);
                    if (d) duration = d;
                }
                if (!duration) {
                    auto len = jstr(meta_v, "length");
                    if (len) duration = parse_duration(*len);
                }
                entry.set("duration", duration ? Value(*duration) : Value());
                entry.set("like_count", ll_or_null(int_or_none(jval_or_null(jget(*json_data, "favourites_count")))));
                entry.set("comment_count", ll_or_null(int_or_none(jval_or_null(jget(*json_data, "replies_count")))));
                entry.set("repost_count", ll_or_null(int_or_none(jval_or_null(jget(*json_data, "reblogs_count")))));
                entry.set("uploader", account ? str_or_null(jstr(*account, "username")) : Value());
                entry.set("uploader_id", account ? str_or_null(jstr(*account, "id")) : Value());
                entry.set("uploader_url", account ? str_or_null(jstr(*account, "url")) : Value());
                entries.as_array().push_back(entry);
                idx++;
            }
        }
        if (entries.as_array().size() > 1) return playlist_result(entries, post_id);
        if (entries.as_array().empty()) throw ExtractorError("No video attachments found");
        return entries.as_array()[0];
    }
};

// ---- PornotubeIE ----

class PornotubeIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Pornotube"; }
    std::string valid_url() const override {
        return R"(https?://(?:\w+\.)?pornotube\.com/(?:[^?#]*?)/video/(?P<id>[0-9]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto token_resp = download_json(
            ctx.fetch, "https://api.aebn.net/auth/v2/origins/authenticate", video_id,
            std::string("Downloading token"), true,
            std::string("{\"credentials\": \"Clip Application\"}"),
            {{"Content-Type", "application/json"}, {"Origin", "http://www.pornotube.com"}});
        if (!token_resp) throw ExtractorError("Unable to download token");
        std::string token = jstr(*token_resp, "tokenKey").value_or("");
        auto delivery = download_json(ctx.fetch,
                                      "https://api.aebn.net/delivery/v1/clips/" + video_id + "/MP4",
                                      video_id, std::string("Downloading delivery information"), true,
                                      std::nullopt, {{"Authorization", token}});
        if (!delivery) throw ExtractorError("Unable to download delivery information");
        std::string video_url = jstr(*delivery, "mediaUrl").value_or("");
        const char* fields =
            "title,description,startSecond,endSecond,publishDate,studios{name},categories{name},"
            "movieId,primaryImageNumber";
        auto info_resp = download_json(
            ctx.fetch,
            "https://api.aebn.net/content/v2/clips/" + video_id + "?fields=" + fields, video_id,
            std::string("Downloading metadata"), true, std::nullopt, {{"Authorization", token}});
        if (!info_resp) throw ExtractorError("Unable to download metadata");
        Value info_v = *info_resp;
        if (info_v.is_array() && !info_v.as_array().empty()) info_v = info_v.as_array()[0];
        std::optional<long long> start = int_or_none(jval_or_null(jget(info_v, "startSecond")));
        std::optional<long long> end = int_or_none(jval_or_null(jget(info_v, "endSecond")));
        std::optional<long long> duration;
        if (start && end) duration = *end - *start;
        std::optional<std::string> uploader;
        const Value* studios = jget(info_v, "studios");
        if (studios && studios->is_array() && !studios->as_array().empty())
            uploader = jstr(studios->as_array()[0], "name");
        std::optional<std::string> movie_id = jstr(info_v, "movieId");
        auto primary = int_or_none(jval_or_null(jget(info_v, "primaryImageNumber")));
        std::optional<std::string> thumbnail;
        if (movie_id && primary) {
            char buf[256];
            std::snprintf(buf, sizeof(buf), "http://pic.aebn.net/dis/t/%s/%s_%08lld.jpg",
                          movie_id->c_str(), movie_id->c_str(), *primary);
            thumbnail = buf;
        }
        Value cats = Value::array({});
        const Value* categories = jget(info_v, "categories");
        if (categories && categories->is_array()) {
            for (const auto& c : categories->as_array()) {
                auto name = jstr(c, "name");
                if (name) cats.as_array().push_back(Value(*name));
            }
        }
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("url", Value(video_url));
        info.set("title", str_or_null(jstr(info_v, "title")));
        info.set("description", str_or_null(jstr(info_v, "description")));
        info.set("duration", duration ? Value(static_cast<double>(*duration)) : Value());
        info.set("timestamp", ll_or_null(int_or_none(jval_or_null(jget(info_v, "publishDate")), 1000)));
        info.set("uploader", str_or_null(uploader));
        info.set("thumbnail", str_or_null(thumbnail));
        info.set("categories", cats);
        info.set("age_limit", Value(18.0));
        return info;
    }
};

// ---- ToggoIE ----
// Note: Python extracts the Brightcove video inline via the downloader
// (get_info_extractor('BrightcoveNew').extract(...)); BrightcoveNew is
// not ported, so the C++ port returns the Brightcove URL as a
// url_transparent result with Toggo's own metadata, like the other
// Brightcove url_transparent ports in earlier groups.

class ToggoIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "toggo"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?toggo\.de/(?:toggolino/)?[^/?#]+/(?:folge|video)/(?P<id>[^/?#]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string display_id = match_id(url).value_or("");
        auto resp = ctx.json("https://production-n.toggo.de/api/assetstore/vod/asset/" + display_id,
                             display_id);
        if (!resp) throw ExtractorError("Unable to download asset data");
        const Value* data = jget(*resp, "data");
        if (!data) throw ExtractorError("Unable to extract asset data");
        std::optional<std::string> brightcove_id;
        const Value* fields = jget(*data, "custom_fields");
        if (fields && fields->is_array()) {
            for (const auto& f : fields->as_array()) {
                auto key = jstr(f, "key");
                if (key && *key == "video-cloud-id") brightcove_id = jstr(f, "value");
            }
        }
        if (!brightcove_id) throw ExtractorError("Unable to extract Brightcove ID");
        Value thumbnails = Value::array({});
        const Value* images = jget(*data, "images");
        if (images && images->is_object()) {
            for (const auto& kv : images->as_object()) {
                if (!kv.second.is_string()) continue;
                Value t = Value::object({});
                t.set("id", Value(kv.first));
                t.set("url", kv.second);
                auto qs = parse_qs(kv.second.as_string());
                const auto* w = qs.get("width");
                if (w && !w->empty()) t.set("width", ll_or_null(int_or_none(Value((*w)[0]))));
                thumbnails.as_array().push_back(t);
            }
        }
        Value extra = Value::object({});
        extra.set("id", str_or_null(jstr(*data, "id")));
        extra.set("display_id", Value(display_id));
        extra.set("title", str_or_null(jstr(*data, "title")));
        extra.set("language", str_or_null(jstr(*data, "language")));
        extra.set("thumbnails", thumbnails);
        extra.set("description", str_or_null(jstr(*data, "description")));
        extra.set("release_timestamp", ll_or_null(int_or_none(jval_or_null(jget(*data, "earliest_start_date")))));
        extra.set("series", str_or_null(jstr(*data, "series_title")));
        extra.set("season", str_or_null(jstr(*data, "season_title")));
        extra.set("season_number", ll_or_null(int_or_none(jval_or_null(jget(*data, "season_no")))));
        extra.set("season_id", str_or_null(jstr(*data, "season_id")));
        extra.set("episode", str_or_null(jstr(*data, "title")));
        extra.set("episode_number", ll_or_null(int_or_none(jval_or_null(jget(*data, "episode_no")))));
        extra.set("episode_id", str_or_null(jstr(*data, "id")));
        return url_result("http://players.brightcove.net/6057955896001/default_default/index.html?videoId=" +
                              *brightcove_id,
                          std::string("BrightcoveNew"), std::nullopt, std::nullopt, true, extra);
    }
};

// ---- TVNoeIE ----

class TVNoeIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "tvnoe"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?tvnoe\.cz/porad/(?P<id>[\w-]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        Value player = search_json(R"(var\s+INIT_PLAYER\s*=)", *webpage, "init player", video_id,
                                   "", R"({(?s:.+)})", true, std::nullopt,
                                   [](const std::string& s) { return js_to_json(s); }, ctx.warn);
        std::vector<Value> formats;
        // Python traverse ('tracks', ..., lambda _, v: url_or_none(v['src'])):
        // the lambda keeps dict values that themselves carry a 'src'.
        const Value* tracks = jget(player, "tracks");
        if (tracks && tracks->is_array()) {
            for (const auto& track : tracks->as_array()) {
                if (!track.is_object()) continue;
                for (const auto& kv : track.as_object()) {
                    if (!kv.second.is_object()) continue;
                    auto src = jstr(kv.second, "src");
                    if (!src) continue;
                    auto checked = url_or_none(*src);
                    if (!checked) continue;
                    auto type = jstr(kv.second, "type");
                    auto ext = type ? mimetype2ext(*type) : std::nullopt;
                    if (ext && *ext == "m3u8") {
                        M3u8Opts o;
                        o.ext = "mp4";
                        o.m3u8_id = "hls";
                        o.fatal = false;
                        for (auto& f : ctx.m3u8_formats(*checked, video_id, o)) formats.push_back(f);
                    } else if (ext && *ext == "mpd") {
                        ManifestOpts mo;
                        mo.mpd_id = "dash";
                        mo.fatal = false;
                        for (auto& f : ctx.mpd_formats(*checked, video_id, mo)) formats.push_back(f);
                    } else if (ctx.warn) {
                        ctx.warn("Unsupported stream type: " + ext.value_or(""));
                    }
                }
            }
        }
        auto desc = html_rx_opt(ctx, {R"(<p\s+class="">(.+?)</p>)"}, *webpage, "description");
        auto title = html_rx_opt(ctx, {R"(<h2[^>]*>([^<]+)</h2>)"}, *webpage, "title");
        if (title) {
            auto cleaned = clean_html(title);
            if (cleaned) title = cleaned;
        }
        auto series = html_rx_opt(ctx, {R"(<h1[^>]*>([^<]+)</h1>)"}, *webpage, "series");
        if (series) {
            auto cleaned = clean_html(series);
            if (cleaned) series = cleaned;
        }
        std::optional<std::string> release_date;
        auto date_m = rx_opt(ctx, {R"(Premiéra:\s*(\d{1,2}\.\d{1,2}\.\d{4}))"}, *webpage, "premiere");
        if (date_m) release_date = unified_strdate(*date_m);
        std::optional<std::string> thumbnail;
        auto player_el = get_element_by_id("player-live", *webpage);
        if (player_el) {
            // get_element_by_id returns the element's inner content; the
            // poster attribute lives on the tag itself, so re-scan the page.
            auto poster = rx_opt(ctx, {R"P(<[^>]+id="player-live"[^>]+poster="([^"]+)")P"}, *webpage,
                                 "poster");
            if (poster) {
                auto joined = urljoin("https://www.tvnoe.cz/", *poster);
                if (joined) thumbnail = joined;
            }
        }
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("description", desc ? str_or_null(clean_html(desc)) : Value());
        info.set("formats", fmt_array(formats));
        info.set("title", str_or_null(title));
        info.set("release_date", str_or_null(release_date));
        info.set("series", str_or_null(series));
        info.set("thumbnail", str_or_null(thumbnail));
        return info;
    }
};

// ---- GMANetworkVideoIE ----

class GMANetworkVideoIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "GMANetworkVideo"; }
    std::string valid_url() const override {
        return R"(https?://(?:www)\.gmanetwork\.com/(?:\w+/){3}(?P<id>\d+)/(?P<display_id>[\w-]+)/video)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto m = match_valid_url(url);
        std::string content_id = m.first.at("id");
        std::string display_id = m.first.at("display_id");
        auto webpage = ctx.webpage(url, display_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto yt_id = rx_opt(ctx, {R"(var\s*YOUTUBE_VIDEO\s*=\s*['"]+(?P<yt_id>[\w-]+))"}, *webpage,
                            "youtube_id");
        if (yt_id) return url_result(*yt_id, std::string("Youtube"), *yt_id);
        auto network_url = rx_fatal(ctx, {R"(NETWORK_URL\s*=\s*['"](?P<url>[^'"]+))"}, *webpage,
                                    "network_url");
        auto json_data = ctx.json(network_url + "api/data/content/video/" + content_id, display_id);
        if (!json_data) throw ExtractorError("Unable to download video data");
        auto video_file = jstr(*json_data, "video_file");
        if (video_file) return url_result(*video_file, std::string("Youtube"), *video_file);
        auto dm_file = jstr(*json_data, "dailymotion_file");
        if (!dm_file) throw ExtractorError("Unable to extract video file");
        return url_result(*dm_file, std::string("Dailymotion"), *dm_file);
    }
};

// ---- IxiguaIE ----

class IxiguaIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Ixigua"; }
    std::string valid_url() const override {
        return R"(https?://(?:\w+\.)?ixigua\.com/(?:video/)?(?P<id>\d+).+)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto js_data = get_element_by_id("SSR_HYDRATED_DATA", *webpage);
        if (!js_data) throw ExtractorError("Cookies (not necessarily logged in) are needed");
        std::string cleaned = replace_all(*js_data, "window._SSR_HYDRATED_DATA=", "");
        auto parsed = parse_json_ie(cleaned, video_id,
                                    [](const std::string& s) { return js_to_json(s); });
        if (!parsed) throw ExtractorError("Unable to extract JSON data");
        const Value* json_data = parsed ? &*parsed : nullptr;
        const Value* any_video = json_data ? jget(*json_data, "anyVideo") : nullptr;
        const Value* gid = any_video ? jget(*any_video, "gidInformation") : nullptr;
        const Value* packer = gid ? jget(*gid, "packerData") : nullptr;
        const Value* video = packer ? jget(*packer, "video") : nullptr;
        if (!video) throw ExtractorError("Unable to extract video data");
        const Value* resource = jget(*video, "videoResource");
        Value formats = Value::array({});
        if (resource) {
            auto add_media = [&](const Value& list, const Value& override_v) {
                if (!list.is_array()) return;
                for (const auto& media : list.as_array()) {
                    const Value* main_url = jget(media, "main_url");
                    if (!main_url || !main_url->is_string()) continue;
                    std::string decoded;
                    try {
                        decoded = base64_decode_str(main_url->as_string());
                    } catch (...) {
                        continue;
                    }
                    Value f = Value::object({});
                    f.set("url", Value(decoded));
                    f.set("width", ll_or_null(int_or_none(jval_or_null(jget(media, "vwidth")))));
                    f.set("height", ll_or_null(int_or_none(jval_or_null(jget(media, "vheight")))));
                    f.set("fps", ll_or_null(int_or_none(jval_or_null(jget(media, "fps")))));
                    f.set("vcodec", str_or_null(jstr(media, "codec_type")));
                    f.set("format_id", str_or_null(jstr(media, "quality_type")));
                    f.set("filesize", ll_or_null(int_or_none(jval_or_null(jget(media, "size")))));
                    f.set("ext", Value("mp4"));
                    if (override_v.is_object()) {
                        for (const auto& kv : override_v.as_object()) f.set(kv.first, kv.second);
                    }
                    formats.as_array().push_back(f);
                }
            };
            const Value* vl = jget(*resource, "video_list");
            if (vl) add_media(*vl, Value::object({}));
            const Value* dv = jget(*resource, "dynamic_video");
            if (dv) {
                const Value* dvl = jget(*dv, "dynamic_video_list");
                if (dvl) add_media(*dvl, Value::object({{"acodec", Value("none")}}));
                const Value* dal = jget(*dv, "dynamic_audio_list");
                if (dal) add_media(*dal, Value::object({{"vcodec", Value("none")}, {"ext", Value("m4a")}}));
            }
        }
        Value tags = Value::array({});
        auto tag = jstr(*video, "tag");
        if (tag) tags.as_array().push_back(Value(*tag));
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("title", str_or_null(jstr(*video, "title")));
        info.set("description", str_or_null(jstr(*video, "video_abstract")));
        info.set("formats", formats);
        info.set("like_count", ll_or_null(int_or_none(jval_or_null(jget(*video, "video_like_count")))));
        info.set("duration", ll_or_null(int_or_none(jval_or_null(jget(*video, "duration")))));
        info.set("tags", tags);
        const Value* user_info = jget(*video, "user_info");
        info.set("uploader_id", user_info ? str_or_null(jstr(*user_info, "user_id")) : Value());
        info.set("uploader", user_info ? str_or_null(jstr(*user_info, "name")) : Value());
        info.set("view_count", ll_or_null(int_or_none(jval_or_null(jget(*video, "video_watch_count")))));
        info.set("dislike_count", ll_or_null(int_or_none(jval_or_null(jget(*video, "video_unlike_count")))));
        info.set("timestamp", ll_or_null(int_or_none(jval_or_null(jget(*video, "video_publish_time")))));
        return info;
    }
};

// ---- NTVDeIE ----

class NTVDeIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "n-tv.de"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?n-tv\.de/mediathek/(?:videos|magazine)/[^/?#]+/[^/?#]+-article(?P<id>[^/?#]+)\.html)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        Value info_v = search_json(R"(article:)", *webpage, "info", video_id, "",
                                   R"({(?s:.+)})", true, std::nullopt,
                                   [](const std::string& s) { return js_to_json(s); }, ctx.warn);
        auto strip_ivw = [](const std::string& s) {
            // Python: js_to_json(re.sub(r'ivw:[^},]+', '', s))
            std::string out;
            size_t i = 0;
            while (i < s.size()) {
                size_t p = s.find("ivw:", i);
                if (p == std::string::npos) {
                    out += s.substr(i);
                    break;
                }
                out += s.substr(i, p - i);
                size_t e = s.find_first_of("},", p);
                i = e == std::string::npos ? s.size() : e;
            }
            return js_to_json(out);
        };
        Value player_v = search_json(R"(\$\(\s*"#playerwrapper"\s*\)\s*\.data\(\s*"player",)", *webpage,
                                     "player data", video_id, "", R"({(?s:.+)})", true, std::nullopt,
                                     strip_ivw, ctx.warn);
        const Value* setup = jget(player_v, "setup");
        const Value* vdata = setup ? jget(*setup, "source") : nullptr;
        if (!vdata) throw ExtractorError("Unable to extract player data");
        std::vector<Value> formats;
        auto progressive = jstr(*vdata, "progressive");
        if (progressive) {
            Value f = Value::object({});
            f.set("format_id", Value("http"));
            f.set("url", Value(*progressive));
            formats.push_back(f);
        }
        auto hls = jstr(*vdata, "hls");
        if (hls) {
            M3u8Opts o;
            o.ext = "mp4";
            o.m3u8_id = "hls";
            o.fatal = false;
            for (auto& f : ctx.m3u8_formats(*hls, video_id, o)) formats.push_back(f);
        }
        auto dash = jstr(*vdata, "dash");
        if (dash) {
            ManifestOpts mo;
            mo.mpd_id = "dash";
            mo.fatal = false;
            for (auto& f : ctx.mpd_formats(*dash, video_id, mo)) formats.push_back(f);
        }
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("title", str_or_null(jstr(info_v, "headline")));
        info.set("description", str_or_null(jstr(info_v, "intro")));
        info.set("alt_title", str_or_null(jstr(info_v, "kicker")));
        info.set("timestamp", ll_or_null(int_or_none(jval_or_null(jget(info_v, "publishedDateAsUnixTimeStamp")))));
        info.set("thumbnail", str_or_null(jstr(*vdata, "poster")));
        info.set("duration", ll_or_null(int_or_none(jval_or_null(jget(*vdata, "length")))));
        info.set("formats", fmt_array(formats));
        return info;
    }
};

void laxarxames_set_token(const std::string& token) { LaXarxaMesIE::set_token(token); }

void register_group11_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out) {
    auto add = [&out](InfoExtractor* ie) { out.emplace_back(ie); };
    add(new EUScreenIE());
    add(new UkColumnIE());
    add(new LearningOnScreenIE());
    add(new JStreamIE());
    add(new LaXarxaMesIE());
    add(new PornFlipIE());
    add(new PerformGroupIE());
    add(new CraftsyIE());
    add(new FolketingetIE());
    add(new InternazionaleIE());
    add(new DeuxMIE());
    add(new DeuxMNewsIE());
    add(new FrancaisFacileIE());
    add(new NTSLiveIE());
    add(new SnapchatSpotlightIE());
    add(new StarTrekIE());
    add(new TVAIE());
    add(new TwentyThreeVideoIE());
    add(new NewsPicksIE());
    add(new IvooxIE());
    add(new TV24UAVideoIE());
    add(new CroatianFilmIE());
    add(new MyVideoGeIE());
    add(new FifaIE());
    add(new GabIE());
    add(new PornotubeIE());
    add(new ToggoIE());
    add(new TVNoeIE());
    add(new GMANetworkVideoIE());
    add(new IxiguaIE());
    add(new NTVDeIE());
}

}  // namespace ytdlp
