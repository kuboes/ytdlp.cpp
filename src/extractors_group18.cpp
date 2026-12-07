// Site extractors, group 18: the a..b range, dependency-light sites
// (Allstar, AMP/BleacherReport, Antenna, BFMTV, Blerp, BoxCast, Bpb,
// ACast, AcFun, Agora, AsobiChannel, Audius, BanBye, Bluesky, Boosty).
// Deviations from Python are noted at each extractor.
#include "extractors_group18.hpp"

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

#include "extractor_common.hpp"
#include "extractor_manifests.hpp"
#include "extractor_net.hpp"
#include "extractor_search.hpp"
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
std::string join_nonempty_str(const std::vector<std::string>& parts, const std::string& delim) {
    std::string out;
    for (const auto& p : parts) {
        if (p.empty()) continue;
        if (!out.empty()) out += delim;
        out += p;
    }
    return out;
}
// Python's _yield_json_ld (group6 copy): raw JSON-LD script blocks.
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
bool json_ld_is_type(const Value& e, const std::string& type) {
    const Value* t = jget(e, "@type");
    if (!t) return false;
    if (t->is_string()) return t->as_string() == type;
    if (t->is_array()) {
        for (const Value& v : t->as_array())
            if (v.is_string() && v.as_string() == type) return true;
    }
    return false;
}
// Python's _search_json_ld with an expected type: returns the first
// matching object's {title, timestamp} subset (Antenna article only
// needs those two fields).
Value search_json_ld_typed(const std::string& html, const std::string& video_id,
                           const std::string& type) {
    for (const auto& e : yield_json_ld(html, video_id)) {
        if (!json_ld_is_type(e, type)) continue;
        Value info = Value::object({});
        if (auto t = jstr(e, "headline")) info.set("title", Value(*t));
        else if (auto t = jstr(e, "name")) info.set("title", Value(*t));
        if (auto d = jstr(e, "datePublished")) {
            if (auto ts = unified_timestamp(*d)) info.set("timestamp", Value(static_cast<double>(*ts)));
        }
        return info;
    }
    throw ExtractorError("Unable to extract JSON-LD");
}

// Boilerplate for the common one-class-per-file extractors.
#define IE_CLASS(name, key, valid)                                    \
    class name : public InfoExtractor {                              \
    public:                                                          \
        std::string ie_key() const override { return key; }         \
        std::string valid_url() const override { return valid; }    \
        Value real_extract(const std::string& url, ExtractContext& ctx) override {

#define IE_END } };

// ---- amp.py: AMPIE (base class, no _VALID_URL of its own) ----
// Parses an Akamai Adaptive Media Player feed; shared by
// BleacherReportCMSIE. C++: a free function, not a class.
Value amp_extract_feed_info(ExtractContext& ctx, const std::string& url) {
    auto feed = download_json(ctx.fetch, url, std::nullopt,
                              "Unable to download Akamai AMP feed", true, std::nullopt, {},
                              {}, [](const std::string& s) { return strip_jsonp(s); });
    if (!feed) throw ExtractorError("Unable to download Akamai AMP feed");
    const Value* channel = jget(*feed, "channel");
    const Value* item = channel ? jget(*channel, "item") : nullptr;
    if (!item || !item->is_object()) {
        std::string err = "unknown error";
        if (const Value* e = jget(*feed, "error")) {
            if (e->is_string()) err = e->as_string();
        }
        throw ExtractorError("AMP said: " + err);
    }
    auto get_media_node = [&](const std::string& name) -> const Value* {
        std::string media_name = "media-" + name;
        const Value* group = jget(*item, "media-group");
        if (group && group->is_object()) {
            if (const Value* v = jget(*group, media_name)) return v;
        }
        if (const Value* v = jget(*item, media_name)) return v;
        return jget(*item, name);
    };
    auto media_url = [&](const Value& node) -> std::optional<std::string> {
        const Value* attrs = jget(node, "@attributes");
        if (!attrs) return std::nullopt;
        auto u = jstr(*attrs, "url");
        if (!u) return std::nullopt;
        return url_or_none(*u);
    };
    std::string video_id;
    if (auto g = jstr(*item, "guid")) video_id = *g;

    Value thumbnails = Value::array({});
    if (const Value* node = get_media_node("thumbnail")) {
        std::vector<Value> nodes;
        if (node->is_array()) nodes = node->as_array();
        else nodes = {*node};
        for (const Value& n : nodes) {
            const Value* attrs = jget(n, "@attributes");
            if (!attrs) continue;
            auto u = jstr(*attrs, "url");
            if (!u) continue;
            auto ok = url_or_none(*u);
            if (!ok) continue;
            std::string full = *ok;
            if (full.rfind("//", 0) == 0) full = "http:" + full;
            Value th = Value::object({{"url", Value(full)}});
            if (auto w = jint_opt(jget(*attrs, "width"))) th.set("width", Value(static_cast<double>(*w)));
            if (auto h = jint_opt(jget(*attrs, "height"))) th.set("height", Value(static_cast<double>(*h)));
            thumbnails.as_array().push_back(th);
        }
    }
    Value subtitles = Value::object({});
    if (const Value* node = get_media_node("subTitle")) {
        std::vector<Value> nodes;
        if (node->is_array()) nodes = node->as_array();
        else nodes = {*node};
        for (const Value& n : nodes) {
            const Value* attrs = jget(n, "@attributes");
            if (!attrs) continue;
            auto href = jstr(*attrs, "href");
            if (!href) continue;
            auto ok = url_or_none(*href);
            if (!ok) continue;
            std::string lang = jstr(*attrs, "lang").value_or("en");
            std::string ext;
            if (auto t = jstr(*attrs, "type")) {
                if (auto e = mimetype2ext(*t)) ext = *e;
            }
            if (ext.empty()) {
                if (auto e = determine_ext(*ok)) ext = *e;
            }
            Value sub = Value::object({{"url", Value(*ok)}});
            if (!ext.empty()) sub.set("ext", Value(ext));
            Value* arr = subtitles.find(lang);
            if (!arr) {
                subtitles.set(lang, Value::array({sub}));
            } else {
                arr->as_array().push_back(sub);
            }
        }
    }
    Value formats = Value::array({});
    const Value* media_content = get_media_node("content");
    std::vector<Value> content_nodes;
    if (media_content) {
        if (media_content->is_array()) content_nodes = media_content->as_array();
        else content_nodes = {*media_content};
    }
    for (const Value& media_data : content_nodes) {
        const Value* attrs = jget(media_data, "@attributes");
        if (!attrs) continue;
        auto murl = media_url(media_data);
        if (!murl) continue;
        std::string ext;
        if (auto t = jstr(*attrs, "type")) {
            if (auto e = mimetype2ext(*t)) ext = *e;
        }
        if (ext.empty()) {
            if (auto e = determine_ext(*murl)) ext = *e;
        }
        if (ext == "f4m") {
            ManifestOpts o;
            o.f4m_id = std::string("hds");
            o.fatal = false;
            auto fs = ctx.f4m_formats(*murl + "?hdcore=3.4.0&plugin=aasp-3.4.0.132.124", video_id, o);
            for (auto& f : fs) formats.as_array().push_back(f);
        } else if (ext == "m3u8") {
            M3u8Opts o;
            o.ext = std::string("mp4");
            o.m3u8_id = std::string("hls");
            o.fatal = false;
            auto p = ctx.m3u8_formats_and_subtitles(*murl, video_id, o);
            for (auto& f : p.first) formats.as_array().push_back(f);
            subtitles = merge_subtitles({subtitles, p.second});
        } else {
            Value fmt = Value::object({{"url", Value(*murl)}});
            std::string label;
            if (const Value* mc = jget(media_data, "media-category")) {
                if (const Value* a = jget(*mc, "@attributes")) label = jstr(*a, "label").value_or("");
            }
            // Python always sets format_id (None when there is no label).
            fmt.set("format_id", label.empty() ? Value() : Value(label));
            if (auto t = jint_opt(jget(*attrs, "bitrate"))) fmt.set("tbr", Value(static_cast<double>(*t)));
            if (auto s = jint_opt(jget(*attrs, "fileSize"))) fmt.set("filesize", Value(static_cast<double>(*s)));
            if (!ext.empty()) fmt.set("ext", Value(ext));
            formats.as_array().push_back(fmt);
        }
    }
    std::optional<long long> timestamp;
    if (auto pd = jstr(*item, "pubDate")) timestamp = unified_timestamp(*pd);
    if (!timestamp) {
        if (auto d = jstr(*item, "dc-date")) {
            if (auto t = parse_iso8601(*d)) timestamp = *t;
        }
    }
    std::optional<long long> duration;
    if (!content_nodes.empty()) {
        const Value* attrs = jget(content_nodes[0], "@attributes");
        if (attrs) duration = jint_opt(jget(*attrs, "duration"));
    }
    Value info = Value::object({
        {"id", Value(video_id)},
        {"title", str_or_null(jstr(*item, "title"))},
        {"description", str_or_null(jstr(*item, "description"))},
        {"thumbnails", thumbnails},
        {"timestamp", ll_or_null(timestamp)},
        {"duration", ll_or_null(duration)},
        {"subtitles", subtitles},
        {"formats", formats},
    });
    return info;
}

// ---- allstar.py: AllstarIE / AllstarProfileIE ----
// GraphQL API at a1.allstar.gg; profile lookup at api.allstar.gg.
// Python picks a random API host for nothing here (no host selection);
// the GraphQL endpoint is fixed.

const char* kAllstarFields =
    " _id clipImageSource clipImageThumb clipLink clipTitle createdDate shareId "
    "user { _id } username views";
const char* kAllstarExtraFields = " clipLength clipSizeBytes";

std::string allstar_query(const std::string& kind) {
    if (kind == "clip") {
        return std::string("query ($id: String!) { video: getClip(clipIdentifier: $id) {") +
               kAllstarFields + kAllstarExtraFields + " } }";
    }
    if (kind == "montage") {
        return std::string("query ($id: String!) { video: getMontage(clipIdentifier: $id) {") +
               kAllstarFields + " } }";
    }
    if (kind == "Clips") {
        return std::string("query ($page: Int!, $user: String!, $game: Int) { videos: clips(search: createdDate, page: $page, user: $user, mobile: false, game: $game) { data {") +
               kAllstarFields + kAllstarExtraFields + " } } }";
    }
    if (kind == "Montages") {
        return std::string("query ($page: Int!, $user: String!) { videos: montages(search: createdDate, page: $page, user: $user) { data {") +
               kAllstarFields + " } } }";
    }
    // 'Mobile Clips'
    return std::string("query ($page: Int!, $user: String!) { videos: clips(search: createdDate, page: $page, user: $user, mobile: true) { data {") +
           kAllstarFields + kAllstarExtraFields + " } } }";
}

Value allstar_parse_video_data(const Value& video_data) {
    auto media_url_or_none = [](const std::string& path) -> std::optional<std::string> {
        auto u = urljoin("https://media.allstar.gg/", path);
        if (!u) return std::nullopt;
        return url_or_none(*u);
    };
    Value info = Value::object({});
    if (auto v = jstr(video_data, "_id")) info.set("id", Value(*v));
    if (auto v = jstr(video_data, "shareId")) info.set("display_id", Value(*v));
    if (auto v = jstr(video_data, "clipTitle")) info.set("title", Value(*v));
    if (auto u = jstr(video_data, "clipLink")) {
        if (auto full = media_url_or_none(*u)) info.set("url", Value(*full));
    }
    Value thumbs = Value::array({});
    for (const char* key : {"clipImageThumb", "clipImageSource"}) {
        if (auto u = jstr(video_data, key)) {
            if (auto full = media_url_or_none(*u))
                thumbs.as_array().push_back(Value::object({{"url", Value(*full)}}));
        }
    }
    if (!thumbs.as_array().empty()) info.set("thumbnails", thumbs);
    if (auto d = jint_opt(jget(video_data, "clipLength"))) info.set("duration", Value(static_cast<double>(*d)));
    if (auto s = jint_opt(jget(video_data, "clipSizeBytes"))) info.set("filesize", Value(static_cast<double>(*s)));
    if (auto ts = jint_opt(jget(video_data, "createdDate")))
        info.set("timestamp", Value(static_cast<double>(*ts / 1000)));
    if (auto v = jstr(video_data, "username")) info.set("uploader", Value(*v));
    if (const Value* user = jget(video_data, "user")) {
        if (auto v = jstr(*user, "_id")) info.set("uploader_id", Value(*v));
    }
    if (auto v = jint_opt(jget(video_data, "views"))) info.set("view_count", Value(static_cast<double>(*v)));
    auto id = jstr(info, "id");
    auto url = jstr(info, "url");
    if (id && url) {
        std::string basename = (url->find("/clips/") != std::string::npos) ? "clip" : "montage";
        info.set("webpage_url", Value("https://allstar.gg/" + basename + "?" + basename + "=" + *id));
    }
    info.set("extractor_key", Value("Allstar"));
    info.set("extractor", Value("Allstar"));
    std::string uploader_url = "https://allstar.gg/u/";
    if (auto uid = jstr(info, "uploader_id")) uploader_url += *uid;
    info.set("uploader_url", Value(uploader_url));
    return info;
}

Value allstar_call_api(ExtractContext& ctx, const std::string& query, const Value& variables,
                       const std::vector<std::string>& path, const std::string& video_id,
                       const std::optional<std::string>& note = std::nullopt) {
    Value body = Value::object({{"variables", variables}, {"query", Value(query)}});
    auto result = download_json(ctx.fetch, "https://a1.allstar.gg/graphql", video_id,
                                note.value_or("Downloading JSON metadata"), true, body.dump(),
                                {{"content-type", "application/json"}});
    if (!result) throw ExtractorError("Unable to download JSON metadata");
    const Value* errors = jget(*result, "errors");
    if (errors && errors->is_array() && !errors->as_array().empty()) {
        std::vector<std::string> msgs;
        for (const Value& e : errors->as_array()) {
            if (auto m = jstr(e, "message")) msgs.push_back(*m);
        }
        throw ExtractorError(join_nonempty_str(msgs, "; "));
    }
    const Value* cur = &*result;
    for (const auto& key : path) {
        if (!cur) break;
        cur = jget(*cur, key);
    }
    return cur ? *cur : Value();
}

IE_CLASS(AllstarIE, "Allstar",
         // Python uses (?P=type) backreference; PyRegex has none, so the
         // query key is matched plainly (the path group still gives type).
         R"(https?://(?:www\.)?allstar\.gg/(?P<type>(?:clip|montage))\?(?:clip|montage)=(?P<id>[^/?#&]+))")
    auto [groups, pos] = match_valid_url(url);
    std::string type = groups.count("type") ? groups.at("type") : "";
    std::string video_id = groups.count("id") ? groups.at("id") : "";
    Value vars = Value::object({{"id", Value(video_id)}});
    Value data = allstar_call_api(ctx, allstar_query(type), vars, {"data", "video"}, video_id);
    return allstar_parse_video_data(data);
IE_END

IE_CLASS(AllstarProfileIE, "AllstarProfile",
         R"(https?://(?:www\.)?allstar\.gg/(?:profile\?user=|u/)(?P<id>[^/?#&]+))")
    std::string display_id = match_id(url).value_or("");
    auto profile = ctx.json("https://api.allstar.gg/v1/users/profile/" + display_id, display_id);
    if (!profile) throw ExtractorError("Unable to download profile JSON");
    std::string user_id;
    if (const Value* data = jget(*profile, "data")) {
        if (auto v = jstr(*data, "_id")) user_id = *v;
    }
    if (user_id.empty()) throw ExtractorError("Unable to extract the user id");
    std::string username;
    if (const Value* data = jget(*profile, "data")) {
        if (const Value* p = jget(*data, "profile")) username = jstr(*p, "username").value_or("");
    }
    auto qs = parse_qs(url);
    std::optional<long long> game;
    if (const auto* g = qs.get("game"); g && !g->empty())
        game = int_or_none(Value((*g)[0]));
    std::string query_id = "Clips";
    if (const auto* v = qs.get("view"); v && !v->empty()) query_id = (*v)[0];
    if (query_id != "Clips" && query_id != "Montages" && query_id != "Mobile Clips")
        throw ExtractorError("Unsupported playlist URL type '" + query_id + "'");
    std::string query = allstar_query(query_id);
    // Python uses OnDemandPagedList (lazy, page size 10); the C++ port
    // fetches pages eagerly until an empty page.
    Value entries = Value::array({});
    for (int page = 1; page <= 100; ++page) {
        Value vars = Value::object({
            {"user", Value(user_id)},
            {"page", Value(page)},
            {"game", game ? Value(static_cast<double>(*game)) : Value()},
        });
        Value data = allstar_call_api(ctx, query, vars, {"data", "videos", "data"}, display_id,
                                      "Downloading page " + std::to_string(page));
        if (!data.is_array() || data.as_array().empty()) break;
        for (const Value& v : data.as_array()) entries.as_array().push_back(allstar_parse_video_data(v));
        if (static_cast<int>(data.as_array().size()) < 10) break;
    }
    std::string view_key = query_id;
    std::transform(view_key.begin(), view_key.end(), view_key.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    std::string view_first = view_key.substr(0, view_key.find(' '));
    std::string playlist_id = user_id + "-" + view_first;
    if (game) playlist_id += "-" + std::to_string(*game);
    std::string playlist_title = join_nonempty_str(
        {username.empty() ? display_id : username, query_id,
         game ? std::to_string(*game) : ""},
        " - ");
    return playlist_result(entries, playlist_id, playlist_title);
IE_END

// ---- bleacherreport.py: BleacherReportIE / BleacherReportCMSIE ----
// Both are _WORKING=False in Python; the port implements them as-is.
// (Explicit classes: working() cannot be declared inside IE_CLASS.)

class BleacherReportIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "BleacherReport"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?bleacherreport\.com/articles/(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
    std::string article_id = match_id(url).value_or("");
    auto data = ctx.json("http://api.bleacherreport.com/api/v1/articles/" + article_id, article_id);
    if (!data) throw ExtractorError("Unable to download article JSON");
    const Value* article = jget(*data, "article");
    if (!article) throw ExtractorError("Unable to extract article");
    Value info = Value::object({
        {"_type", Value("url_transparent")},
        {"id", Value(article_id)},
        {"title", str_or_null(jstr(*article, "title"))},
    });
    if (const Value* author = jget(*article, "author")) {
        if (auto v = jstr(*author, "name")) info.set("uploader", Value(*v));
    }
    if (const Value* aid = jget(*article, "authorId"))
        if (auto s = str_or_none(*aid)) info.set("uploader_id", Value(*s));
    if (auto d = jstr(*article, "createdAt")) {
        if (auto t = parse_iso8601(*d)) info.set("timestamp", Value(static_cast<double>(*t)));
    }
    if (const Value* photo = jget(*article, "primaryPhoto")) {
        Value thumbs = Value::array({});
        Value th = Value::object({});
        if (auto u = jstr(*photo, "url")) th.set("url", Value(*u));
        if (auto w = jint_opt(jget(*photo, "width"))) th.set("width", Value(static_cast<double>(*w)));
        if (auto h = jint_opt(jget(*photo, "height"))) th.set("height", Value(static_cast<double>(*h)));
        thumbs.as_array().push_back(th);
        info.set("thumbnails", thumbs);
    }
    if (auto v = jint_opt(jget(*article, "commentsCount"))) info.set("comment_count", Value(static_cast<double>(*v)));
    if (auto v = jint_opt(jget(*article, "hitCount"))) info.set("view_count", Value(static_cast<double>(*v)));
    const Value* video = jget(*article, "video");
    if (!video || !video->is_object()) throw ExtractorError("no video in the article", true);
    std::string video_type = jstr(*video, "type").value_or("");
    std::string vid = jstr(*video, "id").value_or("");
    if (video_type == "cms.bleacherreport.com" || video_type == "vid.bleacherreport.com") {
        info.set("url", Value("http://bleacherreport.com/video_embed?id=" + vid));
    } else if (video_type == "youtube.com") {
        info.set("url", Value(vid));
    } else if (video_type == "vine.co") {
        info.set("url", Value("https://vine.co/v/" + vid));
    } else {
        info.set("url", Value(video_type + vid));
    }
    return info;
    }
};

class BleacherReportCMSIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "BleacherReportCMS"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?bleacherreport\.com/video_embed\?id=(?P<id>[0-9a-f-]{36}|\d{5}))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
    std::string video_id = match_id(url).value_or("");
    Value info = amp_extract_feed_info(ctx, "http://vid.bleacherreport.com/videos/" + video_id + ".akamai");
    info.set("id", Value(video_id));
    return info;
    }
};

