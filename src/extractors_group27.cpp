// Site extractors, group 27: Ebay / WSJ / S4C / Ruv / LastFM / CNN /
// Europa / Rumble / TwitCasting / Mixlr / NineCNineMedia / MIT /
// RayWenderlich / RbgTum / FoxNews / PrankCast / SeznamZpravy /
// SenateGov / NFB.
// See extractors_group27.hpp for the list and the excluded items.
#include "extractors_group27.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "cookies.hpp"  // base64_decode_str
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
std::vector<std::string> split_char(const std::string& s, char sep) {
    std::vector<std::string> out;
    size_t pos = 0;
    while (pos <= s.size()) {
        size_t comma = s.find(sep, pos);
        out.push_back(comma == std::string::npos ? s.substr(pos)
                                                  : s.substr(pos, comma - pos));
        if (comma == std::string::npos) break;
        pos = comma + 1;
    }
    return out;
}
std::string trim_ws(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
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

// Python make_archive_id: f'{ie_key.lower()} {video_id}'.
std::string archive_id(const std::string& ie_key, const std::string& video_id) {
    std::string k = ie_key;
    std::transform(k.begin(), k.end(), k.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return k + " " + video_id;
}

// Later dict wins (Python's {**a, **b}); nulls in b do not overwrite.
Value merge_over(const Value& a, const Value& b) {
    Value out = a.deep_copy();
    if (!b.is_object()) return out;
    if (!out.is_object()) out = Value::object({});
    for (const auto& [k, v] : b.as_object()) {
        if (!v.is_null()) out.set(k, v);
    }
    return out;
}

// ---- JSON-LD (verbatim copy of the group6 port, via group10) ----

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
    // Python's _json_ld reads both 'thumbnail' and 'thumbnailUrl';
    // the group10 copy only handled 'thumbnail', so 'thumbnailUrl'
    // (string or list) is handled here as well.
    for (const char* key : {"thumbnail", "thumbnailUrl"}) {
        const Value* thumb = e.find(key);
        if (!thumb) continue;
        if (thumb->is_string()) {
            out.as_array().push_back(Value::object({{"url", Value(thumb->as_string())}}));
        } else if (thumb->is_object()) {
            Value t = Value::object({{"url", jval_or_null(thumb->find("url"))},
                                     {"width", jval_or_null(thumb->find("width"))},
                                     {"height", jval_or_null(thumb->find("height"))}});
            out.as_array().push_back(t);
        } else if (thumb->is_array()) {
            for (const auto& th : thumb->as_array()) {
                if (th.is_string())
                    out.as_array().push_back(Value::object({{"url", Value(th.as_string())}}));
            }
        }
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
    if (up && up->is_string()) {
        // parse_iso8601 needs a time part; a date-only uploadDate (e.g.
        // NFB "1972-01-01") means midnight UTC.
        auto ts = parse_iso8601(up->as_string());
        if (!ts && up->as_string().size() == 10)
            ts = parse_iso8601(up->as_string() + "T00:00:00Z");
        add("timestamp", ll_or_null(ts));
    }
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
        R"(<script[^>]+type=(["'])application/ld\+json\1[^>]*>(?P<json_ld>.+?)</script>)"};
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

// ---- AMP feed helper (amp.py _extract_feed_info, copy of group10's) ----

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
            // bitrate/fileSize arrive as strings in the AMP feed.
            f.set("tbr", ll_or_null(int_or_none(jval_or_null(attrs->find("bitrate")))));
            f.set("filesize", ll_or_null(int_or_none(jval_or_null(attrs->find("fileSize")))));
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

// ---- ebay.py: EbayIE / EbayLiveIE ----

IE_CLASS(EbayIE, "Ebay",
         R"(https?://(?:www\.)?ebay\.com/itm/(?P<id>\d+))")
    std::string video_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value video_json = search_json(R"("video":)", *webpage, "video json", video_id);
    Value formats = Value::array({});
    const Value* playlist_map = jget(video_json, "playlistMap");
    if (playlist_map && playlist_map->is_object()) {
        for (const auto& [key, u] : playlist_map->as_object()) {
            if (!u.is_string()) continue;
            if (key == "HLS") {
                M3u8Opts o;
                o.fatal = false;
                for (auto& f : ctx.m3u8_formats(u.as_string(), video_id, o)) {
                    // Python: _extract_m3u8_formats(url, video_id, fatal=False).
                    formats.as_array().push_back(f);
                }
            } else if (key == "DASH") {
                ManifestOpts o;
                o.fatal = false;
                for (auto& f : ctx.mpd_formats(u.as_string(), video_id, o))
                    formats.as_array().push_back(f);
            } else if (ctx.warn) {
                ctx.warn("Unsupported format " + key);
            }
        }
    }
    Value out = Value::object({});
    out.set("id", Value(video_id));
    auto title = html_extract_title(*webpage);
    if (title) {
        std::string t = *title;
        const std::string suffix = " | eBay";
        if (t.size() >= suffix.size() &&
            t.compare(t.size() - suffix.size(), suffix.size(), suffix) == 0)
            t = t.substr(0, t.size() - suffix.size());
        out.set("title", Value(t));
    }
    out.set("formats", formats);
    return out;
IE_END

IE_CLASS(EbayLiveIE, "EbayLive",
         R"(https?://(?:www\.)?ebay\.com/ebaylive/events/(?P<id>\w+)(?:/stream)?)")
    std::string video_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value apollo_data = search_json(R"(window\.__APOLLO_DATA__\s*=)", *webpage, "apollo data", video_id);
    const Value* live_event = jget(apollo_data, "LiveEvent:" + video_id);
    if (!live_event || !live_event->is_object())
        throw ExtractorError("Unable to extract live event data");
    std::string state = jstr(*live_event, "state").value_or("");
    std::string live_status;
    if (state == "LIVE") live_status = "is_live";
    else if (state == "RECORDED") live_status = "was_live";
    else if (state == "UPCOMING") live_status = "is_upcoming";
    std::optional<long long> start_timestamp;
    if (const Value* st = jget(*live_event, "startTime")) {
        if (st->is_string()) start_timestamp = parse_iso8601(st->as_string());
    }
    std::string m3u8_url;
    if (live_status == "is_upcoming") {
        if (start_timestamp) {
            // Python formats the start time in local time and raises
            // raise_no_formats (expected); the C++ port raises the same
            // expected ExtractorError with the epoch in the message.
            throw ExtractorError("This livestream is scheduled to start at " +
                                     std::to_string(*start_timestamp),
                                 true);
        }
        throw UserNotLive(video_id);
    } else if (live_status == "was_live") {
        const Value* replay = jget(*live_event, "replay");
        auto u = replay ? jstr(*replay, "replayUrl") : std::nullopt;
        if (!u || !url_or_none(*u)) throw ExtractorError("Unable to extract m3u8 URL");
        m3u8_url = *u;
    } else {
        Value app_context = search_json(R"(window\.__APP_CONTEXT__\s*=)", *webpage, "app context", video_id);
        const Value* shoplive = jget(app_context, "shoplive");
        auto access_key = shoplive ? jstr(*shoplive, "accessKey") : std::nullopt;
        if (!access_key) throw ExtractorError("Unable to extract access key");
        auto event_id = jstr_or_num(*live_event, "vendorEventId");
        if (!event_id) throw ExtractorError("Unable to extract vendor event ID");
        auto shoplive_json = ctx.json("https://config.shoplive.cloud/" + *access_key + "/" + *event_id + ".json",
                                      video_id);
        if (!shoplive_json) throw ExtractorError("Unable to download shoplive config");
        auto u = jstr(*shoplive_json, "liveUrl");
        if (!u || !url_or_none(*u)) throw ExtractorError("Unable to extract m3u8 URL");
        m3u8_url = *u;
    }
    // hosts / tags / previewImage are __ref keys into the apollo data.
    auto first_ref = [&](const char* key) -> std::optional<std::string> {
        const Value* arr = jget(*live_event, key);
        if (!arr || !arr->is_array()) return std::nullopt;
        for (const auto& e : arr->as_array()) {
            if (!e.is_object()) continue;
            auto r = jstr(e, "__ref");
            if (r) return r;
        }
        return std::nullopt;
    };
    std::vector<std::string> tag_keys;
    {
        const Value* arr = jget(*live_event, "tags");
        if (arr && arr->is_array()) {
            for (const auto& e : arr->as_array()) {
                if (!e.is_object()) continue;
                auto r = jstr(e, "__ref");
                if (r) tag_keys.push_back(*r);
            }
        }
    }
    std::optional<std::string> host_key = first_ref("hosts");
    std::optional<std::string> thumbnail_key;
    {
        const Value* pv = jget(*live_event, "previewImage");
        if (pv && pv->is_object()) thumbnail_key = jstr(*pv, "__ref");
    }
    Value out = Value::object({});
    out.set("id", Value(video_id));
    Value formats = Value::array({});
    for (auto& f : ctx.m3u8_formats(m3u8_url, video_id)) formats.as_array().push_back(f);
    out.set("formats", formats);
    out.set("live_status", Value(live_status));
    out.set("release_timestamp", ll_or_null(start_timestamp));
    if (host_key) {
        std::string uid = *host_key;
        const std::string prefix = "User:";
        if (uid.rfind(prefix, 0) == 0) uid = uid.substr(prefix.size());
        out.set("uploader_id", Value(uid));
        const Value* host = jget(apollo_data, *host_key);
        if (host) {
            auto u = jstr(*host, "userAccountName");
            if (u) {
                auto c = clean_html(*u);
                if (c && !c->empty()) out.set("uploader", Value(*c));
            }
        }
    }
    Value tags = Value::array({});
    for (const auto& k : tag_keys) {
        const Value* node = jget(apollo_data, k);
        if (!node) continue;
        auto n = jstr(*node, "name");
        if (!n) continue;
        auto c = clean_html(*n);
        if (c && !c->empty()) tags.as_array().push_back(Value(*c));
    }
    out.set("tags", tags);
    if (thumbnail_key) {
        const Value* node = jget(apollo_data, *thumbnail_key);
        if (node) {
            auto u = jstr(*node, "url");
            if (u && url_or_none(*u)) out.set("thumbnail", Value(*u));
        }
    }
    auto title = jstr(*live_event, "title");
    if (title) {
        auto c = clean_html(*title);
        if (c && !c->empty()) out.set("title", Value(*c));
    }
    auto desc = jstr(*live_event, "description");
    if (desc) {
        auto c = clean_html(*desc);
        if (c && !c->empty()) out.set("description", Value(*c));
    }
    if (const Value* vc = jget(*live_event, "watchedCount"))
        out.set("view_count", ll_or_null(int_or_none(*vc)));
    return out;
IE_END

// ---- wsj.py: WSJIE / WSJArticleIE ----

IE_CLASS(WSJIE, "WSJ",
         R"((?:https?://video-api\.wsj\.com/api-video/player/iframe\.html\?.*?\bguid=|https?://(?:www\.)?(?:wsj|barrons)\.com/video/(?:[^/]+/)+|wsj:)(?P<id>[a-fA-F0-9-]{36}))")
    std::string video_id = match_id(url).value_or("");
    auto info_json = ctx.json("http://video-api.wsj.com/api-video/find_all_videos.asp", video_id,
                              true, std::nullopt,
                              {{"type", "guid"}, {"count", "1"}, {"query", video_id},
                               {"fields", "type,hls,videoMP4List,thumbnailList,author,description,"
                                          "name,duration,videoURL,titletag,formattedCreationDate,"
                                          "keywords,editor"}});
    if (!info_json) throw ExtractorError("Unable to download video info");
    const Value* items = jget(*info_json, "items");
    if (!items || !items->is_array() || items->as_array().empty())
        throw ExtractorError("No video items found");
    const Value& info = items->as_array()[0];
    Value formats = Value::array({});
    if (auto f4m_url = jstr(info, "videoURL")) {
        ManifestOpts o;
        o.f4m_id = std::string("hds");
        o.fatal = false;
        for (auto& f : ctx.f4m_formats(*f4m_url, video_id, o)) formats.as_array().push_back(f);
    }
    if (auto m3u8_url = jstr(info, "hls")) {
        M3u8Opts o;
        o.ext = std::string("mp4");
        o.m3u8_id = std::string("hls");
        o.fatal = false;
        for (auto& f : ctx.m3u8_formats(*m3u8_url, video_id, o)) formats.as_array().push_back(f);
    }
    const Value* mp4_list = jget(info, "videoMP4List");
    if (mp4_list && mp4_list->is_array()) {
        for (const auto& v : mp4_list->as_array()) {
            if (!v.is_object()) continue;
            auto mp4_url = jstr(v, "url");
            if (!mp4_url) continue;
            auto tbr = int_or_none(jval_or_null(v.find("bitrate")));
            Value f = Value::object({});
            f.set("url", Value(*mp4_url));
            f.set("format_id", Value(tbr ? "http-" + std::to_string(*tbr) : "http"));
            f.set("tbr", ll_or_null(tbr));
            f.set("width", ll_or_null(int_or_none(jval_or_null(v.find("width")))));
            f.set("height", ll_or_null(int_or_none(jval_or_null(v.find("height")))));
            const Value* fps_v = v.find("fps");
            if (fps_v && fps_v->is_number()) f.set("fps", Value(fps_v->as_number()));
            else if (fps_v && fps_v->is_string()) {
                auto fps = float_or_none(*fps_v);
                if (fps) f.set("fps", Value(*fps));
            }
            formats.as_array().push_back(f);
        }
    }
    Value out = Value::object({});
    out.set("id", Value(video_id));
    out.set("formats", formats);
    out.set("thumbnails", jval_or_null(info.find("thumbnailList")));
    out.set("creator", jval_or_null(info.find("author")));
    out.set("uploader_id", jval_or_null(info.find("editor")));
    if (const Value* d = info.find("duration"))
        out.set("duration", ll_or_null(int_or_none(*d)));
    if (auto cd = jstr(info, "formattedCreationDate"))
        out.set("upload_date", str_or_null(unified_strdate(*cd, false)));
    auto title = jstr(info, "name");
    if (!title) title = jstr(info, "titletag");
    out.set("title", str_or_null(title));
    out.set("categories", jval_or_null(info.find("keywords")));
    return out;
IE_END

IE_CLASS(WSJArticleIE, "WSJArticle",
         R"((?i)https?://(?:www\.)?wsj\.com/(?:articles|opinion)/(?P<id>[^/?#&]+))")
    std::string article_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, article_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    auto video_id = rx_group_opt(ctx, {R"((?:id=[\"\\']video|video-|iframe\.html\?guid=|data-src=[\"\\'])([a-fA-F0-9-]{36}))"},
                                 *webpage, "video id", "1");
    if (!video_id) throw RegexNotFoundError("Unable to extract video id");
    return url_result("wsj:" + *video_id, std::string("WSJ"), *video_id);
IE_END

// ---- s4c.py: S4CIE / S4CSeriesIE ----

IE_CLASS(S4CIE, "S4C",
         R"(https?://(?:www\.)?s4c\.cymru/clic/programme/(?P<id>\d+))")
    std::string video_id = match_id(url).value_or("");
    auto details = ctx.json("https://www.s4c.cymru/df/full_prog_details?lang=e&programme_id=" + video_id,
                            video_id, false);
    auto player_config = ctx.json("https://player-api.s4c-cdn.co.uk/player-configuration/prod", video_id,
                                  true, std::nullopt,
                                  {{"programme_id", video_id}, {"signed", "0"}, {"lang", "en"},
                                   {"mode", "od"}, {"appId", "clic"}, {"streamName", ""}});
    if (!player_config) throw ExtractorError("Unable to download player config");
    Value subtitles = Value::object({});
    const Value* subs = jget(*player_config, "subtitles");
    if (subs && subs->is_array()) {
        for (const auto& sub : subs->as_array()) {
            if (!sub.is_object()) continue;
            auto u = jstr(sub, "0");
            if (!u || !url_or_none(*u)) continue;
            std::string lang = jstr(sub, "3").value_or("en");
            Value entry = Value::object({{"url", Value(*u)}, {"name", str_or_null(jstr(sub, "1"))}});
            Value arr = Value::array({});
            const Value* cur = subtitles.find(lang);
            if (cur && cur->is_array()) arr = *cur;
            arr.as_array().push_back(entry);
            subtitles.set(lang, arr);
        }
    }
    std::string region = (jstr(*player_config, "application").value_or("") == "s4chttpl") ? "UK" : "WW";
    auto filename = jstr(*player_config, "filename").value_or("");
    auto stream_json = ctx.json("https://player-api.s4c-cdn.co.uk/streaming-urls/prod", video_id,
                                true, std::nullopt,
                                {{"mode", "od"}, {"application", "clic"}, {"region", region},
                                 {"extra", "false"}, {"thirdParty", "false"}, {"filename", filename}});
    if (!stream_json) throw ExtractorError("Unable to download streaming urls");
    auto hls_url = jstr(*stream_json, "hls");
    if (!hls_url) throw ExtractorError("Unable to extract HLS URL");
    Value formats = Value::array({});
    {
        M3u8Opts o;
        o.m3u8_id = std::string("hls");
        for (auto& f : ctx.m3u8_formats(*hls_url, video_id, o)) formats.as_array().push_back(f);
    }
    Value out = Value::object({});
    out.set("id", Value(video_id));
    out.set("formats", formats);
    out.set("subtitles", subtitles);
    out.set("thumbnail", str_or_null(jstr(*player_config, "poster")));
    // traverse_obj(details, ('full_prog_details', 0, {...}))
    const Value* fp = nullptr;
    if (details) {
        const Value* arr = jget(*details, "full_prog_details");
        if (arr && arr->is_array() && !arr->as_array().empty()) fp = &arr->as_array()[0];
    }
    if (fp) {
        auto title = jstr(*fp, "programme_title");
        if (!title) title = jstr(*fp, "series_title");
        out.set("title", str_or_null(title));
        if (auto d = jstr(*fp, "full_billing")) {
            auto c = clean_html(*d);
            // Python: {str.strip} — strip whitespace.
            if (c) {
                std::string s = *c;
                size_t a = s.find_first_not_of(" \t\r\n");
                size_t b = s.find_last_not_of(" \t\r\n");
                out.set("description", Value(a == std::string::npos ? "" : s.substr(a, b - a + 1)));
            }
        }
        const Value* dur = fp->find("duration");
        if (dur) {
            std::optional<long long> mins;
            if (dur->is_number()) mins = static_cast<long long>(dur->as_number());
            else if (dur->is_string()) {
                try { mins = std::stoll(dur->as_string()); } catch (...) {}
            }
            if (mins) out.set("duration", Value(static_cast<double>(*mins * 60)));
        }
        if (auto d = jstr(*fp, "clic_aired"))
            out.set("upload_date", str_or_null(unified_strdate(*d)));
        if (auto d = jstr(*fp, "last_tx"))
            out.set("release_date", str_or_null(unified_strdate(*d)));
        if (auto s = jstr(*fp, "series_title"); s && !s->empty()) out.set("series", Value(*s));
        if (auto sid = jstr(*fp, "series_id"); sid && !sid->empty())
            out.set("series_id", Value(*sid));
    }
    return out;
IE_END

IE_CLASS(S4CSeriesIE, "S4CSeries",
         R"(https?://(?:www\.)?s4c\.cymru/clic/series/(?P<id>\d+))")
    std::string series_id = match_id(url).value_or("");
    auto series_details = ctx.json("https://www.s4c.cymru/df/series_details", series_id,
                                   true, std::nullopt,
                                   {{"lang", "e"}, {"series_id", series_id}, {"show_prog_in_series", "Y"}});
    if (!series_details) throw ExtractorError("Unable to download series details");
    Value entries = Value::array({});
    const Value* others = jget(*series_details, "other_progs_in_series");
    if (others && others->is_array()) {
        for (const auto& ep : others->as_array()) {
            auto eid = jstr_or_num(ep, "id");
            if (!eid) continue;
            entries.as_array().push_back(
                url_result("https://www.s4c.cymru/clic/programme/" + *eid, std::string("S4C"), *eid));
        }
    }
    std::optional<std::string> title;
    const Value* fp = jget(*series_details, "full_prog_details");
    if (fp && fp->is_array() && !fp->as_array().empty())
        title = jstr(fp->as_array()[0], "series_title");
    return playlist_result(entries, series_id, title);
IE_END

// ---- ruv.py: RuvIE / RuvSpilaIE ----

IE_CLASS(RuvIE, "Ruv",
         R"(https?://(?:www\.)?ruv\.is/(?:sarpurinn/[^/]+|node)/(?P<id>[^/]+(?:/\d+)?))")
    std::string display_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    auto title = og_search_title(*webpage, nonfatal_opts(ctx));
    if (!title) throw ExtractorError("Unable to extract title");
    // Python: video\.src\s*=\s*(["\'])(?P<url>(?:(?!\1).)+)\1 — the
    // C++ port uses two single-quote-style patterns instead.
    auto media_url = rx_group_opt(ctx, {R"(video\.src\s*=\s*\"([^\"]+)\")",
                                         R"(video\.src\s*=\s*'([^']+)')"},
                                  *webpage, "video URL", "1");
    if (!media_url) throw RegexNotFoundError("Unable to extract video URL");
    std::string video_id = rx_group_opt(ctx, {R"(<link\b[^>]+href=[\"\\']https?://www\.ruv\.is/node/(\d+))"},
                                        *webpage, "video id", "1").value_or(display_id);
    Value formats = Value::array({});
    auto ext = determine_ext(*media_url, std::nullopt);
    if (ext && *ext == "m3u8") {
        M3u8Opts o;
        o.ext = std::string("mp4");
        o.m3u8_id = std::string("hls");
        for (auto& f : ctx.m3u8_formats(*media_url, video_id, o)) formats.as_array().push_back(f);
    } else if (ext && *ext == "mp3") {
        formats.as_array().push_back(Value::object({{"format_id", Value("mp3")},
                                                    {"url", Value(*media_url)},
                                                    {"vcodec", Value("none")}}));
    } else {
        formats.as_array().push_back(Value::object({{"url", Value(*media_url)}}));
    }
    auto description = og_search_description(*webpage, nonfatal_opts(ctx));
    std::optional<std::string> thumbnail = og_search_thumbnail(*webpage, nonfatal_opts(ctx));
    if (!thumbnail) {
        thumbnail = rx_group_opt(ctx, {R"(video\.poster\s*=\s*\"([^\"]+)\")",
                                        R"(video\.poster\s*=\s*'([^']+)')"},
                                 *webpage, "thumbnail", "1");
    }
    std::optional<long long> timestamp;
    auto meta_time = html_search_meta({"article:published_time"}, *webpage, std::nullopt,
                                      nonfatal_opts(ctx));
    if (meta_time) timestamp = unified_timestamp(*meta_time);
    Value out = Value::object({});
    out.set("id", Value(video_id));
    out.set("display_id", Value(display_id));
    out.set("title", Value(*title));
    out.set("description", str_or_null(description));
    out.set("thumbnail", str_or_null(thumbnail));
    out.set("timestamp", ll_or_null(timestamp));
    out.set("formats", formats);
    return out;
IE_END

IE_CLASS(RuvSpilaIE, "RuvSpila",
         R"(https?://(?:www\.)?ruv\.is/(?:(?:sjon|ut)varp|(?:krakka|ung)ruv)/spila/.+/(?P<series_id>[0-9]+)/(?P<id>[a-z0-9]+))")
    auto m = match_valid_url(url);
    std::string display_id = m.first.at("id");
    std::string series_id = m.first.at("series_id");
    std::string query = "{\n    Program(id: " + series_id + "){\n"
                        "        title image description short_description\n"
                        "        episodes(id: {value: \"" + display_id + "\"}) {\n"
                        "            rating title duration file image firstrun description\n"
                        "            clips {\n"
                        "                time text\n"
                        "            }\n"
                        "            subtitles {\n"
                        "                name value\n"
                        "            }\n"
                        "        }\n"
                        "    }\n}";
    auto program_json = ctx.json("https://www.ruv.is/gql/", display_id, true, std::nullopt,
                                 {{"query", query}});
    if (!program_json) throw ExtractorError("Unable to download program data");
    const Value* data = jget(*program_json, "data");
    const Value* program = data ? jget(*data, "Program") : nullptr;
    if (!program || !program->is_object()) throw ExtractorError("Unable to extract program");
    const Value* episodes = jget(*program, "episodes");
    if (!episodes || !episodes->is_array() || episodes->as_array().empty())
        throw ExtractorError("No episodes in program data");
    const Value& episode = episodes->as_array()[0];
    Value subtitles = Value::object({});
    const Value* subs = jget(episode, "subtitles");
    if (subs && subs->is_array()) {
        for (const auto& trk : subs->as_array()) {
            if (!trk.is_object()) continue;
            auto name = jstr(trk, "name");
            auto value = jstr(trk, "value");
            if (!name || !value || name->empty() || value->empty()) continue;
            Value entry = Value::object({{"url", Value(*value)}, {"ext", Value("vtt")}});
            Value arr = Value::array({});
            const Value* cur = subtitles.find(*name);
            if (cur && cur->is_array()) arr = *cur;
            arr.as_array().push_back(entry);
            subtitles.set(*name, arr);
        }
    }
    auto media_url = jstr(episode, "file");
    if (!media_url) throw ExtractorError("Unable to extract media URL");
    Value formats = Value::array({});
    if (determine_ext(*media_url, std::nullopt).value_or("") == "m3u8") {
        for (auto& f : ctx.m3u8_formats(*media_url, display_id)) formats.as_array().push_back(f);
    } else {
        formats.as_array().push_back(Value::object({{"url", Value(*media_url)}}));
    }
    Value chapters = Value::array({});
    const Value* clips = jget(episode, "clips");
    if (clips && clips->is_array()) {
        for (const auto& c : clips->as_array()) {
            if (!c.is_object()) continue;
            Value ch = Value::object({});
            if (const Value* t = c.find("time"))
                ch.set("start_time", num_or_null(parse_duration(*t)));
            ch.set("title", jval_or_null(c.find("text")));
            chapters.as_array().push_back(ch);
        }
    }
    auto title = jstr(episode, "title");
    if (!title) title = jstr(*program, "title");
    auto description = jstr(episode, "description");
    if (!description || description->empty()) description = jstr(*program, "description");
    if (!description || description->empty()) description = jstr(*program, "short_description");
    std::optional<std::string> thumbnail;
    if (auto img = jstr(episode, "image")) {
        std::string t = *img;
        const std::string ph = "$$IMAGESIZE$$";
        size_t pos = t.find(ph);
        if (pos != std::string::npos) t.replace(pos, ph.size(), "1960");
        if (!t.empty()) thumbnail = t;
    }
    std::optional<long long> timestamp;
    if (auto fr = jstr(episode, "firstrun")) timestamp = unified_timestamp(*fr);
    Value out = Value::object({});
    out.set("id", Value(display_id));
    out.set("title", str_or_null(title));
    out.set("description", str_or_null(description));
    out.set("subtitles", subtitles);
    out.set("thumbnail", str_or_null(thumbnail));
    out.set("timestamp", ll_or_null(timestamp));
    out.set("formats", formats);
    if (const Value* r = episode.find("rating"))
        out.set("age_limit", ll_or_null(int_or_none(*r)));
    out.set("chapters", chapters);
    return out;
IE_END

// ---- lastfm.py: LastFMIE / LastFMPlaylistIE / LastFMUserIE ----
// Deviation: Python returns url_result(..., 'Youtube'); the Youtube
// extractor is unported, so the C++ port keeps the ie_key string
// "Youtube" on the url entries, like the other url_result-only targets.

class LastFMPlaylistBaseIE : public InfoExtractor {
protected:
    Value entries_for(const std::string& url, const std::string& playlist_id, ExtractContext& ctx) {
        std::optional<long long> single_page;
        {
            // NOTE: parse_qs returns by value; keep it alive while using .get().
            auto qs = parse_qs(url);
            auto pg = qs.get("page");
            if (pg && !pg->empty()) {
                try { single_page = std::stoll(pg->back()); } catch (...) {}
            }
        }
        std::vector<std::string> matches;
        for (long long page = single_page.value_or(1);; ++page) {
            auto webpage = ctx.webpage(url, playlist_id, true, std::nullopt,
                                       {{"page", std::to_string(page)}});
            if (!webpage) break;
            // data-youtube-url="..." occurrences.
            std::vector<std::string> found;
            {
                PyRegex rx(R"(data-youtube-url=\"([^\"]+)\")");
                std::smatch sm;
                std::string rest = *webpage;
                while (rx.search_match(rest, sm)) {
                    if (sm.size() > 1 && sm[1].matched) found.push_back(sm[1].str());
                    rest = sm.suffix().str();
                }
            }
            for (auto& v : found) matches.push_back(v);
            if (single_page || found.empty()) break;
        }
        return playlist_from_matches(matches, playlist_id, std::nullopt, std::string("Youtube"));
    }
};

class LastFMPlaylistIE : public LastFMPlaylistBaseIE {
public:
    std::string ie_key() const override { return "LastFMPlaylist"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?last\.fm/(music|tag)/(?P<id>[^/]+)(?:/[^/]+)?/?(?:[?#]|$))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        // Python: LastFMPlaylistBaseIE._real_extract via playlist_from_matches.
        return entries_for(url, match_id(url).value_or(""), ctx);
    }
};

class LastFMUserIE : public LastFMPlaylistBaseIE {
public:
    std::string ie_key() const override { return "LastFMUser"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?last\.fm/user/[^/]+/playlists/(?P<id>[^/#?]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        return entries_for(url, match_id(url).value_or(""), ctx);
    }
};

IE_CLASS(LastFMIE, "LastFM",
         R"(https?://(?:www\.)?last\.fm/music(?:/[^/]+){2}/(?P<id>[^/#?]+))")
    std::string video_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    auto player_url = rx_group_opt(ctx, {R"((?s)class=\"header-new-playlink\"\s+href=\"([^\"]+)\")"},
                                   *webpage, "player_url", "1");
    if (!player_url) throw RegexNotFoundError("Unable to extract player URL");
    return url_result(*player_url, std::string("Youtube"));
IE_END

// ---- cnn.py: CNNIE / CNNIndonesiaIE ----

IE_CLASS(CNNIE, "CNN",
         R"(https?://(?:www\.)?(?:(?:edition|www)\.)?cnn\.com/(?:videos?/)?(?P<display_id>.+?)(?:\.hln|\.cnn)?(?:[?#]|$))")
    // CNNIE has no 'id' group, only 'display_id'; match_id() would be null.
    std::string display_id = match_valid_url(url).first.at("display_id");
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value window_env = search_json(R"(window\.env\s*=)", *webpage, "window env", display_id,
                                   "", R"({(?s:.+)})", false, Value::object({}));
    std::optional<std::string> app_id = jstr(window_env, "TOP_AUTH_SERVICE_APP_ID");
    Value entries = Value::array({});
    {
        auto finder = find_elements(std::string("div"), std::nullopt,
                                    std::string("data-component-name"),
                                    std::string("video-player"), true);
        auto found = finder(Value(*webpage));
        std::vector<std::string> player_htmls;
        if (found && found->is_array()) {
            for (const auto& e : found->as_array())
                if (e.is_string()) player_htmls.push_back(e.as_string());
        }
        for (const auto& player_html : player_htmls) {
            Value attrs = extract_attributes(player_html);
            auto media_id = jstr(attrs, "data-media-id");
            if (!media_id) continue;
            std::string parent_uri = jstr(attrs, "data-video-resource-parent-uri").value_or("");
            Value formats = Value::array({});
            Value subtitles = Value::object({});
            Value video_data = Value::object({});
            if (!parent_uri.empty()) {
                auto vd = ctx.json("https://fave.api.cnn.io/v1/video", *media_id, false,
                                   std::nullopt, {{"id", *media_id}, {"stellarUri", parent_uri}});
                if (vd) video_data = *vd;
                const Value* files = jget(video_data, "files");
                if (files && files->is_array()) {
                    for (const auto& file_entry : files->as_array()) {
                        auto direct_url = jstr(file_entry, "fileUri");
                        if (!direct_url || !url_or_none(*direct_url)) continue;
                        Value f = Value::object({});
                        f.set("url", Value(*direct_url));
                        f.set("format_id", Value("direct"));
                        f.set("quality", Value(1.0));
                        auto res = rx_group_opt(ctx, {R"(-(\d+x\d+)_(\d+)k\.mp4)"}, *direct_url,
                                                "resolution", "1");
                        auto tbr = rx_group_opt(ctx, {R"(-(\d+x\d+)_(\d+)k\.mp4)"}, *direct_url,
                                                "bitrate", "2");
                        if (res) {
                            auto dims = parse_resolution(*res);
                            auto w = dims.find("width");
                            auto h = dims.find("height");
                            if (w != dims.end()) f.set("width", Value(static_cast<double>(w->second)));
                            if (h != dims.end()) f.set("height", Value(static_cast<double>(h->second)));
                        }
                        if (tbr) {
                            auto t = int_or_none(Value(*tbr));
                            if (t) f.set("tbr", Value(static_cast<double>(*t)));
                        }
                        formats.as_array().push_back(f);
                    }
                }
                const Value* cc = jget(video_data, "closedCaptions");
                const Value* types = cc ? jget(*cc, "types") : nullptr;
                if (types && types->is_array()) {
                    for (const auto& sub_data : types->as_array()) {
                        const Value* track = jget(sub_data, "track");
                        if (!track) continue;
                        auto u = jstr(*track, "url");
                        if (!u || !url_or_none(*u)) continue;
                        std::string lang = jstr(sub_data, "lang").value_or("en");
                        if (lang.empty()) lang = "en";
                        Value entry = Value::object({{"url", Value(*u)},
                                                     {"name", str_or_null(jstr(*track, "label"))}});
                        Value arr = Value::array({});
                        const Value* cur = subtitles.find(lang);
                        if (cur && cur->is_array()) arr = *cur;
                        arr.as_array().push_back(entry);
                        subtitles.set(lang, arr);
                    }
                }
            }
            if (app_id) {
                auto media_data = ctx.json("https://medium.ngtv.io/v2/media/" + *media_id + "/desktop",
                                           *media_id, false, std::nullopt, {{"appId", *app_id}});
                std::optional<std::string> m3u8_url;
                if (media_data) {
                    const Value* media = jget(*media_data, "media");
                    const Value* desktop = media ? jget(*media, "desktop") : nullptr;
                    const Value* unprot = desktop ? jget(*desktop, "unprotected") : nullptr;
                    const Value* unenc = unprot ? jget(*unprot, "unencrypted") : nullptr;
                    if (unenc) {
                        auto u = jstr(*unenc, "url");
                        if (u && url_or_none(*u)) m3u8_url = u;
                    }
                }
                if (m3u8_url) {
                    M3u8Opts o;
                    o.ext = std::string("mp4");
                    o.m3u8_id = std::string("hls");
                    o.fatal = false;
                    auto [fmts, subs] = ctx.m3u8_formats_and_subtitles(*m3u8_url, *media_id, o);
                    for (auto& f : fmts) formats.as_array().push_back(f);
                    subtitles = merge_subtitles({subtitles, subs});
                }
            }
            // traverse_obj(player_data, {...}) then merge video_data fields
            // (video_data wins when present).
            Value entry = Value::object({});
            if (auto t = jstr(attrs, "data-headline")) {
                auto c = clean_html(*t);
                if (c && !c->empty()) entry.set("title", Value(*c));
            }
            if (auto d = jstr(attrs, "data-description")) {
                auto c = clean_html(*d);
                if (c && !c->empty()) entry.set("description", Value(*c));
            }
            if (auto d = jstr(attrs, "data-duration"))
                entry.set("duration", num_or_null(parse_duration(*d)));
            if (auto d = jstr(attrs, "data-publish-date"))
                entry.set("timestamp", ll_or_null(parse_iso8601(*d)));
            if (auto p = jstr(attrs, "data-poster-image-override")) {
                auto pv = parse_json_ie(*p, *media_id, nullptr, false);
                if (pv) {
                    const Value* big = jget(*pv, "big");
                    auto uri = big ? jstr(*big, "uri") : std::nullopt;
                    if (uri && url_or_none(*uri))
                        entry.set("thumbnail", Value(update_url_query(*uri, {{"c", {"original"}}})));
                }
            }
            if (auto slug = jstr(attrs, "data-video-slug"))
                entry.set("display_id", Value(*slug));
            const Value* dc = jget(video_data, "dateCreated");
            if (dc) {
                const Value* uts = jget(*dc, "uts");
                if (uts) entry.set("timestamp", ll_or_null(int_or_none(*uts, 1000)));
            }
            if (auto d = jstr(video_data, "description")) {
                auto c = clean_html(*d);
                if (c && !c->empty()) entry.set("description", Value(*c));
            }
            if (auto t = jstr(video_data, "headline")) entry.set("title", Value(*t));
            const Value* lm = jget(video_data, "lastModified");
            if (lm) {
                const Value* uts = jget(*lm, "uts");
                if (uts) entry.set("modified_timestamp", ll_or_null(int_or_none(*uts, 1000)));
            }
            if (const Value* trt = jget(video_data, "trt"))
                entry.set("duration", ll_or_null(int_or_none(*trt)));
            entry.set("id", Value(*media_id));
            entry.set("formats", formats);
            entry.set("subtitles", subtitles);
            entries.as_array().push_back(entry);
        }
    }
    if (entries.as_array().size() == 1) {
        Value single = entries.as_array()[0];
        single.set("display_id", Value(display_id));
        return single;
    }
    return playlist_result(entries, display_id);
IE_END

IE_CLASS(CNNIndonesiaIE, "CNNIndonesia",
         R"(https?://www\.cnnindonesia\.com/[\w-]+/(?P<upload_date>\d{8})\d+-\d+-(?P<id>\d+)/(?P<display_id>[\w-]+))")
    auto m = match_valid_url(url);
    std::string upload_date = m.first.at("upload_date");
    std::string video_id = m.first.at("id");
    std::string display_id = m.first.at("display_id");
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::vector<Value> json_ld_list = yield_json_ld(*webpage, display_id);
    Value json_ld_data = Value::object({});
    std::optional<std::string> embed_url;
    for (const auto& ld : json_ld_list) {
        if (!ld.is_object()) continue;
        if (json_ld_is_type(ld, "VideoObject")) {
            if (json_ld_data.as_object().empty()) json_ld_data = json_ld_video_object(ld);
            if (!embed_url) embed_url = jstr(ld, "embedUrl");
        }
    }
    if (!embed_url) throw RegexNotFoundError("Unable to extract embed URL");
    Value out = json_ld_data;
    if (!out.is_object()) out = Value::object({});
    auto set_missing = [&](const std::string& key, Value v) {
        const Value* cur = out.find(key);
        if (!cur || cur->is_null()) out.set(key, v);
    };
    set_missing("_type", Value("url_transparent"));
    set_missing("url", Value(*embed_url));
    set_missing("id", Value(video_id));
    set_missing("upload_date", Value(upload_date));
    auto kw = html_search_meta({"keywords"}, *webpage, std::nullopt, nonfatal_opts(ctx));
    if (kw) {
        // Python: .split(', ') — split on comma+space.
        Value tags = Value::array({});
        size_t pos = 0;
        while (pos <= kw->size()) {
            size_t comma = kw->find(", ", pos);
            std::string part = (comma == std::string::npos) ? kw->substr(pos)
                                                            : kw->substr(pos, comma - pos);
            if (!part.empty()) tags.as_array().push_back(Value(part));
            if (comma == std::string::npos) break;
            pos = comma + 2;
        }
        set_missing("tags", tags);
    }
    return out;
IE_END
// ---- europa.py: EuropaIE / EuroParlWebstreamIE ----
// EuropaIE is _WORKING=False upstream; group20 precedent registers such
// extractors anyway (no GenericIE fallback exists in the C++ port).

IE_CLASS(EuropaIE, "Europa",
         R"(https?://ec\.europa\.eu/avservices/(?:video/player|audio/audioDetails)\.cfm\?.*?\bref=(?P<id>[A-Za-z0-9-]+))")
    std::string video_id = match_id(url).value_or("");
    auto xml_text = ctx.xml("http://ec.europa.eu/avservices/video/player/playlist.cfm?ID=" + video_id,
                            video_id);
    if (!xml_text) throw ExtractorError("Unable to download playlist");
    auto playlist = parse_xml(*xml_text);
    if (!playlist) throw ExtractorError("Unable to parse playlist XML");
    auto query = parse_qs(url);
    std::string preferred_lang = "en";
    if (auto sl = query.get("sitelang"); sl && !sl->empty()) preferred_lang = sl->front();
    std::vector<std::string> preferred_langs;
    auto add_lang = [&](const std::string& l) {
        if (std::find(preferred_langs.begin(), preferred_langs.end(), l) == preferred_langs.end())
            preferred_langs.push_back(l);
    };
    add_lang(preferred_lang);
    add_lang("en");
    add_lang("int");
    std::vector<std::string> reversed_langs(preferred_langs.rbegin(), preferred_langs.rend());
    // get_item(type, preference): ./info/{type}/item with <lg>/<label>.
    auto get_item = [&](const std::string& type) -> std::optional<std::string> {
        std::map<std::string, std::string> items;
        for (const XmlNode* item : playlist->findall_path("./info/" + type + "/item")) {
            auto lang = item->xpath_text({"lg"});
            auto label = item->xpath_text({"label"});
            if (lang && label) {
                std::string s = *label;
                size_t a = s.find_first_not_of(" \t\r\n");
                size_t b = s.find_last_not_of(" \t\r\n");
                items[*lang] = (a == std::string::npos) ? "" : s.substr(a, b - a + 1);
            }
        }
        for (const auto& p : preferred_langs) {
            auto it = items.find(p);
            if (it != items.end() && !it->second.empty()) return it->second;
        }
        return std::nullopt;
    };
    Value formats = Value::array({});
    for (const XmlNode* file_node : playlist->findall_path("./files/file")) {
        auto video_url = file_node->xpath_text({"url"});
        if (!video_url) continue;
        auto lang = file_node->xpath_text({"lg"});
        std::string lang_s = lang.value_or("");
        Value f = Value::object({});
        f.set("url", Value(*video_url));
        f.set("format_id", Value(lang_s));
        f.set("format_note", str_or_null(file_node->xpath_text({"lglabel"})));
        f.set("language_preference", Value(static_cast<double>(qualities_quality(reversed_langs, lang_s))));
        formats.as_array().push_back(f);
    }
    Value out = Value::object({});
    out.set("id", Value(video_id));
    out.set("title", Value(get_item("title").value_or(video_id)));
    out.set("description", str_or_null(get_item("description")));
    out.set("thumbnail", str_or_null(playlist->xpath_text({"./info/thumburl"})));
    if (auto d = playlist->xpath_text({"./info/date"}))
        out.set("upload_date", str_or_null(unified_strdate(*d)));
    if (auto d = playlist->xpath_text({"./info/duration"}))
        out.set("duration", num_or_null(parse_duration(*d)));
    if (auto v = playlist->xpath_text({"./info/views"}))
        out.set("view_count", ll_or_null(int_or_none(Value(*v))));
    out.set("formats", formats);
    return out;
IE_END

IE_CLASS(EuroParlWebstreamIE, "EuroParlWebstream",
         R"(https?://multimedia\.europarl\.europa\.eu/(?:\w+/)?webstreaming/(?:[\w-]+_)?(?P<id>[\w-]+))")
    std::string display_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value nextjs_data = search_nextjs_data(*webpage, display_id);
    const Value* page_props = nullptr;
    {
        const Value* props = jget(nextjs_data, "props");
        if (props) page_props = jget(*props, "pageProps");
    }
    auto json_info = ctx.json("https://acs-api.europarl.connectedviews.eu/api/FullMeeting", display_id,
                              true, std::nullopt,
                              {{"api-version", "1.0"},
                               {"tenantId", "bae646ca-1fc8-4363-80ba-2c04f06b4968"},
                               {"externalReference", display_id}});
    if (!json_info) throw ExtractorError("Unable to download meeting data");
    Value formats = Value::array({});
    Value subtitles = Value::object({});
    std::vector<std::string> hls_urls;
    const Value* mv = jget(*json_info, "meetingVideo");
    if (mv && mv->is_object()) {
        auto u = jstr(*mv, "hlsUrl");
        if (u && url_or_none(*u)) hls_urls.push_back(*u);
    }
    const Value* mvs = jget(*json_info, "meetingVideos");
    if (mvs && mvs->is_array()) {
        for (const auto& v : mvs->as_array()) {
            if (!v.is_object()) continue;
            auto u = jstr(v, "hlsUrl");
            if (u && url_or_none(*u)) hls_urls.push_back(*u);
        }
    }
    for (const auto& hls_url : hls_urls) {
        auto [fmts, subs] = ctx.m3u8_formats_and_subtitles(hls_url, display_id);
        for (auto& f : fmts) formats.as_array().push_back(f);
        subtitles = merge_subtitles({subtitles, subs});
    }
    std::optional<std::string> title;
    bool is_live = false;
    if (page_props) {
        const Value* media_item = jget(*page_props, "mediaItem");
        if (media_item && media_item->is_object()) {
            title = jstr(*media_item, "title");
            auto mst = jstr(*media_item, "mediaSubType");
            is_live = mst && *mst == "Live";
        }
        if (!title) title = jstr(*page_props, "title");
    }
    Value out = Value::object({});
    out.set("id", jval_or_null(json_info->find("id")));
    out.set("display_id", Value(display_id));
    out.set("title", str_or_null(title));
    out.set("formats", formats);
    out.set("subtitles", subtitles);
    out.set("release_timestamp", ll_or_null(parse_iso8601(jstr(*json_info, "startDateTime").value_or(""))));
    out.set("is_live", Value(is_live));
    return out;
IE_END

// ---- rumble.py: RumbleEmbedIE / RumbleIE / RumbleChannelIE ----

IE_CLASS(RumbleEmbedIE, "RumbleEmbed",
         R"(https?://(?:www\.)?rumble\.com/embed/(?:[0-9a-z]+\.)?(?P<id>[0-9a-z]+))")
    std::string video_id = match_id(url).value_or("");
    auto video = ctx.json("https://rumble.com/embedJS/u3/", video_id, true, std::nullopt,
                          {{"request", "video"}, {"ver", "2"}, {"v", video_id}});
    if (!video) throw ExtractorError("Unable to download embed info");
    {
        const Value* sys = jget(*video, "sys");
        if (sys) {
            auto msg = jstr(*sys, "msg");
            if (msg && ctx.warn) ctx.warn(*msg);
        }
    }
    std::optional<std::string> live_status;
    const Value* live_v = jget(*video, "live");
    const Value* dvr = jget(*video, "livestream_has_dvr");
    bool dvr_present = dvr && !dvr->is_null();
    bool dvr_truthy = dvr && ((dvr->is_bool() && dvr->as_bool()) ||
                              (dvr->is_number() && dvr->as_number() != 0) ||
                              (dvr->is_string() && !dvr->as_string().empty()));
    if (live_v && live_v->is_number()) {
        long long lv = static_cast<long long>(live_v->as_number());
        if (lv == 0) live_status = dvr_present ? "was_live" : "not_live";
        else if (lv == 1) live_status = dvr_truthy ? "is_upcoming" : "was_live";
        else if (lv == 2) live_status = "is_live";
    }
    Value formats = Value::array({});
    const Value* ua = jget(*video, "ua");
    if (ua && ua->is_object()) {
        for (const auto& [format_type, format_info] : ua->as_object()) {
            std::vector<std::pair<std::string, Value>> items;
            if (format_info.is_object()) {
                for (const auto& [height, vi] : format_info.as_object())
                    items.emplace_back(height, vi);
            } else if (format_info.is_array()) {
                for (const auto& vi : format_info.as_array())
                    items.emplace_back("", vi);
            }
            for (auto& [height_key, video_info] : items) {
                if (!video_info.is_object()) continue;
                Value meta = jval_or_null(video_info.find("meta"));
                if (!meta.is_object()) meta = Value::object({});
                if (!height_key.empty()) {
                    const Value* h = meta.find("h");
                    if (!h || !int_or_none(*h)) meta.set("h", Value(height_key));
                }
                auto url_v = jstr(video_info, "url");
                if (!url_v) continue;
                if (format_type == "tar") continue;
                if (format_type == "hls") {
                    bool meta_live = false;
                    const Value* ml = meta.find("live");
                    if (ml && ml->is_bool()) meta_live = ml->as_bool();
                    if (meta_live && live_v && live_v->is_number() &&
                        static_cast<long long>(live_v->as_number()) == 1)
                        live_status = "post_live";
                    M3u8Opts o;
                    o.ext = std::string("mp4");
                    o.m3u8_id = std::string("hls");
                    o.fatal = false;
                    o.live = live_status && *live_status == "is_live";
                    for (auto& f : ctx.m3u8_formats(*url_v, video_id, o))
                        formats.as_array().push_back(f);
                    continue;
                }
                bool is_timeline = format_type == "timeline";
                bool is_audio = format_type == "audio";
                Value f = Value::object({});
                f.set("url", Value(*url_v));
                std::string fid = format_type;
                if (const Value* h = meta.find("h")) {
                    std::string hs;
                    if (h->is_string()) hs = h->as_string();
                    else if (h->is_number()) hs = std::to_string(static_cast<long long>(h->as_number()));
                    if (!hs.empty()) fid += "-" + hs + "p";
                }
                f.set("format_id", Value(fid));
                if (is_timeline) f.set("format_note", Value("Timeline"));
                if (is_timeline) f.set("acodec", Value("none"));
                if (is_audio) f.set("vcodec", Value("none"));
                if (!is_timeline && !is_audio) {
                    const Value* fps = video->find("fps");
                    if (fps && !fps->is_null()) f.set("fps", *fps);
                }
                if (const Value* b = meta.find("bitrate"))
                    f.set("tbr", ll_or_null(int_or_none(*b)));
                if (const Value* s = meta.find("size"))
                    f.set("filesize", ll_or_null(int_or_none(*s)));
                if (const Value* w = meta.find("w"))
                    f.set("width", ll_or_null(int_or_none(*w)));
                if (const Value* h = meta.find("h"))
                    f.set("height", ll_or_null(int_or_none(*h)));
                formats.as_array().push_back(f);
            }
        }
    }
    Value subtitles = Value::object({});
    const Value* cc = jget(*video, "cc");
    if (cc && cc->is_object()) {
        for (const auto& [lang, sub_info] : cc->as_object()) {
            if (!sub_info.is_object()) continue;
            auto path = jstr(sub_info, "path");
            if (!path) continue;
            Value entry = Value::object({{"url", Value(*path)},
                                         {"name", Value(jstr(sub_info, "language").value_or(""))}});
            Value arr = Value::array({});
            const Value* cur = subtitles.find(lang);
            if (cur && cur->is_array()) arr = *cur;
            arr.as_array().push_back(entry);
            subtitles.set(lang, arr);
        }
    }
    Value thumbnails = Value::array({});
    const Value* t = jget(*video, "t");
    if (t && t->is_array()) {
        for (const auto& th : t->as_array()) {
            if (!th.is_object()) continue;
            Value entry = Value::object({});
            entry.set("url", jval_or_null(th.find("i")));
            entry.set("width", jval_or_null(th.find("w")));
            entry.set("height", jval_or_null(th.find("h")));
            thumbnails.as_array().push_back(entry);
        }
    }
    if (thumbnails.as_array().empty()) {
        auto i = jstr(*video, "i");
        if (i) thumbnails.as_array().push_back(Value::object({{"url", Value(*i)}}));
    }
    Value out = Value::object({});
    out.set("id", Value(video_id));
    if (auto title = jstr(*video, "title")) out.set("title", Value(unescape_html(*title)));
    out.set("formats", formats);
    out.set("subtitles", subtitles);
    out.set("thumbnails", thumbnails);
    if (auto pd = jstr(*video, "pubDate"))
        out.set("timestamp", ll_or_null(parse_iso8601(*pd)));
    const Value* author = jget(*video, "author");
    if (author && author->is_object()) {
        out.set("channel", jval_or_null(author->find("name")));
        out.set("channel_url", jval_or_null(author->find("url")));
        out.set("uploader", jval_or_null(author->find("name")));
    }
    if (!live_status || (*live_status != "is_live" && *live_status != "post_live")) {
        if (const Value* d = video->find("duration"))
            out.set("duration", ll_or_null(int_or_none(*d)));
    }
    out.set("live_status", str_or_null(live_status));
    return out;
IE_END

IE_CLASS(RumbleIE, "Rumble",
         R"(https?://(?:www\.)?rumble\.com/(?P<id>v[\w.-]+)[^/]*$)")
    std::string page_id = match_id(url).value_or("");
    // Python's pattern is v(?!ideos)[\w.-]+; PyRegex has no lookahead, so
    // the /videos listing prefix is excluded here instead.
    if (page_id.rfind("videos", 0) == 0) throw UnsupportedError(url);
    auto webpage = ctx.webpage(url, page_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    // RumbleEmbedIE._extract_embed_urls, inlined: the embed regex plus the
    // Rumble("play", ...) script fallback.
    std::optional<std::string> embed_url = rx_group_opt(
        ctx,
        {R"(<(?:script|iframe)[^>]+src=[\"\\'](https?://(?:www\.)?rumble\.com/embed/(?:[0-9a-z]+\.)?[0-9a-z]+))",
         R"([\"\\']embedUrl[\"\\']\s*:\s*[\"\\'](https?://(?:www\.)?rumble\.com/embed/(?:[0-9a-z]+\.)?[0-9a-z]+))"},
        *webpage, "embed url", "1");
    if (!embed_url) {
        auto play_id = rx_group_opt(
            ctx,
            {R"(<script>[^<]*\bRumble\(\s*\"play\"\s*,\s*{[^}]*[\\'\"]?video[\\'\"]?\s*:\s*[\\'\"]([0-9a-z]+)[\\'\"])"},
            *webpage, "embed id", "1");
        if (play_id) embed_url = "https://rumble.com/embed/" + *play_id;
    }
    if (!embed_url) throw UnsupportedError(url);
    Value extra = Value::object({});
    if (auto rel = rx_group_opt(ctx, {R"((?:Livestream begins|Streamed on):\s+<time datetime=\"([^\"]+))"},
                                *webpage, "release date", "1"))
        extra.set("release_timestamp", ll_or_null(parse_iso8601(*rel)));
    if (auto vc = rx_group_opt(ctx, {R"(\"userInteractionCount\"\s*:\s*(\d+))"},
                               *webpage, "view count", "1"))
        extra.set("view_count", ll_or_null(int_or_none(Value(*vc))));
    if (auto lc = rx_group_opt(ctx, {R"(<span data-js=\"rumbles_up_votes\">\s*([\d,.KM]+))"},
                               *webpage, "like count", "1")) {
        auto n = parse_count(*lc);
        if (n) extra.set("like_count", Value(static_cast<double>(*n)));
    }
    if (auto dc = rx_group_opt(ctx, {R"(<span data-js=\"rumbles_down_votes\">\s*([\d,.KM]+))"},
                               *webpage, "dislike count", "1")) {
        auto n = parse_count(*dc);
        if (n) extra.set("dislike_count", Value(static_cast<double>(*n)));
    }
    if (auto desc = get_element_by_class("media-description", *webpage)) {
        auto c = clean_html(*desc);
        if (c && !c->empty()) extra.set("description", Value(*c));
    }
    // Python's RumbleIE return carries no 'id' key, so the C++ port
    // passes no video_id either.
    return url_result(*embed_url, std::string("RumbleEmbed"), std::nullopt,
                      std::nullopt, true, extra);
IE_END

IE_CLASS(RumbleChannelIE, "RumbleChannel",
         R"((?P<url>https?://(?:www\.)?rumble\.com/(?:c|user)/(?P<id>[^&?#$/]+)))")
    auto m = match_valid_url(url);
    std::string channel_url = m.first.at("url");
    std::string playlist_id = m.first.at("id");
    Value entries = Value::array({});
    // Deviation: Python breaks the pagination on HTTP 404; the C++
    // fetcher has no status codes, so the loop stops when the page fetch
    // fails instead.
    for (long long page = 1;; ++page) {
        auto webpage = ctx.webpage(channel_url + "?page=" + std::to_string(page), playlist_id,
                                   false);
        if (!webpage) break;
        for (const auto& el : get_elements_html_by_class("videostream__link", *webpage)) {
            Value attrs = extract_attributes(el);
            auto href = jstr(attrs, "href");
            if (!href) continue;
            entries.as_array().push_back(
                url_result(*urljoin("https://rumble.com", *href), std::string("Rumble")));
        }
    }
    return playlist_result(entries, playlist_id);
IE_END

// ---- twitcasting.py: TwitCastingIE / TwitCastingLiveIE / TwitCastingUserIE ----
// Deviation: the C++ port has no videopassword flow (no credential/param
// plumbing for it); a password-protected page still raises the same
// expected ExtractorError via the password-form check below. Live
// websocket (llfmp4) formats are skipped: no websocket support.

IE_CLASS(TwitCastingIE, "TwitCasting",
         R"(https?://(?:[^/?#]+\.)?twitcasting\.tv/(?P<uploader_id>[^/?#]+)/(?:movie|twplayer)/(?P<id>\d+))")
    auto m = match_valid_url(url);
    std::string uploader_id = m.first.at("uploader_id");
    std::string video_id = m.first.at("id");
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    if (rx_opt(ctx, {R"(<form\s+method=\"POST\">\s*<input\s+[^>]+?name=\"password\")"},
               *webpage, "password form"))
        throw ExtractorError("This video is protected by a password, use the --video-password option", true);
    std::optional<std::string> title;
    if (auto t = get_element_by_id("movietitle", *webpage)) {
        auto c = clean_html(*t);
        if (c && !c->empty()) title = c;
    }
    if (!title) {
        title = html_search_meta({"og:title", "twitter:title"}, *webpage);
    }
    if (!title) throw RegexNotFoundError("Unable to extract title");
    // data-movie-playlist: JSON directly, or reversed base64.
    std::optional<Value> video_js_data;
    {
        auto dmp = rx_group_opt(ctx, {R"(data-movie-playlist=\'([^\']+?)\')"},
                                *webpage, "movie playlist", "1");
        if (dmp) {
            auto parsed = parse_json_ie(*dmp, video_id, nullptr, false);
            if (!parsed) {
                try {
                    std::string rev(dmp->rbegin(), dmp->rend());
                    std::string decoded = base64_decode_str(rev);
                    parsed = parse_json_ie(decoded, video_id, nullptr, false);
                } catch (...) {}
            }
            if (parsed && parsed->is_object()) {
                const Value* two = parsed->find("2");
                if (two && two->is_array()) video_js_data = *two;
            }
        }
    }
    std::optional<std::string> thumbnail;
    if (video_js_data && !video_js_data->as_array().empty())
        thumbnail = jstr(video_js_data->as_array()[0], "thumbnailUrl");
    if (!thumbnail) thumbnail = og_search_thumbnail(*webpage, nonfatal_opts(ctx));
    std::optional<std::string> description;
    if (auto d = get_element_by_id("authorcomment", *webpage)) {
        auto c = clean_html(*d);
        if (c && !c->empty()) description = c;
    }
    if (!description)
        description = html_search_meta({"description", "og:description", "twitter:description"},
                                       *webpage, std::nullopt, nonfatal_opts(ctx));
    std::optional<double> duration;
    if (video_js_data) {
        double sum = 0;
        bool any = false;
        for (const auto& y : video_js_data->as_array()) {
            if (!y.is_object()) continue;
            const Value* d = y.find("duration");
            if (!d) continue;
            auto f = float_or_none(*d);
            if (f) { sum += *f; any = true; }
        }
        if (any && sum != 0) duration = sum / 1000.0;
    }
    if (!duration) {
        if (auto d = get_element_by_class("tw-player-duration-time", *webpage)) {
            auto c = clean_html(*d);
            if (c) duration = parse_duration(*c);
        }
    }
    std::optional<long long> view_count;
    {
        auto v = rx_group_opt(ctx, {R"(Total\s*:\s*Views\s*([\d,]+))",
                                    R"(総視聴者\s*:\s*([\d,]+)\s*</)"},
                              *webpage, "views", "1");
        if (v) view_count = str_to_int(*v);
    }
    std::optional<long long> timestamp;
    if (auto dt = rx_group_opt(ctx, {R"(data-toggle=\"true\"[^>]+datetime=\"([^\"]+)\")"},
                               *webpage, "datetime", "1"))
        timestamp = unified_timestamp(*dt);
    bool is_live = contains(*webpage, "data-is-onlive=\"true\"") ||
                   contains(*webpage, "data-live-type=\"live\"") ||
                   contains(*webpage, "data-status=\"online\"");
    Value base_dict = Value::object({});
    base_dict.set("title", Value(*title));
    base_dict.set("description", str_or_null(description));
    base_dict.set("thumbnail", str_or_null(thumbnail));
    base_dict.set("timestamp", ll_or_null(timestamp));
    base_dict.set("uploader_id", Value(uploader_id));
    base_dict.set("duration", num_or_null(duration));
    base_dict.set("view_count", ll_or_null(view_count));
    base_dict.set("is_live", Value(is_live));
    // m3u8 urls: data-movie-url first, else video_js_data source urls.
    std::vector<std::string> m3u8_urls;
    {
        auto dmu = rx_group_opt(ctx, {R"(data-movie-url=\"([^\"]+)\")",
                                      R"(data-movie-url='([^']+)')"},
                                *webpage, "m3u8 url", "1");
        if (dmu) m3u8_urls.push_back(*dmu);
    }
    if (m3u8_urls.empty() && video_js_data) {
        for (const auto& y : video_js_data->as_array()) {
            if (!y.is_object()) continue;
            const Value* src = y.find("source");
            if (!src || !src->is_object()) continue;
            auto u = jstr(*src, "url");
            if (u && url_or_none(*u)) m3u8_urls.push_back(*u);
        }
    }
    Value out = Value::object({});
    out.set("id", Value(video_id));
    for (const auto& [k, v] : base_dict.as_object()) out.set(k, v);
    if (is_live) {
        auto stream_data = ctx.json("https://twitcasting.tv/streamserver.php", video_id,
                                    true, std::nullopt,
                                    {{"target", uploader_id}, {"mode", "client"}, {"player", "pc_web"}});
        if (!stream_data) throw ExtractorError("Unable to download live info");
        Value formats = Value::array({});
        const Value* tc_hls = jget(*stream_data, "tc-hls");
        const Value* streams = tc_hls ? jget(*tc_hls, "streams") : nullptr;
        if (streams && streams->is_object()) {
            static const std::vector<std::string> kQ = {"low", "medium", "high"};
            for (const auto& [quality, u] : streams->as_object()) {
                if (!u.is_string() || !url_or_none(u.as_string())) continue;
                Value f = Value::object({});
                f.set("url", Value(u.as_string()));
                f.set("format_id", Value("hls-" + quality));
                f.set("ext", Value("mp4"));
                f.set("quality", Value(static_cast<double>(qualities_quality(kQ, quality))));
                f.set("protocol", Value("m3u8"));
                Value hdrs = Value::object({{"Origin", Value("https://twitcasting.tv")},
                                            {"Referer", Value("https://twitcasting.tv/")}});
                f.set("http_headers", hdrs);
                formats.as_array().push_back(f);
            }
        }
        if (formats.as_array().empty())
            throw ExtractorError("This video requires login", true);
        out.set("formats", formats);
        out.set("_format_sort_fields", Value::array({Value("source")}));
    } else if (m3u8_urls.empty()) {
        throw ExtractorError("Failed to get m3u8 playlist");
    } else if (m3u8_urls.size() == 1) {
        M3u8Opts o;
        o.ext = std::string("mp4");
        o.m3u8_id = std::string("hls");
        Value formats = Value::array({});
        for (auto& f : ctx.m3u8_formats(m3u8_urls[0], video_id, o)) formats.as_array().push_back(f);
        out.set("formats", formats);
        Value hdrs = Value::object({{"Origin", Value("https://twitcasting.tv")},
                                    {"Referer", Value("https://twitcasting.tv/")}});
        out.set("http_headers", hdrs);
    } else {
        Value entries = Value::array({});
        for (size_t num = 0; num < m3u8_urls.size(); ++num) {
            Value e = Value::object({});
            e.set("id", Value(video_id + "-" + std::to_string(num)));
            e.set("url", Value(m3u8_urls[num]));
            e.set("ext", Value("mp4"));
            e.set("protocol", Value("m3u8"));
            Value hdrs = Value::object({{"Origin", Value("https://twitcasting.tv")},
                                        {"Referer", Value("https://twitcasting.tv/")}});
            e.set("http_headers", hdrs);
            for (const auto& [k, v] : base_dict.as_object()) e.set(k, v);
            entries.as_array().push_back(e);
        }
        out.set("_type", Value("multi_video"));
        out.set("entries", entries);
    }
    return out;
IE_END

IE_CLASS(TwitCastingLiveIE, "TwitCastingLive",
         R"(https?://(?:[^/?#]+\.)?twitcasting\.tv/(?P<id>[^/?#]+)/?(?:[#?]|$))")
    std::string uploader_id = match_id(url).value_or("");
    // POST with empty body; fatal=False so a missing response yields null.
    auto live_json = download_json(ctx.fetch,
                                   "https://frontendapi.twitcasting.tv/watch/user/" + uploader_id,
                                   uploader_id, std::nullopt, false, std::string(""));
    std::optional<bool> is_live;
    if (live_json) {
        const Value* il = jget(*live_json, "is_live");
        if (il && il->is_bool()) is_live = il->as_bool();
    }
    if (is_live && !*is_live) throw UserNotLive(uploader_id);
    auto webpage = ctx.webpage("https://twitcasting.tv/" + uploader_id + "/show/", uploader_id);
    if (!webpage) throw ExtractorError("Unable to download live history");
    bool live = is_live.value_or(false);
    if (!live) {
        live = rx_opt(ctx, {R"((?s)(<span\s+class=\"tw-movie-thumbnail2-badge\"\s+data-status=\"live\">\s*LIVE))"},
                      *webpage, "is live?").has_value();
    }
    auto current_live = rx_group_opt(
        ctx,
        {R"((?s)<a\s+class=\"tw-movie-thumbnail2\"\s+href=\"/[^/\"]+/movie/(?P<video_id>\d+)\")"},
        *webpage, "current live ID", "video_id");
    if (!live || !current_live) throw UserNotLive(uploader_id);
    // Python's url_result here carries no video_id (no 'id' key).
    return url_result("https://twitcasting.tv/" + uploader_id + "/movie/" + *current_live,
                      std::string("TwitCasting"), std::nullopt);
IE_END

IE_CLASS(TwitCastingUserIE, "TwitCastingUser",
         R"(https?://(?:[^/?#]+\.)?twitcasting\.tv/(?P<id>[^/?#]+)/(?:show|archive)/?(?:[#?]|$))")
    std::string uploader_id = match_id(url).value_or("");
    std::string base_url = "https://twitcasting.tv/" + uploader_id + "/show";
    std::string next_url = base_url;
    Value entries = Value::array({});
    for (long long page_num = 1;; ++page_num) {
        auto webpage = ctx.webpage(next_url, uploader_id, true, std::nullopt,
                                   {{"filter", "watchable"}});
        if (!webpage) break;
        // findall: <a class="tw-movie-thumbnail2" href="/.../movie/\d+">
        {
            PyRegex rx(R"((?s)<a\s+class=\"tw-movie-thumbnail2\"\s+href=\"(?P<url>/[^/\"]+/movie/\d+)\")");
            std::smatch sm;
            std::string rest = *webpage;
            while (rx.search_match(rest, sm)) {
                if (sm.size() > 1 && sm[1].matched)
                    entries.as_array().push_back(url_result(*urljoin(base_url, sm[1].str())));
                rest = sm.suffix().str();
            }
        }
        std::string next_pat = "<a href=\"(/" + uploader_id + "/show/" +
                               std::to_string(page_num) + "-\\d+)[?\"]";
        auto next_rel = rx_group_opt(ctx, {next_pat}, *webpage, "next url", "1");
        if (!next_rel) break;
        next_url = *urljoin(base_url, *next_rel);
    }
    return playlist_result(entries, uploader_id, uploader_id + " - Live History");
IE_END

// ---- mixlr.py: MixlrIE / MixlrRecoringIE ----
// Deviation: Python HEADs the progressive stream URL to detect the
// extension; the C++ fetcher has no HEAD support, so the extension is
// taken from the URL (fallback mp3, like Python's octet-stream case).

IE_CLASS(MixlrIE, "Mixlr",
         R"(https?://(?:www\.)?(?P<username>[\w-]+)\.mixlr\.com/events/(?P<id>\d+))")
    auto m = match_valid_url(url);
    std::string username = m.first.at("username");
    std::string event_id = m.first.at("id");
    auto broadcast_info = ctx.json("https://api.mixlr.com/v3/channels/" + username +
                                       "/events/" + event_id, event_id);
    if (!broadcast_info) throw ExtractorError("Unable to download broadcast info");
    Value formats = Value::array({});
    std::optional<std::string> format_url;
    {
        const Value* included = jget(*broadcast_info, "included");
        if (included && included->is_array() && !included->as_array().empty()) {
            const Value* attrs = jget(included->as_array()[0], "attributes");
            if (attrs) {
                auto u = jstr(*attrs, "progressive_stream_url");
                if (u && url_or_none(*u)) format_url = u;
            }
        }
    }
    if (format_url) {
        std::string ext = determine_ext(*format_url, std::nullopt).value_or("mp3");
        formats.as_array().push_back(Value::object({{"url", Value(*format_url)},
                                                    {"ext", Value(ext)},
                                                    {"vcodec", Value("none")}}));
    }
    std::optional<std::string> release_str;
    const Value* data_attrs = nullptr;
    {
        const Value* data = jget(*broadcast_info, "data");
        if (data) data_attrs = jget(*data, "attributes");
        if (data_attrs) release_str = jstr(*data_attrs, "starts_at");
    }
    if (formats.as_array().empty() && release_str)
        throw ExtractorError("This event will start at " + *release_str, true);
    Value out = Value::object({});
    out.set("id", Value(event_id));
    out.set("uploader", Value(username));
    out.set("formats", formats);
    out.set("release_timestamp", ll_or_null(release_str ? parse_iso8601(*release_str) : std::nullopt));
    // merge: included[0].attributes first, then data.attributes wins.
    auto merge_attrs = [&](const Value* attrs) {
        if (!attrs || !attrs->is_object()) return;
        if (auto t = jstr(*attrs, "title")) out.set("title", Value(*t));
        if (auto s = jstr(*attrs, "started_at"))
            out.set("timestamp", ll_or_null(parse_iso8601(*s)));
        if (const Value* c = attrs->find("concurrent_view_count"))
            out.set("concurrent_view_count", ll_or_null(int_or_none(*c)));
        if (const Value* h = attrs->find("heart_count"))
            out.set("like_count", ll_or_null(int_or_none(*h)));
        if (const Value* l = attrs->find("live"))
            if (l->is_bool()) out.set("is_live", Value(l->as_bool()));
        if (auto d = jstr(*attrs, "description")) out.set("description", Value(*d));
        if (auto th = jstr(*attrs, "artwork_url"))
            if (url_or_none(*th)) out.set("thumbnail", Value(*th));
        if (auto b = jstr(*attrs, "broadcaster_id")) out.set("uploader_id", Value(*b));
    };
    {
        const Value* included = jget(*broadcast_info, "included");
        if (included && included->is_array() && !included->as_array().empty())
            merge_attrs(jget(included->as_array()[0], "attributes"));
    }
    merge_attrs(data_attrs);
    return out;
IE_END

IE_CLASS(MixlrRecoringIE, "MixlrRecoring",
         R"(https?://(?:www\.)?(?P<username>[\w-]+)\.mixlr\.com/recordings/(?P<id>\d+))")
    auto m = match_valid_url(url);
    std::string username = m.first.at("username");
    std::string recording_id = m.first.at("id");
    auto recording_info = ctx.json("https://api.mixlr.com/v3/channels/" + username +
                                       "/recordings/" + recording_id, recording_id);
    if (!recording_info) throw ExtractorError("Unable to download recording info");
    Value out = Value::object({});
    out.set("id", Value(recording_id));
    const Value* data = jget(*recording_info, "data");
    const Value* attrs = data ? jget(*data, "attributes") : nullptr;
    if (attrs && attrs->is_object()) {
        if (auto v = jstr(*attrs, "file_format")) out.set("ext", Value(*v));
        if (auto v = jstr(*attrs, "url"))
            if (url_or_none(*v)) out.set("url", Value(*v));
        if (auto v = jstr(*attrs, "title")) out.set("title", Value(*v));
        if (auto v = jstr(*attrs, "description")) out.set("description", Value(*v));
        if (auto v = jstr(*attrs, "created_at"))
            out.set("timestamp", ll_or_null(parse_iso8601(*v)));
        if (const Value* d = attrs->find("duration"))
            out.set("duration", ll_or_null(int_or_none(*d)));
        if (auto v = jstr(*attrs, "artwork_url"))
            if (url_or_none(*v)) out.set("thumbnail", Value(*v));
        if (auto v = jstr(*attrs, "user_id")) out.set("uploader_id", Value(*v));
    }
    return out;
IE_END

// ---- ninecninemedia.py: NineCNineMediaIE / CPTwentyFourIE ----

IE_CLASS(NineCNineMediaIE, "NineCNineMedia",
         R"(9c9media:(?P<destination_code>[^:]+):(?P<id>\d+))")
    auto m = match_valid_url(url);
    std::string destination_code = m.first.at("destination_code");
    std::string content_id = m.first.at("id");
    std::string api_base = "http://capi.9c9media.com/destinations/" + destination_code +
                           "/platforms/desktop/contents/" + content_id + "/";
    auto content = ctx.json(api_base, content_id, true, std::nullopt,
                            {{"$include", "[Media.Name,Season,ContentPackages.Duration,ContentPackages.Id]"}});
    if (!content) throw ExtractorError("Unable to download content info");
    auto title = jstr(*content, "Name");
    if (!title) throw ExtractorError("Unable to extract title");
    const Value* packages = jget(*content, "ContentPackages");
    if (!packages || !packages->is_array() || packages->as_array().empty())
        throw ExtractorError("No content packages");
    const Value& package0 = packages->as_array()[0];
    auto package_id = jstr_or_num(package0, "Id");
    if (!package_id) throw ExtractorError("Unable to extract package id");
    std::string package_url = api_base + "contentpackages/" + *package_id + "/";
    auto content_package = ctx.json(package_url, content_id, true, std::nullopt,
                                    {{"$include", "[HasClosedCaptions]"}});
    if (!content_package) throw ExtractorError("Unable to download content package");
    // DRM: Python report_drm raises unless allow_unplayable_formats; the
    // C++ port has no such parameter, so a DRM constraint always raises.
    {
        const Value* constraints = jget(*content_package, "Constraints");
        const Value* security = constraints ? jget(*constraints, "Security") : nullptr;
        const Value* type = security ? jget(*security, "Type") : nullptr;
        if (type && !type->is_null())
            throw ExtractorError("This video is DRM protected", true);
    }
    std::string manifest_base = package_url + "manifest.";
    Value formats = Value::array({});
    {
        M3u8Opts o;
        o.ext = std::string("mp4");
        o.m3u8_id = std::string("hls");
        o.fatal = false;
        for (auto& f : ctx.m3u8_formats(manifest_base + "m3u8", content_id, o))
            formats.as_array().push_back(f);
    }
    {
        ManifestOpts o;
        o.f4m_id = std::string("hds");
        o.fatal = false;
        for (auto& f : ctx.f4m_formats(manifest_base + "f4m", content_id, o))
            formats.as_array().push_back(f);
    }
    {
        ManifestOpts o;
        o.mpd_id = std::string("dash");
        o.fatal = false;
        for (auto& f : ctx.mpd_formats(manifest_base + "mpd", content_id, o))
            formats.as_array().push_back(f);
    }
    Value thumbnails = Value::array({});
    const Value* images = jget(*content, "Images");
    if (images && images->is_array()) {
        for (const auto& img : images->as_array()) {
            if (!img.is_object()) continue;
            auto u = jstr(img, "Url");
            if (!u) continue;
            Value t = Value::object({});
            t.set("url", Value(*u));
            if (const Value* w = img.find("Width")) t.set("width", ll_or_null(int_or_none(*w)));
            if (const Value* h = img.find("Height")) t.set("height", ll_or_null(int_or_none(*h)));
            thumbnails.as_array().push_back(t);
        }
    }
    Value tags = Value::array({});
    const Value* tag_list = jget(*content, "Tags");
    if (tag_list && tag_list->is_array()) {
        for (const auto& e : tag_list->as_array()) {
            auto n = jstr(e, "Name");
            if (n) tags.as_array().push_back(Value(*n));
        }
    }
    Value categories = Value::array({});
    const Value* genre_list = jget(*content, "Genres");
    if (genre_list && genre_list->is_array()) {
        for (const auto& e : genre_list->as_array()) {
            auto n = jstr(e, "Name");
            if (n) categories.as_array().push_back(Value(*n));
        }
    }
    const Value* season = jget(*content, "Season");
    Value season_obj = season && season->is_object() ? *season : Value::object({});
    Value out = Value::object({});
    out.set("id", Value(content_id));
    out.set("title", Value(*title));
    auto desc = jstr(*content, "Desc");
    if (!desc) desc = jstr(*content, "ShortDesc");
    out.set("description", str_or_null(desc));
    if (auto b = jstr(*content, "BroadcastDateTime"))
        out.set("timestamp", ll_or_null(parse_iso8601(*b)));
    if (const Value* ep = content->find("Episode"))
        out.set("episode_number", ll_or_null(int_or_none(*ep)));
    out.set("season", jval_or_null(season_obj.find("Name")));
    if (const Value* sn = season_obj.find("Number"))
        out.set("season_number", ll_or_null(int_or_none(*sn)));
    if (auto sid = jstr_or_num(season_obj, "Id")) out.set("season_id", Value(*sid));
    const Value* media = jget(*content, "Media");
    if (media) out.set("series", jval_or_null(media->find("Name")));
    out.set("tags", tags);
    out.set("categories", categories);
    if (const Value* d = content_package->find("Duration"))
        out.set("duration", num_or_null(float_or_none(*d)));
    out.set("formats", formats);
    out.set("thumbnails", thumbnails);
    const Value* hcc = jget(*content_package, "HasClosedCaptions");
    if (hcc && hcc->is_bool() && hcc->as_bool()) {
        Value subs = Value::object({});
        subs.set("en", Value::array({Value::object({{"url", Value(manifest_base + "vtt")},
                                                    {"ext", Value("vtt")}}),
                                     Value::object({{"url", Value(manifest_base + "srt")},
                                                    {"ext", Value("srt")}})}) );
        out.set("subtitles", subs);
    }
    return out;
IE_END

IE_CLASS(CPTwentyFourIE, "CPTwentyFour",
         R"(https?://(?:www\.)?cp24\.com/news/(?P<id>[^?#]+))")
    std::string display_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    auto video_id = rx_group_opt(ctx, {R"(getAuthStates\(\"([^\"]+)\",\s?\"([^\"]+)\"\);)"},
                                 *webpage, "video id", "1");
    auto destination = rx_group_opt(ctx, {R"(getAuthStates\(\"([^\"]+)\",\s?\"([^\"]+)\"\);)"},
                                    *webpage, "destination", "2");
    if (!video_id || !destination) throw RegexNotFoundError("Unable to extract video id");
    return url_result("9c9media:" + *destination + ":" + *video_id,
                      std::string("NineCNineMedia"), *video_id);
IE_END

// ---- mit.py: TechTVMITIE / OCWMITIE ----

IE_CLASS(TechTVMITIE, "TechTVMIT",
         R"(https?://techtv\.mit\.edu/(?:videos|embeds)/(?P<id>\d+))")
    std::string video_id = match_id(url).value_or("");
    auto raw_page = ctx.webpage("http://techtv.mit.edu/videos/" + video_id, video_id);
    if (!raw_page) throw ExtractorError("Unable to download webpage");
    std::string clean_page;
    {
        PyRegex rx(R"((?s)<!--.*?-->)");
        clean_page = rx.subn("", *raw_page).first;
    }
    std::string base_url = proto_relative_url(
        rx_fatal(ctx, {R"(ipadUrl: \'(.+?cloudfront.net/)\')"}, *raw_page, "base url"), "http:");
    auto formats_json = rx_fatal(ctx, {R"(bitrates: (\[.+?\]))"}, *raw_page, "video formats");
    auto formats_mit = parse_json_ie(formats_json, video_id);
    if (!formats_mit || !formats_mit->is_array())
        throw ExtractorError("Unable to parse video formats");
    Value formats = Value::array({});
    for (const auto& f : formats_mit->as_array()) {
        if (!f.is_object()) continue;
        auto furl = jstr(f, "url");
        if (!furl) continue;
        size_t colon = furl->find(':');
        std::string ext = (colon == std::string::npos) ? "" : furl->substr(0, colon);
        std::string rest = (colon == std::string::npos) ? *furl : furl->substr(colon + 1);
        Value fmt = Value::object({});
        fmt.set("format_id", jval_or_null(f.find("label")));
        fmt.set("url", Value(base_url + rest));
        fmt.set("ext", Value(ext));
        fmt.set("format", jval_or_null(f.find("label")));
        fmt.set("width", jval_or_null(f.find("width")));
        fmt.set("vbr", jval_or_null(f.find("bitrate")));
        formats.as_array().push_back(fmt);
    }
    Value out = Value::object({});
    out.set("id", Value(video_id));
    out.set("title", str_or_null(get_element_by_id("edit-title", clean_page)));
    out.set("formats", formats);
    if (auto d = get_element_by_id("edit-description", clean_page)) {
        auto c = clean_html(*d);
        if (c) out.set("description", Value(*c));
    }
    out.set("thumbnail", str_or_null(rx_fatal(ctx, {R"((?s)playlist:.*?url: \'(.+?)\')"},
                                              *raw_page, "thumbnail")));
    return out;
IE_END

IE_CLASS(OCWMITIE, "OCWMIT",
         R"(https?://ocw\.mit\.edu/courses/(?P<topic>[a-z0-9\-]+))")
    auto m = match_valid_url(url);
    std::string topic = m.first.at("topic");
    auto webpage = ctx.webpage(url, topic);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    auto title = html_search_meta({"WT.cg_s"}, *webpage, std::nullopt, nonfatal_opts(ctx));
    auto description = html_search_meta({"Description"}, *webpage, std::nullopt, nonfatal_opts(ctx));
    std::optional<std::string> yt;
    {
        auto emb = rx_group_opt(ctx, {R"(ocw_embed_chapter_media\((.+?)\))"},
                                *webpage, "embed chapter media", "1");
        if (!emb) emb = rx_group_opt(ctx, {R"(ocw_embed_media\((.+?)\))"},
                                     *webpage, "embed media", "1");
        if (emb) {
            // re.sub(r'[\'\"]', '', ...) then re.split(r', ?', ...)
            std::string meta = *emb;
            std::string stripped;
            for (char c : meta) if (c != '\'' && c != '"') stripped += c;
            std::vector<std::string> parts;
            size_t pos = 0;
            while (pos <= stripped.size()) {
                size_t comma = stripped.find(',', pos);
                std::string part = (comma == std::string::npos) ? stripped.substr(pos)
                                                                 : stripped.substr(pos, comma - pos);
                size_t a = part.find_first_not_of(" \t");
                size_t b = part.find_last_not_of(" \t");
                parts.push_back(a == std::string::npos ? "" : part.substr(a, b - a + 1));
                if (comma == std::string::npos) break;
                pos = comma + 1;
            }
            if (parts.size() > 1) yt = parts[1];
        }
    }
    if (!yt) throw ExtractorError("Unable to find embedded YouTube video.");
    // YoutubeIE.extract_id, minimal form.
    std::optional<std::string> video_id;
    {
        // NOTE: parse_qs returns by value; keep it alive while using .get().
        auto qs = parse_qs(*yt);
        auto v = qs.get("v");
        if (v && !v->empty()) video_id = v->front();
    }
    if (!video_id) {
        video_id = rx_group_opt(ctx, {R"(youtu\.be/([^?#&/]+))",
                                      R"(/(?:embed|v|shorts)/([^?#&/]+))"},
                                *yt, "youtube id", "1");
    }
    if (!video_id) throw RegexNotFoundError("Unable to extract YouTube id");
    Value extra = Value::object({});
    extra.set("title", str_or_null(title));
    extra.set("description", str_or_null(description));
    return url_result(*yt, std::string("Youtube"), *video_id, std::nullopt, true, extra);
IE_END

// ---- raywenderlich.py: RayWenderlichIE / RayWenderlichCourseIE ----
// Deviation: VimeoIE._smuggle_referrer is not supported in the C++ port,
// so the Vimeo player URL is returned without smuggled referrer data.
// Registration order matters: the lesson IE must come before the course
// IE (the course pattern prefix-matches lesson URLs; Python overrides
// suitable(), the C++ port relies on registration order).

IE_CLASS(RayWenderlichIE, "RayWenderlich",
         R"(https?://(?:videos\.raywenderlich\.com/courses|(?:www\.)?raywenderlich\.com)/(?P<course_id>[^/]+)/lessons/(?P<id>\d+))")
    auto m = match_valid_url(url);
    std::string course_id = m.first.at("course_id");
    std::string lesson_id = m.first.at("id");
    std::string display_id = course_id + "/" + lesson_id;
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    auto thumbnail = og_search_thumbnail(*webpage, nonfatal_opts(ctx));
    if (!thumbnail)
        thumbnail = html_search_meta({"twitter:image"}, *webpage, std::nullopt, nonfatal_opts(ctx));
    if (contains(*webpage, ">Subscribe to unlock"))
        throw ExtractorError("This content is only available for subscribers", true);
    Value info = Value::object({});
    info.set("thumbnail", str_or_null(thumbnail));
    auto vimeo_id = rx_group_opt(ctx, {R"(data-vimeo-id=[\"\\'](\d+))"},
                                 *webpage, "vimeo id", "1");
    if (!vimeo_id) {
        auto data_s = rx_group_opt(ctx, {R"(data-collection=([\"\\'])(?P<data>\{.+?\})\1)"},
                                   *webpage, "data collection", "data");
        Value data = Value::object({});
        if (data_s) {
            auto parsed = parse_json_ie(*data_s, display_id,
                                        [](const std::string& s) { return unescape_html(s); },
                                        false);
            if (parsed) data = *parsed;
        }
        // _extract_video_id(data, lesson_id): upstream compares the int
        // ordinal to the str lesson_id, which is never equal, so it always
        // returns None and the video id comes from the thumbnail fallback.
        // The C++ port reproduces that quirk instead of "fixing" it.
        std::optional<std::string> video_id;
        if (!video_id) {
            if (!thumbnail) throw RegexNotFoundError("Unable to extract video id");
            video_id = rx_group_opt(ctx, {R"(/videos/(\d+)/)"}, *thumbnail, "video id", "1");
        }
        if (!video_id) throw RegexNotFoundError("Unable to extract video id");
        std::map<std::string, std::string> headers = {
            {"Referer", url}, {"X-Requested-With", "XMLHttpRequest"}};
        if (auto csrf = html_search_meta({"csrf-token"}, *webpage, std::nullopt, nonfatal_opts(ctx)))
            headers["X-CSRF-Token"] = *csrf;
        auto video_json = ctx.json("https://videos.raywenderlich.com/api/v1/videos/" + *video_id + ".json",
                                   display_id, true, std::nullopt, {}, headers);
        if (!video_json) throw ExtractorError("Unable to download video info");
        const Value* video = jget(*video_json, "video");
        if (!video) throw ExtractorError("Unable to extract video");
        const Value* clips = jget(*video, "clips");
        if (!clips || !clips->is_array() || clips->as_array().empty())
            throw ExtractorError("No video clips");
        vimeo_id = jstr_or_num(clips->as_array()[0], "provider_id");
        if (!vimeo_id) throw ExtractorError("Unable to extract vimeo id");
        info.set("_type", Value("url_transparent"));
        info.set("title", jval_or_null(video->find("name")));
        auto desc = jstr(*video, "description");
        if (!desc) desc = jstr(*video, "meta_description");
        info.set("description", str_or_null(desc));
        if (const Value* d = video->find("duration"))
            info.set("duration", ll_or_null(int_or_none(*d)));
        if (auto ca = jstr(*video, "created_at"))
            info.set("timestamp", ll_or_null(unified_timestamp(*ca)));
    }
    // merge_first lets the url_result's _type win, so the transparent flag
    // must be set on the result itself, not only on info.
    bool transparent = info.find("_type") && info.find("_type")->is_string() &&
                       info.find("_type")->as_string() == "url_transparent";
    Value result = url_result("https://player.vimeo.com/video/" + *vimeo_id,
                              std::string("Vimeo"), *vimeo_id, std::nullopt, transparent);
    return merge_first(info, result);
IE_END

IE_CLASS(RayWenderlichCourseIE, "RayWenderlichCourse",
         R"(https?://(?:videos\.raywenderlich\.com/courses|(?:www\.)?raywenderlich\.com)/(?P<id>[^/]+))")
    std::string course_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, course_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value entries = Value::array({});
    std::set<std::string> seen;
    {
        std::string pat = "<a[^>]+\\bhref=[\"\\'](/" + course_id + "/lessons/\\d+)";
        PyRegex rx(pat);
        std::smatch sm;
        std::string rest = *webpage;
        while (rx.search_match(rest, sm)) {
            if (sm.size() > 1 && sm[1].matched) {
                std::string lesson_url = sm[1].str();
                if (seen.insert(lesson_url).second)
                    entries.as_array().push_back(
                        url_result(*urljoin(url, lesson_url), std::string("RayWenderlich")));
            }
            rest = sm.suffix().str();
        }
    }
    auto title = og_search_title(*webpage, nonfatal_opts(ctx));
    if (!title)
        title = html_search_meta({"twitter:title"}, *webpage, std::nullopt, nonfatal_opts(ctx));
    return playlist_result(entries, course_id, title);
IE_END

// ---- rbgtum.py: RbgTumIE / RbgTumCourseIE / RbgTumNewCourseIE ----

IE_CLASS(RbgTumIE, "RbgTum",
         R"(https?://(?:live\.rbg\.tum\.de|tum\.live)/w/(?P<id>[^?#]+))")
    std::string video_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    // NOTE: html_search_regex_group takes only a named group; numeric
    // groups must go through the local rx_group_opt helper (stoi branch).
    auto m3u8 = rx_group_opt(ctx, {R"(\"(https://[^\"]+\.m3u8[^\"]*))"}, *webpage, "m3u8", "1");
    if (!m3u8) throw RegexNotFoundError("Unable to extract m3u8 URL");
    auto lecture_title = rx_group_opt(ctx, {R"(<h1[^>]*>([^<]+)</h1>)"}, *webpage, "title", "1");
    std::string series = remove_start(html_extract_title(*webpage).value_or(""), "TUM-Live | ");
    Value formats = Value::array({});
    {
        M3u8Opts o;
        o.ext = std::string("mp4");
        o.m3u8_id = std::string("hls");
        for (auto& f : ctx.m3u8_formats(*m3u8, video_id, o)) formats.as_array().push_back(f);
    }
    Value out = Value::object({});
    out.set("id", Value(video_id));
    if (lecture_title)
        out.set("title", Value(*lecture_title));
    out.set("series", Value(series));
    out.set("formats", formats);
    return out;
IE_END

IE_CLASS(RbgTumCourseIE, "RbgTumCourse",
         R"(https?://(?P<hostname>(?:live\.rbg\.tum\.de|tum\.live))/old/course/(?P<id>(?P<year>\d+)/(?P<term>\w+)/(?P<slug>[^/?#]+)))")
    auto m = match_valid_url(url);
    std::string course_id = m.first.at("id");
    std::string hostname = m.first.at("hostname");
    std::string year = m.first.at("year");
    std::string term = m.first.at("term");
    std::string slug = m.first.at("slug");
    auto meta = ctx.json("https://" + hostname + "/api/courses/" + slug + "/", course_id,
                         false, std::nullopt, {{"year", year}, {"term", term}});
    std::optional<std::string> lecture_series_title;
    Value lectures = Value::array({});
    if (meta) {
        lecture_series_title = jstr(*meta, "Name");
        const Value* streams = jget(*meta, "Streams");
        if (streams && streams->is_array()) {
            for (const auto& s : streams->as_array()) {
                auto sid = jstr_or_num(s, "ID");
                if (!sid) continue;
                lectures.as_array().push_back(
                    url_result("https://" + hostname + "/w/" + slug + "/" + *sid,
                               std::string("RbgTum")));
            }
        }
    }
    if (lectures.as_array().empty()) {
        auto webpage = ctx.webpage(url, course_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        lecture_series_title = remove_start(html_extract_title(*webpage).value_or(""), "TUM-Live | ");
        PyRegex rx(R"(href=\"(/w/[^/\"]+/[^/\"]+)\")");
        std::smatch sm;
        std::string rest = *webpage;
        while (rx.search_match(rest, sm)) {
            if (sm.size() > 1 && sm[1].matched)
                lectures.as_array().push_back(
                    url_result("https://" + hostname + sm[1].str(), std::string("RbgTum")));
            rest = sm.suffix().str();
        }
    }
    return playlist_result(lectures, course_id, lecture_series_title);
IE_END

IE_CLASS(RbgTumNewCourseIE, "RbgTumNewCourse",
         R"(https?://(?P<hostname>(?:live\.rbg\.tum\.de|tum\.live))/\?)")
    auto query = parse_qs(url);
    std::vector<std::string> errors;
    for (const char* key : {"year", "term", "slug"}) {
        auto v = query.get(key);
        if (!v || v->empty()) errors.push_back(key);
    }
    if (!errors.empty()) {
        std::string msg = "Input URL is missing query parameters: ";
        for (size_t i = 0; i < errors.size(); ++i) {
            if (i) msg += ", ";
            msg += errors[i];
        }
        throw ExtractorError(msg);
    }
    std::string year = query.get("year")->front();
    std::string term = query.get("term")->front();
    std::string slug = query.get("slug")->front();
    auto m = match_valid_url(url);
    std::string hostname = m.first.at("hostname");
    return url_result("https://" + hostname + "/old/course/" + year + "/" + term + "/" + slug,
                      std::string("RbgTumCourse"));
IE_END

// ---- foxnews.py: FoxNewsIE / FoxNewsVideoIE / FoxNewsArticleIE ----

IE_CLASS(FoxNewsIE, "FoxNews",
         R"(https?://video\.(?:insider\.)?fox(?:news|business)\.com/v/(?:video-embed\.html\?video_id=)?(?P<id>\d+))")
    std::string video_id = match_id(url).value_or("");
    Value info = extract_amp_feed(
        ctx, "https://api.foxnews.com/v3/video-player/" + video_id + "?callback=uid_" + video_id);
    info.set("id", Value(video_id));
    return info;
IE_END

IE_CLASS(FoxNewsVideoIE, "FoxNewsVideo",
         R"(https?://(?:www\.)?foxnews\.com/video/(?P<id>\d+))")
    std::string video_id = match_id(url).value_or("");
    return url_result("https://video.foxnews.com/v/" + video_id,
                      std::string("FoxNews"), video_id);
IE_END

IE_CLASS(FoxNewsArticleIE, "FoxNewsArticle",
         R"(https?://(?:www\.)?(?:insider\.)?foxnews\.com/([^/]+/)+(?P<id>[a-z-]+))")
    // Deviation: Python's pattern has (?!v) after foxnews.com/; PyRegex has
    // no lookahead. The id group is [a-z-]+, so /v/<digits> and
    // /video/<digits> URLs still cannot match; only a hypothetical
    // /v/<letters> article URL would differ.
    std::string display_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    auto video_id = rx_group_opt(ctx, {R"(data-video-id=([\"'])(?P<id>[^\"']+)\1)"},
                                 *webpage, "video ID", "id");
    if (video_id) {
        return url_result("http://video.foxnews.com/v/" + *video_id,
                          std::string("FoxNews"));
    }
    // FoxNewsIE._extract_embed_urls, inlined; first match wins.
    auto embed = rx_group_opt(
        ctx,
        {R"(<(?:script|(?:amp-)?iframe)[^>]+\bsrc=[\"'](?:https?:)?//video\.foxnews\.com/v/(?:video-embed\.html|embed\.js)\?(?:[^>\"']+&)?(?:video_)?id=(?P<video_id>\d+))"},
        *webpage, "embed url", "video_id");
    if (!embed) throw ExtractorError("Unable to extract video ID");
    return url_result("https://video.foxnews.com/v/video-embed.html?video_id=" + *embed,
                      std::string("FoxNews"));
IE_END

// ---- prankcast.py: PrankCastIE / PrankCastPostIE ----

IE_CLASS(PrankCastIE, "PrankCast",
         R"(https?://(?:www\.)?prankcast\.com/[^/?#]+/showreel/(?P<id>\d+)-(?P<display_id>[^/?#]+))")
    auto m = match_valid_url(url);
    std::string video_id = m.first.at("id");
    std::string display_id = m.first.at("display_id");
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value nextjs = search_nextjs_data(*webpage, video_id);
    const Value* props = jget(nextjs, "props");
    const Value* page_props = props ? jget(*props, "pageProps") : nullptr;
    const Value* json_info = page_props ? jget(*page_props, "ssr_data_showreel") : nullptr;
    if (!json_info) throw ExtractorError("Unable to extract showreel data");
    auto uploader = jstr(*json_info, "user_name");
    Value guests = Value::array({});
    if (auto gj = jstr(*json_info, "guests_json")) {
        auto parsed = parse_json_ie(*gj, video_id, nullptr, false);
        if (parsed && parsed->is_array()) guests = *parsed;
    }
    std::optional<long long> start_date, end_date;
    if (auto sd = jstr(*json_info, "start_date")) start_date = parse_iso8601(*sd);
    if (auto ed = jstr(*json_info, "end_date")) end_date = parse_iso8601(*ed);
    Value cast = Value::array({});
    auto add_name = [&cast](const std::optional<std::string>& n) {
        if (n && !n->empty()) cast.as_array().push_back(Value(*n));
    };
    add_name(uploader);
    if (guests.is_array()) {
        for (const auto& g : guests.as_array()) {
            if (g.is_object()) add_name(jstr(g, "name"));
        }
    }
    std::string title = jstr(*json_info, "broadcast_title").value_or("");
    if (title.empty()) title = og_search_title(*webpage, nonfatal_opts(ctx)).value_or("");
    Value tags = Value::array({});
    if (auto bt = jstr(*json_info, "broadcast_tags")) {
        for (const auto& t : split_char(*bt, ',')) tags.as_array().push_back(Value(t));
    }
    Value categories = Value::array({});
    if (auto bc = jstr(*json_info, "broadcast_category"))
        categories.as_array().push_back(Value(*bc));
    Value out = Value::object({});
    out.set("id", Value(video_id));
    out.set("title", Value(title));
    out.set("display_id", Value(display_id));
    std::string media_url;
    if (auto bu = jstr(*json_info, "broadcast_url")) media_url += *bu;
    if (auto rh = jstr(*json_info, "recording_hash")) media_url += *rh;
    out.set("url", Value(media_url + ".mp3"));
    out.set("timestamp", ll_or_null(start_date));
    out.set("uploader", str_or_null(uploader));
    out.set("channel_id", str_or_null(jstr_or_num(*json_info, "user_id")));
    if (start_date && end_date)
        out.set("duration", Value(static_cast<double>(*end_date - *start_date)));
    out.set("cast", cast);
    out.set("description", str_or_null(jstr(*json_info, "broadcast_description")));
    out.set("categories", categories);
    out.set("tags", tags);
    return out;
IE_END

IE_CLASS(PrankCastPostIE, "PrankCastPost",
         R"(https?://(?:www\.)?prankcast\.com/[^/?#]+/posts/(?P<id>\d+)-(?P<display_id>[^/?#]+))")
    auto m = match_valid_url(url);
    std::string video_id = m.first.at("id");
    std::string display_id = m.first.at("display_id");
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value nextjs = search_nextjs_data(*webpage, video_id);
    const Value* props = jget(nextjs, "props");
    const Value* page_props = props ? jget(*props, "pageProps") : nullptr;
    const Value* post = page_props ? jget(*page_props, "ssr_data_posts") : nullptr;
    if (!post) throw ExtractorError("Unable to extract post data");
    Value content = Value::object({});
    if (auto pcj = jstr(*post, "post_contents_json")) {
        auto parsed = parse_json_ie(*pcj, video_id, nullptr, false);
        if (parsed && parsed->is_array() && !parsed->as_array().empty())
            content = parsed->as_array()[0];
    }
    std::string title = og_search_title(*webpage, nonfatal_opts(ctx)).value_or("");
    if (auto pt = jstr(*post, "post_title")) title = *pt;
    Value tags = Value::array({});
    if (auto pt = jstr(*post, "post_tags")) {
        for (const auto& t : split_char(*pt, ',')) {
            std::string s = trim_ws(t);
            if (!s.empty()) tags.as_array().push_back(Value(s));
        }
    }
    std::optional<std::string> media_url;
    for (const char* k : {"secure_url", "url"}) {
        auto u = jstr(content, k);
        if (u && url_or_none(*u)) { media_url = u; break; }
    }
    std::optional<long long> timestamp;
    if (auto sd = jstr(content, "start_date")) timestamp = parse_iso8601(*sd, ' ');
    if (!timestamp) {
        if (auto cd = jstr(content, "crdate")) timestamp = parse_iso8601(*cd, ' ');
    }
    if (!timestamp) {
        if (auto ca = jstr(content, "created_at")) timestamp = parse_iso8601(*ca);
    }
    Value categories = Value::array({});
    if (auto cat = jstr(content, "category")) {
        if (!cat->empty()) categories.as_array().push_back(Value(*cat));
    }
    Value cast = Value::array({});
    auto add_name = [&cast](const std::optional<std::string>& n) {
        if (n && !n->empty()) cast.as_array().push_back(Value(*n));
    };
    add_name(jstr(*post, "user_name"));
    if (auto gj = jstr(content, "guests_json")) {
        auto parsed = parse_json_ie(*gj, video_id, nullptr, false);
        if (parsed && parsed->is_array()) {
            for (const auto& g : parsed->as_array()) {
                if (g.is_object()) add_name(jstr(g, "name"));
            }
        }
    }
    Value out = Value::object({});
    out.set("id", Value(video_id));
    out.set("display_id", Value(display_id));
    out.set("title", Value(title));
    out.set("description", str_or_null(jstr(*post, "post_body")));
    out.set("tags", tags);
    out.set("channel_id", str_or_null(jstr_or_num(*post, "user_id")));
    out.set("uploader", str_or_null(jstr(*post, "user_name")));
    out.set("url", str_or_null(media_url));
    out.set("timestamp", ll_or_null(timestamp));
    if (auto d = fnum_opt(content.find("duration"))) out.set("duration", Value(*d));
    out.set("categories", categories);
    out.set("cast", cast);
    return out;
IE_END

// ---- seznamzpravy.py: SeznamZpravyIE / SeznamZpravyArticleIE ----

IE_CLASS(SeznamZpravyIE, "SeznamZpravy",
         R"(https?://(?:www\.)?seznamzpravy\.cz/iframe/player\?.*\bsrc=)")
    // NOTE: parse_qs returns by value; keep it alive while using .get().
    auto params = parse_qs(url);
    auto src_v = params.get("src");
    auto title_v = params.get("title");
    if (!src_v || src_v->empty() || !title_v || title_v->empty())
        throw ExtractorError("Invalid URL");
    std::string src = src_v->front();
    std::string title = title_v->front();
    std::string video_id;
    if (auto cid = params.get("contentId")) {
        if (!cid->empty()) video_id = cid->front();
    }
    if (video_id.empty()) {
        // _raw_id: last path segment of the src URL.
        std::string path = src;
        if (auto q = path.find('?'); q != std::string::npos) path = path.substr(0, q);
        if (auto slash = path.rfind('/'); slash != std::string::npos)
            video_id = path.substr(slash + 1);
    }
    Value formats = Value::array({});
    {
        std::optional<Value> sdn_data = ctx.json(src + "spl2,2,VOD", video_id, true);
        if (sdn_data) {
            // Location redirect: the new URL becomes the urljoin base.
            std::string sdn_base = src + "spl2,2,VOD";
            if (auto loc = jstr(*sdn_data, "Location")) {
                sdn_base = *loc;
                auto again = ctx.json(*loc, video_id, true);
                if (again) sdn_data = again;
            }
            const Value* data = jget(*sdn_data, "data");
            const Value* mp4s = data ? jget(*data, "mp4") : nullptr;
            if (mp4s && mp4s->is_object()) {
                for (const auto& [format_id, fd] : mp4s->as_object()) {
                    if (!fd.is_object()) continue;
                    auto rel = jstr(fd, "url");
                    if (!rel) continue;
                    std::optional<long long> width, height;
                    const Value* res = fd.find("resolution");
                    if (res && res->is_array() && res->as_array().size() >= 2) {
                        width = int_or_none(res->as_array()[0]);
                        height = int_or_none(res->as_array()[1]);
                    }
                    Value f = Value::object({});
                    f.set("url", Value(*urljoin(sdn_base, *rel)));
                    f.set("format_id", Value("http-" + format_id));
                    if (auto bw = int_or_none(jval_or_null(fd.find("bandwidth"))))
                        f.set("tbr", Value(static_cast<double>(*bw) / 1000.0));
                    f.set("width", ll_or_null(width));
                    f.set("height", ll_or_null(height));
                    if (auto codec = jstr(fd, "codec")) {
                        auto pc = parse_codecs(*codec);
                        f.set("vcodec", str_or_null(pc.vcodec));
                        f.set("acodec", str_or_null(pc.acodec));
                    }
                    formats.as_array().push_back(f);
                }
            }
            const Value* pls = jget(*sdn_data, "pls");
            auto pls_url = [&](const char* k) -> std::optional<std::string> {
                if (!pls || !pls->is_object()) return std::nullopt;
                const Value* e = pls->find(k);
                if (!e || !e->is_object()) return std::nullopt;
                return jstr(*e, "url");
            };
            if (auto dash = pls_url("dash")) {
                ManifestOpts o;
                o.fatal = false;
                o.mpd_id = std::string("dash");
                for (auto& f : ctx.mpd_formats(*urljoin(sdn_base, *dash), video_id, o))
                    formats.as_array().push_back(f);
            }
            if (auto hls = pls_url("hls")) {
                M3u8Opts o;
                o.ext = std::string("mp4");
                o.m3u8_id = std::string("hls");
                o.fatal = false;
                for (auto& f : ctx.m3u8_formats(*urljoin(sdn_base, *hls), video_id, o))
                    formats.as_array().push_back(f);
            }
        }
    }
    Value out = Value::object({});
    out.set("id", Value(video_id));
    out.set("title", Value(title));
    if (auto th = params.get("poster")) {
        if (!th->empty()) out.set("thumbnail", Value(th->front()));
    }
    if (auto d = params.get("duration")) {
        if (!d->empty()) out.set("duration", ll_or_null(int_or_none(Value(d->front()))));
    }
    if (auto se = params.get("series")) {
        if (!se->empty()) out.set("series", Value(se->front()));
    }
    out.set("formats", formats);
    return out;
IE_END

IE_CLASS(SeznamZpravyArticleIE, "SeznamZpravyArticle",
         R"(https?://(?:www\.)?(?:seznam\.cz/zpravy|seznamzpravy\.cz)/clanek/(?:[^/?#&]+)-(?P<id>\d+))")
    std::string article_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, article_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value info = search_json_ld(*webpage, article_id, false);
    std::optional<std::string> title = jstr(info, "title");
    if (!title) title = og_search_title(*webpage, nonfatal_opts(ctx));
    std::optional<std::string> description = jstr(info, "description");
    if (!description) description = og_search_description(*webpage, nonfatal_opts(ctx));
    // SeznamZpravyIE._extract_embed_urls, inlined. The iframe src is
    // protocol-relative, so it is resolved against the article URL.
    Value entries = Value::array({});
    {
        PyRegex rx(R"(<iframe\b[^>]+src=[\"'](?P<url>(?:https?:)?//(?:www\.)?seznamzpravy\.cz/iframe/player\?.*?)[\"'])");
        std::smatch sm;
        std::string rest = *webpage;
        while (rx.search_match(rest, sm)) {
            if (sm.size() > 1 && sm[1].matched)
                entries.as_array().push_back(
                    url_result(*urljoin(url, sm[1].str()), std::string("SeznamZpravy")));
            rest = sm.suffix().str();
        }
    }
    return playlist_result(entries, article_id, title, description);
IE_END

// ---- senategov.py: SenateISVPIE / SenateGovIE ----

// (stream_num, stream_domain, stream_id, msl3) per committee.
static const std::map<std::string, std::tuple<std::string, std::string, std::string, std::string>> kSenateCommittees = {
    {"ag", {"76440", "https://ag-f.akamaihd.net", "2036803", "agriculture"}},
    {"aging", {"76442", "https://aging-f.akamaihd.net", "2036801", "aging"}},
    {"approps", {"76441", "https://approps-f.akamaihd.net", "2036802", "appropriations"}},
    {"arch", {"", "https://ussenate-f.akamaihd.net", "", "arch"}},
    {"armed", {"76445", "https://armed-f.akamaihd.net", "2036800", "armedservices"}},
    {"banking", {"76446", "https://banking-f.akamaihd.net", "2036799", "banking"}},
    {"budget", {"76447", "https://budget-f.akamaihd.net", "2036798", "budget"}},
    {"cecc", {"76486", "https://srs-f.akamaihd.net", "2036782", "srs_cecc"}},
    {"commerce", {"80177", "https://commerce1-f.akamaihd.net", "2036779", "commerce"}},
    {"csce", {"75229", "https://srs-f.akamaihd.net", "2036777", "srs_srs"}},
    {"dpc", {"76590", "https://dpc-f.akamaihd.net", "", "dpc"}},
    {"energy", {"76448", "https://energy-f.akamaihd.net", "2036797", "energy"}},
    {"epw", {"76478", "https://epw-f.akamaihd.net", "2036783", "environment"}},
    {"ethics", {"76449", "https://ethics-f.akamaihd.net", "2036796", "ethics"}},
    {"finance", {"76450", "https://finance-f.akamaihd.net", "2036795", "finance_finance"}},
    {"foreign", {"76451", "https://foreign-f.akamaihd.net", "2036794", "foreignrelations"}},
    {"govtaff", {"76453", "https://govtaff-f.akamaihd.net", "2036792", "hsgac"}},
    {"help", {"76452", "https://help-f.akamaihd.net", "2036793", "help"}},
    {"indian", {"76455", "https://indian-f.akamaihd.net", "2036791", "indianaffairs"}},
    {"intel", {"76456", "https://intel-f.akamaihd.net", "2036790", "intelligence"}},
    {"intlnarc", {"76457", "https://intlnarc-f.akamaihd.net", "", "internationalnarcoticscaucus"}},
    {"jccic", {"85180", "https://jccic-f.akamaihd.net", "2036778", "jccic"}},
    {"jec", {"76458", "https://jec-f.akamaihd.net", "2036789", "jointeconomic"}},
    {"judiciary", {"76459", "https://judiciary-f.akamaihd.net", "2036788", "judiciary"}},
    {"rpc", {"76591", "https://rpc-f.akamaihd.net", "", "rpc"}},
    {"rules", {"76460", "https://rules-f.akamaihd.net", "2036787", "rules"}},
    {"saa", {"76489", "https://srs-f.akamaihd.net", "2036780", "srs_saa"}},
    {"smbiz", {"76461", "https://smbiz-f.akamaihd.net", "2036786", "smallbusiness"}},
    {"srs", {"75229", "https://srs-f.akamaihd.net", "2031966", "srs_srs"}},
    {"uscc", {"76487", "https://srs-f.akamaihd.net", "2036781", "srs_uscc"}},
    {"vetaff", {"76462", "https://vetaff-f.akamaihd.net", "2036785", "veteransaffairs"}},
};

IE_CLASS(SenateISVPIE, "SenateISVP",
         R"(https?://(?:www\.)?senate\.gov/isvp/?\?(?P<qs>.+))")
    auto m = match_valid_url(url);
    // NOTE: parse_qs returns by value; keep it alive while using .get().
    auto qs = parse_qs("http://localhost/?" + m.first.at("qs"));
    auto filename_v = qs.get("filename");
    auto comm_v = qs.get("comm");
    if (!filename_v || filename_v->empty() || !comm_v || comm_v->empty())
        throw ExtractorError("Invalid URL", true);
    std::string filename = filename_v->front();
    std::string video_id = remove_end(filename, ".mp4");
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::string committee = comm_v->front();
    auto it = kSenateCommittees.find(committee);
    if (it == kSenateCommittees.end()) throw ExtractorError("Unknown committee");
    const auto& [stream_num, stream_domain, stream_id, msl3] = it->second;
    std::vector<std::string> alternatives = {
        "https://www-senate-gov-media-srs.akamaized.net/hls/live/" + stream_id + "/" + committee + "/" + filename + "/master.m3u8",
        "https://www-senate-gov-msl3archive.akamaized.net/" + msl3 + "/" + filename + "_1/master.m3u8",
        stream_domain + "/i/" + filename + "_1@" + stream_num + "/master.m3u8",
        stream_domain + "/i/" + filename + ".mp4/master.m3u8",
    };
    Value formats = Value::array({});
    Value subtitles = Value::object({});
    for (const auto& video_url : alternatives) {
        M3u8Opts o;
        o.ext = std::string("mp4");
        o.fatal = false;
        auto [fmts, subs] = ctx.m3u8_formats_and_subtitles(video_url, video_id, o);
        formats = Value::array({});
        subtitles = Value::object({});
        for (auto& f : fmts) formats.as_array().push_back(f);
        subtitles = subs;
        if (!formats.as_array().empty()) break;
    }
    Value old_ids = Value::array({Value(archive_id("SenateGov", video_id))});
    Value out = Value::object({});
    out.set("id", Value(video_id));
    out.set("title", str_or_null(html_extract_title(*webpage)));
    out.set("formats", formats);
    out.set("subtitles", subtitles);
    if (auto poster = qs.get("poster")) {
        if (!poster->empty()) out.set("thumbnail", str_or_null(url_or_none(poster->front())));
    }
    out.set("_old_archive_ids", old_ids);
    return out;
IE_END

IE_CLASS(SenateGovIE, "SenateGov",
         R"(https?://(?:www\.)?(?:agriculture|aging|appropriations|armed-services|banking|budget|commerce|energy|epw|finance|foreign|help|intelligence|inaugural|judiciary|rules|sbc|veterans)\.senate\.gov)")
    // Python _generic_id: url-unquoted basename of the URL (query included).
    std::string display_id = url;
    if (auto slash = display_id.rfind('/'); slash != std::string::npos)
        display_id = display_id.substr(slash + 1);
    display_id = url_unquote(display_id);
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    // SenateISVPIE._extract_embed_urls, inlined; first match wins.
    auto embed = rx_group_opt(
        ctx,
        {R"(<iframe[^>]+src=[\"'](?P<url>https?://www\.senate\.gov/isvp/?\?[^\"']+)[\"'])"},
        *webpage, "isvp url", "url");
    if (!embed) throw UnsupportedError(url);
    Value out = extract_url(*embed, ctx);
    out.set("_type", Value("url_transparent"));
    out.set("ie_key", Value("SenateISVP"));
    out.set("display_id", Value(display_id));
    std::optional<std::string> title = og_search_title(*webpage, nonfatal_opts(ctx));
    if (!title) title = html_extract_title(*webpage);
    if (title) {
        std::string t = *title;
        if (auto pipe = t.find('|'); pipe != std::string::npos) t = t.substr(0, pipe);
        // re.sub(r'\s+', ' ', ...) then strip.
        std::string collapsed;
        bool in_space = false;
        for (char c : t) {
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
                if (!in_space && !collapsed.empty()) collapsed += ' ';
                in_space = true;
            } else {
                collapsed += c;
                in_space = false;
            }
        }
        out.set("title", Value(trim_ws(collapsed)));
    }
    out.set("description", str_or_null(og_search_description(*webpage, nonfatal_opts(ctx))));
    out.set("thumbnail", str_or_null(og_search_thumbnail(*webpage, nonfatal_opts(ctx))));
    if (auto age = rta_search(*webpage)) out.set("age_limit", Value(static_cast<double>(*age)));
    return out;
IE_END

// ---- nfb.py: NFBIE / NFBSeriesIE ----

// NFBBaseIE._extract_ep_info, as a free function (used by both classes).
Value nfb_ep_info(const Value& data, const std::string& video_id,
                  const std::optional<std::string>& slug) {
    std::vector<Value> episodes;
    if (data.is_array()) {
        for (const auto& e : data.as_array()) episodes.push_back(e);
    } else if (data.is_object()) {
        for (const auto& [k, e] : data.as_object()) episodes.push_back(e);
    }
    const Value* ep = nullptr;
    for (const auto& e : episodes) {
        if (!e.is_object()) continue;
        auto eu = jstr(e, "embed_url");
        if (eu && eu->find(video_id) != std::string::npos) { ep = &e; break; }
    }
    Value info = Value::object({});
    if (ep) {
        if (auto d = jstr(*ep, "description")) info.set("description", Value(*d));
        if (auto t = jstr(*ep, "thumbnail_url")) {
            if (url_or_none(*t)) info.set("thumbnail", Value(*t));
        }
        const Value* dl = jget(*ep, "data_layer");
        if (dl && dl->is_object()) {
            if (auto u = jstr(*dl, "episodeMaker")) info.set("uploader", Value(*u));
            if (auto y = int_or_none(jval_or_null(dl->find("episodeYear"))))
                info.set("release_year", Value(static_cast<double>(*y)));
            if (auto e2 = jstr(*dl, "episodeTitle")) info.set("episode", Value(*e2));
            if (auto s = jstr(*dl, "seasonTitle")) {
                info.set("season", Value(*s));
                if (auto n = parse_count(*s))
                    info.set("season_number", Value(static_cast<double>(*n)));
            }
            if (auto s = jstr(*dl, "seriesTitle")) info.set("series", Value(*s));
        }
    }
    info.set("id", Value(video_id));
    std::string title;
    if (auto s = jstr(info, "series")) title = *s;
    if (auto e = jstr(info, "episode")) {
        if (!title.empty()) title += " - ";
        title += *e;
    }
    info.set("title", Value(title));
    std::string subj = slug.value_or(video_id);
    {
        PyRegex rx(R"([/-]e(?:pisode)?-?(\d+)(?:[/-]|$))");
        std::smatch sm;
        if (rx.search_match(subj, sm) && sm.size() > 1 && sm[1].matched) {
            if (auto n = int_or_none(Value(sm[1].str())))
                info.set("episode_number", Value(static_cast<double>(*n)));
        }
    }
    return info;
}

IE_CLASS(NFBIE, "NFB",
         R"(https?://(?:www\.)?(?P<site>nfb|onf)\.ca/(?:(?P<type_f>film)/(?P<id_f>[^/?#&]+)|(?P<type_s>series?)/(?P<id_s>[^/?#&]+/s(?:ea|ai)son\d+/episode\d+)))")
    // _VALID_URL is a list of two patterns upstream; the branches use
    // distinct group names here because PyRegex names must be unique.
    auto m = match_valid_url(url);
    std::string site = m.first.at("site");
    std::string type_ = m.first.count("type_f") ? m.first.at("type_f") : m.first.at("type_s");
    std::string slug = m.first.count("id_f") ? m.first.at("id_f") : m.first.at("id_s");
    // _download_webpage_handle: the constructed URL may redirect.
    auto res = request_webpage(ctx.fetch, "https://www." + site + ".ca/" + type_ + "/" + slug + "/",
                               slug);
    if (!res) throw ExtractorError("Unable to download webpage");
    std::string webpage = res->content;
    // type_ can change from film to serie(s) after redirect.
    {
        auto m2 = match_valid_url(res->final_url);
        type_ = m2.first.count("type_f") ? m2.first.at("type_f") : m2.first.at("type_s");
        slug = m2.first.count("id_f") ? m2.first.at("id_f") : m2.first.at("id_s");
    }
    // The page also carries episodesData JSON; the greedy contains pattern
    // would over-consume into it, so anchor the end at the closing script.
    Value player_data = search_json(R"(window\.PLAYER_OPTIONS\[[^\]]+\]\s*=)", webpage,
                                    "player data", slug, R"(;\s*</script>)");
    const Value* overlay = jget(player_data, "overlay");
    std::string overlay_url = overlay ? jstr(*overlay, "url").value_or("") : "";
    // video_id: match the overlay URL against this class's patterns.
    std::string video_id;
    {
        auto m3 = match_valid_url(overlay_url);
        video_id = m3.first.count("id_f") ? m3.first.at("id_f") : m3.first.at("id_s");
    }
    Value formats = Value::array({});
    Value subtitles = Value::object({});
    {
        auto src = jstr(player_data, "source");
        if (!src) throw ExtractorError("Unable to extract source");
        M3u8Opts o;
        o.ext = std::string("mp4");
        o.m3u8_id = std::string("hls");
        auto [fmts, subs] = ctx.m3u8_formats_and_subtitles(*src, video_id, o);
        for (auto& f : fmts) formats.as_array().push_back(f);
        subtitles = subs;
        if (auto dv = jstr(player_data, "dvSource")) {
            if (url_or_none(*dv)) {
                M3u8Opts o2;
                o2.ext = std::string("mp4");
                o2.m3u8_id = std::string("dv");
                o2.preference = -2;
                o2.fatal = false;
                auto [dfmts, dsubs] = ctx.m3u8_formats_and_subtitles(*dv, video_id, o2);
                for (auto& f : dfmts) {
                    f.set("format_note", Value("described video"));
                    formats.as_array().push_back(f);
                }
                subtitles = merge_subtitles({subtitles, dsubs});
            }
        }
    }
    Value info = Value::object({});
    if (type_ == "film") {
        info.set("id", Value(video_id));
        info.set("title", str_or_null(rx_group_opt(
            ctx, {R"([\"']nfb_version_title[\"']\s*:\s*[\"']([^\"']+))"}, webpage, "title", "1")));
        info.set("description", str_or_null(rx_group_opt(
            ctx, {R"(<[^>]+\bid=[\"']tabSynopsis[\"'][^>]*>\s*<p[^>]*>\s*([^<]+))"},
            webpage, "description", "1")));
        info.set("thumbnail", str_or_null(jstr(player_data, "poster")));
        info.set("uploader", str_or_null(rx_group_opt(
            ctx, {R"(<[^>]+\bitemprop=[\"']director[\"'][^>]*>([^<]+))"}, webpage, "uploader", "1")));
        auto year = rx_group_opt(ctx, {R"([\"']nfb_version_year[\"']\s*:\s*[\"']([^\"']+))"},
                                 webpage, "release year", "1");
        if (year) info.set("release_year", ll_or_null(int_or_none(Value(*year))));
    } else {
        // episodesData is a JSON object upstream (default contains pattern);
        // the value is an object keyed by episode id, not an array.
        // Anchor the end at the closing script: the greedy pattern would
        // otherwise over-consume into the PLAYER_OPTIONS block below it.
        Value ep_data = search_json(R"(episodesData\s*:)", webpage, "episode data", video_id,
                                    R"(</script>)", R"({(?s:.+)})", false);
        info = nfb_ep_info(ep_data, video_id, slug);
    }
    Value base = Value::object({});
    base.set("formats", formats);
    base.set("subtitles", subtitles);
    Value jsonld = search_json_ld(webpage, video_id, false);
    return merge_first(merge_first(base, info), jsonld);
IE_END

IE_CLASS(NFBSeriesIE, "NFBSeries",
         R"(https?://(?:www\.)?(?P<site>nfb|onf)\.ca/(?P<type>series?)/(?P<id>[^/?#&]+)/?(?:[?#]|$))")
    auto m = match_valid_url(url);
    std::string site = m.first.at("site");
    std::string type_ = m.first.at("type");
    std::string series_id = m.first.at("id");
    std::string season_path = (type_ == "serie") ? "saison" : "season";
    auto webpage = ctx.webpage("https://www." + site + ".ca/" + type_ + "/" + series_id + "/" +
                               season_path + "1/episode1", series_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value episodes = search_json(R"(episodesData\s*:)", *webpage, "episode data", series_id,
                                 R"(</script>)", R"({(?s:.+)})", true);
    Value entries = Value::array({});
    std::vector<Value> eps;
    if (episodes.is_array()) {
        for (const auto& e : episodes.as_array()) eps.push_back(e);
    } else if (episodes.is_object()) {
        for (const auto& [k, e] : episodes.as_object()) eps.push_back(e);
    }
    NFBIE nfb;
    for (const auto& episode : eps) {
        if (!episode.is_object()) continue;
        auto embed_url = jstr(episode, "embed_url");
        if (!embed_url || !nfb.suitable(*embed_url)) continue;
        auto m2 = nfb.match_valid_url(*embed_url);
        std::string ep_id = m2.first.count("id_f") ? m2.first.at("id_f") : m2.first.at("id_s");
        Value ep_info = nfb_ep_info(Value::array({episode}), ep_id, std::nullopt);
        entries.as_array().push_back(
            url_result(*embed_url, std::string("NFB"), std::nullopt, std::nullopt, false, ep_info));
    }
    return playlist_result(entries, series_id);
IE_END

}  // namespace

void register_group27_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out) {
    // Wave 1.
    out.push_back(std::make_shared<EbayIE>());
    out.push_back(std::make_shared<EbayLiveIE>());
    out.push_back(std::make_shared<WSJIE>());
    out.push_back(std::make_shared<WSJArticleIE>());
    out.push_back(std::make_shared<S4CIE>());
    out.push_back(std::make_shared<S4CSeriesIE>());
    out.push_back(std::make_shared<RuvIE>());
    out.push_back(std::make_shared<RuvSpilaIE>());
    out.push_back(std::make_shared<LastFMIE>());
    out.push_back(std::make_shared<LastFMPlaylistIE>());
    out.push_back(std::make_shared<LastFMUserIE>());
    out.push_back(std::make_shared<CNNIE>());
    out.push_back(std::make_shared<CNNIndonesiaIE>());
    out.push_back(std::make_shared<EuropaIE>());
    out.push_back(std::make_shared<EuroParlWebstreamIE>());
    // Wave 2.
    out.push_back(std::make_shared<RumbleEmbedIE>());
    out.push_back(std::make_shared<RumbleIE>());
    out.push_back(std::make_shared<RumbleChannelIE>());
    out.push_back(std::make_shared<TwitCastingIE>());
    out.push_back(std::make_shared<TwitCastingLiveIE>());
    out.push_back(std::make_shared<TwitCastingUserIE>());
    out.push_back(std::make_shared<MixlrIE>());
    out.push_back(std::make_shared<MixlrRecoringIE>());
    out.push_back(std::make_shared<NineCNineMediaIE>());
    out.push_back(std::make_shared<CPTwentyFourIE>());
    out.push_back(std::make_shared<TechTVMITIE>());
    out.push_back(std::make_shared<OCWMITIE>());
    // Lesson before course: the course pattern prefix-matches lesson URLs.
    out.push_back(std::make_shared<RayWenderlichIE>());
    out.push_back(std::make_shared<RayWenderlichCourseIE>());
    out.push_back(std::make_shared<RbgTumIE>());
    out.push_back(std::make_shared<RbgTumCourseIE>());
    out.push_back(std::make_shared<RbgTumNewCourseIE>());
    // Wave 3.
    out.push_back(std::make_shared<FoxNewsIE>());
    out.push_back(std::make_shared<FoxNewsVideoIE>());
    out.push_back(std::make_shared<FoxNewsArticleIE>());
    out.push_back(std::make_shared<PrankCastIE>());
    out.push_back(std::make_shared<PrankCastPostIE>());
    out.push_back(std::make_shared<SeznamZpravyIE>());
    out.push_back(std::make_shared<SeznamZpravyArticleIE>());
    out.push_back(std::make_shared<SenateISVPIE>());
    out.push_back(std::make_shared<SenateGovIE>());
    out.push_back(std::make_shared<NFBIE>());
    out.push_back(std::make_shared<NFBSeriesIE>());
}

}  // namespace ytdlp
