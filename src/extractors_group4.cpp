#include "extractors_group4.hpp"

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
std::string rx_group_fatal(ExtractContext& ctx, const std::vector<std::string>& pats,
                           const std::string& text, const std::string& name,
                           const std::string& group) {
    SearchOpts o;
    o.warn = ctx.warn;
    auto v = search_regex_group(pats, text, name, group, o);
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
std::optional<std::string> obj_str(const Value& v, const char* key) {
    const Value* f = v.find(key);
    return (f && f->is_string()) ? std::optional<std::string>(f->as_string()) : std::nullopt;
}
const Value* obj_get(const Value& v, const char* key) {
    return v.find(key);
}

// JSON navigation helpers (same shape as extractors_group3.cpp).
const Value* jget(const Value& v, const std::string& key) {
    if (!v.is_object()) return nullptr;
    return v.find(key);
}
std::optional<std::string> jstr(const Value& v, const std::string& key) {
    const Value* f = jget(v, key);
    if (f && f->is_string()) return f->as_string();
    return std::nullopt;
}
// Stringify a JSON value (numbers come back as integers in real pages).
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

// Strip any of the given chars from both ends (Python str.strip(chars)).
std::string strip_chars(const std::string& s, const std::string& chars) {
    size_t a = s.find_first_not_of(chars);
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(chars);
    return s.substr(a, b - a + 1);
}

std::string to_lower(const std::string& s) {
    std::string out = s;
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

// Hostname of an http(s) URL (Python: urllib.parse.urlparse(url).hostname).
std::string url_hostname(const std::string& url) {
    size_t scheme = url.find("://");
    size_t start = scheme == std::string::npos ? 0 : scheme + 3;
    size_t end = url.find_first_of("/?#:", start);
    return url.substr(start, end == std::string::npos ? std::string::npos : end - start);
}

// All (group1, group2) captures of a plain ECMAScript pattern.
std::vector<std::pair<std::string, std::string>> regex_findall2(
    const std::string& pattern, const std::string& text) {
    std::vector<std::pair<std::string, std::string>> out;
    try {
        std::regex re(pattern);
        auto begin = std::sregex_iterator(text.begin(), text.end(), re);
        for (auto it = begin; it != std::sregex_iterator(); ++it) {
            const std::smatch& m = *it;
            if (m.size() >= 3) out.emplace_back(m[1].str(), m[2].str());
        }
    } catch (const std::regex_error&) {
    }
    return out;
}

// Python's _og_search_* / _html_search_meta all default to fatal=False.
SearchOpts nonfatal_opts(ExtractContext& ctx) {
    SearchOpts o;
    o.fatal = false;
    o.warn = ctx.warn;
    return o;
}
std::optional<std::string> og_prop(ExtractContext& ctx, const std::string& prop,
                                   const std::string& html) {
    return og_search_property({prop}, html, std::nullopt, nonfatal_opts(ctx));
}
std::optional<std::string> og_title(ExtractContext& ctx, const std::string& html) {
    auto o = nonfatal_opts(ctx);
    return og_search_title(html, o);
}
std::optional<std::string> og_desc(ExtractContext& ctx, const std::string& html) {
    auto o = nonfatal_opts(ctx);
    return og_search_description(html, o);
}
std::optional<std::string> og_thumb(ExtractContext& ctx, const std::string& html) {
    auto o = nonfatal_opts(ctx);
    return og_search_thumbnail(html, o);
}
std::optional<std::string> meta_opt(ExtractContext& ctx, const std::string& name,
                                    const std::string& html) {
    return html_search_meta({name}, html, std::nullopt, nonfatal_opts(ctx));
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

// ---- shiey.py ----
// VimeoIE._extract_url is inlined: the oembed HTML carries a
// player.vimeo.com iframe, and Vimeo smuggles the referer into it.
IE_CLASS(ShieyIE, "Shiey", R"RE(https?://(?:www\.)?shiey\.com/videos/v/(?P<id>[^/?#]+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    auto element = ctx.search(
        {R"RE((<div\b[^>]+data-controller="VideoEmbed"[^>]*>))RE"}, webpage.value_or(""),
        "video embed");
    if (!element || !element->is_string()) throw ExtractorError("No video embed found");
    Value attrs = extract_attributes(element->as_string());
    auto config_s = jstr(attrs, "data-config-embed-video");
    if (!config_s) throw ExtractorError("No video embed config found");
    auto parsed = parse_json_ie(*config_s, video_id);
    if (!parsed) throw ExtractorError("Invalid video embed config");
    auto oembed = jstr(*parsed, "oembedHtml");
    if (!oembed) throw ExtractorError("No oembed HTML found");
    auto vimeo_url = rx_group_opt(
        ctx, {R"RE(<iframe[^>]+?src=(["\'])(?P<url>(?:https?:)?//player\.vimeo\.com/video/\d+.*?)\1)RE"},
        *oembed, "vimeo url", "url");
    if (!vimeo_url) throw ExtractorError("No vimeo URL found");
    std::string vurl = *vimeo_url;
    if (vurl.rfind("//", 0) == 0) vurl = "https:" + vurl;
    return url_result(smuggle_url(vurl, Value::object({{"referer", Value(url)}})), "Vimeo");
IE_END

// ---- footyroom.py ----
// StreamableIE._extract_url is inlined: the payload HTML carries a
// streamable.com iframe (InfoExtractor._extract_url compatibility shim).
IE_CLASS(FootyRoomIE, "FootyRoom", R"RE(https?://footyroom\.com/matches/(?P<id>\d+))RE")
    auto playlist_id = match_id(url);
    auto webpage = ctx.webpage(url, playlist_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", playlist_id);
    auto media_s = rx_fatal(ctx, {R"RE(DataStore\.media\s*=\s*([^;]+))RE"}, *webpage, "media data");
    auto playlist = parse_json_ie(media_s, playlist_id);
    if (!playlist) throw ExtractorError("Invalid media data");
    std::string title = og_title(ctx, *webpage).value_or("");
    Value entries = Value::array({});
    if (playlist->is_array()) {
        for (const Value& video : playlist->as_array()) {
            auto payload = jstr(video, "payload");
            if (!payload) continue;
            auto streamable = rx_group_opt(
                ctx,
                {R"RE(<iframe[^>]+src=(["\'])(?P<url>(?:https?:)?//streamable\.com/.+?)\1)RE"},
                *payload, "streamable url", "url");
            if (!streamable) continue;
            std::string surl = *streamable;
            if (surl.rfind("//", 0) == 0) surl = "https:" + surl;
            entries.as_array().push_back(url_result(surl, "Streamable"));
        }
    }
    return playlist_result(entries, playlist_id, title);
IE_END

// ---- aliexpress.py ----
IE_CLASS(AliExpressLiveIE, "AliExpressLive", R"RE(https?://live\.aliexpress\.com/live/(?P<id>\d+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    auto params_s = rx_fatal(ctx, {R"RE((?s)runParams\s*=\s*({.+?})\s*;?\s*var)RE"}, *webpage,
                             "runParams");
    auto data = parse_json_ie(params_s, video_id);
    if (!data) throw ExtractorError("Invalid runParams");
    auto stream_url = jstr(*data, "replyStreamUrl");
    M3u8Opts opts;
    opts.ext = "mp4";
    opts.m3u8_id = "hls";
    auto formats = ctx.m3u8_formats(stream_url.value_or(""), video_id, opts);
    std::optional<std::string> uploader;
    if (const Value* fb = jget(*data, "followBar")) uploader = jstr(*fb, "name");
    Value info = Value::object({});
    info.set("id", Value(video_id.value_or("")));
    info.set("title", str_or_null(jstr(*data, "title")));
    info.set("thumbnail", str_or_null(jstr(*data, "coverUrl")));
    info.set("uploader", str_or_null(uploader));
    info.set("timestamp", num_or_null(float_or_none(
        jget(*data, "startTimeLong") ? *jget(*data, "startTimeLong") : Value(), 1000)));
    info.set("formats", Value(std::move(formats)));
    return info;
IE_END

// ---- hypem.py ----
IE_CLASS(HypemIE, "Hypem", R"RE(https?://(?:www\.)?hypem\.com/track/(?P<id>[0-9a-z]{5}))RE")
    auto track_id = match_id(url);
    auto webpage = ctx.webpage(url, track_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", track_id);
    auto tracks_s = html_rx_fatal(
        ctx,
        {R"RE((?s)<script\s+type="application/json"\s+id="displayList-data">(.+?)</script>)RE"},
        *webpage, "tracks");
    auto tracks_json = parse_json_ie(tracks_s, track_id);
    if (!tracks_json) throw ExtractorError("Invalid tracks data");
    const Value* tracks = jget(*tracks_json, "tracks");
    if (!tracks || !tracks->is_array() || tracks->as_array().empty())
        throw ExtractorError("No tracks found");
    const Value& track = tracks->as_array()[0];
    std::string tid = jstr_or_num(track, "id").value_or("");
    std::string title = jstr(track, "song").value_or("");
    std::string key = jstr(track, "key").value_or("");
    auto serve = ctx.json("http://hypem.com/serve/source/" + tid + "/" + key, tid, true,
                          std::nullopt, {}, {{"Content-Type", "application/json"}});
    Value info = Value::object({});
    info.set("id", Value(tid));
    info.set("url", str_or_null(serve ? jstr(*serve, "url") : std::nullopt));
    info.set("ext", Value("mp3"));
    info.set("title", Value(title));
    info.set("uploader", str_or_null(jstr(track, "artist")));
    info.set("duration", ll_or_null(int_or_none(
        jget(track, "time") ? *jget(track, "time") : Value())));
    info.set("timestamp", ll_or_null(int_or_none(
        jget(track, "ts") ? *jget(track, "ts") : Value())));
    info.set("track", Value(title));
    return info;
IE_END

// ---- historicfilms.py ----
IE_CLASS(HistoricFilmsIE, "HistoricFilms",
         R"RE(https?://(?:www\.)?historicfilms\.com/(?:tapes/|play)(?P<id>\d+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    auto tape_id = rx_fatal(ctx, {R"RE(class="tapeId"[^>]*>([^<]+)<)RE",
                                 R"RE(tapeId\s*:\s*"([^"]+)")RE"},
                            *webpage, "tape id");
    auto thumb = meta_opt(ctx, "thumbnailUrl", *webpage);
    if (!thumb) thumb = og_thumb(ctx, *webpage);
    auto dur_s = meta_opt(ctx, "duration", *webpage);
    Value info = Value::object({});
    info.set("id", Value(video_id.value_or("")));
    info.set("url", Value("http://www.historicfilms.com/video/" + tape_id + "_" +
                          video_id.value_or("") + "_web.mov"));
    info.set("title", str_or_null(og_title(ctx, *webpage)));
    info.set("description", str_or_null(og_desc(ctx, *webpage)));
    info.set("thumbnail", str_or_null(thumb));
    info.set("duration", dur_s ? num_or_null(parse_duration(*dur_s)) : Value());
    return info;
IE_END

// ---- videoken.py ----
IE_CLASS(VideoKenPlayerIE, "VideoKenPlayer",
         R"RE(https?://player\.videoken\.com/embed/slideslive-(?P<id>\d+))RE")
    auto video_id = match_id(url).value_or("");
    std::string slideslive_id = remove_start(video_id, "slideslive-");
    std::string video_url = "https://slideslive.com/embed/" + slideslive_id;
    // Python: _create_slideslive_url(None, video_id, url) with referer=url.
    if (url_or_none(url)) {
        video_url = update_url_query(
            video_url,
            {{"embed_parent_url", {url}},
             {"embed_container_origin", {"https://" + url_hostname(url)}}});
    }
    return url_result(video_url, "SlidesLive", video_id);
IE_END

// ---- reverbnation.py ----
IE_CLASS(ReverbNationIE, "ReverbNation",
         R"RE(https?://(?:www\.)?reverbnation\.com/.*?/song/(?P<id>\d+).*?$)RE")
    auto song_id = match_id(url);
    auto api_res = ctx.json("https://api.reverbnation.com/song/" + song_id.value_or(""),
                            song_id);
    if (!api_res) throw ExtractorError("Unable to download song info", false, "", song_id);
    Value thumbnails = Value::array({});
    for (const char* key : {"thumbnail", "image"}) {
        auto thumb = jstr(*api_res, key);
        if (!thumb) continue;
        thumbnails.as_array().push_back(Value::object({
            {"url", Value(*thumb)},
            {"preference", Value(qualities_quality({"thumbnail", "image"}, key))},
        }));
    }
    const Value* artist = jget(*api_res, "artist");
    Value info = Value::object({});
    info.set("id", Value(song_id.value_or("")));
    info.set("title", str_or_null(jstr(*api_res, "name")));
    info.set("url", str_or_null(jstr(*api_res, "url")));
    info.set("uploader", str_or_null(artist ? jstr(*artist, "name") : std::nullopt));
    info.set("uploader_id", str_or_null(
        artist ? str_or_none(jget(*artist, "id") ? *jget(*artist, "id") : Value())
               : std::nullopt));
    info.set("thumbnails", thumbnails);
    info.set("ext", Value("mp3"));
    info.set("vcodec", Value("none"));
    return info;
IE_END

// ---- megaphone.py ----
IE_CLASS(MegaphoneIE, "Megaphone", R"RE(https?://player\.megaphone\.fm/(?P<id>[A-Z0-9]+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    auto title = og_prop(ctx, "audio:title", *webpage);
    auto author = og_prop(ctx, "audio:artist", *webpage);
    auto thumbnail = og_thumb(ctx, *webpage);
    auto episode_s = rx_fatal(ctx, {R"RE((?s)var\s+episode\s*=\s*(\{.+?\});)RE"}, *webpage,
                              "episode JSON");
    auto episode = parse_json_ie(episode_s, video_id,
                                 [](const std::string& s) { return js_to_json(s); });
    if (!episode) throw ExtractorError("Invalid episode data");
    std::string media_url = proto_relative_url(jstr(*episode, "mediaUrl").value_or(""), "https:");
    Value formats = Value::array({Value::object({{"url", Value(media_url)}})});
    Value info = Value::object({});
    info.set("id", Value(video_id.value_or("")));
    info.set("thumbnail", str_or_null(thumbnail));
    info.set("title", str_or_null(title));
    info.set("creators", author ? Value::array({Value(*author)}) : Value());
    const Value* dur = jget(*episode, "duration");
    info.set("duration", dur ? *dur : Value());
    info.set("formats", formats);
    return info;
IE_END

// ---- fczenit.py ----
IE_CLASS(FczenitIE, "Fczenit", R"RE(https?://(?:www\.)?fc-zenit\.ru/video/(?P<id>[0-9]+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    auto msi_id = rx_fatal(ctx, {R"RE((?s)config\s*=\s*{.+?video_id\s*:\s*'([^']+)')RE"},
                           *webpage, "msi id");
    auto msi = ctx.json("http://player.fc-zenit.ru/msi/video", msi_id, true, std::nullopt,
                        {{"video", msi_id}});
    if (!msi) throw ExtractorError("Unable to download video data", false, "", video_id);
    const Value* data = jget(*msi, "data");
    if (!data) throw ExtractorError("No video data found");
    Value formats = Value::array({});
    if (const Value* quals = jget(*data, "qualities")) {
        if (quals->is_array()) {
            for (const Value& q : quals->as_array()) {
                auto qurl = jstr(q, "url");
                if (!qurl) continue;
                auto label = jstr(q, "label");
                formats.as_array().push_back(Value::object({
                    {"format_id", str_or_null(label)},
                    {"url", Value(*qurl)},
                    {"height", ll_or_null(label ? int_or_none(Value(*label)) : std::nullopt)},
                }));
            }
        }
    }
    Value tags = Value::array({});
    if (const Value* tag_list = jget(*data, "tags")) {
        if (tag_list->is_array()) {
            for (const Value& tag : tag_list->as_array()) {
                auto label = jstr(tag, "label");
                if (label) tags.as_array().push_back(Value(*label));
            }
        }
    }
    Value info = Value::object({});
    info.set("id", Value(video_id.value_or("")));
    info.set("title", str_or_null(jstr(*data, "name")));
    info.set("thumbnail", str_or_null(jstr(*data, "preview")));
    info.set("formats", formats);
    info.set("duration", num_or_null(float_or_none(
        jget(*data, "duration") ? *jget(*data, "duration") : Value())));
    info.set("timestamp", ll_or_null(int_or_none(
        jget(*data, "date") ? *jget(*data, "date") : Value())));
    info.set("tags", tags);
    return info;
IE_END

// ---- teletask.py ----

class TeleTaskIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "TeleTask"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?tele-task\.de/archive/video/html5/(?P<id>[0-9]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto lecture_id = match_id(url);
        auto webpage = ctx.webpage(url, lecture_id);
        if (!webpage) throw ExtractorError("Unable to download webpage", false, "", lecture_id);
        auto title = html_rx_fatal(ctx, {R"RE(itemprop="name">([^<]+)</a>)RE"}, *webpage, "title");
        auto date_s = html_rx_opt(ctx, {R"RE(Date:</td><td>([^<]+)</td>)RE"}, *webpage, "date");
        std::optional<std::string> upload_date;
        if (date_s) upload_date = unified_strdate(*date_s);
        Value entries = Value::array({});
        for (const auto& [format_id, video_url] : regex_findall2(
                 R"RE(<video class="([^"]+)"[^>]*>\s*<source src="([^"]+)")RE", *webpage)) {
            entries.as_array().push_back(Value::object({
                {"id", Value(lecture_id.value_or("") + "-" + format_id)},
                {"url", Value(video_url)},
                {"title", Value(title)},
                {"upload_date", str_or_null(upload_date)},
            }));
        }
        return playlist_result(entries, lecture_id, title);
    }
};

// ---- movingimage.py ----
IE_CLASS(MovingImageIE, "MovingImage", R"RE(https?://movingimage\.nls\.uk/film/(?P<id>\d+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    auto m3u8_url = html_rx_fatal(ctx, {R"RE(file\s*:\s*"([^"]+)")RE"}, *webpage,
                                  "m3u8 manifest URL");
    M3u8Opts opts;
    opts.ext = "mp4";
    opts.entry_protocol = "m3u8_native";
    auto formats = ctx.m3u8_formats(m3u8_url, video_id, opts);
    auto search_field = [&](const std::string& field, bool fatal) -> std::optional<std::string> {
        std::string pat = "<span\\s+class=\"field_title\">" + field +
                          ":</span>\\s*<span\\s+class=\"field_content\">([^<]+)</span>";
        if (fatal) return html_rx_fatal(ctx, {pat}, *webpage, "title");
        return html_rx_opt(ctx, {pat}, *webpage, "title");
    };
    auto title_raw = search_field("Title", true);
    std::string title = strip_chars(unescape_html(title_raw.value_or("")), "()[]");
    auto desc_raw = search_field("Description", false);
    auto dur_raw = search_field("Running time", false);
    auto thumbnail = rx_opt(ctx, {R"RE(image\s*:\s*'([^']+)')RE"}, *webpage, "thumbnail");
    Value info = Value::object({});
    info.set("id", Value(video_id.value_or("")));
    info.set("formats", Value(std::move(formats)));
    info.set("title", Value(title));
    info.set("description", str_or_null(desc_raw ? unescape_html(*desc_raw)
                                                 : std::optional<std::string>()));
    info.set("duration", dur_raw ? num_or_null(parse_duration(*dur_raw)) : Value());
    info.set("thumbnail", str_or_null(thumbnail));
    return info;
IE_END

// ---- godtube.py ----

class GodTubeIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "GodTube"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?godtube\.com/watch/\?v=(?P<id>[\da-zA-Z]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url).value_or("");
        auto config = ctx.xml("http://www.godtube.com/resource/mediaplayer/" +
                                  to_lower(video_id) + ".xml",
                              video_id);
        if (!config)
            throw ExtractorError("Unable to download player config", false, "", video_id);
        auto media = ctx.xml("http://www.godtube.com/media/xml/?v=" + video_id, video_id);
        if (!media) throw ExtractorError("Unable to download media XML", false, "", video_id);
        auto date_s = xml_find_text(*config, "date");
        auto dur_s = xml_find_text(*config, "duration");
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("url", str_or_null(xml_find_text(*config, "file")));
        info.set("title", str_or_null(xml_find_text(*media, "title")));
        info.set("thumbnail", str_or_null(xml_find_text(*config, "image")));
        info.set("timestamp", date_s ? ll_or_null(parse_iso8601(*date_s)) : Value());
        info.set("uploader", str_or_null(xml_find_text(*config, "author")));
        info.set("duration", dur_s ? num_or_null(parse_duration(*dur_s)) : Value());
        return info;
    }
};

// ---- huajiao.py ----
IE_CLASS(HuajiaoIE, "Huajiao", R"RE(https?://(?:www\.)?huajiao\.com/l/(?P<id>[0-9]+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    auto feed_s = rx_fatal(ctx, {R"RE(var\s+feed\s*=\s*({.+});)RE"}, *webpage, "feed json");
    // The regex is greedy; drop a trailing ';' if the capture kept it.
    if (!feed_s.empty() && feed_s.back() == ';') feed_s.pop_back();
    auto feed = parse_json_ie(feed_s, video_id);
    if (!feed) throw ExtractorError("Invalid feed data");
    const Value* feed_data = jget(*feed, "feed");
    const Value* author = jget(*feed, "author");
    auto description = meta_opt(ctx, "description", *webpage);
    std::string m3u8_url = feed_data ? jstr(*feed_data, "m3u8").value_or("") : "";
    M3u8Opts opts;
    opts.ext = "mp4";
    auto formats = ctx.m3u8_formats(m3u8_url, video_id, opts);
    auto creatime = jstr(*feed, "creatime");
    Value info = Value::object({});
    info.set("id", Value(video_id.value_or("")));
    info.set("title", str_or_null(feed_data ? jstr(*feed_data, "formated_title")
                                            : std::nullopt));
    info.set("description", str_or_null(description));
    info.set("duration", feed_data && jget(*feed_data, "duration")
                              ? num_or_null(parse_duration(*jget(*feed_data, "duration")))
                              : Value());
    info.set("thumbnail", str_or_null(feed_data ? jstr(*feed_data, "image") : std::nullopt));
    info.set("timestamp", creatime ? ll_or_null(parse_iso8601(*creatime, ' ')) : Value());
    info.set("uploader", str_or_null(author ? jstr(*author, "nickname") : std::nullopt));
    info.set("uploader_id",
             str_or_null(author ? jstr_or_num(*author, "uid") : std::nullopt));
    info.set("formats", Value(std::move(formats)));
    return info;
IE_END

// ---- clubic.py ----
// Note: Python uses (?m)...$ on the config line; std::regex has no
// multiline mode, so the $ anchor is dropped. The captured group is the
// same: the lazy {.+?} stops at the first "};".
class ClubicIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Clubic"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?clubic\.com/video/(?:[^/]+/)*video.*-(?P<id>[0-9]+)\.html)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url);
        std::string player_url =
            "http://player.m6web.fr/v1/player/clubic/" + video_id.value_or("") + ".html";
        auto player_page = ctx.webpage(player_url, video_id);
        if (!player_page)
            throw ExtractorError("Unable to download player page", false, "", video_id);
        auto config_s = rx_fatal(ctx, {R"RE(M6\.Player\.config\s*=\s*(\{.+?\});)RE"},
                                 *player_page, "configuration");
        auto config = parse_json_ie(config_s, video_id);
        if (!config) throw ExtractorError("Invalid player configuration");
        const Value* video_info = jget(*config, "videoInfo");
        const Value* sources = jget(*config, "sources");
        Value formats = Value::array({});
        if (sources && sources->is_array()) {
            for (const Value& src : sources->as_array()) {
                auto quality = jstr(src, "streamQuality");
                formats.as_array().push_back(Value::object({
                    {"format_id", str_or_null(quality)},
                    {"url", str_or_null(jstr(src, "src"))},
                    {"quality", Value(qualities_quality({"sd", "hq"}, quality.value_or("")))},
                }));
            }
        }
        Value info = Value::object({});
        info.set("id", Value(video_id.value_or("")));
        info.set("title", str_or_null(video_info ? jstr(*video_info, "title") : std::nullopt));
        info.set("formats", formats);
        info.set("description",
                 str_or_null(video_info ? clean_html(jstr(*video_info, "description"))
                                        : std::nullopt));
        info.set("thumbnail", str_or_null(jstr(*config, "poster")));
        return info;
    }
};

// ---- qingting.py ----
IE_CLASS(QingTingIE, "QingTing",
         R"RE(https?://(?:www\.|m\.)?(?:qingting\.fm|qtfm\.cn)/v?channels/(?P<channel>\d+)/programs/(?P<id>\d+))RE")
    auto [named, groups] = match_valid_url(url);
    std::string channel_id = named.count("channel") ? named.at("channel") : "";
    std::string pid = named.count("id") ? named.at("id") : "";
    auto webpage = ctx.webpage("https://m.qtfm.cn/vchannels/" + channel_id + "/programs/" + pid + "/",
                               pid);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", pid);
    Value info_json = search_json(R"RE(window\.__initStores\s*=)RE", webpage, "program info",
                                  pid, "", R"({(?s:.+)})", true, std::nullopt, nullptr,
                                  ctx.warn);
    auto trav_str = [&](std::vector<std::string> keys) -> std::optional<std::string> {
        TravPath path;
        for (const auto& k : keys) path.push_back(TravKey::str_key(k));
        Value v = traverse_obj(info_json, path);
        return v.is_string() ? std::optional<std::string>(v.as_string()) : std::nullopt;
    };
    Value info = Value::object({});
    info.set("id", Value(pid));
    info.set("title", str_or_null(trav_str({"ProgramStore", "programInfo", "title"})));
    info.set("channel_id", Value(channel_id));
    info.set("channel", str_or_null(trav_str({"ProgramStore", "channelInfo", "title"})));
    info.set("uploader",
             str_or_null(trav_str({"ProgramStore", "podcasterInfo", "podcaster", "nickname"})));
    info.set("url", str_or_null(trav_str({"ProgramStore", "programInfo", "audioUrl"})));
    info.set("vcodec", Value("none"));
    info.set("acodec", Value("m4a"));
    info.set("ext", Value("m4a"));
    return info;
IE_END

// ---- krasview.py ----
class KrasViewIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "KrasView"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"(https?://krasview\.ru/(?:video|embed)/(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url);
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
        auto flashvars_s =
            rx_fatal(ctx, {R"RE(video_Init\(({.+?}))RE"}, *webpage, "flashvars");
        auto flashvars = parse_json_ie(flashvars_s, video_id,
                                       [](const std::string& s) { return js_to_json(s); });
        if (!flashvars) throw ExtractorError("Invalid flashvars");
        auto thumb = jstr(*flashvars, "image");
        if (!thumb) thumb = og_thumb(ctx, *webpage);
        Value info = Value::object({});
        info.set("id", Value(video_id.value_or("")));
        info.set("url", str_or_null(jstr(*flashvars, "url")));
        info.set("title", str_or_null(og_title(ctx, *webpage)));
        info.set("description", str_or_null(og_desc(ctx, *webpage)));
        info.set("thumbnail", str_or_null(thumb));
        info.set("duration", ll_or_null(int_or_none(
            jget(*flashvars, "duration") ? *jget(*flashvars, "duration") : Value())));
        info.set("width", ll_or_null(int_or_none(
            og_prop(ctx, "video:width", *webpage) ? Value(*og_prop(ctx, "video:width", *webpage))
                                                  : Value())));
        info.set("height", ll_or_null(int_or_none(
            og_prop(ctx, "video:height", *webpage) ? Value(*og_prop(ctx, "video:height", *webpage))
                                                   : Value())));
        return info;
    }
};

// ---- tonline.py ----
class TOnlineIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "TOnline"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?t-online\.de/tv/(?:[^/]+/)*id_(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url);
        auto video_data = ctx.json("http://www.t-online.de/tv/id_" + video_id.value_or("") +
                                       "/tid_json_video",
                                   video_id);
        if (!video_data) throw ExtractorError("Unable to download video data", false, "", video_id);
        Value formats = Value::array({});
        if (const Value* assets = jget(*video_data, "assets")) {
            if (assets->is_array()) {
                for (const Value& asset : assets->as_array()) {
                    auto source = jstr(asset, "source");
                    if (!source) source = jstr(asset, "source2");
                    if (!source) continue;
                    formats.as_array().push_back(Value::object({
                        {"format_id", Value(join_nonempty({jstr(asset, "type"),
                                                           jstr(asset, "profile")}))},
                        {"url", Value(*source)},
                    }));
                }
            }
        }
        Value thumbnails = Value::array({});
        if (const Value* images = jget(*video_data, "images")) {
            if (images->is_array()) {
                for (const Value& image : images->as_array()) {
                    auto source = jstr(image, "source");
                    if (!source) continue;
                    thumbnails.as_array().push_back(
                        Value::object({{"url", Value(*source)}}));
                }
            }
        }
        Value info = Value::object({});
        info.set("id", Value(video_id.value_or("")));
        info.set("title", str_or_null(jstr(*video_data, "subtitle")));
        info.set("description", str_or_null(jstr(*video_data, "description")));
        info.set("duration", ll_or_null(int_or_none(
            jget(*video_data, "duration") ? *jget(*video_data, "duration") : Value())));
        info.set("thumbnails", thumbnails);
        info.set("formats", formats);
        return info;
    }
};