// ---- antenna.py: AntennaGrWatchIE / Ant1NewsGrArticleIE / Ant1NewsGrEmbedIE ----

// Python: scale_thumbnails_to_max_format_width(formats, thumbs, r'(?<=/imgHandler/)\d+').
// It takes the lexicographic max of the (width, height) tuples of all formats
// and writes both width and height into each thumbnail (std::regex has no
// lookbehind, so match /imgHandler/<n> and replace <n>).
Value antenna_scaled_thumbnails(const Value& formats, const std::string& thumb_url) {
    double max_width = 0;
    double max_height = 0;
    if (formats.is_array()) {
        for (const Value& f : formats.as_array()) {
            double w = 0, h = 0;
            if (const Value* pw = jget(f, "width")) {
                if (pw->is_number()) w = pw->as_number();
            }
            if (const Value* ph = jget(f, "height")) {
                if (ph->is_number()) h = ph->as_number();
            }
            if (w > max_width || (w == max_width && h > max_height)) {
                max_width = w;
                max_height = h;
            }
        }
    }
    std::string url = thumb_url;
    Value thumb = Value::object({{"url", Value(url)}});
    if (max_width > 0) {
        try {
            std::regex re(R"(/imgHandler/(\d+))");
            std::smatch m;
            if (std::regex_search(url, m, re)) {
                url.replace(m.position(1), m.length(1), std::to_string(static_cast<long long>(max_width)));
            }
        } catch (const std::regex_error&) {
        }
        thumb.set("url", Value(url));
        thumb.set("width", Value(max_width));
        thumb.set("height", Value(max_height));
    }
    return Value::array({thumb});
}

Value antenna_api_data(ExtractContext& ctx, const std::string& video_id, const std::string& netloc,
                       const std::string& api_path, const std::optional<std::string>& cid = std::nullopt) {
    std::string api_url = "https://" + netloc + api_path;
    auto info = ctx.json(api_url, video_id, true, std::nullopt,
                         {{"cid", cid.value_or(video_id)}});
    if (!info) throw ExtractorError("Unable to download API JSON");
    auto src = jstr(*info, "url");
    if (!src) throw ExtractorError("No source found for " + video_id);
    auto ext = determine_ext(*src);
    Value formats = Value::array({});
    Value subs = Value::object({});
    if (ext && *ext == "m3u8") {
        M3u8Opts o;
        o.ext = std::string("mp4");
        auto p = ctx.m3u8_formats_and_subtitles(*src, video_id, o);
        for (auto& f : p.first) formats.as_array().push_back(f);
        subs = p.second;
    } else {
        Value fmt = Value::object({{"url", Value(*src)}});
        if (ext) fmt.set("format_id", Value(*ext));
        formats.as_array().push_back(fmt);
    }
    Value thumbs = Value::array({});
    if (auto t = jstr(*info, "thumb")) thumbs = antenna_scaled_thumbnails(formats, *t);
    Value out = Value::object({
        {"id", Value(video_id)},
        {"title", str_or_null(jstr(*info, "title"))},
        {"thumbnails", thumbs},
        {"formats", formats},
        {"subtitles", subs},
    });
    return out;
}

IE_CLASS(AntennaGrWatchIE, "AntennaGrWatch",
         R"(https?://(?P<netloc>(?:www\.)?(?:antenna|ant1news)\.gr)/watch/(?P<id>\d+)/)")
    auto [groups, pos] = match_valid_url(url);
    std::string video_id = groups.count("id") ? groups.at("id") : "";
    std::string netloc = groups.count("netloc") ? groups.at("netloc") : "";
    auto webpage = ctx.webpage(url, video_id);
    Value info = antenna_api_data(ctx, video_id, netloc, "/templates/data/player");
    if (webpage) {
        auto desc = og_search_description(*webpage, nonfatal_opts(ctx));
        info.set("description", desc ? Value(*desc) : Value());
    }
    info.set("_old_archive_ids", Value::array({Value("ant1newsgrwatch " + video_id)}));
    return info;
IE_END

IE_CLASS(Ant1NewsGrEmbedIE, "Ant1NewsGrEmbed",
         R"((?:https?:)?//(?:[a-zA-Z0-9\-]+\.)?(?:antenna|ant1news)\.gr/templates/pages/player\?([^#]+&)?cid=(?P<id>[^#&]+))")
    std::string video_id = match_id(url).value_or("");
    // Python resolves the canonical player URL with a HEAD request and
    // reads netloc + cid from it; the C++ fetcher has no HEAD, so the
    // given URL itself is used (fixtures already point at it).
    std::string host;
    {
        auto u = url_or_none(url);
        if (u) {
            size_t s = u->find("://");
            size_t start = (s == std::string::npos) ? 0 : s + 3;
            size_t end = u->find_first_of("/?#", start);
            host = u->substr(start, end == std::string::npos ? std::string::npos : end - start);
        }
    }
    auto qs = parse_qs(url);
    std::string cid = video_id;
    if (const auto* c = qs.get("cid"); c && !c->empty()) cid = (*c)[0];
    return antenna_api_data(ctx, video_id, host, "/templates/data/jsonPlayer", cid);
IE_END

IE_CLASS(Ant1NewsGrArticleIE, "Ant1NewsGrArticle",
         R"(https?://(?:www\.)?ant1news\.gr/[^/]+/article/(?P<id>\d+)/)")
    std::string video_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value ld = search_json_ld_typed(*webpage, video_id, "NewsArticle");
    // Python: Ant1NewsGrEmbedIE._extract_embed_urls(url, webpage) — the
    // iframe srcs matching the player URL. (std::regex has no lookahead,
    // so the quote is matched with a plain [^"']+ run.)
    std::vector<std::string> embed_urls;
    try {
        std::regex re(R"(<iframe[^>]+?src=(["'])((?:https?:)?//(?:[a-zA-Z0-9\-]+\.)?(?:antenna|ant1news)\.gr/templates/pages/player\?[^"']+)\1)");
        auto begin = std::sregex_iterator(webpage->begin(), webpage->end(), re);
        for (auto it = begin; it != std::sregex_iterator(); ++it) {
            // Python _extract_embed_urls unescapes HTML entities in the URL.
            embed_urls.push_back(unescape_html((*it)[2].str()));
        }
    } catch (const std::regex_error&) {
    }
    if (embed_urls.empty()) throw ExtractorError("no videos found for " + video_id, true);
    Value kwargs = Value::object({{"url_transparent", Value(true)}});
    if (const Value* ts = jget(ld, "timestamp")) kwargs.set("timestamp", *ts);
    return playlist_from_matches(embed_urls, video_id, jstr(ld, "title"), "Ant1NewsGrEmbed", kwargs);
