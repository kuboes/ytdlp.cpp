#include "extractors_group9.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <regex>
#include <set>

#include "cookies.hpp"
#include "extractor_common.hpp"
#include "extractor_manifests.hpp"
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
std::optional<std::string> og_prop(ExtractContext& ctx, const std::string& prop,
                                   const std::string& html) {
    return og_search_property({prop}, html, std::nullopt, nonfatal_opts(ctx));
}
std::optional<std::string> meta_opt(ExtractContext& ctx, const std::string& name,
                                    const std::string& html) {
    return html_search_meta({name}, html, std::nullopt, nonfatal_opts(ctx));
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

std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

// Minimal _yield_json_ld (group6's copy, verbatim): parsed
// application/ld+json blocks, arrays flattened to their objects.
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

// Fatal HTML search (throws RegexNotFoundError on no match).
std::string html_rx_fatal(ExtractContext& ctx, const std::vector<std::string>& pats,
                          const std::string& text, const std::string& name) {
    SearchOpts o;
    o.warn = ctx.warn;
    auto v = html_search_regex(pats, text, name, o);
    if (!v || !v->is_string()) throw RegexNotFoundError("Unable to extract " + name);
    return v->as_string();
}

// Text of a direct child element (trimmed), or nullopt.
std::optional<std::string> xml_child_text(const XmlNode* parent, const std::string& tag) {
    if (!parent) return std::nullopt;
    const XmlNode* child = parent->find_child(tag);
    if (!child) return std::nullopt;
    std::string t = trim(child->text);
    if (t.empty()) return std::nullopt;
    return t;
}

}  // namespace

// ---- class macro (same shape as extractors_group1.cpp) ----