// ---- c56.py ----
IE_CLASS(C56IE, "C56",
         R"RE(https?://(?:(?:www|player)\.)?56\.com/(?:.+?/)?(?:v_|(?:play_album.+-))(?P<textid>.+?)\.(?:html|swf))RE")
    auto [named, groups] = match_valid_url(url);
    std::string text_id = named.count("textid") ? named.at("textid") : "";
    auto webpage = ctx.webpage(url, text_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", text_id);
    auto sohu_s = rx_opt(ctx, {R"RE(var\s+sohuVideoInfo\s*=\s*({[^}]+});)RE"}, *webpage,
                         "Sohu video info");
    if (sohu_s) {
        auto sohu = parse_json_ie(*sohu_s, text_id,
                                  [](const std::string& s) { return js_to_json(s); });
        if (sohu) return url_result(jstr(*sohu, "url").value_or(""), "Sohu");
    }
    auto page = ctx.json("http://vxml.56.com/json/" + text_id + "/", text_id);
    if (!page) throw ExtractorError("Unable to download video info", false, "", text_id);
    const Value* info_json = jget(*page, "info");
    if (!info_json) throw ExtractorError("No video info found");
    Value formats = Value::array({});
    if (const Value* rfiles = jget(*info_json, "rfiles")) {
        if (rfiles->is_array()) {
            for (const Value& f : rfiles->as_array()) {
                formats.as_array().push_back(Value::object({
                    {"format_id", str_or_null(jstr(f, "type"))},
                    {"filesize", ll_or_null(int_or_none(
                        jget(f, "filesize") ? *jget(f, "filesize") : Value()))},
                    {"url", str_or_null(jstr(f, "url"))},
                }));
            }
        }
    }
    auto dur = int_or_none(jget(*info_json, "duration") ? *jget(*info_json, "duration")
                                                         : Value());
    auto thumbnail = jstr(*info_json, "bimg");
    if (!thumbnail) thumbnail = jstr(*info_json, "img");
    Value info = Value::object({});
    info.set("id", str_or_null(jstr(*info_json, "vid")));
    info.set("title", str_or_null(jstr(*info_json, "Subject")));
    info.set("duration", dur ? Value(*dur / 1000.0) : Value());
    info.set("formats", formats);
    info.set("thumbnail", str_or_null(thumbnail));
    return info;
IE_END

// ---- tass.py ----
class TassIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Tass"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"(https?://(?:tass\.ru|itar-tass\.com)/[^/]+/(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto video_id = match_id(url);
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
        auto sources_s = rx_fatal(ctx, {R"RE((?s)sources\s*:\s*(\[.+?\]))RE"}, *webpage, "sources");
        auto sources = parse_json_ie(sources_s, video_id,
                                     [](const std::string& s) { return js_to_json(s); });
        if (!sources) throw ExtractorError("Invalid sources data");
        Value formats = Value::array({});
        if (sources->is_array()) {
            for (const Value& source : sources->as_array()) {
                auto video_url = jstr(source, "file");
                if (!video_url || video_url->rfind("http", 0) != 0 ||
                    video_url->size() < 4 ||
                    video_url->compare(video_url->size() - 4, 4, ".mp4") != 0)
                    continue;
                auto label = jstr(source, "label");
                formats.as_array().push_back(Value::object({
                    {"url", Value(*video_url)},
                    {"format_id", str_or_null(label)},
                    {"quality", Value(qualities_quality({"sd", "hd"}, label.value_or("")))},
                }));
            }
        }
        Value info = Value::object({});
        info.set("id", Value(video_id.value_or("")));
        info.set("title", str_or_null(og_title(ctx, *webpage)));
        info.set("description", str_or_null(og_desc(ctx, *webpage)));
        info.set("thumbnail", str_or_null(og_thumb(ctx, *webpage)));
        info.set("formats", formats);
        return info;
    }
};