IE_END

// ---- bfmtv.py: BFMTVIE / BFMTVLiveIE / BFMTVArticleIE ----
// All three return url_result to BrightcoveNew (not ported as a class;
// the result just records the ie key, like other groups do).

Value bfmtv_extract_video(ExtractContext& ctx, const std::string& video_block, bool fatal = true) {
    Value attrs = extract_attributes(video_block);
    auto video_id = jstr(attrs, "data-video-id");
    if (!video_id) {
        if (!fatal) {
            if (ctx.warn) ctx.warn("Unable to extract Brightcove video id");
            return Value();
        }
        throw ExtractorError("Unable to extract Brightcove video id");
    }
    std::string account_id = jstr(attrs, "data-account-id").value_or("876450612001");
    std::string player_id = jstr(attrs, "playerid").value_or("default");
    std::string bc_url = "http://players.brightcove.net/" + account_id + "/" + player_id +
                         "_default/index.html?videoId=" + *video_id;
    return url_result(bc_url, "BrightcoveNew", *video_id);
}

std::string bfmtv_video_block(ExtractContext& ctx, const std::string& webpage) {
    SearchOpts o;
    o.fatal = true;
    o.dotall = true;
    o.warn = ctx.warn;
    auto v = ctx.search({R"((<div[^>]+data-video-id=[^>]+>.*?</div>))"}, webpage, "video block", o);
    if (!v || !v->is_string()) throw RegexNotFoundError("Unable to extract video block");
    return v->as_string();
}

IE_CLASS(BFMTVIE, "BFMTV",
         R"(https?://(?:www\.|rmc\.)?bfmtv\.com/(?:[^/]+/)*[^/?&#]+_V[A-Z]-(?P<id>\d{12})\.html)")
    std::string bfmtv_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, bfmtv_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    return bfmtv_extract_video(ctx, bfmtv_video_block(ctx, *webpage));
IE_END

IE_CLASS(BFMTVLiveIE, "BFMTVLive",
         R"(https?://(?:www\.|rmc\.)?bfmtv\.com/(?P<id>(?:[^/]+/)?en-direct))")
    std::string bfmtv_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, bfmtv_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    return bfmtv_extract_video(ctx, bfmtv_video_block(ctx, *webpage));
IE_END

IE_CLASS(BFMTVArticleIE, "BFMTVArticle",
         R"(https?://(?:www\.|rmc\.)?bfmtv\.com/(?:[^/]+/)*[^/?&#]+_A[A-Z]-(?P<id>\d{12})\.html)")
    std::string bfmtv_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, bfmtv_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value entries = Value::array({});
    try {
        std::regex re(R"((<div[^>]+data-video-id=[^>]+>.*?</div>))");
        std::string text = *webpage;
        auto begin = std::sregex_iterator(text.begin(), text.end(), re);
        for (auto it = begin; it != std::sregex_iterator(); ++it) {
            Value v = bfmtv_extract_video(ctx, (*it)[1].str(), false);
            if (!v.is_null() && v.is_object()) entries.as_array().push_back(v);
        }
    } catch (const std::regex_error&) {
    }
    std::optional<std::string> title = og_title(ctx, *webpage);
    std::optional<std::string> desc = html_search_meta({"og:description", "description"}, *webpage, std::nullopt, nonfatal_opts(ctx));
    return playlist_result(entries, bfmtv_id, title, desc);
IE_END

// ---- blerp.py: BlerpIE ----
// GraphQL POST to api.blerp.com. Python sends the full fragment query;
// the C++ port sends a minimal query for exactly the fields it reads
// (same response shape for those fields).

const char* kBlerpQuery =
    "query webBitePageGetBite($_id: MongoID!) { web { biteById(_id: $_id) { "
    "_id title userKeywords ownerObject { _id username } "
    "audio { mp3 { url } } } } }";

IE_CLASS(BlerpIE, "Blerp",
         R"(https?://(?:www\.)?blerp\.com/soundbites/(?P<id>[0-9a-zA-Z]+))")
    std::string audio_id = match_id(url).value_or("");
    Value body = Value::object({
        {"operationName", Value("webBitePageGetBite")},
        {"query", Value(std::string(kBlerpQuery))},
        {"variables", Value::object({{"_id", Value(audio_id)}})},
    });
    auto result = download_json(ctx.fetch, "https://api.blerp.com/graphql", audio_id,
                                "Unable to download JSON metadata", true, body.dump(),
                                {{"Content-Type", "application/json"}});
    if (!result) throw ExtractorError("Unable to download JSON metadata");
    const Value* bite = nullptr;
    if (const Value* data = jget(*result, "data"))
        if (const Value* web = jget(*data, "web")) bite = jget(*web, "biteById");
    if (!bite) throw ExtractorError("Unable to extract bite data");
    Value info = Value::object({
        {"id", str_or_null(jstr(*bite, "_id"))},
        {"title", str_or_null(jstr(*bite, "title"))},
        {"ext", Value("mp3")},
    });
    std::optional<std::string> audio_url;
    if (const Value* audio = jget(*bite, "audio"))
        if (const Value* mp3 = jget(*audio, "mp3")) audio_url = jstr(*mp3, "url");
    if (audio_url) info.set("url", Value(*audio_url));
    if (const Value* owner = jget(*bite, "ownerObject")) {
        if (auto v = jstr(*owner, "username")) {
            auto s = strip_or_none(Value(*v));
            if (s) info.set("uploader", Value(*s));
        }
        if (auto v = jstr(*owner, "_id")) {
            auto s = strip_or_none(Value(*v));
            if (s) info.set("uploader_id", Value(*s));
        }
    }
    Value tags = Value::array({});
    if (const Value* kw = jget(*bite, "userKeywords")) {
        if (kw->is_array()) {
            for (const Value& k : kw->as_array()) {
                auto s = strip_or_none(k);
                if (s && !s->empty()) tags.as_array().push_back(Value(*s));
            }
        }
    }
    info.set("tags", tags.as_array().empty() ? Value() : tags);
    return info;
IE_END

// ---- boxcast.py: BoxCastVideoIE ----

IE_CLASS(BoxCastVideoIE, "BoxCastVideo",
         R"(https?://boxcast\.tv/(?:view-embed/|channel/\w+\?(?:[^#]+&)?b=|video-portal/(?:\w+/){2})(?P<id>[\w-]+))")
    std::string display_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value preload = search_json(R"(var\s*BOXCAST_PRELOAD\s*=)", *webpage, "broadcast data",
                                display_id, "", R"({(?s:.+)})", false,
                                Value::object({}),
                                [](const std::string& s) { return js_to_json(s); }, ctx.warn);
    const Value* broadcast = nullptr;
    const Value* view = nullptr;
    Value broadcast_owned;
    Value view_owned;
    if (const Value* b = jget(preload, "broadcast")) broadcast = jget(*b, "data");
    if (const Value* v = jget(preload, "view")) view = jget(*v, "data");
    if (!broadcast) {
        auto bj = ctx.json("https://api.boxcast.com/broadcasts/" + display_id, display_id);
        if (!bj) throw ExtractorError("Unable to download broadcast JSON");
        broadcast_owned = *bj;
        broadcast = &broadcast_owned;
    }
    if (!view) {
        auto vj = ctx.json("https://api.boxcast.com/broadcasts/" + display_id + "/view", display_id,
                           false);
        if (vj) {
            view_owned = *vj;
            view = &view_owned;
        }
    }
    Value formats = Value::array({});
    Value subtitles = Value::object({});
    if (view) {
        if (auto status = jstr(*view, "status"); status && *status == "recorded") {
            if (auto playlist = jstr(*view, "playlist")) {
                M3u8Opts o;
                auto p = ctx.m3u8_formats_and_subtitles(*playlist, display_id, o);
                for (auto& f : p.first) formats.as_array().push_back(f);
                subtitles = p.second;
            }
        }
    }
    Value info = Value::object({{"formats", formats}, {"subtitles", subtitles}});
    std::string bid;
    if (const Value* idv = jget(*broadcast, "id")) {
        if (auto s = str_or_none(*idv)) bid = *s;
    }
    info.set("id", Value(bid));
    std::string title = jstr(*broadcast, "name").value_or("");
    if (title.empty()) {
        auto t = html_search_meta({"og:title", "twitter:title"}, *webpage, std::nullopt, nonfatal_opts(ctx));
        if (t) title = *t;
    }
    info.set("title", Value(title));
    std::string desc = jstr(*broadcast, "description").value_or("");
    if (desc.empty()) {
        auto d = html_search_meta({"og:description", "twitter:description"}, *webpage, std::nullopt, nonfatal_opts(ctx));
        if (d) desc = *d;
    }
    info.set("description", desc.empty() ? Value() : Value(desc));
    std::string thumb = jstr(*broadcast, "preview").value_or("");
    if (thumb.empty()) {
        auto t = html_search_meta({"og:image", "twitter:image"}, *webpage, std::nullopt, nonfatal_opts(ctx));
        if (t) thumb = *t;
    }
    info.set("thumbnail", thumb.empty() ? Value() : Value(thumb));
    if (auto s = jstr(*broadcast, "streamed_at")) {
        if (auto ts = unified_timestamp(*s)) info.set("release_timestamp", Value(static_cast<double>(*ts)));
    }
    if (auto v = jstr(*broadcast, "account_name")) info.set("uploader", Value(*v));
    if (auto v = jstr(*broadcast, "account_id")) info.set("uploader_id", Value(*v));
    return info;
IE_END

// ---- bpb.py: BpbIE ----
// Bundeszentrale fuer politische Bildung. The title/series come from the
// opening-header__title element, the description from opening-intro and
// bpb-accordion-item/text-content, formats from the bpb-player Vue
// attributes (:sources JSON).

Value bpb_parse_vue_attributes(ExtractContext& ctx, const std::string& name,
                               const std::string& webpage, const std::string& video_id) {
    // NB: not a raw string: the pattern ends in ">)", and a raw-string
    // terminator )" would swallow that closing paren (that was the bug).
    std::string pat = "(<" + name + "(?:\"[^\"]*?\"|[^>])*>)";
    auto el = rx_opt(ctx, {pat}, webpage, name);
    if (!el) throw RegexNotFoundError("Unable to extract " + name);
    Value attrs = extract_attributes(*el);
    Value out = Value::object({});
    if (attrs.is_object()) {
        for (const auto& [k, v] : attrs.as_object()) {
            if (!k.empty() && k[0] == ':' && v.is_string()) {
                auto parsed = parse_json_ie(v.as_string(), video_id,
                                            [](const std::string& s) { return js_to_json(s); }, false);
                out.set(k, parsed ? *parsed : Value());
            } else {
                out.set(k, v);
            }
        }
    }
    return out;
}

Value bpb_process_source(const std::string& source_url, const std::string& source_type,
                         const std::string& label) {
    auto u = url_or_none(source_url);
    if (!u) return Value();
    std::string ext;
    if (auto e = mimetype2ext(source_type)) ext = *e;
    std::optional<std::string> note;
    try {
        std::regex re(R"([_-]([a-z]+)\.[\da-z]+(?:$|\?))");
        std::smatch m;
        if (std::regex_search(*u, m, re)) note = m[1].str();
    } catch (const std::regex_error&) {
    }
    Value fmt = Value::object({{"url", Value(*u)}});
    if (!ext.empty()) fmt.set("ext", Value(ext));
    fmt.set("vcodec", source_type.rfind("video", 0) == 0 ? Value() : Value("none"));
    fmt.set("quality", Value(note && *note == "high" ? 10.0 : 0.0));
    if (note) fmt.set("format_note", Value(*note));
    fmt.set("format_id", Value(join_nonempty_str({ext, note.value_or("")}, "-")));
    auto res = parse_resolution(label);
    if (auto it = res.find("width"); it != res.end()) fmt.set("width", Value(static_cast<double>(it->second)));
    if (auto it = res.find("height"); it != res.end()) fmt.set("height", Value(static_cast<double>(it->second)));
    return fmt;
}

