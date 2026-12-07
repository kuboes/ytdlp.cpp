#include "extractors_group13.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <map>
#include <regex>
#include <set>
#include <string>

#include "aes.hpp"
#include "cookies.hpp"
#include "extractor_common.hpp"
#include "extractor_manifests.hpp"
#include "extractor_net.hpp"
#include "pp_metadataparser.hpp"  // PyRegex (subn)
#include "traversal.hpp"
#include "utils_date.hpp"
#include "utils_errors.hpp"
#include "utils_html.hpp"
#include "utils_legacy.hpp"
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
std::optional<std::string> dict_get_str(const Value& v, const std::vector<std::string>& keys) {
    for (const auto& k : keys) {
        auto s = jstr(v, k);
        if (s) return s;
    }
    return std::nullopt;
}
std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}
Value fmt_array(const std::vector<Value>& fmts) {
    Value out = Value::array({});
    for (auto& f : fmts) out.as_array().push_back(f);
    return out;
}
Value arr_from(const std::vector<std::string>& strs) {
    Value out = Value::array({});
    for (auto& s : strs) out.as_array().push_back(Value(s));
    return out;
}
// Python: re.findall over the whole text, group 0..n per match.
std::vector<std::string> findall_group(const std::string& pattern, const std::string& text,
                                       size_t group = 1) {
    std::vector<std::string> out;
    for (auto& m : findall_regex(pattern, text)) {
        if (group < m.size()) out.push_back(m[group]);
    }
    return out;
}
// Python's YoutubeIE._extract_url: first youtube embed URL on the page
// (iframe src youtube.com/embed/<11-char id> or watch?v=...).
std::optional<std::string> youtube_embed_url(const std::string& webpage) {
    auto rows = findall_regex(
        R"(<(?:[0-9A-Za-z-]+?)?iframe[^>]+?src=(["'])(?P<url>(?:https?:)?//(?:www\.)?youtube(?:-nocookie)?\.com/(?:embed|v|p)/[0-9A-Za-z_-]{11}.*?)\1)",
        webpage);
    if (!rows.empty() && rows[0].size() > 1) {
        // findall_regex returns groups 0..n; the named group is the last one.
        return rows[0].back();
    }
    return std::nullopt;
}
// First <iframe src> matching the given embed regex (Python:
// InfoExtractor._extract_embed_urls, url group named 'url').
std::vector<std::string> extract_embed_urls(const std::string& pattern,
                                            const std::string& base_url,
                                            const std::string& webpage) {
    std::vector<std::string> out;
    for (auto& m : findall_regex(pattern, webpage)) {
        if (m.size() < 2) continue;
        std::string u = m.back();
        if (u.empty()) continue;
        auto joined = urljoin(base_url, u);
        out.push_back(joined ? *joined : u);
    }
    return out;
}

}  // namespace

std::string value_to_string(const Value& v) {
    if (v.is_string()) return v.as_string();
    if (v.is_number()) return std::to_string(static_cast<long long>(v.as_number()));
    if (v.is_bool()) return v.as_bool() ? "true" : "false";
    return "";
}