// ---- theintercept.py ----
IE_CLASS(TheInterceptIE, "TheIntercept",
         R"RE(https?://theintercept\.com/fieldofvision/(?P<id>[^/?#]+))RE")
    auto display_id = match_id(url);
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", display_id);
    auto json_s = rx_group_fatal(ctx, {R"RE(initialStoreTree\s*=\s*(?P<json_data>{.+}))RE"},
                                 *webpage, "initialStoreTree", "json_data");
    auto json_data = parse_json_ie(json_s, display_id);
    if (!json_data) throw ExtractorError("Invalid page data");
    const Value* resources = jget(*json_data, "resources");
    const Value* posts = resources ? jget(*resources, "posts") : nullptr;
    if (posts && posts->is_object()) {
        for (const auto& [key, post] : posts->as_object()) {
            (void)key;
            if (jstr(post, "slug") != display_id) continue;
            auto date_s = jstr(post, "date");
            Value extra = Value::object({});
            extra.set("id", Value(jstr_or_num(post, "ID").value_or("")));
            extra.set("display_id", Value(display_id.value_or("")));
            extra.set("title", str_or_null(jstr(post, "title")));
            extra.set("description", str_or_null(jstr(post, "excerpt")));
            extra.set("timestamp", date_s ? ll_or_null(parse_iso8601(*date_s)) : Value());
            extra.set("comment_count",
                      ll_or_null(int_or_none(jget(post, "comments_number")
                                                 ? *jget(post, "comments_number")
                                                 : Value())));
            return url_result("jwplatform:" + jstr(post, "fov_videoid").value_or(""),
                              "JWPlatform", std::nullopt, std::nullopt, true, extra);
        }
    }
    throw ExtractorError("Unable to find the current post");