IE_CLASS(BpbIE, "Bpb",
         R"(https?://(?:www\.|m\.)?bpb\.de/(?:[^/?#]+/)*(?P<id>\d+)(?:[/?#]|$))")
    std::string video_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::optional<std::string> title;
    std::optional<std::string> series;
    if (auto el = get_element_by_class("opening-header__title", *webpage)) {
        try {
            std::regex re(R"(([^<]*)<[^>]+>([^<]*))");
            std::smatch m;
            if (std::regex_search(*el, m, re)) {
                title = trim(m[1].str());
                series = trim(m[2].str());
            }
        } catch (const std::regex_error&) {
        }
    }
    std::vector<std::string> desc_parts;
    if (auto el = get_element_by_class("opening-intro", *webpage)) {
        if (auto c = clean_html(*el)) desc_parts.push_back(*c);
    }
    if (auto el = get_element_by_class("text-content", *webpage)) {
        if (auto c = clean_html(*el)) desc_parts.push_back(*c);
    }
    std::string description = join_nonempty_str(desc_parts, "\n\n");
    std::optional<std::string> author = html_search_meta({"author"}, *webpage, std::nullopt, nonfatal_opts(ctx));
    std::optional<std::string> publisher = html_search_meta({"publisher"}, *webpage, std::nullopt, nonfatal_opts(ctx));
    std::optional<std::string> date_meta = html_search_meta({"date"}, *webpage, std::nullopt, nonfatal_opts(ctx));
    Value tags = Value::array({});
    for (const Value& e : yield_json_ld(*webpage, video_id)) {
        if (const Value* kw = jget(e, "keywords")) {
            if (kw->is_string()) {
                std::string s = kw->as_string();
                size_t pos = 0;
                while (pos <= s.size()) {
                    size_t comma = s.find(',', pos);
                    std::string part = trim(s.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos));
                    if (!part.empty()) tags.as_array().push_back(Value(part));
                    if (comma == std::string::npos) break;
                    pos = comma + 1;
                }
            }
        }
    }
    Value player = bpb_parse_vue_attributes(ctx, "bpb-player", *webpage, video_id);
    Value formats = Value::array({});
    if (const Value* sources = jget(player, ":sources")) {
        if (sources->is_array()) {
            for (const Value& src : sources->as_array()) {
                auto surl = jstr(src, "src");
                if (!surl) continue;
                Value f = bpb_process_source(*surl, jstr(src, "type").value_or(""), jstr(src, "label").value_or(""));
                if (!f.is_null()) formats.as_array().push_back(f);
            }
        }
    }
    std::optional<std::string> thumbnail;
    if (auto poster = jstr(player, "poster")) {
        auto u = urljoin(url, *poster);
        if (u) thumbnail = *u;
    }
    Value info = Value::object({
        {"id", Value(video_id)},
        {"title", title ? Value(*title) : Value()},
        {"series", series ? Value(*series) : Value()},
        {"description", description.empty() ? Value() : Value(description)},
        {"uploader", publisher ? Value(*publisher) : Value()},
        {"tags", tags},
        {"formats", formats},
        {"thumbnail", thumbnail ? Value(*thumbnail) : Value()},
    });
    // Python: creators = traverse_obj(html_search_meta('author'), all) —
    // a one-element list with the author meta, or [] when absent.
    Value creators = Value::array({});
    if (author) creators.as_array().push_back(Value(*author));
    info.set("creators", creators);
    if (date_meta) {
        if (auto d = unified_strdate(*date_meta)) info.set("release_date", Value(*d));
    }
    return info;
IE_END

// ---- acast.py: ACastIE / ACastChannelIE ----

Value acast_extract_episode(const Value& episode, const Value& show_info) {
    Value info = Value::object({});
    if (auto v = jstr(episode, "id")) info.set("id", Value(*v));
    if (auto v = jstr(episode, "episodeUrl")) info.set("display_id", Value(*v));
    if (auto u = jstr(episode, "url")) info.set("url", Value(clean_podcast_url(*u)));
    std::string title = jstr(episode, "title").value_or("");
    info.set("title", Value(title));
    std::string desc_src = jstr(episode, "description").value_or("");
    if (desc_src.empty()) desc_src = jstr(episode, "summary").value_or("");
    auto desc = clean_html(desc_src);
    info.set("description", desc ? Value(*desc) : Value());
    if (auto v = jstr(episode, "image")) info.set("thumbnail", Value(*v));
    if (auto d = jstr(episode, "publishDate")) {
        if (auto t = parse_iso8601(*d)) info.set("timestamp", Value(static_cast<double>(*t)));
    }
    if (auto v = jint_opt(jget(episode, "duration"))) info.set("duration", Value(static_cast<double>(*v)));
    if (auto v = jint_opt(jget(episode, "contentLength"))) info.set("filesize", Value(static_cast<double>(*v)));
    if (auto v = jint_opt(jget(episode, "season"))) info.set("season_number", Value(static_cast<double>(*v)));
    info.set("episode", Value(title));
    if (auto v = jint_opt(jget(episode, "episode"))) info.set("episode_number", Value(static_cast<double>(*v)));
    if (show_info.is_object()) {
        for (const auto& [k, v] : show_info.as_object()) info.set(k, v);
    }
    return info;
}

Value acast_show_info(const Value& show) {
    Value out = Value::object({});
    if (auto v = jstr(show, "author")) out.set("creator", Value(*v));
    if (auto v = jstr(show, "title")) out.set("series", Value(*v));
    return out;
}

Value acast_call_api(ExtractContext& ctx, const std::string& path, const std::string& video_id,
                     const std::map<std::string, std::string>& query = {}) {
    auto v = ctx.json("https://feeder.acast.com/api/v1/shows/" + path, video_id, true, std::nullopt, query);
    if (!v) throw ExtractorError("Unable to download JSON metadata");
    return *v;
}

IE_CLASS(ACastIE, "ACast",
         R"(https?://(?:(?:(?:embed|www|shows)\.)?acast\.com/|play\.acast\.com/s/)(?P<channel>[^/?#]+)/(?:episodes/)?(?P<id>[^/#?"]+))")
    auto [groups, pos] = match_valid_url(url);
    std::string channel = groups.count("channel") ? groups.at("channel") : "";
    std::string display_id = groups.count("id") ? groups.at("id") : "";
    Value episode = acast_call_api(ctx, channel + "/episodes/" + display_id, display_id,
                                   {{"showInfo", "true"}});
    const Value* show = jget(episode, "show");
    return acast_extract_episode(episode, show ? acast_show_info(*show) : Value::object({}));
IE_END

IE_CLASS(ACastChannelIE, "ACastChannel",
         R"(https?://(?:(?:(?:www|shows)\.)?acast\.com/|play\.acast\.com/s/)(?P<id>[^/#?]+))")
    std::string show_slug = match_id(url).value_or("");
    Value show = acast_call_api(ctx, show_slug, show_slug);
    Value show_info = acast_show_info(show);
    Value entries = Value::array({});
    if (const Value* eps = jget(show, "episodes")) {
        if (eps->is_array()) {
            for (const Value& ep : eps->as_array()) entries.as_array().push_back(acast_extract_episode(ep, show_info));
        }
    }
    std::string sid = jstr(show, "id").value_or("");
    return playlist_result(entries, sid.empty() ? std::optional<std::string>(std::nullopt) : std::optional<std::string>(sid),
                           jstr(show, "title"), jstr(show, "description"));
IE_END

// ---- acfun.py: AcFunVideoIE / AcFunBangumiIE ----

Value acfun_extract_metadata(ExtractContext& ctx, const std::string& video_id, const Value& video_info) {
    Value formats = Value::array({});
    Value subtitles = Value::object({});
    std::string ks = jstr(video_info, "ksPlayJson").value_or("");
    auto playjson = parse_json_ie(ks, video_id);
    if (playjson) {
        const Value* reps = nullptr;
        if (const Value* aset = jget(*playjson, "adaptationSet")) {
            if (aset->is_array() && !aset->as_array().empty()) reps = jget(aset->as_array()[0], "representation");
        }
        if (reps && reps->is_array()) {
            for (const Value& video : reps->as_array()) {
                auto vurl = jstr(video, "url");
                if (!vurl) continue;
                M3u8Opts o;
                o.ext = std::string("mp4");
                o.fatal = false;
                auto p = ctx.m3u8_formats_and_subtitles(*vurl, video_id, o);
                subtitles = merge_subtitles({subtitles, p.second});
                for (Value& f : p.first) {
                    if (auto v = fnum_opt(jget(video, "frameRate"))) f.set("fps", Value(*v));
                    if (auto v = jint_opt(jget(video, "width"))) f.set("width", Value(static_cast<double>(*v)));
                    if (auto v = jint_opt(jget(video, "height"))) f.set("height", Value(static_cast<double>(*v)));
                    if (auto v = fnum_opt(jget(video, "avgBitrate"))) f.set("tbr", Value(*v));
                    if (auto codecs = jstr(video, "codecs")) {
                        auto pc = parse_codecs(*codecs);
                        if (pc.vcodec) f.set("vcodec", Value(*pc.vcodec));
                        if (pc.acodec) f.set("acodec", Value(*pc.acodec));
                    }
                    formats.as_array().push_back(f);
                }
            }
        }
    }
    Value out = Value::object({
        {"id", Value(video_id)},
        {"formats", formats},
        {"subtitles", subtitles},
    });
    if (auto d = fnum_opt(jget(video_info, "durationMillis"))) out.set("duration", Value(*d / 1000.0));
    if (auto t = jint_opt(jget(video_info, "uploadTime"))) out.set("timestamp", Value(static_cast<double>(*t / 1000)));
    out.set("http_headers", Value::object({{"Referer", Value("https://www.acfun.cn/")}}));
    return out;
}

IE_CLASS(AcFunVideoIE, "AcFunVideo",
         R"(https?://www\.acfun\.cn/v/ac(?P<id>[_\d]+))")
    std::string video_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value json_all = search_json(R"(window\.videoInfo\s*=)", *webpage, "videoInfo", video_id);
    std::string title = jstr(json_all, "title").value_or("");
    const Value* video_list = jget(json_all, "videoList");
    std::optional<long long> internal_id;
    if (const Value* cvi = jget(json_all, "currentVideoInfo")) internal_id = jint_opt(jget(*cvi, "id"));
    if (internal_id && video_list && video_list->is_array() && video_list->as_array().size() > 1) {
        for (size_t i = 0; i < video_list->as_array().size(); ++i) {
            const Value& v = video_list->as_array()[i];
            auto vid = jint_opt(jget(v, "id"));
            if (vid && *vid == *internal_id) {
                char buf[16];
                std::snprintf(buf, sizeof(buf), "P%02zu ", i + 1);
                title = title + " " + buf + jstr(v, "title").value_or("");
                break;
            }
        }
    }
    const Value* cvi = jget(json_all, "currentVideoInfo");
    Value info = cvi ? acfun_extract_metadata(ctx, video_id, *cvi)
                     : Value::object({{"id", Value(video_id)}});
    info.set("title", Value(title));
    if (auto v = jstr(json_all, "coverUrl")) info.set("thumbnail", Value(*v));
    if (auto v = jstr(json_all, "description")) info.set("description", Value(*v));
    if (const Value* user = jget(json_all, "user")) {
        if (auto v = jstr(*user, "name")) info.set("uploader", Value(*v));
        if (auto v = jstr(*user, "href")) info.set("uploader_id", Value(*v));
    }
    Value tags = Value::array({});
    if (const Value* tl = jget(json_all, "tagList")) {
        if (tl->is_array()) {
            for (const Value& t : tl->as_array()) {
                if (auto n = jstr(t, "name")) tags.as_array().push_back(Value(*n));
            }
        }
    }
    info.set("tags", tags);
    if (auto v = jint_opt(jget(json_all, "viewCount"))) info.set("view_count", Value(static_cast<double>(*v)));
    if (auto v = jint_opt(jget(json_all, "likeCountShow"))) info.set("like_count", Value(static_cast<double>(*v)));
    if (auto v = jint_opt(jget(json_all, "commentCountShow"))) info.set("comment_count", Value(static_cast<double>(*v)));
    return info;
IE_END

IE_CLASS(AcFunBangumiIE, "AcFunBangumi",
         R"(https?://www\.acfun\.cn/bangumi/(?P<id>aa[_\d]+))")
    std::string video_id = match_id(url).value_or("");
    auto qs = parse_qs(url);
    std::optional<std::string> ac_idx;
    if (const auto* a = qs.get("ac"); a && !a->empty()) ac_idx = a->back();
    if (ac_idx) video_id += "__" + *ac_idx;
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value data = search_json(R"(window\.bangumiData\s*=)", *webpage, "bangumiData", video_id);
    if (ac_idx) {
        const Value* hl = jget(data, "hlVideoInfo");
        if (!hl) throw ExtractorError("Unable to extract video info");
        Value info = acfun_extract_metadata(ctx, video_id, *hl);
        info.set("title", str_or_null(jstr(*hl, "title")));
        return info;
    }
    const Value* cvi = jget(data, "currentVideoInfo");
    if (!cvi) throw ExtractorError("Unable to extract video info");
    Value info = acfun_extract_metadata(ctx, video_id, *cvi);
    std::optional<long long> season_id = jint_opt(jget(data, "bangumiId"));
    std::optional<long long> season_number;
    if (season_id) {
        season_number = 1;
        if (const Value* rel = jget(data, "relatedBangumis")) {
            if (rel->is_array()) {
                for (size_t i = 0; i < rel->as_array().size(); ++i) {
                    auto rid = jint_opt(jget(rel->as_array()[i], "id"));
                    if (rid && *rid == *season_id) { season_number = static_cast<long long>(i + 1); break; }
                }
            }
        }
    }
    Value blist = search_json(R"(window\.bangumiList\s*=)", *webpage, "bangumiList", video_id,
                              "", R"({(?s:.+)})", false, Value::object({}), nullptr, ctx.warn);
    std::optional<long long> internal_id = jint_opt(jget(*cvi, "id"));
    std::optional<long long> episode_number;
    if (internal_id) {
        if (const Value* items = jget(blist, "items")) {
            if (items->is_array()) {
                for (size_t i = 0; i < items->as_array().size(); ++i) {
                    auto vid = jint_opt(jget(items->as_array()[i], "videoId"));
                    if (vid && *vid == *internal_id) { episode_number = static_cast<long long>(i + 1); break; }
                }
            }
        }
    }
    info.set("title", str_or_null(jstr(data, "showTitle")));
    if (auto v = jstr(data, "image")) info.set("thumbnail", Value(*v));
    if (auto v = jstr(data, "bangumiTitle")) info.set("season", Value(*v));
    if (season_id) info.set("season_id", Value(std::to_string(*season_id)));
    if (season_number) info.set("season_number", Value(static_cast<double>(*season_number)));
    if (auto v = jstr(data, "title")) info.set("episode", Value(*v));
    if (episode_number) info.set("episode_number", Value(static_cast<double>(*episode_number)));
    if (auto v = jint_opt(jget(data, "commentCount"))) info.set("comment_count", Value(static_cast<double>(*v)));
    return info;
