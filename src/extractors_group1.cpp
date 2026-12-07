#include "extractors_group1.hpp"

#include <algorithm>

#include "utils_errors.hpp"
#include "utils_html.hpp"
#include "utils_misc.hpp"
#include "utils_parse.hpp"
#include "utils_str.hpp"
#include "utils_url.hpp"

namespace ytdlp {
namespace {

// ---- small local helpers ----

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
std::optional<std::string> html_rx_group_opt(ExtractContext& ctx, const std::vector<std::string>& pats,
                                             const std::string& text, const std::string& name,
                                             const std::string& group) {
    SearchOpts o;
    o.fatal = false;
    o.warn = ctx.warn;
    auto v = html_search_regex_group(pats, text, name, group, o);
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
// Value object lookup helpers.
std::optional<std::string> obj_str(const Value& v, const char* key) {
    const Value* f = v.find(key);
    return (f && f->is_string()) ? std::optional<std::string>(f->as_string()) : std::nullopt;
}
const Value* obj_get(const Value& v, const char* key) {
    return v.find(key);
}
std::string rot13(const std::string& s) {
    std::string out = s;
    for (char& c : out) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>('a' + (c - 'a' + 13) % 26);
        else if (c >= 'A' && c <= 'Z') c = static_cast<char>('A' + (c - 'A' + 13) % 26);
    }
    return out;
}
// Python urllib.parse.parse_qs: key -> list of values (first wins for us).
std::map<std::string, std::vector<std::string>> parse_qs_multi(const std::string& qs) {
    std::map<std::string, std::vector<std::string>> out;
    size_t pos = 0;
    while (pos < qs.size()) {
        size_t amp = qs.find('&', pos);
        std::string pair = qs.substr(pos, amp == std::string::npos ? std::string::npos : amp - pos);
        size_t eq = pair.find('=');
        std::string k = url_unquote_plus(eq == std::string::npos ? pair : pair.substr(0, eq));
        std::string v = eq == std::string::npos ? "" : url_unquote_plus(pair.substr(eq + 1));
        out[k].push_back(v);
        if (amp == std::string::npos) break;
        pos = amp + 1;
    }
    return out;
}
std::string qs_first(const std::map<std::string, std::vector<std::string>>& qs,
                     const std::string& key, const std::string& def = "") {
    auto it = qs.find(key);
    if (it == qs.end() || it->second.empty()) return def;
    return it->second[0];
}

// Boilerplate for the common one-class-per-file extractors.
#define IE_CLASS(name, key, valid)                                    \
    class name : public InfoExtractor {                              \
    public:                                                          \
        std::string ie_key() const override { return key; }         \
        std::string valid_url() const override { return valid; }    \
        Value real_extract(const std::string& url, ExtractContext& ctx) override {

#define IE_END } };

}  // namespace

// ---- href.li (hrefli.py) ----
IE_CLASS(HrefLiRedirectIE, "href.li", R"RE(https?://href\.li/\?(?P<url>.+))RE")
    auto [named, groups] = match_valid_url(url);
    return url_result(named.count("url") ? named["url"] : "");
IE_END

// ---- formula1.py ----
IE_CLASS(Formula1IE, "Formula1", R"RE(https?://(?:www\.)?formula1\.com/en/latest/video\.[^.]+\.(?P<id>\d+)\.html)RE")
    auto bc_id = match_id(url);
    return url_result("http://players.brightcove.net/6057949432001/S1WMrhjlh_default/index.html?videoId=" + bc_id.value_or(""),
                      "BrightcoveNew", bc_id);
IE_END

// ---- outsidetv.py ----
IE_CLASS(OutsideTVIE, "OutsideTV", R"RE(https?://(?:www\.)?outsidetv\.com/(?:[^/]+/)*?play/[a-zA-Z0-9]{8}/\d+/\d+/(?P<id>[a-zA-Z0-9]{8}))RE")
    auto jw_id = match_id(url);
    return url_result("jwplatform:" + jw_id.value_or(""), "JWPlatform", jw_id);
IE_END

// ---- fox9.py: FOX9IE ----
IE_CLASS(FOX9IE, "FOX9", R"RE(https?://(?:www\.)?fox9\.com/video/(?P<id>\d+))RE")
    auto video_id = match_id(url);
    return url_result("anvato:anvato_epfox_app_web_prod_b3373168e12f423f41504f207000188daf88251b:" + video_id.value_or(""),
                      "Anvato", video_id);
IE_END

// ---- fox9.py: FOX9NewsIE ----
IE_CLASS(FOX9NewsIE, "FOX9News", R"RE(https?://(?:www\.)?fox9\.com/news/(?P<id>[^/?&#]+))RE")
    auto display_id = match_id(url);
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", display_id);
    auto anvato_id = rx_fatal(ctx, {R"RE(anvatoId\s*:\s*[\'"](\d+))RE"}, *webpage, "anvato id");
    return url_result("https://www.fox9.com/video/" + anvato_id, "FOX9");
IE_END

// ---- dbtv.py ----
IE_CLASS(DBTVIE, "DBTV", R"RE(https?://(?:www\.)?dagbladet\.no/video/(?:(?:embed|(?P<display_id>[^/]+))/)?(?P<id>[0-9A-Za-z_-]{11}|[a-zA-Z0-9]{8}))RE")
    auto [named, groups] = match_valid_url(url);
    std::string display_id = named.count("display_id") ? named["display_id"] : "";
    std::string video_id = named.count("id") ? named["id"] : "";
    Value info = Value::object({
        {"_type", Value("url_transparent")},
        {"id", Value(video_id)},
        {"display_id", display_id.empty() ? Value() : Value(display_id)},
    });
    if (video_id.size() == 11) {
        info.set("url", Value(video_id));
        info.set("ie_key", Value("Youtube"));
    } else {
        info.set("url", Value("jwplatform:" + video_id));
        info.set("ie_key", Value("JWPlatform"));
    }
    return info;
IE_END

// ---- commonprotocols.py: RtmpIE / ViewSourceIE ----
IE_CLASS(RtmpIE, "Rtmp", R"RE((?i)rtmp[est]?://.+)RE")
    std::string video_id = generic_id(url);
    auto title = generic_title(url, "");
    std::string scheme = url.substr(0, url.find("://"));
    return Value::object({
        {"id", Value(video_id)},
        {"title", title ? Value(*title) : Value()},
        {"formats", Value::array({Value::object({
            {"url", Value(url)},
            {"ext", Value("flv")},
            {"format_id", Value(scheme)},
        })})},
    });
IE_END

IE_CLASS(ViewSourceIE, "ViewSource", R"RE(view-source:(?P<url>.+))RE")
    auto [named, groups] = match_valid_url(url);
    return url_result(named.count("url") ? named["url"] : "");
IE_END

// ---- teachingchannel.py ----
IE_CLASS(TeachingChannelIE, "TeachingChannel", R"RE(https?://(?:www\.)?teachingchannel\.org/videos?/(?P<id>[^/?&#]+))RE")
    auto display_id = match_id(url);
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", display_id);
    auto mid = rx_fatal(ctx, {R"RE((?:data-mid=["\']|id=["\']jw-video-player-)([a-zA-Z0-9]{8}))RE"}, *webpage, "media id");
    return url_result("jwplatform:" + mid, "JWPlatform", mid);
IE_END

// ---- thestar.py ----
IE_CLASS(TheStarIE, "TheStar", R"RE(https?://(?:www\.)?thestar\.com/(?:[^/]+/)*(?P<id>.+)\.html)RE")
    auto display_id = match_id(url);
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", display_id);
    auto bc_id = rx_fatal(ctx, {R"RE(mainartBrightcoveVideoId["\']?\s*:\s*["\']?(\d+))RE"}, *webpage, "brightcove id");
    return url_result("http://players.brightcove.net/794267642001/default_default/index.html?videoId=" + bc_id,
                      "BrightcoveNew", bc_id);
IE_END

// ---- maoritv.py ----
IE_CLASS(MaoriTVIE, "MaoriTV", R"RE(https?://(?:www\.)?maoritelevision\.com/shows/(?:[^/]+/)+(?P<id>[^/?&#]+))RE")
    auto display_id = match_id(url);
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", display_id);
    auto bc_id = rx_fatal(ctx, {R"RE(data-main-video-id=["\'](\d+))RE"}, *webpage, "brightcove id");
    return url_result("http://players.brightcove.net/1614493167001/HJlhIQhQf_default/index.html?videoId=" + bc_id,
                      "BrightcoveNew", bc_id);
IE_END

// ---- canal1.py ----
IE_CLASS(Canal1IE, "Canal1", R"RE(https?://(?:www\.|noticias\.)?canal1\.com\.co/(?:[^?#&])+/(?P<id>[\w-]+))RE")
    auto display_id = match_id(url);
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", display_id);
    auto embed_url = rx_fatal(ctx, {R"RE("embedUrl"\s*:\s*"([^"]+))RE"}, *webpage, "embed url");
    return url_result(embed_url, std::nullopt, display_id, std::nullopt, true);
IE_END

// ---- lenta.py ----
IE_CLASS(LentaIE, "Lenta", R"RE(https?://(?:www\.)?lenta\.ru/[^/]+/\d+/\d+/\d+/(?P<id>[^/?#&]+))RE")
    auto display_id = match_id(url);
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", display_id);
    auto video_id = rx_opt(ctx, {R"RE(vid\s*:\s*["\']?(\d+))RE"}, *webpage, "eagleplatform id");
    if (video_id) {
        return url_result("eagleplatform:lentaru.media.eagleplatform.com:" + *video_id,
                          "EaglePlatform", video_id);
    }
    return url_result(url, "Generic");
IE_END

// ---- lemonde.py ----
IE_CLASS(LemondeIE, "Lemonde", R"RE(https?://(?:.+?\.)?lemonde\.fr/(?:[^/]+/)*(?P<id>[^/]+)\.html)RE")
    auto display_id = match_id(url);
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", display_id);
    auto digiteka_url = rx_group_opt(ctx, {R"RE(url\s*:\s*(["\'])(?P<url>(?:https?://)?//(?:www\.)?(?:digiteka\.net|ultimedia\.com)/deliver/.+?)\1)RE"},
                                     *webpage, "digiteka url", "url");
    if (digiteka_url) {
        auto full = proto_relative_url(*digiteka_url);
        return url_result(full, "Digiteka");
    }
    return url_result(url, "Generic");
IE_END

// ---- myvidster.py ----
IE_CLASS(MyVidsterIE, "MyVidster", R"RE(https?://(?:www\.)?myvidster\.com/video/(?P<id>\d+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    auto real_url = html_rx_fatal(ctx, {R"RE(rel="videolink" href="(?P<real_url>.*)">)RE"}, *webpage, "real video url");
    return url_result(real_url);
IE_END

// ---- nrl.py ----
IE_CLASS(NRLTVIE, "NRLTV", R"RE(https?://(?:www\.)?nrl\.com/tv(/[^/]+)*/(?P<id>[^/?&#]+))RE")
    auto display_id = match_id(url);
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", display_id);
    auto q_data_s = html_rx_fatal(ctx, {R"RE((?s)q-data="({.+?})")RE"}, *webpage, "player data");
    auto q_data = parse_json_ie(q_data_s, display_id, nullptr, true, "", false, ctx.warn);
    if (!q_data) throw ExtractorError("Failed to parse JSON", false, "", display_id);
    std::string ooyala_id = obj_str(*q_data, "videoId").value_or("");
    auto title = obj_str(*q_data, "title");
    return url_result("ooyala:" + ooyala_id, "Ooyala", ooyala_id, title);
IE_END

// ---- ku6.py ----
IE_CLASS(Ku6IE, "Ku6", R"RE(https?://v\.ku6\.com/show/(?P<id>[a-zA-Z0-9\-\_]+)(?:\.)*html)RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    auto title = html_rx_fatal(ctx, {R"RE(<h1 title=.*>(.*?)</h1>)RE"}, *webpage, "title");
    auto data = ctx.json("http://v.ku6.com/fetchVideo4Player/" + video_id.value_or("") + ".html", video_id);
    if (!data) throw ExtractorError("Unable to download JSON", false, "", video_id);
    std::string download_url;
    if (const Value* d = data->find("data")) {
        if (const Value* f = d->find("f")) {
            if (f->is_string()) download_url = f->as_string();
        }
    }
    return Value::object({
        {"id", Value(video_id.value_or(""))},
        {"title", Value(title)},
        {"url", Value(download_url)},
    });
IE_END

// ---- ebaumsworld.py ----
IE_CLASS(EbaumsWorldIE, "EbaumsWorld", R"RE(https?://(?:www\.)?ebaumsworld\.com/videos/[^/]+/(?P<id>\d+))RE")
    auto video_id = match_id(url);
    auto config = ctx.xml("http://www.ebaumsworld.com/video/player/" + video_id.value_or(""), video_id);
    if (!config) throw ExtractorError("Unable to download XML", false, "", video_id);
    return Value::object({
        {"id", Value(video_id.value_or(""))},
        {"title", str_or_null(xml_find_text(*config, "title"))},
        {"url", str_or_null(xml_find_text(*config, "file"))},
        {"description", str_or_null(xml_find_text(*config, "description"))},
        {"thumbnail", str_or_null(xml_find_text(*config, "image"))},
        {"uploader", str_or_null(xml_find_text(*config, "username"))},
    });
IE_END

// ---- adobeconnect.py ----
IE_CLASS(AdobeConnectIE, "AdobeConnect", R"RE(https?://\w+\.adobeconnect\.com/(?P<id>[\w-]+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    SearchOpts title_opts;
    title_opts.warn = ctx.warn;
    auto title = html_extract_title(*webpage, "title", title_opts).value_or("");
    auto swf = rx_fatal(ctx, {R"RE(swfUrl\s*=\s*'([^']+)')RE"}, *webpage, "swf url");
    size_t qpos = swf.find('?');
    auto qs = parse_qs_multi(qpos == std::string::npos ? "" : swf.substr(qpos + 1));
    bool is_live = qs_first(qs, "isLive", "false") == "true";
    std::vector<Value> formats;
    for (const auto& con_string : [&] {
        std::vector<std::string> out;
        std::string s = qs_first(qs, "conStrings");
        size_t pos = 0;
        while (pos <= s.size()) {
            size_t comma = s.find(',', pos);
            out.push_back(s.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos));
            if (comma == std::string::npos) break;
            pos = comma + 1;
        }
        return out;
    }()) {
        size_t scheme_end = con_string.find("://");
        std::string scheme = scheme_end == std::string::npos ? "" : con_string.substr(0, scheme_end);
        size_t q = con_string.find('?');
        std::string app;
        if (q != std::string::npos) {
            app = url_quote("?" + con_string.substr(q + 1) + "flvplayerapp/" + qs_first(qs, "appInstance"));
        }
        formats.push_back(Value::object({
            {"format_id", Value(scheme)},
            {"app", Value(app)},
            {"ext", Value("flv")},
            {"play_path", Value("mp4:" + qs_first(qs, "streamName"))},
            {"rtmp_conn", Value("S:" + qs_first(qs, "ticket"))},
            {"rtmp_live", Value(is_live)},
            {"url", Value(con_string)},
        }));
    }
    return Value::object({
        {"id", Value(video_id.value_or(""))},
        {"title", Value(title)},
        {"formats", Value(formats)},
        {"is_live", Value(is_live)},
    });
IE_END

// ---- nzz.py ----
IE_CLASS(NZZIE, "NZZ", R"RE(https?://(?:www\.)?nzz\.ch/(?:[^/]+/)*[^/?#]+-ld\.(?P<id>\d+))RE")
    auto page_id = match_id(url);
    auto webpage = ctx.webpage(url, page_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", page_id);
    Value entries = Value::array({});
    for (const auto& m : findall_regex(R"RE((?s)<script[^>]* data-hid="jw-video-jw[^>]+>(.+?)</script>)RE", *webpage)) {
        if (m.size() < 2) continue;
        SearchOpts so;
        so.fatal = false;
        so.warn = ctx.warn;
        Value settings = search_json(R"RE(var\s+settings\s*=[^{]*)RE", m[1], "settings", page_id,
                                     "", R"RE({(?s:.+)})RE", false, Value(), nullptr, ctx.warn);
        if (settings.is_null()) continue;
        Value entry = parse_jwplayer_data(settings, page_id, true, std::nullopt, std::nullopt,
                                          std::nullopt, ctx.manifests, ctx.warn);
        if (entry.is_null()) continue;
        // Python yields the whole parse result (single entry or playlist).
        entries.as_array().push_back(entry);
    }
    return playlist_result(entries, page_id);
IE_END

// ---- cam4.py ----
IE_CLASS(CAM4IE, "CAM4", R"RE(https?://(?:[^/]+\.)?cam4\.com/(?P<id>[a-z0-9_]+))RE")
    auto channel_id = match_id(url);
    auto info = ctx.json("https://www.cam4.com/rest/v1.0/profile/" + channel_id.value_or("") + "/streamInfo", channel_id);
    std::string m3u8_url;
    if (info) m3u8_url = obj_str(*info, "cdnURL").value_or("");
    M3u8Opts opts;
    opts.ext = "mp4";
    opts.m3u8_id = "hls";
    opts.live = true;
    auto formats = ctx.m3u8_formats(m3u8_url, channel_id, opts);
    return Value::object({
        {"id", Value(channel_id.value_or(""))},
        {"title", Value(channel_id.value_or(""))},
        {"is_live", Value(true)},
        {"age_limit", Value(18.0)},
        {"formats", Value(formats)},
        {"thumbnail", Value("https://snapshots.xcdnpro.com/thumbnails/" + channel_id.value_or(""))},
    });
IE_END

// ---- atscaleconf.py ----
IE_CLASS(AtScaleConfEventIE, "AtScaleConfEvent", R"RE(https?://(?:www\.)?atscaleconference\.com/events/(?P<id>[^/&$?]+))RE")
    auto playlist_id = match_id(url);
    auto webpage = ctx.webpage(url, playlist_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", playlist_id);
    std::vector<std::string> matches;
    for (const auto& m : findall_regex(R"RE(data-url\s*=\s*"(https?://(?:www\.)?atscaleconference\.com/videos/[^"]+)")RE", *webpage)) {
        if (m.size() >= 2) matches.push_back(m[1]);
    }
    SearchOpts o;
    o.fatal = false;
    o.warn = ctx.warn;
    auto title = og_search_title(*webpage, o);
    auto desc = og_search_description(*webpage, o);
    return playlist_from_matches(matches, playlist_id, title, "Generic",
                                 Value::object({}),
                                 Value::object({{"description", str_or_null(desc)}}));
IE_END

// ---- caltrans.py ----
IE_CLASS(CaltransIE, "Caltrans", R"RE(https?://(?:[^/]+\.)?ca\.gov/vm/loc/[^/]+/(?P<id>[a-z0-9_]+)\.htm)RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    auto global_vars = rx_fatal(ctx, {R"RE(<script[^<]+?([^<]+\.m3u8[^<]+)</script>)RE"}, *webpage, "Global Vars");
    auto route_place = rx_opt(ctx, {R"RE(routePlace\s*=\s*"([^"]+)")RE"}, global_vars, "Route Place").value_or("None");
    auto location_name = rx_opt(ctx, {R"RE(locationName\s*=\s*"([^"]+)")RE"}, global_vars, "Location Name").value_or("None");
    auto poster_url = rx_opt(ctx, {R"RE(posterURL\s*=\s*"([^"]+)")RE"}, global_vars, "Poster Url");
    auto video_stream = rx_opt(ctx, {R"RE(videoStreamURL\s*=\s*"([^"]+)")RE"}, global_vars, "Video Stream URL").value_or("");
    M3u8Opts opts;
    opts.ext = "ts";
    opts.live = true;
    auto formats = ctx.m3u8_formats(video_stream, video_id, opts);
    return Value::object({
        {"id", Value(video_id.value_or(""))},
        {"title", Value(route_place + " : " + location_name)},
        {"is_live", Value(true)},
        {"formats", Value(formats)},
        {"thumbnail", str_or_null(poster_url)},
    });
IE_END

// ---- hgtv.py ----
IE_CLASS(HGTVComShowIE, "HGTVComShow", R"RE(https?://(?:www\.)?hgtv\.com/shows/[^/]+/(?P<id>[^/?#&]+))RE")
    auto display_id = match_id(url);
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", display_id);
    auto config_s = rx_fatal(ctx, {R"RE((?s)data-(?:deferred-)?module=["\']video["\'][^>]*>.*?<script[^>]+type=["\']text/x-config["\'][^>]*>(.+?)</script)RE"},
                             *webpage, "video config");
    auto config = parse_json_ie(config_s, display_id, nullptr, true, "", false, ctx.warn);
    if (!config) throw ExtractorError("Failed to parse JSON", false, "", display_id);
    const Value* channels = config->find("channels");
    const Value* channel = (channels && channels->is_array() && !channels->as_array().empty())
                               ? &channels->as_array()[0] : nullptr;
    Value entries = Value::array({});
    std::optional<std::string> title, description;
    if (channel) {
        title = obj_str(*channel, "title");
        description = obj_str(*channel, "description");
        const Value* videos = channel->find("videos");
        if (videos && videos->is_array()) {
            for (const auto& v : videos->as_array()) {
                auto release = obj_str(v, "releaseUrl");
                if (release) entries.as_array().push_back(url_result(*release));
            }
        }
    }
    return playlist_result(entries, display_id, title, description);
IE_END

// ---- filmweb.py ----
IE_CLASS(FilmwebIE, "Filmweb", R"RE(https?://(?:www\.)?filmweb\.no/(?P<type>trailere|filmnytt)/article(?P<id>\d+)\.ece)RE")
    auto [named, groups] = match_valid_url(url);
    std::string article_type = groups.size() > 1 ? groups[1] : "";
    std::string article_id = groups.size() > 2 ? groups[2] : "";
    if (article_type == "filmnytt") {
        auto webpage = ctx.webpage(url, article_id);
        if (!webpage) throw ExtractorError("Unable to download webpage", false, "", article_id);
        article_id = rx_fatal(ctx, {R"RE(data-videoid="(\d+)")RE"}, *webpage, "article id");
    }
    auto embed = ctx.json("https://www.filmweb.no/template_v2/ajax/json_trailerEmbed.jsp",
                          article_id, true, std::nullopt, {{"articleId", article_id}});
    if (!embed) throw ExtractorError("Unable to download JSON", false, "", article_id);
    std::string embed_code = obj_str(*embed, "embedCode").value_or("");
    auto iframe_url = proto_relative_url(rx_fatal(ctx, {R"RE(<iframe[^>]+src="([^"]+))RE"}, embed_code, "iframe url"));
    return Value::object({
        {"_type", Value("url_transparent")},
        {"id", Value(article_id)},
        {"url", Value(iframe_url)},
        {"ie_key", Value("TwentyThreeVideo")},
    });
IE_END

// ---- glide.py ----
IE_CLASS(GlideIE, "Glide", R"RE(https?://share\.glide\.me/(?P<id>[A-Za-z0-9\-=_+]+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    auto title = generic_title("", *webpage, std::nullopt);
    SearchOpts o;
    o.fatal = false;
    o.warn = ctx.warn;
    auto video_url = rx_group_opt(ctx, {R"RE(<source[^>]+src=(["\'])(?P<url>.+?)\1)RE"}, *webpage, "video URL", "url");
    if (!video_url) video_url = og_search_video_url(*webpage, "video url", true, o);
    auto thumbnail = rx_group_opt(ctx, {R"RE(<img[^>]+id=["\']video-thumbnail["\'][^>]+src=(["\'])(?P<url>.+?)\1)RE"}, *webpage, "thumbnail url", "url");
    if (!thumbnail) thumbnail = og_search_thumbnail(*webpage, o);
    std::optional<std::string> video_url_abs, thumb_abs;
    if (video_url) video_url_abs = proto_relative_url(*video_url);
    if (thumbnail) thumb_abs = proto_relative_url(*thumbnail);
    return Value::object({
        {"id", Value(video_id.value_or(""))},
        {"title", str_or_null(title)},
        {"url", str_or_null(video_url_abs)},
        {"thumbnail", str_or_null(thumb_abs)},
    });
IE_END

// ---- sztvhu.py ----
IE_CLASS(SztvHuIE, "SztvHu", R"RE(https?://(?:(?:www\.)?sztv\.hu|www\.tvszombathely\.hu)/(?:[^/]+)/.+-(?P<id>[0-9]+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    auto video_file = rx_fatal(ctx, {R"RE(file: "...:(.*?)",)RE"}, *webpage, "video file");
    auto title = html_rx_fatal(ctx, {R"RE(<meta name="title" content="([^"]*?) - [^-]*? - [^-]*?")RE"}, *webpage, "video title");
    SearchOpts o;
    o.fatal = false;
    o.warn = ctx.warn;
    auto description = html_search_regex({R"RE(<meta name="description" content="([^"]*)"/">)RE"}, *webpage, "video description", o);
    auto thumbnail = og_search_thumbnail(*webpage, o);
    return Value::object({
        {"id", Value(video_id.value_or(""))},
        {"url", Value("http://media.sztv.hu/vod/" + video_file)},
        {"title", Value(title)},
        {"description", description && description->is_string() ? Value(description->as_string()) : Value()},
        {"thumbnail", str_or_null(thumbnail)},
    });
IE_END

// ---- thisamericanlife.py ----
IE_CLASS(ThisAmericanLifeIE, "ThisAmericanLife", R"RE(https?://(?:www\.)?thisamericanlife\.org/(?:radio-archives/episode/|play_full\.php\?play=)(?P<id>\d+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage("http://www.thisamericanlife.org/radio-archives/episode/" + video_id.value_or(""), video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    SearchOpts o;
    o.fatal = false;
    o.warn = ctx.warn;
    auto title = html_search_meta({"twitter:title"}, *webpage, "title", o);
    auto description = html_search_meta({"description"}, *webpage, "description", o);
    auto thumbnail = og_search_thumbnail(*webpage, o);
    return Value::object({
        {"id", Value(video_id.value_or(""))},
        {"url", Value("http://stream.thisamericanlife.org/" + video_id.value_or("") + "/stream/" + video_id.value_or("") + "_64k.m3u8")},
        {"protocol", Value("m3u8_native")},
        {"ext", Value("m4a")},
        {"acodec", Value("aac")},
        {"vcodec", Value("none")},
        {"abr", Value(64.0)},
        {"title", str_or_null(title)},
        {"description", str_or_null(description)},
        {"thumbnail", str_or_null(thumbnail)},
    });
IE_END

// ---- academicearth.py ----
IE_CLASS(AcademicEarthCourseIE, "AcademicEarthCourse", R"RE(https?://(?:www\.)?academicearth\.org/playlists/(?P<id>[^?#/]+))RE")
    auto playlist_id = match_id(url);
    auto webpage = ctx.webpage(url, playlist_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", playlist_id);
    auto title = html_rx_fatal(ctx, {R"RE(<h1 class="playlist-name"[^>]*?>(.*?)</h1>)RE"}, *webpage, "title");
    auto description = html_rx_opt(ctx, {R"RE(<p class="excerpt"[^>]*?>(.*?)</p>)RE"}, *webpage, "description");
    Value entries = Value::array({});
    for (const auto& m : findall_regex(R"RE(<li class="lecture-preview">\s*?<a target="_blank" href="([^"]+)">)RE", *webpage)) {
        if (m.size() >= 2) entries.as_array().push_back(url_result(m[1]));
    }
    return Value::object({
        {"_type", Value("playlist")},
        {"id", Value(playlist_id.value_or(""))},
        {"title", Value(title)},
        {"description", str_or_null(description)},
        {"entries", entries},
    });
IE_END

// ---- skylinewebcams.py ----
IE_CLASS(SkylineWebcamsIE, "SkylineWebcams", R"RE(https?://(?:www\.)?skylinewebcams\.com/[^/]+/webcam/(?:[^/]+/)+(?P<id>[^/]+)\.html)RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    auto stream_url = rx_group_fatal(ctx, {R"RE((?:url|source)\s*:\s*(["\'])(?P<url>(?:https?:)?//.+?\.m3u8.*?)\1)RE"}, *webpage, "stream url", "url");
    SearchOpts o;
    o.fatal = false;
    o.warn = ctx.warn;
    auto title = og_search_title(*webpage, o);
    auto description = og_search_description(*webpage, o);
    return Value::object({
        {"id", Value(video_id.value_or(""))},
        {"url", Value(stream_url)},
        {"ext", Value("mp4")},
        {"title", str_or_null(title)},
        {"description", str_or_null(description)},
        {"is_live", Value(true)},
    });
IE_END

// ---- gazeta.py ----
IE_CLASS(GazetaIE, "Gazeta", R"RE((?P<url>https?://(?:www\.)?gazeta\.ru/(?:[^/]+/)?video/(?:main/)*(?:\d{4}/\d{2}/\d{2}/)?(?P<id>[A-Za-z0-9-_.]+)\.s?html))RE")
    auto [named, groups] = match_valid_url(url);
    std::string display_id = named.count("id") ? named["id"] : "";
    std::string page_url = named.count("url") ? named["url"] : "";
    auto embed_page = ctx.webpage(page_url + "?p=embed", display_id);
    if (!embed_page) throw ExtractorError("Unable to download webpage", false, "", display_id);
    auto video_id = rx_fatal(ctx, {R"RE(<div[^>]*?class="eagleplayer"[^>]*?data-id="([^"]+)")RE"}, *embed_page, "video id");
    return url_result("eagleplatform:gazeta.media.eagleplatform.com:" + video_id, "EaglePlatform");
IE_END

// ---- weiqitv.py ----
IE_CLASS(WeiqiTVIE, "WeiqiTV", R"RE(https?://(?:www\.)?weiqitv\.com/index/video_play\?videoId=(?P<id>[A-Za-z0-9]+))RE")
    auto media_id = match_id(url);
    auto page = ctx.webpage(url, media_id);
    if (!page) throw ExtractorError("Unable to download webpage", false, "", media_id);
    auto info_json_s = rx_fatal(ctx, {R"RE(var\s+video\s*=\s*(.+});)RE"}, *page, "info json str");
    auto info_json = parse_json_ie(info_json_s, media_id, nullptr, true, "", false, ctx.warn);
    if (!info_json) throw ExtractorError("Failed to parse JSON", false, "", media_id);
    auto letvcloud_url = rx_fatal(ctx, {R"RE(var\s+letvurl\s*=\s*"([^"]+))RE"}, *page, "letvcloud url");
    return Value::object({
        {"_type", Value("url_transparent")},
        {"ie_key", Value("LetvCloud")},
        {"url", Value(letvcloud_url)},
        {"title", str_or_null(obj_str(*info_json, "name"))},
        {"id", Value(media_id.value_or(""))},
    });
IE_END

// ---- motorsport.py ----
IE_CLASS(MotorsportIE, "Motorsport", R"RE(https?://(?:www\.)?motorsport\.com/[^/?#]+/video/(?:[^/?#]+/)(?P<id>[^/]+)/?(?:$|[?#]))RE")
    auto display_id = match_id(url);
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", display_id);
    auto iframe_path = html_rx_opt(ctx, {R"RE(<iframe id="player_iframe"[^>]+src="([^"]+)")RE"}, *webpage, "iframe path");
    if (!iframe_path) {
        auto embed_path = html_rx_fatal(ctx, {R"RE(<iframe [^>]*\bsrc="(https://motorsport\.tv/embed/[^"]+))RE"}, *webpage, "embed iframe path");
        return url_result(embed_path);
    }
    auto iframe_url = urljoin(url, *iframe_path);
    auto iframe = ctx.webpage(iframe_url.value_or(*iframe_path), display_id);
    if (!iframe) throw ExtractorError("Unable to download webpage", false, "", display_id);
    auto youtube_id = rx_fatal(ctx, {R"RE(www.youtube.com/embed/(.{11}))RE"}, *iframe, "youtube id");
    return Value::object({
        {"_type", Value("url_transparent")},
        {"display_id", Value(display_id.value_or(""))},
        {"url", Value("https://youtube.com/watch?v=" + youtube_id)},
    });
IE_END

// ---- jeuxvideo.py ----
IE_CLASS(JeuxVideoIE, "JeuxVideo", R"RE(https?://.*?\.jeuxvideo\.com/.*/(.*?)\.htm)RE")
    auto [named, groups] = match_valid_url(url);
    std::string title = groups.size() > 1 ? groups[1] : "";
    auto webpage = ctx.webpage(url, title);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", title);
    SearchOpts o;
    o.fatal = false;
    o.warn = ctx.warn;
    auto meta_title = html_search_meta({"name"}, *webpage, "title", o);
    if (!meta_title) meta_title = og_search_title(*webpage, o);
    title = meta_title.value_or("");
    auto config_url = html_rx_fatal(ctx, {R"RE(data-src(?:set-video)?="(/contenu/medias/video\.php.*?)")RE"}, *webpage, "config URL");
    config_url = "http://www.jeuxvideo.com" + config_url;
    auto video_id = rx_fatal(ctx, {R"RE(id=(\d+))RE"}, config_url, "video ID");
    auto config = ctx.json(config_url, title);
    if (!config) throw ExtractorError("Unable to download JSON", false, "", title);
    Value formats = Value::array({});
    const Value* sources = config->find("sources");
    if (sources && sources->is_array()) {
        for (auto it = sources->as_array().rbegin(); it != sources->as_array().rend(); ++it) {
            std::string label = obj_str(*it, "label").value_or("");
            formats.as_array().push_back(Value::object({
                {"url", str_or_null(obj_str(*it, "file"))},
                {"format_id", Value(label)},
                {"resolution", Value(label)},
            }));
        }
    }
    auto description = og_search_description(*webpage, o);
    return Value::object({
        {"id", Value(video_id)},
        {"title", Value(title)},
        {"formats", formats},
        {"description", str_or_null(description)},
        {"thumbnail", str_or_null(obj_str(*config, "image"))},
    });
IE_END

// ---- sexu.py ----
IE_CLASS(SexuIE, "Sexu", R"RE(https?://(?:www\.)?sexu\.com/(?P<id>\d+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    auto jwvideo_s = rx_fatal(ctx, {R"RE(\.setup\(\s*({.+?})\s*\);)RE"}, *webpage, "jwvideo");
    auto jwvideo = parse_json_ie(jwvideo_s, video_id, nullptr, true, "", false, ctx.warn);
    if (!jwvideo) throw ExtractorError("Failed to parse JSON", false, "", video_id);
    Value formats = Value::array({});
    const Value* sources = jwvideo->find("sources");
    if (sources && sources->is_array()) {
        for (const auto& source : sources->as_array()) {
            auto file = obj_str(source, "file");
            if (!file) continue;
            std::string file_url = *file;
            file_url.erase(std::remove(file_url.begin(), file_url.end(), '\\'), file_url.end());
            auto label = obj_str(source, "label");
            std::optional<long long> height;
            if (label) {
                auto h = rx_opt(ctx, {R"RE(^(\d+)[pP])RE"}, *label, "height");
                if (h) {
                    try { height = std::stoll(*h); } catch (...) {}
                }
            }
            formats.as_array().push_back(Value::object({
                {"url", Value(file_url)},
                {"format_id", str_or_null(label)},
                {"height", ll_or_null(height)},
            }));
        }
    }
    auto title = html_rx_fatal(ctx, {R"RE(<title>([^<]+)\s*-\s*Sexu\.Com</title>)RE"}, *webpage, "title");
    SearchOpts o;
    o.fatal = false;
    o.warn = ctx.warn;
    auto description = html_search_meta({"description"}, *webpage, "description", o);
    auto keywords = html_search_meta({"keywords"}, *webpage, "categories", o);
    Value categories = Value();
    if (keywords) {
        Value arr = Value::array({});
        size_t pos = 0;
        while (pos <= keywords->size()) {
            size_t comma = keywords->find(',', pos);
            arr.as_array().push_back(Value(keywords->substr(pos, comma == std::string::npos ? std::string::npos : comma - pos)));
            if (comma == std::string::npos) break;
            pos = comma + 1;
        }
        categories = arr;
    }
    return Value::object({
        {"id", Value(video_id.value_or(""))},
        {"title", Value(title)},
        {"description", str_or_null(description)},
        {"thumbnail", str_or_null(obj_str(*jwvideo, "image"))},
        {"categories", categories},
        {"formats", formats},
        {"age_limit", Value(18.0)},
    });
IE_END

// ---- eltrecetv.py ----
IE_CLASS(ElTreceTVIE, "ElTreceTV", R"RE(https?://(?:www\.)?eltrecetv\.com\.ar/[\w-]+/capitulos/temporada-\d+/(?P<id>[\w-]+))RE")
    auto slug = match_id(url);
    auto webpage = ctx.webpage(url, slug);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", slug);
    Value content = search_json(R"RE(Fusion\.globalContent\s*=)RE", *webpage, "content", slug,
                                "", R"RE({(?s:.+)})RE", true, std::nullopt, nullptr, ctx.warn);
    const Value* config = nullptr;
    if (const Value* promo = content.find("promo_items")) {
        if (const Value* basic = promo->find("basic")) {
            if (const Value* embed = basic->find("embed")) config = embed->find("config");
        }
    }
    if (!config) throw ExtractorError("Unable to extract content", false, "", slug);
    std::string video_url = obj_str(*config, "m3u8").value_or("");
    SearchOpts o;
    o.fatal = false;
    o.warn = ctx.warn;
    auto video_id = rx_opt(ctx, {R"RE(/(\w+)\.m3u8)RE"}, video_url, "video id").value_or(slug.value_or(""));
    M3u8Opts mopts;
    mopts.ext = "mp4";
    mopts.m3u8_id = "hls";
    auto [formats, subtitles] = ctx.m3u8_formats_and_subtitles(video_url, video_id, mopts);
    std::vector<Value> snapshot = formats;
    for (const auto& f : snapshot) {
        std::string furl = f.get_string("url");
        if (furl.size() >= 23 && furl.compare(furl.size() - 23, 23, "/tracks-v1a1/index.m3u8") == 0) {
            const Value* h = f.find("height");
            if (h && h->is_number() && h->as_number() == 1080) continue;
            Value http_f = f.deep_copy();
            http_f.set("url", Value(furl.substr(0, furl.size() - 23)));
            std::string fid = f.get_string("format_id");
            size_t p = fid.find("hls");
            if (p != std::string::npos) fid.replace(p, 3, "http");
            http_f.set("format_id", Value(fid));
            http_f.set("width", f.find("width") ? *f.find("width") : Value());
            http_f.set("height", f.find("height") ? *f.find("height") : Value());
            formats.push_back(http_f);
        }
    }
    return Value::object({
        {"id", Value(video_id)},
        {"title", str_or_null(obj_str(*config, "title"))},
        {"thumbnail", str_or_null(obj_str(*config, "thumbnail"))},
        {"formats", Value(formats)},
        {"subtitles", subtitles},
    });
IE_END

// ---- karaoketv.py ----
IE_CLASS(KaraoketvIE, "Karaoketv", R"RE(https?://(?:www\.)?karaoketv\.co\.il/[^/]+/(?P<id>\d+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    // The iframe src patterns use a backreference close-quote in Python;
    // std::regex cannot do that, so both quote forms are tried.
    auto api_page_url = rx_group_opt(ctx,
        {R"RE(<iframe[^>]+src="(?P<url>https?://www\.karaoke\.co\.il/api_play\.php\?.+?)")RE",
         R"RE(<iframe[^>]+src='(?P<url>https?://www\.karaoke\.co\.il/api_play\.php\?.+?)')RE"},
        *webpage, "API play URL", "url");
    if (!api_page_url) throw RegexNotFoundError("Unable to extract API play URL");
    auto api_page = ctx.webpage(*api_page_url, video_id);
    if (!api_page) throw ExtractorError("Unable to download webpage", false, "", video_id);
    auto video_cdn_url = rx_group_opt(ctx,
        {R"RE(<iframe[^>]+src="(?P<url>https?://www\.video-cdn\.com/embed/iframe/.+?)")RE",
         R"RE(<iframe[^>]+src='(?P<url>https?://www\.video-cdn\.com/embed/iframe/.+?)')RE"},
        *api_page, "video cdn URL", "url");
    if (!video_cdn_url) throw RegexNotFoundError("Unable to extract video cdn URL");
    auto video_cdn = ctx.webpage(*video_cdn_url, video_id);
    if (!video_cdn) throw ExtractorError("Unable to download webpage", false, "", video_id);
    auto options_s = rx_fatal(ctx, {R"RE(var\s+options\s*=\s*({.+?});)RE"}, *video_cdn, "options");
    auto options = parse_json_ie(options_s, video_id, nullptr, true, "", false, ctx.warn);
    if (!options) throw ExtractorError("Failed to parse JSON", false, "", video_id);
    std::string play_path;
    if (const Value* clip = options->find("clip")) play_path = obj_str(*clip, "url").value_or("");
    auto settings_s = rx_opt(ctx, {R"RE(var\s+settings\s*=\s*({.+?});)RE"}, *video_cdn, "servers").value_or("{}");
    auto settings = parse_json_ie(settings_s, video_id, nullptr, false, "", false, nullptr);
    std::vector<std::string> servers;
    if (settings) {
        if (const Value* s = settings->find("servers")) {
            if (s->is_array()) {
                for (const auto& item : s->as_array()) {
                    if (item.is_string()) servers.push_back(item.as_string());
                }
            }
        }
    }
    if (servers.empty()) servers = {"wowzail.video-cdn.com:80/vodcdn"};
    Value formats = Value::array({});
    for (const auto& server : servers) {
        std::string rtmp_url = server.rfind("rtmp", 0) == 0 ? server : "rtmp://" + server;
        formats.as_array().push_back(Value::object({
            {"url", Value(rtmp_url)},
            {"play_path", Value(play_path)},
            {"app", Value("vodcdn")},
            {"page_url", Value(*video_cdn_url)},
            {"player_url", Value("http://www.video-cdn.com/assets/flowplayer/flowplayer.commercial-3.2.18.swf")},
            {"rtmp_real_time", Value(true)},
            {"ext", Value("flv")},
        }));
    }
    SearchOpts o;
    o.fatal = false;
    o.warn = ctx.warn;
    auto title = og_search_title(*webpage, o);
    return Value::object({
        {"id", Value(video_id.value_or(""))},
        {"title", str_or_null(title)},
        {"formats", formats},
    });
IE_END

// ---- groupon.py ----
IE_CLASS(GrouponIE, "Groupon", R"RE(https?://(?:www\.)?groupon\.com/deals/(?P<id>[^/?#&]+))RE")
    auto playlist_id = match_id(url);
    auto webpage = ctx.webpage(url, playlist_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", playlist_id);
    auto payload_s = rx_fatal(ctx, {R"RE((?:var\s+|window\.)payload\s*=\s*(.*?);\n)RE"}, *webpage, "payload");
    auto payload = parse_json_ie(payload_s, playlist_id, nullptr, true, "", false, ctx.warn);
    if (!payload) throw ExtractorError("Failed to parse JSON", false, "", playlist_id);
    Value entries = Value::array({});
    const Value* carousel = payload->find("carousel");
    const Value* videos = carousel ? carousel->find("dealVideos") : nullptr;
    if (videos && videos->is_array()) {
        for (const auto& v : videos->as_array()) {
            auto provider = obj_str(v, "provider");
            std::string video_id;
            if (auto m = obj_str(v, "media")) video_id = *m;
            else if (auto i = obj_str(v, "id")) video_id = *i;
            else if (auto b = obj_str(v, "baseURL")) video_id = *b;
            if (!provider || video_id.empty()) continue;
            std::string prov = *provider;
            std::transform(prov.begin(), prov.end(), prov.begin(), ::tolower);
            if (prov != "youtube") {
                if (ctx.warn) ctx.warn(*playlist_id + ": Unsupported video provider " + *provider + ", skipping video");
                continue;
            }
            entries.as_array().push_back(url_result(video_id, "Youtube"));
        }
    }
    SearchOpts o;
    o.fatal = false;
    o.warn = ctx.warn;
    auto title = og_search_title(*webpage, o);
    auto description = og_search_description(*webpage, o);
    return Value::object({
        {"_type", Value("playlist")},
        {"id", Value(playlist_id.value_or(""))},
        {"entries", entries},
        {"title", str_or_null(title)},
        {"description", str_or_null(description)},
    });
IE_END

// ---- rtrfm.py ----
IE_CLASS(RTRFMIE, "RTRFM", R"RE(https?://(?:www\.)?rtrfm\.com\.au/(?:shows|show-episode)/(?P<id>[^/?\#&]+))RE")
    auto display_id = match_id(url);
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", display_id);
    SearchOpts o;
    o.warn = ctx.warn;
    auto groups = search_regex_groups(
        {R"RE(\.playShow(?:From)?\(['"](?P<show>[^'"]+)['"],\s*['"](?P<date>[0-9]{4}-[0-9]{2}-[0-9]{2})['"],\s*['"](?P<title>[^'"]+)['"])RE"},
        *webpage, "details", {"show", "date", "title"}, o);
    if (!groups || !groups->is_array() || groups->as_array().size() != 3) {
        throw RegexNotFoundError("Unable to extract details");
    }
    std::string show = groups->as_array()[0].as_string();
    std::string date = groups->as_array()[1].as_string();
    std::string title = groups->as_array()[2].as_string();
    auto mp3 = ctx.json("https://restreams.rtrfm.com.au/rzz", show, true, std::nullopt,
                        {{"n", show}, {"d", date}});
    if (!mp3) throw ExtractorError("Unable to download JSON", false, "", show);
    std::string media_url = obj_str(*mp3, "u").value_or("");
    if (media_url.find(".mp4") != std::string::npos) {
        throw ExtractorError("Expired or no episode on this date", true, "", show);
    }
    SearchOpts o2;
    o2.fatal = false;
    o2.warn = ctx.warn;
    auto description = og_search_description(*webpage, o2);
    return Value::object({
        {"id", Value(show + "-" + date)},
        {"title", Value(title + " " + date)},
        {"series", Value(title)},
        {"url", Value(media_url)},
        {"release_date", Value(date)},
        {"description", str_or_null(description)},
    });
IE_END

// ---- closertotruth.py ----
IE_CLASS(CloserToTruthIE, "CloserToTruth", R"RE(https?://(?:www\.)?closertotruth\.com/(?:[^/]+/)*(?P<id>[^/?#&]+))RE")
    auto display_id = match_id(url);
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", display_id);
    auto partner_id = rx_fatal(ctx, {R"RE(<script[^>]+src=["\'].*?\b(?:partner_id|p)/(\d+))RE"}, *webpage, "kaltura partner_id");
    SearchOpts o;
    o.warn = ctx.warn;
    auto title = html_extract_title(*webpage, "video title", o).value_or("");
    auto select = rx_opt(ctx, {R"RE((?s)<select[^>]+id="select-version"[^>]*>(.+?)</select>)RE"}, *webpage, "select version");
    if (select) {
        Value entries = Value::array({});
        std::set<std::string> seen;
        for (const auto& m : findall_regex(R"RE(<option[^>]+value=(["\'])(?P<id>[0-9a-z_]+)(?:#.+?)?\1[^>]*>(?P<title>[^<]+))RE", *webpage)) {
            // findall_regex returns positional groups only; re-run per match
            // is wasteful, so parse from the group vector: [0]=whole,
            // [1]=quote, [2]=id, [3]=title.
            if (m.size() < 4) continue;
            std::string entry_id = m[2];
            if (seen.count(entry_id)) continue;
            seen.insert(entry_id);
            entries.as_array().push_back(Value::object({
                {"_type", Value("url_transparent")},
                {"url", Value("kaltura:" + partner_id + ":" + entry_id)},
                {"ie_key", Value("Kaltura")},
                {"title", Value(m[3])},
            }));
        }
        if (!entries.as_array().empty()) return playlist_result(entries, display_id, title);
    }
    auto entry_id = rx_group_fatal(ctx, {R"RE(<a[^>]+id=(["\'])embed-kaltura\1[^>]+data-kaltura=(["\'])(?P<id>[0-9a-z_]+)\2)RE"}, *webpage, "kaltura entry_id", "id");
    return Value::object({
        {"_type", Value("url_transparent")},
        {"display_id", Value(display_id.value_or(""))},
        {"url", Value("kaltura:" + partner_id + ":" + entry_id)},
        {"ie_key", Value("Kaltura")},
        {"title", Value(title)},
    });
IE_END

// ---- soundgasm.py ----
IE_CLASS(SoundgasmIE, "Soundgasm", R"RE(https?://(?:www\.)?soundgasm\.net/u/(?P<user>[0-9a-zA-Z_-]+)/(?P<display_id>[0-9a-zA-Z_-]+))RE")
    auto [named, groups] = match_valid_url(url);
    std::string display_id = named.count("display_id") ? named["display_id"] : "";
    std::string user = named.count("user") ? named["user"] : "";
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", display_id);
    auto audio_url = rx_group_opt(ctx,
        {R"RE((?s)m4a\s*:\s*"(?P<url>[^"]+)")RE", R"RE((?s)m4a\s*:\s*'(?P<url>[^']+)')RE"},
        *webpage, "audio URL", "url");
    if (!audio_url) throw RegexNotFoundError("Unable to extract audio URL");
    auto title = rx_opt(ctx, {R"RE(<div[^>]+\bclass=["\']jp-title[^>]+>([^<]+))RE"}, *webpage, "title").value_or(display_id);
    auto description = html_rx_opt(ctx, {R"RE((?s)<div[^>]+\bclass=["\']jp-description[^>]+>(.+?)</div>)RE",
                                        R"RE((?s)<li>Description:\s(.*?)</li>)RE"}, *webpage, "description");
    auto audio_id = rx_opt(ctx, {R"RE(/([^/]+)\.m4a)RE"}, *audio_url, "audio id").value_or(display_id);
    return Value::object({
        {"id", Value(audio_id)},
        {"display_id", Value(display_id)},
        {"url", Value(*audio_url)},
        {"vcodec", Value("none")},
        {"title", Value(title)},
        {"description", str_or_null(description)},
        {"uploader", Value(user)},
    });
IE_END

IE_CLASS(SoundgasmProfileIE, "soundgasm:profile", R"RE(https?://(?:www\.)?soundgasm\.net/u/(?P<id>[^/]+)/?(?:\#.*)?$)RE")
    auto profile_id = match_id(url);
    auto webpage = ctx.webpage(url, profile_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", profile_id);
    Value entries = Value::array({});
    std::string pat = "href=\"([^\"]+/u/" + profile_id.value_or("") + "/[^\"]+)";
    for (const auto& m : findall_regex(pat, *webpage)) {
        if (m.size() >= 2) entries.as_array().push_back(url_result(m[1], "Soundgasm"));
    }
    return playlist_result(entries, profile_id);
IE_END

// ---- lcp.py ----
// NOTE: upstream marks both classes _WORKING = False. LcpPlayIE has no
// _real_extract in the original; only LcpIE is ported. The play-iframe
// regex embeds LcpPlayIE._VALID_URL with a backreference-in-lookahead
// ((?:(?!\1).)*) that std::regex cannot express; it is rewritten as two
// per-quote patterns (as in soundgasm/karaoketv above).
IE_CLASS(LcpIE, "Lcp", R"RE(https?://(?:www\.)?lcp\.fr/(?:[^/]+/)*(?P<id>[^/]+))RE")
    auto display_id = match_id(url);
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", display_id);
    auto play_url = rx_opt(ctx, {
        R"RE(<iframe[^>]+src="(?P<url>https?://play\.lcp\.fr/embed/[^/]+/[^/]+/[^/]+/[^/]+[^"]*)")RE",
        R"RE(<iframe[^>]+src='(?P<url>https?://play\.lcp\.fr/embed/[^/]+/[^/]+/[^/]+/[^/]+[^']*)')RE",
    }, *webpage, "play iframe");
    if (!play_url) return url_result(url, "Generic");
    SearchOpts o;
    o.fatal = false;
    auto title = og_search_title(*webpage, o);
    if (!title) {
        SearchOpts o2;
        o2.fatal = true;
        title = html_search_meta({"twitter:title"}, *webpage, std::nullopt, o2);
    }
    auto description = html_search_meta({"description", "twitter:description"}, *webpage, std::nullopt, o);
    return Value::object({
        {"_type", Value("url_transparent")},
        {"ie_key", Value("LcpPlay")},
        {"url", Value(*play_url)},
        {"display_id", Value(display_id.value_or(""))},
        {"title", Value(title.value_or(""))},
        {"description", Value(description.value_or(""))},
    });
IE_END

// ---- photobucket.py ----
IE_CLASS(PhotobucketIE, "Photobucket", R"RE(https?://(?:[a-z0-9]+\.)?photobucket\.com/.*(([\?\&]current=)|_)(?P<id>.*)\.(?P<ext>(flv)|(mp4)))RE")
    auto [named, groups] = match_valid_url(url);
    std::string video_id = named.count("id") ? named["id"] : "";
    std::string video_ext = named.count("ext") ? named["ext"] : "";
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    auto info_json_s = rx_fatal(ctx, {R"RE(Pb\.Data\.Shared\.put\(Pb\.Data\.Shared\.MEDIA, (.*?)\);)RE"}, *webpage, "info json");
    auto info = parse_json_ie(info_json_s, video_id, nullptr, true, "", false, ctx.warn);
    if (!info) throw ExtractorError("Failed to parse JSON", false, "", video_id);
    std::string linkcodes_html;
    if (const Value* lc = info->find("linkcodes")) {
        if (const Value* html = lc->find("html")) {
            if (html->is_string()) linkcodes_html = html->as_string();
        }
    }
    auto file_url = html_rx_fatal(ctx, {R"RE(file=(.+\.mp4))RE"}, linkcodes_html, "url");
    std::optional<long long> timestamp;
    if (const Value* cd = info->find("creationDate")) timestamp = int_or_none(*cd);
    return Value::object({
        {"id", Value(video_id)},
        {"url", Value(url_unquote(file_url))},
        {"uploader", str_or_null(obj_str(*info, "username"))},
        {"timestamp", ll_or_null(timestamp)},
        {"title", str_or_null(obj_str(*info, "title"))},
        {"ext", Value(video_ext)},
        {"thumbnail", str_or_null(obj_str(*info, "thumbUrl"))},
    });
IE_END

// ---- radiode.py ----
IE_CLASS(RadioDeIE, "RadioDe", R"RE(https?://(?P<id>.+?)\.(?:radio\.(?:de|at|fr|pt|es|pl|it)|rad\.io))RE")
    auto radio_id = match_id(url);
    auto webpage = ctx.webpage(url, radio_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", radio_id);
    auto jscode = rx_fatal(ctx, {R"RE('components/station/stationService':\s*\{\s*'?station'?:\s*(\{.*?\s*\}),\n)RE"}, *webpage, "broadcast");
    auto broadcast = parse_json_ie(jscode, radio_id, nullptr, true, "", false, ctx.warn);
    if (!broadcast) throw ExtractorError("Failed to parse JSON", false, "", radio_id);
    std::string title = obj_str(*broadcast, "name").value_or("");
    std::optional<std::string> description = obj_str(*broadcast, "description");
    if (!description) description = obj_str(*broadcast, "shortDescription");
    std::optional<std::string> thumbnail = obj_str(*broadcast, "picture4Url");
    if (!thumbnail) thumbnail = obj_str(*broadcast, "picture4TransUrl");
    if (!thumbnail) thumbnail = obj_str(*broadcast, "logo100x100");
    Value formats = Value::array({});
    const Value* streams = broadcast->find("streamUrls");
    if (streams && streams->is_array()) {
        for (const auto& stream : streams->as_array()) {
            std::string ext = obj_str(stream, "streamContentFormat").value_or("");
            std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
            const Value* br = stream.find("bitRate");
            const Value* sr = stream.find("sampleRate");
            formats.as_array().push_back(Value::object({
                {"url", str_or_null(obj_str(stream, "streamUrl"))},
                {"ext", Value(ext)},
                {"acodec", str_or_null(obj_str(stream, "streamContentFormat"))},
                {"abr", br && br->is_number() ? Value(br->as_number()) : Value()},
                {"asr", sr && sr->is_number() ? Value(sr->as_number()) : Value()},
            }));
        }
    }
    return Value::object({
        {"id", Value(radio_id.value_or(""))},
        {"title", Value(title)},
        {"description", str_or_null(description)},
        {"thumbnail", str_or_null(thumbnail)},
        {"is_live", Value(true)},
        {"formats", formats},
    });
IE_END

// ---- webcamerapl.py ----
IE_CLASS(WebcameraplIE, "Webcamerapl", R"RE(https?://(?P<id>[\w-]+)\.webcamera\.pl)RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    auto rot13_url = rx_opt(ctx, {R"RE(data-src\s*=\s*"(uggc[^"]+\.z3h8)")RE"}, *webpage, "m3u8 url");
    if (!rot13_url) throw ExtractorError("No video/audio found at the provided url", true, "", video_id);
    std::string m3u8_url = rot13(*rot13_url);
    M3u8Opts opts;
    opts.live = true;
    auto [formats, subtitles] = ctx.m3u8_formats_and_subtitles(m3u8_url, video_id, opts);
    auto title = html_rx_fatal(ctx, {R"RE(<h1\b[^>]*>([^>]+)</h1>)RE"}, *webpage, "title");
    return Value::object({
        {"id", Value(video_id.value_or(""))},
        {"title", Value(title)},
        {"formats", Value(formats)},
        {"subtitles", subtitles},
        {"is_live", Value(true)},
    });
IE_END

namespace {
void add(std::vector<std::shared_ptr<InfoExtractor>>& out, InfoExtractor* ie) {
    out.emplace_back(ie);
}
}  // namespace

void register_group1_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out) {
    add(out, new HrefLiRedirectIE());
    add(out, new Formula1IE());
    add(out, new OutsideTVIE());
    add(out, new FOX9IE());
    add(out, new FOX9NewsIE());
    add(out, new DBTVIE());
    add(out, new RtmpIE());
    add(out, new ViewSourceIE());
    add(out, new TeachingChannelIE());
    add(out, new TheStarIE());
    add(out, new MaoriTVIE());
    add(out, new Canal1IE());
    add(out, new LentaIE());
    add(out, new LemondeIE());
    add(out, new MyVidsterIE());
    add(out, new NRLTVIE());
    add(out, new Ku6IE());
    add(out, new EbaumsWorldIE());
    add(out, new AdobeConnectIE());
    add(out, new NZZIE());
    add(out, new CAM4IE());
    add(out, new AtScaleConfEventIE());
    add(out, new CaltransIE());
    add(out, new HGTVComShowIE());
    add(out, new FilmwebIE());
    add(out, new GlideIE());
    add(out, new SztvHuIE());
    add(out, new ThisAmericanLifeIE());
    add(out, new AcademicEarthCourseIE());
    add(out, new SkylineWebcamsIE());
    add(out, new GazetaIE());
    add(out, new WeiqiTVIE());
    add(out, new MotorsportIE());
    add(out, new JeuxVideoIE());
    add(out, new SexuIE());
    add(out, new ElTreceTVIE());
    add(out, new KaraoketvIE());
    add(out, new GrouponIE());
    add(out, new RTRFMIE());
    add(out, new CloserToTruthIE());
    add(out, new SoundgasmIE());
    add(out, new SoundgasmProfileIE());
    add(out, new LcpIE());
    add(out, new PhotobucketIE());
    add(out, new RadioDeIE());
    add(out, new WebcameraplIE());
}

}  // namespace ytdlp