IE_END

// ---- businessinsider.py ----
IE_CLASS(BusinessInsiderIE, "BusinessInsider",
         R"RE(https?://(?:[^/]+\.)?businessinsider\.(?:com|nl)/(?:[^/]+/)*(?P<id>[^/?#&]+))RE")
    auto display_id = match_id(url);
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", display_id);
    auto jwplatform_id = rx_fatal(
        ctx,
        {R"RE(data-media-id=["\']([a-zA-Z0-9]{8}))RE",
         R"RE(id=["\']jwplayer_([a-zA-Z0-9]{8}))RE",
         R"RE(id["\']?\s*:\s*["\']?([a-zA-Z0-9]{8}))RE",
         R"RE((?:jwplatform\.com/players/|jwplayer_)([a-zA-Z0-9]{8}))RE"},
        *webpage, "jwplatform id");
    return url_result("jwplatform:" + jwplatform_id, "JWPlatform", display_id);
IE_END

// ---- pgatour.py ----
IE_CLASS(PGATourIE, "PGATour",
         R"RE(https?://(?:www\.)?pgatour\.com/video/[\w-]+/(?P<tc>T)?(?P<id>\d+))RE")
    auto [named, groups] = match_valid_url(url);
    std::string video_id = named.count("id") ? named.at("id") : "";
    bool is_tourcast = named.count("tc") != 0;
    std::string account_id = is_tourcast ? "6116716431001" : "6082840763001";
    std::string player_id = is_tourcast ? "Vsd5Umu8r" : "FWIBYMBPj";
    return url_result("https://players.brightcove.net/" + account_id + "/" + player_id +
                          "_default/index.html?videoId=" + video_id,
                      "BrightcoveNew");