IE_END

// ---- agora.py: WyborczaVideoIE / WyborczaPodcastIE / TokFMPodcastIE / TokFMAuditionIE ----

IE_CLASS(WyborczaVideoIE, "WyborczaVideo",
         R"((?:wyborcza:video:|https?://wyborcza\.pl/(?:api-)?video/)(?P<id>\d+))")
    std::string video_id = match_id(url).value_or("");
    auto meta = ctx.json("https://wyborcza.pl/api-video/" + video_id, video_id);
    if (!meta) throw ExtractorError("Unable to download JSON metadata");
    Value formats = Value::array({});
    std::string base_url;
    if (auto r = jstr(*meta, "redirector")) {
        base_url = *r;
        if (base_url.rfind("http://", 0) == 0) base_url.replace(0, 7, "https://");
    }
    if (auto bp = jstr(*meta, "basePath")) base_url += *bp;
    if (const Value* files = jget(*meta, "files")) {
        for (const char* quality : {"standard", "high"}) {
            const Value* f = jget(*files, quality);
            if (!f || !f->is_string()) continue;
            Value fmt = Value::object({
                {"url", Value(base_url + f->as_string())},
                {"format_id", Value(quality)},
            });
            // Python always sets height (None when the regex does not match).
            Value height = Value();
            if (auto h = rx_opt(ctx, {R"(p(\d+)[a-z]+\.mp4$)"}, f->as_string(), "mp4 video height")) {
                if (auto n = int_or_none(Value(*h))) height = Value(static_cast<double>(*n));
            }
            fmt.set("height", height);
            formats.as_array().push_back(fmt);
        }
        if (const Value* dash = jget(*files, "dash")) {
            if (dash->is_string()) {
                auto fs = ctx.mpd_formats(base_url + dash->as_string(), video_id);
                for (auto& f : fs) formats.as_array().push_back(f);
            }
        }
    }
    Value info = Value::object({
        {"id", Value(video_id)},
        {"formats", formats},
        {"title", str_or_null(jstr(*meta, "title"))},
        {"description", str_or_null(jstr(*meta, "lead"))},
        {"uploader", str_or_null(jstr(*meta, "signature"))},
        {"thumbnail", str_or_null(jstr(*meta, "imageUrl"))},
    });
    if (const Value* d = jget(*meta, "duration")) {
        if (auto n = fnum_opt(d)) info.set("duration", Value(*n));
        else if (auto n = jint_opt(d)) info.set("duration", Value(static_cast<double>(*n)));
    }
    return info;
IE_END

IE_CLASS(WyborczaPodcastIE, "WyborczaPodcast",
         R"(https?://(?:www\.)?(?:wyborcza\.pl/podcast(?:/0,172673\.html)?|wysokieobcasy\.pl/wysokie-obcasy/0,176631\.html)(?:\?(?:[^&#]+?&)*podcast=(?P<id>\d+))?)")
    auto podcast_id = match_id(url);
    if (!podcast_id) {
        // Playlist: delegate to the TokFM audition (Python returns a
        // url_result to TokFMAuditionIE).
        std::string audition_id = (url.find("wysokieobcasy.pl/") != std::string::npos) ? "395" : "334";
        return url_result("https://audycje.tokfm.pl/audycja/" + audition_id, "TokFMAudition", audition_id);
    }
    bool wo = url.find("wysokieobcasy.pl/") != std::string::npos;
    std::map<std::string, std::string> query = {{"guid", *podcast_id}};
    if (wo) query["type"] = "wo";
    auto meta = ctx.json("https://wyborcza.pl/api/podcast", *podcast_id, true, std::nullopt, query);
    if (!meta) throw ExtractorError("Unable to download JSON metadata");
    Value info = Value::object({
        {"id", Value(*podcast_id)},
        {"url", str_or_null(jstr(*meta, "url"))},
        {"title", str_or_null(jstr(*meta, "title"))},
        {"description", str_or_null(jstr(*meta, "description"))},
        {"thumbnail", str_or_null(jstr(*meta, "imageUrl"))},
        {"uploader", str_or_null(jstr(*meta, "author"))},
    });
    if (auto d = jstr(*meta, "duration")) {
        if (auto dur = parse_duration(*d)) info.set("duration", Value(*dur));
    }
    if (auto pub = jstr(*meta, "publishedDate")) {
        // Named groups: group_index() only resolves (?P<name>...) groups.
        auto groups = search_regex_groups({R"(^(?P<day>\d\d?) (?P<month>\w+) (?P<year>\d{4})$)"}, *pub, "upload date",
                                          {"day", "month", "year"}, nonfatal_opts(ctx));
        if (groups && groups->is_array() && groups->as_array().size() == 3) {
            const Value& day_v = groups->as_array()[0];
            const Value& month_v = groups->as_array()[1];
            const Value& year_v = groups->as_array()[2];
            if (day_v.is_string() && month_v.is_string() && year_v.is_string()) {
                int month = month_by_name(month_v.as_string(), "pl");
                int day = std::stoi(day_v.as_string());
                char buf[16];
                std::snprintf(buf, sizeof(buf), "%s%02d%02d", year_v.as_string().c_str(), month, day);
                info.set("upload_date", Value(std::string(buf)));
            }
        }
    }
    return info;
IE_END

std::string tokfm_uuid() {
    // Python sends a fresh uuid4 as device_id; the server only needs a
    // UUID-shaped value, so a random one is generated locally.
    static unsigned long long seed =
        static_cast<unsigned long long>(std::time(nullptr)) ^ 0x9e3779b97f4a7c15ULL;
    auto next_hex = [&]() {
        seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
        char buf[17];
        std::snprintf(buf, sizeof(buf), "%016llx", seed);
        return std::string(buf);
    };
    std::string a = next_hex().substr(0, 8);
    std::string b = next_hex().substr(0, 4);
    std::string c = "4" + next_hex().substr(0, 3);
    std::string d = "8" + next_hex().substr(0, 3);
    std::string e = next_hex() + next_hex().substr(0, 4);
    return a + "-" + b + "-" + c + "-" + d + "-" + e;
}

IE_CLASS(TokFMPodcastIE, "TokFMPodcast",
         R"((?:https?://audycje\.tokfm\.pl/podcast/|tokfm:podcast:)(?P<id>\d+),?)")
    std::string media_id = match_id(url).value_or("");
    auto metadata = ctx.json("https://audycje.tokfm.pl/getp/3" + media_id, media_id,
                             true, "Downloading podcast metadata");
    if (!metadata || !metadata->is_array() || metadata->as_array().empty())
        throw ExtractorError("No such podcast", true);
    const Value& md = metadata->as_array()[0];
    auto song = ctx.json("https://api.podcast.radioagora.pl/api4/getSongUrl", media_id,
                         true, "Downloading podcast mp3 URL",
                         {{"podcast_id", media_id},
                          {"device_id", tokfm_uuid()},
                          {"ppre", "false"},
                          {"audio", "mp3"}});
    if (!song) throw ExtractorError("Unable to download podcast mp3 URL");
    Value info = Value::object({
        {"id", Value(media_id)},
        {"url", str_or_null(jstr(*song, "link_ssl"))},
        {"vcodec", Value("none")},
        {"ext", Value("mp3")},
        {"title", str_or_null(jstr(md, "podcast_name"))},
        {"series", str_or_null(jstr(md, "series_name"))},
        {"episode", str_or_null(jstr(md, "podcast_name"))},
    });
    return info;
IE_END

IE_CLASS(TokFMAuditionIE, "TokFMAudition",
         R"((?:https?://audycje\.tokfm\.pl/audycja/|tokfm:audition:)(?P<id>\d+),?)")
    std::string audition_id = match_id(url).value_or("");
    static const char* kHeadersUA =
        "Mozilla/5.0 (Linux; Android 9; Redmi 3S Build/PQ3A.190801.002; wv) "
        "AppleWebKit/537.36 (KHTML, like Gecko) Version/4.0 Chrome/87.0.4280.101 "
        "Mobile Safari/537.36";
    auto data = ctx.json("https://api.podcast.radioagora.pl/api4/getSeries?series_id=" + audition_id,
                         audition_id, true, "Downloading audition metadata", {},
                         {{"User-Agent", kHeadersUA}});
    if (!data || !data->is_array() || data->as_array().empty())
        throw ExtractorError("No such audition", true);
    const Value& series = data->as_array()[0];
    std::string series_name = jstr(series, "series_name").value_or("");
    // Python uses OnDemandPagedList (lazy, page size 30); the C++ port
    // fetches pages eagerly until an empty page.
    Value entries = Value::array({});
    for (int page = 0; page < 100; ++page) {
        std::string page_url = "https://api.podcast.radioagora.pl/api4/getPodcasts?series_id=" +
            audition_id + "&limit=30&offset=" + std::to_string(page * 30) +
            "&with_guests=true&with_leaders_for_mobile=true";
        auto page_data = ctx.json(page_url, audition_id, true,
                                  "Downloading podcast list page " + std::to_string(page + 1), {},
                                  {{"User-Agent", kHeadersUA}});
        if (!page_data || !page_data->is_array() || page_data->as_array().empty()) break;
        for (const Value& podcast : page_data->as_array()) {
            Value entry = Value::object({
                {"_type", Value("url_transparent")},
                {"url", str_or_null(jstr(podcast, "podcast_sharing_url"))},
                {"ie_key", Value("TokFMPodcast")},
                {"title", str_or_null(jstr(podcast, "podcast_name"))},
                {"episode", str_or_null(jstr(podcast, "podcast_name"))},
                {"description", str_or_null(jstr(podcast, "podcast_description"))},
                {"series", Value(series_name)},
            });
            if (auto ts = jint_opt(jget(podcast, "podcast_timestamp")))
                entry.set("timestamp", Value(static_cast<double>(*ts)));
            entries.as_array().push_back(entry);
        }
        if (static_cast<int>(page_data->as_array().size()) < 30) break;
    }
    // Python sets no description here, only title + series.
    return playlist_result(entries, audition_id, series_name, std::nullopt, false,
                           Value::object({{"series", Value(series_name)}}));
IE_END

// ---- asobichannel.py: AsobiChannelIE / AsobiChannelTagURLIE ----
// _real_initialize (token fetch) is folded into _real_extract, like the
// other groups do for pre-login steps. The microCMS API key is a public
// key from the yt-dlp source (same precedent as UFCTV's x-api-key).

const std::map<std::string, std::string> kAsobiMicrocmsHeader = {
    {"X-MICROCMS-API-KEY", "qRaKehul9AHU8KtL0dnq1OCLKnFec6yrbcz3"},
};

Value asobi_extract_info(const Value& metadata) {
    Value info = Value::object({});
    if (auto v = jstr(metadata, "id")) info.set("id", Value(*v));
    if (auto v = jstr(metadata, "title")) info.set("title", Value(*v));
    if (auto b = jstr(metadata, "body")) {
        auto c = clean_html(*b);
        info.set("description", c ? Value(*c) : Value());
    }
    if (const Value* contents = jget(metadata, "contents")) {
        if (const Value* thumb = jget(*contents, "video_thumb")) {
            if (auto u = jstr(*thumb, "url")) {
                if (auto ok = url_or_none(*u)) info.set("thumbnail", Value(*ok));
            }
        }
    }
    if (const Value* ch = jget(metadata, "channel")) {
        if (auto v = jstr(*ch, "name")) info.set("channel", Value(*v));
        if (auto v = jstr(*ch, "id")) info.set("channel_id", Value(*v));
    }
    if (auto d = jstr(metadata, "publishedAt")) {
        if (auto t = parse_iso8601(*d)) info.set("timestamp", Value(static_cast<double>(*t)));
    }
    if (auto d = jstr(metadata, "updatedAt")) {
        if (auto t = parse_iso8601(*d)) info.set("modified_timestamp", Value(static_cast<double>(*t)));
    }
    return info;
}

std::string asobi_survapi_token(ExtractContext& ctx, const std::string& video_id) {
    auto tok = ctx.json("https://asobichannel-api.asobistore.jp/api/v1/vspf/token", video_id,
                        true, "Retrieving API token");
    if (!tok) throw ExtractorError("Unable to retrieve API token");
    if (tok->is_string()) return tok->as_string();
    return tok->dump();
}

