#include "extractors_group7.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <random>
#include <regex>
#include <set>

#include "cookies.hpp"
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

// ---- group7-local throw helpers (common.py: report_drm /
// raise_login_required / raise_no_formats / raise_geo_restricted).
// The C++ port has no downloader params, so the ignore_no_formats_error
// / wait_for_video branches do not apply: these always throw.
[[noreturn]] void raise_no_formats_g7(const std::string& msg) {
    throw ExtractorError(msg);
}
[[noreturn]] void report_drm_g7(const std::string& video_id) {
    (void)video_id;
    throw ExtractorError("This video is DRM protected");
}
[[noreturn]] void raise_login_required_g7(const std::string& msg) {
    throw ExtractorError(msg);
}
[[noreturn]] void raise_geo_restricted_g7(const std::string& msg) {
    throw ExtractorError(msg);
}

// Traverse obj along path, return the string value or nullopt.
std::optional<std::string> trav_str(const Value& obj, const TravPath& path) {
    Value v = traverse_obj(obj, path);
    return v.is_string() ? std::optional<std::string>(v.as_string()) : std::nullopt;
}
std::optional<long long> jint_opt(const Value* v) {
    return v ? int_or_none(*v) : std::nullopt;
}
std::optional<std::string> jstr_opt(const Value* v) {
    return (v && v->is_string()) ? std::optional<std::string>(v->as_string()) : std::nullopt;
}
std::optional<double> fnum_opt(const Value* v) {
    return v ? float_or_none(*v) : std::nullopt;
}

// ---- trunews.py ----
IE_CLASS(TruNewsIE, "TruNews",
         R"RE(https?://(?:www\.)?trunews\.com/stream/(?P<id>[^/?#&]+))RE")
    std::string display_id = *match_id(url);
    auto data = ctx.json(
        "https://api.zype.com/videos", display_id, true, std::nullopt,
        {{"app_key", "PUVKp9WgGUb3-JUw6EqafLx8tFVP6VKZTWbUOR-HOm__g4fNDt1bCsm_LgYf_k9H"},
         {"per_page", "1"},
         {"active", "true"},
         {"friendly_title", display_id}});
    if (!data) throw ExtractorError("Unable to download API JSON");
    const Value* resp = data->find("response");
    if (!resp || !resp->is_array() || resp->as_array().empty())
        throw ExtractorError("Unable to extract Zype id");
    const Value* zid = resp->as_array()[0].find("_id");
    if (!zid || !zid->is_string()) throw ExtractorError("Unable to extract Zype id");
    return url_result("https://player.zype.com/embed/" + zid->as_string() +
                          ".js?api_key=X5XnahkjCwJrT_l5zUqypnaLEObotyvtUKJWWlONxDoHVjP8vqxlArLV8llxMbyt",
                      "Zype", zid->as_string());
IE_END

// ---- skynewsau.py ----
IE_CLASS(SkyNewsAUIE, "SkyNewsAU",
         R"RE(https?://(?:www\.)?skynews\.com\.au/[^/]+/[^/]+/[^/]+/video/(?P<id>[a-z0-9]+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::string embedcode =
        rx_fatal(ctx, {R"RE(embedcode\s?=\s?\"([^\"]+)\")RE"}, *webpage, "embedcode");
    auto data_json = ctx.json(
        "https://content.api.news/v3/videos/brightcove/" + embedcode +
            "?api_key=6krsj3w249nk779d8fukqx9f",
        video_id);
    if (!data_json) throw ExtractorError("Unable to download API JSON");
    const Value* content = data_json->find("content");
    if (!content) throw ExtractorError("Unable to extract content");
    size_t dash = embedcode.find('-');
    std::string account = dash == std::string::npos ? embedcode : embedcode.substr(0, dash);
    std::string bc_id = dash == std::string::npos ? embedcode : embedcode.substr(dash + 1);
    Value out = url_result(
        "https://players.brightcove.net/" + account +
            "/default_default/index.html?videoId=" + bc_id,
        "BrightcoveNew", video_id, std::nullopt, true);
    out.set("title", str_or_null(jstr(*content, "caption")));
    std::optional<std::string> created;
    if (const Value* date = content->find("date")) created = jstr(*date, "created");
    if (created) {
        if (auto d = unified_strdate(*created)) out.set("upload_date", Value(*d));
    }
    return out;
IE_END

// ---- tfo.py (_WORKING=False) ----
class TFOIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "TFO"; }
    std::string valid_url() const override {
        return R"RE(https?://(?:www\.)?tfo\.org/(?:en|fr)/(?:[^/]+/){2}(?P<id>\d+))RE";
    }
    bool working() const override { return false; }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url);
        // Python: _request_webpage(HEADRequest('http://www.tfo.org/')).
        // The C++ fetcher has no HEAD method, so this is a plain fetch;
        // the response body is unused (the call only seeds cookies).
        // Python reads the 'tfo-session' cookie afterwards; the C++
        // port has no cookie store, so the header is sent empty.
        (void)request_webpage(ctx.fetch, "http://www.tfo.org/", video_id);
        std::string body = "{\"product_id\": \"" + (video_id ? *video_id : std::string()) + "\"}";
        auto infos = download_json(ctx.fetch, "http://www.tfo.org/api/web/video/get_infos",
                                   video_id, std::nullopt, true, body,
                                   {{"X-tfo-session", ""}});
        if (!infos) throw ExtractorError("Unable to download API JSON");
        if (const Value* success = infos->find("success")) {
            if (success->is_number() && success->as_number() == 0) {
                const Value* code = infos->find("code");
                if (code && code->is_string() && code->as_string() == "ErrGeoBlocked")
                    raise_geo_restricted_g7("This video is not available in your country");
                std::string msg = "TFO said: ";
                if (const Value* m = infos->find("msg")) {
                    if (m->is_string()) {
                        if (auto c = clean_html(m->as_string())) msg += *c;
                    }
                }
                throw ExtractorError(msg);
            }
        }
        const Value* video_data = infos->find("data");
        if (!video_data) throw ExtractorError("Unable to extract video data");
        Value out = url_result("limelight:media:" + jstr(*video_data, "llid").value_or(""),
                               "LimelightMedia", video_id, std::nullopt, true);
        out.set("title", str_or_null(jstr(*video_data, "title")));
        out.set("description", str_or_null(jstr(*video_data, "description")));
        out.set("series", str_or_null(jstr(*video_data, "collection")));
        out.set("season_number", ll_or_null(jint_opt(video_data->find("season"))));
        out.set("episode_number", ll_or_null(jint_opt(video_data->find("episode"))));
        out.set("duration", ll_or_null(jint_opt(video_data->find("duration"))));
        return out;
    }
};

// ---- israelnationalnews.py ----
IE_CLASS(IsraelNationalNewsIE, "IsraelNationalNews",
         R"RE(https?://(?:www\.)?israelnationalnews\.com/news/(?P<id>\d+))RE")
    auto video_id = match_id(url);
    auto article_json = ctx.json(
        "https://www.israelnationalnews.com/Generic/NewAPI/Item?type=0&Item=" +
            (video_id ? *video_id : std::string()),
        video_id);
    if (!article_json) throw ExtractorError("Unable to download API JSON");
    Value urls = traverse_obj(*article_json,
                              {TravKey::str_key("Content2"), TravKey::ellipsis(),
                               TravKey::str_key("content"), TravKey::ellipsis(),
                               TravKey::str_key("attrs"), TravKey::str_key("src")});
    std::vector<std::string> matches;
    if (urls.is_array()) {
        for (const Value& u : urls.as_array())
            if (u.is_string()) matches.push_back(u.as_string());
    }
    if (matches.empty()) throw ExtractorError("This article does not have any videos");
    return playlist_from_matches(matches, video_id, std::nullopt, "Youtube");
IE_END