IE_END

// ---- baidu.py ----
IE_CLASS(BaiduVideoIE, "BaiduVideo",
         R"RE(https?://v\.baidu\.com/(?P<type>[a-z]+)/(?P<id>\d+)\.htm)RE")
    auto [named, groups] = match_valid_url(url);
    std::string category = named.count("type") ? named.at("type") : "";
    std::string playlist_id = named.count("id") ? named.at("id") : "";
    if (category == "show") category = "tvshow";
    if (category == "tv") category = "tvplay";
    auto detail = ctx.json("http://app.video.baidu.com/xqinfo/?worktype=adnative" + category +
                               "&id=" + playlist_id,
                           playlist_id);
    auto episodes = ctx.json("http://app.video.baidu.com/xqsingle/?worktype=adnative" +
                                 category + "&id=" + playlist_id,
                             playlist_id);
    std::string title = detail ? jstr(*detail, "title").value_or("") : "";
    std::optional<std::string> description;
    if (detail) {
        auto intro = jstr(*detail, "intro");
        if (intro) description = unescape_html(*intro);
    }
    Value entries = Value::array({});
    if (episodes) {
        const Value* videos = jget(*episodes, "videos");
        if (videos && videos->is_array()) {
            for (const Value& ep : videos->as_array()) {
                entries.as_array().push_back(url_result(
                    jstr(ep, "url").value_or(""), std::nullopt, std::nullopt,
                    jstr(ep, "title")));
            }
        }
    }
    return playlist_result(entries, playlist_id, title, description);