IE_CLASS(AsobiChannelIE, "AsobiChannel",
         R"(https?://asobichannel\.asobistore\.jp/watch/(?P<id>[\w-]+))")
    std::string video_id = match_id(url).value_or("");
    auto metadata = ctx.json("https://channel.microcms.io/api/v1/media/" + video_id, video_id,
                             true, std::nullopt, {}, kAsobiMicrocmsHeader);
    if (!metadata) throw ExtractorError("Unable to download metadata");
    Value info = asobi_extract_info(*metadata);
    std::string video_type;
    if (const Value* contents = jget(*metadata, "contents")) {
        if (const Value* vt = jget(*contents, "video_type")) {
            if (vt->is_array() && !vt->as_array().empty() && vt->as_array()[0].is_string())
                video_type = vt->as_array()[0].as_string();
        }
    }
    if (video_type == "VOD") {
        std::string content_id;
        if (const Value* contents = jget(*metadata, "contents"))
            content_id = jstr(*contents, "video_id").value_or("");
        std::string token = asobi_survapi_token(ctx, video_id);
        auto vod = ctx.json("https://survapi.channel.or.jp/proxy/v1/contents/" + content_id + "/get_by_cuid",
                            video_id, true, "Downloading vod data", {},
                            {{"Authorization", "Bearer " + token}});
        if (!vod) throw ExtractorError("Unable to download vod data");
        std::optional<std::string> stream_url;
        if (const Value* ex = jget(*vod, "ex_content")) stream_url = jstr(*ex, "streaming_url");
        if (!stream_url) throw ExtractorError("Unable to extract streaming URL");
        info.set("formats", Value(ctx.m3u8_formats(*stream_url, video_id)));
        return info;
    }
    if (video_type == "LIVE") {
        std::string content_id;
        if (const Value* contents = jget(*metadata, "contents"))
            content_id = jstr(*contents, "video_id").value_or("");
        std::string token = asobi_survapi_token(ctx, video_id);
        auto event_data = ctx.json("https://survapi.channel.or.jp/ex/events/" + content_id + "?embed=channel",
                                   video_id, true, "Downloading event data", {},
                                   {{"Authorization", "Bearer " + token}});
        if (!event_data) throw ExtractorError("Unable to download event data");
        std::string player_type;
        if (const Value* d = jget(*event_data, "data")) player_type = jstr(*d, "Player_type").value_or("");
        if (player_type == "poster") {
            // Python raise_no_formats: raises; the live_status assignment
            // after it is dead code in the original.
            throw ExtractorError("Live event has not yet started", true);
        }
        if (player_type != "player")
            throw ExtractorError("Unsupported player type '" + player_type + "'");
        std::optional<std::string> live_url;
        if (const Value* d = jget(*event_data, "data"))
            if (const Value* ch = jget(*d, "Channel")) live_url = jstr(*ch, "Custom_live_url");
        if (!live_url) throw ExtractorError("Unable to extract live URL");
        M3u8Opts o;
        o.live = true;
        info.set("formats", Value(ctx.m3u8_formats(*live_url, video_id, o)));
        info.set("live_status", Value("is_live"));
        if (const Value* period = jget(*metadata, "period")) {
            if (auto s = jstr(*period, "start")) {
                if (auto ts = parse_iso8601(*s)) info.set("release_timestamp", Value(static_cast<double>(*ts)));
            }
        }
        return info;
    }
    throw ExtractorError("Unexpected video type '" + video_type + "'");
IE_END

IE_CLASS(AsobiChannelTagURLIE, "AsobiChannelTag",
         R"(https?://asobichannel\.asobistore\.jp/tag/(?P<id>[a-z0-9-_]+))")
    std::string tag_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, tag_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::optional<std::string> title;
    Value nextjs = search_nextjs_data(*webpage, tag_id, false);
    if (const Value* props = jget(nextjs, "props"))
        if (const Value* pp = jget(*props, "pageProps"))
            if (const Value* d = jget(*pp, "data")) title = jstr(*d, "name");
    auto media = ctx.json("https://channel.microcms.io/api/v1/media?limit=999&filters=(tag[contains]" + tag_id + ")",
                          tag_id, true, std::nullopt, {}, kAsobiMicrocmsHeader);
    if (!media) throw ExtractorError("Unable to download media JSON");
    Value entries = Value::array({});
    if (const Value* contents = jget(*media, "contents")) {
        if (contents->is_array()) {
            for (const Value& md : contents->as_array()) {
                auto mid = jstr(md, "id");
                if (!mid) continue;
                Value entry_info = asobi_extract_info(md);
                entries.as_array().push_back(url_result(
                    "https://asobichannel.asobistore.jp/watch/" + *mid, "AsobiChannel",
                    std::nullopt, std::nullopt, false, entry_info));
            }
        }
    }
    return playlist_result(entries, tag_id, title);
IE_END

// ---- audius.py: AudiusIE / AudiusTrackIE / AudiusPlaylistIE / AudiusProfileIE ----
// Python picks a random API host from api.audius.co; the C++ port takes
// the first host (deterministic) instead.

struct AudiusApi {
    std::string base;
    Value response_data(const Value& response) {
        if (response.is_object()) {
            if (const Value* data = jget(response, "data")) {
                if (!data->is_null()) return *data;
            }
            if (response.as_object().size() == 1 && jget(response, "message"))
                throw ExtractorError("API error: " + jstr(response, "message").value_or(""), true);
        }
        throw ExtractorError("Unexpected API response");
    }
    void select_base(ExtractContext& ctx) {
        if (!base.empty()) return;
        auto response = ctx.json("https://api.audius.co/", std::nullopt, true,
                                 "Requesting available API hosts");
        if (!response) throw ExtractorError("Unable to request available API hosts");
        Value hosts = response_data(*response);
        if (!hosts.is_array() || hosts.as_array().empty())
            throw ExtractorError("Unable to get available API hosts");
        const Value& first = hosts.as_array()[0];
        if (!first.is_string()) throw ExtractorError("Unable to get available API hosts");
        base = first.as_string();
    }
    Value api_request(ExtractContext& ctx, const std::string& path,
                      const std::optional<std::string>& item_id = std::nullopt) {
        select_base(ctx);
        auto response = ctx.json(base + "/v1" + path, item_id, true, "Downloading JSON metadata");
        if (!response) throw ExtractorError("Unable to download JSON metadata");
        return response_data(*response);
    }
    Value resolve_url(ExtractContext& ctx, const std::string& url, const std::string& item_id) {
        return api_request(ctx, "/resolve?url=" + url, item_id);
    }
};

std::string audius_prepare_url(const std::string& url, const std::string& title) {
    std::string u = url_unquote(url);
    std::string t = url_unquote(title);
    if (t.find('/') != std::string::npos || t.find("%2F") != std::string::npos) {
        std::string fixed;
        for (size_t i = 0; i < t.size();) {
            if (t[i] == '/') { fixed += "%5C"; ++i; }
            else if (t.compare(i, 3, "%2F") == 0) { fixed += "%5C"; i += 3; }
            else { fixed += t[i]; ++i; }
        }
        size_t pos = 0;
        while ((pos = u.find(t, pos)) != std::string::npos) {
            u.replace(pos, t.size(), fixed);
            pos += fixed.size();
        }
    }
    return u;
}

std::string audius_str_id(const Value& v, const std::string& key) {
    const Value* f = jget(v, key);
    if (!f) return "";
    return str_or_none(*f).value_or("");
}

Value audius_track_info(AudiusApi& api, ExtractContext& ctx, const Value& track_data,
                        const std::optional<std::string>& fallback_title) {
    if (!track_data.is_object()) throw ExtractorError("Unexpected API response");
    std::string track_id = audius_str_id(track_data, "id");
    if (track_id.empty()) throw ExtractorError("Unable to get ID of the track");
    Value thumbnails = Value::array({});
    if (const Value* artwork = jget(track_data, "artwork")) {
        if (artwork->is_object()) {
            static const std::map<std::string, double> kArtworkMap = {
                {"150x150", 150}, {"480x480", 480}, {"1000x1000", 1000}};
            for (const auto& [quality_key, thumb_url] : artwork->as_object()) {
                if (!thumb_url.is_string()) continue;
                auto ok = url_or_none(thumb_url.as_string());
                if (!ok) continue;
                Value th = Value::object({{"url", Value(*ok)}});
                auto it = kArtworkMap.find(quality_key);
                if (it != kArtworkMap.end()) th.set("preference", Value(it->second));
                thumbnails.as_array().push_back(th);
            }
        }
    }
    std::string title = jstr(track_data, "title").value_or(fallback_title.value_or(""));
    Value info = Value::object({
        {"id", Value(track_id)},
        {"title", Value(title)},
        {"url", Value(api.base + "/v1/tracks/" + track_id + "/stream")},
        {"ext", Value("mp3")},
        {"description", str_or_null(jstr(track_data, "description"))},
        {"track", Value(title)},
        {"genre", str_or_null(jstr(track_data, "genre"))},
        {"thumbnails", thumbnails},
    });
    if (auto d = jint_opt(jget(track_data, "duration"))) info.set("duration", Value(static_cast<double>(*d)));
    if (const Value* user = jget(track_data, "user")) {
        if (auto v = jstr(*user, "name")) info.set("artist", Value(*v));
    }
    if (auto v = jint_opt(jget(track_data, "play_count"))) info.set("view_count", Value(static_cast<double>(*v)));
    if (auto v = jint_opt(jget(track_data, "favorite_count"))) info.set("like_count", Value(static_cast<double>(*v)));
    if (auto v = jint_opt(jget(track_data, "repost_count"))) info.set("repost_count", Value(static_cast<double>(*v)));
    return info;
}

Value audius_build_playlist_entries(const Value& tracks) {
    Value entries = Value::array({});
    if (!tracks.is_array()) throw ExtractorError("Unexpected API response");
    for (const Value& track : tracks.as_array()) {
        if (!track.is_object()) throw ExtractorError("Unexpected API response");
        std::string track_id = audius_str_id(track, "id");
        if (track_id.empty()) throw ExtractorError("Unable to get track ID from playlist");
        entries.as_array().push_back(url_result("audius:" + track_id, "AudiusTrack", track_id));
    }
    return entries;
}

IE_CLASS(AudiusIE, "Audius",
         R"(https?://(?:www\.)?audius\.co/(?P<uploader>[\w\d-]+)/(?P<title>\S+))")
    auto [groups, pos] = match_valid_url(url);
    AudiusApi api;
    std::string title = groups.count("title") ? groups.at("title") : "";
    std::string prepared = audius_prepare_url(url, title);
    Value track_data = api.resolve_url(ctx, prepared, title);
    return audius_track_info(api, ctx, track_data, title);
IE_END

IE_CLASS(AudiusTrackIE, "AudiusTrack",
         R"(audius:(?:https?://(?:www\.)?.+/v1/tracks/)?(?P<track_id>\w+))")
    auto [groups, pos] = match_valid_url(url);
    AudiusApi api;
    std::string track_id = groups.count("track_id") ? groups.at("track_id") : "";
    Value track_data = api.api_request(ctx, "/tracks/" + track_id, track_id);
    return audius_track_info(api, ctx, track_data, std::nullopt);
IE_END

IE_CLASS(AudiusPlaylistIE, "AudiusPlaylist",
         R"(https?://(?:www\.)?audius\.co/(?P<uploader>[\w\d-]+)/(?:album|playlist)/(?P<title>\S+))")
    auto [groups, pos] = match_valid_url(url);
    AudiusApi api;
    api.select_base(ctx);
    std::string title = groups.count("title") ? groups.at("title") : "";
    std::string prepared = audius_prepare_url(url, title);
    Value resolved = api.resolve_url(ctx, prepared, title);
    if (!resolved.is_array() || resolved.as_array().size() != 1)
        throw ExtractorError("Unexpected API response");
    const Value& playlist_data = resolved.as_array()[0];
    if (!playlist_data.is_object()) throw ExtractorError("Unexpected API response");
    std::string playlist_id = audius_str_id(playlist_data, "id");
    if (playlist_id.empty()) throw ExtractorError("Unable to get playlist ID");
    Value tracks = api.api_request(ctx, "/playlists/" + playlist_id + "/tracks", title);
    Value entries = audius_build_playlist_entries(tracks);
    std::string name = jstr(playlist_data, "playlist_name").value_or(title);
    return playlist_result(entries, playlist_id, name, jstr(playlist_data, "description"));
IE_END

IE_CLASS(AudiusProfileIE, "AudiusProfile",
         R"(https?://(?:www)?audius\.co/(?P<id>[^\/]+)/?(?:[?#]|$))")
    std::string profile_id = match_id(url).value_or("");
    AudiusApi api;
    api.select_base(ctx);
    Value profile_data;
    try {
        profile_data = api.api_request(ctx, "/full/users/handle/" + profile_id, profile_id);
    } catch (const ExtractorError& e) {
        throw ExtractorError("Could not download profile info; " + std::string(e.what()));
    }
    if (!profile_data.is_array() || profile_data.as_array().empty())
        throw ExtractorError("Unexpected API response");
    const Value& prof = profile_data.as_array()[0];
    std::string profile_audius_id = audius_str_id(prof, "id");
    std::optional<std::string> bio = jstr(prof, "bio");
    Value tracks = api.api_request(ctx, "/full/users/handle/" + profile_id + "/tracks", profile_id);
    return playlist_result(audius_build_playlist_entries(tracks), profile_audius_id, profile_id, bio);
IE_END

// ---- banbye.py: BanByeIE / BanByeChannelIE ----

std::optional<std::string> banbye_playlist_id(const std::string& url, const std::string& param = "playlist") {
    auto qs = parse_qs(url);
    if (const auto* v = qs.get(param); v && !v->empty()) return (*v)[0];
    return std::nullopt;
}

Value banbye_extract_playlist(ExtractContext& ctx, const std::string& playlist_id) {
    auto data = ctx.json("https://api.banbye.com/playlists/" + playlist_id, playlist_id);
    if (!data) throw ExtractorError("Unable to download playlist JSON");
    Value entries = Value::array({});
    if (const Value* ids = jget(*data, "videoIds")) {
        if (ids->is_array()) {
            for (const Value& vid : ids->as_array()) {
                if (vid.is_string())
                    entries.as_array().push_back(url_result("https://banbye.com/watch/" + vid.as_string(), "BanBye"));
            }
        }
    }
    return playlist_result(entries, playlist_id, jstr(*data, "name"));
}