#define IE_CLASS(name, key, valid)                                    \
    class name : public InfoExtractor {                              \
    public:                                                          \
        std::string ie_key() const override { return key; }         \
        std::string valid_url() const override { return valid; }    \
        Value real_extract(const std::string& url, ExtractContext& ctx) override {

#define IE_END } };

// ---- toongoggles.py ----
// _call_api is a GET with query params; the test fetcher matches the
// action path prefix (query order is std::map order in C++).
IE_CLASS(ToonGogglesIE, "ToonGoggles",
         R"RE(https?://(?:www\.)?toongoggles\.com/shows/(?P<show_id>\d+)(?:/[^/]+/episodes/(?P<episode_id>\d+))?)RE")
    auto mv = match_valid_url(url);
    std::string show_id = mv.second.size() > 1 ? mv.second[1] : "";
    std::string episode_id = mv.second.size() > 2 ? mv.second[2] : "";
    auto call_api = [&](const std::string& action, const std::string& page_id,
                        std::map<std::string, std::string> query) {
        query["for_ng"] = "1";
        query["for_web"] = "1";
        query["show_meta"] = "1";
        query["version"] = "7.0";
        auto r = download_json(ctx.fetch, "http://api.toongoggles.com/" + action, page_id,
                               std::nullopt, true, std::nullopt, {}, query, nullptr, ctx.warn);
        if (!r) throw ExtractorError("Unable to download API JSON");
        return *r;
    };
    auto parse_episode = [&](const Value& episode_data) {
        std::string title = episode_data.get_string("episode_name");
        const Value* eid = episode_data.find("episode_id");
        Value ep_id = eid ? *eid : Value();
        std::string entry_id = jstr(episode_data, "entry_id").value_or("");
        Value cats = Value();
        if (const Value* c = episode_data.find("categories")) cats = *c;
        Value extra = Value::object({
            {"thumbnail", str_or_null(jstr(episode_data, "thumbnail_url"))},
            {"description", str_or_null(jstr(episode_data, "description"))},
            {"duration", num_or_null(parse_duration(episode_data.find("hms") ? *episode_data.find("hms") : Value()))},
            {"series", str_or_null(jstr(episode_data, "show_name"))},
            {"season_number", ll_or_null(jint_opt(episode_data.find("season_num")))},
            {"episode_id", ep_id},
            {"episode", Value(title)},
            {"episode_number", ll_or_null(jint_opt(episode_data.find("episode_num")))},
            {"categories", cats},
        });
        std::optional<std::string> vid;
        if (eid && eid->is_string()) vid = eid->as_string();
        else if (eid && eid->is_number()) vid = jstr_or_num(episode_data, "episode_id");
        return url_result("kaltura:513551:" + entry_id, std::string("Kaltura"), vid,
                          title, true, extra);
    };
    if (!episode_id.empty()) {
        Value data = call_api("search", episode_id,
                              {{"filter", "episode"}, {"id", episode_id}});
        const Value* objects = data.find("objects");
        if (!objects || !objects->is_array() || objects->as_array().empty())
            throw ExtractorError("Unable to extract episode data");
        return parse_episode(objects->as_array()[0]);
    }
    Value show_data = call_api("getepisodesbyshow", show_id,
                               {{"max", "1000000000"}, {"showid", show_id}});
    std::vector<Value> entries;
    if (const Value* objects = show_data.find("objects"); objects && objects->is_array()) {
        for (const Value& ep : objects->as_array()) entries.push_back(parse_episode(ep));
    }
    return playlist_result(Value(entries), show_id, jstr(show_data, "show_name"));
IE_END

// ---- democracynow.py ----
IE_CLASS(DemocracynowIE, "democracynow",
         R"RE(https?://(?:www\.)?democracynow\.org/(?P<id>[^\?]*))RE")
    std::string display_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::string json_str = rx_fatal(
        ctx, {R"RE(<script[^>]+type="text/json"[^>]*>\s*({[^>]+}))RE"}, *webpage, "json");
    auto json_data = parse_json_ie(json_str, display_id);
    if (!json_data) throw ExtractorError("Unable to extract JSON data");
    std::string title = json_data->get_string("title");
    std::vector<Value> formats;
    std::optional<std::string> video_id;
    for (const char* key : {"file", "audio", "video", "high_res_video"}) {
        auto media_url = jstr(*json_data, key);
        if (!media_url || media_url->empty()) continue;
        std::string joined = urljoin(url, *media_url).value_or(*media_url);
        size_t q = joined.find('?');
        if (q != std::string::npos) joined = joined.substr(0, q);
        if (!video_id) {
            std::string base = url_basename(joined);
            size_t dot = base.rfind('.');
            std::string stem = dot == std::string::npos ? base : base.substr(0, dot);
            video_id = remove_start(stem, "dn");
        }
        formats.push_back(Value::object({
            {"url", Value(joined)},
            {"vcodec", std::string(key) == "audio" ? Value("none") : Value()},
        }));
    }
    Value subtitles = Value::object({});
    auto add_sub = [&](const std::string& lang, const std::string& sub_url) {
        Value arr = Value::array({});
        if (const Value* cur = subtitles.find(lang); cur && cur->is_array()) arr = *cur;
        std::vector<Value> items = arr.as_array();
        items.push_back(Value::object({{"url", Value(sub_url)}}));
        subtitles.set(lang, Value(items));
    };
    if (auto cf = jstr(*json_data, "caption_file")) add_sub("en", *cf);
    if (const Value* caps = json_data->find("captions"); caps && caps->is_array()) {
        for (const Value& item : caps->as_array()) {
            auto sub_url = jstr(item, "url");
            if (!sub_url) continue;
            std::string lang = jstr(item, "language").value_or("");
            // Python: .lower() or default 'en'.
            for (char& c : lang) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (lang.empty()) lang = "en";
            add_sub(lang, *sub_url);
        }
    }
    return Value::object({
        {"id", Value(video_id.value_or(display_id))},
        {"title", Value(title)},
        {"description", str_or_null(og_desc(ctx, *webpage))},
        {"thumbnail", str_or_null(jstr(*json_data, "image"))},
        {"subtitles", subtitles},
        {"formats", Value(formats)},
    });
IE_END

// ---- truth.py ----
IE_CLASS(TruthIE, "Truth",
         R"RE(https?://truthsocial\.com/@[^/?#]+(?:/posts)?/(?P<id>\d+))RE")
    std::string video_id = match_id(url).value_or("");
    auto status = ctx.json("https://truthsocial.com/api/v1/statuses/" + video_id, video_id);
    if (!status) throw ExtractorError("Unable to download API JSON");
    std::string media_url;
    if (const Value* atts = status->find("media_attachments");
        atts && atts->is_array() && !atts->as_array().empty())
        media_url = atts->as_array()[0].get_string("url");
    if (media_url.empty()) throw ExtractorError("Unable to extract media URL");
    std::optional<std::string> description;
    if (auto content = jstr(*status, "content")) {
        if (auto cleaned = clean_html(*content))
            description = strip_or_none(Value(*cleaned));
    }
    std::optional<std::string> uploader_id;
    std::optional<std::string> uploader;
    if (const Value* account = status->find("account")) {
        uploader_id = strip_or_none(account->find("username") ? *account->find("username") : Value());
        uploader = strip_or_none(account->find("display_name") ? *account->find("display_name") : Value());
    }
    std::optional<long long> timestamp;
    if (auto created = jstr(*status, "created_at")) timestamp = unified_timestamp(*created);
    return Value::object({
        {"id", Value(video_id)},
        {"url", Value(media_url)},
        {"title", Value("")},
        {"description", str_or_null(description)},
        {"timestamp", ll_or_null(timestamp)},
        {"uploader", str_or_null(uploader)},
        {"uploader_id", str_or_null(uploader_id)},
        {"uploader_url", uploader_id ? Value("https://truthsocial.com/@" + *uploader_id) : Value()},
        {"repost_count", ll_or_null(jint_opt(status->find("reblogs_count")))},
        {"like_count", ll_or_null(jint_opt(status->find("favourites_count")))},
        {"comment_count", ll_or_null(jint_opt(status->find("replies_count")))},
    });
IE_END

// ---- telegraaf.py ----
IE_CLASS(TelegraafIE, "Telegraaf",
         R"RE(https?://(?:www\.)?telegraaf\.nl/video/(?P<id>\d+))RE")
    std::string article_id = match_id(url).value_or("");
    std::string gql_query = "{\n  article(uid: " + article_id + ") {\n    videos {\n      videoId\n    }\n  }\n}";
    auto gql = ctx.json("https://app.telegraaf.nl/graphql", article_id, true, std::nullopt,
                        {{"query", gql_query}},
                        {{"User-Agent", "De Telegraaf/6.8.11 (Android 11; en_US)"}});
    if (!gql) throw ExtractorError("Unable to download GraphQL JSON");
    std::string video_id;
    {
        const Value* videos = nullptr;
        if (const Value* data = gql->find("data"); data)
            if (const Value* article = data->find("article"); article)
                videos = article->find("videos");
        if (!videos || !videos->is_array() || videos->as_array().empty())
            throw ExtractorError("Unable to extract video id");
        video_id = videos->as_array()[0].get_string("videoId");
    }
    auto playlist = ctx.json("https://content.tmgvideo.nl/playlist/item=" + video_id + "/playlist.json",
                             video_id);
    if (!playlist) throw ExtractorError("Unable to download playlist JSON");
    const Value* items = playlist->find("items");
    if (!items || !items->is_array() || items->as_array().empty())
        throw ExtractorError("Unable to extract playlist item");
    const Value& item = items->as_array()[0];
    std::string title = item.get_string("title");
    std::vector<Value> formats;
    if (const Value* locations = item.find("locations")) {
        if (const Value* adaptive = locations->find("adaptive"); adaptive && adaptive->is_array()) {
            for (const Value& location : adaptive->as_array()) {
                auto manifest_url = jstr(location, "src");
                if (!manifest_url || manifest_url->empty()) continue;
                auto ext = determine_ext(*manifest_url);
                if (ext == "m3u8") {
                    M3u8Opts opts;
                    opts.ext = "mp4";
                    opts.m3u8_id = "hls";
                    opts.fatal = false;
                    auto fmts = ctx.m3u8_formats(*manifest_url, video_id, opts);
                    formats.insert(formats.end(), fmts.begin(), fmts.end());
                } else if (ext == "mpd") {
                    ManifestOpts opts;
                    opts.mpd_id = "dash";
                    opts.fatal = false;
                    auto fmts = ctx.mpd_formats(*manifest_url, video_id, opts);
                    formats.insert(formats.end(), fmts.begin(), fmts.end());
                } else if (ctx.warn) {
                    ctx.warn("Unknown adaptive format " + *ext);
                }
            }
        }
        if (const Value* progressive = locations->find("progressive");
            progressive && progressive->is_array()) {
            for (const Value& location : progressive->as_array()) {
                std::optional<std::string> src;
                if (const Value* sources = location.find("sources");
                    sources && sources->is_array() && !sources->as_array().empty())
                    src = jstr(sources->as_array()[0], "src");
                if (!src || src->empty()) continue;
                auto label = jstr(location, "label");
                formats.push_back(Value::object({
                    {"url", Value(*src)},
                    {"width", ll_or_null(jint_opt(location.find("width")))},
                    {"height", ll_or_null(jint_opt(location.find("height")))},
                    {"format_id", Value("http" + (label ? "-" + *label : ""))},
                }));
            }
        }
    }
    std::optional<long long> timestamp;
    if (auto dc = jstr(item, "datecreated")) timestamp = parse_iso8601(*dc, ' ');
    return Value::object({
        {"id", Value(video_id)},
        {"title", Value(title)},
        {"description", str_or_null(jstr(item, "description"))},
        {"formats", Value(formats)},
        {"duration", ll_or_null(jint_opt(item.find("duration")))},
        {"thumbnail", str_or_null(jstr(item, "poster"))},
        {"timestamp", ll_or_null(timestamp)},
    });
IE_END
// ---- tviplayer.py ----
// _real_initialize (wmsAuthSign token fetch) is folded into _real_extract:
// the token is the whole body of the matrix page.
IE_CLASS(TVIPlayerIE, "TVIPlayer",
         R"RE(https?://tviplayer\.iol\.pt(/programa/[\w-]+/[a-f0-9]+)?/\w+/(?P<id>\w+))RE")
    std::string video_id = match_id(url).value_or("");
    auto token_page = ctx.webpage("https://services.iol.pt/matrix?userId=", "wmsAuthSign");
    if (!token_page) throw ExtractorError("Unable to download wmsAuthSign token");
    std::string token = trim(*token_page);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    JsonTransform js_tf = [](const std::string& s) { return js_to_json(s); };
    Value json_data = search_json(R"(\sopts\s*=\s*\{\s*video\s*:\s*\[)", *webpage, "JSON data",
                                  video_id, "", R"({(?s:.+)})", true, std::nullopt, js_tf, ctx.warn);
    std::string video_url = json_data.get_string("videoUrl");
    M3u8Opts mopts;
    mopts.ext = "mp4";
    auto fmts_subs = ctx.m3u8_formats_and_subtitles(video_url + "?wmsAuthSign=" + token, video_id, mopts);
    std::optional<long long> season_number;
    for (const Value& item : yield_json_ld(*webpage, video_id)) {
        if (jstr(item, "@type") == "TVEpisode") {
            season_number = jint_opt(item.find("seasonNumber"));
            break;
        }
    }
    std::optional<std::string> cover = jstr(json_data, "cover");
    if (!cover) cover = og_thumb(ctx, *webpage);
    return Value::object({
        {"id", Value(video_id)},
        {"title", Value(jstr(json_data, "title").value_or(og_title(ctx, *webpage).value_or("")))},
        {"thumbnail", str_or_null(cover)},
        {"duration", ll_or_null(jint_opt(json_data.find("duration")))},
        {"formats", Value(fmts_subs.first)},
        {"subtitles", fmts_subs.second},
        {"season_number", ll_or_null(season_number)},
        {"episode_number", ll_or_null(jint_opt(json_data.find("episodeNum")))},
    });
IE_END

// ---- dlive.py ----
IE_CLASS(DLiveVODIE, "dlive:vod",
         R"RE(https?://(?:www\.)?dlive\.tv/p/(?P<uploader_id>.+?)\+(?P<id>[^/?#&]+))RE")
    auto mv = match_valid_url(url);
    std::string uploader_id = mv.first["uploader_id"];
    std::string vod_id = mv.first["id"];
    std::string body = "{\"query\": \"query {\\n  pastBroadcast(permlink:\\\"" + uploader_id + "+" +
        vod_id + "\\\") {\\n    content\\n    createdAt\\n    length\\n    playbackUrl\\n    title\\n    thumbnailUrl\\n    viewCount\\n  }\\n}\"}";
    auto result_json = download_json(ctx.fetch, "https://graphigo.prd.dlive.tv/", vod_id,
                                     std::nullopt, true, body);
    if (!result_json) throw ExtractorError("Unable to download API JSON");
    const Value* broadcast = nullptr;
    if (const Value* data = result_json->find("data"); data)
        broadcast = data->find("pastBroadcast");
    if (!broadcast) throw ExtractorError("Unable to extract broadcast");
    M3u8Opts opts;
    opts.ext = "mp4";
    opts.entry_protocol = "m3u8_native";
    auto formats = ctx.m3u8_formats(jstr(*broadcast, "playbackUrl").value_or(""), vod_id, opts);
    return Value::object({
        {"id", Value(vod_id)},
        {"title", Value(broadcast->get_string("title"))},
        {"uploader_id", Value(uploader_id)},
        {"formats", Value(formats)},
        {"description", str_or_null(jstr(*broadcast, "content"))},
        {"thumbnail", str_or_null(jstr(*broadcast, "thumbnailUrl"))},
        {"timestamp", ll_or_null(broadcast->find("createdAt") ? int_or_none(*broadcast->find("createdAt"), 1000) : std::nullopt)},
        {"view_count", ll_or_null(jint_opt(broadcast->find("viewCount")))},
    });
IE_END

IE_CLASS(DLiveStreamIE, "dlive:stream",
         // Note: Python has (?!p/) here; PyRegex has no lookaround, so the
         // exclusion is dropped — DLiveVODIE is registered first and wins
         // /p/ URLs in dispatch.
         R"RE(https?://(?:www\.)?dlive\.tv/(?P<id>[\w.-]+))RE")
    std::string display_name = match_id(url).value_or("");
    std::string body = "{\"query\": \"query {\\n  userByDisplayName(displayname:\\\"" +
        display_name + "\\\") {\\n    livestream {\\n      content\\n      createdAt\\n      title\\n      thumbnailUrl\\n      watchingCount\\n    }\\n    username\\n  }\\n}\"}";
    auto result_json = download_json(ctx.fetch, "https://graphigo.prd.dlive.tv/", display_name,
                                     std::nullopt, true, body);
    if (!result_json) throw ExtractorError("Unable to download API JSON");
    const Value* user = nullptr;
    if (const Value* data = result_json->find("data"); data)
        user = data->find("userByDisplayName");
    if (!user) throw ExtractorError("Unable to extract user");
    const Value* livestream = user->find("livestream");
    if (!livestream) throw ExtractorError("Unable to extract livestream");
    std::string username = user->get_string("username");
    M3u8Opts opts;
    opts.ext = "mp4";
    auto formats = ctx.m3u8_formats("https://live.prd.dlive.tv/hls/live/" + username + ".m3u8",
                                    display_name, opts);
    return Value::object({
        {"id", Value(display_name)},
        {"title", Value(livestream->get_string("title"))},
        {"uploader", Value(display_name)},
        {"uploader_id", Value(username)},
        {"formats", Value(formats)},
        {"description", str_or_null(jstr(*livestream, "content"))},
        {"thumbnail", str_or_null(jstr(*livestream, "thumbnailUrl"))},
        {"is_live", Value(true)},
        {"timestamp", ll_or_null(livestream->find("createdAt") ? int_or_none(*livestream->find("createdAt"), 1000) : std::nullopt)},
        {"view_count", ll_or_null(jint_opt(livestream->find("watchingCount")))},
    });
IE_END

// ---- jove.py ----
IE_CLASS(JoveIE, "Jove",
         R"RE(https?://(?:www\.)?jove\.com/video/(?P<id>[0-9]+))RE")
    std::string video_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::string chapters_id = html_rx_fatal(
        ctx, {R"RE(/video-chapters\?videoid=([0-9]+))RE"}, *webpage, "chapters id");
    auto chapters_xml = ctx.xml("http://www.jove.com/video-chapters?videoid=" + chapters_id, video_id);
    if (!chapters_xml) throw ExtractorError("Unable to download chapters XML");
    auto doc = parse_xml(*chapters_xml);
    if (!doc) throw ExtractorError("Unable to parse chapters XML");
    auto video_url = doc->attr("video");
    if (!video_url || video_url->empty()) throw ExtractorError("Failed to get the video URL");
    std::optional<std::string> title = html_search_meta({"citation_title"}, *webpage, "title");
    std::optional<std::string> publish_date;
    if (auto pd = html_search_meta({"citation_publication_date"}, *webpage, std::nullopt,
                                   nonfatal_opts(ctx)))
        publish_date = unified_strdate(*pd);
    std::optional<long long> comment_count;
    if (auto cc = html_rx_opt(ctx, {R"RE(<meta name="num_comments" content="(\d+) Comments?")RE"},
                              *webpage, "comment count"))
        comment_count = int_or_none(Value(*cc));
    return Value::object({
        {"id", Value(video_id)},
        {"title", Value(title.value_or(""))},
        {"url", Value(*video_url)},
        {"thumbnail", str_or_null(og_thumb(ctx, *webpage))},
        {"description", str_or_null(html_rx_opt(
            ctx, {R"RE(<div id="section_body_summary"><p class="jove_content">(.+?)</p>)RE"},
            *webpage, "description"))},
        {"upload_date", str_or_null(publish_date)},
        {"comment_count", ll_or_null(comment_count)},
    });
IE_END

// ---- screenrec.py ----
IE_CLASS(ScreenRecIE, "ScreenRec",
         R"RE(https?://(?:www\.)?screenrec\.com/share/(?P<id>\w{10}))RE")
    std::string video_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    JsonTransform js_tf = [](const std::string& s) { return js_to_json(s); };
    std::optional<std::string> clip_id;
    {
        Value vars = search_json(R"(var\s+vars\s*=)", *webpage, "player vars", video_id, "",
                                 R"({(?s:.+)})", false, std::nullopt, js_tf, ctx.warn);
        if (const Value* c = vars.find("clip_id"); c && c->is_string()) clip_id = c->as_string();
    }
    if (!clip_id) {
        Value params = search_json(R"(var\s+params\s*=)", *webpage, "player params", video_id,
                                   "", R"({(?s:.+)})", true, std::nullopt, js_tf, ctx.warn);
        clip_id = jstr(params, "live_id");
    }
    if (!clip_id) throw ExtractorError("Unable to extract clip id");
    std::map<std::string, std::string> query = {
        {"l", "info"}, {"a", "xmlClipPath"}, {"page_url", url}, {"clip_id", *clip_id},
        {"version", "5"}, {"preview", "0"}, {"timezone_offset", "0"}, {"init", "true"},
    };
    auto info_xml = download_xml(ctx.fetch, "https://service.webvideocore.net/", video_id,
                                 std::nullopt, true, std::nullopt, {}, query);
    if (!info_xml) throw ExtractorError("Unable to download info XML");
    auto doc = parse_xml(*info_xml);
    if (!doc) throw ExtractorError("Unable to parse info XML");
    const XmlNode* info_node = doc->find_path("info");
    std::string m3u8_url;
    if (info_node) {
        if (auto u = xml_child_text(info_node, "url")) m3u8_url = *u;
    }
    if (m3u8_url.empty()) throw ExtractorError("Unable to extract m3u8 URL");
    const XmlNode* meta_node = info_node ? info_node->find_child("meta") : nullptr;
    std::optional<std::string> thumb;
    std::optional<std::string> upload_date;
    std::optional<std::string> description;
    std::optional<std::string> title;
    if (meta_node) {
        thumb = xml_child_text(meta_node, "clip_image");
        if (auto d = xml_child_text(meta_node, "clip_date_created")) upload_date = unified_strdate(*d);
        description = xml_child_text(meta_node, "clip_long_descr");
        if (!description) description = xml_child_text(meta_node, "clip_descr");
        title = xml_child_text(meta_node, "clip_title");
    }
    M3u8Opts opts;
    opts.ext = "mp4";
    auto formats = ctx.m3u8_formats(m3u8_url, video_id, opts);
    if (!thumb) thumb = og_thumb(ctx, *webpage);
    return Value::object({
        {"id", Value(video_id)},
        {"formats", Value(formats)},
        {"thumbnail", str_or_null(thumb)},
        {"upload_date", str_or_null(upload_date)},
        {"description", str_or_null(description)},
        {"title", str_or_null(title)},
    });
IE_END

// ---- noodlemagazine.py ----
IE_CLASS(NoodleMagazineIE, "NoodleMagazine",
         R"RE(https?://(?:www|adult\.)?noodlemagazine\.com/watch/(?P<id>[0-9-_]+))RE")
    std::string video_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::string title = og_title(ctx, *webpage).value_or("");
    std::optional<double> duration;
    if (auto d = meta_opt(ctx, "video:duration", *webpage)) duration = parse_duration(*d);
    std::string description = og_prop(ctx, "description", *webpage).value_or("");
    {
        const std::string suffix = " watch online hight quality video";
        size_t p = description.find(suffix);
        if (p != std::string::npos) description.erase(p, suffix.size());
    }
    std::vector<std::string> tags;
    {
        std::string raw = meta_opt(ctx, "video:tag", *webpage).value_or("");
        size_t start = 0;
        while (true) {
            size_t comma = raw.find(", ", start);
            if (comma == std::string::npos) { tags.push_back(raw.substr(start)); break; }
            tags.push_back(raw.substr(start, comma - start));
            start = comma + 2;
        }
    }
    std::optional<long long> view_count;
    if (auto v = meta_opt(ctx, "ya:ovs:views_total", *webpage)) view_count = parse_count(*v);
    std::optional<long long> like_count;
    if (auto v = meta_opt(ctx, "ya:ovs:likes", *webpage)) like_count = parse_count(*v);
    std::optional<std::string> upload_date;
    if (auto v = meta_opt(ctx, "ya:ovs:upload_date", *webpage))
        if (!v->empty()) upload_date = unified_strdate(*v);
    Value playlist_info = search_json(R"(window\.playlist\s*=)", *webpage, video_id, video_id);
    auto build_url = [](const std::string& path) {
        return urljoin("https://adult.noodlemagazine.com", path).value_or(path);
    };
    std::vector<Value> formats;
    if (const Value* sources = playlist_info.find("sources"); sources && sources->is_array()) {
        for (const Value& source : sources->as_array()) {
            auto file = jstr(source, "file");
            if (!file) continue;
            if (jstr(source, "type") == "hls") {
                M3u8Opts opts;
                opts.ext = "mp4";
                opts.fatal = false;
                opts.m3u8_id = "hls";
                auto fmts = ctx.m3u8_formats(build_url(*file), video_id, opts);
                formats.insert(formats.end(), fmts.begin(), fmts.end());
            } else {
                auto label = jstr(source, "label");
                formats.push_back(Value::object({
                    {"url", Value(build_url(*file))},
                    {"format_id", str_or_null(label)},
                    {"height", label ? ll_or_null(int_or_none(Value(*label))) : Value()},
                    {"ext", str_or_null(jstr(source, "type"))},
                }));
            }
        }
    }
    std::optional<std::string> thumbnail = og_prop(ctx, "image", *webpage);
    if (!thumbnail) thumbnail = jstr(playlist_info, "image");
    std::vector<Value> tag_vals;
    for (const auto& t : tags) tag_vals.push_back(Value(t));
    return Value::object({
        {"id", Value(video_id)},
        {"formats", Value(formats)},
        {"title", Value(title)},
        {"thumbnail", str_or_null(thumbnail)},
        {"duration", num_or_null(duration)},
        {"description", Value(description)},
        {"tags", Value(tag_vals)},
        {"view_count", ll_or_null(view_count)},
        {"like_count", ll_or_null(like_count)},
        {"upload_date", str_or_null(upload_date)},
        {"age_limit", Value(18)},
    });
IE_END

// ---- youjizz.py ----
IE_CLASS(YouJizzIE, "YouJizz",
         R"RE(https?://(?:\w+\.)?youjizz\.com/videos/(?:[^/#?]*-(?P<id>\d+)\.html|embed/(?P<embed_id>\d+)))RE")
    auto mv = match_valid_url(url);
    std::string video_id = mv.first["id"];
    if (video_id.empty()) video_id = mv.first["embed_id"];
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::string title = html_extract_title(*webpage).value_or("");
    std::vector<Value> formats;
    {
        auto enc_str = rx_opt(ctx, {R"RE([Ee]ncodings\s*=\s*(\[.+?\]);\n)RE"}, *webpage, "encodings");
        std::optional<Value> encodings;
        if (enc_str) encodings = parse_json_ie(*enc_str, video_id, nullptr, false);
        if (encodings && encodings->is_array()) {
            for (const Value& encoding : encodings->as_array()) {
                if (!encoding.is_object()) continue;
                auto format_url = jstr(encoding, "filename");
                if (!format_url) continue;
                auto valid = url_or_none(*format_url);
                if (!valid || valid->empty()) continue;
                if (determine_ext(*valid) == "m3u8") {
                    M3u8Opts opts;
                    opts.ext = "mp4";
                    opts.entry_protocol = "m3u8_native";
                    opts.m3u8_id = "hls";
                    opts.fatal = false;
                    auto fmts = ctx.m3u8_formats(*valid, video_id, opts);
                    formats.insert(formats.end(), fmts.begin(), fmts.end());
                } else {
                    std::optional<std::string> format_id = jstr(encoding, "name");
                    if (!format_id) format_id = jstr(encoding, "quality");
                    std::optional<long long> height;
                    if (format_id) {
                        if (auto h = rx_opt(ctx, {R"RE(^(\d+)[pP])RE"}, *format_id, "height"))
                            height = int_or_none(Value(*h));
                    }
                    formats.push_back(Value::object({
                        {"url", Value(*valid)},
                        {"format_id", str_or_null(format_id)},
                        {"height", ll_or_null(height)},
                    }));
                }
            }
        }
    }
    Value info_dict;
    if (!formats.empty()) {
        info_dict = Value::object({{"formats", Value(formats)}});
    } else {
        // YouJizz's HTML5 player has invalid HTML.
        std::string fixed = *webpage;
        size_t pos = 0;
        while ((pos = fixed.find("\"controls", pos)) != std::string::npos) {
            fixed.replace(pos, 9, "\" controls");
            pos += 11;
        }
        auto entries = ctx.html5_entries(url, fixed, video_id);
        if (entries.empty()) throw ExtractorError("Unable to extract HTML5 media");
        info_dict = entries[0];
    }
    std::optional<double> duration;
    if (auto d = rx_opt(ctx, {R"RE(<strong>Runtime:</strong>([^<]+))RE"}, *webpage, "duration"))
        duration = parse_duration(*d);
    auto uploader = rx_opt(ctx, {R"RE(<strong>Uploaded By:.*?<a[^>]*>([^<]+))RE"}, *webpage, "uploader");
    auto age = rta_search(*webpage);
    info_dict.set("id", Value(video_id));
    info_dict.set("title", Value(title));
    info_dict.set("age_limit", age ? Value(static_cast<double>(*age)) : Value());
    info_dict.set("duration", num_or_null(duration));
    info_dict.set("uploader", str_or_null(uploader));
    return info_dict;
IE_END

// ---- novaplay.py ----
// _access_token is fetched lazily in _real_extract (no _real_initialize).
IE_CLASS(NovaPlayIE, "NovaPlay",
         R"RE(https?://play\.nova\.bg/video/[^?#]+/(?P<id>\d+))RE")
    std::string video_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    auto token_json = ctx.json("https://play.nova.bg/api/client", std::nullopt);
    if (!token_json) throw ExtractorError("Unable to fetch access token");
    std::string access_token = token_json->get_string("accessToken");
    Value next_data = search_nextjs_data(*webpage, video_id);
    const Value* video_props = nullptr;
    if (const Value* props = next_data.find("props"); props)
        if (const Value* page_props = props->find("pageProps"); page_props)
            video_props = page_props->find("video");
    if (!video_props) throw ExtractorError("Unable to extract video data");
    auto streams = download_json(
        ctx.fetch, "https://nbg-api.fite.tv/api/v2/videos/" + video_id + "/streams", video_id,
        std::nullopt, true, std::nullopt,
        {{"x-flipps-user-agent", "Flipps/75/9.7"},
         {"x-flipps-version", "2022-05-17"},
         {"Authorization", "Bearer " + access_token}},
        {}, nullptr, ctx.warn);
    if (!streams || !streams->is_array() || streams->as_array().empty())
        throw ExtractorError("Unable to download streams JSON");
    std::string m3u8_url;
    if (const Value* links = streams->as_array()[0].find("links"); links)
        if (const Value* play = links->find("play"); play)
            m3u8_url = play->get_string("href");
    M3u8Opts opts;
    opts.ext = "mp4";
    opts.m3u8_id = "hls";
    auto formats = ctx.m3u8_formats(m3u8_url, video_id, opts);
    std::optional<long long> timestamp;
    if (auto pub = jstr(*video_props, "published_at")) timestamp = parse_iso8601(*pub);
    return Value::object({
        {"id", Value(video_id)},
        {"title", Value(video_props->get_string("title"))},
        {"alt_title", str_or_null(jstr(*video_props, "slug"))},
        {"thumbnail", str_or_null(og_thumb(ctx, *webpage))},
        {"description", str_or_null(og_desc(ctx, *webpage))},
        {"formats", Value(formats)},
        {"duration", num_or_null(parse_duration(video_props->find("duration") ? *video_props->find("duration") : Value()))},
        {"timestamp", ll_or_null(timestamp)},
        {"view_count", ll_or_null(jint_opt(video_props->find("view_count")))},
    });
IE_END

// ---- twentymin.py (_WORKING=False) ----
class TwentyMinutenIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "20min"; }
    bool working() const override { return false; }
    // Python's _VALID_URL is (?x) verbose; rewritten without (?x) here.
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?20min\.ch/(?:videotv/*\?.*?\bvid=|videoplayer/videoplayer\.html\?.*?\bvideoId@)(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto video = ctx.json("http://api.20min.ch/video/" + video_id + "/show", video_id);
        if (!video) throw ExtractorError("Unable to download API JSON");
        const Value* content = video->find("content");
        if (!content) throw ExtractorError("Unable to extract video data");
        std::string title = content->get_string("title");
        std::vector<Value> formats;
        int quality = 0;
        for (const auto& [format_id, suffix] : std::vector<std::pair<std::string, std::string>>{
                 {"sd", ""}, {"hd", "h"}}) {
            formats.push_back(Value::object({
                {"format_id", Value(format_id)},
                {"url", Value("http://podcast.20min-tv.ch/podcast/20min/" + video_id + suffix + ".mp4")},
                {"quality", Value(static_cast<double>(quality++))},
            }));
        }
        std::optional<long long> like_count;
        std::optional<long long> dislike_count;
        if (const Value* co = content->find("communityobject")) {
            like_count = jint_opt(co->find("thumbs_up"));
            dislike_count = jint_opt(co->find("thumbs_down"));
        }
        return Value::object({
            {"id", Value(video_id)},
            {"title", Value(title)},
            {"description", str_or_null(jstr(*content, "lead"))},
            {"thumbnail", str_or_null(jstr(*content, "thumbnail"))},
            {"like_count", ll_or_null(like_count)},
            {"dislike_count", ll_or_null(dislike_count)},
            {"formats", Value(formats)},
        });
    }
};

// ---- fivetv.py ----
// Python's _VALID_URL is (?x) verbose; rewritten without (?x) here.
IE_CLASS(FiveTVIE, "FiveTV",
         R"RE(https?://(?:www\.)?5-tv\.ru/(?:(?:[^/]+/)+(?P<id>\d+)|(?P<path>[^/?#]+)(?:[/?#])?))RE")
    auto mv = match_valid_url(url);
    std::string video_id = mv.first["id"];
    if (video_id.empty()) video_id = mv.first["path"];
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::string video_url = rx_fatal(
        ctx,
        {R"RE(<div[^>]+?class="(?:flow)?player[^>]+?data-href="([^"]+)")RE",
         R"RE(<a[^>]+?href="([^"]+)"[^>]+?class="videoplayer")RE"},
        *webpage, "video url");
    std::optional<std::string> title = generic_title("", *webpage);
    std::optional<long long> duration;
    if (auto d = og_prop(ctx, "video:duration", *webpage)) duration = int_or_none(Value(*d));
    return Value::object({
        {"id", Value(video_id)},
        {"url", Value(video_url)},
        {"title", Value(title.value_or(""))},
        {"description", str_or_null(og_desc(ctx, *webpage))},
        {"thumbnail", str_or_null(og_thumb(ctx, *webpage))},
        {"duration", ll_or_null(duration)},
    });
IE_END

// ---- rottentomatoes.py ----
IE_CLASS(RottenTomatoesIE, "RottenTomatoes",
         R"RE(https?://(?:www\.)?rottentomatoes\.com/m/(?P<playlist>[^/]+)(?:/(?P<tr>trailers)(?:/(?P<id>\w+))?)?)RE")
    auto mv = match_valid_url(url);
    std::string playlist = mv.first["playlist"];
    std::string trailers = mv.first["tr"];
    std::string video_id = mv.first["id"];
    std::string playlist_id = join_nonempty({playlist, trailers.empty() ? std::nullopt : std::optional<std::string>(trailers)});
    auto webpage = ctx.webpage(url, playlist_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value data = search_json(R"(<script[^>]+\bid=[\"'](?:heroV|v)ideos[\"'][^>]*>)", *webpage,
                             "data", playlist_id, "", R"(\[{(?s:.+)}\])");
    auto extract_videos = [&](const Value& videos) {
        std::vector<Value> out;
        if (!videos.is_array()) return out;
        for (const Value& video : videos.as_array()) {
            if (!video.is_object()) continue;
            auto public_id = jstr(video, "publicId");
            auto file = jstr(video, "file");
            auto type = jstr(video, "type");
            if (!public_id || !file || type != "hls") continue;
            M3u8Opts opts;
            opts.ext = "mp4";
            opts.m3u8_id = "hls";
            opts.fatal = false;
            auto formats = ctx.m3u8_formats(*file, playlist_id, opts);
            std::optional<std::string> thumb;
            if (auto img = jstr(video, "image")) thumb = url_or_none(*img);
            out.push_back(Value::object({
                {"formats", Value(formats)},
                {"id", Value(*public_id)},
                {"title", str_or_null(jstr(video, "title"))},
                {"description", str_or_null(jstr(video, "description"))},
                {"duration", num_or_null(fnum_opt(video.find("durationInSeconds")))},
                {"thumbnail", str_or_null(thumb)},
            }));
        }
        return out;
    };
    if (!video_id.empty()) {
        std::vector<Value> matches;
        if (data.is_array()) {
            for (const Value& v : data.as_array())
                if (jstr(v, "publicId") == video_id) matches.push_back(v);
        }
        if (matches.empty()) throw ExtractorError("Unable to extract video from webpage");
        auto entries = extract_videos(Value(matches));
        if (entries.empty()) throw ExtractorError("Unable to extract video from webpage");
        return entries[0];
    }
    auto entries = extract_videos(data);
    std::optional<std::string> playlist_title;
    if (auto el = get_element_by_class("scoreboard__title", *webpage))
        playlist_title = clean_html(*el);
    return playlist_result(Value(entries), playlist_id, playlist_title);
IE_END

// ---- oftv.py ----
// OfTV video: ZypeIE.extract_from_webpage yields a url_transparent
// redirect to the Zype embed URL (the full Zype extraction happens when
// YoutubeDL follows it), so only the embed URL is resolved here.
IE_CLASS(OfTVIE, "OfTV",
         R"RE(https?://(?:www\.)?of\.tv/video/(?P<id>\w+))RE")
    std::string video_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    auto zype_url = rx_opt(
        ctx,
        {R"RE(<script[^>]+src=["'](https?://player\.zype\.com/embed/[\da-fA-F]+\.(?:js|json|html)\?[^"'\s&]+)["'])RE"},
        *webpage, "zype url");
    if (!zype_url) throw ExtractorError("Unable to extract Zype embed URL");
    std::string creator = rx_fatal(
        ctx, {R"RE(<a[^>]+class="creator-name"[^>]+>([^<]+))RE"}, *webpage, "creator");
    Value extra = Value::object({{"creator", Value(creator)}});
    return url_result(*zype_url, std::string("Zype"), std::nullopt, std::nullopt, true, extra);
IE_END

IE_CLASS(OfTVPlaylistIE, "OfTVPlaylist",
         R"RE(https?://(?:www\.)?of\.tv/creators/(?P<id>[a-zA-Z0-9-]+)/?(?:$|[?#]))RE")
    std::string playlist_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, playlist_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value json_match = search_json(R"(var\s*remaining_videos\s*=)", *webpage, "oftv playlists",
                                   playlist_id, "", R"(\[.+\])");
    std::vector<std::string> matches;
    if (json_match.is_array()) {
        for (const Value& item : json_match.as_array()) {
            auto du = jstr(item, "discovery_url");
            if (du) matches.push_back(*du);
        }
    }
    return playlist_from_matches(matches, playlist_id);
IE_END

// ---- varzesh3.py (_WORKING=False) ----
class Varzesh3IE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Varzesh3"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?video\.varzesh3\.com/(?:[^/]+/)+(?P<id>[^/]+)/?)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string display_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, display_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        std::string video_url = rx_fatal(
            ctx, {R"RE(<source[^>]+src="([^"]+)")RE"}, *webpage, "video url");
        std::string title = remove_start(html_extract_title(*webpage).value_or(""),
                                         "ویدیو ورزش 3 | ");
        std::optional<std::string> description = html_rx_opt(
            ctx, {R"RE((?s)<div class="matn">(.+?)</div>)RE"}, *webpage, "description");
        if (!description) {
            auto meta = html_search_meta({"description"}, *webpage);
            if (meta) description = clean_html(*meta);
        }
        std::optional<std::string> thumbnail = og_thumb(ctx, *webpage);
        if (!thumbnail) {
            if (auto sharer = rx_opt(
                    ctx,
                    {R"RE(<a[^>]+href="(https?://www\.facebook\.com/sharer/sharer\.php?[^\"]+)")RE"},
                    *webpage, "facebook sharer URL")) {
                QueryParams qs = parse_qs(*sharer);
                if (const auto* imgs = qs.get("p[images][0]"); imgs && !imgs->empty())
                    thumbnail = imgs->at(0);
            }
        }
        std::optional<std::string> video_id = rx_opt(
            ctx, {R"RE(<link[^>]+rel='(?:canonical|shortlink)'[^>]+href='/\?p=([^']+)')RE"},
            *webpage, display_id);
        if (!video_id)
            video_id = rx_opt(ctx, {R"RE(var\s+VideoId\s*=\s*(\d+);)RE"}, *webpage, "video id");
        if (!video_id) video_id = display_id;
        return Value::object({
            {"url", Value(video_url)},
            {"id", Value(*video_id)},
            {"title", Value(title)},
            {"description", str_or_null(description)},
            {"thumbnail", str_or_null(thumbnail)},
        });
    }
};

// ---- netzkino.py ----
// The dehydrated query data is a LIST of CmsMovie dicts: traverse_obj's
// lambda filter only works over a list (over a dict it filters the dict's
// items and finds nothing), so the walk below mirrors that shape.
IE_CLASS(NetzkinoIE, "Netzkino",
         R"RE(https?://(?:www\.)?netzkino\.de/details/(?P<id>[^/?#]+))RE")
    std::string video_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value next_data = search_nextjs_data(*webpage, video_id);
    const Value* query = nullptr;
    if (const Value* props = next_data.find("props"); props)
        if (const Value* dehydrated = props->find("__dehydratedState"); dehydrated)
            if (const Value* queries = dehydrated->find("queries"); queries && queries->is_array()) {
                for (const Value& q : queries->as_array()) {
                    const Value* data = nullptr;
                    if (const Value* state = q.find("state"); state)
                        if (const Value* d1 = state->find("data"); d1)
                            data = d1->find("data");
                    if (!data || !data->is_array()) continue;
                    for (const Value& item : data->as_array()) {
                        if (jstr(item, "__typename") == "CmsMovie") { query = &item; break; }
                    }
                    if (query) break;
                }
            }
    if (!query) throw ExtractorError("Unable to extract movie data");
    // Python: report_drm raises 'This video is DRM protected'.
    if (const Value* licenses = query->find("licenses"); licenses)
        if (const Value* nodes = licenses->find("nodes"); nodes && nodes->is_array()) {
            for (const Value& node : nodes->as_array()) {
                if (const Value* props = node.find("properties"); props && props->is_array()) {
                    for (const Value& p : props->as_array()) {
                        if (p.is_string() && p.as_string() == "DRM")
                            throw ExtractorError("This video is DRM protected");
                    }
                }
            }
        }
    auto clean_list = [](const std::vector<std::optional<std::string>>& items) {
        std::vector<Value> out;
        for (const auto& item : items) {
            if (!item) continue;
            auto cleaned = clean_html(*item);
            if (cleaned && !cleaned->empty()) out.push_back(Value(*cleaned));
        }
        return Value(out);
    };
    auto person_names = [&](const Value* nodes_parent) {
        std::vector<std::optional<std::string>> names;
        if (!nodes_parent) return names;
        if (const Value* nodes = nodes_parent->find("nodes"); nodes && nodes->is_array()) {
            for (const Value& node : nodes->as_array()) {
                if (const Value* person = node.find("person"); person)
                    names.push_back(jstr(*person, "name"));
            }
        }
        return names;
    };
    std::vector<std::optional<std::string>> cast_names = person_names(query->find("cast"));
    std::vector<std::optional<std::string>> creator_names = person_names(query->find("directors"));
    {
        auto writers = person_names(query->find("writers"));
        creator_names.insert(creator_names.end(), writers.begin(), writers.end());
    }
    std::vector<std::optional<std::string>> category_names;
    if (const Value* cats = query->find("categories"); cats)
        if (const Value* nodes = cats->find("nodes"); nodes && nodes->is_array()) {
            for (const Value& node : nodes->as_array()) {
                if (const Value* cat = node.find("category"); cat)
                    category_names.push_back(jstr(*cat, "title"));
            }
        }
    std::optional<std::string> title;
    std::optional<std::string> alt_title;
    if (auto t = jstr(*query, "originalTitle")) {
        title = clean_html(*t);
        if (title && !title->empty()) alt_title = title;
    }
    std::optional<std::string> description;
    if (auto d = jstr(*query, "longSynopsis")) {
        description = clean_html(*d);
        if (description && description->empty()) description = std::nullopt;
    }
    std::optional<std::string> location;
    if (auto l = jstr(*query, "productionCountry")) {
        location = clean_html(*l);
        if (location && location->empty()) location = std::nullopt;
    }
    std::optional<std::string> thumbnail;
    if (const Value* cover = query->find("coverImage"); cover)
        if (auto mu = jstr(*cover, "masterUrl")) thumbnail = url_or_none(*mu);
    std::optional<std::string> video_url;
    if (const Value* vs = query->find("videoSource"); vs)
        if (auto pmd = jstr(*vs, "pmdUrl"))
            video_url = urljoin("https://pmd.netzkino-seite.netzkino.de/", *pmd);
    return Value::object({
        {"id", Value(video_id)},
        {"title", str_or_null(title)},
        {"age_limit", ll_or_null(jint_opt(query->find("fskRating")))},
        {"alt_title", str_or_null(alt_title)},
        {"cast", clean_list(cast_names)},
        {"creators", clean_list(creator_names)},
        {"categories", clean_list(category_names)},
        {"description", str_or_null(description)},
        {"duration", ll_or_null(jint_opt(query->find("runtimeInSeconds")))},
        {"location", str_or_null(location)},
        {"release_year", ll_or_null(jint_opt(query->find("productionYear")))},
        {"thumbnail", str_or_null(thumbnail)},
        {"url", str_or_null(video_url)},
    });
IE_END

void register_group9_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out) {
    auto add = [&out](InfoExtractor* ie) { out.emplace_back(ie); };
    add(new ToonGogglesIE());
    add(new DemocracynowIE());
    add(new TruthIE());
    add(new TelegraafIE());
    add(new TVIPlayerIE());
    add(new DLiveVODIE());
    add(new DLiveStreamIE());
    add(new JoveIE());
    add(new ScreenRecIE());
    add(new NoodleMagazineIE());
    add(new YouJizzIE());
    add(new NovaPlayIE());
    add(new TwentyMinutenIE());
    add(new FiveTVIE());
    add(new RottenTomatoesIE());
    add(new OfTVIE());
    add(new OfTVPlaylistIE());
    add(new Varzesh3IE());
    add(new NetzkinoIE());
}

}  // namespace ytdlp