IE_END

// ---- trtcocuk.py ----
IE_CLASS(TrtCocukVideoIE, "TrtCocukVideo",
         R"RE(https?://www\.trtcocuk\.net\.tr/video/(?P<id>[\w-]+))RE")
    auto display_id = match_id(url);
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", display_id);
    Value nuxt = search_nuxt_data(*webpage, display_id);
    const Value* data = jget(nuxt, "data");
    if (!data) throw ExtractorError("No nuxt data found");
    const Value* video_v = jget(*data, "video");
    std::string video_url;
    if (video_v && video_v->is_string()) {
        auto parsed = parse_json_ie(video_v->as_string(), display_id, nullptr, false);
        if (parsed && parsed->is_string()) video_url = parsed->as_string();
        else video_url = video_v->as_string();
    } else if (video_v) {
        video_url = value_to_string(*video_v);
    }
    auto [formats, subtitles] = ctx.m3u8_formats_and_subtitles(video_url, display_id);
    auto pub = jstr(*data, "publishedDate");
    Value series = traverse_obj(*data, TravPath{TravKey::str_key("show"), TravKey::int_key(0),
                                                TravKey::str_key("title")});
    Value info = Value::object({});
    info.set("id", Value(value_to_string(jget(*data, "id") ? *jget(*data, "id") : Value())));
    info.set("formats", Value(std::move(formats)));
    info.set("subtitles", subtitles);
    info.set("season_number", ll_or_null(int_or_none(
        jget(*data, "season") ? *jget(*data, "season") : Value())));
    info.set("release_timestamp", pub ? ll_or_null(parse_iso8601(*pub)) : Value());
    info.set("series", series.is_string() ? Value(series.as_string()) : Value());
    info.set("title", str_or_null(html_extract_title(*webpage, "title", nonfatal_opts(ctx))));
    return info;