IE_CLASS(BanByeIE, "BanBye",
         R"(https?://(?:www\.)?banbye\.com/(?:en/)?watch/(?P<id>[\w-]+))")
    std::string video_id = match_id(url).value_or("");
    auto playlist_id = banbye_playlist_id(url, "playlistId");
    if (yes_playlist(ctx.params, playlist_id, video_id)) return banbye_extract_playlist(ctx, *playlist_id);
    auto data = ctx.json("https://api.banbye.com/videos/" + video_id, video_id);
    if (!data) throw ExtractorError("Unable to download video JSON");
    Value thumbnails = Value::array({});
    for (int quality : {48, 96, 144, 240, 512, 1080}) {
        thumbnails.as_array().push_back(Value::object({
            {"id", Value(std::to_string(quality) + "p")},
            {"url", Value("https://cdn.banbye.com/video/" + video_id + "/" + std::to_string(quality) + ".webp")},
        }));
    }
    Value formats = Value::array({});
    auto url_data = download_json(ctx.fetch, "https://api.banbye.com/videos/" + video_id + "/url",
                                  video_id, std::nullopt, true, std::string(""));
    if (url_data) {
        std::optional<std::string> master;
        if (const Value* src = jget(*url_data, "src"))
            if (const Value* hls = jget(*src, "hls")) master = jstr(*hls, "masterPlaylist");
        if (master) {
            if (auto ok = url_or_none(*master)) {
                M3u8Opts o;
                o.ext = std::string("mp4");
                o.m3u8_id = std::string("hls");
                o.fatal = false;
                auto fs = ctx.m3u8_formats(*ok, video_id, o);
                for (auto& f : fs) formats.as_array().push_back(f);
            }
        }
        if (const Value* src = jget(*url_data, "src")) {
            for (const char* kind : {"mp4", "hls"}) {
                const Value* group = jget(*src, kind);
                if (!group) continue;
                const Value* levels = jget(*group, "levels");
                if (!levels || !levels->is_object()) continue;
                for (const auto& [format_id, format_url] : levels->as_object()) {
                    if (!format_url.is_string()) continue;
                    auto ok = url_or_none(format_url.as_string());
                    if (!ok) continue;
                    auto ext = determine_ext(*ok);
                    bool is_hls = ext && *ext == "m3u8";
                    Value fmt = Value::object({{"url", Value(*ok)}});
                    fmt.set("ext", Value(is_hls ? "mp4" : ext.value_or("")));
                    fmt.set("format_id", Value(join_nonempty_str({is_hls ? "hls" : "", format_id}, "-")));
                    fmt.set("protocol", Value(is_hls ? "m3u8_native" : "https"));
                    if (auto h = int_or_none(Value(format_id))) fmt.set("height", Value(static_cast<double>(*h)));
                    formats.as_array().push_back(fmt);
                }
            }
        }
    }
    remove_duplicate_formats(formats);
    Value info = Value::object({
        {"id", Value(video_id)},
        {"title", str_or_null(jstr(*data, "title"))},
        {"description", str_or_null(jstr(*data, "desc"))},
        {"channel_id", str_or_null(jstr(*data, "channelId"))},
        {"formats", formats},
        {"thumbnails", thumbnails},
        {"tags", jget(*data, "tags") ? *jget(*data, "tags") : Value()},
    });
    if (const Value* ch = jget(*data, "channel")) {
        if (auto v = jstr(*ch, "name")) info.set("uploader", Value(*v));
    }
    if (auto cid = jstr(*data, "channelId"))
        info.set("channel_url", Value("https://banbye.com/channel/" + *cid));
    if (auto d = jstr(*data, "publishedAt")) {
        if (auto ts = unified_timestamp(*d)) info.set("timestamp", Value(static_cast<double>(*ts)));
    }
    if (const Value* d = jget(*data, "duration")) {
        if (auto n = jint_opt(d)) info.set("duration", Value(static_cast<double>(*n)));
        else if (auto n = fnum_opt(d)) info.set("duration", Value(*n));
    }
    if (auto v = jint_opt(jget(*data, "likes"))) info.set("like_count", Value(static_cast<double>(*v)));
    if (auto v = jint_opt(jget(*data, "dislikes"))) info.set("dislike_count", Value(static_cast<double>(*v)));
    if (auto v = jint_opt(jget(*data, "views"))) info.set("view_count", Value(static_cast<double>(*v)));
    if (auto v = jint_opt(jget(*data, "commentCount"))) info.set("comment_count", Value(static_cast<double>(*v)));
    return info;
IE_END

IE_CLASS(BanByeChannelIE, "BanByeChannel",
         R"(https?://(?:www\.)?banbye\.com/(?:en/)?channel/(?P<id>\w+))")
    std::string channel_id = match_id(url).value_or("");
    auto playlist_id = banbye_playlist_id(url);
    if (playlist_id) return banbye_extract_playlist(ctx, *playlist_id);
    auto channel_data = ctx.json("https://api.banbye.com/channels/" + channel_id, channel_id);
    if (!channel_data) throw ExtractorError("Unable to download channel JSON");
    long long video_count = jint_opt(jget(*channel_data, "videoCount")).value_or(0);
    long long pages = video_count == 0 ? 0 : (video_count + 99) / 100;
    Value entries = Value::array({});
    for (long long page = 0; page < pages && page < 100; ++page) {
        auto data = ctx.json("https://api.banbye.com/videos", channel_id, true,
                             "Downloading page " + std::to_string(page + 1),
                             {{"channelId", channel_id},
                              {"sort", "new"},
                              {"limit", "100"},
                              {"offset", std::to_string(page * 100)}});
        if (!data) break;
        const Value* items = jget(*data, "items");
        if (!items || !items->is_array() || items->as_array().empty()) break;
        for (const Value& video : items->as_array()) {
            if (auto vid = jstr(video, "_id"))
                entries.as_array().push_back(url_result("https://banbye.com/watch/" + *vid, "BanBye"));
        }
    }
    return playlist_result(entries, channel_id, jstr(*channel_data, "name"), jstr(*channel_data, "description"));
IE_END

// ---- bluesky.py: BlueskyIE ----

std::string bluesky_service_endpoint(ExtractContext& ctx, const std::string& did,
                                     const std::string& video_id) {
    std::string url = (did.rfind("did:web:", 0) == 0)
        ? "https://" + did.substr(8) + "/.well-known/did.json"
        : "https://plc.directory/" + did;
    auto services = ctx.json(url, video_id, false, "Falling back to bsky.social");
    if (services) {
        if (const Value* svc = jget(*services, "service")) {
            if (svc->is_array()) {
                for (const Value& s : svc->as_array()) {
                    if (jstr(s, "type").value_or("") != "AtprotoPersonalDataServer") continue;
                    if (auto ep = jstr(s, "serviceEndpoint")) {
                        if (auto ok = url_or_none(*ep)) return *ok;
                    }
                }
            }
        }
    }
    return "https://bsky.social";
}

const Value* bluesky_path(const Value& root, const std::vector<std::string>& path) {
    const Value* cur = &root;
    for (const auto& key : path) {
        if (!cur) return nullptr;
        if (cur->is_array() && !key.empty() &&
            std::all_of(key.begin(), key.end(), [](unsigned char c) { return std::isdigit(c); })) {
            size_t idx = static_cast<size_t>(std::stoul(key));
            if (idx >= cur->as_array().size()) return nullptr;
            cur = &cur->as_array()[idx];
            continue;
        }
        cur = jget(*cur, key);
    }
    return cur;
}

std::vector<Value> bluesky_extract_videos(ExtractContext& ctx, const Value& root,
                                          const std::string& video_id,
                                          const std::vector<std::string>& embed_path,
                                          const std::vector<std::string>& record_path,
                                          const std::vector<std::string>& record_subpath) {
    std::vector<Value> entries;
    // External embed: root.<record>.<subpath>.external.uri or
    // root.<embed>.external.uri.
    std::optional<std::string> external_uri;
    {
        std::vector<std::string> p1 = record_path;
        p1.insert(p1.end(), record_subpath.begin(), record_subpath.end());
        p1.push_back("external");
        p1.push_back("uri");
        std::vector<std::string> p2 = embed_path;
        p2.push_back("external");
        p2.push_back("uri");
        for (const auto& p : {p1, p2}) {
            if (const Value* v = bluesky_path(root, p)) {
                if (v->is_string()) {
                    if (auto ok = url_or_none(v->as_string())) { external_uri = *ok; break; }
                }
            }
        }
    }
    if (external_uri) entries.push_back(url_result(*external_uri));
    std::vector<std::string> playlist_path = embed_path;
    playlist_path.push_back("playlist");
    const Value* playlist_v = bluesky_path(root, playlist_path);
    std::optional<std::string> playlist;
    if (playlist_v && playlist_v->is_string()) playlist = url_or_none(playlist_v->as_string());
    if (!playlist) return entries;

    Value formats = Value::array({});
    Value subtitles = Value::object({});
    M3u8Opts o;
    o.ext = std::string("mp4");
    o.m3u8_id = std::string("hls");
    o.fatal = false;
    auto p = ctx.m3u8_formats_and_subtitles(*playlist, video_id, o);
    for (auto& f : p.first) formats.as_array().push_back(f);
    subtitles = p.second;

    std::optional<std::string> video_cid;
    {
        std::vector<std::string> p1 = embed_path;
        p1.push_back("cid");
        std::vector<std::string> p2 = record_path;
        p2.insert(p2.end(), record_subpath.begin(), record_subpath.end());
        p2.push_back("video");
        p2.push_back("ref");
        p2.push_back("$link");
        for (const auto& path : {p1, p2}) {
            if (const Value* v = bluesky_path(root, path)) {
                if (v->is_string()) { video_cid = v->as_string(); break; }
            }
        }
    }
    std::optional<std::string> did;
    if (const Value* author = jget(root, "author")) did = jstr(*author, "did");
    if (did && video_cid) {
        std::string endpoint = bluesky_service_endpoint(ctx, *did, video_id);
        std::string blob_base = endpoint + "/xrpc/com.atproto.sync.getBlob";
        // Python's update_url_query keeps did before cid; the C++ one
        // sorts keys via std::map, so build the query in order here.
        std::string blob_url = blob_base + "?" + url_encode({{"did", {*did}}, {"cid", {*video_cid}}});
        Value fmt = Value::object({
            {"format_id", Value("blob")},
            {"quality", Value(1.0)},
            {"url", Value(blob_url)},
        });
        std::vector<std::string> ar_path = embed_path;
        ar_path.push_back("aspectRatio");
        if (const Value* ar = bluesky_path(root, ar_path)) {
            if (auto w = jint_opt(jget(*ar, "width"))) fmt.set("width", Value(static_cast<double>(*w)));
            if (auto h = jint_opt(jget(*ar, "height"))) fmt.set("height", Value(static_cast<double>(*h)));
        }
        std::vector<std::string> vid_path = record_path;
        vid_path.insert(vid_path.end(), record_subpath.begin(), record_subpath.end());
        vid_path.push_back("video");
        if (const Value* video = bluesky_path(root, vid_path)) {
            if (auto s = jint_opt(jget(*video, "size"))) fmt.set("filesize", Value(static_cast<double>(*s)));
            if (auto mt = jstr(*video, "mimeType")) {
                if (auto e = mimetype2ext(*mt)) fmt.set("ext", Value(*e));
            }
        }
        formats.as_array().push_back(fmt);
        std::vector<std::string> cap_path = record_path;
        cap_path.insert(cap_path.end(), record_subpath.begin(), record_subpath.end());
        cap_path.push_back("captions");
        if (const Value* caps = bluesky_path(root, cap_path)) {
            if (caps->is_array()) {
                for (const Value& sub : caps->as_array()) {
                    const Value* file = jget(sub, "file");
                    if (!file) continue;
                    const Value* ref = jget(*file, "ref");
                    if (!ref) continue;
                    auto link = jstr(*ref, "$link");
                    if (!link) continue;
                    std::string lang = jstr(sub, "lang").value_or("und");
                    Value entry = Value::object({
                        {"url", Value(update_url_query(blob_base, {{"did", {*did}}, {"cid", {*link}}}))},
                    });
                    if (auto mt = jstr(*file, "mimeType")) {
                        if (auto e = mimetype2ext(*mt)) entry.set("ext", Value(*e));
                    }
                    Value* arr = subtitles.find(lang);
                    if (!arr) subtitles.set(lang, Value::array({entry}));
                    else arr->as_array().push_back(entry);
                }
            }
        }
    }
    Value entry = Value::object({
        {"id", Value(video_id)},
        {"formats", formats},
        {"subtitles", subtitles},
    });
    auto set_if = [&](const std::string& key, const std::optional<std::string>& v) {
        if (v) entry.set(key, Value(*v));
    };
    // id from the post uri basename (same as video_id in practice).
    if (const Value* uri = jget(root, "uri")) {
        if (uri->is_string()) entry.set("id", Value(url_basename(uri->as_string())));
    }
    std::vector<std::string> thumb_path = embed_path;
    thumb_path.push_back("thumbnail");
    if (const Value* v = bluesky_path(root, thumb_path)) {
        if (v->is_string()) set_if("thumbnail", url_or_none(v->as_string()));
    }
    std::vector<std::string> alt_path = embed_path;
    alt_path.push_back("alt");
    if (const Value* v = bluesky_path(root, alt_path)) {
        if (v->is_string() && !v->as_string().empty()) entry.set("alt_title", Value(v->as_string()));
    }
    if (const Value* author = jget(root, "author")) {
        set_if("uploader", jstr(*author, "displayName"));
        auto handle = jstr(*author, "handle");
        set_if("uploader_id", handle);
        if (handle) entry.set("uploader_url", Value("https://bsky.app/profile/" + *handle));
        auto author_did = jstr(*author, "did");
        set_if("channel_id", author_did);
        if (author_did) entry.set("channel_url", Value("https://bsky.app/profile/" + *author_did));
    }
    if (auto v = jint_opt(jget(root, "likeCount"))) entry.set("like_count", Value(static_cast<double>(*v)));
    if (auto v = jint_opt(jget(root, "repostCount"))) entry.set("repost_count", Value(static_cast<double>(*v)));
    if (auto v = jint_opt(jget(root, "replyCount"))) entry.set("comment_count", Value(static_cast<double>(*v)));
    if (auto d = jstr(root, "indexedAt")) {
        if (auto t = parse_iso8601(*d)) entry.set("timestamp", Value(static_cast<double>(*t)));
    }
    Value tags = Value::array({});
    bool age_limit = false;
    if (const Value* labels = jget(root, "labels")) {
        if (labels->is_array()) {
            for (const Value& label : labels->as_array()) {
                auto val = jstr(label, "val");
                if (!val) continue;
                if (*val == "sexual" || *val == "porn" || *val == "graphic-media") age_limit = true;
                bool dup = false;
                for (const Value& t : tags.as_array())
                    if (t.is_string() && t.as_string() == *val) dup = true;
                if (!dup) tags.as_array().push_back(Value(*val));
            }
        }
    }
    entry.set("tags", tags);
    if (age_limit) entry.set("age_limit", Value(18.0));
    std::vector<std::string> text_path = record_path;
    text_path.push_back("text");
    std::optional<std::string> text;
    if (const Value* v = bluesky_path(root, text_path)) {
        if (v->is_string() && !v->as_string().empty()) text = v->as_string();
    }
    if (text) {
        entry.set("description", Value(*text));
        std::string title = *text;
        std::replace(title.begin(), title.end(), '\n', ' ');
        entry.set("title", Value(truncate_string(title, 72)));
    }
    entries.push_back(entry);
    return entries;
}