// ---- radiozet.py ----
IE_CLASS(RadioZetPodcastIE, "RadioZetPodcast",
         R"RE(https?://player\.radiozet\.pl\/Podcasty/.*?/(?P<id>.+))RE")
    std::string display_id = *match_id(url);
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::string podcast_id = html_rx_fatal(
        ctx,
        {R"RE(<div.*?\sid="player".*?\sdata-id=['"]([^'"]+)['"])RE"},
        *webpage, "podcast id");
    auto data = ctx.json(
        "https://player.radiozet.pl/api/podcasts/getPodcast/(node)/" + podcast_id +
            "/(station)/radiozet",
        display_id);
    if (!data) throw ExtractorError("Unable to download API JSON");
    const Value* d0 = nullptr;
    if (const Value* d = data->find("data")) {
        if (d->is_array() && !d->as_array().empty()) d0 = &d->as_array()[0];
    }
    if (!d0) throw ExtractorError("Unable to extract podcast data");
    auto desc = trav_str(*d0, {TravKey::str_key("program"), TravKey::str_key("desc")});
    auto stream = trav_str(*d0, {TravKey::str_key("player"), TravKey::str_key("stream")});
    auto thumb = trav_str(*d0, {TravKey::str_key("program"), TravKey::str_key("image"),
                                TravKey::str_key("original")});
    auto series = trav_str(*d0, {TravKey::str_key("program"), TravKey::str_key("title")});
    auto creator = trav_str(*d0, {TravKey::str_key("presenter"), TravKey::int_key(0),
                                  TravKey::str_key("title")});
    auto strip = [](const std::optional<std::string>& s) {
        return s ? strip_or_none(Value(*s)) : std::nullopt;
    };
    Value out = Value::object({
        {"id", Value(podcast_id)},
        {"display_id", Value(display_id)},
        {"title", str_or_null(strip(trav_str(*d0, {TravKey::str_key("title") })))},
        {"description", str_or_null(strip(desc))},
        {"release_timestamp", ll_or_null(jint_opt(d0->find("published_date")))},
        {"url", str_or_null(stream)},
        {"thumbnail", str_or_null(thumb)},
        {"duration", ll_or_null(int_or_none(traverse_obj(
                         *d0, {TravKey::str_key("player"), TravKey::str_key("duration")})))},
        {"series", str_or_null(strip(series))},
        {"creator", str_or_null(strip(creator))},
    });
    return out;
IE_END

// ---- foxsports.py ----
IE_CLASS(FoxSportsIE, "FoxSports",
         R"RE(https?://(?:www\.)?foxsports\.com/watch/(?P<id>[\w-]+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value json_ld = search_json_ld(*webpage, video_id, false);
    auto data = ctx.json(
        "https://api3.fox.com/v2.0/vodplayer/sportsclip/" + (video_id ? *video_id : std::string()),
        video_id, true, std::nullopt, {},
        {{"x-api-key", "cf289e299efdfa39fb6316f259d1de93"}});
    if (!data) throw ExtractorError("Unable to download API JSON");
    std::string preplay_url = jstr(*data, "url").value_or("");
    // Python: _request_webpage(HEADRequest(data['url'])).url — the final
    // URL after redirects. The C++ fetcher has no HEAD method, so this
    // is a plain fetch; the body is ignored.
    auto resp = request_webpage(ctx.fetch, preplay_url, video_id);
    std::string final_url = resp ? resp->final_url : preplay_url;
    Value out = url_result(
        smuggle_url(final_url, Value::object({{"Origin", Value("https://www.foxsports.com")}})),
        "UplynkPreplay", std::nullopt, std::nullopt, true);
    out.set("display_id", str_or_null(video_id));
    std::optional<std::string> title = jstr(*data, "name");
    if (!title) title = jstr(json_ld, "title");
    out.set("title", str_or_null(title));
    std::optional<std::string> desc = jstr(*data, "description");
    if (!desc) desc = jstr(json_ld, "description");
    out.set("description", str_or_null(desc));
    out.set("duration", num_or_null(fnum_opt(data->find("durationInSeconds"))));
    const Value* ts = json_ld.find("timestamp");
    out.set("timestamp", ts ? *ts : Value());
    const Value* thumbs = json_ld.find("thumbnails");
    out.set("thumbnails", thumbs ? *thumbs : Value());
    Value old_ids = Value::array(
        {Value(archive_id("FoxSports", video_id ? *video_id : std::string()))});
    out.set("_old_archive_ids", old_ids);
    return out;
IE_END

// ---- projectveritas.py (_WORKING=False) ----
class ProjectVeritasIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "ProjectVeritas"; }
    std::string valid_url() const override {
        return R"RE(https?://(?:www\.)?projectveritas\.com/(?P<type>news|video)/(?P<id>[^/?#]+))RE";
    }
    bool working() const override { return false; }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto m = match_valid_url(url);
        std::string video_id = m.first.count("id") ? m.first["id"] : "";
        std::string video_type = m.first.count("type") ? m.first["type"] : "";
        auto data_json = ctx.json("https://www.projectveritas.com/page-data/" + video_type + "/" +
                                      video_id + "/page-data.json",
                                  video_id);
        if (!data_json) throw ExtractorError("Unable to download API JSON");
        const Value* result = data_json->find("result");
        const Value* data = result ? result->find("data") : nullptr;
        if (!data) throw ExtractorError("Unable to extract data");
        Value main_data = traverse_obj(
            *data, {TravPath{TravKey::str_key("video")}, TravPath{TravKey::str_key("post")}});
        if (!main_data.is_object()) throw ExtractorError("Unable to extract video data");
        auto thumb = trav_str(main_data, {TravKey::str_key("image"), TravKey::str_key("ogImage"),
                                          TravKey::str_key("src")});
        if (thumb) {
            std::string t = *thumb;
            size_t pos = 0;
            while ((pos = t.find("//", pos)) != std::string::npos) t.erase(pos, 2);
            thumb = t;
        }
        TraverseOptions no_all;
        no_all.get_all = false;
        no_all.expected_type_name = "dict";
        Value mux_asset = traverse_obj(
            main_data,
            {TravPath{TravKey::str_key("muxAsset")},
             TravPath{TravKey::str_key("body"), TravKey::str_key("json"),
                      TravKey::str_key("content"), TravKey::ellipsis(),
                      TravKey::str_key("data"), TravKey::str_key("target"),
                      TravKey::str_key("fields"), TravKey::str_key("muxAsset")}},
            no_all);
        if (!mux_asset.is_object())
            throw ExtractorError("No video on the provided url.");
        auto playback_id = trav_str(mux_asset, {TravKey::str_key("playbackId")});
        if (!playback_id)
            playback_id = trav_str(mux_asset, {TravKey::str_key("en-US"),
                                               TravKey::str_key("playbackId")});
        if (!playback_id) throw ExtractorError("Unable to extract playback id");
        video_id = jstr(main_data, "id").value_or(video_id);
        auto formats = ctx.m3u8_formats("https://stream.mux.com/" + *playback_id + ".m3u8",
                                        video_id);
        Value out = Value::object({
            {"id", Value(video_id)},
            {"title", str_or_null(jstr(main_data, "title"))},
            {"thumbnail", str_or_null(thumb)},
            {"formats", Value(formats)},
        });
        auto date = jstr(main_data, "date");
        if (date) {
            if (auto d = unified_strdate(*date)) out.set("upload_date", Value(*d));
        }
        return out;
    }
};

// ---- amcnetworks.py ----
IE_CLASS(AMCNetworksIE, "AMCNetworks",
         R"RE(https?://(?:www\.)?(?:amc|bbcamerica|ifc|(?:we|sundance)tv)\.com/(?P<id>(?:movies|shows(?:/[^/?#]+)+)/[^/?#&]+))RE")
    std::string display_id = *match_id(url);
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value initial_data = search_json(
        R"RE(window\.initialData\s*=\s*JSON\.parse\(String\.raw`)RE", *webpage,
        "initial data", display_id);
    auto str_transform = TravKey::transform([](const Value& v) -> std::optional<Value> {
        if (v.is_string()) return v;
        if (v.is_number()) return Value(value_to_string(v));
        return std::nullopt;
    });
    Value video_id_v = traverse_obj(initial_data,
                                    {TravKey::str_key("initialData"),
                                     TravKey::str_key("properties"), TravKey::str_key("videoId"),
                                     str_transform});
    if (!video_id_v.is_string())
        report_drm_g7(display_id);  // All locked videos are now DRM-protected
    std::string video_id = video_id_v.as_string();
    const Value* config = initial_data.find("config");
    const Value* bc = config ? config->find("brightcove") : nullptr;
    std::string account = bc ? jstr(*bc, "accountId").value_or("") : "";
    std::string player = bc ? jstr(*bc, "playerId").value_or("") : "";
    return url_result("https://players.brightcove.net/" + account + "/" + player +
                          "_default/index.html?videoId=" + video_id,
                      "BrightcoveNew", video_id);
IE_END

// ---- cinetecamilano.py ----
IE_CLASS(CinetecaMilanoIE, "CinetecaMilano",
         R"RE(https?://(?:www\.)?cinetecamilano\.it/film/(?P<id>\d+))RE")
    auto video_id = match_id(url);
    // Python reads the 'cnt-token' cookie for the Authorization header;
    // the C++ port has no cookie store, so the header is sent empty.
    // HTTP 500 / JSON decode errors raise login-required in Python;
    // here a failed download just throws ExtractorError.
    auto film_json = ctx.json("https://www.cinetecamilano.it/api/catalogo/" +
                                  (video_id ? *video_id : std::string()) + "/?",
                              video_id, true, std::nullopt, {},
                              {{"Referer", url}, {"Authorization", ""}});
    if (!film_json) throw ExtractorError("Unable to download API JSON");
    const Value* success = film_json->find("success");
    const Value* archive = film_json->find("archive");
    if (!success || !success->truthy() || !archive)
        throw ExtractorError("Video information not found");
    Value out = Value::object({
        {"id", Value(video_id ? *video_id : std::string())},
        {"title", str_or_null(jstr(*archive, "title"))},
        {"description",
         str_or_null(archive->find("description") ? strip_or_none(*archive->find("description"))
                                                  : std::nullopt)},
        {"duration", num_or_null(float_or_none(
                         archive->find("duration") ? *archive->find("duration") : Value(), 1, 60))},
        {"release_timestamp",
         ll_or_null(archive->find("updated_at") && archive->find("updated_at")->is_string()
                        ? parse_iso8601(archive->find("updated_at")->as_string(), ' ')
                        : std::nullopt)},
        {"modified_timestamp",
         ll_or_null(archive->find("created_at") && archive->find("created_at")->is_string()
                        ? parse_iso8601(archive->find("created_at")->as_string(), ' ')
                        : std::nullopt)},
    });
    std::string thumb_src;
    if (const Value* thumb = archive->find("thumb")) {
        if (const Value* s = thumb->find("src")) {
            if (s->is_string()) thumb_src = s->as_string();
        }
    }
    if (!thumb_src.empty()) {
        size_t pos = 0;
        while ((pos = thumb_src.find("/public/", pos)) != std::string::npos)
            thumb_src.replace(pos, 8, "/storage/");
        if (auto t = urljoin(url, thumb_src)) out.set("thumbnail", Value(*t));
    }
    std::string hls = trav_str(*archive, {TravKey::str_key("drm"), TravKey::str_key("hls")})
                          .value_or("");
    M3u8Opts opts;
    opts.ext = "mp4";
    auto formats = ctx.m3u8_formats(urljoin(url, hls).value_or(hls), video_id, opts);
    out.set("formats", Value(formats));
    return out;
IE_END

// ---- hotnewhiphop.py (_WORKING=False) ----
class HotNewHipHopIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "HotNewHipHop"; }
    std::string valid_url() const override {
        return R"RE(https?://(?:www\.)?hotnewhiphop\.com/.*\.(?P<id>.*)\.html)RE";
    }
    bool working() const override { return false; }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url);
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto video_url_base64 = rx_opt(ctx, {R"RE(data-path="(.*?)")RE"}, *webpage, "video URL");
        if (!video_url_base64) {
            std::string video_url = rx_fatal(
                ctx, {R"RE("contentUrl" content="(.*?)")RE"}, *webpage, "content URL");
            return url_result(video_url, "Youtube");
        }
        auto reqdata = urlencode_postdata(
            {{"mediaType", {"s"}}, {"mediaId", {video_id ? *video_id : std::string()}}});
        std::string reqdata_str(reqdata.begin(), reqdata.end());
        auto mkd = download_json(ctx.fetch, "http://www.hotnewhiphop.com/ajax/media/getActions/",
                                 video_id, std::nullopt, true, reqdata_str,
                                 {{"Content-Type", "application/x-www-form-urlencoded"}});
        if (!mkd || !mkd->contains("mediaKey"))
            throw ExtractorError("Did not get a media key");
        std::string redirect_url = base64_decode_str(*video_url_base64);
        // Python: _request_webpage(HEADRequest(redirect_url)).url — the
        // final URL after redirects. The C++ fetcher has no HEAD method.
        auto resp = request_webpage(ctx.fetch, redirect_url, video_id);
        std::string video_url = resp ? resp->final_url : redirect_url;
        if (video_url.size() >= 5 && video_url.compare(video_url.size() - 5, 5, ".html") == 0)
            throw ExtractorError("Redirect failed");
        std::optional<std::string> ogt = og_title(ctx, *webpage);
        Value out = Value::object({
            {"id", Value(video_id ? *video_id : std::string())},
            {"url", Value(video_url)},
            {"title", str_or_null(ogt ? std::optional<std::string>(trim(*ogt)) : std::nullopt)},
            {"thumbnail", str_or_null(og_thumb(ctx, *webpage))},
        });
        return out;
    }
};

