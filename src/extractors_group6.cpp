#include "extractors_group6.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <regex>
#include <set>

#include "extractor_common.hpp"
#include "extractor_net.hpp"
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
    if (!v || !v->is_string()) return std::nullopt;
    return v->as_string();
}
std::optional<std::string> rx_group_opt(ExtractContext& ctx, const std::vector<std::string>& pats,
                                        const std::string& text, const std::string& name,
                                        const std::string& group) {
    SearchOpts o;
    o.fatal = false;
    o.warn = ctx.warn;
    auto v = search_regex_group(pats, text, name, group, o);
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
// Fatal search (throws RegexNotFoundError on no match).
std::string rx_fatal(ExtractContext& ctx, const std::vector<std::string>& pats,
                     const std::string& text, const std::string& name) {
    SearchOpts o;
    o.warn = ctx.warn;
    auto v = ctx.search(pats, text, name, o);
    if (!v || !v->is_string()) throw RegexNotFoundError("Unable to extract " + name);
    return v->as_string();
}
std::string html_rx_fatal(ExtractContext& ctx, const std::vector<std::string>& pats,
                          const std::string& text, const std::string& name) {
    SearchOpts o;
    o.warn = ctx.warn;
    auto v = html_search_regex(pats, text, name, o);
    if (!v || !v->is_string()) throw RegexNotFoundError("Unable to extract " + name);
    return v->as_string();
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
const Value* obj_get(const Value& v, const char* key) {
    return v.find(key);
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
std::string value_to_string(const Value& v) {
    if (v.is_string()) return v.as_string();
    if (v.is_number()) return std::to_string(static_cast<long long>(v.as_number()));
    if (v.is_bool()) return v.as_bool() ? "true" : "false";
    return "";
}
std::optional<std::string> jstr_or_num(const Value& v, const std::string& key) {
    const Value* f = jget(v, key);
    if (!f) return std::nullopt;
    if (f->is_string()) return f->as_string();
    if (f->is_number()) return value_to_string(*f);
    return std::nullopt;
}

std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

// Python make_archive_id: f'{ie_key.lower()} {video_id}'.
std::string archive_id(const std::string& ie_key, const std::string& video_id) {
    std::string k = ie_key;
    std::transform(k.begin(), k.end(), k.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return k + " " + video_id;
}

// Python bytes.decode('unicode_escape') on a str (BloggerIE): \uXXXX
// (incl. surrogate pairs), \xXX, \n \t \r \\ \" \' \/ \a \b \f \v.
std::string decode_unicode_escape(const std::string& s) {
    std::string out;
    auto hexval = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    auto append_utf8 = [&out](unsigned cp) {
        if (cp < 0x80) {
            out += static_cast<char>(cp);
        } else if (cp < 0x800) {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    };
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '\\' || i + 1 >= s.size()) {
            out += s[i];
            continue;
        }
        char e = s[++i];
        switch (e) {
            case 'n': out += '\n'; break;
            case 't': out += '\t'; break;
            case 'r': out += '\r'; break;
            case 'a': out += '\a'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'v': out += '\v'; break;
            case '\\': out += '\\'; break;
            case '"': out += '"'; break;
            case '\'': out += '\''; break;
            case '/': out += '/'; break;
            case 'u': {
                if (i + 4 >= s.size()) { out += "\\u"; break; }
                unsigned cp = 0;
                bool ok = true;
                for (int k = 1; k <= 4; ++k) {
                    int h = hexval(s[i + k]);
                    if (h < 0) { ok = false; break; }
                    cp = cp * 16 + static_cast<unsigned>(h);
                }
                if (!ok) { out += "\\u"; break; }
                i += 4;
                // Surrogate pair.
                if (cp >= 0xD800 && cp <= 0xDBFF && i + 6 < s.size() && s[i + 1] == '\\' &&
                    s[i + 2] == 'u') {
                    unsigned lo = 0;
                    bool ok2 = true;
                    for (int k = 3; k <= 6; ++k) {
                        int h = hexval(s[i + k]);
                        if (h < 0) { ok2 = false; break; }
                        lo = lo * 16 + static_cast<unsigned>(h);
                    }
                    if (ok2 && lo >= 0xDC00 && lo <= 0xDFFF) {
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        i += 6;
                    }
                }
                append_utf8(cp);
                break;
            }
            case 'x': {
                if (i + 2 >= s.size()) { out += "\\x"; break; }
                int h1 = hexval(s[i + 1]), h2 = hexval(s[i + 2]);
                if (h1 < 0 || h2 < 0) { out += "\\x"; break; }
                out += static_cast<char>(h1 * 16 + h2);
                i += 2;
                break;
            }
            default: out += '\\'; out += e; break;
        }
    }
    return out;
}

// All group-1 matches of a regex over text (Python re.findall, group 1).
std::vector<std::string> findall_group1(const std::string& pattern, const std::string& text) {
    std::vector<std::string> out;
    try {
        std::regex re(pattern);
        auto begin = std::sregex_iterator(text.begin(), text.end(), re);
        for (auto it = begin; it != std::sregex_iterator(); ++it) {
            if (it->size() > 1) out.push_back((*it)[1].str());
        }
    } catch (const std::regex_error&) {
    }
    return out;
}

// Recursively find the first object with obj[key] == want (AZMedien's
// traverse_obj lambda over __APOLLO_STATE__).
const Value* find_obj_with(const Value& v, const std::string& key, const std::string& want) {
    if (v.is_object()) {
        const Value* f = v.find(key);
        if (f && f->is_string() && f->as_string() == want) return &v;
        for (const auto& [k, child] : v.as_object()) {
            (void)k;
            if (const Value* r = find_obj_with(child, key, want)) return r;
        }
    } else if (v.is_array()) {
        for (const Value& child : v.as_array()) {
            if (const Value* r = find_obj_with(child, key, want)) return r;
        }
    }
    return nullptr;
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
std::optional<std::string> meta_opt(ExtractContext& ctx, const std::string& name,
                                    const std::string& html) {
    return html_search_meta({name}, html, std::nullopt, nonfatal_opts(ctx));
}
std::optional<std::string> meta_list_opt(ExtractContext& ctx,
                                         const std::vector<std::string>& names,
                                         const std::string& html) {
    return html_search_meta(names, html, std::nullopt, nonfatal_opts(ctx));
}

// ---- class macro (same shape as extractors_group1.cpp) ----

#define IE_CLASS(name, key, valid)                                    \
    class name : public InfoExtractor {                              \
    public:                                                          \
        std::string ie_key() const override { return key; }         \
        std::string valid_url() const override { return valid; }    \
        Value real_extract(const std::string& url, ExtractContext& ctx) override {

#define IE_END } };

}  // namespace
namespace {

// Python {**a, **b}: b's keys win (UMGDeIE, AngelIE).
Value merge_override(const Value& a, const Value& b) {
    Value out = a.deep_copy();
    if (!b.is_object()) return out;
    if (!out.is_object()) out = Value::object({});
    for (const auto& [k, v] : b.as_object()) out.set(k, v);
    return out;
}

// Standard base64 with padding (PeerTVIE's jsr param).
std::string b64_encode(const std::string& s) {
    static const char* tbl = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (size_t i = 0; i < s.size(); i += 3) {
        unsigned n = static_cast<unsigned char>(s[i]) << 16;
        if (i + 1 < s.size()) n |= static_cast<unsigned char>(s[i + 1]) << 8;
        if (i + 2 < s.size()) n |= static_cast<unsigned char>(s[i + 2]);
        out += tbl[(n >> 18) & 63];
        out += tbl[(n >> 12) & 63];
        out += (i + 1 < s.size()) ? tbl[(n >> 6) & 63] : '=';
        out += (i + 2 < s.size()) ? tbl[n & 63] : '=';
    }
    return out;
}

}  // namespace

// ---- daystar.py ----
IE_CLASS(DaystarClipIE, "DaystarClip",
         R"RE(https?://player\.daystar\.tv/(?P<id>\w+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::string src_iframe = rx_fatal(ctx, {R"RE(\<iframe[^>]+src="([^"]+))RE"}, *webpage, "src iframe");
    std::string config_url = src_iframe;
    size_t pp = config_url.find("player.php");
    if (pp != std::string::npos) config_url.replace(pp, 10, "config2.php");
    auto webpage_iframe = ctx.webpage(config_url, video_id, true, std::nullopt, {},
                                      {{"Referer", src_iframe}});
    if (!webpage_iframe) throw ExtractorError("Unable to download webpage");
    auto sources = parse_json_ie(
        rx_fatal(ctx, {R"RE(sources\:\s*(\[.*?\]))RE"}, *webpage_iframe, "m3u8 source"), video_id,
        [](const std::string& s) { return js_to_json(s); });
    std::vector<Value> formats;
    Value subtitles = Value::object({});
    if (sources && sources->is_array()) {
        for (const Value& source : sources->as_array()) {
            auto file = jstr(source, "file");
            auto type = jstr(source, "type");
            if (!file || !type || *type != "m3u8") continue;
            auto joined = urljoin("https://www.lightcast.com/embed/", *file);
            if (!joined) continue;
            M3u8Opts o;
            o.ext = "mp4";
            o.fatal = false;
            auto fmts_subs = extract_m3u8_formats_and_subtitles(
                ctx.fetch, *joined, video_id, o, std::nullopt, std::nullopt,
                {{"Referer", src_iframe}}, {}, ctx.warn);
            for (const Value& f : fmts_subs.first) formats.push_back(f);
            subtitles = merge_subtitles({subtitles, fmts_subs.second});
        }
    }
    Value out = Value::object({});
    out.set("id", Value(*video_id));
    out.set("title", str_or_null(meta_list_opt(ctx, {"og:title", "twitter:title"}, *webpage)));
    out.set("description",
            str_or_null(meta_list_opt(ctx, {"og:description", "twitter:description"}, *webpage)));
    out.set("thumbnail", str_or_null(rx_opt(ctx, {R"RE(image:\s*"([^"]+))RE"}, *webpage_iframe, "thumbnail")));
    out.set("formats", Value(formats));
    out.set("subtitles", subtitles);
    return out;
IE_END

// ---- newsy.py ----
IE_CLASS(NewsyIE, "Newsy",
         R"RE(https?://(?:www\.)?newsy\.com/stories/(?P<id>[^/?#$&]+))RE")
    auto display_id = match_id(url);
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    auto data_json = parse_json_ie(
        html_rx_fatal(ctx, {R"RE(data-video-player\s?=\s?"({[^"]+})">)RE"}, *webpage, "data"),
        display_id, [](const std::string& s) { return js_to_json(s); });
    if (!data_json || !data_json->is_object()) throw ExtractorError("Unable to extract data");
    Value ld = search_json_ld(*webpage, display_id, false);
    std::vector<Value> formats;
    Value subtitles = Value::object({});
    if (const Value* stream = jget(*data_json, "stream")) {
        if (stream->is_string()) {
            auto fmts_subs = ctx.m3u8_formats_and_subtitles(stream->as_string(), display_id);
            formats = fmts_subs.first;
            subtitles = fmts_subs.second;
        }
    }
    Value extra = Value::object({});
    const Value* did = jget(*data_json, "id");
    if (did) extra.set("id", *did);
    extra.set("display_id", Value(*display_id));
    extra.set("title", str_or_null(jstr(*data_json, "headline")));
    const Value* dur = jget(*data_json, "duration");
    extra.set("duration", dur ? *dur : Value());
    extra.set("thumbnail", str_or_null(jstr(*data_json, "image")));
    extra.set("formats", Value(formats));
    extra.set("subtitles", subtitles);
    return merge_first(ld, extra);
IE_END

// ---- slideshare.py ----
IE_CLASS(SlideshareIE, "Slideshare",
         R"RE(https?://(?:www\.)?slideshare\.net/[^/]+?/(?P<title>.+?)($|\?))RE")
    auto m = match_valid_url(url);
    std::string page_title = m.first.count("title") ? m.first.at("title") : "";
    auto webpage = ctx.webpage(url, page_title);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    auto info = parse_json_ie(
        rx_fatal(ctx, {R"RE(\$\.extend\(.*?slideshare_object,\s*(\{.*?\})\);)RE"}, *webpage,
                 "slideshare object"),
        page_title);
    if (!info || !info->is_object()) throw ExtractorError("Unable to extract slideshare object");
    const Value* slideshow = jget(*info, "slideshow");
    if (!slideshow || !slideshow->is_object()) throw ExtractorError("Unable to extract slideshow");
    auto stype = jstr(*slideshow, "type");
    if (!stype || *stype != "video")
        throw ExtractorError("Webpage type is \"" + (stype ? *stype : "") +
                                 "\": only video extraction is supported for Slideshare",
                             true);
    const Value* doc = jget(*info, "doc");
    const Value* jsplayer = jget(*info, "jsplayer");
    if (!doc || !doc->is_string() || !jsplayer || !jsplayer->is_object())
        throw ExtractorError("Unable to extract slideshow");
    auto bucket = jstr(*jsplayer, "video_bucket");
    auto ext = jstr(*jsplayer, "video_extension");
    if (!bucket || !ext) throw ExtractorError("Unable to extract slideshow");
    auto video_url = urljoin(*bucket, doc->as_string() + "-SD." + *ext);
    if (!video_url) throw ExtractorError("Unable to extract video URL");
    std::optional<std::string> description = get_element_by_id("slideshow-description-paragraph", *webpage);
    if (!description)
        description = html_rx_opt(ctx, {R"RE(<p[^>]+itemprop="description"[^>]*>(.+?)</p>)RE"},
                                  *webpage, "description");
    if (description) description = trim(*description);
    Value out = Value::object({});
    out.set("_type", Value("video"));
    const Value* sid = jget(*slideshow, "id");
    if (sid) out.set("id", *sid);
    out.set("title", str_or_null(jstr(*slideshow, "title")));
    out.set("ext", Value(*ext));
    out.set("url", Value(*video_url));
    out.set("thumbnail", str_or_null(jstr(*slideshow, "pin_image_url")));
    out.set("description", str_or_null(description));
    return out;
IE_END

// ---- spiegel.py ----
// Python's mediaId regex uses a backreference + lookahead std::regex
// cannot express; two plain patterns cover the quoted and the
// &#34;-entity forms.
IE_CLASS(SpiegelIE, "Spiegel",
         R"RE(https?://(?:www\.)?(?:spiegel|manager-magazin)\.de(?:/[^/]+)+/[^/]*-(?P<id>[0-9]+|[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12})(?:-embed|-iframe)?(?:\.html)?(?:$|[#?]))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    auto media_id = rx_opt(ctx, {"[\"']mediaId[\"']\\s*:\\s*[\"']([^\"']+)",
                                 "&#34;mediaId&#34;\\s*:\\s*&#34;([^&]+?)&#34;"},
                           *webpage, "media id");
    if (!media_id) throw RegexNotFoundError("Unable to extract media id");
    Value extra = Value::object({});
    extra.set("display_id", Value(*video_id));
    return url_result("jwplatform:" + *media_id, "JWPlatform", video_id,
                      og_title(ctx, *webpage), true, extra);
IE_END

// ---- dfb.py ----
IE_CLASS(DFBIE, "DFB",
         R"RE(https?://tv\.dfb\.de/video/(?P<display_id>[^/]+)/(?P<id>\d+))RE")
    auto m = match_valid_url(url);
    std::string display_id = m.second.size() > 1 ? m.second[1] : "";
    std::string video_id = m.second.size() > 2 ? m.second[2] : "";
    auto xml_text = ctx.xml("http://tv.dfb.de/server/hd_video.php?play=" + video_id, display_id);
    if (!xml_text) throw ExtractorError("Unable to download XML");
    auto doc = parse_xml(*xml_text);
    if (!doc) throw ExtractorError("Unable to parse XML");
    const XmlNode* video = doc->find_child("video");
    if (!video) throw ExtractorError("Unable to extract video");
    const XmlNode* url_el = video->find_child("url");
    const XmlNode* title_el = video->find_child("title");
    const XmlNode* date_el = video->find_child("time_date");
    if (!url_el || !title_el) throw ExtractorError("Unable to extract video");
    std::string stream_access_url = proto_relative_url(trim(url_el->text));
    std::vector<Value> formats;
    for (const std::string& sa_url :
         {stream_access_url, stream_access_url + "&area=&format=iphone"}) {
        auto sa_text = ctx.xml(sa_url, display_id);
        if (!sa_text) continue;
        auto sa_doc = parse_xml(*sa_text);
        if (!sa_doc) continue;
        const XmlNode* token = sa_doc->find_child("token");
        if (!token) continue;
        auto turl = token->attr("url");
        auto auth = token->attr("auth");
        if (!turl || !auth) continue;
        std::string manifest_url = *turl + "?hdnea=" + *auth;
        if (manifest_url.find(".f4m") != std::string::npos) {
            ManifestOpts o;
            o.f4m_id = "hds";
            o.fatal = false;
            for (const Value& f : ctx.f4m_formats(manifest_url + "&hdcore=3.2.0", display_id, o))
                formats.push_back(f);
        } else {
            M3u8Opts o;
            o.ext = "mp4";
            o.entry_protocol = "m3u8_native";
            o.m3u8_id = "hls";
            o.fatal = false;
            for (const Value& f : ctx.m3u8_formats(manifest_url, display_id, o))
                formats.push_back(f);
        }
    }
    Value out = Value::object({});
    out.set("id", Value(video_id));
    out.set("display_id", Value(display_id));
    out.set("title", Value(title_el->text));
    out.set("thumbnail", Value("http://tv.dfb.de/images/" + video_id + "_640x360.jpg"));
    std::optional<std::string> upload_date;
    if (date_el) upload_date = unified_strdate(date_el->text);
    out.set("upload_date", str_or_null(upload_date));
    out.set("formats", Value(formats));
    return out;
IE_END

// ---- peertv.py ----
IE_CLASS(PeerTVIE, "PeerTV",
         R"RE(https?://(?:www\.)?peer\.tv/(?:de|it|en)/(?P<id>\d+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::string video_key = html_rx_fatal(
        ctx, {R"RE(player\.peer\.tv/js/([a-zA-Z0-9]+))RE"}, *webpage, "video key");
    auto js = ctx.webpage("https://player.peer.tv/js/" + video_key + "/", video_id, true,
                          std::nullopt, {}, {{"Referer", "https://www.peer.tv/"}});
    if (!js) throw ExtractorError("Unable to download session id");
    std::string session_id = rx_fatal(
        ctx, {R"RE(["']session_id["']:\s*["']([a-zA-Z0-9]+)["'])RE"}, *js, "session id");
    // Python hardcodes jsr for its test page; here it is base64(url).
    std::string jsc_url = "https://player.peer.tv/jsc/" + video_key + "/" + session_id +
                          "?jsr=" + b64_encode(url) +
                          "&cs=UTF-8&mq=2&ua=0&webm=p&mp4=p&hls=1";
    auto player_webpage = ctx.webpage(jsc_url, video_id);
    if (!player_webpage) throw ExtractorError("Unable to download player webpage");
    auto m3u8_raw = parse_json_ie(
        rx_fatal(ctx, {R"RE(["']playlist_url["']:\s*(["'][^"']+["']))RE"}, *player_webpage,
                 "m3u8 url"),
        video_id, [](const std::string& s) { return js_to_json(s); });
    if (!m3u8_raw || !m3u8_raw->is_string()) throw ExtractorError("Unable to extract m3u8 url");
    M3u8Opts o;
    o.m3u8_id = "hls";
    auto formats = ctx.m3u8_formats(m3u8_raw->as_string(), video_id, o);
    std::string title = html_rx_fatal(ctx, {R"RE(<h1>(.+?)</h1>)RE"}, *webpage, "title");
    // Python: title.replace('\xa0', ' ').
    for (size_t p = 0; (p = title.find("\xc2\xa0", p)) != std::string::npos;)
        title.replace(p, 2, " ");
    Value out = Value::object({});
    out.set("id", Value(*video_id));
    out.set("title", Value(title));
    out.set("formats", Value(formats));
    out.set("description",
            str_or_null(meta_list_opt(ctx, {"og:description", "description"}, *webpage)));
    out.set("thumbnail", str_or_null(meta_list_opt(ctx, {"og:image", "image"}, *webpage)));
    return out;
IE_END

// ---- crtvg.py ----
IE_CLASS(CrtvgIE, "Crtvg",
         R"RE(https?://(?:www\.)?crtvg\.es/tvg/a-carta/(?P<id>[^/#?]+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::string video_url = rx_fatal(ctx, {R"RE(var\s+url\s*=\s*["']([^"']+))RE"}, *webpage,
                                     "video url");
    M3u8Opts hls;
    hls.fatal = false;
    auto formats = ctx.m3u8_formats(video_url + "/playlist.m3u8", video_id, hls);
    ManifestOpts mo;
    mo.fatal = false;
    auto mpd = ctx.mpd_formats(video_url + "/manifest.mpd", video_id, mo);
    for (const Value& f : mpd) formats.push_back(f);
    std::optional<std::string> old_id;
    try {
        std::regex re(R"RE([^/#?]+-([0-9]{7}))RE");
        std::smatch mm;
        if (std::regex_match(*video_id, mm, re) && mm.size() > 1) old_id = mm[1].str();
    } catch (const std::regex_error&) {
    }
    auto title = meta_list_opt(ctx, {"og:title", "twitter:title"}, *webpage);
    if (title) title = remove_end(*title, " | CRTVG");
    Value out = Value::object({});
    out.set("id", Value(*video_id));
    if (old_id) {
        out.set("_old_archive_ids",
                Value::array({Value(archive_id("Crtvg", *old_id))}));
    } else {
        out.set("_old_archive_ids", Value());
    }
    out.set("formats", Value(formats));
    out.set("title", str_or_null(title));
    out.set("description", str_or_null(meta_opt(ctx, "description", *webpage)));
    out.set("thumbnail", str_or_null(meta_list_opt(ctx, {"og:image", "twitter:image"}, *webpage)));
    return out;
IE_END

// ---- umg.py ----
IE_CLASS(UMGDeIE, "UMGDe",
         R"RE(https?://(?:www\.)?universal-music\.de/[^/?#]+/videos/(?P<slug>[^/?#]+-(?P<id>\d+)))RE")
    auto m = match_valid_url(url);
    std::string display_id = m.first.count("slug") ? m.first.at("slug") : "";
    std::string video_id = m.first.count("id") ? m.first.at("id") : "";
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value ld = search_json_ld(*webpage, display_id);
    Value extra = Value::object({});
    extra.set("id", Value(video_id));
    auto artist = meta_opt(ctx, "umg-artist-screenname", *webpage);
    // Python: traverse_obj(meta, (filter, all)) -> [meta] when present.
    if (artist) {
        extra.set("artists", Value::array({Value(*artist)}));
    } else {
        extra.set("artists", Value());
    }
    // Python: traverse_obj(webpage, ({find_element(cls='_3Y0Lj')}, {clean_html})).
    auto desc = html_rx_opt(ctx, {R"RE(class="_3Y0Lj"[^>]*>([^<]+))RE"}, *webpage, "description");
    extra.set("description", str_or_null(desc));
    extra.set("display_id", Value(display_id));
    M3u8Opts o;
    o.ext = "mp4";
    auto formats = ctx.m3u8_formats("https://hls.universal-music.de/get?id=" + video_id,
                                    display_id, o);
    extra.set("formats", Value(formats));
    return merge_override(ld, extra);
IE_END

// ---- epoch.py ----
IE_CLASS(EpochIE, "Epoch",
         R"RE(https?://www\.theepochtimes\.com/[\w-]+_(?P<id>\d+).html)RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    auto videobox = get_element_html_by_id("videobox", *webpage);
    if (!videobox) throw RegexNotFoundError("Unable to extract videobox");
    auto attrs = extract_attributes(*videobox);
    auto youmaker_id = jstr(attrs, "data-id");
    if (!youmaker_id) throw RegexNotFoundError("Unable to extract videobox id");
    M3u8Opts o;
    o.ext = "mp4";
    o.m3u8_id = "hls";
    auto fmts_subs = ctx.m3u8_formats_and_subtitles(
        "http://vs1.youmaker.com/assets/" + *youmaker_id + "/playlist.m3u8", video_id, o);
    Value out = Value::object({});
    out.set("id", Value(*youmaker_id));
    out.set("formats", Value(fmts_subs.first));
    out.set("subtitles", fmts_subs.second);
    auto title = html_extract_title(*webpage);
    out.set("title", str_or_null(title));
    return out;
IE_END

// ---- angel.py ----
IE_CLASS(AngelIE, "Angel",
         R"RE(https?://(?:www\.)?angel\.com/watch/(?P<series>[^/?#]+)/episode/(?P<id>[\w-]+)/season-(?P<season_number>\d+)/episode-(?P<episode_number>\d+)/(?P<title>[^/?#]+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value json_ld = search_json_ld(*webpage, video_id);
    const Value* ld_url = jget(json_ld, "url");
    if (!ld_url || !ld_url->is_string()) throw RegexNotFoundError("Unable to extract JSON-LD URL");
    std::string m3u8_url = ld_url->as_string();
    json_ld.erase("url");
    auto fmts_subs = ctx.m3u8_formats_and_subtitles(m3u8_url, video_id);
    Value info = Value::object({});
    info.set("id", Value(*video_id));
    info.set("title", str_or_null(og_title(ctx, *webpage)));
    info.set("description", str_or_null(og_desc(ctx, *webpage)));
    info.set("formats", Value(fmts_subs.first));
    info.set("subtitles", fmts_subs.second);
    // Python: base = og_thumbnail or json_ld.pop('thumbnails'); the pop
    // only runs when the og thumbnail is missing (or short-circuit), so
    // with an og thumbnail the LD thumbnails stay in the merged result.
    // (When the og thumbnail is missing, Python passes the thumbnails
    // list to re.sub and crashes; here the first thumbnail URL is used
    // with the same transform instead.)
    std::optional<std::string> base_thumb = og_thumb(ctx, *webpage);
    if (!base_thumb) {
        if (const Value* thumbs = jget(json_ld, "thumbnails")) {
            if (thumbs->is_array() && !thumbs->as_array().empty()) {
                if (const Value* u = jget(thumbs->as_array()[0], "url")) {
                    if (u->is_string()) base_thumb = u->as_string();
                }
            }
        }
        if (base_thumb) json_ld.erase("thumbnails");
    }
    if (base_thumb) {
        try {
            std::regex re(R"RE((/upload)/.+(/angel-app/.+)$)RE");
            info.set("thumbnail", Value(std::regex_replace(*base_thumb, re, "$1$2")));
        } catch (const std::regex_error&) {
            info.set("thumbnail", Value(*base_thumb));
        }
    }
    return merge_first(info, json_ld);
IE_END

// ---- kicker.py ----
IE_CLASS(KickerIE, "Kicker",
         R"RE(https?://(?:www\.)kicker\.(?:de)/(?P<id>[\w-]+)/video)RE")
    auto video_slug = match_id(url);
    auto webpage = ctx.webpage(url, video_slug);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    auto dm_id = ctx.search_group({R"RE(data-dmprivateid\s*=\s*['"](?P<video_id>\w+))RE"},
                                  *webpage, "video id", "video_id");
    if (!dm_id) throw RegexNotFoundError("Unable to extract video id");
    auto title = html_extract_title(*webpage);
    return url_result("https://www.dailymotion.com/video/" + *dm_id,
                      "Dailymotion", std::nullopt, title);
IE_END

// ---- inc.py ----
IE_CLASS(IncIE, "Inc",
         R"RE(https?://(?:www\.)?inc\.com/(?:[^/]+/)+(?P<id>[^.]+).html)RE")
    auto display_id = match_id(url);
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::string partner_id = rx_opt(ctx, {R"RE(var\s+_?bizo_data_partner_id\s*=\s*["'](\d+))RE"},
                                    *webpage, "partner id").value_or("1034971");
    std::optional<std::string> kaltura_id = rx_group_opt(
        ctx, {R"RE(id=(["'])kaltura_player_(?P<id>.+?)\1)RE"}, *webpage, "kaltura id", "id");
    if (!kaltura_id) {
        auto raw = rx_opt(ctx, {R"RE(pageInfo\.videos\s*=\s*\[(.+)\];)RE"}, *webpage, "kaltura id");
        if (raw) {
            auto parsed = parse_json_ie(*raw, display_id, nullptr, false);
            if (parsed && parsed->is_object()) kaltura_id = jstr(*parsed, "vid_kaltura_id");
        }
    }
    if (!kaltura_id) throw RegexNotFoundError("Unable to extract kaltura id");
    return url_result("kaltura:" + partner_id + ":" + *kaltura_id, "Kaltura");
IE_END

// ---- tvanouvelles.py ----
IE_CLASS(TVANouvellesIE, "TVANouvelles",
         R"RE(https?://(?:www\.)?tvanouvelles\.ca/videos/(?P<id>\d+))RE")
    auto brightcove_id = match_id(url);
    return url_result("http://players.brightcove.net/1741764581/default_default/index.html?videoId=" +
                          *brightcove_id,
                      "BrightcoveNew", brightcove_id);
IE_END

// Python overrides suitable() so /videos/ URLs never reach the article
// extractor; C++ suitable() is not virtual, so registration order
// (TVANouvellesIE before TVANouvellesArticleIE) provides the same
// first-match behaviour in find_extractor.
IE_CLASS(TVANouvellesArticleIE, "TVANouvellesArticle",
         R"RE(https?://(?:www\.)?tvanouvelles\.ca/(?:[^/]+/)+(?P<id>[^/?#&]+))RE")
    auto display_id = match_id(url);
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value::Array entries;
    for (const std::string& vid :
         findall_group1(R"RE(data-video-id=["']?([0-9]+))RE", *webpage)) {
        entries.push_back(url_result("http://www.tvanouvelles.ca/videos/" + vid,
                                     "TVANouvelles", vid));
    }
    return playlist_result(Value(entries), display_id, og_title(ctx, *webpage),
                           og_desc(ctx, *webpage));
IE_END

// ---- hytale.py ----
// Python does the media-page fetch in _real_initialize; here it is
// folded into _real_extract (same requests, same order).
IE_CLASS(HytaleIE, "Hytale",
         R"RE(https?://(?:www\.)?hytale\.com/news/\d+/\d+/(?P<id>[a-z0-9-]+))RE")
    auto playlist_id = match_id(url);
    std::map<std::string, std::string> titles;
    auto media_webpage = ctx.webpage("https://hytale.com/media", std::nullopt, false);
    if (media_webpage && !media_webpage->empty()) {
        auto clips_json = search_json(R"RE(window\.__INITIAL_COMPONENTS_STATE__\s*=\s*\[)RE",
                                      *media_webpage, "clips json", std::nullopt, "",
                                      R"({(?s:.+)})", false);
        if (clips_json.is_object()) {
            const Value* media = jget(clips_json, "media");
            const Value* clips = media ? jget(*media, "clips") : nullptr;
            if (clips && clips->is_array()) {
                for (const Value& clip : clips->as_array()) {
                    auto src = jstr(clip, "src");
                    auto caption = jstr(clip, "caption");
                    if (src && caption) titles[*src] = *caption;
                }
            }
        }
    }
    auto webpage = ctx.webpage(url, playlist_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value::Array entries;
    for (const std::string& hash :
         findall_group1(R"RE(<stream\s+class\s*=\s*"ql-video\s+cf-stream"\s+src\s*=\s*"([a-f0-9]{32})")RE",
                        *webpage)) {
        std::optional<std::string> title;
        auto it = titles.find(hash);
        if (it != titles.end()) title = it->second;
        entries.push_back(url_result(
            "https://cloudflarestream.com/" + hash +
                "/manifest/video.mpd?parentOrigin=https%3A%2F%2Fhytale.com",
            "CloudflareStream", std::nullopt, title, true));
    }
    return playlist_result(Value(entries), playlist_id, og_title(ctx, *webpage));
IE_END

// ---- clipchamp.py ----
IE_CLASS(ClipchampIE, "Clipchamp",
         R"RE(https?://(?:www\.)?clipchamp\.com/watch/(?P<id>[\w-]+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value next_data = search_nextjs_data(*webpage, video_id);
    const Value* video = nullptr;
    if (const Value* props = jget(next_data, "props")) {
        if (const Value* pp = jget(*props, "pageProps")) video = jget(*pp, "video");
    }
    if (!video || !video->is_object()) throw ExtractorError("Unable to extract video data");
    auto storage = jstr(*video, "storage_location");
    if (!storage || *storage != "cf_stream")
        throw ExtractorError("Unsupported clip storage location \"" + (storage ? *storage : "") +
                             "\"");
    auto path = jstr(*video, "download_url");
    if (!path) throw ExtractorError("Unable to extract download URL");
    auto iframe = ctx.webpage("https://iframe.cloudflarestream.com/" + *path, video_id);
    if (!iframe) throw ExtractorError("Unable to download player iframe");
    std::string subdomain =
        rx_opt(ctx, {R"RE(\bcustomer-domain-prefix=["']([\w-]+)["'])RE"}, *iframe, "subdomain")
            .value_or("customer-2ut9yn3y6fta1yxe");
    // Python passes query={'parentOrigin': ...} to the manifest calls;
    // the query is baked into the URL here (same request line).
    std::string query = "?parentOrigin=https%3A%2F%2Fclipchamp.com";
    std::string mpd_url = "https://" + subdomain + ".cloudflarestream.com/" + *path +
                          "/manifest/video.mpd" + query;
    std::string m3u8_url = "https://" + subdomain + ".cloudflarestream.com/" + *path +
                           "/manifest/video.m3u8" + query;
    ManifestOpts mo;
    mo.mpd_id = "dash";
    mo.fatal = false;
    auto formats = ctx.mpd_formats(mpd_url, video_id, mo);
    M3u8Opts ho;
    ho.ext = "mp4";
    ho.m3u8_id = "hls";
    ho.fatal = false;
    for (const Value& f : ctx.m3u8_formats(m3u8_url, video_id, ho)) formats.push_back(f);
    Value out = Value::object({});
    out.set("id", Value(*video_id));
    out.set("formats", Value(formats));
    std::optional<std::string> first, last;
    if (const Value* creator = jget(*video, "creator")) {
        first = jstr(*creator, "first_name");
        last = jstr(*creator, "last_name");
    }
    std::string uploader = join_nonempty({first, last}, " ");
    out.set("uploader", uploader.empty() ? Value() : Value(uploader));
    std::optional<std::string> title;
    if (const Value* project = jget(*video, "project")) title = jstr(*project, "project_name");
    out.set("title", str_or_null(title));
    std::optional<long long> ts;
    if (auto created = jstr(*video, "created_at")) ts = unified_timestamp(*created);
    out.set("timestamp", ll_or_null(ts));
    out.set("thumbnail", str_or_null(jstr(*video, "thumbnail_url")));
    return out;
IE_END

// ---- iltalehti.py ----
// Python's traverse_obj paths need '...' between 'items' and the next
// key when items is a list; the fixture shape (and the real pages this
// mirrors) has items as a single object, so the walk below reads
// items.main_media.properties and items.body[].properties directly.
IE_CLASS(IltalehtiIE, "Iltalehti",
         R"RE(https?://(?:www\.)?iltalehti\.fi/[^/?#]+/a/(?P<id>[^/?#]))RE")
    auto article_id = match_id(url);
    auto webpage = ctx.webpage(url, article_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value info = search_json(R"RE(<script>\s*window.App\s*=)RE", *webpage, "json", article_id, "",
                             R"({(?s:.+)})", true, std::nullopt,
                             [](const std::string& s) { return js_to_json(s); }, ctx.warn);
    std::vector<std::string> video_ids;
    std::optional<std::string> title;
    const Value* articles = nullptr;
    if (const Value* state = jget(info, "state")) articles = jget(*state, "articles");
    if (articles && articles->is_object()) {
        for (const auto& [akey, article] : articles->as_object()) {
            (void)akey;
            if (!article.is_object()) continue;
            const Value* items = jget(article, "items");
            if (!items || !items->is_object()) continue;
            if (!title) title = jstr(*items, "canonical_title");
            std::vector<const Value*> props;
            if (const Value* mm = jget(*items, "main_media")) {
                if (const Value* p = jget(*mm, "properties")) props.push_back(p);
            }
            if (const Value* body = jget(*items, "body")) {
                if (body->is_array()) {
                    for (const Value& b : body->as_array()) {
                        if (const Value* p = jget(b, "properties")) props.push_back(p);
                    }
                }
            }
            for (const Value* p : props) {
                auto provider = jstr(*p, "provider");
                auto pid = jstr(*p, "id");
                if (provider && *provider == "jwplayer" && pid) video_ids.push_back(*pid);
            }
        }
    }
    Value::Array entries;
    for (const std::string& vid : video_ids)
        entries.push_back(url_result("jwplatform:" + vid, "JWPlatform", vid));
    return playlist_result(Value(entries), article_id, title);
IE_END

// ---- onefootball.py ----
IE_CLASS(OneFootballIE, "OneFootball",
         R"RE(https?://(?:www\.)?onefootball\.com/[a-z]{2}/video/[^/&?#]+-(?P<id>\d+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value data_json = search_json_ld(*webpage, video_id, false);
    data_json.erase("url");
    std::string m3u8_url = html_rx_fatal(
        ctx, {R"RE((https://cdn\.jwplayer\.com/manifests/\w+\.m3u8))RE"}, *webpage, "m3u8_url");
    data_json.set("_old_archive_ids",
                  Value::array({Value(archive_id("OneFootball", *video_id))}));
    return url_result(m3u8_url, "JWPlatform", video_id, std::nullopt, true, data_json);
IE_END

// ---- blogger.py ----
// NOTE: the local yt-dlp-src copy has blogger.py's _VALID_URL token
// pattern redacted (it does not compile as printed); the port uses the
// upstream form token=(?P<id>.+).
IE_CLASS(BloggerIE, "Blogger",
         R"RE(https?://(?:www\.)?blogger\.com/video\.g\?token=(?P<id>.+))RE")
    auto token_id = match_id(url);
    auto webpage = ctx.webpage(url, token_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::string data_json = rx_fatal(ctx, {R"RE(var\s+VIDEO_CONFIG\s*=\s*(\{.*))RE"}, *webpage,
                                     "JSON data");
    auto data = parse_json_ie(decode_unicode_escape(data_json), token_id);
    if (!data || !data->is_object()) throw ExtractorError("Unable to extract JSON data");
    const Value* streams = jget(*data, "streams");
    if (!streams || !streams->is_array() || streams->as_array().empty())
        throw ExtractorError("Unable to extract streams");
    std::vector<Value> formats;
    for (const Value& stream : streams->as_array()) {
        auto play_url = jstr(stream, "play_url");
        if (!play_url) continue;
        QueryParams qs = parse_qs(*play_url);
        std::optional<std::string> mime;
        if (const auto* m = qs.get("mime")) {
            if (!m->empty()) mime = (*m)[0];
        }
        Value fmt = Value::object({});
        fmt.set("ext", Value(mimetype2ext(mime).value_or("unknown_video")));
        fmt.set("url", Value(*play_url));
        const Value* fid = jget(stream, "format_id");
        fmt.set("format_id", fid ? str_or_null(str_or_none(*fid)) : Value());
        formats.push_back(fmt);
    }
    std::optional<double> duration;
    {
        auto first_url = jstr(streams->as_array()[0], "play_url");
        if (first_url) {
            QueryParams qs = parse_qs(*first_url);
            if (const auto* d = qs.get("dur")) {
                if (!d->empty()) duration = parse_duration((*d)[0]);
            }
        }
    }
    auto idv = jstr(*data, "iframe_id");
    Value out = Value::object({});
    out.set("id", Value(idv ? *idv : token_id.value_or("")));
    out.set("title", Value(idv ? *idv : token_id.value_or("")));
    out.set("formats", Value(formats));
    out.set("thumbnail", str_or_null(jstr(*data, "thumbnail")));
    out.set("duration", num_or_null(duration));
    return out;
IE_END

// ---- azmedien.py ----
IE_CLASS(AZMedienIE, "AZMedien",
         R"RE(https?://(?:www\.|tv\.)?(?:telezueri\.ch|telebaern\.tv|telem1\.ch|tvo-online\.ch)/[^/?#]+/(?P<id>[^/?#]+-\d+)(?:#video=(?P<kaltura_id>[_0-9a-z]+))?)RE")
    auto m = match_valid_url(url);
    std::string display_id = m.second.size() > 1 ? m.second[1] : "";
    std::string entry_id = m.second.size() > 2 ? m.second[2] : "";
    if (entry_id.empty()) {
        auto webpage = ctx.webpage(url, display_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        Value data = search_json(R"RE(window\.__APOLLO_STATE__\s*=)RE", *webpage, "video data",
                                 display_id);
        const Value* found = find_obj_with(data, "__typename", "KalturaData");
        if (!found) throw RegexNotFoundError("Unable to extract kaltura id");
        auto kid = jstr(*found, "kalturaId");
        if (!kid) throw RegexNotFoundError("Unable to extract kaltura id");
        entry_id = *kid;
    }
    return url_result("kaltura:1719221:" + entry_id, "Kaltura", entry_id);
IE_END

// ---- unistra.py ----
IE_CLASS(UnistraIE, "Unistra",
         R"RE(https?://utv\.unistra\.fr/(?:index|video)\.php\?id_video\=(?P<id>\d+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::set<std::string> files;
    for (const std::string& f : findall_group1(R"RE(file\s*:\s*"([^"]+)")RE", *webpage))
        files.insert(f);
    std::vector<Value> formats;
    for (const std::string& file_path : files) {
        std::string format_id =
            file_path.size() >= 7 && file_path.compare(file_path.size() - 7, 7, "-HD.mp4") == 0
                ? "HD"
                : "SD";
        Value fmt = Value::object({});
        fmt.set("url", Value("http://vod-flash.u-strasbg.fr:8080" + file_path));
        fmt.set("format_id", Value(format_id));
        fmt.set("quality", Value(static_cast<double>(
                                     qualities_quality({"SD", "HD"}, format_id))));
        formats.push_back(fmt);
    }
    std::string title = html_rx_fatal(ctx, {R"RE(<title>UTV - (.*?)</)RE"}, *webpage, "title");
    std::optional<std::string> description;
    {
        SearchOpts o;
        o.dotall = true;
        o.fatal = false;
        o.warn = ctx.warn;
        auto v = html_search_regex({R"RE(<meta name="Description" content="(.*?)")RE"}, *webpage,
                                   "description", o);
        if (v && v->is_string()) description = v->as_string();
    }
    std::string thumbnail = rx_fatal(ctx, {R"RE(image: "(.*?)")RE"}, *webpage, "thumbnail");
    Value out = Value::object({});
    out.set("id", Value(*video_id));
    out.set("title", Value(title));
    out.set("description", str_or_null(description));
    out.set("thumbnail", Value(thumbnail));
    out.set("formats", Value(formats));
    return out;
IE_END

// ---- golem.py ----
IE_CLASS(GolemIE, "Golem",
         R"RE(https?://video\.golem\.de/.+?/(?P<id>.+?)/)RE")
    auto video_id = match_id(url);
    auto xml_text = ctx.xml("https://video.golem.de/xml/" + *video_id + ".xml", video_id);
    if (!xml_text) throw ExtractorError("Unable to download XML");
    auto doc = parse_xml(*xml_text);
    if (!doc) throw ExtractorError("Unable to parse XML");
    std::string title = doc->xpath_text({"./title"}).value_or("golem");
    std::optional<double> duration;
    if (auto pt = doc->xpath_text({"./playtime"})) duration = float_or_none(Value(*pt));
    std::vector<Value> formats;
    for (const XmlNode& e : doc->children) {
        const XmlNode* url_el = e.find_child("url");
        if (!url_el) continue;
        auto joined = urljoin("http://video.golem.de", url_el->text);
        if (!joined) continue;
        std::optional<std::string> filename;
        if (const XmlNode* fn = e.find_child("filename")) filename = fn->text;
        std::optional<long long> filesize;
        if (const XmlNode* fs = e.find_child("filesize")) filesize = int_or_none(Value(fs->text));
        Value fmt = Value::object({});
        fmt.set("format_id", Value(e.local));
        fmt.set("url", Value(*joined));
        auto h = e.attr("height");
        auto w = e.attr("width");
        fmt.set("height", h ? ll_or_null(int_or_none(Value(*h))) : Value());
        fmt.set("width", w ? ll_or_null(int_or_none(Value(*w))) : Value());
        fmt.set("filesize", ll_or_null(filesize));
        fmt.set("ext", Value(determine_ext(filename.value_or("")).value_or("unknown_video")));
        formats.push_back(fmt);
    }
    std::vector<Value> thumbnails;
    for (const XmlNode* t : doc->findall_path(".//teaser")) {
        const XmlNode* url_el = t->find_child("url");
        if (!url_el) continue;
        auto joined = urljoin("http://video.golem.de", url_el->text);
        if (!joined) continue;
        auto h = t->attr("height");
        auto w = t->attr("width");
        Value th = Value::object({});
        th.set("url", Value(*joined));
        th.set("width", w ? ll_or_null(int_or_none(Value(*w))) : Value());
        th.set("height", h ? ll_or_null(int_or_none(Value(*h))) : Value());
        thumbnails.push_back(th);
    }
    Value out = Value::object({});
    out.set("id", Value(*video_id));
    out.set("title", Value(title));
    out.set("duration", num_or_null(duration));
    out.set("formats", Value(formats));
    out.set("thumbnails", Value(thumbnails));
    return out;
IE_END

// ---- bostonglobe.py ----
IE_CLASS(BostonGlobeIE, "BostonGlobe",
         R"RE((?i)https?://(?:www\.)?bostonglobe\.com/.*/(?P<id>[^/]+)/\w+(?:\.html)?)RE")
    auto page_id = match_id(url);
    auto webpage = ctx.webpage(url, page_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    auto page_title = og_title(ctx, *webpage);
    std::vector<std::string> entries;
    try {
        std::regex re(R"RE(<video[^>]+>)RE", std::regex::icase);
        auto begin = std::sregex_iterator(webpage->begin(), webpage->end(), re);
        for (auto it = begin; it != std::sregex_iterator(); ++it) {
            Value attrs = extract_attributes(it->str());
            auto video_id = jstr(attrs, "data-brightcove-video-id");
            auto account_id = jstr(attrs, "data-account");
            auto player_id = jstr(attrs, "data-player");
            auto embed = jstr(attrs, "data-embed");
            if (video_id && account_id && player_id && embed) {
                entries.push_back("http://players.brightcove.net/" + *account_id + "/" +
                                  *player_id + "_" + *embed +
                                  "/index.html?videoId=" + *video_id);
            }
        }
    } catch (const std::regex_error&) {
    }
    if (entries.empty()) return url_result(url, "Generic");
    if (entries.size() == 1) return url_result(entries[0], "BrightcoveNew");
    return playlist_from_matches(entries, page_id, page_title, "BrightcoveNew");
IE_END

// ---- cjsw.py ----
IE_CLASS(CJSWIE, "CJSW",
         R"RE(https?://(?:www\.)?cjsw\.com/program/(?P<program>[^/]+)/episode/(?P<id>\d+))RE")
    auto m = match_valid_url(url);
    std::string program = m.second.size() > 1 ? m.second[1] : "";
    std::string episode_id = m.second.size() > 2 ? m.second[2] : "";
    std::string audio_id = program + "/" + episode_id;
    auto webpage = ctx.webpage(url, episode_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    auto title_v = ctx.search_group(
        {R"RE(<h1[^>]+class=["']episode-header__title["'][^>]*>(?P<title>[^<]+))RE",
         R"RE(data-audio-title=["'](?P<title>[^"']+)["'])RE"},
        *webpage, "title", "title");
    if (!title_v) throw RegexNotFoundError("Unable to extract title");
    std::string title = unescape_html(*title_v);
    auto audio_url_v = ctx.search_group(
        {R"RE(<button[^>]+data-audio-src=["'](?P<url>[^"']+)["'])RE"}, *webpage, "audio url",
        "url");
    if (!audio_url_v)
        throw RegexNotFoundError("Unable to extract audio url");
    std::string audio_url = *audio_url_v;
    // Python: _search_regex(..., default=audio_id) with group 1.
    std::string final_audio_id = audio_id;
    {
        SearchOpts o;
        o.fatal = false;
        o.warn = ctx.warn;
        auto v = search_regex_group(
            {R"RE(/([0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12})\.mp3)RE"},
            audio_url, "audio id", 1, o);
        if (v && v->is_string()) final_audio_id = v->as_string();
    }
    Value fmt = Value::object({});
    fmt.set("url", Value(audio_url));
    fmt.set("ext", Value(determine_ext(audio_url, "mp3").value_or("mp3")));
    fmt.set("vcodec", Value("none"));
    std::string series = rx_group_opt(
        ctx, {R"RE(data-showname=["'](?P<name>[^"']+)["'])RE"}, *webpage, "series", "name")
                             .value_or(program);
    Value out = Value::object({});
    out.set("id", Value(final_audio_id));
    out.set("title", Value(title));
    out.set("description",
            str_or_null(html_rx_opt(ctx, {R"RE(<p>(.+?)</p>)RE"}, *webpage, "description")));
    out.set("formats", Value::array({fmt}));
    out.set("series", Value(series));
    out.set("episode_id", Value(episode_id));
    return out;
IE_END

// ---- lecture2go.py (_WORKING=False) ----
class Lecture2GoIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Lecture2Go"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"RE(https?://lecture2go\.uni-hamburg\.de/veranstaltungen/-/v/(?P<id>\d+))RE";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url);
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        std::string title =
            html_rx_fatal(ctx, {R"RE(<em[^>]+class="title">(.+)</em>)RE"}, *webpage, "title");
        std::set<std::string> urls;
        for (const std::string& u :
             findall_group1(R"RE(var\s+playerUri\d+\s*=\s*"([^"]+)")RE", *webpage))
            urls.insert(u);
        std::vector<Value> formats;
        for (const std::string& u : urls) {
            std::string ext = determine_ext(u).value_or("");
            std::string protocol =
                determine_protocol(Value::object({{"url", Value(u)}}));
            if (ext == "f4m") {
                ManifestOpts o;
                o.f4m_id = "hds";
                for (const Value& f : ctx.f4m_formats(u, video_id, o)) formats.push_back(f);
            } else if (ext == "m3u8") {
                M3u8Opts o;
                o.ext = "mp4";
                o.m3u8_id = "hls";
                for (const Value& f : ctx.m3u8_formats(u, video_id, o)) formats.push_back(f);
            } else {
                if (protocol == "rtmp") continue;
                Value fmt = Value::object({});
                fmt.set("format_id", Value(protocol));
                fmt.set("url", Value(u));
                formats.push_back(fmt);
            }
        }
        auto creator = html_rx_opt(ctx, {R"RE(<div[^>]+id="description">([^<]+)</div>)RE"},
                                   *webpage, "creator");
        std::optional<double> duration;
        if (auto d = html_rx_opt(ctx, {R"RE(Duration:\s*</em>\s*<em[^>]*>([^<]+)</em>)RE"},
                                 *webpage, "duration"))
            duration = parse_duration(*d);
        std::optional<long long> view_count;
        if (auto v = html_rx_opt(ctx, {R"RE(Views:\s*</em>\s*<em[^>]+>(\d+)</em>)RE"}, *webpage,
                                 "view count"))
            view_count = int_or_none(Value(*v));
        Value out = Value::object({});
        out.set("id", Value(*video_id));
        out.set("title", Value(title));
        out.set("formats", Value(formats));
        out.set("creator", str_or_null(creator));
        out.set("duration", num_or_null(duration));
        out.set("view_count", ll_or_null(view_count));
        return out;
    }
};

// ---- rds.py (_WORKING=False) ----
class RDSIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "RDS"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"RE(https?://(?:www\.)?rds\.ca/vid(?:[eé]|%C3%A9)os/(?:[^/]+/)*(?P<id>[^/]+)-\d+\.\d+)RE";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto display_id = match_id(url);
        auto webpage = ctx.webpage(url, display_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto item = parse_json_ie(
            rx_fatal(ctx, {R"RE((?s)itemToPush\s*=\s*({.+?});)RE"}, *webpage, "item"),
            display_id, [](const std::string& s) { return js_to_json(s); });
        if (!item || !item->is_object()) throw ExtractorError("Unable to extract item");
        const Value* item_id = jget(*item, "id");
        if (!item_id) throw ExtractorError("Unable to extract item id");
        std::string video_id = value_to_string(*item_id);
        std::optional<std::string> title = jstr(*item, "title");
        if (!title) title = og_title(ctx, *webpage);
        if (!title) {
            auto t = html_search_meta({"title"}, *webpage, "title");
            if (t) title = t;
        }
        if (!title) throw RegexNotFoundError("Unable to extract title");
        std::optional<std::string> description = og_desc(ctx, *webpage);
        if (!description) description = meta_opt(ctx, "description", *webpage);
        std::optional<std::string> thumbnail = jstr(*item, "urlImageBig");
        if (!thumbnail) thumbnail = og_thumb(ctx, *webpage);
        if (!thumbnail) {
            thumbnail = rx_opt(ctx,
                               {R"RE(<link[^>]+itemprop="thumbnailUrl"[^>]+href="([^"]+)")RE",
                                R"RE(<span[^>]+itemprop="thumbnailUrl"[^>]+content="([^"]+)")RE"},
                               *webpage, "thumbnail");
        }
        std::optional<long long> timestamp;
        if (auto d = rx_opt(ctx,
                            {R"RE(<span[^>]+itemprop="uploadDate"[^>]+content="([^"]+)")RE"},
                            *webpage, "upload date"))
            timestamp = parse_iso8601(*d);
        std::optional<double> duration;
        if (auto d = rx_opt(ctx,
                            {R"RE(<span[^>]+itemprop="duration"[^>]+content="([^"]+)")RE"},
                            *webpage, "duration"))
            duration = parse_duration(*d);
        std::optional<int> age_limit = family_friendly_search(*webpage);
        Value extra = Value::object({});
        extra.set("display_id", Value(*display_id));
        extra.set("description", str_or_null(description));
        extra.set("thumbnail", str_or_null(thumbnail));
        extra.set("timestamp", ll_or_null(timestamp));
        extra.set("duration", num_or_null(duration));
        extra.set("age_limit", age_limit ? Value(*age_limit) : Value());
        return url_result("9c9media:rds_web:" + video_id, "NineCNineMedia", video_id, title,
                          true, extra);
    }
};

// ---- yfanefa.py ----
IE_CLASS(YfanefaIE, "Yfanefa",
         R"RE(https?://(?:www\.)?yfanefa\.com/(?P<id>[^?#]+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value player_data = search_json(R"RE(iwPlayer\.options\["[\w.]+"\]\s*=)RE", *webpage,
                                    "player options", video_id);
    auto video_url = join_nonempty({jstr(player_data, "url"), jstr(player_data, "signature")},
                                   "");
    std::vector<Value> formats;
    if (determine_ext(video_url).value_or("") == "m3u8") {
        M3u8Opts o;
        o.ext = "mp4";
        o.m3u8_id = "hls";
        formats = ctx.m3u8_formats(video_url, video_id, o);
    } else {
        Value fmt = Value::object({});
        fmt.set("url", Value(video_url));
        fmt.set("ext", Value("mp4"));
        formats.push_back(fmt);
    }
    std::string id = *video_id;
    id.erase(0, id.find_first_not_of('/'));
    id.erase(id.find_last_not_of('/') + 1);
    std::replace(id.begin(), id.end(), '/', '-');
    std::optional<std::string> title = og_title(ctx, *webpage);
    if (!title) {
        auto t = html_extract_title(*webpage);
        if (t) title = remove_end(*t, " | Yorkshire Film Archive");
    }
    Value out = Value::object({});
    out.set("id", Value(id));
    out.set("title", str_or_null(title));
    out.set("formats", Value(formats));
    out.set("thumbnail", str_or_null(jstr(player_data, "preview")));
    std::optional<long long> duration;
    if (const Value* d = jget(player_data, "duration")) duration = int_or_none(*d);
    out.set("duration", ll_or_null(duration));
    return out;
IE_END

// ---- canalc2.py ----
IE_CLASS(Canalc2IE, "Canalc2",
         R"RE(https?://(?:(?:www\.)?canalc2\.tv/video/|archives-canalc2\.u-strasbg\.fr/video\.asp\?.*\bidVideo=)(?P<id>\d+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage("http://www.canalc2.tv/video/" + *video_id, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::string title = html_rx_fatal(
        ctx, {R"RE((?s)class="[^"]*col_description[^"]*">.*?<h3>(.+?)</h3>)RE"}, *webpage,
        "title");
    std::vector<Value> formats;
    for (const std::string& video_url :
         findall_group1(R"RE(file\s*=\s*["']([^"']+)["'])RE", *webpage)) {
        if (video_url.rfind("rtmp://", 0) == 0) {
            try {
                std::regex re(R"RE(^(rtmp://[^/]+/(.+/))(mp4:.+)$)RE");
                std::smatch mm;
                if (std::regex_match(video_url, mm, re) && mm.size() > 3) {
                    Value fmt = Value::object({});
                    fmt.set("url", Value(mm[1].str()));
                    fmt.set("format_id", Value("rtmp"));
                    fmt.set("ext", Value("flv"));
                    fmt.set("app", Value(mm[2].str()));
                    fmt.set("play_path", Value(mm[3].str()));
                    fmt.set("page_url", Value(url));
                    formats.push_back(fmt);
                    continue;
                }
            } catch (const std::regex_error&) {
            }
            continue;
        }
        Value fmt = Value::object({});
        fmt.set("url", Value(video_url));
        fmt.set("format_id", Value("http"));
        formats.push_back(fmt);
    }
    Value info;
    if (!formats.empty()) {
        info = Value::object({});
        info.set("formats", Value(formats));
    } else {
        auto entries = ctx.html5_entries(url, *webpage, video_id);
        if (entries.empty()) throw ExtractorError("Unable to extract media entries");
        info = entries[0];
    }
    std::optional<double> duration;
    if (auto d = rx_opt(ctx, {R"RE(id=["']video_duree["'][^>]*>([^<]+))RE"}, *webpage, "duration"))
        duration = parse_duration(*d);
    info.set("id", Value(*video_id));
    info.set("title", Value(title));
    info.set("duration", num_or_null(duration));
    return info;
IE_END

// ---- kickstarter.py ----
IE_CLASS(KickStarterIE, "KickStarter",
         R"RE(https?://(?:www\.)?kickstarter\.com/projects/(?P<id>[^/]*)/.*)RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::string title = html_rx_fatal(
        ctx, {R"RE(<title>\s*(.*?)(?:\s*&mdash;\s*Kickstarter)?\s*</title>)RE"}, *webpage,
        "title");
    auto video_url = rx_opt(ctx, {R"RE(data-video-url="(.*?)")RE"}, *webpage, "video URL");
    if (!video_url) {
        // No native video: hand off to the Generic extractor (Python
        // smuggles {'to_generic': True}; url_result does that here).
        return url_result(url, "Generic", std::nullopt, title, true);
    }
    std::optional<std::string> thumbnail = og_thumb(ctx, *webpage);
    if (!thumbnail) {
        thumbnail = html_rx_opt(
            ctx, {R"RE(<img[^>]+class="[^"]+\s*poster\s*[^"]+"[^>]+src="([^"]+)")RE"}, *webpage,
            "thumbnail image");
    }
    Value out = Value::object({});
    out.set("id", Value(*video_id));
    out.set("url", Value(*video_url));
    out.set("title", Value(title));
    out.set("description", str_or_null(og_desc(ctx, *webpage)));
    out.set("thumbnail", str_or_null(thumbnail));
    return out;
IE_END

// ---- crooksandliars.py ----
IE_CLASS(CrooksAndLiarsIE, "CrooksAndLiars",
         R"RE(https?://embed\.crooksandliars\.com/(?:embed|v)/(?P<id>[A-Za-z0-9]+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage("http://embed.crooksandliars.com/embed/" + *video_id, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value manifest = search_json(R"RE(var\s+manifest\s*=)RE", *webpage, "manifest JSON", video_id);
    std::vector<Value> formats;
    if (const Value* flavors = jget(manifest, "flavors")) {
        if (flavors->is_array()) {
            for (const Value& item : flavors->as_array()) {
                auto mime = jstr(item, "mime");
                if (!mime || mime->rfind("video/", 0) != 0) continue;
                auto furl = jstr(item, "url");
                auto ftype = jstr(item, "type");
                if (!furl || !ftype) continue;
                Value fmt = Value::object({});
                fmt.set("url", Value(*furl));
                fmt.set("format_id", Value(*ftype));
                fmt.set("quality", Value(static_cast<double>(qualities_quality(
                                             {"webm_low", "mp4_low", "webm_high", "mp4_high"},
                                             *ftype))));
                formats.push_back(fmt);
            }
        }
    }
    Value out = Value::object({});
    out.set("url", Value(url));
    out.set("id", Value(*video_id));
    out.set("title", str_or_null(jstr(manifest, "title")));
    out.set("description", str_or_null(jstr(manifest, "description")));
    auto poster = jstr(manifest, "poster");
    out.set("thumbnail", poster ? Value(proto_relative_url(*poster)) : Value());
    std::optional<long long> ts, dur;
    if (const Value* c = jget(manifest, "created")) ts = int_or_none(*c);
    if (const Value* d = jget(manifest, "duration")) dur = int_or_none(*d);
    out.set("timestamp", ll_or_null(ts));
    out.set("uploader", str_or_null(jstr(manifest, "author")));
    out.set("duration", ll_or_null(dur));
    out.set("formats", Value(formats));
    return out;
IE_END

// ---- presstv.py ----
IE_CLASS(PressTVIE, "PressTV",
         R"RE(https?://(?:www\.)?presstv\.ir/[^/]+/(?P<y>\d+)/(?P<m>\d+)/(?P<d>\d+)/(?P<id>\d+)/(?P<display_id>[^/]+)?)RE")
    auto m = match_valid_url(url);
    std::string video_id = m.first.count("id") ? m.first.at("id") : "";
    std::string display_id = m.first.count("display_id") && !m.first.at("display_id").empty()
                                 ? m.first.at("display_id")
                                 : video_id;
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value inputs = hidden_inputs(*webpage);
    const Value* playback = inputs.find("inpPlayback");
    if (!playback || !playback->is_string())
        throw RegexNotFoundError("Unable to extract inpPlayback");
    std::string video_url = playback->as_string();
    std::string base = video_url.substr(0, video_url.size() >= 4 ? video_url.size() - 4 : 0);
    std::vector<Value> formats;
    for (const auto& [height, extension] : std::vector<std::pair<int, std::string>>{
             {180, "_low200.mp4"}, {360, "_low400.mp4"}, {720, "_low800.mp4"}, {1080, ".mp4"}}) {
        Value fmt = Value::object({});
        fmt.set("url", Value("http://192.99.219.222:82/presstv" + base + extension));
        fmt.set("format_id", Value(std::to_string(height) + "p"));
        fmt.set("height", Value(height));
        formats.push_back(fmt);
    }
    std::string title = remove_start(
        html_search_meta({"title"}, *webpage, "title").value_or(""), "PressTV-");
    char date_buf[16];
    std::snprintf(date_buf, sizeof(date_buf), "%04d%02d%02d",
                  std::stoi(m.first.count("y") ? m.first.at("y") : "0"),
                  std::stoi(m.first.count("m") ? m.first.at("m") : "0"),
                  std::stoi(m.first.count("d") ? m.first.at("d") : "0"));
    Value out = Value::object({});
    out.set("id", Value(video_id));
    out.set("display_id", Value(display_id));
    out.set("title", Value(title));
    out.set("formats", Value(formats));
    out.set("thumbnail", str_or_null(og_thumb(ctx, *webpage)));
    out.set("upload_date", Value(date_buf));
    out.set("description", str_or_null(og_desc(ctx, *webpage)));
    return out;
IE_END

namespace {
void add(std::vector<std::shared_ptr<InfoExtractor>>& out, InfoExtractor* ie) {
    out.emplace_back(ie);
}
}  // namespace

void register_group6_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out) {
    add(out, new DaystarClipIE());
    add(out, new NewsyIE());
    add(out, new SlideshareIE());
    add(out, new SpiegelIE());
    add(out, new DFBIE());
    add(out, new PeerTVIE());
    add(out, new CrtvgIE());
    add(out, new UMGDeIE());
    add(out, new EpochIE());
    add(out, new AngelIE());
    add(out, new KickerIE());
    add(out, new IncIE());
    add(out, new TVANouvellesIE());
    add(out, new TVANouvellesArticleIE());
    add(out, new HytaleIE());
    add(out, new ClipchampIE());
    add(out, new IltalehtiIE());
    add(out, new OneFootballIE());
    add(out, new BloggerIE());
    add(out, new AZMedienIE());
    add(out, new UnistraIE());
    add(out, new GolemIE());
    add(out, new BostonGlobeIE());
    add(out, new CJSWIE());
    add(out, new Lecture2GoIE());
    add(out, new RDSIE());
    add(out, new YfanefaIE());
    add(out, new Canalc2IE());
    add(out, new KickStarterIE());
    add(out, new CrooksAndLiarsIE());
    add(out, new PressTVIE());
}

}  // namespace ytdlp