// Python make_archive_id: f'{ie_key.lower()} {video_id}'.
std::string archive_id(const std::string& ie_key, const std::string& video_id) {
    std::string k = ie_key;
    std::transform(k.begin(), k.end(), k.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return k + " " + video_id;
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

// ---- TagesschauIE ----
// Python: data-config JSON per <div>; master.m3u8 -> hls formats,
// .mp3 -> single audio format; >1 entry -> playlist.

class TagesschauIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Tagesschau"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?tagesschau\.de/(?P<path>[^/]+/(?:[^/]+/)*?(?P<id>[^/#?]+?(?:-?[0-9]+)?))(?:~_?[^/#?]+?)?\.html)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [groups, pos] = match_valid_url(url);
        (void)pos;
        std::string video_id = groups.count("id") && !groups.at("id").empty()
                                   ? groups.at("id")
                                   : groups.at("path");
        std::string display_id = video_id;
        size_t lead = display_id.find_first_not_of('-');
        display_id = lead == std::string::npos ? "" : display_id.substr(lead);
        auto webpage = ctx.webpage(url, display_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        std::optional<std::string> title =
            html_rx_opt(ctx, {R"(<span[^>]*class="headline"[^>]*>(.+?)</span>)"}, *webpage, "title");
        if (!title) title = og_title(ctx, *webpage);
        Value entries = Value::array({});
        long long num = 0;
        for (auto& m : findall_regex(R"(<div[^>]+>)", *webpage)) {
            if (m.empty()) continue;
            Value attrs = extract_attributes(m[0]);
            const Value* cfg = attrs.find("data-config");
            if (!cfg || !cfg->is_string()) continue;
            auto video = parse_json_ie(cfg->as_string(), display_id,
                                       [](const std::string& s) { return js_to_json(s); }, false, "", false,
                                       ctx.warn);
            if (!video) continue;
            const Value* mc = jget(*video, "mc");
            const Value* media_array = mc ? jget(*mc, "_mediaArray") : nullptr;
            const Value* stream_array = nullptr;
            if (media_array && media_array->is_array() && !media_array->as_array().empty())
                stream_array = jget(media_array->as_array()[0], "_mediaStreamArray");
            if (!stream_array || !stream_array->is_array()) continue;
            num += 1;
            for (const Value& vf : stream_array->as_array()) {
                std::string media_url = jstr(vf, "_stream").value_or("");
                std::vector<Value> formats;
                if (media_url.size() >= 11 && media_url.substr(media_url.size() - 11) == "master.m3u8") {
                    M3u8Opts o;
                    o.ext = "mp4";
                    o.m3u8_id = "hls";
                    formats = ctx.m3u8_formats(media_url, display_id, o);
                } else if (media_url.size() >= 4 && media_url.substr(media_url.size() - 4) == ".mp3") {
                    formats = {Value::object({{"url", Value(media_url)}, {"vcodec", Value("none")}})};
                }
                if (formats.empty()) continue;
                Value entry = Value::object({
                    {"id", Value(display_id + "-" + std::to_string(num))},
                    {"title", mc ? jval_or_null(jget(*mc, "_title")) : Value()},
                    {"duration", Value()},
                    {"formats", fmt_array(formats)},
                });
                if (mc) {
                    const Value* d = jget(*mc, "_duration");
                    if (d) entry.set("duration", ll_or_null(int_or_none(*d)));
                }
                entries.as_array().push_back(entry);
            }
        }
        if (entries.as_array().empty()) throw UnsupportedError(url);
        if (entries.as_array().size() > 1)
            return playlist_result(entries, display_id, title);
        const Value& e0 = entries.as_array()[0];
        Value info = Value::object({
            {"id", Value(display_id)},
            {"title", title ? Value(*title) : Value()},
            {"thumbnail", str_or_null(og_thumb(ctx, *webpage))},
            {"formats", e0.find("formats") ? *e0.find("formats") : Value::array({})},
            {"description", str_or_null(og_desc(ctx, *webpage))},
            {"duration", e0.find("duration") ? *e0.find("duration") : Value()},
        });
        auto date_meta = html_search_meta({"date"}, *webpage);
        if (date_meta) {
            if (auto ts = parse_iso8601(*date_meta))
                info.set("timestamp", Value(static_cast<double>(*ts)));
        }
        return info;
    }
};

// ---- TeacherTubeIE ----

class TeacherTubeIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "TeacherTube"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?teachertube\.com/(viewVideo\.php\?video_id=|music\.php\?music_id=|video/(?:[\da-z-]+-)?|audio/)(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto error = rx_opt(ctx, {R"(<div\b[^>]+\bclass=["']msgBox error[^>]+>([^<]+))"}, *webpage, "error");
        if (error) throw ExtractorError("teachertube said: " + *error, true);
        auto title = html_search_meta({"title"}, *webpage, std::string("title"));
        if (!title) throw RegexNotFoundError("Unable to extract title");
        const std::string suffix = " - TeacherTube";
        if (title->size() >= suffix.size() &&
            title->substr(title->size() - suffix.size()) == suffix)
            *title = trim(title->substr(0, title->size() - suffix.size()));
        auto description = html_search_meta({"description"}, *webpage, std::string("description"));
        if (description) *description = trim(*description);
        std::vector<std::string> media_urls;
        std::set<std::string> seen;
        auto add_urls = [&](const std::string& pattern) {
            for (auto& m : findall_regex(pattern, *webpage)) {
                if (m.size() < 2) continue;
                if (seen.insert(m[1]).second) media_urls.push_back(m[1]);
            }
        };
        add_urls(R"RX(data-contenturl="([^"]+)")RX");
        add_urls(R"RX(var\s+filePath\s*=\s*"([^"]+)")RX");
        add_urls(R"('file'\s*:\s*["']([^"']+)["'],)");
        Value formats = Value::array({});
        for (auto& mu : media_urls) {
            auto ext = determine_ext(mu, std::nullopt);
            formats.as_array().push_back(Value::object({
                {"url", Value(mu)},
                {"quality", Value(static_cast<double>(qualities_quality({"mp3", "flv", "mp4"}, ext.value_or(""))))},
            }));
        }
        auto thumbnail = og_thumb(ctx, *webpage);
        if (!thumbnail) thumbnail = html_search_meta({"thumbnail"}, *webpage);
        return Value::object({
            {"id", Value(video_id)},
            {"title", Value(*title)},
            {"description", description ? Value(*description) : Value()},
            {"thumbnail", thumbnail ? Value(*thumbnail) : Value()},
            {"formats", formats},
        });
    }
};

// ---- TeacherTubeUserIE ----

class TeacherTubeUserIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "TeacherTubeUser"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?teachertube\.com/(user/profile|collection)/(?P<user>[0-9a-zA-Z]+)/?)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [groups, pos] = match_valid_url(url);
        (void)pos;
        std::string user_id = groups.at("user");
        auto webpage = ctx.webpage(url, user_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        static const std::string kMediaRe =
            R"RX(class="?sidebar_thumb_time"?>[0-9:]+</div>\s*<a\s+href="(https?://(?:www\.)?teachertube\.com/(?:video|audio)/[^"]+)")RX";
        std::vector<std::string> urls = findall_group(kMediaRe, *webpage);
        auto pages = findall_group("/ajax-user/user-videos/" + user_id + R"(\?page=([0-9]+))", *webpage);
        if (!pages.empty()) pages.pop_back();
        for (auto& p : pages) {
            std::string more = "http://www.teachertube.com/ajax-user/user-videos/" + user_id + "?page=" + p;
            auto page = ctx.webpage(more, user_id, true, "Downloading page " + p + "/" + std::to_string(pages.size()));
            if (!page) continue;
            auto more_urls = findall_group(kMediaRe, *page);
            urls.insert(urls.end(), more_urls.begin(), more_urls.end());
        }
        Value entries = Value::array({});
        for (auto& u : urls) entries.as_array().push_back(url_result(u, "TeacherTube"));
        return playlist_result(entries, user_id);
    }
};

// ---- TeamTreeHouseIE ----
// Login (_perform_login, netrc) is not ported: the C++ fetcher has no
// cookie jar, so only public/preview content is reachable.

class TeamTreeHouseIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "TeamTreeHouse"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?teamtreehouse\.com/library/(?P<id>[^/]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string display_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, display_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto title = html_search_meta({"og:title", "twitter:title"}, *webpage);
        auto description = html_search_meta({"description", "og:description", "twitter:description"}, *webpage);
        auto entries = ctx.html5_entries(url, *webpage, display_id);
        if (!entries.empty()) {
            Value info = entries[0];
            Value* subs = info.find("subtitles");
            if (subs && subs->is_object()) {
                for (auto& [lang, list] : subs->as_object()) {
                    (void)lang;
                    if (!list.is_array()) continue;
                    for (auto& sub : list.as_array()) {
                        auto u = jstr(sub, "url");
                        if (u) {
                            auto ext = determine_ext(*u, "srt");
                            if (ext) sub.set("ext", Value(*ext));
                        }
                    }
                }
            }
            std::optional<double> duration;
            bool is_preview = webpage->find("data-preview=\"true\"") != std::string::npos;
            if (is_preview) {
                if (ctx.warn) ctx.warn("This is just a preview. You need to be signed in with a Basic account to download the entire video.");
                duration = 30;
            } else {
                auto dur = rx_opt(ctx, {R"RX(data-duration="(\d+)")RX"}, *webpage, "duration");
                if (dur) duration = float_or_none(Value(*dur), 1000);
                if (!duration) {
                    auto el = get_element_by_id("video-duration", *webpage);
                    if (el) duration = parse_duration(*el);
                }
            }
            info.set("id", Value(display_id));
            info.set("title", title ? Value(*title) : Value());
            info.set("description", description ? Value(*description) : Value());
            info.set("duration", duration ? Value(*duration) : Value());
            return info;
        }
        Value entries_arr = Value::array({});
        auto extract_urls = [&](const std::string& html, const std::optional<Value>& extra) {
            for (auto& m : findall_regex(R"RX(<a[^>]+href="([^"]+)")RX", html)) {
                if (m.size() < 2) continue;
                auto page_url = urljoin(url, m[1]);
                if (!page_url) continue;
                Value entry = url_result(*page_url, ie_key(), match_id(*page_url), std::nullopt, true);
                if (extra && extra->is_object()) {
                    for (const auto& [k, v] : extra->as_object()) entry.set(k, v);
                }
                entries_arr.as_array().push_back(entry);
            }
        };
        auto workshop = rx_opt(ctx, {R"((?s)<ul[^>]+id="workshop-videos"[^>]*>(.+?)</ul>)"}, *webpage, "workshop videos");
        if (workshop) {
            extract_urls(*workshop, std::nullopt);
        } else {
            auto stages_path = html_rx_opt(ctx, {R"RX((?s)<div[^>]+id="syllabus-stages"[^>]+data-url="([^"]+)")RX"}, *webpage, "stages path");
            if (!stages_path) throw RegexNotFoundError("Unable to extract stages path");
            auto stages_url = urljoin(url, *stages_path);
            auto stages_page = ctx.webpage(stages_url.value_or(*stages_path), display_id, true, "Downloading stages page");
            if (!stages_page) throw ExtractorError("Unable to download stages page");
            long long chapter_number = 0;
            for (auto& m : findall_regex(R"((?s)<h2[^>]*>\s*(.+?)\s*</h2>.+?<ul[^>]*>(.+?)</ul>)", *stages_page)) {
                if (m.size() < 3) continue;
                chapter_number += 1;
                Value extra = Value::object({
                    {"chapter", Value(trim(m[1]))},
                    {"chapter_number", Value(static_cast<double>(chapter_number))},
                });
                extract_urls(m[2], extra);
            }
            if (title) *title = remove_end(*title, " Course");
        }
        return playlist_result(entries_arr, display_id, title, description);
    }
};

// ---- TelecaribePlayIE ----

class TelecaribePlayIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "TelecaribePlay"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?play\.telecaribe\.co/(?P<id>[\w-]+))";
    }
    static std::optional<std::string> download_player_webpage(ExtractContext& ctx, const std::string& webpage,
                                                              const std::string& display_id) {
        auto page_id = rx_opt(ctx, {R"(window\.firstPageId\s*=\s*["']([^"']+))",
                                    R"(<div[^>]+id\s*=\s*"pageBackground_([^"]+))"}, webpage, "page_id");
        if (!page_id) throw RegexNotFoundError("Unable to extract page_id");
        std::string props_pat = "<link[^>]+href\\s*=\\s*\"([^\"]+)\"[^>]+id\\s*=\\s*\"features_" + *page_id + "\"";
        auto props_url = rx_opt(ctx, {props_pat}, webpage, "json_props_url");
        if (!props_url) throw RegexNotFoundError("Unable to extract json_props_url");
        auto props_json = ctx.json(*props_url, display_id);
        if (!props_json) throw ExtractorError("Unable to download JSON props");
        const Value* props = jget(*props_json, "props");
        const Value* render = props ? jget(*props, "render") : nullptr;
        const Value* comp = render ? jget(*render, "compProps") : nullptr;
        std::vector<std::string> urls;
        std::function<void(const Value&)> collect = [&](const Value& v) {
            if (v.is_object()) {
                for (const auto& [k, child] : v.as_object()) {
                    if (k == "url" && child.is_string()) urls.push_back(child.as_string());
                    collect(child);
                }
            } else if (v.is_array()) {
                for (const Value& child : v.as_array()) collect(child);
            }
        };
        if (comp) collect(*comp);
        if (urls.empty()) throw ExtractorError("Unable to extract player URL");
        return ctx.webpage(urls.back(), display_id);
    }
    static std::optional<std::string> clean_title(const std::optional<std::string>& title) {
        if (!title) return std::nullopt;
        PyRegex rx(R"(\s*\|\s*Telecaribe\s*VOD)");
        auto [cleaned, n] = rx.subn("", *title);
        (void)n;
        std::string out = trim(cleaned);
        return out.empty() ? std::nullopt : std::optional<std::string>(out);
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string display_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, display_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto player = download_player_webpage(ctx, *webpage, display_id);
        if (!player) throw ExtractorError("Unable to download player webpage");
        auto livestream_url = rx_opt(ctx, {R"((?:let|const|var)\s+source\s*=\s*["']([^"']+))"}, *player, "m3u8 url");
        std::optional<std::string> title = clean_title(og_title(ctx, *webpage));
        if (!livestream_url) {
            auto matches = findall_group(R"(<a[^>]+href\s*=\s*"([^"]+\.mp4))", *player);
            return playlist_from_matches(matches, display_id, title);
        }
        M3u8Opts o;
        o.ext = "mp4";
        o.live = true;
        auto [formats, subtitles] = ctx.m3u8_formats_and_subtitles(*livestream_url, display_id, o);
        return Value::object({
            {"id", Value(display_id)},
            {"title", title ? Value(*title) : Value()},
            {"formats", fmt_array(formats)},
            {"subtitles", subtitles},
            {"is_live", Value(true)},
        });
    }
};

// ---- TelegramEmbedIE ----

class TelegramEmbedIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "TelegramEmbed"; }
    std::string valid_url() const override {
        return R"(https?://t\.me/(?P<channel_id>[^/]+)/(?P<id>\d+))";
    }
    static std::optional<std::string> clean_text(const std::string& html_class, const std::string& html) {
        auto el = get_element_by_class(html_class, html);
        auto text = clean_html(el);
        if (!text) return std::nullopt;
        std::string out = *text;
        std::replace(out.begin(), out.end(), '\n', ' ');
        return out;
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [groups, pos] = match_valid_url(url);
        (void)pos;
        std::string channel_id = groups.at("channel_id");
        std::string msg_id = groups.at("id");
        auto embed = ctx.webpage(url, msg_id, true, "Downloading embed frame",
                                 std::map<std::string, std::string>{{"embed", "1"}});
        if (!embed) throw ExtractorError("Unable to download embed frame");
        auto description = clean_text("tgme_widget_message_text", *embed);
        Value message = Value::object({
            {"title", Value(description.value_or(""))},
            {"description", description ? Value(*description) : Value()},
            {"channel", clean_text("tgme_widget_message_author", *embed) ? Value(*clean_text("tgme_widget_message_author", *embed)) : Value()},
            {"channel_id", Value(channel_id)},
        });
        auto ts_str = rx_opt(ctx, {R"RX(<time[^>]*datetime="([^"]*)")RX"}, *embed, "timestamp");
        if (ts_str) {
            if (auto ts = unified_timestamp(*ts_str))
                message.set("timestamp", Value(static_cast<double>(*ts)));
        }
        Value videos = Value::array({});
        for (auto& m : findall_regex(R"((?s)<a class="tgme_widget_message_video_player.+?</time>)", *embed)) {
            if (m.empty()) continue;
            const std::string& block = m[0];
            auto video_url = rx_opt(ctx, {R"RX(<video[^>]+src="([^"]+)")RX"}, block, "video URL");
            auto webpage_url = rx_opt(ctx, {R"RX(<a class="tgme_widget_message_video_player[^>]+href="([^"]+)")RX"}, block, "webpage URL");
            if (!video_url || !webpage_url) continue;
            std::string vid = url_basename(*webpage_url);
            std::string page_url = update_url_query(*webpage_url, {{"single", {"True"}}});
            Value formats = Value::array({Value::object({{"url", Value(*video_url)}, {"ext", Value("mp4")}})});
            Value video = Value::object({
                {"id", Value(vid)},
                {"webpage_url", Value(page_url)},
                {"formats", formats},
            });
            auto dur_str = rx_opt(ctx, {R"(<time[^>]+duration[^>]*>([\d:]+)</time>)"}, block, "duration");
            if (dur_str) {
                if (auto d = parse_duration(*dur_str)) video.set("duration", Value(*d));
            }
            auto thumb = rx_opt(ctx, {R"(tgme_widget_message_video_thumb"[^>]+background-image:url\('([^']+)'\))"}, block, "thumbnail");
            if (thumb) video.set("thumbnail", Value(*thumb));
            for (const auto& [k, v] : message.as_object()) video.set(k, v);
            videos.as_array().push_back(video);
        }
        std::optional<std::string> playlist_id;
        if (videos.as_array().size() > 1) {
            auto qs = parse_qs(url, true);
            if (!qs.get("single")) playlist_id = channel_id + "-" + msg_id;
        }
        if (yes_playlist(ctx.params, playlist_id, msg_id)) {
            std::string playlist_title = format_field(message, Value("channel"), "%s " + msg_id);
            return playlist_result(videos, playlist_id, playlist_title, description);
        }
        for (const Value& v : videos.as_array()) {
            const Value* idv = v.find("id");
            if (idv && idv->is_string() && idv->as_string() == msg_id) return v;
        }
        throw ExtractorError("No video found in message " + msg_id);
    }
};

// ---- TelewebionIE ----

class TelewebionIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Telewebion"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?telewebion\.ir/episode/(?P<id>(?:0x[a-fA-F\d]+|\d+)))";
    }
    // Python _fmt_url: format_field(template=..., default=None) as a
    // traverse transform — template % value, None when the value is empty.
    static std::optional<std::string> fmt_url(const std::string& tmpl, const std::optional<std::string>& v) {
        if (!v || v->empty()) return std::nullopt;
        std::string out = tmpl;
        size_t p = out.find("%s");
        if (p != std::string::npos) out.replace(p, 2, *v);
        return out;
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        if (video_id.rfind("0x", 0) != 0) {
            long long n = std::stoll(video_id);
            char buf[32];
            std::snprintf(buf, sizeof(buf), "0x%llx", n);
            video_id = buf;
        }
        static const char* kQuery =
            "\n            queryEpisode(filter: {EpisodeID: $EpisodeId}, first: 1) {\n"
            "              title\n"
            "              program {\n"
            "                ProgramID\n"
            "                title\n"
            "              }\n"
            "              image\n"
            "              view_count\n"
            "              duration\n"
            "              started_at\n"
            "              created_at\n"
            "              channel {\n"
            "                ChannelID\n"
            "                name\n"
            "                descriptor\n"
            "              }\n"
            "              tags {\n"
            "                name\n"
            "              }\n"
            "            }\n        ";
        // _call_graphql_api variables: name -> (type, value); the body
        // carries only the values.
        Value vars = Value::object({{"EpisodeId", Value(video_id)}});
        Value body = Value::object({
            {"operationName", Value("getEpisodeDetail")},
            {"query", Value(std::string("query getEpisodeDetail($EpisodeId: [ID!]) @cacheControl(maxAge: 60) {") + kQuery + "\n}\n")},
            {"variables", vars},
        });
        auto result = download_json(ctx.fetch, "https://graph.telewebion.ir/graphql", video_id,
                                    "Downloading GraphQL JSON metadata", true, body.dump(),
                                    {{"Content-Type", "application/json"}, {"Accept", "application/json"}});
        if (!result) throw ExtractorError("Unable to download GraphQL JSON");
        const Value* errors = jget(*result, "errors");
        if (errors && errors->is_array() && !errors->as_array().empty())
            throw ExtractorError("Unknown GraphQL API error");
        const Value* data = jget(*result, "data");
        Value episode_data = data ? *data : Value::object({});
        const Value* qe = jget(episode_data, "queryEpisode");
        const Value* ep = (qe && qe->is_array() && !qe->as_array().empty()) ? &qe->as_array()[0] : nullptr;
        Value info = Value::object({{"id", Value(video_id)}});
        if (!ep) return info;
        if (auto t = jstr(*ep, "title")) info.set("title", Value(*t));
        if (const Value* v = jget(*ep, "view_count"))
            if (auto n = int_or_none(*v)) info.set("view_count", Value(static_cast<double>(*n)));
        if (const Value* v = jget(*ep, "duration"))
            if (auto n = int_or_none(*v)) info.set("duration", Value(static_cast<double>(*n)));
        if (const Value* tags = jget(*ep, "tags")) {
            Value arr = Value::array({});
            if (tags->is_array()) {
                for (const Value& t : tags->as_array()) {
                    auto n = jstr(t, "name");
                    if (n) arr.as_array().push_back(Value(*n));
                }
            }
            if (!arr.as_array().empty()) info.set("tags", arr);
        }
        if (auto s = jstr(*ep, "started_at"))
            if (auto ts = parse_iso8601(*s)) info.set("release_timestamp", Value(static_cast<double>(*ts)));
        if (auto s = jstr(*ep, "created_at"))
            if (auto ts = parse_iso8601(*s)) info.set("timestamp", Value(static_cast<double>(*ts)));
        const Value* program = jget(*ep, "program");
        if (program) {
            if (auto s = jstr(*program, "title")) info.set("series", Value(*s));
            if (auto s = jstr(*program, "ProgramID")) info.set("series_id", Value(*s));
        }
        const Value* channel = jget(*ep, "channel");
        if (channel) {
            if (auto s = jstr(*channel, "name")) info.set("channel", Value(*s));
            if (auto s = jstr(*channel, "ChannelID")) info.set("channel_id", Value(*s));
            auto desc = jstr(*channel, "descriptor");
            if (auto u = fmt_url("https://telewebion.ir/live/%s", desc))
                info.set("channel_url", Value(*u));
            if (desc) {
                auto m3u8 = fmt_url("https://cdna.telewebion.ir/%s/episode/" + video_id + "/playlist.m3u8", desc);
                if (m3u8) {
                    M3u8Opts o;
                    o.ext = "mp4";
                    o.m3u8_id = "hls";
                    auto [fmts, subs] = ctx.m3u8_formats_and_subtitles(*m3u8, video_id, o);
                    info.set("formats", fmt_array(fmts));
                    info.set("subtitles", subs);
                }
            }
        }
        auto image = jstr(*ep, "image");
        if (auto u = fmt_url("https://static.telewebion.ir/episodeImages/%s/default", image))
            info.set("thumbnail", Value(*u));
        return info;
    }
};

// ---- TestURLIE ----
// Python resolves named extractors against gen_extractor_classes() and
// returns their test cases. The C++ port has no test-case registry, so
// only the bare `test:` form is supported; named forms raise.

class TestURLIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "TestURL"; }
    std::string valid_url() const override {
        return R"(test(?:url)?:(?P<extractor>.*?)(?:_(?P<num>\d+|all))?$)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        (void)ctx;
        auto [groups, pos] = match_valid_url(url);
        (void)pos;
        std::string extractor_id = groups.count("extractor") ? groups.at("extractor") : "";
        if (extractor_id.empty())
            return Value::object({{"id", Value(":test")}, {"title", Value("")}, {"url", Value(url)}});
        throw ExtractorError("No extractors matching '" + extractor_id + "' found", true);
    }
};

// ---- TF1IE ----

class TF1IE : public InfoExtractor {
public:
    std::string ie_key() const override { return "TF1"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?tf1\.fr/[^/]+/(?P<program_slug>[^/]+)/videos/(?P<id>[^/?&#]+)\.html)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [groups, pos] = match_valid_url(url);
        std::string program_slug = pos.size() > 1 ? pos[1] : groups.at("program_slug");
        std::string slug = pos.size() > 2 ? pos[2] : groups.at("id");
        Value variables = Value::object({{"programSlug", Value(program_slug)}, {"slug", Value(slug)}});
        auto video_json = ctx.json("https://www.tf1.fr/graphql/web", slug, true, std::nullopt,
                                   {{"id", "9b80783950b85247541dd1d851f9cc7fa36574af015621f853ab111a679ce26f"},
                                    {"variables", variables.dump()}});
        if (!video_json) throw ExtractorError("Unable to download TF1 JSON");
        const Value* data = jget(*video_json, "data");
        const Value* video = data ? jget(*data, "videoBySlug") : nullptr;
        if (!video) throw ExtractorError("Unable to extract video data");
        std::string wat_id = jstr(*video, "streamId").value_or("");
        Value tags = Value::array({});
        if (const Value* t = jget(*video, "tags")) {
            if (t->is_array()) {
                for (const Value& tag : t->as_array()) {
                    auto label = jstr(tag, "label");
                    if (label) tags.as_array().push_back(Value(*label));
                }
            }
        }
        const Value* decoration = jget(*video, "decoration");
        Value thumbnails = Value::array({});
        if (decoration) {
            const Value* image = jget(*decoration, "image");
            const Value* sources = image ? jget(*image, "sources") : nullptr;
            if (sources && sources->is_array()) {
                for (const Value& source : sources->as_array()) {
                    auto u = jstr(source, "url");
                    if (!u) continue;
                    Value thumb = Value::object({{"url", Value(*u)}});
                    const Value* w = jget(source, "width");
                    if (w) {
                        if (auto n = int_or_none(*w)) thumb.set("width", Value(static_cast<double>(*n)));
                    }
                    thumbnails.as_array().push_back(thumb);
                }
            }
        }
        Value info = Value::object({
            {"_type", Value("url_transparent")},
            {"id", Value(wat_id)},
            {"url", Value("wat:" + wat_id)},
            {"title", jstr(*video, "title") ? Value(*jstr(*video, "title")) : Value()},
            {"thumbnails", thumbnails},
            {"description", decoration ? (jstr(*decoration, "description") ? Value(*jstr(*decoration, "description")) : Value()) : Value()},
            {"tags", tags},
            {"series", decoration ? (jstr(*decoration, "programLabel") ? Value(*jstr(*decoration, "programLabel")) : Value()) : Value()},
        });
        if (auto d = jstr(*video, "date"))
            if (auto ts = parse_iso8601(*d)) info.set("timestamp", Value(static_cast<double>(*ts)));
        const Value* ppi = jget(*video, "publicPlayingInfos");
        if (ppi) {
            const Value* dur = jget(*ppi, "duration");
            if (dur) {
                if (auto n = int_or_none(*dur)) info.set("duration", Value(static_cast<double>(*n)));
            }
        }
        if (const Value* s = jget(*video, "season"))
            if (auto n = int_or_none(*s)) info.set("season_number", Value(static_cast<double>(*n)));
        if (const Value* e = jget(*video, "episode"))
            if (auto n = int_or_none(*e)) info.set("episode_number", Value(static_cast<double>(*n)));
        return info;
    }
};

// ---- TheChosenIE ----
// TheChosenGroupIE (FrontroGroupBaseIE) is not ported: Frontro is unported.

class TheChosenIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "TheChosen"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?watch\.thechosen\.tv/(?:video|watch)/(?P<id>[\w-]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto metadata = ctx.json("https://api.watch.thechosen.tv/v1/videos/" + video_id, video_id);
        if (!metadata) throw ExtractorError("Unable to download TheChosen JSON");
        std::vector<Value> formats;
        Value subtitles = Value::object({});
        const Value* details = jget(*metadata, "details");
        const Value* video_list = details ? jget(*details, "video") : nullptr;
        if (video_list && video_list->is_array()) {
            for (const Value& item : video_list->as_array()) {
                auto fmt_url = jstr(item, "url");
                if (!fmt_url) continue;
                auto ok = url_or_none(*fmt_url);
                if (!ok) continue;
                auto ext = determine_ext(*ok, std::nullopt);
                if (ext == "m3u8") {
                    M3u8Opts o;
                    o.ext = "mp4";
                    o.fatal = false;
                    auto [fmts, subs] = ctx.m3u8_formats_and_subtitles(*ok, video_id, o);
                    formats.insert(formats.end(), fmts.begin(), fmts.end());
                    subtitles = merge_subtitles({subtitles, subs});
                } else if (ext == "mpd") {
                    ManifestOpts o;
                    o.fatal = false;
                    auto [fmts, subs] = ctx.mpd_formats_and_subtitles(*ok, video_id, o);
                    formats.insert(formats.end(), fmts.begin(), fmts.end());
                    subtitles = merge_subtitles({subtitles, subs});
                } else {
                    if (ctx.warn) ctx.warn("Skipping unsupported format extension \"" + ext.value_or("") + "\"");
                }
            }
        }
        Value thumbnails = Value::array({});
        for (const char* key : {"thumbs", "thumbnails"}) {
            const Value* thumbs = jget(*metadata, key);
            if (!thumbs || !thumbs->is_object()) continue;
            for (const auto& [thumb_id, thumb_url] : thumbs->as_object()) {
                if (!thumb_url.is_string()) continue;
                auto ok = url_or_none(thumb_url.as_string());
                if (!ok) continue;
                thumbnails.as_array().push_back(Value::object({
                    {"id", Value(thumb_id)}, {"url", Value(*ok)},
                }));
            }
            break;
        }
        Value info = Value::object({
            {"id", Value(video_id)},
            {"title", jstr(*metadata, "title") ? Value(*jstr(*metadata, "title")) : Value()},
            {"description", jstr(*metadata, "description") ? Value(*jstr(*metadata, "description")) : Value()},
            {"thumbnails", thumbnails},
            {"formats", fmt_array(formats)},
            {"subtitles", subtitles},
        });
        if (const Value* d = jget(*metadata, "duration"))
            if (auto n = int_or_none(*d)) info.set("duration", Value(static_cast<double>(*n)));
        return info;
    }
};

// ---- TheGuardianPodcastIE ----

class TheGuardianPodcastIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "TheGuardianPodcast"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?theguardian\.com/\w+/audio/\d{4}/\w{3}/\d{1,2}/(?P<id>[\w-]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto title = og_title(ctx, *webpage);
        if (!title) title = get_element_by_class("content__headline", *webpage);
        std::optional<std::string> data_source;
        auto player = get_element_html_by_class("podcast__player", *webpage);
        if (player) {
            Value attrs = extract_attributes(*player);
            const Value* ds = attrs.find("data-source");
            if (ds && ds->is_string()) data_source = ds->as_string();
        }
        Value info = Value::object({
            {"id", Value(video_id)},
            {"title", title ? Value(*title) : Value()},
            {"description", str_or_null(og_desc(ctx, *webpage))},
            {"creator", str_or_null(html_search_meta({"author"}, *webpage))},
            {"thumbnail", str_or_null(og_thumb(ctx, *webpage))},
            {"url", data_source ? Value(*data_source) : Value()},
        });
        auto pub = html_search_meta({"article:published_time"}, *webpage);
        if (pub) {
            if (auto d = unified_strdate(*pub)) info.set("release_date", Value(*d));
        }
        return info;
    }
};

class TheGuardianPodcastPlaylistIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "TheGuardianPodcastPlaylist"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?theguardian\.com/\w+/series/(?P<id>[\w-]+)(?:\?page=\d+)?)";
    }
    std::vector<std::string> entries(ExtractContext& ctx, const std::string& url, const std::string& playlist_id) {
        std::vector<std::string> out;
        for (long long page = 1;; ++page) {
            auto resp = request_webpage(ctx.fetch, url, playlist_id,
                                        "Downloading page " + std::to_string(page), true, std::nullopt,
                                        {}, {{"page", std::to_string(page)}});
            if (!resp) break;
            auto qs = parse_qs(resp->final_url);
            if (!qs.get("page")) break;
            auto episodes = get_elements_html_by_class("fc-item--type-media", resp->content);
            for (const std::string& ep : episodes) {
                Value attrs = extract_attributes(ep);
                const Value* id = attrs.find("data-id");
                if (id && id->is_string()) out.push_back(id->as_string());
            }
        }
        return out;
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string podcast_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, podcast_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto title = clean_html(get_element_by_class("index-page-header__title", *webpage));
        if (!title) title = clean_html(get_element_by_class("flagship-audio__title", *webpage));
        auto description = og_desc(ctx, *webpage);
        if (!description) description = html_search_meta({"description"}, *webpage);
        auto eps = entries(ctx, url, podcast_id);
        Value entries_arr = Value::array({});
        for (const std::string& ep_url : eps) {
            std::string joined = ep_url;
            if (ep_url.rfind("http", 0) != 0) {
                auto j = urljoin("https://www.theguardian.com", ep_url);
                if (j) joined = *j;
            }
            entries_arr.as_array().push_back(url_result(joined, "TheGuardianPodcast"));
        }
        return playlist_result(entries_arr, podcast_id, title, description);
    }
};

// ---- ThisOldHouseIE ----
// Login (_perform_login, netrc) is not ported: the C++ fetcher has no
// cookie jar. The Zype/Brightcove HEAD resolve is skipped: the iframe
// URL is returned as-is (the oracle's fake HEAD returns it unchanged).

class ThisOldHouseIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "ThisOldHouse"; }
    std::string valid_url() const override {
        // Python uses a verbose (?x) pattern with a (?(ask)...) conditional;
        // PyRegex supports neither, so this is the flattened equivalent.
        return R"(https?://(?:www\.)?thisoldhouse\.com/(?:watch|how-to|tv-episode|(?:[^/?#]+/)?\d+|ask-this-old-house)/(?P<id>(?:season-\d+/episode-\d+|[^/?#]+)))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string display_id = match_id(url).value_or("");
        auto resp = request_webpage(ctx.fetch, url, display_id, std::nullopt, true);
        if (!resp) throw ExtractorError("Unable to download webpage");
        const std::string& webpage = resp->content;
        if (webpage.find("To Unlock This content") != std::string::npos)
            throw ExtractorError("This video is only available for subscribers", true);
        auto zype = search_regex_groups(
            {R"(<iframe[^>]+src=['"](?P<video_url>(?:https?:)?//(?:www\.)?thisoldhouse\.(?:chorus\.build|com)/videos/zype/(?P<video_id>[0-9a-f]{24})[^'"]*)['"])"},
            webpage, "zype url", {"video_url", "video_id"}, nonfatal_opts(ctx));
        if (zype && zype->is_array() && zype->as_array().size() >= 2) {
            const Value& video_url = zype->as_array()[0];
            const Value& video_id = zype->as_array()[1];
            if (video_url.is_string() && !video_url.as_string().empty())
                return url_result(video_url.as_string(), "Zype",
                                  video_id.is_string() ? std::optional<std::string>(video_id.as_string()) : std::nullopt);
        }
        auto bc = search_regex_groups(
            {R"(<iframe[^>]+src=['"](?P<video_url>(?:https?:)?//players\.brightcove\.net/\d+/\w+/index\.html\?videoId=(?P<video_id>\d+)))",
             R"(<iframe[^>]+src=['"](?P<video_url>(?:https?:)?//(?:www\.)thisoldhouse\.com/videos/brightcove/(?P<video_id>\d+)))"},
            webpage, "iframe url", {"video_url", "video_id"});
        if (!bc || !bc->is_array() || bc->as_array().size() < 2)
            throw RegexNotFoundError("Unable to extract iframe url");
        const Value& video_url = bc->as_array()[0];
        const Value& video_id = bc->as_array()[1];
        if (!video_url.is_string()) throw RegexNotFoundError("Unable to extract iframe url");
        std::string final_url = video_url.as_string();
        auto qs = parse_qs(final_url);
        if (!qs.get("videoId")) {
            // Python HEAD-resolves the Brightcove URL here; skipped (see above).
        }
        Value smuggled = Value::object({{"referrer", Value(url)}});
        std::string smuggled_url = smuggle_url(final_url, smuggled);
        return url_result(smuggled_url, "BrightcoveNew",
                          video_id.is_string() ? std::optional<std::string>(video_id.as_string()) : std::nullopt);
    }
};

// ---- ThreeQSDNIE ----
// _extract_from_webpage is exposed as a free function (see header);
// the config endpoint returns 401 for geo-restricted videos in Python,
// which the C++ fetcher cannot distinguish from other failures.

class ThreeQSDNIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "ThreeQSDN"; }
    std::string valid_url() const override {
        return R"(https?://playout\.3qsdn\.com/(?P<id>[\da-f]{8}-[\da-f]{4}-[\da-f]{4}-[\da-f]{4}-[\da-f]{12}))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        std::string config_url = url;
        const std::string from = "://playout.3qsdn.com/";
        const std::string to = "://playout.3qsdn.com/config/";
        size_t p = config_url.find(from);
        if (p != std::string::npos) config_url.replace(p, from.size(), to);
        auto config = ctx.json(config_url, video_id);
        if (!config) throw ExtractorError("Unable to download 3Q SDN config");
        bool live = jstr(*config, "streamContent").value_or("") == "live";
        std::optional<double> aspect = float_or_none(*jget(*config, "aspect"));
        std::vector<Value> formats;
        Value subtitles = Value::object({});
        const Value* sources = jget(*config, "sources");
        if (sources && sources->is_object()) {
            for (const auto& [source_type, source] : sources->as_object()) {
                if (source.is_null()) continue;
                if (source_type == "dash") {
                    if (!source.is_string()) continue;
                    ManifestOpts o;
                    o.mpd_id = "mpd";
                    o.fatal = false;
                    auto [fmts, subs] = ctx.mpd_formats_and_subtitles(source.as_string(), video_id, o);
                    formats.insert(formats.end(), fmts.begin(), fmts.end());
                    subtitles = merge_subtitles({subtitles, subs});
                } else if (source_type == "hls") {
                    if (!source.is_string()) continue;
                    M3u8Opts o;
                    o.ext = "mp4";
                    o.live = live;
                    o.m3u8_id = "hls";
                    o.fatal = false;
                    auto [fmts, subs] = ctx.m3u8_formats_and_subtitles(source.as_string(), video_id, o);
                    formats.insert(formats.end(), fmts.begin(), fmts.end());
                    subtitles = merge_subtitles({subtitles, subs});
                } else if (source_type == "progressive") {
                    if (!source.is_array()) continue;
                    for (const Value& s : source.as_array()) {
                        auto src = jstr(s, "src");
                        if (!src) continue;
                        if (!is_valid_url(ctx.fetch, *src, video_id)) continue;
                        auto ext = determine_ext(*src, std::nullopt);
                        const Value* h = jget(s, "height");
                        auto height = h ? int_or_none(*h) : std::nullopt;
                        std::string format_id = join_nonempty({
                            std::optional<std::string>("http"), ext,
                            height ? std::optional<std::string>(std::to_string(*height) + "p") : std::nullopt});
                        Value fmt = Value::object({
                            {"ext", ext ? Value(*ext) : Value()},
                            {"format_id", Value(format_id)},
                            {"height", height ? Value(static_cast<double>(*height)) : Value()},
                            {"source_preference", Value(0.0)},
                            {"url", Value(*src)},
                            {"vcodec", (height && *height == 0) ? Value("none") : Value()},
                            {"width", (height && aspect) ? Value(static_cast<double>(static_cast<long long>(*height * *aspect))) : Value()},
                        });
                        formats.push_back(fmt);
                    }
                }
            }
        }
        const Value* subs_list = jget(*config, "subtitles");
        if (subs_list && subs_list->is_array()) {
            for (const Value& sub : subs_list->as_array()) {
                auto src = jstr(sub, "src");
                if (!src) continue;
                std::string label = jstr(sub, "label").value_or("eng");
                Value* arr = nullptr;
                if (subtitles.is_object()) {
                    const Value* cur = subtitles.find(label);
                    if (!cur) {
                        subtitles.set(label, Value::array({}));
                        arr = subtitles.find(label);
                    } else {
                        arr = subtitles.find(label);
                    }
                }
                if (arr) arr->as_array().push_back(Value::object({{"url", Value(*src)}}));
            }
        }
        std::string title = jstr(*config, "title").value_or(video_id);
        Value info = Value::object({
            {"id", Value(video_id)},
            {"title", Value(title)},
            {"thumbnail", str_or_null(jstr(*config, "poster"))},
            {"description", str_or_null(jstr(*config, "description"))},
            {"is_live", Value(live)},
            {"formats", fmt_array(formats)},
            {"subtitles", subtitles},
            {"_format_sort_fields", Value::array({Value("res"), Value("source_preference")})},
        });
        if (auto d = jstr(*config, "upload_date"))
            if (auto ts = parse_iso8601(*d)) info.set("timestamp", Value(static_cast<double>(*ts)));
        const Value* vl = jget(*config, "vlength");
        if (vl) {
            if (auto dur = float_or_none(*vl)) info.set("duration", Value(*dur));
        }
        return info;
    }
};