// ---- mocha.py ----
IE_CLASS(MochaVideoIE, "MochaVideo",
         R"RE(https?://video\.mocha\.com\.vn/(?P<video_slug>[\w-]+))RE")
    auto m = match_valid_url(url);
    std::string video_slug = m.first.count("video_slug") ? m.first["video_slug"] : "";
    auto data = ctx.json(
        "http://apivideo.mocha.com.vn:8081/onMediaBackendBiz/mochavideo/getVideoDetail",
        video_slug, true, std::nullopt, {{"url", url}, {"token", ""}});
    if (!data) throw ExtractorError("Unable to download API JSON");
    const Value* detail = nullptr;
    if (const Value* d = data->find("data")) detail = d->find("videoDetail");
    if (!detail) throw ExtractorError("Unable to extract video data");
    std::string video_id = jstr_or_num(*detail, "id").value_or(video_slug);
    std::vector<Value> formats;
    Value subtitles = Value::object({});
    std::vector<const Value*> video_urls;
    if (const Value* lr = detail->find("list_resolution")) {
        if (lr->is_array()) {
            for (const Value& v : lr->as_array()) video_urls.push_back(&v);
        }
    }
    const Value* orig = detail->find("original_path");
    if (orig) video_urls.push_back(orig);
    for (const Value* video : video_urls) {
        if (video->is_string()) {
            formats.push_back(Value::object({{"url", Value(video->as_string())},
                                             {"ext", Value("mp4")}}));
        } else if (video->is_object()) {
            std::string vpath = jstr(*video, "video_path").value_or("");
            M3u8Opts opts;
            opts.ext = "mp4";
            auto fmts_subs = ctx.m3u8_formats_and_subtitles(vpath, video_id, opts);
            for (const Value& f : fmts_subs.first) formats.push_back(f);
            subtitles = merge_subtitles({subtitles, fmts_subs.second});
        }
    }
    Value out = Value::object({
        {"id", Value(video_id)},
        {"display_id", Value(jstr(*detail, "slug").value_or(video_slug))},
        {"title", str_or_null(jstr(*detail, "name"))},
        {"formats", Value(formats)},
        {"subtitles", subtitles},
        {"description", str_or_null(jstr(*detail, "description"))},
        {"duration", ll_or_null(jint_opt(detail->find("durationS")))},
        {"view_count", ll_or_null(jint_opt(detail->find("total_view")))},
        {"like_count", ll_or_null(jint_opt(detail->find("total_like")))},
        {"dislike_count", ll_or_null(jint_opt(detail->find("total_unlike")))},
        {"thumbnail", str_or_null(jstr(*detail, "image_path_thumb"))},
        {"timestamp",
         ll_or_null(detail->find("publish_time")
                        ? int_or_none(*detail->find("publish_time"), 1000)
                        : std::nullopt)},
        {"is_live", Value(detail->find("isLive") ? detail->find("isLive")->truthy() : false)},
        {"channel", str_or_null(trav_str(*detail, {TravKey::str_key("channels"),
                                                    TravKey::str_key("0"),
                                                    TravKey::str_key("name")}))},
        {"channel_id", str_or_null(trav_str(*detail, {TravKey::str_key("channels"),
                                                       TravKey::str_key("0"),
                                                       TravKey::str_key("id")}))},
        {"channel_follower_count",
         ll_or_null(int_or_none(traverse_obj(*detail, {TravKey::str_key("channels"),
                                                        TravKey::str_key("0"),
                                                        TravKey::str_key("numfollow")})))},
        {"comment_count", ll_or_null(jint_opt(detail->find("total_comment")))},
    });
    Value cats = traverse_obj(*detail, {TravKey::str_key("categories"), TravKey::ellipsis(),
                                        TravKey::str_key("categoryname")});
    out.set("categories", cats.is_array() ? cats : Value::array({}));
    return out;
IE_END

// ---- gotostage.py ----
IE_CLASS(GoToStageIE, "GoToStage",
         R"RE(https?://(?:www\.)?gotostage\.com/channel/[a-z0-9]+/recording/(?P<id>[a-z0-9]+)/watch)RE")
    auto video_id = match_id(url);
    auto metadata_v = ctx.json("https://api.gotostage.com/contents?ids=" +
                                   (video_id ? *video_id : std::string()),
                               video_id);
    if (!metadata_v || !metadata_v->is_array() || metadata_v->as_array().empty())
        throw ExtractorError("Unable to download video metadata");
    const Value& metadata = metadata_v->as_array()[0];
    // Python posts a fake registration (product / resourceType /
    // productReferenceKey from metadata, fixed foo/bar user).
    std::string reg_body = std::string("{\"product\": \"") +
                           jstr(metadata, "product").value_or("") + "\", \"resourceType\": \"" +
                           jstr(metadata, "contentType").value_or("") +
                           "\", \"productReferenceKey\": \"" +
                           jstr(metadata, "productRefKey").value_or("") +
                           "\", \"firstName\": \"foo\", \"lastName\": \"bar\", "
                           "\"email\": \"foobar@example.com\"}";
    // Python passes expected_status=409; the C++ fetcher has no status
    // handling, so the body is read regardless.
    auto reg = download_json(ctx.fetch, "https://api-registrations.logmeininc.com/registrations",
                             video_id, std::nullopt, true, reg_body,
                             {{"Content-Type", "application/json"}});
    if (!reg) throw ExtractorError("Unable to register user");
    std::string regkey = jstr(*reg, "registrationKey").value_or("");
    auto content_response = ctx.json(
        "https://api.gotostage.com/contents/" + (video_id ? *video_id : std::string()) +
            "/asset",
        video_id, true, std::nullopt, {}, {{"x-registrantkey", regkey}});
    if (!content_response) throw ExtractorError("Unable to get download url");
    Value out = Value::object({
        {"id", Value(video_id ? *video_id : std::string())},
        {"title", str_or_null(jstr(metadata, "title"))},
        {"url", str_or_null(jstr(*content_response, "cdnLocation"))},
        {"ext", Value("mp4")},
        {"thumbnail", str_or_null([&]() -> std::optional<std::string> {
             auto u = trav_str(metadata, {TravKey::str_key("thumbnail"),
                                          TravKey::str_key("location")});
             if (!u) return std::nullopt;
             return url_or_none(*u);
         }())},
        {"duration", num_or_null(fnum_opt(metadata.find("duration")))},
        {"is_live", Value(false)},
    });
    Value cats = Value::array({str_or_null(jstr(metadata, "category"))});
    out.set("categories", cats);
    return out;
IE_END

// ---- reuters.py (_WORKING=False) ----
class ReutersIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Reuters"; }
    std::string valid_url() const override {
        return R"RE(https?://(?:www\.)?reuters\.com/.*?\?.*?videoId=(?P<id>[0-9]+))RE";
    }
    bool working() const override { return false; }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url);
        auto webpage = ctx.webpage(
            "http://www.reuters.com/assets/iframe/yovideo?videoId=" +
                (video_id ? *video_id : std::string()),
            video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        std::string video_data_str = rx_fatal(
            ctx, {R"RE((?s)Reuters\.yovideo\.drawPlayer\((\{.*?\})\);)RE"}, *webpage,
            "video data");
        std::string video_data = js_to_json(video_data_str);
        auto get_json_value = [&](const std::string& key, bool fatal) {
            SearchOpts o;
            o.fatal = fatal;
            o.warn = ctx.warn;
            auto v = ctx.search({"\"" + key + "\"\\s*:\\s*\"([^\"]+)\""}, video_data, key, o);
            if (!v || !v->is_string()) return std::optional<std::string>();
            return std::optional<std::string>(v->as_string());
        };
        std::string title = unescape_html(get_json_value("title", true).value_or("")); 
        std::string flv = get_json_value("flv", true).value_or("");
        std::string mmid, fid;
        try {
            std::regex re(R"RE(,/(\d+)\?f=(\d+))RE");
            std::smatch m;
            if (!std::regex_search(flv, m, re)) throw RegexNotFoundError("Unable to extract mmid");
            mmid = m[1].str();
            fid = m[2].str();
        } catch (const std::regex_error&) {
            throw RegexNotFoundError("Unable to extract mmid");
        }
        auto mas_data = download_json(
            ctx.fetch, "http://mas-e.cds1.yospace.com/mas/" + mmid + "/" + fid + "?trans=json",
            video_id, std::nullopt, true, std::nullopt, {}, {},
            [](const std::string& s) { return js_to_json(s); });
        if (!mas_data) throw ExtractorError("Unable to download MAS JSON");
        std::vector<Value> formats;
        if (mas_data->is_array()) {
            for (const Value& f : mas_data->as_array()) {
                std::string f_url = jstr(f, "url").value_or("");
                if (f_url.empty()) continue;
                std::string method = jstr(f, "method").value_or("");
                if (method == "hls") {
                    M3u8Opts opts;
                    opts.ext = "mp4";
                    opts.m3u8_id = "hls";
                    opts.fatal = false;
                    auto fmts = ctx.m3u8_formats(f_url, video_id, opts);
                    for (const Value& fmt : fmts) formats.push_back(fmt);
                } else {
                    std::string container = jstr(f, "container").value_or("");
                    std::string ext = method == "mobile" ? "3gp" : container;
                    Value fmt = Value::object({
                        {"format_id", Value(ext)},
                        {"url", Value(f_url)},
                        {"ext", Value(ext)},
                    });
                    if (method != "mobile") fmt.set("container", Value(container));
                    else fmt.set("container", Value());
                    formats.push_back(fmt);
                }
            }
        }
        Value out = Value::object({
            {"id", Value(video_id ? *video_id : std::string())},
            {"title", Value(title)},
            {"thumbnail", str_or_null(get_json_value("thumb", false))},
            {"duration", ll_or_null([&]() -> std::optional<long long> {
                 auto s = get_json_value("seconds", false);
                 if (!s) return std::nullopt;
                 return int_or_none(Value(*s));
             }())},
            {"formats", Value(formats)},
        });
        return out;
    }
};