IE_END

// ---- charlierose.py ----
IE_CLASS(CharlieRoseIE, "CharlieRose",
         R"RE(https?://(?:www\.)?charlierose\.com/(?:video|episode)(?:s|/player)/(?P<id>\d+))RE")
    auto video_id = match_id(url);
    std::string player_url = "https://charlierose.com/video/player/" + video_id.value_or("");
    auto webpage = ctx.webpage(player_url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    std::string title = remove_end(og_title(ctx, *webpage).value_or(""), " - Charlie Rose");
    ManifestOpts opts;
    opts.m3u8_entry_protocol = "m3u8_native";
    auto entries = ctx.html5_entries(player_url, *webpage, video_id, opts);
    if (entries.empty()) throw ExtractorError("No video formats found");
    Value info = entries[0];
    if (Value* fmts = info.find("formats")) {
        remove_duplicate_formats(*fmts);
        if (fmts->is_array()) {
            for (Value& fmt : fmts->as_array()) {
                const Value* proto = fmt.find("protocol");
                if (proto && proto->is_string() && proto->as_string() == "m3u8_native")
                    fmt.set("__needs_testing", Value(true));
            }
        }
    }
    info.set("id", Value(video_id.value_or("")));
    info.set("title", Value(title));
    info.set("thumbnail", str_or_null(og_thumb(ctx, *webpage)));
    info.set("description", str_or_null(og_desc(ctx, *webpage)));
    info.set("_format_sort_fields", Value::array({Value("proto")}));
    return info;
IE_END

// ---- fathom.py ----
IE_CLASS(FathomIE, "Fathom", R"RE(https?://(?:www\.)?fathom\.video/share/(?P<id>[^/?#&]+))RE")
    auto display_id = match_id(url);
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", display_id);
    auto app_html = get_element_html_by_id("app", *webpage);
    if (!app_html) throw ExtractorError("No app element found");
    Value props = traverse_obj(
        Value(*app_html),
        TravPath{
            TravKey::transform([](const Value& v) -> std::optional<Value> {
                if (!v.is_string()) return std::nullopt;
                return extract_attributes(v.as_string());
            }),
            TravKey::str_key("data-page"),
            TravKey::transform([](const Value& v) -> std::optional<Value> {
                if (!v.is_string()) return std::nullopt;
                auto p = parse_json_ie(v.as_string(), std::nullopt, nullptr, false);
                if (!p) return std::nullopt;
                return *p;
            }),
            TravKey::str_key("props"),
        });
    const Value* call = jget(props, "call");
    if (!call) throw ExtractorError("No call data found");
    std::string video_id = value_to_string(jget(*call, "id") ? *jget(*call, "id") : Value());
    M3u8Opts opts;
    opts.ext = "mp4";
    auto formats = ctx.m3u8_formats(jstr(*call, "video_url").value_or(""), video_id, opts);
    auto str_fn = [](const Value& v) -> std::optional<Value> {
        auto s = str_or_none(v);
        if (!s) return std::nullopt;
        return Value(*s);
    };
    auto float_fn = [](const Value& v) -> std::optional<Value> {
        auto d = float_or_none(v);
        if (!d) return std::nullopt;
        return Value(*d);
    };
    auto iso_fn = [](const Value& v) -> std::optional<Value> {
        if (!v.is_string()) return std::nullopt;
        auto t = parse_iso8601(v.as_string());
        if (!t) return std::nullopt;
        return Value(static_cast<double>(*t));
    };
    Value extra = traverse_obj(
        props,
        TravPath{TravKey::dict_key({
            {Value("title"),
             {TravKey::str_key("head"), TravKey::str_key("title"), TravKey::transform(str_fn)}},
            {Value("duration"),
             {TravKey::str_key("duration"), TravKey::transform(float_fn)}},
            {Value("timestamp"),
             {TravKey::str_key("call"), TravKey::str_key("started_at"),
              TravKey::transform(iso_fn)}},
        })});
    Value info = Value::object({});
    info.set("id", Value(video_id));
    info.set("formats", Value(std::move(formats)));
    if (extra.is_object()) {
        for (const auto& [k, v] : extra.as_object()) info.set(k, v);
    }
    return info;
IE_END

// ---- drbonanza.py ----
IE_CLASS(DRBonanzaIE, "DRBonanza",
         R"RE(https?://(?:www\.)?dr\.dk/bonanza/[^/]+/\d+/[^/]+/(?P<id>\d+)/(?P<display_id>[^/?#&]+))RE")
    auto [named, groups] = match_valid_url(url);
    std::string video_id = named.count("id") ? named.at("id") : "";
    std::string display_id = named.count("display_id") ? named.at("display_id") : "";
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", display_id);
    ManifestOpts opts;
    opts.m3u8_id = "hls";
    opts.m3u8_entry_protocol = "m3u8_native";
    auto entries = ctx.html5_entries(url, *webpage, display_id, opts);
    if (entries.empty()) throw ExtractorError("No video entries found");
    Value info = entries[0];
    auto asset_s = rx_fatal(ctx, {R"RE((?s)currentAsset\s*=\s*({.+?})\s*</script)RE"}, *webpage,
                            "asset");
    auto asset = parse_json_ie(asset_s, display_id,
                               [](const std::string& s) { return js_to_json(s); });
    if (!asset) throw ExtractorError("Invalid asset data");
    auto extract_field = [&](const std::string& field) -> std::optional<std::string> {
        std::string pat = "<div[^>]+>\\s*<p>" + field +
                          ":<p>\\s*</div>\\s*<div[^>]+>\\s*<p>([^<]+)</p>";
        return rx_opt(ctx, {pat}, *webpage, field);
    };
    auto desc_raw = extract_field("Programinfo");
    auto tid_raw = extract_field("Tid");
    info.set("id", Value(jstr(*asset, "AssetId").value_or(video_id)));
    info.set("display_id", Value(display_id));
    info.set("title", Value(trim(unescape_html(jstr(*asset, "AssetTitle").value_or("")))));
    info.set("description", str_or_null(desc_raw ? unescape_html(*desc_raw)
                                                  : std::optional<std::string>()));
    info.set("duration", tid_raw ? num_or_null(parse_duration(*tid_raw)) : Value());
    info.set("thumbnail", str_or_null(jstr(*asset, "AssetImageUrl")));
    return info;
IE_END

// ---- oftv.py (playlist only; OfTVIE needs ZypeIE.extract_from_webpage) ----
IE_CLASS(OfTVPlaylistIE, "OfTVPlaylist",
         R"RE(https?://(?:www\.)?of\.tv/creators/(?P<id>[a-zA-Z0-9-]+)/?(?:$|[?#]))RE")
    auto playlist_id = match_id(url);
    auto webpage = ctx.webpage(url, playlist_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", playlist_id);
    Value json_match = search_json(R"RE(var\s*remaining_videos\s*=)RE", webpage,
                                   "oftv playlists", playlist_id, "", R"(\[.+])", true,
                                   std::nullopt, nullptr, ctx.warn);
    Value urls_v = traverse_obj(json_match, TravPath{TravKey::ellipsis(),
                                                     TravKey::str_key("discovery_url")});
    std::vector<std::string> matches;
    if (urls_v.is_array()) {
        for (const Value& u : urls_v.as_array()) {
            if (u.is_string()) matches.push_back(u.as_string());
        }
    }
    return playlist_from_matches(matches, playlist_id);
IE_END

// ---- pornoxo.py ----
class PornoXOIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "PornoXO"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?pornoxo\.com/videos/(?P<id>\d+)/(?P<display_id>[^/]+)\.html)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [named, groups] = match_valid_url(url);
        std::string video_id = named.count("id") ? named.at("id") : "";
        std::string display_id = named.count("display_id") ? named.at("display_id") : "";
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
        Value video_data = extract_jwplayer_data(*webpage, video_id, false);
        auto title = html_rx_fatal(ctx, {R"RE(<title>([^<]+)\s*-\s*PornoXO)RE"}, *webpage,
                                   "title");
        auto views_s = html_rx_opt(ctx, {R"RE([vV]iews:\s*([0-9,]+))RE"}, *webpage, "view count");
        auto cats_s = html_rx_opt(
            ctx, {R"RE(<meta name="description" content=".*featuring\s*([^"]+)")RE"}, *webpage,
            "categories");
        Value categories;
        if (cats_s) {
            Value arr = Value::array({});
            size_t start = 0;
            while (start <= cats_s->size()) {
                size_t comma = cats_s->find(',', start);
                arr.as_array().push_back(Value(cats_s->substr(
                    start, comma == std::string::npos ? std::string::npos : comma - start)));
                if (comma == std::string::npos) break;
                start = comma + 1;
            }
            categories = arr;
        }
        video_data.set("id", Value(video_id));
        video_data.set("title", Value(title));
        video_data.set("display_id", Value(display_id));
        video_data.set("description", str_or_null(meta_opt(ctx, "description", *webpage)));
        video_data.set("categories", categories);
        video_data.set("view_count",
                       views_s ? ll_or_null(str_to_int(*views_s)) : Value());
        video_data.set("age_limit", Value(18));
        return video_data;
    }
};

// ---- commonmistakes.py ----
IE_CLASS(CommonMistakesIE, "CommonMistakes", R"RE((?:url|URL|yt-dlp)$)RE")
    std::string msg = "You've asked yt-dlp to download the URL \"" + url +
                      "\". That doesn't make any sense. Simply remove the parameter in your "
                      "command or configuration.";
    const Value* verbose = ctx.params.find("verbose");
    bool is_verbose = verbose && verbose->is_bool() && verbose->as_bool();
    if (!is_verbose)
        msg += " Add -v to the command line to see what arguments and configuration yt-dlp has";
    throw ExtractorError(msg, true);
IE_END

IE_CLASS(UnicodeBOMIE, "UnicodeBOM", "(?P<bom>\xEF\xBB\xBF)(?P<id>.*)$")
    auto real_url = match_id(url).value_or("");
    if (ctx.warn)
        ctx.warn("Your URL starts with a Byte Order Mark (BOM). Removing the BOM and looking "
                 "for \"" +
                 real_url + "\" ...");
    return url_result(real_url);
IE_END

IE_CLASS(BlobIE, "Blob", R"RE(blob:)RE")
    throw ExtractorError("You've asked yt-dlp to download a blob URL. A blob URL exists only "
                         "locally in your browser. It is not possible for yt-dlp to access it.",
                         true);
IE_END

namespace {
void add(std::vector<std::shared_ptr<InfoExtractor>>& out, InfoExtractor* ie) {
    out.emplace_back(ie);
}
}  // namespace

void register_group4_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out) {
    add(out, new ShieyIE());
    add(out, new FootyRoomIE());
    add(out, new AliExpressLiveIE());
    add(out, new HypemIE());
    add(out, new HistoricFilmsIE());
    add(out, new VideoKenPlayerIE());
    add(out, new ReverbNationIE());
    add(out, new MegaphoneIE());
    add(out, new FczenitIE());
    add(out, new TeleTaskIE());
    add(out, new MovingImageIE());
    add(out, new GodTubeIE());
    add(out, new HuajiaoIE());
    add(out, new ClubicIE());
    add(out, new QingTingIE());
    add(out, new KrasViewIE());
    add(out, new TOnlineIE());
    add(out, new C56IE());
    add(out, new TassIE());
    add(out, new TheInterceptIE());
    add(out, new BusinessInsiderIE());
    add(out, new PGATourIE());
    add(out, new BaiduVideoIE());
    add(out, new TrtCocukVideoIE());
    add(out, new CharlieRoseIE());
    add(out, new FathomIE());
    add(out, new DRBonanzaIE());
    add(out, new OfTVPlaylistIE());
    add(out, new PornoXOIE());
    add(out, new CommonMistakesIE());
    add(out, new UnicodeBOMIE());
    add(out, new BlobIE());
}

}  // namespace ytdlp