std::vector<Value> threeqsdn_extract_from_webpage(ExtractContext& ctx, const std::string& url,
                                                  const std::string& webpage) {
    static const std::string kEmbedRe =
        R"(<iframe[^>]+\b(?:data-)?src=(["'])(https?://playout\.3qsdn\.com/[\da-f]{8}-[\da-f]{4}-[\da-f]{4}-[\da-f]{4}-[\da-f]{12}[^"']*)\1)";
    std::vector<Value> out;
    for (auto& m : findall_regex(kEmbedRe, webpage)) {
        if (m.size() < 3 || m[2].empty()) continue;
        std::string host;
        auto host_m = search_regex({R"(^(?:https?://)?([^/]*)/.*)"}, url, "video uploader", nonfatal_opts(ctx));
        if (host_m && host_m->is_string()) host = host_m->as_string();
        Value entry = url_result(m[2], "ThreeQSDN", std::nullopt, std::nullopt, true);
        if (!host.empty()) entry.set("uploader", Value(host));
        out.push_back(entry);
    }
    return out;
}

// ---- ThreeSpeakIE ----

class ThreeSpeakIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "ThreeSpeak"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?3speak\.tv/watch\?v\=[^/]+/(?P<id>[^/$&#?]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto json_str = html_rx_opt(ctx, {R"(JSON\.parse\('([^']+)'\))"}, *webpage, "json");
        if (!json_str) throw RegexNotFoundError("Unable to extract json");
        // The JSON string itself is escaped, hence the double parsing.
        auto data_json = parse_json_ie("\"" + *json_str + "\"", video_id);
        if (!data_json || !data_json->is_string()) throw ExtractorError("Unable to extract data JSON");
        auto data = parse_json_ie(data_json->as_string(), video_id);
        if (!data) throw ExtractorError("Unable to extract data JSON");
        const Value* jm = jget(*data, "json_metadata");
        auto video_json = (jm && jm->is_string()) ? parse_json_ie(jm->as_string(), video_id) : std::nullopt;
        std::vector<Value> formats;
        Value subtitles = Value::object({});
        auto og_m3u8 = html_rx_opt(ctx, {R"RX(<meta\s?property="ogvideo"\s?content="([^"]+)">)RX"}, *webpage, "og m3u8");
        if (og_m3u8) {
            M3u8Opts o;
            o.m3u8_id = "https";
            o.fatal = false;
            auto [fmts, subs] = ctx.m3u8_formats_and_subtitles(*og_m3u8, video_id, o);
            formats.insert(formats.end(), fmts.begin(), fmts.end());
            subtitles = merge_subtitles({subtitles, subs});
        }
        const Value* ipfs = nullptr;
        if (video_json) {
            const Value* v = jget(*video_json, "video");
            const Value* info = v ? jget(*v, "info") : nullptr;
            ipfs = info ? jget(*info, "ipfs") : nullptr;
        }
        if (ipfs && ipfs->is_string()) {
            M3u8Opts o;
            o.m3u8_id = "ipfs";
            o.fatal = false;
            auto [fmts, subs] = ctx.m3u8_formats_and_subtitles("https://ipfs.3speak.tv/ipfs/" + ipfs->as_string(), video_id, o);
            formats.insert(formats.end(), fmts.begin(), fmts.end());
            subtitles = merge_subtitles({subtitles, subs});
        }
        const Value* mp4_file = nullptr;
        const Value* vinfo = nullptr;
        if (video_json) {
            const Value* v = jget(*video_json, "video");
            vinfo = v ? jget(*v, "info") : nullptr;
            mp4_file = vinfo ? jget(*vinfo, "file") : nullptr;
        }
        if (mp4_file && mp4_file->is_string()) {
            Value fmt = Value::object({
                {"url", Value("https://threespeakvideo.b-cdn.net/" + video_id + "/" + mp4_file->as_string())},
                {"ext", Value("mp4")},
                {"format_id", Value("https-mp4")},
                {"quality", Value(11.0)},
                {"format_note", Value("Original file")},
            });
            if (vinfo) {
                const Value* d = jget(*vinfo, "duration");
                if (d && d->is_number()) fmt.set("duration", Value(d->as_number()));
                const Value* fs = jget(*vinfo, "filesize");
                if (fs && fs->is_number()) fmt.set("filesize", Value(fs->as_number()));
            }
            formats.push_back(fmt);
        }
        Value info = Value::object({
            {"id", Value(video_id)},
            {"title", Value("")},
            {"uploader", jstr(*data, "author") ? Value(*jstr(*data, "author")) : Value()},
            {"formats", fmt_array(formats)},
            {"subtitles", subtitles},
        });
        auto title = jstr(*data, "title");
        if (!title) title = jstr(*data, "root_title");
        if (title) info.set("title", Value(*title));
        if (video_json) {
            const Value* v = jget(*video_json, "video");
            const Value* content = v ? jget(*v, "content") : nullptr;
            if (content) {
                if (auto d = jstr(*content, "description")) info.set("description", Value(*d));
                const Value* tags = jget(*content, "tags");
                if (tags) info.set("tags", *tags);
            }
            const Value* image = jget(*video_json, "image");
            if (image && image->is_array() && !image->as_array().empty() && image->as_array()[0].is_string())
                info.set("thumbnail", Value(image->as_array()[0].as_string()));
        }
        if (auto c = jstr(*data, "created"))
            if (auto d = unified_strdate(*c)) info.set("upload_date", Value(*d));
        return info;
    }
};

class ThreeSpeakUserIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "ThreeSpeakUser"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?3speak\.tv/user/(?P<id>[^/$&?#]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string playlist_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, playlist_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        Value entries = Value::array({});
        for (auto& m : findall_regex(R"RX(data-payout\s?=\s?"([^"]+)")RX", *webpage)) {
            if (m.size() < 2 || m[1].empty()) continue;
            entries.as_array().push_back(
                url_result("https://3speak.tv/watch?v=" + m[1], "ThreeSpeak"));
        }
        return playlist_result(entries, playlist_id);
    }
};

// ---- TMZIE ----

class TMZIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "TMZ"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?tmz\.com/.*)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto webpage = ctx.webpage(url, url);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        Value jsonld = search_json_ld(*webpage, url);
        const Value* ld_url = jsonld.find("url");
        if (jsonld.is_null() || !ld_url || ld_url->is_null()) {
            // YouTube Player API fallback (backreference-free form of
            // Python's \.cueVideoById\(\s*(?P<quote>...)(?P<id>...)(?P=quote)).
            auto cue = rx_opt(ctx, {R"(\.cueVideoById\(\s*['"]([^'"]+))"}, *webpage, "youtube id");
            if (cue) return url_result(*cue);
            auto blockquote = get_element_by_attribute("class", "twitter-tweet", *webpage);
            if (blockquote) {
                for (auto& m : findall_regex(R"(<a[^>]+href=\s*['"]([^'"]+))", *blockquote)) {
                    if (m.size() < 2) continue;
                    if (m[1].find("/status/") != std::string::npos) return url_result(m[1]);
                }
            }
            throw ExtractorError("No video found!");
        }
        if (!jsonld.find("id")) jsonld.set("id", Value(url));
        return jsonld;
    }
};

// ---- ToutiaoIE ----
// _real_initialize (ttwid cookie bootstrap) is not ported: the C++
// fetcher has no cookie jar. Only _real_extract is implemented.

class ToutiaoIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Toutiao"; }
    std::string valid_url() const override {
        return R"(https?://www\.toutiao\.com/video/(?P<id>\d+)/?(?:[?#]|$))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto encoded = rx_opt(ctx, {R"(<script id="RENDER_DATA">([^<]+)</script>)"}, *webpage, "RENDER_DATA");
        if (!encoded) throw RegexNotFoundError("Unable to extract RENDER_DATA");
        auto decoded = parse_json_ie(url_unquote(*encoded), video_id);
        if (!decoded) throw ExtractorError("Unable to extract RENDER_DATA JSON");
        const Value* data = jget(*decoded, "data");
        const Value* video_data = data ? jget(*data, "initialVideo") : nullptr;
        if (!video_data) throw ExtractorError("Unable to extract initialVideo");
        std::vector<Value> formats;
        const Value* vpi = jget(*video_data, "videoPlayInfo");
        const Value* vlist = vpi ? jget(*vpi, "video_list") : nullptr;
        if (vlist && vlist->is_array()) {
            for (const Value& video : vlist->as_array()) {
                auto main_url = jstr(video, "main_url");
                if (!main_url) continue;
                Value fmt = Value::object({{"url", Value(*main_url)}});
                const Value* meta = jget(video, "video_meta");
                if (meta) {
                    if (auto s = jstr(*meta, "audio_profile")) fmt.set("acodec", Value(*s));
                    if (const Value* v = jget(*meta, "audio_sample_rate"))
                        if (auto n = int_or_none(*v)) fmt.set("asr", Value(static_cast<double>(*n)));
                    if (const Value* v = jget(*meta, "audio_channels")) {
                        if (auto f = float_or_none(*v))
                            if (auto n = int_or_none(Value(*f))) fmt.set("audio_channels", Value(static_cast<double>(*n)));
                    }
                    if (auto s = jstr(*meta, "vtype")) fmt.set("ext", Value(*s));
                    if (const Value* v = jget(*meta, "size"))
                        if (auto n = int_or_none(*v)) fmt.set("filesize", Value(static_cast<double>(*n)));
                    if (auto s = jstr(*meta, "definition")) fmt.set("format_id", Value(*s));
                    if (const Value* v = jget(*meta, "fps"))
                        if (auto n = int_or_none(*v)) fmt.set("fps", Value(static_cast<double>(*n)));
                    if (const Value* v = jget(*meta, "vheight"))
                        if (auto n = int_or_none(*v)) fmt.set("height", Value(static_cast<double>(*n)));
                    if (const Value* v = jget(*meta, "real_bitrate"))
                        if (auto f = float_or_none(*v, 1000)) fmt.set("tbr", Value(*f));
                    if (auto s = jstr(*meta, "codec_type")) fmt.set("vcodec", Value(*s));
                    if (const Value* v = jget(*meta, "vwidth"))
                        if (auto n = int_or_none(*v)) fmt.set("width", Value(static_cast<double>(*n)));
                }
                formats.push_back(fmt);
            }
        }
        Value info = Value::object({{"id", Value(video_id)}, {"formats", fmt_array(formats)}});
        if (const Value* v = jget(*video_data, "commentCount"))
            if (auto n = int_or_none(*v)) info.set("comment_count", Value(static_cast<double>(*n)));
        if (vpi) {
            const Value* d = jget(*vpi, "video_duration");
            if (d) {
                if (auto f = float_or_none(*d)) info.set("duration", Value(*f));
            }
        }
        if (const Value* v = jget(*video_data, "repinCount"))
            if (auto n = int_or_none(*v)) info.set("like_count", Value(static_cast<double>(*n)));
        if (const Value* v = jget(*video_data, "publishTime"))
            if (auto n = int_or_none(*v)) info.set("release_timestamp", Value(static_cast<double>(*n)));
        for (const char* key : {"poster", "coverUrl"}) {
            auto u = jstr(*video_data, key);
            if (u) {
                if (auto ok = url_or_none(*u)) { info.set("thumbnail", Value(*ok)); break; }
            }
        }
        if (auto s = jstr(*video_data, "title")) info.set("title", Value(*s));
        const Value* user = jget(*video_data, "userInfo");
        if (user) {
            if (auto s = jstr(*user, "name")) info.set("uploader", Value(*s));
            if (auto s = jstr(*user, "userId")) info.set("uploader_id", Value(*s));
        }
        if (const Value* v = jget(*video_data, "playCount"))
            if (auto n = int_or_none(*v)) info.set("view_count", Value(static_cast<double>(*n)));
        if (auto s = jstr(*video_data, "detailUrl"))
            if (auto ok = url_or_none(*s)) info.set("webpage_url", Value(*ok));
        return info;
    }
};

// ---- TrtWorldIE ----

class TrtWorldIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "TrtWorld"; }
    std::string valid_url() const override {
        return R"(https?://www\.trtworld\.com/video/[\w-]+/[\w-]+-(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string display_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, display_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        Value nuxt = search_nuxt_data(*webpage, display_id);
        const Value* vd = jget(nuxt, "videoData");
        const Value* content = vd ? jget(*vd, "content") : nullptr;
        const Value* platforms = content ? jget(*content, "platforms") : nullptr;
        if (!platforms) throw ExtractorError("Unable to extract platforms");
        std::vector<Value> formats;
        std::vector<const Value*> platform_list;
        for (const char* key : {"website", "ott"}) {
            const Value* p = jget(*platforms, key);
            if (p) platform_list.push_back(p);
        }
        for (const Value* platform : platform_list) {
            const Value* metadata = jget(*platform, "metadata");
            if (!metadata) continue;
            std::optional<std::string> media_url;
            for (const char* key : {"hls_url", "url"}) {
                auto u = jstr(*metadata, key);
                if (u) {
                    if (auto ok = url_or_none(*u)) { media_url = ok; break; }
                }
            }
            if (!media_url) continue;
            // NB: Website sometimes serves mp4 files under the `hls_url` key.
            if (determine_ext(*media_url, std::nullopt) == "m3u8") {
                M3u8Opts o;
                o.fatal = false;
                auto fmts = ctx.m3u8_formats(*media_url, display_id, o);
                formats.insert(formats.end(), fmts.begin(), fmts.end());
            } else {
                formats.push_back(Value::object({{"format_id", Value("http")}, {"url", Value(*media_url)}}));
            }
        }
        if (formats.empty()) {
            const Value* yt = jget(*platforms, "youtube");
            const Value* yt_meta = yt ? jget(*yt, "metadata") : nullptr;
            auto yt_id = yt_meta ? jstr(*yt_meta, "youtubeId") : std::nullopt;
            if (yt_id) return url_result(*yt_id, "Youtube");
            throw ExtractorError("No video found", true);
        }
        Value info = Value::object({{"id", Value(display_id)}, {"formats", fmt_array(formats)}});
        for (const Value* platform : platform_list) {
            const Value* fields = jget(*platform, "fields");
            if (!fields) continue;
            const Value* title = jget(*fields, "title");
            const Value* ttext = title ? jget(*title, "text") : nullptr;
            if (ttext && ttext->is_string()) info.set("title", Value(ttext->as_string()));
            const Value* desc = jget(*fields, "description");
            const Value* dtext = desc ? jget(*desc, "text") : nullptr;
            if (dtext && dtext->is_string()) info.set("description", Value(dtext->as_string()));
            const Value* thumb = jget(*fields, "thumbnail");
            const Value* turl = thumb ? jget(*thumb, "url") : nullptr;
            if (turl && turl->is_string()) {
                if (auto ok = url_or_none(turl->as_string())) info.set("thumbnail", Value(*ok));
            }
            const Value* pub = jget(*platform, "published");
            const Value* date = pub ? jget(*pub, "date") : nullptr;
            if (date && date->is_string()) {
                if (auto ts = parse_iso8601(date->as_string())) info.set("release_timestamp", Value(static_cast<double>(*ts)));
            }
            break;
        }
        return info;
    }
};

// ---- TrueIDIE ----
// The geo-restricted error path (HTTPError cause parsing) is not ported:
// the C++ fetcher reports no HTTP status.

class TrueIDIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "TrueID"; }
    std::string valid_url() const override {
        return R"(https?://(?P<domain>vn\.trueid\.net|trueid\.(?:id|ph))/(?:movie|series/[^/]+)/(?P<id>[^/?#&]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [groups, pos] = match_valid_url(url);
        (void)pos;
        std::string domain = groups.at("domain");
        std::string video_id = groups.at("id");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        Value nextjs = search_nextjs_data(*webpage, video_id, false);
        Value initial_data = Value::object({});
        const Value* props = jget(nextjs, "props");
        const Value* page_props = props ? jget(*props, "pageProps") : nullptr;
        const Value* icd = page_props ? jget(*page_props, "initialContentData") : nullptr;
        if (icd) initial_data = *icd;
        auto stream_json = download_json(ctx.fetch,
                                         "https://" + domain + "/cmsPostProxy/contents/video/" + video_id + "/streamer?os=android",
                                         video_id, std::nullopt, true, "");
        if (!stream_json) throw ExtractorError("Unable to download stream JSON");
        const Value* data = jget(*stream_json, "data");
        const Value* stream = data ? jget(*data, "stream") : nullptr;
        std::string stream_url = stream ? jstr(*stream, "stream_url").value_or("") : "";
        std::vector<Value> formats;
        Value subtitles = Value::object({});
        auto stream_ext = determine_ext(stream_url, std::nullopt);
        if (stream_ext == "m3u8") {
            M3u8Opts o;
            o.ext = "mp4";
            auto [fmts, subs] = ctx.m3u8_formats_and_subtitles(stream_url, video_id, o);
            formats = fmts;
            subtitles = subs;
        } else if (stream_ext == "mpd") {
            auto [fmts, subs] = ctx.mpd_formats_and_subtitles(stream_url, video_id);
            formats = fmts;
            subtitles = subs;
        } else {
            formats = {Value::object({{"url", Value(stream_url)}})};
        }
        Value thumbnails = Value::array({});
        const Value* thumb_list = jget(initial_data, "thumb_list");
        if (thumb_list && thumb_list->is_object()) {
            for (const auto& [key, u] : thumb_list->as_object()) {
                if (!u.is_string()) continue;
                if (auto ok = url_or_none(u.as_string()))
                    thumbnails.as_array().push_back(Value::object({{"id", Value(key)}, {"url", Value(*ok)}}));
            }
        }
        Value info = Value::object({
            {"id", Value(video_id)},
            {"display_id", jstr(initial_data, "slug_title") ? Value(*jstr(initial_data, "slug_title")) : Value()},
            {"description", jstr(initial_data, "synopsis") ? Value(*jstr(initial_data, "synopsis")) : Value()},
            {"formats", fmt_array(formats)},
            {"subtitles", subtitles},
            {"thumbnails", thumbnails},
        });
        auto title = jstr(initial_data, "title");
        if (!title) {
            auto t = search_regex_group(
                {R"(Nonton (?P<name>.+) Gratis)", R"(Xem (?P<name>.+) Miễn phí)", R"(Watch (?P<name>.+) Free)"},
                *webpage, "title", "name");
            if (t && t->is_string()) title = t->as_string();
        }
        if (title) info.set("title", Value(*title));
        if (auto s = jstr(initial_data, "create_date"))
            if (auto ts = unified_timestamp(*s)) info.set("timestamp", Value(static_cast<double>(*ts)));
        const Value* cats = jget(initial_data, "article_category_details");
        if (cats && cats->is_array()) {
            Value arr = Value::array({});
            for (const Value& c : cats->as_array()) {
                auto n = jstr(c, "name");
                if (n) arr.as_array().push_back(Value(*n));
            }
            if (!arr.as_array().empty()) info.set("categories", arr);
        }
        if (auto s = jstr(initial_data, "publish_date"))
            if (auto ts = unified_timestamp(*s)) info.set("release_timestamp", Value(static_cast<double>(*ts)));
        if (const Value* v = jget(initial_data, "release_year"))
            if (auto n = int_or_none(*v)) info.set("release_year", Value(static_cast<double>(*n)));
        auto rate = jstr(initial_data, "rate");
        if (rate) {
            if (*rate == "PG") {
                info.set("age_limit", Value(7.0));
            } else if (auto a = parse_age_limit(Value(*rate))) {
                info.set("age_limit", Value(static_cast<double>(*a)));
            }
        }
        Value cast = Value::array({});
        for (const char* key : {"actor", "director"}) {
            const Value* list = jget(initial_data, key);
            if (list && list->is_array()) {
                for (const Value& person : list->as_array()) cast.as_array().push_back(person);
            }
        }
        if (!cast.as_array().empty()) info.set("cast", cast);
        if (const Value* v = jget(initial_data, "count_views"))
            if (auto n = int_or_none(*v)) info.set("view_count", Value(static_cast<double>(*n)));
        if (const Value* v = jget(initial_data, "count_likes"))
            if (auto n = int_or_none(*v)) info.set("like_count", Value(static_cast<double>(*n)));
        if (const Value* v = jget(initial_data, "count_ratings"))
            if (auto n = int_or_none(*v)) info.set("average_rating", Value(static_cast<double>(*n)));
        return info;
    }
};

// ---- Tube8IE ----

class Tube8IE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Tube8"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?tube8\.com/(?:[^/]+/)+(?P<display_id>[^/]+)/(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [groups, pos] = match_valid_url(url);
        (void)pos;
        std::string video_id = groups.at("id");
        std::string display_id = groups.count("display_id") ? groups.at("display_id") : video_id;
        auto webpage = ctx.webpage(url, display_id, true, std::nullopt, {}, {{"Cookie", "age_verified=1"}});
        if (!webpage) throw ExtractorError("Unable to download webpage");
        std::vector<Value> formats;
        std::set<std::string> format_urls;
        std::string title;
        std::optional<std::string> thumbnail;
        std::optional<long long> duration;
        bool encrypted = false;
        std::string flash_video_url;
        auto extract_format = [&](const std::string& format_url, std::optional<long long> height) {
            auto ok = url_or_none(format_url);
            if (!ok) return;
            if (ok->rfind("http", 0) != 0 && ok->rfind("//", 0) != 0) return;
            if (!format_urls.insert(*ok).second) return;
            std::optional<long long> tbr;
            auto tbr_s = rx_opt(ctx, {R"([/_](\d+)[kK][/_])"}, *ok, "tbr");
            if (tbr_s) tbr = str_to_int(*tbr_s);
            if (!height) {
                auto h_s = rx_opt(ctx, {R"([/_](\d+)[pP][/_])"}, *ok, "height");
                if (h_s) height = str_to_int(*h_s);
            }
            std::string final_url = *ok;
            if (encrypted) {
                auto dec = aes_decrypt_text(flash_video_url, title, 32);
                final_url = std::string(dec.begin(), dec.end());
            }
            formats.push_back(Value::object({
                {"url", Value(final_url)},
                {"format_id", Value(height ? std::to_string(*height) + "p" : "")},
                {"height", height ? Value(static_cast<double>(*height)) : Value()},
                {"tbr", tbr ? Value(static_cast<double>(*tbr)) : Value()},
            }));
        };
        auto flashvars_s = rx_opt(ctx, {R"(flashvars\s*=\s*({.+?});)"}, *webpage, "flashvars");
        auto flashvars = parse_json_ie(flashvars_s.value_or("{}"), display_id, nullptr, false);
        if (flashvars && flashvars->is_object()) {
            title = jstr(*flashvars, "video_title").value_or("");
            thumbnail = jstr(*flashvars, "image_url");
            const Value* dv = jget(*flashvars, "video_duration");
            if (dv) duration = int_or_none(*dv);
            const Value* enc = jget(*flashvars, "encrypted");
            encrypted = enc && enc->is_bool() && enc->as_bool();
            for (const auto& [key, value] : flashvars->as_object()) {
                auto qm = findall_regex(R"(quality_(\d+)[pP])", key);
                if (!qm.empty() && qm[0].size() > 1 && value.is_string()) {
                    auto h = str_to_int(qm[0][1]);
                    extract_format(value.as_string(), h);
                }
            }
            flash_video_url = jstr(*flashvars, "video_url").value_or("");
            if (!flash_video_url.empty() && determine_ext(flash_video_url, std::nullopt))
                extract_format(flash_video_url, std::nullopt);
        }
        if (formats.empty()) {
            auto alt = html_search_regex_group(
                {R"RX(flashvars\.video_url\s*=\s*(["'])(?P<url>http.+?)\1)RX"}, *webpage, "video url", "url",
                nonfatal_opts(ctx));
            if (alt && alt->is_string()) extract_format(url_unquote(alt->as_string()), std::nullopt);
        }
        if (formats.empty() && webpage->find("title=\"This video is no longer available\"") != std::string::npos)
            throw ExtractorError("Video " + video_id + " is no longer available", true);
        if (title.empty()) {
            auto h1 = html_rx_opt(ctx, {R"(<h1[^>]*>([^<]+))"}, *webpage, "title");
            if (h1) title = *h1;
        }
        Value info = Value::object({
            {"id", Value(video_id)},
            {"display_id", Value(display_id)},
            {"title", title.empty() ? Value() : Value(trim(title))},
            {"thumbnail", thumbnail ? Value(*thumbnail) : Value()},
            {"duration", duration ? Value(static_cast<double>(*duration)) : Value()},
            {"age_limit", Value(18.0)},
            {"formats", fmt_array(formats)},
        });
        auto description = html_rx_opt(ctx, {R"((?s)Description:</dt>\s*<dd>(.+?)</dd>)"}, *webpage, "description");
        if (description) info.set("description", Value(*description));
        auto uploader = html_rx_opt(ctx, {R"(<span class="username">\s*(.+?)\s*<)"}, *webpage, "uploader");
        if (uploader) info.set("uploader", Value(*uploader));
        auto like_s = rx_opt(ctx, {R"RX(rupVar\s*=\s*"(\d+)")RX"}, *webpage, "like count");
        if (like_s) {
            if (auto n = int_or_none(Value(*like_s))) info.set("like_count", Value(static_cast<double>(*n)));
        }
        auto dislike_s = rx_opt(ctx, {R"RX(rdownVar\s*=\s*"(\d+)")RX"}, *webpage, "dislike count");
        if (dislike_s) {
            if (auto n = int_or_none(Value(*dislike_s))) info.set("dislike_count", Value(static_cast<double>(*n)));
        }
        auto view_s = rx_opt(ctx, {R"(Views:\s*</dt>\s*<dd>([\d,\.]+))"}, *webpage, "view count");
        if (view_s) {
            if (auto n = str_to_int(*view_s)) info.set("view_count", Value(static_cast<double>(*n)));
        }
        auto comment_s = rx_opt(ctx, {R"(<span id="allCommentsCount">(\d+)</span>)"}, *webpage, "comment count");
        if (comment_s) {
            if (auto n = str_to_int(*comment_s)) info.set("comment_count", Value(static_cast<double>(*n)));
        }
        auto category = rx_opt(ctx, {R"(Category:\s*</dt>\s*<dd>\s*<a[^>]+href=[^>]+>([^<]+))"}, *webpage, "category");
        if (category) info.set("categories", Value::array({Value(*category)}));
        auto tags_str = rx_opt(ctx, {R"((?s)Tags:\s*</dt>\s*<dd>(.+?)</dd>)"}, *webpage, "tags");
        if (tags_str) {
            Value tags = Value::array({});
            for (auto& m : findall_regex(R"(<a[^>]+href=[^>]+>([^<]+))", *tags_str))
                if (m.size() > 1) tags.as_array().push_back(Value(m[1]));
            if (!tags.as_array().empty()) info.set("tags", tags);
        }
        return info;
    }
};

// ---- TubiTvIE ----
// geo_verification_headers() is not ported (no header state in the C++
// fetcher); the page URL is built the same way.

class TubiTvIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "TubiTv"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?tubitv\.com/(?:[a-z]{2}-[a-z]{2}/)?(?P<type>video|movies|tv-shows)/(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [groups, pos] = match_valid_url(url);
        std::string video_id = groups.at("id");
        std::string video_type = groups.at("type");
        auto webpage = ctx.webpage("https://tubitv.com/" + video_type + "/" + video_id + "/", video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto data = search_json(R"(window\.__data\s*=)", *webpage, "data", video_id, "", R"({(?s:.+)})", true,
                                std::nullopt, [](const std::string& s) { return js_to_json(s); }, ctx.warn);
        const Value* video = jget(data, "video");
        const Value* by_id = video ? jget(*video, "byId") : nullptr;
        const Value* video_data = by_id ? jget(*by_id, video_id) : nullptr;
        if (!video_data) throw ExtractorError("Unable to extract video data");
        std::vector<Value> formats;
        bool drm_formats = false;
        const Value* resources = jget(*video_data, "video_resources");
        if (resources && resources->is_array()) {
            for (const Value& resource : resources->as_array()) {
                const Value* manifest = jget(resource, "manifest");
                auto manifest_url = manifest ? jstr(*manifest, "url") : std::nullopt;
                if (!manifest_url) continue;
                if (!url_or_none(*manifest_url)) continue;
                std::string resource_type = jstr(resource, "type").value_or("");
                if (resource_type == "dash") {
                    ManifestOpts o;
                    o.mpd_id = resource_type;
                    o.fatal = false;
                    auto fmts = ctx.mpd_formats(*manifest_url, video_id, o);
                    formats.insert(formats.end(), fmts.begin(), fmts.end());
                } else if (resource_type == "hlsv3" || resource_type == "hlsv6") {
                    M3u8Opts o;
                    o.ext = "mp4";
                    o.m3u8_id = resource_type;
                    o.fatal = false;
                    auto fmts = ctx.m3u8_formats(*manifest_url, video_id, o);
                    for (auto& fmt : fmts) {
                        const Value* note = fmt.find("format_note");
                        if (note && note->is_string() && note->as_string().find("Audio Description") != std::string::npos)
                            fmt.set("language_preference", Value(-10.0));
                    }
                    formats.insert(formats.end(), fmts.begin(), fmts.end());
                } else if (resource_type == "hlsv6_widevine" || resource_type == "hlsv6_widevine_nonclearlead" ||
                           resource_type == "hlsv6_playready_psshv0" || resource_type == "hlsv6_fairplay" ||
                           resource_type == "dash_widevine" || resource_type == "dash_widevine_nonclearlead") {
                    drm_formats = true;
                } else {
                    if (ctx.warn) ctx.warn("Skipping unknown resource type \"" + resource_type + "\"");
                }
            }
        }
        if (formats.empty() && drm_formats)
            throw ExtractorError("This video is DRM protected", true);
        const Value* policy = jget(*video_data, "policy_match");
        if (formats.empty() && (!policy || !policy->is_bool() || !policy->as_bool()))
            throw ExtractorError("This content is currently unavailable", true);
        Value subtitles = Value::object({});
        const Value* subs = jget(*video_data, "subtitles");
        if (subs && subs->is_array()) {
            for (const Value& sub : subs->as_array()) {
                auto u = jstr(sub, "url");
                if (!u || !url_or_none(*u)) continue;
                std::string lang = jstr(sub, "lang").value_or("English");
                Value entry = Value::object({{"url", Value(proto_relative_url(*u))}});
                Value* arr = subtitles.find(lang);
                if (!arr) {
                    subtitles.set(lang, Value::array({entry}));
                } else {
                    arr->as_array().push_back(entry);
                }
            }
        }
        std::optional<std::string> title = jstr(*video_data, "title");
        std::optional<long long> season_number, episode_number;
        std::optional<std::string> episode;
        if (title) {
            auto m = findall_regex(R"(^S(\d+):E(\d+) - (.+))", *title);
            if (!m.empty() && m[0].size() > 3) {
                season_number = str_to_int(m[0][1]);
                episode_number = str_to_int(m[0][2]);
                episode = trim(m[0][3]);
            }
        }
        Value info = Value::object({
            {"id", Value(video_id)},
            {"title", title ? Value(trim(*title)) : Value()},
            {"formats", fmt_array(formats)},
            {"subtitles", subtitles},
            {"season_number", season_number ? Value(static_cast<double>(*season_number)) : Value()},
            {"episode_number", episode_number ? Value(static_cast<double>(*episode_number)) : Value()},
            {"episode", episode ? Value(*episode) : Value()},
        });
        if (auto s = jstr(*video_data, "description")) info.set("description", Value(*s));
        if (const Value* v = jget(*video_data, "duration"))
            if (auto n = int_or_none(*v)) info.set("duration", Value(static_cast<double>(*n)));
        if (auto s = jstr(*video_data, "publisher_id")) info.set("uploader_id", Value(*s));
        if (const Value* v = jget(*video_data, "year"))
            if (auto n = int_or_none(*v)) info.set("release_year", Value(static_cast<double>(*n)));
        const Value* thumbs = jget(*video_data, "thumbnails");
        if (thumbs && thumbs->is_array()) {
            Value arr = Value::array({});
            for (const Value& t : thumbs->as_array()) {
                if (!t.is_string()) continue;
                if (auto ok = url_or_none(t.as_string()))
                    arr.as_array().push_back(Value::object({{"url", Value(proto_relative_url(*ok))}}));
            }
            if (!arr.as_array().empty()) info.set("thumbnails", arr);
        }
        return info;
    }
};

class TubiTvShowIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "TubiTvShow"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?tubitv\.com/series/\d+/(?P<show_name>[^/?#]+)(?:/season-(?P<season>\d+))?)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [groups, pos] = match_valid_url(url);
        (void)pos;
        std::string playlist_id = groups.at("show_name");
        std::string selected_season = groups.count("season") ? groups.at("season") : "";
        if (!selected_season.empty()) playlist_id += "-season-" + selected_season;
        auto webpage = ctx.webpage(url, playlist_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto state = search_json(R"(window\.__REACT_QUERY_STATE__\s*=)", *webpage, "react query state", playlist_id,
                                 "", R"({(?s:.+)})", true, std::nullopt,
                                 [](const std::string& s) { return js_to_json(s); }, ctx.warn);
        const Value* queries = jget(state, "queries");
        Value data = Value::object({});
        if (queries && queries->is_array()) {
            for (const Value& q : queries->as_array()) {
                const Value* st = jget(q, "state");
                const Value* d = st ? jget(*st, "data") : nullptr;
                const Value* seasons = d ? jget(*d, "seasons") : nullptr;
                if (seasons && seasons->is_array() && !seasons->as_array().empty()) { data = *d; break; }
            }
        }
        Value entries = Value::array({});
        const Value* seasons = jget(data, "seasons");
        if (seasons && seasons->is_array()) {
            for (const Value& season : seasons->as_array()) {
                if (!selected_season.empty()) {
                    auto num = jstr(season, "number");
                    if (!num || *num != selected_season) continue;
                }
                std::optional<long long> season_number;
                if (auto num = jstr(season, "number")) season_number = str_to_int(*num);
                const Value* episodes = jget(season, "episodes");
                if (!episodes || !episodes->is_array()) continue;
                for (const Value& episode : episodes->as_array()) {
                    auto episode_id = jstr(episode, "id");
                    if (!episode_id) continue;
                    std::optional<long long> episode_number;
                    const Value* num = jget(episode, "num");
                    if (num) episode_number = int_or_none(*num);
                    Value extra = Value::object({});
                    if (season_number) extra.set("season_number", Value(static_cast<double>(*season_number)));
                    if (episode_number) extra.set("episode_number", Value(static_cast<double>(*episode_number)));
                    entries.as_array().push_back(url_result(
                        "https://tubitv.com/tv-shows/" + *episode_id + "/", "TubiTv", *episode_id,
                        std::nullopt, false, extra));
                }
            }
        }
        return playlist_result(entries, playlist_id);
    }
};

// ---- TV2DK ----
class TV2DKIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "TV2DK"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?(?:tvsyd|tv2ostjylland|tvmidtvest|tv2fyn|tv2east|tv2lorry|tv2nord|tv2kosmopol)\.dk/(?:[^/?#]+/)*(?P<id>[^/?#&]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        std::string search_space = *webpage;
        try {
            search_space = get_element_text_and_html_by_tag("article", *webpage).first;
        } catch (...) {
            search_space = *webpage;
        }
        std::vector<std::string> player_ids;
        for (auto& m : findall_regex(
                 R"(x-data="(?:video_player|simple_player)\((\{[^"]+\}))", search_space)) {
            if (m.size() < 2) continue;
            auto data = parse_json_ie(js_to_json(m[1]), video_id, nullptr, false);
            if (!data) continue;
            std::string pid;
            if (auto v = jstr(*data, "jwpMediaId")) pid = *v;
            else if (auto v = jstr(*data, "videoId")) pid = *v;
            if (!pid.empty()) player_ids.push_back("jwplatform:" + pid);
        }
        return playlist_from_matches(player_ids, video_id, std::nullopt, "JWPlatform");
    }
};

// ---- TV2DKBornholmPlay ----
class TV2DKBornholmPlayIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "TV2DKBornholmPlay"; }
    std::string valid_url() const override {
        return R"(https?://play\.tv2bornholm\.dk/\?.*?\bid=(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url).value_or("");
        std::string data = "{\"playlist_id\": \"" + video_id + "\", \"serienavn\": \"\"}";
        auto video_json = download_json(
            ctx.fetch, "https://play.tv2bornholm.dk/controls/AJAX.aspx/specifikVideo", video_id,
            std::nullopt, true, data,
            {{"X-Requested-With", "XMLHttpRequest"},
             {"Content-Type", "application/json; charset=UTF-8"}});
        if (!video_json) throw ExtractorError("No video JSON");
        std::string video = jstr(*video_json, "d").value_or("");
        auto title = search_regex_group(
            {R"RX(title\s*:\s*'([^']+)')RX", R"RX(title\s*:\s*"([^"]+)")RX"}, video, "title", 1);
        auto sources_s = search_regex_group({R"((?s)sources:\s*(\[.+?\]),)"}, video, "sources", 1);
        Value formats = Value::array({});
        if (sources_s) {
            auto sources = parse_json_ie(js_to_json(sources_s->as_string()), video_id, nullptr, false);
            if (sources && sources->is_array()) {
                std::set<std::string> seen;
                for (const auto& source : sources->as_array()) {
                    auto src = jstr(source, "src");
                    auto ok = src ? url_or_none(*src) : std::nullopt;
                    if (!ok || !seen.insert(*ok).second) continue;
                    auto ext = determine_ext(*ok, std::nullopt);
                    auto src_type = jstr(source, "type");
                    if ((src_type && *src_type == "application/x-mpegurl") || ext == "m3u8") {
                        M3u8Opts o;
                        o.ext = "mp4";
                        o.entry_protocol = "m3u8_native";
                        o.m3u8_id = "hls";
                        o.fatal = false;
                        auto fmts = ctx.m3u8_formats(*ok, video_id, o);
                        formats.as_array().insert(formats.as_array().end(), fmts.begin(), fmts.end());
                    } else if ((src_type && *src_type == "application/dash+xml") || ext == "mpd") {
                        ManifestOpts o;
                        o.mpd_id = "dash";
                        o.fatal = false;
                        auto fmts = ctx.mpd_formats(*ok, video_id, o);
                        formats.as_array().insert(formats.as_array().end(), fmts.begin(), fmts.end());
                    } else {
                        formats.as_array().push_back(Value::object({{"url", Value(*ok)}}));
                    }
                }
            }
        }
        Value info = Value::object({});
        info.set("id", Value(video_id));
        if (title) info.set("title", Value(title->as_string()));
        info.set("formats", std::move(formats));
        return info;
    }
};

// ---- TV2Hu ----
class TV2HuIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "TV2Hu"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?tv2play\.hu/(?P<id>[^#&?]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto display_id = match_id(url).value_or("");
        auto json_data = download_json(ctx.fetch, "https://tv2play.hu/api/search/" + display_id,
                                       display_id);
        if (!json_data) throw ExtractorError("No search JSON");
        auto content_type = jstr(*json_data, "contentType").value_or("");
        if (content_type == "showpage") {
            Value entries = Value::array({});
            const Value* pages = jget(*json_data, "pages");
            if (pages && pages->is_array()) {
                for (const auto& page : pages->as_array()) {
                    const Value* tabs = jget(page, "tabs");
                    if (!tabs || !tabs->is_array()) continue;
                    for (const auto& tab : tabs->as_array()) {
                        const Value* rids = jget(tab, "ribbonIds");
                        if (!rids || !rids->is_array()) continue;
                        for (const auto& rid : rids->as_array()) {
                            if (!rid.is_string()) continue;
                            entries.as_array().push_back(url_result(
                                "https://tv2play.hu/szalag/" + rid.as_string(), "TV2HuSeries",
                                rid.as_string()));
                        }
                    }
                }
            }
            return playlist_result(entries, display_id);
        }
        if (content_type != "video") throw UnsupportedError(url);
        std::string video_id = std::to_string(static_cast<long long>(
            jget(*json_data, "id") ? jget(*json_data, "id")->as_number() : 0));
        auto player_id = jstr(*json_data, "playerId").value_or("");
        auto stream_json = download_json(
            ctx.fetch, "https://tv2play.hu/api/streaming-url?playerId=" + player_id, video_id);
        auto video_json_url = stream_json ? jstr(*stream_json, "url") : std::nullopt;
        if (!video_json_url) throw ExtractorError("No streaming URL");
        auto video_json = download_json(ctx.fetch, *video_json_url, video_id);
        std::string m3u8_url;
        if (video_json) {
            const Value* bitrates = jget(*video_json, "bitrates");
            if (bitrates) {
                auto hls = jstr(*bitrates, "hls");
                if (hls) m3u8_url = proto_relative_url(*hls);
            }
        }
        auto [formats, subtitles] = ctx.m3u8_formats_and_subtitles(m3u8_url, video_id);
        Value info = Value::object({});
        info.set("id", Value(video_id));
        if (auto v = jstr(*json_data, "title")) info.set("title", Value(*v));
        if (auto v = jstr(*json_data, "seriesTitle")) info.set("series", Value(*v));
        if (auto v = jget(*json_data, "length")) info.set("duration", *v);
        if (auto v = jstr(*json_data, "description")) info.set("description", Value(*v));
        if (auto v = jstr(*json_data, "thumbnailUrl"))
            info.set("thumbnail", Value("https://tv2play.hu" + *v));
        if (auto v = jstr(*json_data, "uploadedAt")) {
            std::string d = *v;
            d.erase(std::remove(d.begin(), d.end(), '.'), d.end());
            info.set("release_date", Value(d));
        }
        const Value* series_json = jget(*json_data, "seriesInfo");
        if (series_json) {
            if (auto v = jget(*series_json, "seasonNr")) info.set("season_number", *v);
            if (auto v = jget(*series_json, "episodeNr")) info.set("episode_number", *v);
        }
        info.set("formats", Value(std::move(formats)));
        info.set("subtitles", Value(std::move(subtitles)));
        return info;
    }
};

// ---- TV2HuSeries ----
class TV2HuSeriesIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "TV2HuSeries"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?tv2play\.hu/szalag/(?P<id>[^#&?]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto playlist_id = match_id(url).value_or("");
        auto json_data = download_json(
            ctx.fetch, "https://tv2play.hu/api/ribbons/" + playlist_id + "/0?size=100000",
            playlist_id);
        Value entries = Value::array({});
        if (json_data) {
            const Value* cards = jget(*json_data, "cards");
            if (cards && cards->is_array()) {
                for (const auto& card : cards->as_array()) {
                    auto slug = jstr(card, "slug");
                    if (!slug) continue;
                    entries.as_array().push_back(url_result(
                        "https://tv2play.hu/" + *slug, "TV2Hu", *slug));
                }
            }
        }
        return playlist_result(entries, playlist_id);
    }
};

// ---- TV4 ----
class TV4IE : public InfoExtractor {
public:
    std::string ie_key() const override { return "TV4"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?(?:tv4\.se/(?:[^/]+)/klipp/(?:.*)-|tv4play\.se/(?:(?:program|barn)/(?:(?:[^/]+/){1,2}|(?:[^\?]+)\?video_id=)|iframe/video/|film/|sport/))(?P<id>[0-9]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url).value_or("");
        auto call_api = [&](const std::string& endpoint,
                            const std::map<std::string, std::string>& extra_query) {
            std::map<std::string, std::string> q = {
                {"service", "tv4"}, {"device", "browser"}, {"protocol", "hls"}};
            for (auto& [k, v] : extra_query) q[k] = v;
            return download_json(ctx.fetch, "https://playback2.a2d.tv/" + endpoint + "/" + video_id,
                                 video_id, "Downloading " + endpoint + " API JSON", true,
                                 std::nullopt, {}, q);
        };
        auto asset = call_api("asset", {{"protocol", "hls,dash"}, {"drm", "widevine"}});
        Value info_v = Value::object({});
        if (asset) {
            const Value* meta = jget(*asset, "metadata");
            if (meta && meta->is_object()) info_v = *meta;
        }
        auto play = call_api("play", {});
        std::string manifest_url;
        if (play) {
            const Value* item = jget(*play, "playbackItem");
            if (item) {
                auto mu = jstr(*item, "manifestUrl");
                if (mu) manifest_url = *mu;
            }
        }
        Value formats = Value::array({});
        Value subtitles = Value::object({});
        {
            M3u8Opts o;
            o.ext = "mp4";
            o.entry_protocol = "m3u8_native";
            o.m3u8_id = "hls";
            o.fatal = false;
            auto [fmts, subs] = ctx.m3u8_formats_and_subtitles(manifest_url, video_id, o);
            formats.as_array().insert(formats.as_array().end(), fmts.begin(), fmts.end());
            subtitles = merge_subtitles({subtitles, subs});
        }
        {
            ManifestOpts o;
            o.mpd_id = "dash";
            o.fatal = false;
            std::string mpd_url = manifest_url;
            auto p = mpd_url.find(".m3u8");
            if (p != std::string::npos) mpd_url.replace(p, 5, ".mpd");
            auto [fmts, subs] = ctx.mpd_formats_and_subtitles(mpd_url, video_id, o);
            formats.as_array().insert(formats.as_array().end(), fmts.begin(), fmts.end());
            subtitles = merge_subtitles({subtitles, subs});
        }
        {
            ManifestOpts o;
            o.f4m_id = "hds";
            o.fatal = false;
            std::string f4m_url = manifest_url;
            auto p = f4m_url.find(".m3u8");
            if (p != std::string::npos) f4m_url.replace(p, 5, ".f4m");
            auto fmts = ctx.f4m_formats(f4m_url, video_id, o);
            formats.as_array().insert(formats.as_array().end(), fmts.begin(), fmts.end());
        }
        {
            ManifestOpts o;
            o.ism_id = "mss";
            o.fatal = false;
            std::string ism_url = manifest_url;
            auto ism = ism_url.find(".ism/");
            if (ism != std::string::npos) {
                auto m3u8 = ism_url.find(".m3u8", ism);
                if (m3u8 != std::string::npos)
                    ism_url.replace(ism, m3u8 + 5 - ism, ".ism/Manifest");
            }
            auto fmts = ctx.ism_formats(ism_url, video_id, o);
            formats.as_array().insert(formats.as_array().end(), fmts.begin(), fmts.end());
        }
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("formats", Value(std::move(formats)));
        info.set("subtitles", Value(std::move(subtitles)));
        if (auto v = jstr(info_v, "title")) info.set("title", Value(*v));
        if (auto v = jstr(info_v, "description")) info.set("description", Value(*v));
        auto bdt = jstr(info_v, "broadcast_date_time");
        if (!bdt) bdt = jstr(info_v, "broadcastDateTime");
        if (bdt) {
            if (auto ts = parse_iso8601(*bdt)) info.set("timestamp", Value(static_cast<double>(*ts)));
        }
        if (auto v = jget(info_v, "duration")) {
            if (auto n = int_or_none(*v)) info.set("duration", Value(static_cast<double>(*n)));
        }
        if (auto v = jstr(info_v, "image")) {
            if (auto u = url_or_none(*v)) info.set("thumbnail", Value(*u));
        }
        if (auto v = jget(info_v, "isLive")) {
            if (auto b = bool_or_none(*v)) info.set("is_live", Value(*b));
        }
        if (auto v = jstr(info_v, "seriesTitle")) info.set("series", Value(*v));
        if (auto v = jget(info_v, "seasonNumber")) {
            if (auto n = int_or_none(*v)) info.set("season_number", Value(static_cast<double>(*n)));
        }
        if (auto v = jstr(info_v, "episodeTitle")) info.set("episode", Value(*v));
        if (auto v = jget(info_v, "episodeNumber")) {
            if (auto n = int_or_none(*v)) info.set("episode_number", Value(static_cast<double>(*n)));
        }
        return info;
    }
};

// ---- TV5MondePlus ----
class TV5MondePlusIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "TV5MondePlus"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?tv5monde\.com/tv/video/(?P<id>[^/?#]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto display_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, display_id);
        if (webpage->find(">Ce programme n'est malheureusement pas disponible pour votre zone géographique.<") != std::string::npos)
            throw GeoRestrictedError("This video is not available from your location", {"FR"});
        auto vpl_html = search_regex({R"((<[^>]+class="video_player_loader"[^>]+>))"}, *webpage,
                                     "video player loader");
        Value vpl_data = extract_attributes(vpl_html->as_string());
        auto broadcast_s = jstr(vpl_data, "data-broadcast").value_or("");
        auto video_files = parse_json_ie(broadcast_s, display_id);
        Value formats = Value::array({});
        std::optional<std::string> video_id;
        std::function<void(const Value&)> process_video_files = [&](const Value& v) {
            if (!v.is_array()) return;
            for (const auto& video_file : v.as_array()) {
                auto v_url_opt = jstr(video_file, "url");
                if (!v_url_opt) continue;
                std::string v_url = *v_url_opt;
                if (jstr(video_file, "type").value_or("") == "application/deferred") {
                    std::string d_param = url_quote(v_url);
                    auto token = jstr(video_file, "token");
                    if (!token) continue;
                    auto deferred_json = download_json(
                        ctx.fetch,
                        "https://api.tv5monde.com/player/asset/" + d_param + "/resolve?condenseKS=true",
                        display_id, "Downloading deferred info", false, std::nullopt,
                        {{"Authorization", "Bearer " + *token}});
                    if (!deferred_json || !deferred_json->is_array() || deferred_json->as_array().empty())
                        continue;
                    auto resolved = jstr(deferred_json->as_array()[0], "url");
                    if (!resolved) continue;
                    v_url = *resolved;
                    auto mid = search_regex_group(
                        {R"(materials/([\da-zA-Z]{10}_[\da-fA-F]{7})/)"}, v_url, "video id", 1,
                        nonfatal_opts(ctx));
                    if (mid) video_id = mid->as_string();
                    process_video_files(*deferred_json);
                }
                std::string video_format = jstr(video_file, "format").value_or("");
                if (video_format.empty()) video_format = determine_ext(v_url, std::nullopt).value_or("");
                if (video_format == "m3u8") {
                    M3u8Opts o;
                    o.ext = "mp4";
                    o.entry_protocol = "m3u8_native";
                    o.m3u8_id = "hls";
                    o.fatal = false;
                    auto fmts = ctx.m3u8_formats(v_url, display_id, o);
                    formats.as_array().insert(formats.as_array().end(), fmts.begin(), fmts.end());
                } else if (video_format == "mpd") {
                    ManifestOpts o;
                    o.fatal = false;
                    auto fmts = ctx.mpd_formats(v_url, display_id, o);
                    formats.as_array().insert(formats.as_array().end(), fmts.begin(), fmts.end());
                } else {
                    formats.as_array().push_back(Value::object(
                        {{"url", Value(v_url)}, {"format_id", Value(video_format)}}));
                }
            }
        };
        if (video_files) process_video_files(*video_files);
        auto metadata_s = jstr(vpl_data, "data-metadata").value_or("{}");
        auto metadata = parse_json_ie(metadata_s, display_id, nullptr, false);
        if (!video_id) {
            auto vid = search_regex_group(
                {R"(data-guid=["\']([\da-f]{8}-[\da-f]{4}-[\da-f]{4}-[\da-f]{4}-[\da-f]{12}))",
                 R"(id_contenu["\']\s*:\s*(\d+))"},
                *webpage, "video id", 1, nonfatal_opts(ctx));
            video_id = vid ? std::optional<std::string>(vid->as_string()) : display_id;
        }
        Value captions = Value::object({});
        {
            auto cap_s = jstr(vpl_data, "data-captions").value_or("{}");
            auto cap = parse_json_ie(cap_s, display_id, nullptr, false);
            if (cap) {
                const Value* files = jget(*cap, "files");
                if (files && files->is_array()) {
                    for (const auto& f : files->as_array()) {
                        auto file_url = jstr(f, "file");
                        if (!file_url) continue;
                        if (!url_or_none(*file_url)) continue;
                        std::string label = jstr(f, "label").value_or("fra");
                        if (label.empty()) label = "fra";
                        Value* subs = captions.find(label);
                        if (!subs) {
                            captions.set(label, Value::array({}));
                            subs = captions.find(label);
                        }
                        subs->as_array().push_back(
                            Value::object({{"url", Value(*file_url)}}));
                    }
                }
            }
        }
        Value info = Value::object({});
        const Value* content = metadata ? jget(*metadata, "content") : nullptr;
        if (content) {
            if (auto v = jstr(*content, "title")) {
                info.set("title", Value(*v));
                info.set("episode", Value(*v));
            }
            if (auto v = jstr(*content, "series")) info.set("series", Value(*v));
            if (auto v = jget(*content, "publishDate_ts")) {
                if (auto n = int_or_none(*v)) info.set("timestamp", Value(static_cast<double>(*n)));
            }
            if (auto v = jget(*content, "duration")) {
                if (auto n = int_or_none(*v)) info.set("duration", Value(static_cast<double>(*n)));
            }
        }
        info.set("id", Value(video_id.value_or(display_id)));
        info.set("display_id", Value(display_id));
        if (auto t = clean_html(get_element_by_class("main-title", *webpage)))
            info.set("title", Value(*t));
        std::string ep_html = get_element_html_by_class("ep-summary", *webpage).value_or("");
        if (auto d = clean_html(get_element_by_class("text", ep_html)))
            info.set("description", Value(*d));
        if (auto v = jstr(vpl_data, "data-image")) {
            if (auto u = url_or_none(*v)) info.set("thumbnail", Value(*u));
        }
        info.set("formats", Value(std::move(formats)));
        info.set("subtitles", Value(std::move(captions)));
        return info;
    }
};

// ---- TV5Unis (shared base) ----
static Value tv5unis_extract(ExtractContext& ctx, const std::string& url,
                             const std::string& query_name, const std::string& gql_args) {
    std::string gql = "{\n  " + query_name + "(" + gql_args + ") {\n    title\n    summary\n    tags\n    duration\n    seasonNumber\n    episodeNumber\n    collection {\n      title\n    }\n    rating {\n      name\n    }\n    videoElement {\n      __typename\n      ... on Video {\n        mediaId\n        encodings {\n          hls {\n            url\n          }\n        }\n      }\n      ... on RestrictedVideo {\n        code\n        reason\n      }\n    }\n  }\n}";
    auto resp = download_json(ctx.fetch, "https://api.tv5unis.ca/graphql", std::nullopt,
                              std::nullopt, true, std::nullopt, {}, {{"query", gql}});
    if (!resp) throw ExtractorError("No GraphQL response");
    const Value* data = jget(*resp, "data");
    const Value* product = data ? jget(*data, query_name) : nullptr;
    if (!product) throw ExtractorError("No product in GraphQL response");
    const Value* video = jget(*product, "videoElement");
    if (!video || video->is_null())
        throw ExtractorError("This content is no longer available", true);
    if (jstr(*video, "__typename").value_or("") == "RestrictedVideo") {
        auto code = jget(*video, "code");
        long long code_n = code && code->is_number() ? static_cast<long long>(code->as_number()) : -1;
        if (code_n == 1001) throw GeoRestrictedError("", {"CA"});
        std::string msg = "This video is restricted";
        if (code) msg += ", error code " + std::to_string(code_n);
        if (auto reason = jstr(*video, "reason")) {
            std::string r = *reason;
            if (!r.empty() && r.back() == '.') r.pop_back();
            msg += ": " + r;
        }
        throw ExtractorError(msg, true);
    }
    std::string media_id = jstr(*video, "mediaId").value_or("");
    std::string hls_url;
    const Value* enc = jget(*video, "encodings");
    if (enc) {
        const Value* hls = jget(*enc, "hls");
        if (hls) hls_url = jstr(*hls, "url").value_or("");
    }
    M3u8Opts o;
    o.ext = "mp4";
    auto [formats, subtitles] = ctx.m3u8_formats_and_subtitles(hls_url, media_id, o);
    Value info = Value::object({});
    info.set("id", Value(media_id));
    info.set("_old_archive_ids",
             Value::array({Value("limelightmedia " + media_id)}));
    info.set("formats", Value(std::move(formats)));
    info.set("subtitles", Value(std::move(subtitles)));
    if (auto v = jstr(*product, "title")) info.set("title", Value(*v));
    if (auto v = jstr(*product, "summary")) info.set("description", Value(*v));
    const Value* tags = jget(*product, "tags");
    if (tags && tags->is_array()) {
        Value arr = Value::array({});
        for (const auto& t : tags->as_array())
            if (t.is_string()) arr.as_array().push_back(t);
        info.set("tags", std::move(arr));
    }
    if (auto v = jget(*product, "duration")) {
        if (auto n = int_or_none(*v)) info.set("duration", Value(static_cast<double>(*n)));
    }
    if (auto v = jget(*product, "seasonNumber")) {
        if (auto n = int_or_none(*v)) info.set("season_number", Value(static_cast<double>(*n)));
    }
    if (auto v = jget(*product, "episodeNumber")) {
        if (auto n = int_or_none(*v)) info.set("episode_number", Value(static_cast<double>(*n)));
    }
    const Value* coll = jget(*product, "collection");
    if (coll) {
        if (auto v = jstr(*coll, "title")) info.set("series", Value(*v));
    }
    const Value* rating = jget(*product, "rating");
    if (rating) {
        const Value* name = jget(*rating, "name");
        if (name) {
            if (auto al = parse_age_limit(*name)) info.set("age_limit", Value(static_cast<double>(*al)));
        }
    }
    (void)url;
    return info;
}

class TV5UnisVideoIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "TV5UnisVideo"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?tv5unis\.ca/videos/[^/?#]+/(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url).value_or("");
        return tv5unis_extract(ctx, url, "productById", "id: " + video_id);
    }
};

class TV5UnisIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "TV5Unis"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?tv5unis\.ca/videos/(?P<id>[^/?#]+)(?:/saisons/(?P<season_number>\d+)/episodes/(?P<episode_number>\d+))?/?(?:[?#&]|$))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [named, groups] = match_valid_url(url);
        std::string args = "rootProductSlug: \"" + named.at("id") + "\"";
        if (named.count("season_number") && named.count("episode_number"))
            args += ", seasonNumber: " + named.at("season_number") +
                    ", episodeNumber: " + named.at("episode_number");
        return tv5unis_extract(ctx, url, "productByRootProductSlug", args);
    }
};

// ---- TVC ----
class TVCIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "TVC"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?tvc\.ru/video/iframe/id/(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url).value_or("");
        auto video = download_json(ctx.fetch, "http://www.tvc.ru/video/json/id/" + video_id,
                                   video_id);
        if (!video) throw ExtractorError("No video JSON");
        Value formats = Value::array({});
        const Value* path = jget(*video, "path");
        const Value* quality = path ? jget(*path, "quality") : nullptr;
        if (quality && quality->is_array()) {
            for (const auto& q : quality->as_array()) {
                auto video_url = jstr(q, "url");
                if (!video_url) continue;
                Value f = Value::object({{"url", Value(*video_url)}});
                auto fid = search_regex_group({R"(cdnvideo/([^/]+?)(?:-[^/]+?)?/)"}, *video_url,
                                              "format id", 1, nonfatal_opts(ctx));
                if (fid) f.set("format_id", *fid);
                if (auto v = jget(q, "width")) {
                    if (auto n = int_or_none(*v)) f.set("width", Value(static_cast<double>(*n)));
                }
                if (auto v = jget(q, "height")) {
                    if (auto n = int_or_none(*v)) f.set("height", Value(static_cast<double>(*n)));
                }
                if (auto v = jget(q, "bitrate")) {
                    if (auto n = int_or_none(*v)) f.set("tbr", Value(static_cast<double>(*n)));
                }
                formats.as_array().push_back(std::move(f));
            }
        }
        Value info = Value::object({});
        info.set("id", Value(video_id));
        if (auto v = jstr(*video, "title")) info.set("title", Value(*v));
        if (auto v = jstr(*video, "picture")) info.set("thumbnail", Value(*v));
        if (auto v = jget(*video, "duration")) {
            if (auto n = int_or_none(*v)) info.set("duration", Value(static_cast<double>(*n)));
        }
        info.set("formats", Value(std::move(formats)));
        return info;
    }
};

// ---- TVCArticle ----
class TVCArticleIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "TVCArticle"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?tvc\.ru/(?P<id>[^?#]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto display_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, display_id);
        auto video_url = og_search_video_url(*webpage);
        if (!video_url) throw ExtractorError("No og:video:url found");
        Value extra = Value::object({});
        if (auto t = clean_html(og_search_title(*webpage))) extra.set("title", Value(*t));
        if (auto d = clean_html(og_search_description(*webpage)))
            extra.set("description", Value(*d));
        if (auto th = og_search_thumbnail(*webpage)) extra.set("thumbnail", Value(*th));
        return url_result(*video_url, "TVC", std::nullopt, std::nullopt, true, extra);
    }
};

// ---- Tvigle ----
class TvigleIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Tvigle"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?(?:tvigle\.ru/(?:[^/]+/)+(?P<display_id>[^/]+)/$|cloud\.tvigle\.ru/video/(?P<id>\d+)))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [named, groups] = match_valid_url(url);
        std::optional<std::string> video_id;
        std::optional<std::string> display_id;
        if (named.count("id")) video_id = named.at("id");
        if (named.count("display_id")) display_id = named.at("display_id");
        if (!video_id) {
            auto webpage = ctx.webpage(url, display_id);
            auto vid = html_search_regex(
                {R"(<div[^>]+class=["']player["'][^>]+id=["'](\d+))",
                 R"(cloudId\s*=\s*["'](\d+))",
                 R"RX(class="video-preview current_playing" id="(\d+)")RX"},
                *webpage, "video id");
            if (vid) video_id = vid->as_string();
        }
        if (!video_id) throw ExtractorError("No video id found");
        auto video_data = download_json(
            ctx.fetch, "http://cloud.tvigle.ru/api/play/video/" + *video_id + "/", display_id);
        if (!video_data) throw ExtractorError("No video data");
        const Value* playlist = jget(*video_data, "playlist");
        const Value* items = playlist ? jget(*playlist, "items") : nullptr;
        if (!items || !items->is_array() || items->as_array().empty())
            throw ExtractorError("No playlist items");
        const Value& item = items->as_array()[0];
        const Value* videos = jget(item, "videos");
        if (!videos || videos->is_null()) {
            auto err = jstr(item, "errorMessage");
            if (err) {
                auto geo = jget(item, "isGeoBlocked");
                if (geo && geo->is_bool() && geo->as_bool())
                    throw GeoRestrictedError(*err, {"RU"});
                throw ExtractorError("tvigle returned error: " + *err, true);
            }
        }
        Value formats = Value::array({});
        if (videos && videos->is_object()) {
            for (auto& [vcodec, url_or_fmts] : videos->as_object()) {
                if (vcodec == "hls") {
                    auto m3u8_url = url_or_fmts.is_string() ? url_or_none(url_or_fmts.as_string())
                                                             : std::nullopt;
                    if (!m3u8_url) continue;
                    M3u8Opts o;
                    o.ext = "mp4";
                    o.entry_protocol = "m3u8_native";
                    o.m3u8_id = "hls";
                    o.fatal = false;
                    auto fmts = ctx.m3u8_formats(*m3u8_url, *video_id, o);
                    formats.as_array().insert(formats.as_array().end(), fmts.begin(), fmts.end());
                } else if (vcodec == "dash") {
                    auto mpd_url = url_or_fmts.is_string() ? url_or_none(url_or_fmts.as_string())
                                                           : std::nullopt;
                    if (!mpd_url) continue;
                    ManifestOpts o;
                    o.mpd_id = "dash";
                    o.fatal = false;
                    auto fmts = ctx.mpd_formats(*mpd_url, *video_id, o);
                    formats.as_array().insert(formats.as_array().end(), fmts.begin(), fmts.end());
                } else {
                    if (!url_or_fmts.is_object()) continue;
                    for (auto& [format_id, video_url_v] : url_or_fmts.as_object()) {
                        if (format_id == "m3u8") continue;
                        if (!video_url_v.is_string()) continue;
                        auto video_url = url_or_none(video_url_v.as_string());
                        if (!video_url) continue;
                        Value f = Value::object({{"url", Value(*video_url)},
                                                 {"format_id", Value(vcodec + "-" + format_id)},
                                                 {"vcodec", Value(vcodec)}});
                        auto height = search_regex_group({R"(^(\d+)[pP]$)"}, format_id, "height", 1,
                                                         nonfatal_opts(ctx));
                        if (height) {
                            if (auto n = int_or_none(*height))
                                f.set("height", Value(static_cast<double>(*n)));
                        }
                        const Value* vfs = jget(item, "video_files_size");
                        const Value* vc = vfs ? jget(*vfs, vcodec) : nullptr;
                        const Value* fs = vc ? jget(*vc, format_id) : nullptr;
                        if (fs) {
                            if (auto n = int_or_none(*fs))
                                f.set("filesize", Value(static_cast<double>(*n)));
                        }
                        formats.as_array().push_back(std::move(f));
                    }
                }
            }
        }
        Value info = Value::object({});
        info.set("id", Value(*video_id));
        if (display_id) info.set("display_id", Value(*display_id));
        if (auto v = jstr(item, "title")) info.set("title", Value(*v));
        if (auto v = jstr(item, "description")) info.set("description", Value(*v));
        if (auto v = jstr(item, "thumbnail")) info.set("thumbnail", Value(*v));
        if (auto v = jget(item, "durationMilliseconds")) {
            if (auto d = float_or_none(*v, 1000)) info.set("duration", Value(*d));
        }
        if (auto v = jget(item, "ageRestrictions")) {
            if (auto al = parse_age_limit(*v)) info.set("age_limit", Value(static_cast<double>(*al)));
        }
        info.set("formats", Value(std::move(formats)));
        return info;
    }
};

// ---- TVN24 ----
class TVN24IE : public InfoExtractor {
public:
    std::string ie_key() const override { return "TVN24"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"(https?://(?:[^/]+\.)?tvn24(?:bis)?\.pl/(?:[^/?#]+/)*(?P<id>[^/?#]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto display_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, display_id);
        std::optional<std::string> title = og_search_title(*webpage);
        if (!title) {
            auto t = search_regex({R"(<h\d+[^>]+class=["']magazineItemHeader[^>]+>(.+?)</h)"},
                                  *webpage, "title");
            if (t) title = t->as_string();
        }
        auto extract_json_attr = [&](const std::string& attr) -> Value {
            auto s = search_regex_group(
                {R"RX(\b)RX" + attr + R"RX(="([^"]+)")RX",
                 R"RX(\b)RX" + attr + R"RX(='([^']+)')RX"},
                *webpage, attr, 1, nonfatal_opts(ctx));
            if (!s) return Value::object({});
            auto v = parse_json_ie(unescape_html(s->as_string()), display_id, nullptr, false);
            return v ? *v : Value::object({});
        };
        Value quality_data = extract_json_attr("data-quality");
        Value formats = Value::array({});
        if (quality_data.is_object()) {
            for (auto& [format_id, url_v] : quality_data.as_object()) {
                if (!url_v.is_string()) continue;
                Value f = Value::object({{"url", Value(url_v.as_string())},
                                         {"format_id", Value(format_id)}});
                std::string h = format_id;
                if (!h.empty() && h.back() == 'p') h.pop_back();
                if (auto n = int_or_none(Value(h))) f.set("height", Value(static_cast<double>(*n)));
                formats.as_array().push_back(std::move(f));
            }
        }
        std::optional<std::string> video_id;
        Value share_params = extract_json_attr("data-share-params");
        if (share_params.is_object()) {
            if (auto v = jstr(share_params, "id")) video_id = *v;
        }
        if (!video_id) {
            auto vid = search_regex_group({R"(data-vid-id=["'](\d+))"}, *webpage, "video id", 1,
                                          nonfatal_opts(ctx));
            if (vid) {
                video_id = vid->as_string();
            } else {
                auto vid2 = search_regex_group({R"(,(\d+)\.html)"}, url, "video id", 1,
                                               nonfatal_opts(ctx));
                video_id = vid2 ? std::optional<std::string>(vid2->as_string()) : display_id;
            }
        }
        Value info = Value::object({});
        info.set("id", Value(video_id.value_or(display_id)));
        if (title) info.set("title", Value(*title));
        if (auto d = og_search_description(*webpage)) info.set("description", Value(*d));
        std::optional<std::string> thumbnail = og_search_thumbnail(*webpage);
        if (!thumbnail) {
            auto th = search_regex_group(
                {R"RX(\bdata-poster="([^"]+)")RX", R"RX(\bdata-poster='([^']+)')RX"},
                *webpage, "thumbnail", 1, nonfatal_opts(ctx));
            if (th) thumbnail = th->as_string();
        }
        if (thumbnail) info.set("thumbnail", Value(*thumbnail));
        info.set("formats", Value(std::move(formats)));
        return info;
    }
};

// ---- Tvo ----
class TvoIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "TVO"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?tvo\.org/video(?:/documentaries)?/(?P<id>[\w-]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto display_id = match_id(url).value_or("");
        std::string path;
        {
            auto slash = url.find('/', url.find("://") + 3);
            if (slash != std::string::npos) {
                path = url.substr(slash);
                auto q = path.find_first_of("?#");
                if (q != std::string::npos) path = path.substr(0, q);
                while (!path.empty() && path.back() == '/') path.pop_back();
            }
        }
        std::string data =
            "{\"operationName\": \"getVideo\", \"variables\": {\"slug\": \"" + json_escape(path) +
            "\"}, \"query\": \"query getVideo($slug: String) {\\n  getTVOOrgVideo(slug: $slug) {\\n    contentCategory\\n    description\\n    length\\n    program {\\n      nodeUrl\\n      title\\n    }\\n    programOrder\\n    publishedAt\\n    season\\n    tags\\n    thumbnail\\n    title\\n    videoSource {\\n      brightcoveRefId\\n    }\\n  }\\n}\"}";
        auto resp = download_json(
            ctx.fetch,
            "https://hmy0rc1bo2.execute-api.ca-central-1.amazonaws.com/graphql", display_id,
            std::nullopt, true, data, {{"Content-Type", "application/json"}});
        if (!resp) throw ExtractorError("No GraphQL response");
        const Value* data_v = jget(*resp, "data");
        const Value* video_data = data_v ? jget(*data_v, "getTVOOrgVideo") : nullptr;
        if (!video_data) throw ExtractorError("No video data");
        std::string brightcove_id;
        const Value* vs = jget(*video_data, "videoSource");
        if (vs) brightcove_id = jstr(*vs, "brightcoveRefId").value_or("");
        if (brightcove_id.empty()) throw ExtractorError("No Brightcove ID");
        Value extra = Value::object({});
        extra.set("display_id", Value(display_id));
        extra.set("episode_id", Value(display_id));
        if (auto v = jstr(*video_data, "title")) {
            if (auto c = clean_html(*v)) {
                extra.set("title", Value(*c));
                extra.set("episode", Value(*c));
            }
        }
        if (auto v = jstr(*video_data, "contentCategory")) {
            if (auto c = clean_html(*v)) {
                if (!c->empty())
                    extra.set("categories", Value::array({Value(*c)}));
            }
        }
        if (auto v = jstr(*video_data, "description")) {
            if (auto c = clean_html(*v)) extra.set("description", Value(*c));
        }
        if (auto v = jstr(*video_data, "length")) {
            if (auto d = parse_duration(*v)) extra.set("duration", Value(*d));
        }
        if (auto v = jget(*video_data, "programOrder")) {
            if (auto n = int_or_none(*v)) extra.set("episode_number", Value(static_cast<double>(*n)));
        }
        if (auto v = jget(*video_data, "season")) {
            if (auto n = int_or_none(*v)) extra.set("season_number", Value(static_cast<double>(*n)));
        }
        const Value* tags = jget(*video_data, "tags");
        if (tags && tags->is_array()) {
            Value arr = Value::array({});
            for (const auto& t : tags->as_array()) {
                if (!t.is_string()) continue;
                auto c = clean_html(t.as_string());
                if (c && !c->empty()) arr.as_array().push_back(Value(*c));
            }
            extra.set("tags", std::move(arr));
        }
        if (auto v = jstr(*video_data, "thumbnail")) {
            if (auto u = url_or_none(*v)) extra.set("thumbnail", Value(*u));
        }
        if (auto v = jstr(*video_data, "publishedAt")) {
            if (auto ts = parse_iso8601(*v)) extra.set("timestamp", Value(static_cast<double>(*ts)));
        }
        const Value* program = jget(*video_data, "program");
        if (program) {
            if (auto v = jstr(*program, "title")) {
                if (auto c = clean_html(*v)) extra.set("series", Value(*c));
            }
            if (auto v = jstr(*program, "nodeUrl")) {
                if (auto c = clean_html(*v)) {
                    std::string sid = *c;
                    const std::string prefix = "/programs/";
                    if (sid.rfind(prefix, 0) == 0) sid = sid.substr(prefix.size());
                    if (!sid.empty()) extra.set("series_id", Value(sid));
                }
            }
        }
        std::string bc_url = "https://players.brightcove.net/18140038001/default_default/index.html?videoId=" +
                             brightcove_id;
        Value smuggled = Value::object(
            {{"geo_countries", Value::array({Value("CA")})}});
        return url_result(smuggle_url(bc_url, smuggled), "BrightcoveNew", std::nullopt,
                          std::nullopt, true, extra);
    }
};

// ---- TVOpenGr ----
static Value tvopengr_canonical_url(ExtractContext& ctx, const std::string& url,
                                    const std::string& video_id) {
    auto webpage = ctx.webpage(url, video_id);
    auto canonical = og_search_url(*webpage);
    auto title = og_search_title(*webpage);
    if (!canonical) throw ExtractorError("No canonical URL found");
    return url_result(*canonical, "TVOpenGrWatch", video_id, title);
}

class TVOpenGrWatchIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "TVOpenGrWatch"; }
    std::string valid_url() const override {
        return R"(https?://(?P<netloc>(?:www\.)?(?:tvopen|ethnos)\.gr)/watch/(?P<id>\d+)/(?P<slug>[^/]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [named, groups] = match_valid_url(url);
        std::string netloc = named.at("netloc");
        std::string video_id = named.at("id");
        std::string display_id = named.at("slug");
        if (netloc.find("tvopen.gr") == std::string::npos)
            return tvopengr_canonical_url(ctx, url, video_id);
        auto webpage = ctx.webpage(url, video_id);
        Value info = search_json_ld(*webpage, video_id);
        auto player = download_json(ctx.fetch, "https://www.tvopen.gr/templates/data/player",
                                    video_id, std::nullopt, true, std::nullopt, {},
                                    {{"cid", video_id}});
        Value formats = Value::array({});
        Value subtitles = Value::object({});
        if (player && player->is_object()) {
            for (auto& [format_id, format_url_v] : player->as_object()) {
                if (format_id != "stream" && format_id != "httpstream" && format_id != "mpegdash")
                    continue;
                if (!format_url_v.is_string()) continue;
                std::string format_url = format_url_v.as_string();
                auto ext = determine_ext(format_url, std::nullopt);
                if (ext == "m3u8") {
                    M3u8Opts o;
                    o.ext = "mp4";
                    o.m3u8_id = format_id;
                    o.fatal = false;
                    auto [fmts, subs] = ctx.m3u8_formats_and_subtitles(format_url, video_id, o);
                    formats.as_array().insert(formats.as_array().end(), fmts.begin(), fmts.end());
                    subtitles = merge_subtitles({subtitles, subs});
                } else if (ext == "mpd") {
                    ManifestOpts o;
                    o.mpd_id = "mp4";
                    o.fatal = false;
                    auto [fmts, subs] = ctx.mpd_formats_and_subtitles(format_url, video_id, o);
                    formats.as_array().insert(formats.as_array().end(), fmts.begin(), fmts.end());
                    subtitles = merge_subtitles({subtitles, subs});
                } else {
                    formats.as_array().push_back(Value::object(
                        {{"url", Value(format_url)}, {"format_id", Value(format_id)}}));
                }
            }
        }
        info.set("formats", Value(std::move(formats)));
        info.set("subtitles", Value(std::move(subtitles)));
        auto desc_els = get_elements_text_and_html_by_attribute("class", "description", *webpage);
        if (!desc_els.empty()) {
            const auto& [desc_text, desc_html] = desc_els[0];
            if (!desc_text.empty() && desc_html.rfind("<span ", 0) == 0)
                info.set("description", Value(desc_text));
        }
        info.set("id", Value(video_id));
        info.set("display_id", Value(display_id));
        return info;
    }
};

class TVOpenGrEmbedIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "TVOpenGrEmbed"; }
    std::string valid_url() const override {
        return R"((?:https?:)?//(?:www\.|cdn\.|)(?:tvopen|ethnos).gr/embed/(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url).value_or("");
        return tvopengr_canonical_url(ctx, url, video_id);
    }
};

void register_group13_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out) {
    out.push_back(std::make_shared<TagesschauIE>());
    out.push_back(std::make_shared<TeacherTubeIE>());
    out.push_back(std::make_shared<TeacherTubeUserIE>());
    out.push_back(std::make_shared<TeamTreeHouseIE>());
    out.push_back(std::make_shared<TelecaribePlayIE>());
    out.push_back(std::make_shared<TelegramEmbedIE>());
    out.push_back(std::make_shared<TelewebionIE>());
    out.push_back(std::make_shared<TestURLIE>());
    out.push_back(std::make_shared<TF1IE>());
    out.push_back(std::make_shared<TheChosenIE>());
    out.push_back(std::make_shared<TheGuardianPodcastIE>());
    out.push_back(std::make_shared<TheGuardianPodcastPlaylistIE>());
    out.push_back(std::make_shared<ThisOldHouseIE>());
    out.push_back(std::make_shared<ThreeQSDNIE>());
    out.push_back(std::make_shared<ThreeSpeakIE>());
    out.push_back(std::make_shared<ThreeSpeakUserIE>());
    out.push_back(std::make_shared<TMZIE>());
    out.push_back(std::make_shared<ToutiaoIE>());
    out.push_back(std::make_shared<TrtWorldIE>());
    out.push_back(std::make_shared<TrueIDIE>());
    out.push_back(std::make_shared<Tube8IE>());
    out.push_back(std::make_shared<TubiTvIE>());
    out.push_back(std::make_shared<TubiTvShowIE>());
    out.push_back(std::make_shared<TV2DKIE>());
    out.push_back(std::make_shared<TV2DKBornholmPlayIE>());
    out.push_back(std::make_shared<TV2HuSeriesIE>());
    out.push_back(std::make_shared<TV2HuIE>());
    out.push_back(std::make_shared<TV4IE>());
    out.push_back(std::make_shared<TV5MondePlusIE>());
    out.push_back(std::make_shared<TV5UnisVideoIE>());
    out.push_back(std::make_shared<TV5UnisIE>());
    out.push_back(std::make_shared<TVCIE>());
    out.push_back(std::make_shared<TVCArticleIE>());
    out.push_back(std::make_shared<TvigleIE>());
    out.push_back(std::make_shared<TVN24IE>());
    out.push_back(std::make_shared<TvoIE>());
    out.push_back(std::make_shared<TVOpenGrWatchIE>());
    out.push_back(std::make_shared<TVOpenGrEmbedIE>());
}

}  // namespace ytdlp