IE_CLASS(BlueskyIE, "Bluesky",
         R"(https?://(?:www\.)?(?:bsky\.app|main\.bsky\.dev)/profile/(?P<handle>[\w.:%-]+)/post/(?P<id>\w+)|at://(?P<handle2>[\w.:%-]+)/app\.bsky\.feed\.post/(?P<id2>\w+))")
    auto [groups, pos] = match_valid_url(url);
    std::string handle = groups.count("handle") ? groups.at("handle")
        : (groups.count("handle2") ? groups.at("handle2") : "");
    std::string video_id = groups.count("id") ? groups.at("id")
        : (groups.count("id2") ? groups.at("id2") : "");
    auto thread = ctx.json("https://public.api.bsky.app/xrpc/app.bsky.feed.getPostThread", video_id,
                           true, std::nullopt,
                           {{"uri", "at://" + handle + "/app.bsky.feed.post/" + video_id},
                            {"depth", "0"},
                            {"parentHeight", "0"}});
    if (!thread) throw ExtractorError("Unable to download post thread");
    const Value* post = nullptr;
    if (const Value* t = jget(*thread, "thread")) post = jget(*t, "post");
    if (!post) throw ExtractorError("Unable to extract post");
    std::vector<Value> entries = bluesky_extract_videos(ctx, *post, video_id, {"embed"}, {"record"}, {"embed"});
    auto more = bluesky_extract_videos(ctx, *post, video_id, {"embed", "media"}, {"record"}, {"embed", "media"});
    entries.insert(entries.end(), more.begin(), more.end());
    // app.bsky.embed.record.view: nested post under embed.record(.record);
    // Python calls _extract_videos with embed_path=('embeds', 0) and
    // record_path='value'.
    if (const Value* embed = jget(*post, "embed")) {
        const Value* nested = nullptr;
        if (const Value* rec = jget(*embed, "record")) {
            if (const Value* inner = jget(*rec, "record")) nested = inner;
            else nested = rec;
        }
        if (nested && nested->is_object()) {
            auto nested_entries = bluesky_extract_videos(ctx, *nested, video_id,
                                                         {"embeds", "0"}, {"value"}, {"embed"});
            entries.insert(entries.end(), nested_entries.begin(), nested_entries.end());
        }
    }
    if (entries.empty()) throw ExtractorError("No video could be found in this post", true);
    if (entries.size() == 1) return entries[0];
    return playlist_result(Value(entries), video_id);
IE_END

// ---- boosty.py: BoostyIE ----
// The auth-cookie flow (_get_cookies) has no equivalent in the C++
// fetcher, so posts are fetched without Authorization (public posts
// work; subscription posts raise login-required like Python does
// without access).

const std::vector<std::string> kBoostyMp4Types = {
    "tiny", "lowest", "low", "medium", "high", "full_hd", "quad_hd", "ultra_hd"};

Value boosty_extract_formats(ExtractContext& ctx, const Value& player_urls,
                             const std::string& video_id) {
    Value formats = Value::array({});
    std::vector<Value> items;
    if (player_urls.is_object()) {
        for (const auto& [k, v] : player_urls.as_object()) { (void)k; items.push_back(v); }
    } else if (player_urls.is_array()) {
        items = player_urls.as_array();
    }
    for (const Value& player_url : items) {
        if (!player_url.is_object()) continue;
        auto url = jstr(player_url, "url");
        if (!url || !url_or_none(*url)) continue;
        std::string format_type = jstr(player_url, "type").value_or("");
        if (format_type == "hls" || format_type == "hls_live" ||
            format_type == "live_ondemand_hls" || format_type == "live_playback_hls") {
            M3u8Opts o;
            o.m3u8_id = std::string("hls");
            o.fatal = false;
            auto fs = ctx.m3u8_formats(*url, video_id, o);
            for (auto& f : fs) formats.as_array().push_back(f);
        } else if (format_type == "dash" || format_type == "dash_live" ||
                   format_type == "live_playback_dash") {
            ManifestOpts o;
            o.mpd_id = std::string("dash");
            o.fatal = false;
            auto fs = ctx.mpd_formats(*url, video_id, o);
            for (auto& f : fs) formats.as_array().push_back(f);
        } else if (std::find(kBoostyMp4Types.begin(), kBoostyMp4Types.end(), format_type) != kBoostyMp4Types.end()) {
            Value fmt = Value::object({
                {"url", Value(*url)},
                {"ext", Value("mp4")},
                {"format_id", Value(format_type)},
                {"quality", Value(static_cast<double>(qualities_quality(kBoostyMp4Types, format_type)))},
            });
            formats.as_array().push_back(fmt);
        } else if (ctx.warn) {
            ctx.warn("Unknown format type: '" + format_type + "'");
        }
    }
    return formats;
}

IE_CLASS(BoostyIE, "Boosty",
         R"(https?://(?:www\.)?boosty\.to/(?P<user>[^/#?]+)/posts/(?P<post_id>[^/#?]+))")
    auto [groups, pos] = match_valid_url(url);
    std::string user = groups.count("user") ? groups.at("user") : "";
    std::string post_id = groups.count("post_id") ? groups.at("post_id") : "";
    auto post = ctx.json("https://api.boosty.to/v1/blog/" + user + "/post/" + post_id, post_id,
                         true, "Downloading post data");
    if (!post) throw ExtractorError("Unable to download post data");
    std::optional<std::string> post_title = jstr(*post, "title");
    if (!post_title || post_title->empty()) {
        if (ctx.warn) ctx.warn("Unable to extract post title. Falling back to parsing html page");
        auto webpage = ctx.webpage(url, post_id);
        if (webpage) {
            post_title = og_title(ctx, *webpage);
            if (!post_title) {
                auto t = rx_opt(ctx, {R"(<title>([^<]+)</title>)"}, *webpage, "title");
                if (t) {
                    auto c = clean_html(*t);
                    post_title = c ? trim(*c) : trim(*t);
                }
            }
        }
    }
    Value common = Value::object({{"title", post_title ? Value(*post_title) : Value()}});
    if (const Value* u = jget(*post, "user")) {
        if (auto v = jstr(*u, "name")) common.set("channel", Value(*v));
        if (const Value* idv = jget(*u, "id")) {
            if (auto s = str_or_none(*idv)) common.set("channel_id", Value(*s));
        }
    }
    if (auto v = jint_opt(jget(*post, "createdAt"))) common.set("timestamp", Value(static_cast<double>(*v)));
    if (auto v = jint_opt(jget(*post, "publishTime"))) common.set("release_timestamp", Value(static_cast<double>(*v)));
    if (auto v = jint_opt(jget(*post, "updatedAt"))) common.set("modified_timestamp", Value(static_cast<double>(*v)));
    Value tags = Value::array({});
    if (const Value* tg = jget(*post, "tags")) {
        if (tg->is_array()) {
            for (const Value& t : tg->as_array()) {
                if (auto s = jstr(t, "title")) tags.as_array().push_back(Value(*s));
            }
        }
    }
    common.set("tags", tags);
    if (const Value* count = jget(*post, "count")) {
        if (auto v = jint_opt(jget(*count, "likes"))) common.set("like_count", Value(static_cast<double>(*v)));
    }
    Value entries = Value::array({});
    if (const Value* data = jget(*post, "data")) {
        if (data->is_array()) {
            for (const Value& item : data->as_array()) {
                if (!item.is_object()) continue;
                std::string item_type = jstr(item, "type").value_or("");
                if (item_type == "video") {
                    auto iurl = jstr(item, "url");
                    if (iurl && url_or_none(*iurl))
                        entries.as_array().push_back(url_result(*iurl, "Youtube"));
                } else if (item_type == "ok_video") {
                    std::string vid = jstr(item, "id").value_or(post_id);
                    Value entry = Value::object({
                        {"id", Value(vid)},
                        {"alt_title", post_title ? Value(*post_title) : Value()},
                    });
                    if (const Value* pu = jget(item, "playerUrls"))
                        entry.set("formats", boosty_extract_formats(ctx, *pu, vid));
                    else
                        entry.set("formats", Value::array({}));
                    if (common.is_object()) {
                        for (const auto& [k, v] : common.as_object()) entry.set(k, v);
                    }
                    if (auto v = jstr(item, "title")) entry.set("title", Value(*v));
                    if (auto v = jint_opt(jget(item, "duration"))) entry.set("duration", Value(static_cast<double>(*v)));
                    if (auto v = jint_opt(jget(item, "viewsCounter"))) entry.set("view_count", Value(static_cast<double>(*v)));
                    std::optional<std::string> thumb;
                    if (auto v = jstr(item, "preview")) thumb = url_or_none(*v);
                    if (!thumb) {
                        if (auto v = jstr(item, "defaultPreview")) thumb = url_or_none(*v);
                    }
                    if (thumb) entry.set("thumbnail", Value(*thumb));
                    entries.as_array().push_back(entry);
                }
            }
        }
    }
    bool has_access = false;
    if (const Value* ha = jget(*post, "hasAccess")) has_access = ha->truthy();
    if (entries.as_array().empty() && !has_access)
        throw ExtractorError("This post requires a subscription", true);
    if (entries.as_array().empty()) throw ExtractorError("No videos found", true);
    if (entries.as_array().size() == 1) return entries.as_array()[0];
    return playlist_result(entries, post_id, post_title, std::nullopt, false, common);
IE_END

}  // namespace

void register_group18_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out) {
    out.push_back(std::make_shared<AllstarIE>());
    out.push_back(std::make_shared<AllstarProfileIE>());
    out.push_back(std::make_shared<BleacherReportIE>());
    out.push_back(std::make_shared<BleacherReportCMSIE>());
    out.push_back(std::make_shared<AntennaGrWatchIE>());
    out.push_back(std::make_shared<Ant1NewsGrEmbedIE>());
    out.push_back(std::make_shared<Ant1NewsGrArticleIE>());
    out.push_back(std::make_shared<BFMTVIE>());
    out.push_back(std::make_shared<BFMTVLiveIE>());
    out.push_back(std::make_shared<BFMTVArticleIE>());
    out.push_back(std::make_shared<BlerpIE>());
    out.push_back(std::make_shared<BoxCastVideoIE>());
    out.push_back(std::make_shared<BpbIE>());
    out.push_back(std::make_shared<ACastIE>());
    out.push_back(std::make_shared<ACastChannelIE>());
    out.push_back(std::make_shared<AcFunVideoIE>());
    out.push_back(std::make_shared<AcFunBangumiIE>());
    out.push_back(std::make_shared<WyborczaVideoIE>());
    out.push_back(std::make_shared<WyborczaPodcastIE>());
    out.push_back(std::make_shared<TokFMPodcastIE>());
    out.push_back(std::make_shared<TokFMAuditionIE>());
    out.push_back(std::make_shared<AsobiChannelIE>());
    out.push_back(std::make_shared<AsobiChannelTagURLIE>());
    out.push_back(std::make_shared<AudiusPlaylistIE>());
    out.push_back(std::make_shared<AudiusProfileIE>());
    out.push_back(std::make_shared<AudiusTrackIE>());
    out.push_back(std::make_shared<AudiusIE>());
    out.push_back(std::make_shared<BanByeIE>());
    out.push_back(std::make_shared<BanByeChannelIE>());
    out.push_back(std::make_shared<BlueskyIE>());
    out.push_back(std::make_shared<BoostyIE>());
}

}  // namespace ytdlp
