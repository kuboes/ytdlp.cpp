#include "extractors_group5.hpp"

#include <algorithm>
#include <cctype>
#include <regex>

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

// Python: _json_ld on a list of already-parsed objects.
Value json_ld_list(const std::vector<Value>& items) {
    for (const Value& e : items) {
        if (!e.is_object() || !jget(e, "@context")) continue;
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
        if (const Value* video = jget(e, "video")) {
            if (video->is_object() && json_ld_is_type(*video, {"VideoObject"}))
                return json_ld_video_object(*video);
            if (video->is_array() && !video->as_array().empty() &&
                json_ld_is_type(video->as_array()[0], {"VideoObject"}))
                return json_ld_video_object(video->as_array()[0]);
        }
    }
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

// ---- filmarchiv.py ----
// Python uses traverse_obj(find_element(tag='title-div')) for the title
// and nested border-base-content/prose divs for the description; here
// both are read with the same regexes on the fixture shape.
IE_CLASS(FilmArchivIE, "FilmArchiv",
         R"RE(https?://(?:www\.)?filmarchiv\.at/de/filmarchiv-on/video/(?P<id>f_[0-9a-zA-Z]{5,}))RE")
    auto media_id = match_id(url);
    auto webpage = ctx.webpage(url, media_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", media_id);
    std::string path = media_id.value_or("");
    std::string cdn_path = path.substr(0, 6) + "/" + path.substr(6);
    auto [formats, subtitles] = ctx.m3u8_formats_and_subtitles(
        "https://cdn.filmarchiv.at/" + cdn_path + "_v1_sv1/playlist.m3u8", media_id);
    auto title_raw = rx_opt(ctx, {R"RE(<title-div[^>]*>([\s\S]*?)</title-div>)RE"}, *webpage,
                            "title");
    auto desc_raw = rx_opt(
        ctx, {R"RE(<div[^>]*class="[^"]*\bprose\b[^"]*"[^>]*>([\s\S]*?)</div>)RE"}, *webpage,
        "description");
    Value info = Value::object({});
    info.set("id", Value(media_id.value_or("")));
    info.set("title", title_raw ? Value(trim(unescape_html(*title_raw))) : Value());
    info.set("description",
             desc_raw ? Value(trim(unescape_html(*desc_raw))) : Value());
    info.set("thumbnail",
             Value("https://cdn.filmarchiv.at/" + cdn_path + "_v1/poster.jpg"));
    info.set("formats", Value(std::move(formats)));
    info.set("subtitles", subtitles);
    return info;
IE_END

// ---- audioboom.py ----
IE_CLASS(AudioBoomIE, "AudioBoom",
         R"RE(https?://(?:www\.)?audioboom\.com/(?:boos|posts)/(?P<id>[0-9]+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage("https://audioboom.com/posts/" + video_id.value_or(""), video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    Value clip_store = search_json(
        R"RE(data-react-class="V5DetailPagePlayer"\s*data-react-props=["\'])RE", *webpage,
        "clip store", video_id, "", R"({(?s:.+)})", false, std::nullopt,
        [](const std::string& s) { return unescape_html(s); }, ctx.warn);
    const Value* clip = nullptr;
    if (clip_store.is_object()) {
        const Value* clips = jget(clip_store, "clips");
        if (clips && clips->is_array() && !clips->as_array().empty() &&
            clips->as_array()[0].is_object())
            clip = &clips->as_array()[0];
    }
    Value empty = Value::object({});
    const Value& c = clip ? *clip : empty;
    auto audio_url = og_search_property({"audio"}, *webpage, std::nullopt, nonfatal_opts(ctx));
    auto title_meta = meta_list_opt(ctx, {"og:title", "og:audio:title", "audio_title"}, *webpage);
    auto desc = jstr(c, "description");
    if (!desc) {
        if (auto fd = jstr(c, "formattedDescription")) desc = clean_html(*fd);
    }
    if (!desc) desc = og_desc(ctx, *webpage);
    std::optional<double> duration;
    if (const Value* d = jget(c, "duration")) duration = float_or_none(*d);
    if (!duration) {
        auto dm = meta_opt(ctx, "weibo:audio:duration", *webpage);
        if (dm) duration = float_or_none(Value(*dm));
    }
    auto uploader = jstr(c, "author");
    if (!uploader)
        uploader = meta_list_opt(ctx, {"og:audio:artist", "twitter:audio:artist_name", "audio_artist"},
                                 *webpage);
    auto uploader_url = jstr(c, "author_url");
    if (!uploader_url) {
        uploader_url = rx_group_opt(
            ctx,
            {R"RE(<div class="avatar flex-shrink-0">\s*<a href="(?P<uploader_url>http[^"]+)")RE"},
            *webpage, "uploader url", "uploader_url");
    }
    Value info = Value::object({});
    info.set("id", Value(video_id.value_or("")));
    info.set("url", str_or_null(jstr(c, "clipURLPriorToLoading").has_value()
                                    ? jstr(c, "clipURLPriorToLoading")
                                    : audio_url));
    info.set("title", str_or_null(jstr(c, "title").has_value() ? jstr(c, "title") : title_meta));
    info.set("description", str_or_null(desc));
    info.set("duration", num_or_null(duration));
    info.set("uploader", str_or_null(uploader));
    info.set("uploader_url", str_or_null(uploader_url));
    return info;
IE_END

// ---- bigo.py ----
IE_CLASS(BigoIE, "Bigo",
         R"RE(https?://(?:www\.)?bigo\.tv/(?:[a-z]{2,}/)?(?P<id>[^/]+))RE")
    auto user_id = match_id(url);
    auto info_raw = download_json(ctx.fetch,
                                  "https://ta.bigo.tv/official_website/studio/getInternalStudioInfo",
                                  user_id, std::nullopt, true,
                                  "siteId=" + user_id.value_or(""),
                                  {{"Accept", "application/json"}});
    if (!info_raw || !info_raw->is_object())
        throw ExtractorError("Received invalid JSON data");
    if (const Value* code = jget(*info_raw, "code")) {
        if (code->is_number() && code->as_number() != 0) {
            std::string msg = jstr(*info_raw, "msg").value_or("");
            throw ExtractorError("Bigo says: " + msg + " (code " +
                                     value_to_string(*code) + ")",
                                 true);
        }
    }
    const Value* info_data = jget(*info_raw, "data");
    Value data = info_data ? *info_data : Value::object({});
    if (const Value* alive = jget(data, "alive")) {
        if (!alive->is_bool() || !alive->as_bool()) throw UserNotLive("User is not live");
    } else {
        throw UserNotLive("User is not live");
    }
    M3u8Opts opts;
    opts.ext = "mp4";
    opts.entry_protocol = "m3u8";
    auto [formats, subs] = ctx.m3u8_formats_and_subtitles(
        jstr(data, "hls_src").value_or(""), user_id, opts);
    Value info = Value::object({});
    info.set("id", Value(jstr(data, "roomId").value_or(user_id.value_or(""))));
    info.set("title", Value(jstr(data, "roomTopic").value_or(
                                jstr(data, "nick_name").value_or(user_id.value_or("")))));
    info.set("formats", Value(std::move(formats)));
    info.set("subtitles", subs);
    info.set("thumbnail", str_or_null(jstr(data, "snapshot")));
    info.set("uploader", str_or_null(jstr(data, "nick_name")));
    info.set("uploader_id", Value(user_id.value_or("")));
    info.set("is_live", Value(true));
    return info;
IE_END

// ---- nobelprize.py ----
IE_CLASS(NobelPrizeIE, "NobelPrize",
         R"RE(https?://(?:(?:mediaplayer|www)\.)?nobelprize\.org/mediaplayer/)RE")
    auto qs = parse_qs(url);
    std::optional<std::string> video_id;
    for (const char* key : {"id", "qid"}) {
        if (const auto* vals = qs.get(key)) {
            if (!vals->empty()) video_id = vals->back();
        }
    }
    if (!video_id) throw UnsupportedError(url);
    if (auto n = int_or_none(Value(*video_id))) video_id = std::to_string(*n);
    // Python: update_url(url, netloc='mediaplayer.nobelprize.org').
    std::string page_url = url;
    {
        std::regex host_re(R"RE(^(https?://)[^/]+)RE");
        page_url = std::regex_replace(page_url, host_re, "$1mediaplayer.nobelprize.org");
    }
    auto webpage = ctx.webpage(page_url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    Value ld = search_json_ld(*webpage, video_id, false);
    auto caption = meta_opt(ctx, "caption", *webpage);
    auto desc_raw = rx_opt(ctx, {R"RE(<span[^>]*itemprop="description"[^>]*>([\s\S]*?)</span>)RE"},
                           *webpage, "description");
    auto dur_meta = meta_opt(ctx, "duration", *webpage);
    Value info = ld;
    if (!info.is_object()) info = Value::object({});
    info.set("id", Value(*video_id));
    info.set("title", str_or_null(caption ? caption : jstr(ld, "title")));
    info.set("description",
             desc_raw ? Value(trim(unescape_html(*desc_raw))) : str_or_null(jstr(ld, "description")));
    info.set("duration",
             dur_meta ? num_or_null(parse_duration(*dur_meta)) : num_or_null(
                 jget(ld, "duration") ? parse_duration(*jget(ld, "duration")) : std::nullopt));
    return info;
IE_END

// ---- tweakers.py ----
IE_CLASS(TweakersIE, "Tweakers", R"RE(https?://tweakers\.net/video/(?P<id>\d+))RE")
    auto video_id = match_id(url);
    auto data = ctx.json("https://tweakers.net/video/s1playlist/" + video_id.value_or("") +
                             "/1920/1080/playlist.json",
                         video_id);
    if (!data) throw ExtractorError("Unable to download video data", false, "", video_id);
    const Value* items = jget(*data, "items");
    if (!items || !items->is_array() || items->as_array().empty())
        throw ExtractorError("No video items found");
    const Value& video_data = items->as_array()[0];
    Value formats = Value::array({});
    if (const Value* locs = jget(video_data, "locations")) {
        if (const Value* prog = jget(*locs, "progressive")) {
            if (prog->is_array()) {
                for (const Value& loc : prog->as_array()) {
                    auto label = jstr(loc, "label");
                    auto width = jget(loc, "width") ? int_or_none(*jget(loc, "width"))
                                                    : std::nullopt;
                    auto height = jget(loc, "height") ? int_or_none(*jget(loc, "height"))
                                                      : std::nullopt;
                    if (const Value* sources = jget(loc, "sources")) {
                        if (sources->is_array()) {
                            for (const Value& src : sources->as_array()) {
                                auto src_url = jstr(src, "src");
                                if (!src_url) continue;
                                auto type = jstr(src, "type");
                                std::optional<std::string> ext;
                                if (type) ext = mimetype2ext(*type);
                                if (!ext) ext = determine_ext(*src_url);
                                formats.as_array().push_back(Value::object({
                                    {"format_id", str_or_null(label)},
                                    {"url", Value(*src_url)},
                                    {"width", ll_or_null(width)},
                                    {"height", ll_or_null(height)},
                                    {"ext", str_or_null(ext)},
                                }));
                            }
                        }
                    }
                }
            }
        }
    }
    Value info = Value::object({});
    info.set("id", Value(video_id.value_or("")));
    info.set("title", str_or_null(jstr(video_data, "title")));
    info.set("description", str_or_null(jstr(video_data, "description")));
    info.set("thumbnail", str_or_null(jstr(video_data, "poster")));
    info.set("duration", ll_or_null(jget(video_data, "duration")
                                        ? int_or_none(*jget(video_data, "duration"))
                                        : std::nullopt));
    info.set("uploader_id", str_or_null(jstr(video_data, "account")));
    info.set("formats", formats);
    return info;
IE_END

// ---- usatoday.py ----
IE_CLASS(USATodayIE, "USAToday",
         R"RE(https?://(?:www\.)?usatoday\.com/(?:[^/]+/)*(?P<id>[^?/#]+))RE")
    auto display_id = match_id(url);
    auto webpage = ctx.webpage(update_url_query(url, {{"ajax", {"true"}}}), display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", display_id);
    auto ui_data = get_element_by_attribute("class", "ui-video-data", *webpage);
    if (!ui_data) throw ExtractorError("no video on the webpage", true);
    auto video_data = parse_json_ie(*ui_data, display_id);
    if (!video_data) throw ExtractorError("Invalid video data");
    const Value* items = nullptr;
    if (const Value* am = jget(*video_data, "asset_metadata")) items = jget(*am, "items");
    Value item = items && items->is_object() ? *items : Value::object({});
    std::string account = jstr(item, "brightcoveaccount").value_or("29906170001");
    std::string bc_id = jstr(item, "brightcoveid").value_or(
        jstr_or_num(*video_data, "brightcove_id").value_or(""));
    std::string bc_url = "http://players.brightcove.net/" + account +
                         "/default_default/index.html?videoId=" + bc_id;
    Value extra = Value::object({});
    extra.set("title", str_or_null(jstr(*video_data, "title")));
    extra.set("thumbnail", str_or_null(jstr(*video_data, "thumbnail")));
    extra.set("description", str_or_null(jstr(*video_data, "description")));
    extra.set("duration", jget(*video_data, "length")
                              ? num_or_null(parse_duration(*jget(*video_data, "length")))
                              : Value());
    return url_result(bc_url, "BrightcoveNew", value_to_string(
        jget(*video_data, "id") ? *jget(*video_data, "id") : Value()),
        std::nullopt, true, extra);
IE_END

// ---- zeenews.py ----
IE_CLASS(ZeeNewsIE, "ZeeNews",
         R"RE(https?://zeenews\.india\.com/[^#?]+/video/(?P<display_id>[^#/?]+)/(?P<id>\d+))RE")
    auto [named, groups] = match_valid_url(url);
    std::string content_id = named.count("id") ? named.at("id") : "";
    std::string display_id = named.count("display_id") ? named.at("display_id") : "";
    auto webpage = ctx.webpage(url, content_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", content_id);
    auto ld_list = yield_json_ld(*webpage, display_id);
    if (ld_list.empty()) throw ExtractorError("No video found", true);
    std::optional<std::string> embed_url;
    for (const Value& e : ld_list) {
        if (json_ld_is_type(e, {"VideoObject"})) {
            embed_url = jstr(e, "embedUrl");
            break;
        }
    }
    if (!embed_url) throw ExtractorError("No video found", true);
    M3u8Opts opts;
    opts.ext = "mp4";
    auto formats = ctx.m3u8_formats(*embed_url, content_id, opts);
    Value info = json_ld_list(ld_list);
    if (!info.is_object()) info = Value::object({});
    info.set("id", Value(content_id));
    info.set("display_id", Value(display_id));
    info.set("formats", Value(std::move(formats)));
    return info;
IE_END

// ---- aitube.py ----
IE_CLASS(AitubeKZVideoIE, "AitubeKZVideo",
         R"RE(https?://aitube\.kz/(?:video|embed/)\?(?:[^\?]+)?id=(?P<id>[\w-]+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    Value nextjs = search_nextjs_data(*webpage, video_id);
    const Value* video_info = nullptr;
    if (const Value* props = jget(nextjs, "props")) {
        if (const Value* pp = jget(*props, "pageProps")) video_info = jget(*pp, "videoInfo");
    }
    Value vi = video_info ? *video_info : Value::object({});
    Value ld = search_json_ld(*webpage, video_id, false);
    M3u8Opts opts;
    opts.ext = "mp4";
    auto [formats, subtitles] = ctx.m3u8_formats_and_subtitles(
        "https://api-http.aitube.kz/kz.aitudala.aitube.staticaccess/video/" +
            video_id.value_or("") + "/video",
        video_id, opts);
    Value own = Value::object({});
    own.set("id", Value(video_id.value_or("")));
    own.set("title", str_or_null(jstr(vi, "title").has_value()
                                     ? jstr(vi, "title")
                                     : meta_list_opt(ctx, {"name", "og:title"}, *webpage)));
    own.set("description", str_or_null(jstr(vi, "description")));
    own.set("formats", Value(std::move(formats)));
    own.set("subtitles", subtitles);
    own.set("view_count", jget(vi, "viewCount") ? *jget(vi, "viewCount") : Value());
    {
        std::optional<long long> vc;
        if (const Value* v = jget(vi, "viewCount")) vc = int_or_none(*v);
        if (!vc) {
            auto m = meta_opt(ctx, "ya:ovs:views_total", *webpage);
            if (m) vc = int_or_none(Value(*m));
        }
        own.set("view_count", ll_or_null(vc));
    }
    own.set("like_count", jget(vi, "likeCount") ? *jget(vi, "likeCount") : Value());
    own.set("channel", str_or_null(jstr(vi, "channelTitle")));
    own.set("channel_id", str_or_null(jstr(vi, "channelId")));
    own.set("thumbnail", str_or_null(jstr(vi, "coverUrl")));
    own.set("comment_count", jget(vi, "commentCount") ? *jget(vi, "commentCount") : Value());
    own.set("channel_follower_count",
            jget(vi, "channelSubscriberCount")
                ? ll_or_null(int_or_none(*jget(vi, "channelSubscriberCount")))
                : Value());
    return merge_first(own, ld);
IE_END

// ---- ettutv.py ----
IE_CLASS(EttuTvIE, "EttuTv",
         R"RE(https?://(?:www\.)?ettu\.tv/[^?#]+/playerpage/(?P<id>[0-9]+))RE")
    auto video_id = match_id(url);
    auto settings = ctx.json("https://www.ettu.tv/api/v3/contents/" + video_id.value_or("") +
                                 "/player-settings",
                             video_id, true, std::nullopt,
                             {{"language", "en"}, {"showTitle", "true"}, {"device", "desktop"}});
    if (!settings) throw ExtractorError("Unable to download player settings", false, "", video_id);
    auto stream_url = jstr(*settings, "streamAccess");
    if (!stream_url) throw ExtractorError("No stream access URL found");
    auto stream_resp = download_json(ctx.fetch, *stream_url, video_id, std::nullopt, true,
                                     std::string(""));
    if (!stream_resp) throw ExtractorError("Unable to download stream data", false, "", video_id);
    std::string stream;
    if (const Value* d = jget(*stream_resp, "data")) stream = jstr(*d, "stream").value_or("");
    M3u8Opts opts;
    opts.ext = "mp4";
    auto [formats, subtitles] = ctx.m3u8_formats_and_subtitles(stream, video_id, opts);
    Value info = Value::object({});
    info.set("id", Value(video_id.value_or("")));
    info.set("formats", Value(std::move(formats)));
    info.set("subtitles", subtitles);
    info.set("title", str_or_null(jstr(*settings, "title")));
    std::optional<std::string> desc;
    if (const Value* mi = jget(*settings, "metaInformation")) desc = jstr(*mi, "competition");
    info.set("description", str_or_null(desc));
    info.set("thumbnail", str_or_null(jstr(*settings, "image")));
    info.set("timestamp", [&]() -> Value {
        auto d = jstr(*settings, "date");
        if (!d) return Value();
        auto ts = unified_timestamp(*d);
        return ts ? Value(static_cast<double>(*ts)) : Value();
    }());
    info.set("is_live", jget(*settings, "isLivestream")
                            ? *jget(*settings, "isLivestream")
                            : Value());
    return info;
IE_END

// ---- gamestar.py ----
IE_CLASS(GameStarIE, "GameStar",
         R"RE(https?://(?:www\.)?game(?P<site>pro|star)\.de/videos/.*,(?P<id>[0-9]+)\.html)RE")
    auto [named, groups] = match_valid_url(url);
    std::string site = named.count("site") ? named.at("site") : "";
    std::string video_id = named.count("id") ? named.at("id") : "";
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    auto ld_s = rx_group_opt(
        ctx,
        {R"RE((?s)<script[^>]+type=(["'])application/ld\+json\1[^>]*>(?P<json_ld>[^<]+VideoObject[^<]+)</script>)RE"},
        *webpage, "JSON-LD", "json_ld");
    if (!ld_s) throw ExtractorError("Unable to extract JSON-LD");
    auto ld_parsed = parse_json_ie(*ld_s, video_id);
    if (!ld_parsed) throw ExtractorError("Invalid JSON-LD");
    Value info = json_ld_list({*ld_parsed});
    if (!info.is_object()) info = Value::object({});
    std::string suffix = site == "pro" ? " - GamePro" : " - GameStar";
    if (auto t = jstr(info, "title")) info.set("title", Value(remove_end(*t, suffix)));
    auto comment_s = html_rx_opt(
        ctx,
        {R"RE(<span>Kommentare</span>\s*<span[^>]+class=["']count[^>]+>\s*\(\s*([0-9]+))RE"},
        *webpage, "comment count");
    info.set("id", Value(video_id));
    info.set("url", Value("http://gamestar.de/_misc/videos/portal/getVideoUrl.cfm?premium=0&videoId=" +
                          video_id));
    info.set("ext", Value("mp4"));
    info.set("view_count", ll_or_null(int_or_none(
        jget(*ld_parsed, "interactionCount") ? *jget(*ld_parsed, "interactionCount") : Value())));
    info.set("comment_count",
             comment_s ? ll_or_null(str_to_int(*comment_s)) : Value());
    return info;
IE_END

// ---- nascar.py ----
IE_CLASS(NascarClassicsIE, "NascarClassics",
         R"RE(https?://(?:www\.)?classics\.nascar\.com/video/(?P<id>[\w~-]+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    Value nextjs = search_nextjs_data(*webpage, video_id);
    const Value* content = nullptr;
    if (const Value* props = jget(nextjs, "props")) {
        if (const Value* pp = jget(*props, "pageProps")) content = jget(*pp, "contentData");
    }
    if (!content) throw ExtractorError("No content data found");
    const Value* input = jget(*content, "input");
    Value in_v = input ? *input : Value::object({});
    M3u8Opts opts;
    opts.ext = "mp4";
    auto formats = ctx.m3u8_formats(jstr(in_v, "src").value_or(""), video_id, opts);
    Value info = Value::object({});
    info.set("id", Value(video_id.value_or("")));
    info.set("formats", Value(std::move(formats)));
    info.set("title", str_or_null(jstr(in_v, "name")));
    info.set("description", str_or_null(jstr(in_v, "description")));
    info.set("thumbnail", str_or_null(jstr(in_v, "thumbnail").has_value()
                                          ? (url_or_none(*jstr(in_v, "thumbnail"))
                                                 ? url_or_none(*jstr(in_v, "thumbnail"))
                                                 : std::nullopt)
                                          : std::nullopt));
    Value tags = Value::array({});
    if (const Value* settings = jget(in_v, "settings")) {
        if (const Value* tag_list = jget(*settings, "tags")) {
            if (tag_list->is_array()) {
                for (const Value& t : tag_list->as_array()) {
                    if (t.is_string()) tags.as_array().push_back(Value(t.as_string()));
                }
            }
        }
    }
    if (!tags.as_array().empty()) info.set("tags", tags);
    info.set("timestamp", [&]() -> Value {
        auto s = jstr(in_v, "start_time");
        if (!s) return Value();
        auto ts = parse_iso8601(*s);
        return ts ? Value(static_cast<double>(*ts)) : Value();
    }());
    Value chapters = Value::array({});
    if (const Value* overlay = jget(*content, "overlay")) {
        if (const Value* odata = jget(*overlay, "data")) {
            if (const Value* timelines = jget(*odata, "timelines")) {
                if (timelines->is_array() && !timelines->as_array().empty()) {
                    if (const Value* events = jget(timelines->as_array()[0], "events")) {
                        if (events->is_array()) {
                            for (const Value& ev : events->as_array()) {
                                std::optional<double> ts;
                                if (const Value* t = jget(ev, "timestamp"))
                                    ts = float_or_none(*t);
                                if (!ts) continue;
                                chapters.as_array().push_back(Value::object({
                                    {"start_time", Value(*ts)},
                                    {"title", str_or_null(jstr(ev, "name"))},
                                }));
                            }
                        }
                    }
                }
            }
        }
    }
    if (!chapters.as_array().empty()) info.set("chapters", chapters);
    return info;
IE_END

// ---- urort.py ----
IE_CLASS(UrortIE, "Urort",
         R"RE(https?://(?:www\.)?urort\.p3\.no/#!/Band/(?P<id>[^/]+)$)RE")
    auto playlist_id = match_id(url);
    // Python: urllib.parse.quote(f"InternalBandUrl eq '{playlist_id}'").
    std::string filter_raw = "InternalBandUrl eq '" + playlist_id.value_or("") + "'";
    std::string filter_q;
    for (char c : filter_raw) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~' || c == '/') {
            filter_q += c;
        } else {
            const char* hex = "0123456789ABCDEF";
            filter_q += '%';
            filter_q += hex[(static_cast<unsigned char>(c) >> 4) & 0xF];
            filter_q += hex[static_cast<unsigned char>(c) & 0xF];
        }
    }
    std::string json_url = "http://urort.p3.no/breeze/urort/TrackDTOViews?$filter=" + filter_q +
                           "&$orderby=Released%20desc&$expand=Tags%2CFiles";
    auto songs = ctx.json(json_url, playlist_id);
    if (!songs || !songs->is_array()) throw ExtractorError("Unable to download songs", false, "", playlist_id);
    Value entries = Value::array({});
    for (const Value& s : songs->as_array()) {
        Value formats = Value::array({});
        if (const Value* files = jget(s, "Files")) {
            if (files->is_array()) {
                for (const Value& f : files->as_array()) {
                    std::string ftype = jstr(f, "FileType").value_or("");
                    auto quality = jget(f, "Quality") ? int_or_none(*jget(f, "Quality"))
                                                      : std::nullopt;
                    formats.as_array().push_back(Value::object({
                        {"tbr", ll_or_null(quality)},
                        {"ext", Value(ftype)},
                        {"format_id", Value(ftype + "-" + (quality ? std::to_string(*quality) : ""))},
                        {"url", Value("http://p3urort.blob.core.windows.net/tracks/" +
                                      jstr(f, "FileRef").value_or(""))},
                        {"quality", Value(ftype == "mp3" ? 3 : 2)},
                    }));
                }
            }
        }
        Value e = Value::object({});
        e.set("id", Value(value_to_string(jget(s, "BandId") ? *jget(s, "BandId") : Value()) + "-" +
                          jstr(s, "$id").value_or("")));
        e.set("title", str_or_null(jstr(s, "Title")));
        e.set("uploader_id", Value(playlist_id.value_or("")));
        e.set("uploader", str_or_null(jstr(s, "BandName").has_value() ? jstr(s, "BandName")
                                                                      : playlist_id));
        e.set("thumbnail", Value("http://urort.p3.no/cloud/images/" +
                                 jstr(s, "Image").value_or("")));
        e.set("upload_date", [&]() -> Value {
            auto r = jstr(s, "Released");
            if (!r) return Value();
            auto d = unified_strdate(*r);
            return d ? Value(*d) : Value();
        }());
        e.set("formats", formats);
        entries.as_array().push_back(e);
    }
    Value info = Value::object({});
    info.set("_type", Value("playlist"));
    info.set("id", Value(playlist_id.value_or("")));
    info.set("title", Value(playlist_id.value_or("")));
    info.set("entries", entries);
    return info;
IE_END

// ---- wimbledon.py ----
IE_CLASS(WimbledonIE, "Wimbledon",
         R"RE(https?://(?:www\.)?wimbledon\.com/\w+/video/media/(?P<id>\d+)\.html)RE")
    auto video_id = match_id(url);
    auto metadata = ctx.json("https://www.wimbledon.com/relatedcontent/rest/v2/wim_v1/en/content/wim_v1_" +
                                 video_id.value_or("") + "_en",
                             video_id);
    if (!metadata) throw ExtractorError("Unable to download metadata", false, "", video_id);
    std::string bc_url = "http://players.brightcove.net/3506358525001/default_default/index.html?videoId=" +
                         video_id.value_or("");
    Value extra = Value::object({});
    extra.set("title", str_or_null(jstr(*metadata, "title")));
    extra.set("description", str_or_null(jstr(*metadata, "description")));
    extra.set("duration", [&]() -> Value {
        const Value* md = jget(*metadata, "metadata");
        if (!md) return Value();
        const Value* d = jget(*md, "duration");
        if (!d) return Value();
        return num_or_null(parse_duration(*d));
    }());
    return url_result(bc_url, "BrightcoveNew", video_id, std::nullopt, true, extra);
IE_END

// ---- maariv.py ----
IE_CLASS(MaarivIE, "Maariv",
         R"RE(https?://player\.maariv\.co\.il/public/player\.html\?(?:[^#]+&)?media=(?P<id>\d+))RE")
    auto video_id = match_id(url);
    auto resp = ctx.json("https://dal.walla.co.il/media/" + video_id.value_or("") +
                             "?origin=player.maariv.co.il",
                         video_id);
    if (!resp) throw ExtractorError("Unable to download video data", false, "", video_id);
    const Value* data = jget(*resp, "data");
    Value data_v = data ? *data : Value::object({});
    Value formats = Value::array({});
    std::optional<std::string> hls_url;
    if (const Value* video = jget(data_v, "video")) {
        hls_url = jstr(*video, "url");
        if (hls_url) {
            if (auto ok = url_or_none(*hls_url)) {
                M3u8Opts opts;
                opts.m3u8_id = "hls";
                opts.fatal = false;
                auto fmts = ctx.m3u8_formats(*ok, video_id, opts);
                for (auto& f : fmts) formats.as_array().push_back(f);
            }
        }
        if (const Value* stream_urls = jget(*video, "stream_urls")) {
            if (stream_urls->is_array()) {
                for (const Value& su : stream_urls->as_array()) {
                    auto http_url = jstr(su, "stream_url");
                    if (!http_url) continue;
                    if (!url_or_none(*http_url)) continue;
                    Value fmt = Value::object({
                        {"url", Value(*http_url)},
                        {"format_id", Value("http")},
                    });
                    for (const auto& [k, v] : parse_resolution(*http_url)) {
                        fmt.set(k, Value(static_cast<double>(v)));
                    }
                    formats.as_array().push_back(fmt);
                }
            }
        }
    }
    Value info = Value::object({});
    info.set("id", Value(video_id.value_or("")));
    info.set("title", str_or_null(jstr(data_v, "title")));
    info.set("duration", jget(data_v, "video") && jget(*jget(data_v, "video"), "duration")
                             ? ll_or_null(int_or_none(*jget(*jget(data_v, "video"), "duration")))
                             : Value());
    info.set("timestamp", [&]() -> Value {
        auto s = jstr(data_v, "upload_date");
        if (!s) return Value();
        auto ts = unified_timestamp(*s);
        return ts ? Value(static_cast<double>(*ts)) : Value();
    }());
    info.set("formats", formats);
    return info;
IE_END

// ---- magentamusik.py ----
IE_CLASS(MagentaMusikIE, "MagentaMusik",
         R"RE(https?://(?:www\.)?magentamusik\.de/(?P<id>[^/?#]+))RE")
    auto display_id = match_id(url);
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", display_id);
    Value player_config = search_json(R"RE(data-js-element="o-video-player__config">)RE",
                                      *webpage, "player config", display_id, "", R"({(?s:.+)})",
                                      false, std::nullopt, nullptr, ctx.warn);
    if (!player_config.is_object() || !jget(player_config, "assetId"))
        throw ExtractorError("No video found", true);
    std::string asset_id = jstr_or_num(player_config, "assetId").value_or("");
    auto asset_details = ctx.json("https://wcps.t-online.de/cvss/magentamusic/vodclient/v2/assetdetails/58938/" +
                                      asset_id,
                                  display_id);
    if (!asset_details) throw ExtractorError("Unable to download asset details", false, "", display_id);
    std::string video_id;
    if (const Value* content = jget(*asset_details, "content")) {
        if (const Value* pi = jget(*content, "partnerInformation")) {
            if (pi->is_array()) {
                for (const Value& p : pi->as_array()) {
                    if (auto ref = jstr(p, "reference")) {
                        video_id = *ref;
                        break;
                    }
                }
            }
        }
    }
    if (video_id.empty()) throw ExtractorError("Unable to extract video id");
    auto vod_data = ctx.json("https://wcps.t-online.de/cvss/magentamusic/vodclient/v2/player/58935/" +
                                 video_id + "/Main%20Movie",
                             video_id);
    if (!vod_data) throw ExtractorError("Unable to download VOD data", false, "", video_id);
    std::optional<std::string> smil_url;
    if (const Value* content = jget(*vod_data, "content")) {
        if (const Value* feature = jget(*content, "feature")) {
            if (const Value* reps = jget(*feature, "representations")) {
                if (reps->is_array()) {
                    for (const Value& rep : reps->as_array()) {
                        if (const Value* pkgs = jget(rep, "contentPackages")) {
                            if (pkgs->is_array()) {
                                for (const Value& pkg : pkgs->as_array()) {
                                    if (const Value* media = jget(pkg, "media")) {
                                        auto href = jstr(*media, "href");
                                        if (href) {
                                            if (auto ok = url_or_none(*href)) smil_url = *ok;
                                        }
                                        if (smil_url) break;
                                    }
                                }
                            }
                        }
                        if (smil_url) break;
                    }
                }
            }
        }
    }
    if (!smil_url) throw ExtractorError("No SMIL URL found");
    auto formats = ctx.smil_formats(*smil_url, video_id);
    Value info = Value::object({});
    info.set("id", Value(video_id));
    info.set("display_id", Value(display_id.value_or("")));
    info.set("formats", Value(std::move(formats)));
    if (const Value* content = jget(*vod_data, "content")) {
        if (const Value* feature = jget(*content, "feature")) {
            if (const Value* md = jget(*feature, "metadata")) {
                info.set("title", str_or_null(jstr(*md, "title")));
                info.set("alt_title", str_or_null(jstr(*md, "originalTitle")));
                info.set("description", str_or_null(jstr(*md, "longDescription")));
                info.set("duration", jget(*md, "runtimeInSeconds")
                                         ? ll_or_null(int_or_none(*jget(*md, "runtimeInSeconds")))
                                         : Value());
                if (const Value* countries = jget(*md, "countriesOfProduction")) {
                    if (countries->is_array()) {
                        std::vector<std::optional<std::string>> parts;
                        for (const Value& c : countries->as_array()) {
                            if (c.is_string()) parts.push_back(c.as_string());
                        }
                        info.set("location", Value(join_nonempty(parts, ", ")));
                    }
                }
                info.set("release_year", jget(*md, "yearOfProduction")
                                             ? ll_or_null(int_or_none(*jget(*md, "yearOfProduction")))
                                             : Value());
                if (const Value* genre = jget(*md, "mainGenre")) {
                    Value cats = Value::array({});
                    if (genre->is_string()) cats.as_array().push_back(Value(genre->as_string()));
                    else if (genre->is_array()) {
                        for (const Value& g : genre->as_array()) {
                            if (g.is_string()) cats.as_array().push_back(Value(g.as_string()));
                        }
                    }
                    if (!cats.as_array().empty()) info.set("categories", cats);
                }
            }
        }
    }
    return info;
IE_END

// ---- metacritic.py ----
// Python reads the video data with ElementTree; here the flat XML is
// scanned with the same tag names (clip id/title/duration,
// httpURI/videoFile rate+filePath).
IE_CLASS(MetacriticIE, "Metacritic",
         R"RE(https?://(?:www\.)?metacritic\.com/.+?/trailers/(?P<id>\d+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    auto xml = ctx.xml("http://www.metacritic.com/video_data?video=" + video_id.value_or(""),
                       video_id);
    if (!xml) throw ExtractorError("Unable to download video info", false, "", video_id);
    std::optional<std::string> clip_xml;
    try {
        std::regex clip_re(R"RE(<clip>([\s\S]*?)</clip>)RE");
        auto begin = std::sregex_iterator(xml->begin(), xml->end(), clip_re);
        for (auto it = begin; it != std::sregex_iterator(); ++it) {
            std::string block = (*it)[1].str();
            std::smatch m;
            if (std::regex_search(block, m, std::regex(R"RE(<id>([^<]+)</id>)RE")) &&
                m[1].str() == video_id.value_or("")) {
                clip_xml = block;
                break;
            }
        }
    } catch (const std::regex_error&) {
    }
    if (!clip_xml) throw ExtractorError("No matching clip found");
    auto clip_field = [&](const std::string& tag) -> std::optional<std::string> {
        try {
            std::regex re("<" + tag + ">([^<]*)</" + tag + ">");
            std::smatch m;
            if (std::regex_search(*clip_xml, m, re)) return m[1].str();
        } catch (const std::regex_error&) {
        }
        return std::nullopt;
    };
    Value formats = Value::array({});
    try {
        std::regex vf_re(R"RE(<videoFile>([\s\S]*?)</videoFile>)RE");
        auto begin = std::sregex_iterator(clip_xml->begin(), clip_xml->end(), vf_re);
        for (auto it = begin; it != std::sregex_iterator(); ++it) {
            std::string block = (*it)[1].str();
            std::smatch m;
            std::optional<std::string> rate, path;
            if (std::regex_search(block, m, std::regex(R"RE(<rate>([^<]*)</rate>)RE")))
                rate = m[1].str();
            if (std::regex_search(block, m, std::regex(R"RE(<filePath>([^<]*)</filePath>)RE")))
                path = m[1].str();
            if (!path) continue;
            formats.as_array().push_back(Value::object({
                {"url", Value(*path)},
                {"ext", Value("mp4")},
                {"format_id", str_or_null(rate)},
                {"tbr", rate ? ll_or_null(str_to_int(*rate)) : Value()},
            }));
        }
    } catch (const std::regex_error&) {
    }
    auto description = html_rx_fatal(ctx, {R"RE(<b>Description:</b>(.*?)</p>)RE"}, *webpage,
                                     "description");
    auto dur_s = clip_field("duration");
    Value info = Value::object({});
    info.set("id", Value(video_id.value_or("")));
    info.set("title", str_or_null(clip_field("title")));
    info.set("formats", formats);
    info.set("description", Value(description));
    info.set("duration", dur_s ? ll_or_null(str_to_int(*dur_s)) : Value());
    return info;
IE_END

// ---- screen9.py ----
IE_CLASS(Screen9IE, "Screen9",
         R"RE(https?://(?:\w+\.screen9\.(?:tv|com)|play\.su\.se)/(?:embed|media)/(?P<id>[^?#/]+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage("https://api.screen9.com/embed/" + video_id.value_or(""), video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    Value config = search_json(R"RE(var\s+config\s*=)RE", *webpage, "config", video_id);
    std::optional<std::string> hls_url, mp4_url;
    if (const Value* src = jget(config, "src")) {
        if (src->is_array()) {
            for (const Value& s : src->as_array()) {
                auto type = jstr(s, "type");
                auto surl = jstr(s, "src");
                if (!type || !surl) continue;
                if (*type == "application/x-mpegURL" && !hls_url) hls_url = *surl;
                if (*type == "video/mp4" && !mp4_url) mp4_url = *surl;
            }
        }
    }
    M3u8Opts opts;
    opts.ext = "mp4";
    auto [formats, subtitles] = ctx.m3u8_formats_and_subtitles(hls_url.value_or(""), video_id, opts);
    formats.push_back(Value::object({
        {"url", str_or_null(mp4_url)},
        {"format", Value("mp4")},
    }));
    std::optional<std::string> title;
    if (const Value* plugins = jget(config, "plugins")) {
        if (const Value* t = jget(*plugins, "title")) title = jstr(*t, "title");
        if (!title) {
            if (const Value* ga = jget(*plugins, "googleAnalytics")) title = jstr(*ga, "title");
        }
        if (!title) {
            if (const Value* sh = jget(*plugins, "share")) title = jstr(*sh, "mediaTitle");
        }
    }
    std::optional<std::string> description;
    if (const Value* plugins = jget(config, "plugins")) {
        if (const Value* t = jget(*plugins, "title")) description = jstr(*t, "description");
    }
    Value info = Value::object({});
    info.set("id", Value(video_id.value_or("")));
    info.set("title", str_or_null(title));
    info.set("description", str_or_null(description));
    info.set("thumbnail", str_or_null(jstr(config, "poster")));
    info.set("formats", Value(std::move(formats)));
    info.set("subtitles", subtitles);
    return info;
IE_END

// ---- xboxclips.py ----
IE_CLASS(XboxClipsIE, "XboxClips",
         R"RE(https?://(?:www\.)?(?:xboxclips\.com|gameclips\.io)/(?:video\.php\?.*vid=|[^/]+/)(?P<id>[\da-f]{8}-(?:[\da-f]{4}-){3}[\da-f]{12}))RE")
    auto video_id = match_id(url);
    std::string page_url = url;
    if (url.find("/video.php") != std::string::npos) {
        auto qs = parse_qs(url);
        const auto* gt = qs.get("gamertag");
        const auto* vid = qs.get("vid");
        if (gt && !gt->empty() && vid && !vid->empty())
            page_url = "https://gameclips.io/" + gt->front() + "/" + vid->front();
    }
    auto webpage = ctx.webpage(page_url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    auto entries = ctx.html5_entries(page_url, *webpage, video_id);
    if (entries.empty()) throw ExtractorError("No video entries found");
    Value info = entries[0];
    auto title = meta_list_opt(ctx, {"og:title", "twitter:title"}, *webpage);
    std::optional<std::string> upload_date;
    try {
        std::regex rec_re(R"RE(>Recorded: (\d{2})-(Jan|Feb|Mar|Apr|May|Jun|Jul|Aug|Sep|Oct|Nov|Dec)-(\d{4}))RE");
        std::smatch m;
        if (std::regex_search(*webpage, m, rec_re)) {
            auto month = month_by_abbreviation(m[2].str());
            if (month) {
                std::string ms = std::to_string(*month);
                if (ms.size() < 2) ms = "0" + ms;
                upload_date = m[3].str() + ms + m[1].str();
            }
        }
    } catch (const std::regex_error&) {
    }
    auto size_s = html_rx_opt(ctx, {R"RE(>Size: ([^<]+)<)RE"}, *webpage, "file size");
    auto dur_s = html_rx_opt(ctx, {R"RE(>Duration: (\d+) Seconds<)RE"}, *webpage, "duration");
    auto views_s = html_rx_opt(ctx, {R"RE(>Views: (\d+)<)RE"}, *webpage, "view count");
    info.set("id", Value(video_id.value_or("")));
    info.set("title", str_or_null(title));
    info.set("upload_date", str_or_null(upload_date));
    info.set("filesize_approx", size_s ? ll_or_null(parse_filesize(*size_s)) : Value());
    info.set("duration", dur_s ? ll_or_null(str_to_int(*dur_s)) : Value());
    info.set("view_count", views_s ? ll_or_null(str_to_int(*views_s)) : Value());
    return info;
IE_END

// ---- bild.py ----
IE_CLASS(BildIE, "Bild",
         R"RE(https?://(?:www\.)?bild\.de/(?:[^/]+/)+(?P<display_id>[^/]+)-(?P<id>\d+)(?:,auto=true)?\.bild\.html)RE")
    auto [named, groups] = match_valid_url(url);
    std::string video_id = named.count("id") ? named.at("id") : "";
    std::string json_url = url.substr(0, url.find(".bild.html")) + ",view=json.bild.html";
    auto video_data = ctx.json(json_url, video_id);
    if (!video_data) throw ExtractorError("Unable to download video data", false, "", video_id);
    Value formats = Value::array({});
    if (const Value* clip_list = jget(*video_data, "clipList")) {
        if (clip_list->is_array() && !clip_list->as_array().empty()) {
            if (const Value* srces = jget(clip_list->as_array()[0], "srces")) {
                if (srces->is_array()) {
                    for (const Value& src : srces->as_array()) {
                        auto src_url = jstr(src, "src");
                        if (!src_url) continue;
                        std::string type = jstr(src, "type").value_or("");
                        if (type == "application/x-mpegURL") {
                            M3u8Opts opts;
                            opts.ext = "mp4";
                            opts.m3u8_id = "hls";
                            opts.fatal = false;
                            auto fmts = ctx.m3u8_formats(*src_url, video_id, opts);
                            for (auto& f : fmts) formats.as_array().push_back(f);
                        } else if (type == "video/mp4") {
                            formats.as_array().push_back(Value::object({
                                {"url", Value(*src_url)},
                                {"format_id", Value("http-mp4")},
                            }));
                        } else if (ctx.warn) {
                            ctx.warn("Skipping unsupported format type: \"" + type + "\"");
                        }
                    }
                }
            }
        }
    }
    Value info = Value::object({});
    info.set("id", Value(video_id));
    info.set("title", [&]() -> Value {
        auto t = jstr(*video_data, "title");
        return t ? Value(trim(unescape_html(*t))) : Value();
    }());
    info.set("description", [&]() -> Value {
        auto d = jstr(*video_data, "description");
        return d ? Value(unescape_html(*d)) : Value();
    }());
    info.set("formats", formats);
    info.set("thumbnail", str_or_null(jstr(*video_data, "poster")));
    info.set("duration", jget(*video_data, "durationSec")
                             ? ll_or_null(int_or_none(*jget(*video_data, "durationSec")))
                             : Value());
    return info;
IE_END

// ---- erocast.py ----
IE_CLASS(ErocastIE, "Erocast",
         R"RE(https?://(?:www\.)?erocast\.me/track/(?P<id>[0-9]+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    std::string start_pat = "<script>\\s*var song_data_" + video_id.value_or("") + "\\s*=";
    Value data = search_json(start_pat, *webpage, "data", video_id, "</script>");
    std::string media_url = jstr(data, "file_url").value_or(jstr(data, "stream_url").value_or(""));
    M3u8Opts opts;
    opts.ext = "m4a";
    opts.m3u8_id = "hls";
    auto formats = ctx.m3u8_formats(media_url, video_id, opts);
    Value info = Value::object({});
    info.set("id", Value(video_id.value_or("")));
    info.set("formats", Value(std::move(formats)));
    info.set("age_limit", Value(18));
    info.set("title", str_or_null(jstr(data, "title")));
    info.set("description", str_or_null(jstr(data, "description")));
    info.set("release_timestamp", [&]() -> Value {
        auto s = jstr(data, "created_at");
        if (!s) return Value();
        auto ts = parse_iso8601(*s);
        return ts ? Value(static_cast<double>(*ts)) : Value();
    }());
    info.set("modified_timestamp", [&]() -> Value {
        auto s = jstr(data, "updated_at");
        if (!s) return Value();
        auto ts = parse_iso8601(*s);
        return ts ? Value(static_cast<double>(*ts)) : Value();
    }());
    if (const Value* user = jget(data, "user")) {
        info.set("uploader", str_or_null(jstr(*user, "name")));
        info.set("uploader_id", str_or_null(jstr_or_num(*user, "id")));
        info.set("uploader_url", [&]() -> Value {
            auto u = jstr(*user, "permalink_url");
            if (!u) return Value();
            auto ok = url_or_none(*u);
            return ok ? Value(*ok) : Value();
        }());
    }
    info.set("thumbnail", [&]() -> Value {
        auto u = jstr(data, "artwork_url");
        if (!u) return Value();
        auto ok = url_or_none(*u);
        return ok ? Value(*ok) : Value();
    }());
    info.set("duration", jget(data, "duration") ? ll_or_null(int_or_none(*jget(data, "duration")))
                                                 : Value());
    info.set("view_count", jget(data, "plays") ? ll_or_null(int_or_none(*jget(data, "plays")))
                                                : Value());
    info.set("comment_count", jget(data, "comment_count")
                                  ? ll_or_null(int_or_none(*jget(data, "comment_count")))
                                  : Value());
    info.set("webpage_url", [&]() -> Value {
        auto u = jstr(data, "permalink_url");
        if (!u) return Value();
        auto ok = url_or_none(*u);
        return ok ? Value(*ok) : Value();
    }());
    return info;
IE_END

// ---- kinopoisk.py ----
IE_CLASS(KinoPoiskIE, "KinoPoisk",
         R"RE(https?://(?:www\.)?kinopoisk\.ru/film/(?P<id>\d+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage("https://ott-widget.kinopoisk.ru/v1/kp/", video_id, true,
                               std::nullopt, {{"kpId", video_id.value_or("")}});
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    auto data_s = rx_fatal(ctx,
                           {R"RE((?s)<script[^>]+type=["']application/json[^>]+>(.+?)<)RE"},
                           *webpage, "data");
    auto data = parse_json_ie(data_s, video_id);
    if (!data) throw ExtractorError("Invalid video data");
    const Value* models = jget(*data, "models");
    if (!models) throw ExtractorError("No models found");
    const Value* film = jget(*models, "filmStatus");
    Value film_v = film ? *film : Value::object({});
    std::string title = jstr(film_v, "title").value_or(jstr(film_v, "originalTitle").value_or(""));
    std::string playlist_uri;
    if (const Value* pe = jget(*models, "playlistEntity")) playlist_uri = jstr(*pe, "uri").value_or("");
    M3u8Opts opts;
    opts.ext = "mp4";
    opts.entry_protocol = "m3u8_native";
    opts.m3u8_id = "hls";
    auto formats = ctx.m3u8_formats(playlist_uri, video_id, opts);
    std::optional<std::string> description;
    for (const char* key : {"descriptscription", "description", "shortDescriptscription",
                            "shortDescription"}) {
        if (auto v = jstr(film_v, key)) {
            description = v;
            break;
        }
    }
    Value info = Value::object({});
    info.set("id", Value(video_id.value_or("")));
    info.set("title", Value(title));
    info.set("description", str_or_null(description));
    info.set("thumbnail", str_or_null(jstr(film_v, "coverUrl").has_value()
                                          ? jstr(film_v, "coverUrl")
                                          : jstr(film_v, "posterUrl")));
    info.set("duration", jget(film_v, "duration") ? ll_or_null(int_or_none(*jget(film_v, "duration")))
                                                   : Value());
    info.set("age_limit", jget(film_v, "restrictionAge")
                              ? ll_or_null(int_or_none(*jget(film_v, "restrictionAge")))
                              : Value());
    info.set("formats", Value(std::move(formats)));
    return info;
IE_END

// ---- parlview.py ----
IE_CLASS(ParlviewIE, "Parlview",
         R"RE(https?://(?:www\.)?aph\.gov\.au/News_and_Events/Watch_Read_Listen/ParlView/video/(?P<id>[^/?#]+))RE")
    auto video_id = match_id(url);
    auto resp = ctx.json("https://vodapi.aph.gov.au/api/search/parlview/" + video_id.value_or(""),
                         video_id);
    if (!resp) throw ExtractorError("Unable to download video data", false, "", video_id);
    const Value* details = jget(*resp, "videoDetails");
    Value det = details ? *details : Value::object({});
    std::string m3u8_url;
    std::optional<std::string> duration_s;
    if (const Value* files = jget(det, "files")) {
        if (const Value* file = jget(*files, "file")) {
            m3u8_url = jstr(*file, "url").value_or("");
            duration_s = jstr(*file, "duration");
        }
    }
    M3u8Opts opts;
    opts.ext = "mp4";
    auto [formats, subtitles] = ctx.m3u8_formats_and_subtitles(m3u8_url, video_id, opts);
    std::optional<double> duration;
    if (duration_s) {
        try {
            std::regex re(R"RE((\d+:\d+:\d+):\d+)RE");
            std::smatch m;
            if (std::regex_match(*duration_s, m, re)) duration = parse_duration(m[1].str());
        } catch (const std::regex_error&) {
        }
    }
    Value info = Value::object({});
    info.set("id", Value(video_id.value_or("")));
    info.set("formats", Value(std::move(formats)));
    info.set("subtitles", subtitles);
    info.set("title", str_or_null(jstr(det, "parlViewTitle").has_value()
                                      ? jstr(det, "parlViewTitle")
                                      : jstr(det, "title")));
    info.set("description", str_or_null(jstr(det, "parlViewDescription")));
    info.set("duration", num_or_null(duration));
    info.set("timestamp", [&]() -> Value {
        auto s = jstr(det, "recordingFrom");
        if (!s) return Value();
        auto ts = parse_iso8601(*s);
        return ts ? Value(static_cast<double>(*ts)) : Value();
    }());
    info.set("thumbnail", [&]() -> Value {
        auto u = jstr(det, "thumbUrl");
        if (!u) return Value();
        auto ok = url_or_none(*u);
        return ok ? Value(*ok) : Value();
    }());
    return info;
IE_END

// ---- stripchat.py ----
IE_CLASS(StripchatIE, "Stripchat", R"RE(https?://stripchat\.com/(?P<id>[^/?#]+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    Value data = search_json(R"RE(<script\b[^>]*>\s*window\.__PRELOADED_STATE__\s*=)RE",
                             *webpage, "data", video_id, "", R"({(?s:.+)})", true, std::nullopt,
                             [](const std::string& s) { return lowercase_escape(s); }, ctx.warn);
    const Value* view_cam = jget(data, "viewCam");
    if (view_cam) {
        if (const Value* show = jget(*view_cam, "show")) {
            if (show->is_object()) throw ExtractorError("Model is in a private show", true);
        }
        bool live = false;
        if (const Value* model = jget(*view_cam, "model")) {
            if (const Value* is_live = jget(*model, "isLive")) {
                live = is_live->is_bool() && is_live->as_bool();
            }
        }
        if (!live) throw UserNotLive("Model is not live");
    } else {
        throw UserNotLive("Model is not live");
    }
    std::string model_id;
    if (view_cam) {
        if (const Value* model = jget(*view_cam, "model")) {
            model_id = value_to_string(jget(*model, "id") ? *jget(*model, "id") : Value());
        }
    }
    std::vector<std::string> hosts;
    auto collect_hosts = [&](const Value& branch) {
        const Value* features = jget(branch, "features");
        if (!features) features = jget(branch, "featuresV2");
        if (!features) return;
        const Value* fallback = jget(*features, "hlsFallback");
        if (!fallback) return;
        const Value* domains = jget(*fallback, "fallbackDomains");
        if (!domains) return;
        if (domains->is_object()) {
            if (auto h = jstr(*domains, "hlsStreamHost")) hosts.push_back(*h);
        } else if (domains->is_array()) {
            for (const Value& d : domains->as_array()) {
                if (d.is_string()) hosts.push_back(d.as_string());
                else if (d.is_object()) {
                    if (auto h = jstr(d, "hlsStreamHost")) hosts.push_back(*h);
                }
            }
        }
    };
    if (const Value* config = jget(data, "config")) {
        if (const Value* d = jget(*config, "data")) collect_hosts(*d);
    }
    if (const Value* config_v3 = jget(data, "configV3")) {
        if (const Value* s = jget(*config_v3, "static")) collect_hosts(*s);
    }
    std::vector<Value> formats;
    for (const std::string& host : hosts) {
        M3u8Opts opts;
        opts.ext = "mp4";
        opts.m3u8_id = "hls";
        opts.fatal = false;
        opts.live = true;
        formats = ctx.m3u8_formats("https://edge-hls." + host + "/hls/" + model_id + "/master/" +
                                       model_id + "_auto.m3u8",
                                   video_id, opts);
        if (!formats.empty()) break;
    }
    if (formats.empty()) throw ExtractorError("Unable to extract stream host", true);
    Value info = Value::object({});
    info.set("id", Value(video_id.value_or("")));
    info.set("title", Value(video_id.value_or("")));
    info.set("description", str_or_null(og_desc(ctx, *webpage)));
    info.set("is_live", Value(true));
    info.set("formats", Value(std::move(formats)));
    info.set("age_limit", Value(18));
    return info;
IE_END

// ---- vocaroo.py ----
// The fetcher has no response headers, so the x-bz-upload-timestamp
// (Python: resp.headers) cannot be read; timestamp is left null.
IE_CLASS(VocarooIE, "Vocaroo",
         R"RE(https?://(?:www\.)?(?:vocaroo\.com|voca\.ro)/(?:embed/)?(?P<id>\w+))RE")
    auto audio_id = match_id(url);
    std::string sub = "media";
    if (audio_id && (audio_id->size() == 10 ||
                     (audio_id->size() == 12 && (*audio_id)[0] == '1')))
        sub = "media1";
    std::string media_url = "https://" + sub + ".vocaroo.com/mp3/" + audio_id.value_or("");
    FetchRequest req;
    req.url = media_url;
    req.video_id = audio_id;
    req.headers = {{"Referer", "https://vocaroo.com/"}};
    auto resp = ctx.fetch(req);
    if (!resp) throw ExtractorError("Unable to resolve media URL", false, "", audio_id);
    Value info = Value::object({});
    info.set("id", Value(audio_id.value_or("")));
    info.set("title", Value(""));
    info.set("url", Value(media_url));
    info.set("ext", Value("mp3"));
    info.set("timestamp", Value());
    info.set("vcodec", Value("none"));
    info.set("http_headers",
             Value::object({{"Referer", Value("https://vocaroo.com/")}}));
    return info;
IE_END

// ---- elonet.py ----
IE_CLASS(ElonetIE, "Elonet",
         R"RE(https?://elonet\.finna\.fi/Record/kavi\.elonet_elokuva_(?P<id>[0-9]+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    auto src_s = html_rx_fatal(
        ctx, {R"RE(id='video-data'[^>]+data-video-sources="([^"]+)")RE"}, *webpage, "json");
    auto sources = parse_json_ie(unescape_html(src_s), video_id);
    if (!sources || !sources->is_array() || sources->as_array().empty())
        throw ExtractorError("No video sources found");
    std::string src = jstr(sources->as_array()[0], "src").value_or("");
    auto ext = determine_ext(src);
    std::vector<Value> formats;
    Value subtitles = Value::object({});
    if (ext && *ext == "m3u8") {
        M3u8Opts opts;
        opts.fatal = false;
        auto res = ctx.m3u8_formats_and_subtitles(src, video_id, opts);
        formats = res.first;
        subtitles = res.second;
    } else if (ext && *ext == "mpd") {
        ManifestOpts opts;
        auto res = ctx.mpd_formats_and_subtitles(src, video_id, opts);
        formats = res.first;
        subtitles = res.second;
    } else {
        throw ExtractorError("Unknown streaming format " + ext.value_or(""), true);
    }
    Value info = Value::object({});
    info.set("id", Value(video_id.value_or("")));
    info.set("title", str_or_null(og_title(ctx, *webpage)));
    info.set("description", str_or_null(og_desc(ctx, *webpage)));
    info.set("thumbnail", str_or_null(og_thumb(ctx, *webpage)));
    info.set("formats", Value(std::move(formats)));
    info.set("subtitles", subtitles);
    return info;
IE_END

// ---- liputan6.py ----
IE_CLASS(Liputan6IE, "Liputan6",
         R"RE(https?://www\.liputan6\.com/\w+/read/\d+/(?P<id>[\w-]+))RE")
    auto display_id = match_id(url);
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", display_id);
    Value json_data = search_json(R"RE(window\.kmklabs\.gtm\s*=)RE", *webpage, "json_data",
                                  display_id);
    std::string video_id;
    if (const Value* videos = jget(json_data, "videos")) {
        if (const Value* v1 = jget(*videos, "video_1")) video_id = jstr(*v1, "video_id").value_or("");
    }
    return url_result("https://www.vidio.com/watch/" + video_id + "-" + display_id.value_or(""),
                      "Vidio", display_id);
IE_END

// ---- cgtn.py ----
IE_CLASS(CGTNIE, "CGTN",
         R"RE(https?://news\.cgtn\.com/news/[0-9]{4}-[0-9]{2}-[0-9]{2}/[a-zA-Z0-9-]+-(?P<id>[a-zA-Z0-9-]+)/index\.html)RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    auto download_url = html_rx_fatal(ctx, {R"RE(data-video ="(?P<url>.+m3u8)")RE"}, *webpage,
                                      "download_url");
    auto datetime_s = html_rx_opt(ctx, {R"RE(<span class="date">\s*(.+?)\s*</span>)RE"}, *webpage,
                                  "datetime_str");
    auto category = html_rx_opt(ctx, {R"RE(<span class="section">\s*(.+?)\s*</span>)RE"}, *webpage,
                                "category");
    auto author = rx_opt(ctx, {R"RE(<div class="news-author-name">\s*(.+?)\s*</div>)RE"}, *webpage,
                         "author");
    M3u8Opts opts;
    opts.ext = "mp4";
    opts.entry_protocol = "m3u8_native";
    opts.m3u8_id = "hls";
    auto formats = ctx.m3u8_formats(download_url, video_id, opts);
    Value info = Value::object({});
    info.set("id", Value(video_id.value_or("")));
    info.set("title", str_or_null(og_title(ctx, *webpage)));
    info.set("description", str_or_null(og_desc(ctx, *webpage)));
    info.set("thumbnail", str_or_null(og_thumb(ctx, *webpage)));
    info.set("formats", Value(std::move(formats)));
    info.set("categories", category ? Value::array({Value(*category)}) : Value());
    info.set("creators", author ? Value::array({Value(trim(*author))}) : Value());
    info.set("timestamp", [&]() -> Value {
        if (!datetime_s) return Value();
        auto ts = unified_timestamp(trim(*datetime_s));
        if (!ts) return Value();
        return Value(static_cast<double>(*ts - 8 * 3600));
    }());
    return info;
IE_END

// ---- hitrecord.py ----
IE_CLASS(HitRecordIE, "HitRecord",
         R"RE(https?://(?:www\.)?hitrecord\.org/records/(?P<id>\d+))RE")
    auto video_id = match_id(url);
    auto video = ctx.json("https://hitrecord.org/api/web/records/" + video_id.value_or(""),
                          video_id);
    if (!video) throw ExtractorError("Unable to download video data", false, "", video_id);
    Value tags = Value::array({});
    if (const Value* tag_list = jget(*video, "tags")) {
        if (tag_list->is_array()) {
            for (const Value& t : tag_list->as_array()) {
                if (t.is_object()) {
                    if (auto text = jstr(t, "text")) tags.as_array().push_back(Value(*text));
                }
            }
        }
    }
    Value info = Value::object({});
    info.set("id", Value(video_id.value_or("")));
    std::optional<std::string> video_url;
    if (const Value* su = jget(*video, "source_url")) video_url = jstr(*su, "mp4_url");
    info.set("url", str_or_null(video_url));
    info.set("title", str_or_null(jstr(*video, "title")));
    info.set("description", [&]() -> Value {
        auto b = jstr(*video, "body");
        if (!b) return Value();
        auto c = clean_html(*b);
        return c ? Value(*c) : Value();
    }());
    info.set("duration", jget(*video, "duration")
                             ? num_or_null(float_or_none(*jget(*video, "duration"), 1000))
                             : Value());
    info.set("timestamp", jget(*video, "created_at_i")
                              ? ll_or_null(int_or_none(*jget(*video, "created_at_i")))
                              : Value());
    if (const Value* user = jget(*video, "user")) {
        info.set("uploader", str_or_null(jstr(*user, "username")));
        info.set("uploader_id", str_or_null(
            jget(*user, "id") ? str_or_none(*jget(*user, "id")) : std::nullopt));
    }
    info.set("view_count", jget(*video, "total_views_count")
                               ? ll_or_null(int_or_none(*jget(*video, "total_views_count")))
                               : Value());
    info.set("like_count", jget(*video, "hearts_count")
                               ? ll_or_null(int_or_none(*jget(*video, "hearts_count")))
                               : Value());
    info.set("comment_count", jget(*video, "comments_count")
                                  ? ll_or_null(int_or_none(*jget(*video, "comments_count")))
                                  : Value());
    info.set("tags", tags);
    return info;
IE_END

// ---- zhihu.py ----
IE_CLASS(ZhihuIE, "Zhihu", R"RE(https?://(?:www\.)?zhihu\.com/zvideo/(?P<id>[0-9]+))RE")
    auto video_id = match_id(url);
    auto zvideo = ctx.json("https://www.zhihu.com/api/v4/zvideos/" + video_id.value_or(""),
                           video_id);
    if (!zvideo) throw ExtractorError("Unable to download video data", false, "", video_id);
    Value formats = Value::array({});
    const Value* video = jget(*zvideo, "video");
    Value video_v = video ? *video : Value::object({});
    if (const Value* playlist = jget(video_v, "playlist")) {
        if (playlist->is_object()) {
            for (const auto& [format_id, q] : playlist->as_object()) {
                auto play_url = jstr(q, "url");
                if (!play_url) play_url = jstr(q, "play_url");
                if (!play_url) continue;
                formats.as_array().push_back(Value::object({
                    {"asr", jget(q, "sample_rate") ? ll_or_null(int_or_none(*jget(q, "sample_rate"))) : Value()},
                    {"filesize", jget(q, "size") ? ll_or_null(int_or_none(*jget(q, "size"))) : Value()},
                    {"format_id", Value(format_id)},
                    {"fps", jget(q, "fps") ? ll_or_null(int_or_none(*jget(q, "fps"))) : Value()},
                    {"height", jget(q, "height") ? ll_or_null(int_or_none(*jget(q, "height"))) : Value()},
                    {"tbr", jget(q, "bitrate") ? num_or_null(float_or_none(*jget(q, "bitrate"))) : Value()},
                    {"url", Value(*play_url)},
                    {"width", jget(q, "width") ? ll_or_null(int_or_none(*jget(q, "width"))) : Value()},
                }));
            }
        }
    }
    const Value* author = jget(*zvideo, "author");
    Value author_v = author ? *author : Value::object({});
    Value info = Value::object({});
    info.set("id", Value(video_id.value_or("")));
    info.set("title", str_or_null(jstr(*zvideo, "title")));
    info.set("formats", formats);
    info.set("thumbnail", str_or_null(jstr(video_v, "thumbnail").has_value()
                                          ? jstr(video_v, "thumbnail")
                                          : jstr(*zvideo, "image_url")));
    info.set("uploader", str_or_null(jstr(author_v, "name")));
    info.set("timestamp", jget(*zvideo, "published_at")
                              ? ll_or_null(int_or_none(*jget(*zvideo, "published_at")))
                              : Value());
    info.set("uploader_id", str_or_null(jstr(author_v, "id")));
    info.set("uploader_url", [&]() -> Value {
        auto token = jstr(author_v, "url_token");
        return token ? Value("https://www.zhihu.com/people/" + *token) : Value();
    }());
    info.set("duration", jget(video_v, "duration")
                             ? num_or_null(float_or_none(*jget(video_v, "duration")))
                             : Value());
    info.set("view_count", jget(*zvideo, "play_count")
                               ? ll_or_null(int_or_none(*jget(*zvideo, "play_count")))
                               : Value());
    info.set("like_count", jget(*zvideo, "liked_count")
                               ? ll_or_null(int_or_none(*jget(*zvideo, "liked_count")))
                               : Value());
    info.set("comment_count", jget(*zvideo, "comment_count")
                                  ? ll_or_null(int_or_none(*jget(*zvideo, "comment_count")))
                                  : Value());
    return info;
IE_END

// ---- rockstargames.py ----
IE_CLASS(RockstarGamesIE, "RockstarGames",
         R"RE(https?://(?:www\.)?rockstargames\.com/videos(?:/video/|#?/?\?.*\bvideo=)(?P<id>\d+))RE")
    auto video_id = match_id(url);
    auto resp = ctx.json("https://www.rockstargames.com/videoplayer/videos/get-video.json",
                         video_id, true, std::nullopt,
                         {{"id", video_id.value_or("")}, {"locale", "en_us"}});
    if (!resp) throw ExtractorError("Unable to download video data", false, "", video_id);
    const Value* video = jget(*resp, "video");
    Value video_v = video ? *video : Value::object({});
    Value formats = Value::array({});
    if (const Value* fp = jget(video_v, "files_processed")) {
        if (const Value* mp4s = jget(*fp, "video/mp4")) {
            if (mp4s->is_array()) {
                for (const Value& v : mp4s->as_array()) {
                    auto src = jstr(v, "src");
                    if (!src) continue;
                    std::optional<long long> height;
                    auto res = jstr(v, "resolution");
                    if (res) {
                        try {
                            std::regex re(R"RE(^(\d+)[pP]$)RE");
                            std::smatch m;
                            if (std::regex_match(*res, m, re)) height = str_to_int(m[1].str());
                        } catch (const std::regex_error&) {
                        }
                    }
                    formats.as_array().push_back(Value::object({
                        {"url", Value(proto_relative_url(*src, "https:"))},
                        {"format_id", str_or_null(res)},
                        {"height", ll_or_null(height)},
                    }));
                }
            }
        }
    }
    if (formats.as_array().empty()) {
        if (auto yt = jstr(video_v, "youtube_id")) return url_result(*yt, "Youtube");
    }
    Value info = Value::object({});
    info.set("id", Value(video_id.value_or("")));
    info.set("title", str_or_null(jstr(video_v, "title")));
    info.set("description", str_or_null(jstr(video_v, "description")));
    info.set("thumbnail", [&]() -> Value {
        auto s = jstr(video_v, "screencap");
        return s ? Value(proto_relative_url(*s, "https:")) : Value();
    }());
    info.set("timestamp", [&]() -> Value {
        auto s = jstr(video_v, "created");
        if (!s) return Value();
        auto ts = parse_iso8601(*s);
        return ts ? Value(static_cast<double>(*ts)) : Value();
    }());
    info.set("formats", formats);
    return info;
IE_END

namespace {
void add(std::vector<std::shared_ptr<InfoExtractor>>& out, InfoExtractor* ie) {
    out.emplace_back(ie);
}
}  // namespace

void register_group5_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out) {
    add(out, new FilmArchivIE());
    add(out, new AudioBoomIE());
    add(out, new BigoIE());
    add(out, new NobelPrizeIE());
    add(out, new TweakersIE());
    add(out, new USATodayIE());
    add(out, new ZeeNewsIE());
    add(out, new AitubeKZVideoIE());
    add(out, new EttuTvIE());
    add(out, new GameStarIE());
    add(out, new NascarClassicsIE());
    add(out, new UrortIE());
    add(out, new WimbledonIE());
    add(out, new MaarivIE());
    add(out, new MagentaMusikIE());
    add(out, new MetacriticIE());
    add(out, new Screen9IE());
    add(out, new XboxClipsIE());
    add(out, new BildIE());
    add(out, new ErocastIE());
    add(out, new KinoPoiskIE());
    add(out, new ParlviewIE());
    add(out, new StripchatIE());
    add(out, new VocarooIE());
    add(out, new ElonetIE());
    add(out, new Liputan6IE());
    add(out, new CGTNIE());
    add(out, new HitRecordIE());
    add(out, new ZhihuIE());
    add(out, new RockstarGamesIE());
}

}  // namespace ytdlp