// ---- beacon.py ----
IE_CLASS(BeaconTvIE, "BeaconTv",
         R"RE(https?://(?:www\.)?beacon\.tv/content/(?P<id>[\w-]+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value nextjs = search_nextjs_data(*webpage, video_id);
    const Value* page_props = nullptr;
    if (const Value* props = nextjs.find("props")) page_props = props->find("pageProps");
    const Value* apollo = page_props ? page_props->find("__APOLLO_STATE__") : nullptr;
    const Value* content_data = nullptr;
    if (apollo) {
        for (const auto& [k, v] : apollo->as_object()) {
            if (k.rfind("Content:", 0) != 0) continue;
            if (!v.is_object()) continue;
            const Value* slug = v.find("slug");
            if (slug && slug->is_string() && video_id && slug->as_string() == *video_id) {
                content_data = &v;
                break;
            }
        }
    }
    if (!content_data) throw ExtractorError("Failed to extract content data");
    // traverse: (('contentVideo','video','videoData'),
    //            ('contentPodcast','podcast','audioData')), {json.loads}, {dict}, any
    Value jwplayer_data;
    for (const auto& path : {TravPath{TravKey::str_key("contentVideo"),
                                     TravKey::str_key("video"),
                                     TravKey::str_key("videoData")},
                             TravPath{TravKey::str_key("contentPodcast"),
                                      TravKey::str_key("podcast"),
                                      TravKey::str_key("audioData")}}) {
        Value v = traverse_obj(*content_data, path);
        if (v.is_string()) {
            auto parsed = parse_json_ie(v.as_string(), video_id, nullptr, false);
            if (parsed && parsed->is_object()) {
                jwplayer_data = *parsed;
                break;
            }
        }
    }
    if (!jwplayer_data.is_object()) {
        std::string ctype = jstr(*content_data, "contentType").value_or("");
        if (ctype != "videoPodcast" && ctype != "video" && ctype != "podcast")
            throw ExtractorError("Content is not a video/podcast");
        std::string tier = trav_str(*content_data, {TravKey::str_key("contentTier"),
                                                     TravKey::str_key("__ref")})
                               .value_or("");
        if (tier != "MemberTier:65b258d178f89be87b4dc0a4")
            raise_login_required_g7("This video/podcast is for members only");
        throw ExtractorError("Failed to extract content");
    }
    Value info = parse_jwplayer_data(jwplayer_data, video_id, true, std::nullopt, std::nullopt,
                                     std::nullopt, ctx.manifests, ctx.warn);
    // **traverse_obj(content_data, {...}) — later keys win over jwplayer.
    auto title = trav_str(*content_data, {TravKey::str_key("title")});
    if (title) info.set("title", Value(*title));
    auto desc = trav_str(*content_data, {TravKey::str_key("description")});
    if (desc) info.set("description", Value(*desc));
    const Value* pub = content_data->find("publishedAt");
    if (pub && pub->is_string()) {
        if (auto ts = parse_iso8601(pub->as_string()))
            info.set("timestamp", Value(static_cast<double>(*ts)));
    }
    return info;
IE_END

// ---- ilpost.py ----
IE_CLASS(IlPostIE, "IlPost",
         R"RE(https?://(?:www\.)?ilpost\.it/episodes/(?P<id>[^/?#]+))RE")
    std::string display_id = *match_id(url);
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value endpoint_metadata = search_json(R"RE(var\s+ilpostpodcast\s*=)RE", *webpage, "metadata",
                                          display_id);
    std::string episode_id = jstr(endpoint_metadata, "post_id").value_or("");
    std::string podcast_id = jstr(endpoint_metadata, "podcast_id").value_or("");
    std::string ajax_url = jstr(endpoint_metadata, "ajax_url").value_or("");
    std::string cookie = jstr(endpoint_metadata, "cookie").value_or("");
    auto reqdata = urlencode_postdata({{"action", {"checkpodcast"}},
                                       {"cookie", {cookie}},
                                       {"post_id", {episode_id}},
                                       {"podcast_id", {podcast_id}}});
    std::string reqdata_str(reqdata.begin(), reqdata.end());
    auto podcast_metadata = download_json(ctx.fetch, ajax_url, display_id, std::nullopt, true,
                                          reqdata_str);
    if (!podcast_metadata) throw ExtractorError("Unable to download API JSON");
    // traverse: ('data', 'postcastList', lambda _, v: str(v['id']) ==
    // episode_id, {dict}), get_all=False
    Value episode;
    if (const Value* data = podcast_metadata->find("data")) {
        if (const Value* list = data->find("postcastList")) {
            if (list->is_array()) {
                for (const Value& v : list->as_array()) {
                    if (!v.is_object()) continue;
                    const Value* idv = v.find("id");
                    std::string idstr;
                    if (idv) {
                        if (idv->is_string()) idstr = idv->as_string();
                        else if (idv->is_number()) idstr = value_to_string(*idv);
                    }
                    if (idstr == episode_id) {
                        episode = v;
                        break;
                    }
                }
            }
        }
    }
    if (!episode.is_object()) throw ExtractorError("Episode could not be extracted");
    auto str_transform = TravKey::transform([](const Value& v) -> std::optional<Value> {
        if (v.is_string()) return v;
        if (v.is_number()) return Value(value_to_string(v));
        return std::nullopt;
    });
    Value out = Value::object({
        {"id", Value(episode_id)},
        {"display_id", Value(display_id)},
        {"series_id", Value(podcast_id)},
        {"vcodec", Value("none")},
    });
    Value fields = traverse_obj(
        episode,
        TravKey::dict_key({
            {Value("title"), {TravKey::str_key("title"), str_transform}},
            {Value("description"), {TravKey::str_key("description"), str_transform}},
            {Value("url"),
             {TravKey::str_key("podcast_raw_url"),
              TravKey::transform([](const Value& v) -> std::optional<Value> {
                  if (v.is_string()) {
                      if (auto u = url_or_none(v.as_string())) return Value(*u);
                  }
                  return std::nullopt;
              })}},
            {Value("thumbnail"),
             {TravKey::str_key("image"),
              TravKey::transform([](const Value& v) -> std::optional<Value> {
                  if (v.is_string()) {
                      if (auto u = url_or_none(v.as_string())) return Value(*u);
                  }
                  return std::nullopt;
              })}},
            {Value("timestamp"),
             {TravKey::str_key("timestamp"),
              TravKey::transform([](const Value& v) -> std::optional<Value> {
                  if (auto i = int_or_none(v)) return Value(static_cast<double>(*i));
                  return std::nullopt;
              })}},
            {Value("duration"),
             {TravKey::str_key("milliseconds"),
              TravKey::transform([](const Value& v) -> std::optional<Value> {
                  if (auto f = float_or_none(v, 1000)) return Value(*f);
                  return std::nullopt;
              })}},
            {Value("availability"),
             {TravKey::str_key("free"),
              TravKey::transform([](const Value& v) -> std::optional<Value> {
                  return Value(v.truthy() ? "public" : "subscriber_only");
              })}},
        }));
    if (fields.is_object()) {
        for (const auto& [k, v] : fields.as_object()) out.set(k, v);
    }
    return out;
IE_END

// ---- melonvod.py ----
IE_CLASS(MelonVODIE, "MelonVOD",
         R"RE(https?://vod\.melon\.com/video/detail2\.html?\?.*?mvId=(?P<id>[0-9]+))RE")
    auto video_id = match_id(url);
    auto play_info = ctx.json("http://vod.melon.com/video/playerInfo.json", video_id, true,
                              std::nullopt, {{"mvId", video_id ? *video_id : std::string()}});
    if (!play_info) throw ExtractorError("Unable to download player info JSON");
    const Value* mv_info = play_info->find("mvInfo");
    std::string title = mv_info ? jstr(*mv_info, "MVTITLE").value_or("") : "";
    auto info = ctx.json("http://vod.melon.com/delivery/streamingInfo.json", video_id, true,
                         std::nullopt,
                         {{"contsId", video_id ? *video_id : std::string()},
                          {"contsType", "VIDEO"}});
    if (!info) throw ExtractorError("Unable to download streaming info JSON");
    const Value* stream_info = info->find("streamingInfo");
    if (!stream_info) throw ExtractorError("Unable to extract streaming info");
    M3u8Opts opts;
    opts.m3u8_id = "hls";
    auto formats = ctx.m3u8_formats(jstr(*stream_info, "encUrl").value_or(""), video_id, opts);
    std::optional<std::string> artist;
    if (const Value* al = play_info->find("artistList")) {
        if (al->is_array()) {
            std::string joined;
            for (const Value& a : al->as_array()) {
                if (!a.is_object()) continue;
                auto n = jstr(a, "ARTISTNAMEWEBLIST");
                if (!n) continue;
                if (!joined.empty()) joined += ", ";
                joined += *n;
            }
            if (!joined.empty()) artist = joined;
        }
    }
    std::optional<std::string> thumbnail;
    if (const Value* sd = info->find("staticDomain")) {
        if (sd->is_string()) {
            thumbnail = urljoin(sd->as_string(), jstr(*stream_info, "imgPath").value_or(""));
        }
    }
    std::optional<std::string> upload_date;
    if (auto d = jstr(*stream_info, "mvSvcOpenDt")) {
        if (d->size() >= 8) upload_date = d->substr(0, 8);
        else if (!d->empty()) upload_date = *d;
        if (upload_date && upload_date->empty()) upload_date = std::nullopt;
    }
    Value out = Value::object({
        {"id", Value(video_id ? *video_id : std::string())},
        {"title", Value(title)},
        {"artist", str_or_null(artist)},
        {"thumbnail", str_or_null(thumbnail)},
        {"upload_date", str_or_null(upload_date)},
        {"duration", ll_or_null(jint_opt(stream_info->find("playTime")))},
        {"formats", Value(formats)},
    });
    return out;
IE_END

// ---- pearvideo.py ----
IE_CLASS(PearVideoIE, "PearVideo",
         R"RE(https?://(?:www\.)?pearvideo\.com/video_(?P<id>\d+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::vector<Value> formats;
    for (const auto& row : findall_regex(
             R"RE(([a-zA-Z]+)Url\s*=\s*(["'])(?P<url>(?:https?:)?//.+?)\2)RE", *webpage)) {
        if (row.size() < 4) continue;
        std::string fid = row[1];
        std::string furl = row[3];
        formats.push_back(Value::object({
            {"url", Value(furl)},
            {"format_id", Value(fid)},
            {"quality", Value(static_cast<double>(qualities_quality(
                         {"ldflv", "ld", "sdflv", "sd", "hdflv", "hd", "src"}, fid)))},
        }));
    }
    if (formats.empty()) {
        auto info = ctx.json("https://www.pearvideo.com/videoStatus.jsp", video_id, true,
                             std::nullopt, {{"contId", video_id ? *video_id : std::string()}},
                             {{"Referer", url}});
        if (!info) throw ExtractorError("Unable to download video status JSON");
        std::string system_time = jstr(*info, "systemTime").value_or("");
        Value videos = traverse_obj(*info, {TravKey::str_key("videoInfo"),
                                            TravKey::str_key("videos")});
        if (videos.is_object()) {
            for (const auto& [k, v] : videos.as_object()) {
                if (!v.is_string() || v.as_string().empty()) continue;
                std::string u = v.as_string();
                if (k == "srcUrl" && !system_time.empty()) {
                    size_t pos = 0;
                    while ((pos = u.find(system_time, pos)) != std::string::npos)
                        u.replace(pos, system_time.size(),
                                  "cont-" + (video_id ? *video_id : std::string()));
                }
                formats.push_back(
                    Value::object({{"format_id", Value(k)}, {"url", Value(u)}}));
            }
        }
    }
    // Python's title patterns use a (?!\1) lookahead, which std::regex
    // cannot express; the first (h1) pattern is enough for the fixture,
    // with the og title as fallback.
    std::optional<std::string> title = rx_group_opt(
        ctx, {R"RE(<h1[^>]+class=(["'])video-tt\1[^>]*>(?P<value>[^<]+))RE"}, *webpage, "title",
        "value");
    if (!title) title = og_title(ctx, *webpage);
    std::optional<std::string> description = rx_group_opt(
        ctx, {R"RE(<div[^>]+class=(["'])summary\1[^>]*>(?P<value>[^<]+))RE"}, *webpage,
        "description", "value");
    if (!description) description = html_search_meta({"Description"}, *webpage);
    std::optional<long long> timestamp;
    {
        auto ds = rx_opt(ctx, {R"RE(<div[^>]+class=["']date["'][^>]*>([^<]+))RE"}, *webpage,
                         "timestamp");
        if (ds) timestamp = unified_timestamp(*ds);
    }
    Value out = Value::object({
        {"id", Value(video_id ? *video_id : std::string())},
        {"title", str_or_null(title)},
        {"description", str_or_null(description)},
        {"timestamp", ll_or_null(timestamp)},
        {"formats", Value(formats)},
    });
    return out;
IE_END

// ---- bongacams.py ----
IE_CLASS(BongaCamsIE, "BongaCams",
         R"RE(https?://(?P<host>(?:[^/]+\.)?bongacams\d*\.(?:com|net))/(?P<id>[^/?&#]+))RE")
    auto m = match_valid_url(url);
    std::string host = m.first.count("host") ? m.first["host"] : "";
    std::string channel_id = m.first.count("id") ? m.first["id"] : "";
    auto reqdata = urlencode_postdata(
        {{"method", {"getRoomData"}}, {"args[]", {channel_id}}, {"args[]", {"false"}}});
    std::string reqdata_str(reqdata.begin(), reqdata.end());
    auto amf = download_json(ctx.fetch, "https://" + host + "/tools/amf.php", channel_id,
                             std::nullopt, true, reqdata_str,
                             {{"X-Requested-With", "XMLHttpRequest"}});
    if (!amf) throw ExtractorError("Unable to download AMF JSON");
    std::string server_url;
    if (const Value* ld = amf->find("localData"))
        server_url = jstr(*ld, "videoServerUrl").value_or("");
    std::string uploader_id = channel_id;
    std::optional<std::string> uploader;
    std::optional<long long> like_count;
    if (const Value* pd = amf->find("performerData")) {
        if (auto u = jstr(*pd, "username")) uploader_id = *u;
        uploader = jstr(*pd, "displayName");
        like_count = jint_opt(pd->find("loversCount"));
    }
    M3u8Opts opts;
    opts.m3u8_id = "hls";
    opts.live = true;
    auto formats = ctx.m3u8_formats(server_url + "/hls/stream_" + uploader_id + "/playlist.m3u8",
                                    channel_id, opts);
    Value out = Value::object({
        {"id", Value(channel_id)},
        {"title", Value(uploader.value_or(uploader_id))},
        {"uploader", str_or_null(uploader)},
        {"uploader_id", Value(uploader_id)},
        {"like_count", ll_or_null(like_count)},
        {"age_limit", Value(18)},
        {"is_live", Value(true)},
        {"formats", Value(formats)},
    });
    return out;
IE_END

// ---- goodgame.py ----
IE_CLASS(GoodGameIE, "goodgame:stream",
         R"RE(https?://goodgame\.ru/(?P<id>[\w.*-]+))RE")
    std::string channel_name = *match_id(url);
    auto response = ctx.json("https://goodgame.ru/api/4/users/" + channel_name + "/stream",
                             channel_name);
    if (!response) throw ExtractorError("Unable to download API JSON");
    std::string player_id = jstr(*response, "streamkey").value_or("");
    std::vector<Value> formats;
    Value subtitles = Value::object({});
    const Value* status = response->find("status");
    if (status && status->truthy()) {
        auto fmts_subs = ctx.m3u8_formats_and_subtitles(
            "https://hls.goodgame.ru/manifest/" + player_id + "_master.m3u8", channel_name);
        formats = fmts_subs.first;
        subtitles = fmts_subs.second;
    } else {
        raise_no_formats_g7("User is offline");
    }
    Value out = Value::object({
        {"id", Value(player_id)},
        {"formats", Value(formats)},
        {"subtitles", subtitles},
        {"is_live", Value(!formats.empty())},
    });
    auto str_transform = TravKey::transform([](const Value& v) -> std::optional<Value> {
        if (v.is_string()) return v;
        if (v.is_number()) return Value(value_to_string(v));
        return std::nullopt;
    });
    auto str_or_none_transform =
        TravKey::transform([](const Value& v) -> std::optional<Value> {
            if (auto s = str_or_none(v)) return Value(*s);
            return std::nullopt;
        });
    auto url_or_none_transform =
        TravKey::transform([](const Value& v) -> std::optional<Value> {
            if (v.is_string()) {
                if (auto u = url_or_none(v.as_string())) return Value(*u);
            }
            return std::nullopt;
        });
    Value fields = traverse_obj(
        *response,
        TravKey::dict_key({
            {Value("title"), {TravKey::str_key("title"), str_transform}},
            {Value("channel"), {TravKey::str_key("channelkey"), str_transform}},
            {Value("channel_id"), {TravKey::str_key("id"), str_or_none_transform}},
            {Value("channel_url"), {TravKey::str_key("link"), url_or_none_transform}},
            {Value("uploader"),
             {TravKey::str_key("streamer"), TravKey::str_key("username"), str_transform}},
            {Value("uploader_id"),
             {TravKey::str_key("streamer"), TravKey::str_key("id"), str_or_none_transform}},
            {Value("thumbnail"),
             {TravKey::str_key("preview"),
              TravKey::transform([](const Value& v) -> std::optional<Value> {
                  if (v.is_string()) {
                      if (auto u = url_or_none(v.as_string()))
                          return Value(proto_relative_url(*u, "https:"));
                  }
                  return std::nullopt;
              })}},
            {Value("concurrent_view_count"),
             {TravKey::str_key("viewers"),
              TravKey::transform([](const Value& v) -> std::optional<Value> {
                  if (auto i = int_or_none(v)) return Value(static_cast<double>(*i));
                  return std::nullopt;
              })}},
            {Value("channel_follower_count"),
             {TravKey::str_key("followers"),
              TravKey::transform([](const Value& v) -> std::optional<Value> {
                  if (auto i = int_or_none(v)) return Value(static_cast<double>(*i));
                  return std::nullopt;
              })}},
            {Value("age_limit"),
             {TravKey::str_key("adult"),
              TravKey::transform([](const Value& v) -> std::optional<Value> {
                  // Python: {bool}, {lambda x: 18 if x else None}
                  if (v.is_bool()) {
                      if (v.as_bool()) return Value(18);
                  }
                  return std::nullopt;
              })}},
        }));
    if (fields.is_object()) {
        for (const auto& [k, v] : fields.as_object()) out.set(k, v);
    }
    return out;
IE_END

// ---- pyvideo.py ----
IE_CLASS(PyvideoIE, "Pyvideo",
         R"RE(https?://(?:www\.)?pyvideo\.org/(?P<category>[^/]+)/(?P<id>[^/?#&.]+))RE")
    auto m = match_valid_url(url);
    std::string category = m.first.count("category") ? m.first["category"] : "";
    std::string video_id = m.first.count("id") ? m.first["id"] : "";
    std::vector<Value> entries;
    auto data = ctx.json("https://raw.githubusercontent.com/pyvideo/data/master/" + category +
                             "/videos/" + video_id + ".json",
                         video_id, false);
    if (data) {
        const Value* videos = data->find("videos");
        if (videos && videos->is_array()) {
            for (const Value& video : videos->as_array()) {
                std::string video_url = jstr(video, "url").value_or("");
                if (video_url.empty()) continue;
                if (jstr(video, "type").value_or("") == "youtube") {
                    entries.push_back(url_result(video_url, "Youtube"));
                } else {
                    entries.push_back(Value::object({
                        {"id", Value(jstr(*data, "id").value_or(
                                    std::to_string(static_cast<long long>(
                                        data->find("id") && data->find("id")->is_number()
                                            ? data->find("id")->as_number()
                                            : 0))))},
                        {"url", Value(video_url)},
                        {"title", str_or_null(jstr(*data, "title"))},
                        {"description",
                         str_or_null(jstr(*data, "description").has_value()
                                         ? jstr(*data, "description")
                                         : jstr(*data, "summary"))},
                        {"thumbnail", str_or_null(jstr(*data, "thumbnail_url"))},
                        {"duration", ll_or_null(jint_opt(data->find("duration")))},
                    }));
                }
            }
        }
        // Python: 'id': str(data.get('id') or video_id) — the id above
        // is recomputed per entry; fix it here to the Python form.
        for (Value& e : entries) {
            if (e.find("_type")) continue;
            const Value* did = data->find("id");
            std::string did_str;
            if (did && !did->is_null()) {
                if (did->is_string()) did_str = did->as_string();
                else if (did->is_number()) did_str = value_to_string(*did);
                else did_str = video_id;
            } else {
                did_str = video_id;
            }
            e.set("id", Value(did_str));
        }
    } else {
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        std::string title = og_title(ctx, *webpage).value_or("");
        auto media_urls = rx_fatal(ctx, {R"RE((?s)Media URL:(.+?)</li>)RE"}, *webpage,
                                   "media urls");
        for (const auto& row : findall_regex(R"RE(<a[^>]+href=(["'])(?P<url>http.+?)\1)RE",
                                             media_urls)) {
            if (row.size() < 3) continue;
            std::string media_url = row[2];
            try {
                std::regex yt_re(R"RE(https?://www\.youtube\.com/watch\?v=.*)RE");
                if (std::regex_match(media_url, yt_re)) {
                    entries.push_back(url_result(media_url, "Youtube"));
                    continue;
                }
            } catch (const std::regex_error&) {
            }
            entries.push_back(Value::object({
                {"id", Value(video_id)},
                {"url", Value(media_url)},
                {"title", Value(title)},
            }));
        }
    }
    return playlist_result(Value(entries), video_id);
IE_END

// ---- berufetv.py ----
IE_CLASS(BerufeTVIE, "BerufeTV",
         R"RE(https?://(?:www\.)?web\.arbeitsagentur\.de/berufetv/[^?#]+/film;filmId=(?P<id>[\w-]+))RE")
    auto video_id = match_id(url);
    auto movie_metadata = ctx.json(
        "https://rest.arbeitsagentur.de/infosysbub/berufetv/pc/v1/film-metadata", video_id,
        false, std::nullopt, {}, {{"X-API-Key", "79089773-4892-4386-86e6-e8503669f426"}});
    Value meta = Value::object({});
    if (movie_metadata) {
        TraverseOptions opts;
        opts.get_all = false;
        opts.default_value = Value::object({});
        Value found = traverse_obj(
            *movie_metadata,
            {TravPath{TravKey::str_key("metadaten"),
                      TravKey::func_key([&](const Value& k, const Value& v) {
                          (void)k;
                          if (!v.is_object()) return false;
                          const Value* mi = v.find("miId");
                          return mi && mi->is_string() && video_id &&
                                 mi->as_string() == *video_id;
                      })}},
            opts);
        if (found.is_object()) meta = found;
    }
    auto video = ctx.json("https://d.video-cdn.net/play/player/8YRzUk6pTzmBdrsLe9Y88W/video/" +
                              (video_id ? *video_id : std::string()),
                          video_id);
    if (!video) throw ExtractorError("Unable to download video JSON");
    std::vector<Value> formats;
    Value subtitles = Value::object({});
    const Value* sources = nullptr;
    if (const Value* vs = video->find("videoSources")) sources = vs->find("html");
    if (sources && sources->is_object()) {
        for (const auto& [key, source] : sources->as_object()) {
            if (!source.is_array() || source.as_array().empty()) continue;
            const Value& s0 = source.as_array()[0];
            std::string src = jstr(s0, "source").value_or("");
            if (key == "auto") {
                auto fmts_subs = ctx.m3u8_formats_and_subtitles(src, video_id);
                for (const Value& f : fmts_subs.first) formats.push_back(f);
                subtitles = fmts_subs.second;
            } else {
                formats.push_back(Value::object({
                    {"url", Value(src)},
                    {"ext", str_or_null(mimetype2ext(jstr(s0, "mimeType")))},
                    {"format_id", Value(key)},
                }));
            }
        }
    }
    if (const Value* tracks = video->find("videoTracks")) {
        if (tracks->is_array()) {
            for (const Value& track : tracks->as_array()) {
                if (jstr(track, "type").value_or("") != "SUBTITLES") continue;
                std::string lang = jstr(track, "language").value_or("und");
                Value entry = Value::object({
                    {"url", Value(jstr(track, "source").value_or(""))},
                    {"name", str_or_null(jstr(track, "label"))},
                    {"ext", Value("vtt")},
                });
                const Value* cur = subtitles.find(lang);
                Value arr = (cur && cur->is_array()) ? *cur : Value::array({});
                arr.as_array().push_back(entry);
                subtitles.set(lang, arr);
            }
        }
    }
    std::optional<std::string> title = jstr(meta, "titel");
    if (!title) title = trav_str(*video, {TravKey::str_key("videoMetaData"),
                                          TravKey::str_key("title")});
    std::optional<std::string> thumbnail = jstr(meta, "thumbnail");
    if (!thumbnail) {
        thumbnail = "https://asset-out-cdn.video-cdn.net/private/videos/" +
                    (video_id ? *video_id : std::string()) + "/thumbnails/active";
    }
    Value out = Value::object({
        {"id", Value(video_id ? *video_id : std::string())},
        {"title", str_or_null(title)},
        {"description", str_or_null(jstr(meta, "beschreibung"))},
        {"thumbnail", str_or_null(thumbnail)},
        {"duration", num_or_null(video->find("duration")
                                     ? float_or_none(*video->find("duration"), 1000)
                                     : std::nullopt)},
        {"subtitles", subtitles},
        {"formats", Value(formats)},
    });
    if (auto kategorie = jstr(meta, "kategorie")) {
        out.set("categories", Value::array({Value(*kategorie)}));
    } else {
        out.set("categories", Value());
    }
    const Value* themen = meta.find("themengebiete");
    out.set("tags", (themen && themen->is_array()) ? *themen : Value());
    return out;
IE_END

// ---- harpodeon.py ----
IE_CLASS(HarpodeonIE, "Harpodeon",
         R"RE(https?://(?:www\.)?harpodeon\.com/(?:video|preview)/\w+/(?P<id>\d+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    // Python uses (?x) verbose patterns; the literal spaces in them are
    // ignored, so the patterns are rewritten here without (?x).
    std::optional<std::string> title, creator;
    std::optional<long long> release_year;
    {
        SearchOpts o;
        o.fatal = false;
        o.warn = ctx.warn;
        auto groups = search_regex_groups(
            {R"RE(<div[^>]+videoInfo[^<]*<h2[^>]*>(?P<title>[^>]+)</h2>(?:\s*<p[^>]*>\((?P<creator>.+),\s*)?(?P<release_year>\d{4})?)RE"},
            *webpage, "title", {"title", "creator", "release_year"}, o);
        if (groups && groups->is_array() && groups->as_array().size() == 3) {
            const auto& arr = groups->as_array();
            if (arr[0].is_string()) title = arr[0].as_string();
            if (arr[1].is_string()) creator = arr[1].as_string();
            if (arr[2].is_string()) release_year = int_or_none(arr[2]);
        }
    }
    std::string hp_base = html_rx_fatal(
        ctx, {R"RE(hpBase\(\s*["']([^"']+))RE"}, *webpage, "hp_base");
    auto inj = search_regex_groups(
        {R"RE(hpInjectVideo\(['"](?P<hp_inject_video>\w+)['"],['"](?P<hp_resolution>\d+)['"])RE"},
        *webpage, "hp_inject_video", {"hp_inject_video", "hp_resolution"});
    if (!inj || !inj->is_array() || inj->as_array().size() != 2)
        throw RegexNotFoundError("Unable to extract hp_inject_video");
    std::string hp_inject_video = inj->as_array()[0].is_string()
                                      ? inj->as_array()[0].as_string()
                                      : "";
    std::string hp_resolution = inj->as_array()[1].is_string()
                                    ? inj->as_array()[1].as_string()
                                    : "";
    Value out = Value::object({
        {"id", Value(video_id ? *video_id : std::string())},
        {"title", str_or_null(title)},
        {"url", Value(hp_base + hp_inject_video + "_" + hp_resolution + ".mp4")},
        {"description", str_or_null(meta_opt(ctx, "description", *webpage))},
        {"creator", str_or_null(creator)},
        {"release_year", ll_or_null(release_year)},
    });
    out.set("http_headers", Value::object({{"Referer", Value(url)}}));
    return out;
IE_END

// ---- playerfm.py ----
IE_CLASS(PlayerFmIE, "PlayerFm",
         R"RE((?P<url>https?://(?:www\.)?player\.fm/(?:series/)?[\w-]+/(?P<id>[\w-]+)))RE")
    auto m = match_valid_url(url);
    std::string display_id = m.first.count("id") ? m.first["id"] : "";
    std::string page_url = m.first.count("url") ? m.first["url"] : url;
    auto data = ctx.json(page_url + ".json", display_id);
    if (!data) throw ExtractorError("Unable to download API JSON");
    auto str_transform = TravKey::transform([](const Value& v) -> std::optional<Value> {
        if (v.is_string()) return v;
        if (v.is_number()) return Value(value_to_string(v));
        return std::nullopt;
    });
    auto clean_html_transform =
        TravKey::transform([](const Value& v) -> std::optional<Value> {
            if (v.is_string()) {
                if (auto c = clean_html(v.as_string())) return Value(*c);
            }
            return std::nullopt;
        });
    Value out = Value::object({
        {"display_id", Value(display_id)},
        {"vcodec", Value("none")},
    });
    Value fields = traverse_obj(
        *data,
        TravKey::dict_key({
            {Value("id"),
             {TravKey::str_key("id"),
              TravKey::transform([](const Value& v) -> std::optional<Value> {
                  // Python: {int}, {str_or_none}
                  if (v.is_number()) {
                      if (auto s = str_or_none(v)) return Value(*s);
                  }
                  return std::nullopt;
              })}},
            {Value("url"),
             {TravKey::str_key("url"),
              TravKey::transform([](const Value& v) -> std::optional<Value> {
                  if (v.is_string()) return Value(clean_podcast_url(v.as_string()));
                  return std::nullopt;
              })}},
            {Value("title"), {TravKey::str_key("title"), str_transform}},
            {Value("description"), {TravKey::str_key("description"), clean_html_transform}},
            {Value("duration"),
             {TravKey::str_key("duration"),
              TravKey::transform([](const Value& v) -> std::optional<Value> {
                  if (auto i = int_or_none(v)) return Value(static_cast<double>(*i));
                  return std::nullopt;
              })}},
            {Value("thumbnail"),
             {TravKey::branch(
                  {TravPath{TravKey::str_key("image")},
                   TravPath{TravKey::str_key("series"), TravKey::str_key("image")}}),
              TravKey::str_key("url"),
              TravKey::transform([](const Value& v) -> std::optional<Value> {
                  if (v.is_string()) {
                      if (auto u = url_or_none(v.as_string())) return Value(*u);
                  }
                  return std::nullopt;
              }),
              TravKey::any_key()}},
            {Value("filesize"),
             {TravKey::str_key("size"),
              TravKey::transform([](const Value& v) -> std::optional<Value> {
                  if (auto i = int_or_none(v)) return Value(static_cast<double>(*i));
                  return std::nullopt;
              })}},
            {Value("timestamp"),
             {TravKey::str_key("publishedAt"),
              TravKey::transform([](const Value& v) -> std::optional<Value> {
                  if (auto i = int_or_none(v)) return Value(static_cast<double>(*i));
                  return std::nullopt;
              })}},
            {Value("creators"),
             {TravKey::str_key("series"), TravKey::str_key("author"), str_transform,
              TravKey::filter_key(), TravKey::all_key(), TravKey::filter_key()}},
        }));
    if (fields.is_object()) {
        for (const auto& [k, v] : fields.as_object()) out.set(k, v);
    }
    return out;
IE_END

// ---- screencastify.py ----
IE_CLASS(ScreencastifyIE, "Screencastify",
         R"RE(https?://(?:watch\.screencastify\.com/v|app\.screencastify\.com/v[23]/watch)/(?P<id>[^/?#]+))RE")
    auto video_id = match_id(url);
    auto info = ctx.json(
        "https://umbrella.svc.screencastify.com/api/umbrellaService/watch/" +
            (video_id ? *video_id : std::string()),
        video_id);
    if (!info) throw ExtractorError("Unable to download API JSON");
    std::string query_string = trav_str(*info, {TravKey::str_key("manifest"),
                                                 TravKey::str_key("auth"),
                                                 TravKey::str_key("query")})
                                   .value_or("");
    QueryParams qp = parse_qs("?" + query_string, true);
    std::map<std::string, std::vector<std::string>> query;
    for (const auto& [k, vs] : qp.items) query[k] = vs;
    std::vector<Value> formats;
    std::string dash_url = trav_str(*info, {TravKey::str_key("manifest"),
                                            TravKey::str_key("url")})
                               .value_or("");
    if (!dash_url.empty()) {
        ManifestOpts opts;
        opts.mpd_id = "dash";
        opts.fatal = false;
        auto fmts = ctx.mpd_formats(update_url_query(dash_url, query), video_id, opts);
        for (const Value& f : fmts) formats.push_back(f);
    }
    std::string hls_url = trav_str(*info, {TravKey::str_key("manifest"),
                                           TravKey::str_key("hlsUrl")})
                              .value_or("");
    if (!hls_url.empty()) {
        M3u8Opts opts;
        opts.ext = "mp4";
        opts.m3u8_id = "hls";
        opts.fatal = false;
        auto fmts = ctx.m3u8_formats(update_url_query(hls_url, query), video_id, opts);
        for (const Value& f : fmts) formats.push_back(f);
    }
    for (Value& f : formats) {
        if (f.is_object()) {
            const Value* u = f.find("url");
            if (u && u->is_string()) f.set("url", Value(update_url_query(u->as_string(), query)));
        }
    }
    Value out = Value::object({
        {"id", Value(video_id ? *video_id : std::string())},
        {"title", str_or_null(jstr(*info, "title"))},
        {"description", str_or_null(jstr(*info, "description"))},
        {"uploader", str_or_null(jstr(*info, "userName"))},
        {"formats", Value(formats)},
        {"extra_param_to_segment_url", Value(query_string)},
    });
    return out;
IE_END

// ---- zetland.py ----
IE_CLASS(ZetlandDKArticleIE, "ZetlandDKArticle",
         R"RE(https?://www\.zetland\.dk/\w+/(?P<id>(?P<story_id>\w{8})-(?P<uploader_id>\w{8})-(?:\w{5})))RE")
    auto m = match_valid_url(url);
    std::string display_id = m.first.count("id") ? m.first["id"] : "";
    std::string uploader_id = m.first.count("uploader_id") ? m.first["uploader_id"] : "";
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value next_js_data = search_nextjs_data(*webpage, display_id);
    const Value* page_props = nullptr;
    if (const Value* props = next_js_data.find("props")) page_props = props->find("pageProps");
    Value story_data = page_props
                           ? traverse_obj(*page_props, {TravKey::str_key("initialState"),
                                                        TravKey::str_key("consume"),
                                                        TravKey::str_key("story"),
                                                        TravKey::str_key("story")})
                           : Value();
    std::vector<Value> formats;
    if (story_data.is_object()) {
        Value audio_urls = traverse_obj(
            story_data, {TravKey::str_key("story_content"), TravKey::str_key("meta"),
                         TravKey::str_key("audioFiles"), TravKey::ellipsis(),
                         TravKey::transform([](const Value& v) -> std::optional<Value> {
                             if (v.is_string()) {
                                 if (auto u = url_or_none(v.as_string())) return Value(*u);
                             }
                             return std::nullopt;
                         })});
        if (audio_urls.is_array()) {
            for (const Value& u : audio_urls.as_array()) {
                if (u.is_string())
                    formats.push_back(Value::object(
                        {{"url", Value(u.as_string())}, {"vcodec", Value("none")}}));
            }
        }
    }
    auto str_transform = TravKey::transform([](const Value& v) -> std::optional<Value> {
        if (v.is_string()) return v;
        if (v.is_number()) return Value(value_to_string(v));
        return std::nullopt;
    });
    auto ts_transform = TravKey::transform([](const Value& v) -> std::optional<Value> {
        if (v.is_string()) {
            if (auto ts = unified_timestamp(v.as_string()))
                return Value(static_cast<double>(*ts));
        }
        return std::nullopt;
    });
    auto url_transform = TravKey::transform([](const Value& v) -> std::optional<Value> {
        if (v.is_string()) {
            if (auto u = url_or_none(v.as_string())) return Value(*u);
        }
        return std::nullopt;
    });
    TraverseOptions no_all;
    no_all.get_all = false;
    Value story_fields = traverse_obj(
        story_data,
        TravKey::dict_key({
            {Value("title"),
             {TravKey::branch(
                  {TravPath{TravKey::str_key("story_content"), TravKey::str_key("content"),
                            TravKey::str_key("title")},
                   TravPath{TravKey::str_key("title")}}),
              str_transform}},
            {Value("uploader"),
             {TravKey::str_key("sharer"), TravKey::str_key("name")}},
            {Value("uploader_id"),
             {TravKey::str_key("sharer"), TravKey::str_key("sharer_id")}},
            {Value("description"),
             {TravKey::str_key("story_content"), TravKey::str_key("content"),
              TravKey::str_key("socialDescription")}},
            {Value("series_id"),
             {TravKey::str_key("story_content"), TravKey::str_key("meta"),
              TravKey::str_key("seriesId")}},
            {Value("release_timestamp"),
             {TravKey::str_key("published_at"), ts_transform}},
            {Value("modified_timestamp"),
             {TravKey::str_key("revised_at"), ts_transform}},
        }),
        no_all);
    Value meta_fields = Value::object({});
    if (page_props) {
        const Value* meta_info = page_props->find("metaInfo");
        if (meta_info) {
            meta_fields = traverse_obj(
                *meta_info,
                TravKey::dict_key({
                    {Value("title"),
                     {TravKey::branch(
                          {TravPath{TravKey::str_key("meta"), TravKey::str_key("title")},
                           TravPath{TravKey::str_key("ld"), TravKey::str_key("headline")},
                           TravPath{TravKey::str_key("og"), TravKey::str_key("og:title")},
                           TravPath{TravKey::str_key("og"),
                                    TravKey::str_key("twitter:title")}}),
                      str_transform}},
                    {Value("description"),
                     {TravKey::branch(
                          {TravPath{TravKey::str_key("meta"),
                                    TravKey::str_key("description")},
                           TravPath{TravKey::str_key("ld"),
                                    TravKey::str_key("description")},
                           TravPath{TravKey::str_key("og"),
                                    TravKey::str_key("og:description")},
                           TravPath{TravKey::str_key("og"),
                                    TravKey::str_key("twitter:description")}}),
                      str_transform}},
                    {Value("uploader"),
                     {TravKey::branch(
                          {TravPath{TravKey::str_key("meta"), TravKey::str_key("author")},
                           TravPath{TravKey::str_key("ld"), TravKey::str_key("author"),
                                    TravKey::str_key("name")}}),
                      str_transform}},
                    {Value("uploader_url"),
                     {TravKey::str_key("ld"), TravKey::str_key("author"),
                      TravKey::str_key("url"), url_transform}},
                    {Value("thumbnail"),
                     {TravKey::branch(
                          {TravPath{TravKey::str_key("ld"), TravKey::str_key("image")},
                           TravPath{TravKey::str_key("og"), TravKey::str_key("og:image")},
                           TravPath{TravKey::str_key("og"),
                                    TravKey::str_key("twitter:image")}}),
                      url_transform}},
                    {Value("modified_timestamp"),
                     {TravKey::str_key("ld"), TravKey::str_key("dateModified"), ts_transform}},
                    {Value("release_timestamp"),
                     {TravKey::str_key("ld"), TravKey::str_key("datePublished"), ts_transform}},
                    {Value("timestamp"),
                     {TravKey::str_key("ld"), TravKey::str_key("dateCreated"), ts_transform}},
                }),
                no_all);
        }
    }
    Value html_fields = Value::object({});
    {
        Value h = Value::object({});
        if (auto t = meta_list_opt(ctx, {"title", "og:title", "twitter:title"}, *webpage))
            h.set("title", Value(*t));
        if (auto d = meta_list_opt(ctx, {"description", "og:description", "twitter:description"},
                                   *webpage))
            h.set("description", Value(*d));
        if (auto t = meta_list_opt(ctx, {"og:image", "twitter:image"}, *webpage))
            h.set("thumbnail", Value(*t));
        if (auto u = meta_list_opt(ctx, {"author"}, *webpage)) h.set("uploader", Value(*u));
        if (auto d = meta_list_opt(ctx, {"article:published_time"}, *webpage)) {
            if (auto ts = unified_timestamp(*d))
                h.set("release_timestamp", Value(static_cast<double>(*ts)));
        }
        html_fields = h;
    }
    Value ld = search_json_ld(*webpage, display_id, false);
    Value base = Value::object({
        {"id", Value(display_id)},
        {"formats", Value(formats)},
        {"uploader_id", Value(uploader_id)},
    });
    return merge_dicts({base, story_fields, meta_fields, html_fields, ld});
IE_END

// ---- camsoda.py ----
IE_CLASS(CamsodaIE, "Camsoda",
         R"RE(https?://www\.camsoda\.com/(?P<id>[\w-]+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::mt19937 rng(std::random_device{}());
    std::uniform_int_distribution<int> dist(10000, 99999);
    std::string guest = "guest_" + std::to_string(dist(rng));
    auto data = ctx.json("https://camsoda.com/api/v1/video/vtoken/" +
                             (video_id ? *video_id : std::string()),
                         video_id, true, std::nullopt, {{"username", guest}});
    if (!data) throw ExtractorError("Unable to find configuration for stream.");
    const Value* priv = data->find("private_servers");
    if (priv && priv->truthy()) throw ExtractorError("Model is in private show.");
    std::string stream_name = jstr(*data, "stream_name").value_or("");
    if (stream_name.empty()) throw ExtractorError("Model is offline.");
    std::string token = jstr(*data, "token").value_or("");
    std::vector<Value> formats;
    const Value* edge = data->find("edge_servers");
    if (edge && edge->is_array()) {
        for (const Value& server : edge->as_array()) {
            if (!server.is_string()) continue;
            M3u8Opts opts;
            opts.ext = "mp4";
            opts.m3u8_id = "hls";
            opts.fatal = false;
            opts.live = true;
            formats = ctx.m3u8_formats("https://" + server.as_string() + "/" + stream_name +
                                           "_v1/index.m3u8?token=" + token,
                                       video_id, opts);
            if (!formats.empty()) break;
        }
    }
    if (formats.empty()) raise_no_formats_g7("No active streams found");
    Value out = Value::object({
        {"id", Value(video_id ? *video_id : std::string())},
        {"title", str_or_null(html_extract_title(*webpage))},
        {"description", str_or_null(meta_opt(ctx, "description", *webpage))},
        {"is_live", Value(true)},
        {"formats", Value(formats)},
        {"age_limit", Value(18)},
    });
    return out;
IE_END

// ---- cultureunplugged.py ----
IE_CLASS(CultureUnpluggedIE, "CultureUnplugged",
         R"RE(https?://(?:www\.)?cultureunplugged\.com/(?:documentary/watch-online/)?play/(?P<id>\d+)(?:/(?P<display_id>[^/#?]+))?)RE")
    auto m = match_valid_url(url);
    std::string video_id = m.second.size() > 1 ? m.second[1] : "";
    std::string display_id =
        (m.second.size() > 2 && !m.second[2].empty()) ? m.second[2] : video_id;
    auto movie_data = ctx.json("http://www.cultureunplugged.com/movie-data/cu-" + video_id +
                                   ".json",
                               display_id);
    if (!movie_data) throw ExtractorError("Unable to download API JSON");
    Value thumbnails = Value::array({});
    int preference = 0;
    for (const char* size : {"small", "large"}) {
        auto t = jstr(*movie_data, std::string(size) + "_thumb");
        if (t) {
            thumbnails.as_array().push_back(Value::object({
                {"url", Value(*t)},
                {"id", Value(size)},
                {"preference", Value(preference)},
            }));
        }
        ++preference;
    }
    Value out = Value::object({
        {"id", Value(video_id)},
        {"display_id", Value(display_id)},
        {"url", str_or_null(jstr(*movie_data, "url"))},
        {"title", str_or_null(jstr(*movie_data, "title"))},
        {"description", str_or_null(jstr(*movie_data, "synopsis"))},
        {"creator", str_or_null(jstr(*movie_data, "producer"))},
        {"duration", ll_or_null(jint_opt(movie_data->find("duration")))},
        {"view_count", ll_or_null(jint_opt(movie_data->find("views")))},
        {"thumbnails", thumbnails},
    });
    return out;
IE_END

// ---- magellantv.py ----
IE_CLASS(MagellanTVIE, "MagellanTV",
         R"RE(https?://(?:www\.)?magellantv\.com/(?:watch|video)/(?P<id>[\w-]+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value nextjs = search_nextjs_data(*webpage, video_id);
    const Value* context = nullptr;
    if (const Value* props = nextjs.find("props")) {
        if (const Value* pp = props->find("pageProps")) context = pp->find("reactContext");
    }
    if (!context) throw ExtractorError("Unable to extract react context");
    // traverse: ((('video','detail'), ('series','currentEpisode')),
    // {dict}, any) — the first dict among the alternatives.
    Value data;
    for (const auto& path : {TravPath{TravKey::str_key("video"), TravKey::str_key("detail")},
                             TravPath{TravKey::str_key("series"),
                                      TravKey::str_key("currentEpisode")}}) {
        Value v = traverse_obj(*context, path);
        if (v.is_object()) {
            data = v;
            break;
        }
    }
    if (!data.is_object()) throw ExtractorError("Unable to extract video data");
    std::vector<Value> formats;
    Value subtitles = Value::object({});
    std::set<std::string> m3u8_urls;
    Value hls_list = traverse_obj(data, {TravKey::str_key("manifests"), TravKey::ellipsis(),
                                         TravKey::str_key("hls")});
    if (hls_list.is_array()) {
        for (const Value& u : hls_list.as_array()) {
            if (u.is_string()) {
                if (auto ok = url_or_none(u.as_string())) m3u8_urls.insert(*ok);
            }
        }
    }
    if (auto jwp = trav_str(data, {TravKey::str_key("jwp_video_url")})) {
        if (auto ok = url_or_none(*jwp)) m3u8_urls.insert(*ok);
    }
    for (const std::string& m3u8_url : m3u8_urls) {
        M3u8Opts opts;
        opts.ext = "mp4";
        opts.m3u8_id = "hls";
        opts.fatal = false;
        auto fmts_subs = ctx.m3u8_formats_and_subtitles(m3u8_url, video_id, opts);
        for (const Value& f : fmts_subs.first) formats.push_back(f);
        subtitles = merge_subtitles({subtitles, fmts_subs.second});
    }
    if (formats.empty()) {
        auto err = trav_str(*context, {TravKey::str_key("errorDetailPage"),
                                       TravKey::str_key("errorMessage")});
        if (err) {
            if (err->find("available in your country") != std::string::npos)
                raise_geo_restricted_g7(*err);
            raise_no_formats_g7("MagellanTV said: " + *err);
        }
    }
    Value out = Value::object({
        {"id", Value(video_id ? *video_id : std::string())},
        {"formats", Value(formats)},
        {"subtitles", subtitles},
    });
    Value fields = traverse_obj(
        data,
        TravKey::dict_key({
            {Value("title"),
             {TravKey::str_key("title"),
              TravKey::transform([](const Value& v) -> std::optional<Value> {
                  if (v.is_string()) return v;
                  return std::nullopt;
              })}},
            {Value("description"),
             {TravKey::str_key("metadata"), TravKey::str_key("description"),
              TravKey::transform([](const Value& v) -> std::optional<Value> {
                  if (v.is_string()) return v;
                  return std::nullopt;
              })}},
            {Value("duration"),
             {TravKey::str_key("duration"),
              TravKey::transform([](const Value& v) -> std::optional<Value> {
                  if (auto d = parse_duration(v)) return Value(*d);
                  return std::nullopt;
              })}},
            {Value("age_limit"),
             {TravKey::str_key("ratingCategory"),
              TravKey::transform([](const Value& v) -> std::optional<Value> {
                  if (auto a = parse_age_limit(v)) return Value(*a);
                  return std::nullopt;
              })}},
            {Value("tags"),
             {TravKey::str_key("tags"), TravKey::ellipsis(),
              TravKey::transform([](const Value& v) -> std::optional<Value> {
                  if (v.is_string()) return v;
                  return std::nullopt;
              })}},
        }));
    if (fields.is_object()) {
        for (const auto& [k, v] : fields.as_object()) out.set(k, v);
    }
    return out;
IE_END

// ---- ninenews.py ----
IE_CLASS(NineNewsIE, "9News",
         R"RE(https?://(?:www\.)?9news\.com\.au/(?:[\w-]+/){2,3}(?P<id>[\w-]+)/?(?:$|[?#]))RE")
    auto article_id = match_id(url);
    auto webpage = ctx.webpage(url, article_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value initial_state = search_json(R"RE(var\s+__INITIAL_STATE__\s*=)RE", *webpage,
                                      "initial state", article_id);
    auto str_transform = TravKey::transform([](const Value& v) -> std::optional<Value> {
        if (v.is_string()) return v;
        if (v.is_number()) return Value(value_to_string(v));
        return std::nullopt;
    });
    TraverseOptions no_all;
    no_all.get_all = false;
    Value video_id_v = traverse_obj(
        initial_state,
        {TravPath{TravKey::str_key("videoIndex"), TravKey::str_key("currentVideo"),
                  TravKey::str_key("brightcoveId"), str_transform},
         TravPath{TravKey::str_key("article"), TravKey::ellipsis(), TravKey::str_key("media"),
                  TravKey::func_key([](const Value& k, const Value& v) {
                      (void)k;
                      if (!v.is_object()) return false;
                      const Value* t = v.find("type");
                      return t && t->is_string() && t->as_string() == "video";
                  }),
                  TravKey::str_key("urn"), str_transform}},
        no_all);
    Value account_v = traverse_obj(
        initial_state,
        {TravPath{TravKey::str_key("videoIndex"), TravKey::str_key("config"),
                  TravKey::branch({TravPath{TravKey::null_key()},
                                   TravPath{TravKey::str_key("video")}}),
                  TravKey::str_key("account"), str_transform}},
        no_all);
    if (!video_id_v.is_string() || !account_v.is_string())
        throw ExtractorError("Unable to get the required video data");
    return url_result("https://players.brightcove.net/" + account_v.as_string() +
                          "/default_default/index.html?videoId=" + video_id_v.as_string(),
                      "BrightcoveNew", video_id_v.as_string());
IE_END

// ---- popcorntv.py ----
IE_CLASS(PopcornTVIE, "PopcornTV",
         R"RE(https?://[^/]+\.popcorntv\.it/guarda/(?P<display_id>[^/]+)/(?P<id>\d+))RE")
    auto m = match_valid_url(url);
    std::string display_id = m.first.count("display_id") ? m.first["display_id"] : "";
    std::string video_id = m.first.count("id") ? m.first["id"] : "";
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::string link_tag = rx_fatal(
        ctx, {R"RE((<link[^>]+itemprop=["'](?:content|embed)Url[^>]*>))RE"}, *webpage, "content");
    Value attrs = extract_attributes(link_tag);
    std::string m3u8_url =
        attrs.find("href") && attrs.find("href")->is_string() ? attrs.find("href")->as_string()
                                                               : "";
    M3u8Opts opts;
    opts.ext = "mp4";
    opts.entry_protocol = "m3u8_native";
    opts.m3u8_id = "hls";
    auto formats = ctx.m3u8_formats(m3u8_url, display_id, opts);
    std::optional<std::string> title = rx_opt(
        ctx, {R"RE(<h1[^>]+itemprop=["']name[^>]*>([^<]+))RE"}, *webpage, "title");
    if (!title) title = og_title(ctx, *webpage);
    std::optional<std::string> description;
    {
        SearchOpts o;
        o.fatal = false;
        o.dotall = true;
        o.warn = ctx.warn;
        auto v = html_search_regex(
            {R"RE(<article[^>]+itemprop=["']description[^>]*>(.+?)</article>)RE"}, *webpage,
            "description", o);
        if (v && v->is_string()) description = v->as_string();
    }
    std::optional<long long> timestamp;
    if (auto d = meta_opt(ctx, "uploadDate", *webpage)) timestamp = unified_timestamp(*d);
    std::optional<long long> duration;
    if (auto d = meta_opt(ctx, "duration", *webpage)) {
        if (auto i = int_or_none(Value(*d))) duration = *i * 60;
    }
    std::optional<long long> view_count;
    if (auto c = meta_opt(ctx, "interactionCount", *webpage)) view_count = int_or_none(Value(*c));
    Value out = Value::object({
        {"id", Value(video_id)},
        {"display_id", Value(display_id)},
        {"title", str_or_null(title)},
        {"description", str_or_null(description)},
        {"thumbnail", str_or_null(og_thumb(ctx, *webpage))},
        {"timestamp", ll_or_null(timestamp)},
        {"duration", ll_or_null(duration)},
        {"view_count", ll_or_null(view_count)},
        {"formats", Value(formats)},
    });
    return out;
IE_END

namespace {
void add(std::vector<std::shared_ptr<InfoExtractor>>& out, InfoExtractor* ie) {
    out.emplace_back(ie);
}
}  // namespace

void register_group7_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out) {
    add(out, new TruNewsIE());
    add(out, new SkyNewsAUIE());
    add(out, new TFOIE());
    add(out, new IsraelNationalNewsIE());
    add(out, new RadioZetPodcastIE());
    add(out, new FoxSportsIE());
    add(out, new ProjectVeritasIE());
    add(out, new AMCNetworksIE());
    add(out, new CinetecaMilanoIE());
    add(out, new HotNewHipHopIE());
    add(out, new MochaVideoIE());
    add(out, new GoToStageIE());
    add(out, new ReutersIE());
    add(out, new BeaconTvIE());
    add(out, new IlPostIE());
    add(out, new MelonVODIE());
    add(out, new PearVideoIE());
    add(out, new BongaCamsIE());
    add(out, new GoodGameIE());
    add(out, new PyvideoIE());
    add(out, new BerufeTVIE());
    add(out, new HarpodeonIE());
    add(out, new PlayerFmIE());
    add(out, new ScreencastifyIE());
    add(out, new ZetlandDKArticleIE());
    add(out, new CamsodaIE());
    add(out, new CultureUnpluggedIE());
    add(out, new MagellanTVIE());
    add(out, new NineNewsIE());
    add(out, new PopcornTVIE());
}

}  // namespace ytdlp
