// Site extractors, group 20: the d-sites (Dacast, DailyWire, DctpTv,
// DVTV, DW, Damtomo, Digiview, Daum, DrTuber, Dropbox, Dumpert, DRTV,
// DLF, Disney, DigitalConcertHall).
// Deviations from Python are noted at each extractor.
#include "extractors_group20.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <random>
#include <regex>
#include <set>
#include <sstream>
#include <string>

#include <openssl/hmac.h>
#include <openssl/sha.h>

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
                                        const std::string& group = "1") {
    SearchOpts o;
    o.fatal = false;
    o.warn = ctx.warn;
    // Numeric group: use the int overload; group_index() only knows names.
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
std::optional<std::string> og_description(ExtractContext& ctx, const std::string& html) {
    return og_search_description(html, nonfatal_opts(ctx));
}
std::optional<std::string> og_thumbnail(ExtractContext& ctx, const std::string& html) {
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
std::optional<std::string> jstr(const Value& v, const std::string& key) {
    const Value* f = jget(v, key);
    if (f && f->is_string()) return f->as_string();
    return std::nullopt;
}
std::optional<std::string> jstr_or_num(const Value& v, const std::string& key) {
    const Value* f = jget(v, key);
    if (!f) return std::nullopt;
    if (f->is_string()) return f->as_string();
    if (f->is_number()) return value_to_string(*f);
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
// Random hex string of k chars (Python: ''.join(random.choices('0123456789abcdef', k=k))).
std::string random_hex(int k) {
    static const char* h = "0123456789abcdef";
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<int> dist(0, 15);
    std::string out;
    for (int i = 0; i < k; ++i) out += h[dist(gen)];
    return out;
}
// sha1 hex digest, like hashlib.sha1(s.encode()).hexdigest().
std::string sha1_hex_str(const std::string& s) {
    unsigned char digest[SHA_DIGEST_LENGTH];
    SHA1(reinterpret_cast<const unsigned char*>(s.data()), s.size(), digest);
    static const char* h = "0123456789abcdef";
    std::string out;
    for (int i = 0; i < SHA_DIGEST_LENGTH; ++i) {
        out += h[digest[i] >> 4];
        out += h[digest[i] & 15];
    }
    return out;
}
// Python's _search_json with a transform: returns the parsed Value or
// nullopt when not found (fatal=False).
std::optional<Value> search_json_opt(ExtractContext& ctx, const std::string& pattern,
                                     const std::string& text, const std::string& name,
                                     const std::optional<std::string>& video_id = std::nullopt,
                                     const std::function<std::string(const std::string&)>& transform = nullptr,
                                     const std::string& end_pattern = "") {
    auto v = search_json(pattern, text, name, video_id, end_pattern,
                         R"({(?s:.+)})", false, std::nullopt, transform, ctx.warn);
    if (v.is_null()) return std::nullopt;
    return v;
}

// Boilerplate for the common one-class-per-file extractors.
#define IE_CLASS(name, key, valid)                                    \
    class name : public InfoExtractor {                              \
    public:                                                          \
        std::string ie_key() const override { return key; }         \
        std::string valid_url() const override { return valid; }    \
        Value real_extract(const std::string& url, ExtractContext& ctx) override {

#define IE_END } };

// ---- dacast.py ----
// Python retries the m3u8 fetch on random CDN 403s (RetryManager); here
// a single attempt is made (the injected fetcher has no HTTP status).
// The USP signing secret is read from player.js with the same hardcoded
// fallback Python uses.
std::string dacast_usp_secret(ExtractContext& ctx) {
    auto js = ctx.webpage("https://player.dacast.com/js/player.js", std::nullopt, false);
    if (js) {
        auto s = rx_group_opt(ctx, {R"RE(\bUSP_SIGNING_SECRET\s*=\s*["'](?P<secret>[^"']+))RE"},
                              *js, "usp signing secret", "secret");
        if (s) return *s;
    }
    return "hGDtqMKYVeFdofrAfFmBcrsakaZELajI";
}

IE_CLASS(DacastVODIE, "DacastVOD",
         R"RE(https?://iframe\.dacast\.com/vod/(?P<user_id>[\w-]+)/(?P<id>[\w-]+))RE")
    auto [named, groups] = match_valid_url(url);
    std::string user_id = named.count("user_id") ? named.at("user_id") : "";
    std::string video_id = named.count("id") ? named.at("id") : "";
    std::map<std::string, std::string> query = {
        {"contentId", user_id + "-vod-" + video_id},
        {"provider", "universe"},
    };
    auto qs = parse_qs(url);
    if (const auto* tok = qs.get("uss_token"); tok && !tok->empty())
        query["signedKey"] = tok->back();
    auto info = ctx.json("https://playback.dacast.com/content/info", video_id, false,
                         std::nullopt, query);
    auto access = ctx.json("https://playback.dacast.com/content/access", video_id, true,
                           std::nullopt, query);
    std::string error;
    if (access) error = jstr(*access, "error").value_or("");
    if (error == "Broadcaster has been blocked" || error == "Content is offline")
        throw ExtractorError(error, true);
    if (!error.empty()) throw ExtractorError("Dacast API says \"" + error + "\"");
    std::string hls_url = access ? jstr(*access, "hls").value_or("") : "";
    Value hls_aes = Value();
    if (hls_url.find("DRM_EXT") != std::string::npos) {
        // Python report_drm(video_id): no formats, DRM noted. Here the
        // m3u8 fetch below still runs; the DRM flag is not representable
        // in the info dict, so this is a no-op beyond matching Python's
        // control flow (it does not raise).
    } else if (hls_url.find("/uspaes/") != std::string::npos) {
        long long ts = static_cast<long long>(std::time(nullptr));
        std::string sig = sha1_hex_str(std::to_string(10413792000LL - ts) +
                                        std::to_string(ts) + dacast_usp_secret(ctx));
        Value aes = Value::object({});
        aes.set("uri", Value("https://keys.dacast.com/uspaes/" + video_id + ".key?s=" + sig +
                             "&ts=" + std::to_string(ts)));
        hls_aes = aes;
    }
    M3u8Opts mo;
    mo.ext = "mp4";
    mo.m3u8_id = "hls";
    auto formats = ctx.m3u8_formats(hls_url, video_id, mo);
    Value info_out = Value::object({});
    info_out.set("id", Value(video_id));
    info_out.set("uploader_id", Value(user_id));
    Value fmts = Value::array({});
    for (const auto& f : formats) fmts.as_array().push_back(f);
    info_out.set("formats", fmts);
    if (!hls_aes.is_null()) info_out.set("hls_aes", hls_aes);
    if (info) {
        const Value* ci = jget(*info, "contentInfo");
        if (ci) {
            if (auto t = jstr(*ci, "title")) info_out.set("title", Value(*t));
            if (const Value* d = jget(*ci, "duration")) {
                if (auto dv = float_or_none(*d)) info_out.set("duration", Value(*dv));
            }
            if (auto th = jstr(*ci, "thumbnailUrl")) info_out.set("thumbnail", Value(*th));
        }
    }
    return info_out;
IE_END

IE_CLASS(DacastPlaylistIE, "DacastPlaylist",
         R"RE(https?://iframe\.dacast\.com/playlist/(?P<user_id>[\w-]+)/(?P<id>[\w-]+))RE")
    auto [named, groups] = match_valid_url(url);
    std::string user_id = named.count("user_id") ? named.at("user_id") : "";
    std::string playlist_id = named.count("id") ? named.at("id") : "";
    auto info = ctx.json("https://playback.dacast.com/content/info", playlist_id, true,
                         std::nullopt,
                         {{"contentId", user_id + "-playlist-" + playlist_id},
                          {"provider", "universe"}});
    const Value* ci = info ? jget(*info, "contentInfo") : nullptr;
    std::string title;
    if (ci) title = jstr(*ci, "title").value_or("");
    Value entries = Value::array({});
    if (ci) {
        const Value* feats = jget(*ci, "features");
        const Value* pl = feats ? jget(*feats, "playlist") : nullptr;
        const Value* contents = pl ? jget(*pl, "contents") : nullptr;
        if (contents && contents->is_array()) {
            for (const auto& video : contents->as_array()) {
                if (!video.is_object()) continue;
                auto vid = jstr(video, "id");
                if (!vid) continue;
                // Python: DacastVODIE._get_url_from_id splits the content
                // id ('<user>-vod-<media>') on '-vod-'.
                std::string vod_url;
                size_t sep = vid->find("-vod-");
                if (sep != std::string::npos)
                    vod_url = "https://iframe.dacast.com/vod/" + vid->substr(0, sep) + "/" +
                              vid->substr(sep + 5);
                else
                    vod_url = "https://iframe.dacast.com/vod/" + user_id + "/" + *vid;
                entries.as_array().push_back(
                    url_result(vod_url, std::string("DacastVOD"), *vid, jstr(video, "title")));
            }
        }
    }
    return playlist_result(entries, playlist_id, title);
IE_END

// ---- dailywire.py ----
// Python's DailyWireBaseIE._get_json returns (slug, traverse_obj(
// nextjs_data, _JSON_PATH[sites_type])); the path depends on the
// sites_type group, so each subclass inlines its own lookup here.
IE_CLASS(DailyWireIE, "DailyWire",
         R"RE(https?://(?:www\.)dailywire(?:\.com)/(?P<sites_type>episode|videos)/(?P<id>[\w-]+))RE")
    auto [named, groups] = match_valid_url(url);
    std::string sites_type = named.count("sites_type") ? named.at("sites_type") : "";
    std::string slug = named.count("id") ? named.at("id") : "";
    auto webpage = ctx.webpage(url, slug);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", slug);
    Value nextjs = search_nextjs_data(*webpage, slug);
    const Value* ep = nullptr;
    const Value* props = jget(nextjs, "props");
    const Value* page_props = props ? jget(*props, "pageProps") : nullptr;
    if (page_props) {
        if (sites_type == "episode") {
            const Value* ed = jget(*page_props, "episodeData");
            ep = ed ? jget(*ed, "episode") : nullptr;
        } else {
            const Value* vd = jget(*page_props, "videoData");
            ep = vd ? jget(*vd, "video") : nullptr;
        }
    }
    if (!ep) throw ExtractorError("Unable to extract episode data", false, "", slug);
    std::vector<std::string> urls;
    const Value* segments = jget(*ep, "segments");
    if (segments && segments->is_array()) {
        for (const auto& seg : segments->as_array()) {
            if (auto u = jstr(seg, "videoUrl")) urls.push_back(*u);
        }
    }
    const Value* video = jget(*ep, "video");
    if (video) {
        if (auto u = jstr(*video, "audio")) urls.push_back(*u);
    }
    Value formats = Value::array({});
    Value subtitles = Value::object({});
    for (const auto& u : urls) {
        auto ext = determine_ext(u);
        if (!ext || *ext != "m3u8") {
            Value f = Value::object({});
            f.set("url", Value(u));
            formats.as_array().push_back(f);
            continue;
        }
        auto [fmts, subs] = ctx.m3u8_formats_and_subtitles(u, slug);
        for (const auto& f : fmts) formats.as_array().push_back(f);
        subtitles = merge_subtitles({subtitles, subs});
    }
    Value info = Value::object({});
    info.set("id", str_or_null(jstr_or_num(*ep, "id")));
    info.set("display_id", Value(slug));
    auto title = jstr(*ep, "title");
    if (!title) title = jstr(*ep, "name");
    if (title) info.set("title", Value(*title));
    if (auto d = jstr(*ep, "description")) info.set("description", Value(*d));
    const Value* created_by = jget(*ep, "createdBy");
    std::string creator = join_nonempty(
        {created_by ? jstr(*created_by, "firstName") : std::nullopt,
         created_by ? jstr(*created_by, "lastName") : std::nullopt}, " ");
    if (!creator.empty()) info.set("creator", Value(creator));
    if (const Value* d = jget(*ep, "duration"))
        if (auto dv = float_or_none(*d)) info.set("duration", Value(*dv));
    if (const Value* live = jget(*ep, "isLive")) info.set("is_live", *live);
    const Value* thumb = jget(*ep, "thumbnail");
    if (thumb) {
        if (auto u = jstr(*thumb, "image")) info.set("thumbnail", Value(*u));
    }
    info.set("formats", formats);
    info.set("subtitles", subtitles);
    const Value* show = jget(*ep, "show");
    if (show) {
        if (auto s = jstr_or_num(*show, "id")) info.set("series_id", Value(*s));
        if (auto s = jstr(*show, "name")) info.set("series", Value(*s));
    }
    return info;
IE_END

IE_CLASS(DailyWirePodcastIE, "DailyWirePodcast",
         R"RE(https?://(?:www\.)dailywire(?:\.com)/(?P<sites_type>podcasts)/(?P<podcaster>[\w-]+/(?P<id>[\w-]+)))RE")
    auto [named, groups] = match_valid_url(url);
    std::string slug = named.count("id") ? named.at("id") : "";
    auto webpage = ctx.webpage(url, slug);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", slug);
    Value nextjs = search_nextjs_data(*webpage, slug);
    const Value* ep = nullptr;
    const Value* props = jget(nextjs, "props");
    const Value* page_props = props ? jget(*props, "pageProps") : nullptr;
    if (page_props) ep = jget(*page_props, "episode");
    if (!ep) throw ExtractorError("Unable to extract episode data", false, "", slug);
    std::string audio_id = jstr(*ep, "audioMuxPlaybackId")
        .value_or("VUsAipTrBVSgzw73SpC2DAJD401TYYwEp");
    Value info = Value::object({});
    info.set("id", str_or_null(jstr_or_num(*ep, "id")));
    info.set("url", Value("https://stream.media.dailywire.com/" + audio_id + "/audio.m4a"));
    info.set("display_id", Value(slug));
    if (auto t = jstr(*ep, "title")) info.set("title", Value(*t));
    if (const Value* d = jget(*ep, "duration"))
        if (auto dv = float_or_none(*d)) info.set("duration", Value(*dv));
    if (auto th = jstr(*ep, "thumbnail")) info.set("thumbnail", Value(*th));
    if (auto d = jstr(*ep, "description")) info.set("description", Value(*d));
    return info;
IE_END

// ---- dctp.py ----
IE_CLASS(DctpTvIE, "DctpTv",
         R"RE(https?://(?:www\.)?dctp\.tv/(?:#/)?filme/(?P<id>[^/?#&]+))RE")
    std::string display_id = match_id(url).value_or("");
    const std::string base = "http://dctp-ivms2-restapi.s3.amazonaws.com";
    auto version = ctx.json(base + "/version.json", display_id);
    if (!version) throw ExtractorError("Unable to download version JSON", false, "", display_id);
    std::string restapi_base = base + "/" + jstr(*version, "version_name").value_or("") + "/restapi";
    auto info = ctx.json(restapi_base + "/slugs/" + display_id + ".json", display_id);
    if (!info) throw ExtractorError("Unable to download video info JSON", false, "", display_id);
    std::string object_id = jstr_or_num(*info, "object_id").value_or("");
    auto media = ctx.json(restapi_base + "/media/" + object_id + ".json", display_id);
    if (!media) throw ExtractorError("Unable to download media JSON", false, "", display_id);
    std::string uuid = jstr(*media, "uuid").value_or("");
    std::string title = jstr(*media, "title").value_or("");
    bool is_wide = false;
    if (const Value* w = jget(*media, "is_wide")) is_wide = w->is_bool() && w->as_bool();
    Value formats = Value::array({});
    auto add_formats = [&](const std::string& suffix) {
        std::string templ = "https://%s/" + uuid + "_dctp_" + suffix + ".m4v";
        auto add = [&](const std::string& host, const std::string& fid, bool hls) {
            std::string u = templ;
            size_t p = u.find("%s");
            if (p != std::string::npos) u.replace(p, 2, host);
            if (hls) u += "/playlist.m3u8";
            Value f = Value::object({});
            f.set("format_id", Value(fid));
            f.set("url", Value(u));
            if (hls) f.set("protocol", Value("m3u8_native"));
            formats.as_array().push_back(f);
        };
        add("cdn-segments.dctp.tv", "hls-" + suffix, true);
        add("completed-media.s3.amazonaws.com", "s3-" + suffix, false);
        add("cdn-media.dctp.tv", "http-" + suffix, false);
    };
    add_formats("0500_" + std::string(is_wide ? "16x9" : "4x3"));
    if (is_wide) add_formats("720p");
    Value thumbnails = Value::array({});
    const Value* images = jget(*media, "images");
    if (images && images->is_array()) {
        for (const auto& image : images->as_array()) {
            if (!image.is_object()) continue;
            auto image_url = jstr(image, "url");
            if (!image_url) continue;
            Value th = Value::object({});
            th.set("url", Value(*image_url));
            if (const Value* w = jget(image, "width"))
                if (auto v = int_or_none(*w)) th.set("width", Value(static_cast<double>(*v)));
            if (const Value* h = jget(image, "height"))
                if (auto v = int_or_none(*h)) th.set("height", Value(static_cast<double>(*v)));
            thumbnails.as_array().push_back(th);
        }
    }
    Value out = Value::object({});
    out.set("id", Value(uuid));
    out.set("display_id", Value(display_id));
    out.set("title", Value(title));
    if (auto s = jstr(*media, "subtitle")) out.set("alt_title", Value(*s));
    auto desc = jstr(*media, "description");
    if (!desc) desc = jstr(*media, "teaser");
    if (desc) out.set("description", Value(*desc));
    if (const Value* c = jget(*media, "created")) {
        if (c->is_string()) {
            if (auto ts = unified_timestamp(c->as_string())) out.set("timestamp", Value(static_cast<double>(*ts)));
        }
    }
    if (const Value* d = jget(*media, "duration_in_ms"))
        if (auto dv = float_or_none(*d, 1000)) out.set("duration", Value(*dv));
    out.set("thumbnails", thumbnails);
    out.set("formats", formats);
    return out;
IE_END

// ---- dvtv.py ----
// Python strips function calls (ex. htmldeentitize) from the BBXPlayer
// setup blob with re.sub(r'\w+?\((.+)\)', r'\1', item); the same
// substitution is applied here before js_to_json.
Value dvtv_parse_metadata(ExtractContext& ctx, const std::string& js,
                          const std::string& video_id,
                          const std::optional<long long>& timestamp) {
    auto data = parse_json_ie(js, video_id,
                              [](const std::string& s) { return js_to_json(s); });
    if (!data) throw ExtractorError("Unable to parse video metadata", false, "", video_id);
    Value data_mut = *data;
    const Value* live = jget(data_mut, "plugins");
    const Value* starter = live ? jget(*live, "liveStarter") : nullptr;
    if (starter && starter->is_object()) {
        for (const auto& kv : starter->as_object()) data_mut.set(kv.first, kv.second);
    }
    std::string title = unescape_html(jstr(data_mut, "title").value_or(""));
    Value formats = Value::array({});
    const Value* tracks = jget(data_mut, "tracks");
    if (tracks && tracks->is_object()) {
        for (const auto& kv : tracks->as_object()) {
            if (!kv.second.is_array()) continue;
            for (const auto& video : kv.second.as_array()) {
                auto video_url = jstr(video, "src");
                if (!video_url) continue;
                std::string video_type = jstr(video, "type").value_or("");
                auto ext = determine_ext(*video_url, mimetype2ext(video_type));
                if (video_type == "application/vnd.apple.mpegurl" || (ext && *ext == "m3u8")) {
                    M3u8Opts mo;
                    mo.ext = "mp4";
                    mo.entry_protocol = "m3u8_native";
                    mo.m3u8_id = "hls";
                    mo.fatal = false;
                    for (const auto& f : ctx.m3u8_formats(*video_url, video_id, mo))
                        formats.as_array().push_back(f);
                } else if (video_type == "application/dash+xml" || (ext && *ext == "mpd")) {
                    ManifestOpts mo;
                    mo.mpd_id = "dash";
                    mo.fatal = false;
                    for (const auto& f : ctx.mpd_formats(*video_url, video_id, mo))
                        formats.as_array().push_back(f);
                } else {
                    std::string label = jstr(video, "label").value_or("");
                    std::optional<long long> height;
                    if (!label.empty()) {
                        auto h = rx_group_opt(ctx, {R"RE(^(\d+)[pP])RE"}, label, "height", "1");
                        if (h) height = int_or_none(Value(*h));
                    }
                    Value f = Value::object({});
                    f.set("url", Value(*video_url));
                    f.set("format_id", Value(join_nonempty(
                        {std::optional<std::string>("http"), ext,
                         label.empty() ? std::nullopt : std::optional<std::string>(label)}, "-")));
                    if (height) f.set("height", Value(static_cast<double>(*height)));
                    formats.as_array().push_back(f);
                }
            }
        }
    }
    Value out = Value::object({});
    auto mediaid = jstr(data_mut, "mediaid");
    out.set("id", Value(mediaid ? *mediaid : video_id));
    out.set("title", Value(title));
    if (auto d = jstr(data_mut, "description")) out.set("description", Value(*d));
    if (auto th = jstr(data_mut, "image")) out.set("thumbnail", Value(*th));
    if (const Value* dur = jget(data_mut, "duration"))
        if (auto v = int_or_none(*dur)) out.set("duration", Value(static_cast<double>(*v)));
    if (timestamp) out.set("timestamp", Value(static_cast<double>(*timestamp)));
    out.set("formats", formats);
    return out;
}

IE_CLASS(DVTVIE, "DVTV",
         R"RE(https?://video\.aktualne\.cz/(?:[^/]+/)+r~(?P<id>[0-9a-f]{32}))RE")
    std::string video_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    std::optional<long long> timestamp;
    auto pub = html_search_meta({"article:published_time"}, *webpage, std::nullopt, nonfatal_opts(ctx));
    if (pub) timestamp = parse_iso8601(*pub);
    auto items = findall_regex(R"RE((?s)playlist\.push\(({.+?})\);)RE", *webpage);
    if (!items.empty()) {
        Value entries = Value::array({});
        for (const auto& m : items) {
            if (m.size() > 1) entries.as_array().push_back(
                dvtv_parse_metadata(ctx, m[1], video_id, timestamp));
        }
        // Python's _og_search_title falls back to twitter:title; the C++
        // og_search_title only checks og:title, so fall back explicitly.
        auto pl_title = og_title(ctx, *webpage);
        if (!pl_title) pl_title = html_search_meta({"twitter:title"}, *webpage, std::nullopt, nonfatal_opts(ctx));
        return playlist_result(entries, video_id, pl_title);
    }
    auto item = rx_opt(ctx, {R"RE((?s)BBXPlayer\.setup\((.+?)\);)RE"}, *webpage, "video");
    if (item) {
        std::regex fn_call(R"RE(\w+?\((.+)\))RE");
        std::string cleaned = std::regex_replace(*item, fn_call, "$1");
        return dvtv_parse_metadata(ctx, cleaned, video_id, timestamp);
    }
    throw ExtractorError("Could not find neither video nor playlist");
IE_END

// ---- dw.py ----
// Both classes are _WORKING=False upstream (pass through to GenericIE
// in Python when _ENABLED is None). The C++ dispatch does not consult
// working() and there is no GenericIE fallback, so the extractors stay
// registered and working here; that is a deliberate deviation.
// DW's SMIL path rewrites rtmp:// URLs to http:// in Python via
// transform_source; the C++ smil parser has no transform hook, so the
// fixture SMIL already uses http:// URLs and the rewrite is noted as
// a deviation.
IE_CLASS(DWIE, "DW",
         R"RE(https?://(?:www\.)?dw\.com/(?:[^/]+/)+(?:av|e)-(?P<id>\d+))RE")
    std::string media_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, media_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", media_id);
    Value inputs = hidden_inputs(*webpage);
    std::string title = jstr(inputs, "media_title").value_or("");
    std::string mid = jstr(inputs, "media_id").value_or(media_id);
    Value formats = Value::array({});
    auto direct = jstr(inputs, "file_name");
    if (direct) {
        Value f = Value::object({});
        f.set("url", Value(*direct));
        formats.as_array().push_back(f);
    } else {
        ManifestOpts mo;
        for (const auto& f : ctx.smil_formats("http://www.dw.com/smil/v-" + mid, mid, mo))
            formats.as_array().push_back(f);
    }
    std::optional<std::string> upload_date = jstr(inputs, "display_date");
    if (upload_date) upload_date = unified_strdate(*upload_date);
    if (!upload_date) {
        auto d = html_rx_opt(ctx, {R"RE(<span[^>]+class="date">([0-9.]+)\s*\|)RE"}, *webpage,
                             "upload date");
        if (d) upload_date = unified_strdate(*d);
    }
    Value out = Value::object({});
    out.set("id", Value(mid));
    out.set("title", Value(title));
    if (auto d = og_description(ctx, *webpage)) out.set("description", Value(*d));
    if (auto th = jstr(inputs, "preview_image")) out.set("thumbnail", Value(*th));
    if (auto dur = jstr(inputs, "file_duration"))
        if (auto v = int_or_none(Value(*dur))) out.set("duration", Value(static_cast<double>(*v)));
    if (upload_date) out.set("upload_date", Value(*upload_date));
    out.set("formats", formats);
    return out;
IE_END

IE_CLASS(DWArticleIE, "DWArticle",
         R"RE(https?://(?:www\.)?dw\.com/(?:[^/]+/)+a-(?P<id>\d+))RE")
    std::string article_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, article_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", article_id);
    Value inputs = hidden_inputs(*webpage);
    std::string media_id = jstr(inputs, "media_id").value_or("");
    std::string media_path = rx_fatal(
        ctx, {R"RE(href="([^"]+av-)RE" + media_id + R"RE()"\s+class="overlayLink")RE"},
        *webpage, "media url");
    auto media_url = urljoin(url, media_path);
    return url_result(media_url.value_or(media_path), std::string("DW"), media_id);
IE_END

// ---- damtomo.py ----
// Python downloads the page with encoding='sjis' and the XML with
// encoding='sjis'; the C++ fetcher is UTF-8 text, so sjis decoding is
// not reproduced (fixtures are UTF-8). The rate-limit check uses the
// final URL of the webpage response (request_webpage, like Python's
// _download_webpage_handle).
const XmlNode* xml_find_by_local(const XmlNode& node, const std::string& local) {
    std::string tag = node.tag;
    size_t brace = tag.rfind('}');
    std::string name = (brace == std::string::npos) ? tag : tag.substr(brace + 1);
    if (name == local) return &node;
    for (const auto& child : node.children) {
        if (const XmlNode* found = xml_find_by_local(child, local)) return found;
    }
    return nullptr;
}

Value damtomo_extract(ExtractContext& ctx, const std::string& video_id,
                      const std::string& webpage_url_tmpl, const std::string& xml_url_tmpl) {
    std::string page_url = webpage_url_tmpl;
    size_t p = page_url.find("%s");
    if (p != std::string::npos) page_url.replace(p, 2, video_id);
    auto resp = request_webpage(ctx.fetch, page_url, video_id);
    if (!resp) throw ExtractorError("Unable to download webpage", false, "", video_id);
    std::string webpage = resp->content;
    if (resp->final_url == "https://www.clubdam.com/sorry/")
        throw ExtractorError("You are rate-limited. Try again later.", true);
    if (webpage.find("<h2>予期せぬエラーが発生しました。</h2>") != std::string::npos)
        throw ExtractorError("There is an error on server-side. Try again later.", true);
    auto description = rx_opt(
        ctx, {R"RE(<div id="public_comment">\s*<p>\s*([^<]*?)\s*</p>)RE"}, webpage, "description");
    auto uploader_id = rx_opt(
        ctx, {R"RE(<a href="https://www\.clubdam\.com/app/damtomo/member/info/Profile\.do\?damtomoId=([^"]+)")RE"},
        webpage, "uploader_id");
    std::map<std::string, std::string> data_dict;
    for (const auto& m : findall_regex(
             R"RE((?s)<(p|div)\s+class="([^" ]+?)">(.+?)</\1>)RE", webpage)) {
        if (m.size() > 3) {
            std::string val = clean_html(m[3]).value_or(m[3]);
            data_dict[m[2]] = std::regex_replace(val, std::regex(R"(\s+)"), " ");
        }
    }
    auto getd = [&](const std::string& k) -> std::string {
        auto it = data_dict.find(k);
        return it == data_dict.end() ? "" : it->second;
    };
    std::string user_name = getd("user_name");
    const std::string suffix = "さん";
    if (user_name.size() >= suffix.size() &&
        user_name.compare(user_name.size() - suffix.size(), suffix.size(), suffix) == 0)
        user_name = trim(user_name.substr(0, user_name.size() - suffix.size()));
    std::string title = getd("song_title");
    std::string xml_url = xml_url_tmpl;
    p = xml_url.find("%s");
    if (p != std::string::npos) xml_url.replace(p, 2, video_id);
    auto xml_text = download_xml(ctx.fetch, xml_url, video_id);
    if (!xml_text) throw ExtractorError("Unable to download stream XML", false, "", video_id);
    // Python strips the encoding="..." declaration; the C++ parser
    // tolerates it, so no transform is needed.
    auto doc = parse_xml(*xml_text);
    std::string m3u8_url;
    if (doc) {
        if (const XmlNode* el = xml_find_by_local(*doc, "streamingUrl"))
            m3u8_url = trim(el->text);
    }
    if (m3u8_url.empty()) throw ExtractorError("Failed to obtain m3u8 URL");
    auto formats = ctx.m3u8_formats(m3u8_url, video_id);
    Value out = Value::object({});
    out.set("id", Value(video_id));
    out.set("title", Value(title));
    if (uploader_id) out.set("uploader_id", Value(*uploader_id));
    if (description) out.set("description", Value(*description));
    out.set("uploader", Value(user_name));
    std::string date_raw = getd("date");
    auto date_s = rx_opt(ctx, {R"RE((\d{4}/\d{2}/\d{2}))RE"}, date_raw, "upload_date");
    if (date_s) {
        if (auto d = unified_strdate(*date_s)) out.set("upload_date", Value(*d));
    }
    auto view_s = rx_opt(ctx, {R"RE((\d+))RE"}, getd("audience"), "view_count");
    if (view_s) {
        if (auto v = int_or_none(Value(*view_s))) out.set("view_count", Value(static_cast<double>(*v)));
    }
    auto like_s = rx_opt(ctx, {R"RE((\d+))RE"}, getd("nice"), "like_count");
    if (like_s) {
        if (auto v = int_or_none(Value(*like_s))) out.set("like_count", Value(static_cast<double>(*v)));
    }
    out.set("track", Value(title));
    out.set("artist", Value(getd("song_artist")));
    Value fmts = Value::array({});
    for (const auto& f : formats) fmts.as_array().push_back(f);
    out.set("formats", fmts);
    return out;
}

IE_CLASS(DamtomoVideoIE, "DamtomoVideo",
         R"RE(https?://(?:www\.)?clubdam\.com/app/damtomo/(?:SP/)?karaokeMovie/StreamingDkm\.do\?karaokeMovieId=(?P<id>\d+))RE")
    std::string video_id = match_id(url).value_or("");
    return damtomo_extract(
        ctx, video_id,
        "https://www.clubdam.com/app/damtomo/karaokeMovie/StreamingDkm.do?karaokeMovieId=%s",
        "https://www.clubdam.com/app/damtomo/karaokeMovie/GetStreamingDkmUrlXML.do?movieSelectFlg=2&karaokeMovieId=%s");
IE_END

IE_CLASS(DamtomoRecordIE, "DamtomoRecord",
         R"RE(https?://(?:www\.)?clubdam\.com/app/damtomo/(?:SP/)?karaokePost/StreamingKrk\.do\?karaokeContributeId=(?P<id>\d+))RE")
    std::string video_id = match_id(url).value_or("");
    return damtomo_extract(
        ctx, video_id,
        "https://www.clubdam.com/app/damtomo/karaokePost/StreamingKrk.do?karaokeContributeId=%s",
        "https://www.clubdam.com/app/damtomo/karaokePost/GetStreamingKrkUrlXML.do?karaokeContributeId=%s");
IE_END

// ---- digiview.py ----
// Python returns a url_result to YoutubeIE with section_start/end and
// the video metadata as transparent extra fields.
IE_CLASS(DigiviewIE, "Digiview",
         R"RE(https?://(?:www\.)?ladigitale\.dev/digiview/#/v/(?P<id>[0-9a-f]+))RE")
    std::string video_id = match_id(url).value_or("");
    auto video_data = download_json(
        ctx.fetch, "https://ladigitale.dev/digiview/inc/recuperer_video.php", video_id,
        std::nullopt, true, std::optional<std::string>("id=" + video_id));
    if (!video_data) throw ExtractorError("Unable to download video JSON", false, "", video_id);
    std::string clip_id = jstr(*video_data, "videoId").value_or("");
    Value extra = Value::object({});
    if (const Value* v = jget(*video_data, "debut"))
        if (auto n = int_or_none(*v)) extra.set("section_start", Value(static_cast<double>(*n)));
    if (const Value* v = jget(*video_data, "fin"))
        if (auto n = int_or_none(*v)) extra.set("section_end", Value(static_cast<double>(*n)));
    if (auto d = jstr(*video_data, "description")) {
        auto c = clean_html(*d);
        if (c && !c->empty()) extra.set("description", Value(*c));
    }
    if (auto t = jstr(*video_data, "titre")) extra.set("title", Value(*t));
    if (auto th = jstr(*video_data, "vignette")) extra.set("thumbnail", Value(*th));
    if (const Value* v = jget(*video_data, "vues"))
        if (auto n = int_or_none(*v)) extra.set("view_count", Value(static_cast<double>(*n)));
    return url_result("https://www.youtube.com/watch?v=" + clip_id, std::string("Youtube"),
                      video_id, std::nullopt, true, extra);
IE_END

// ---- daum.py ----
// tvpot.daum.net is defunct, but the extractors are mechanical
// url_result redirects (DaumIE/DaumClipIE) and JSON pagination
// (DaumPlaylistIE/DaumUserIE). Python's DaumClipIE.suitable() returns
// False for playlist/user URLs and DaumPlaylistIE.suitable() returns
// False for user URLs; suitable() is not virtual in C++, so the same
// precedence is achieved by registration order (user, playlist, clip,
// video) in register_group20_extractors.
std::pair<std::string, Value> daum_get_entries(ExtractContext& ctx, const std::string& list_id,
                                               const std::string& list_id_type) {
    std::string name;
    Value entries = Value::array({});
    for (int pagenum = 1;; ++pagenum) {
        auto list_info = ctx.json(
            "http://tvpot.daum.net/mypot/json/GetClipInfo.do?size=48&init=true&order=date&page=" +
                std::to_string(pagenum) + "&" + list_id_type + "=" + list_id,
            list_id);
        if (!list_info) break;
        const Value* clips = jget(*list_info, "clip_list");
        if (clips && clips->is_array()) {
            for (const auto& clip : clips->as_array()) {
                auto vid = jstr(clip, "vid");
                if (!vid) continue;
                entries.as_array().push_back(
                    url_result("http://tvpot.daum.net/v/" + *vid));
            }
        }
        if (name.empty()) {
            const Value* pb = jget(*list_info, "playlist_bean");
            if (pb) name = jstr(*pb, "name").value_or("");
            if (name.empty()) {
                const Value* pi = jget(*list_info, "potInfo");
                if (pi) name = jstr(*pi, "name").value_or("");
            }
        }
        const Value* has_more = jget(*list_info, "has_more");
        if (!has_more || !has_more->is_bool() || !has_more->as_bool()) break;
    }
    return {name, entries};
}
std::optional<Value> daum_check_clip(ExtractContext& ctx, const std::string& url,
                                     const std::string& list_id) {
    auto qs = parse_qs(url);
    const auto* clip = qs.get("clipid");
    if (!clip || clip->empty()) return std::nullopt;
    std::string clip_id = clip->front();
    if (!yes_playlist(ctx.params, list_id, clip_id)) {
        return url_result("http://tvpot.daum.net/clip/ClipView.do?clipid=" + clip_id,
                          std::string("DaumClip"));
    }
    return std::nullopt;
}

IE_CLASS(DaumIE, "Daum",
         R"RE(https?://(?:(?:m\.)?tvpot\.daum\.net/v/|videofarm\.daum\.net/controller/player/VodPlayer\.swf\?vid=)(?P<id>[^?#&]+))RE")
    std::string video_id = match_id(url).value_or("");
    // Python: urllib.parse.unquote on the id.
    video_id = url_unquote(video_id);
    if (!std::all_of(video_id.begin(), video_id.end(),
                     [](unsigned char c) { return std::isdigit(c); }))
        video_id += "@my";
    return url_result("http://tv.kakao.com/embed/player/cliplink/" + video_id,
                      std::string("Kakao"), video_id);
IE_END

IE_CLASS(DaumClipIE, "DaumClip",
         R"RE(https?://(?:m\.)?tvpot\.daum\.net/(?:clip/ClipView\.(?:do|tv)|mypot/View\.do)\?.*?clipid=(?P<id>\d+))RE")
    std::string video_id = match_id(url).value_or("");
    return url_result("http://tv.kakao.com/embed/player/cliplink/" + video_id,
                      std::string("Kakao"), video_id);
IE_END

IE_CLASS(DaumPlaylistIE, "DaumPlaylist",
         R"RE(https?://(?:m\.)?tvpot\.daum\.net/mypot/(?:View\.do|Top\.tv)\?.*?playlistid=(?P<id>[0-9]+))RE")
    std::string list_id = match_id(url).value_or("");
    if (auto clip_result = daum_check_clip(ctx, url, list_id)) return *clip_result;
    auto [name, entries] = daum_get_entries(ctx, list_id, "playlistid");
    return playlist_result(entries, list_id, name);
IE_END

IE_CLASS(DaumUserIE, "DaumUser",
         R"RE(https?://(?:m\.)?tvpot\.daum\.net/mypot/(?:View|Top)\.(?:do|tv)\?.*?ownerid=(?P<id>[0-9a-zA-Z]+))RE")
    std::string list_id = match_id(url).value_or("");
    if (auto clip_result = daum_check_clip(ctx, url, list_id)) return *clip_result;
    auto qs = parse_qs(url);
    const auto* pl = qs.get("playlistid");
    if (pl && !pl->empty()) {
        return url_result("http://tvpot.daum.net/mypot/View.do?playlistid=" + pl->front(),
                          std::string("DaumPlaylist"));
    }
    auto [name, entries] = daum_get_entries(ctx, list_id, "ownerid");
    return playlist_result(entries, list_id, name);
IE_END

// ---- drtuber.py ----
IE_CLASS(DrTuberIE, "DrTuber",
         R"RE(https?://(?:(?:www|m)\.)?drtuber\.com/(?:video|embed)/(?P<id>\d+)(?:/(?P<display_id>[\w-]+))?)RE")
    auto [named, groups] = match_valid_url(url);
    std::string video_id = named.count("id") ? named.at("id") : "";
    std::string display_id = named.count("display_id") && !named.at("display_id").empty()
                                 ? named.at("display_id") : video_id;
    auto webpage = ctx.webpage("http://www.drtuber.com/video/" + video_id, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", display_id);
    auto video_data = ctx.json("http://www.drtuber.com/player_config_json/", video_id, true,
                               std::nullopt,
                               {{"vid", video_id}, {"embed", "0"}, {"aid", "0"}, {"domain_id", "0"}});
    if (!video_data) throw ExtractorError("Unable to download player config", false, "", video_id);
    Value formats = Value::array({});
    const Value* files = jget(*video_data, "files");
    if (files && files->is_object()) {
        for (const auto& kv : files->as_object()) {
            if (!kv.second.is_string() || kv.second.as_string().empty()) continue;
            Value f = Value::object({});
            f.set("format_id", Value(kv.first));
            f.set("quality", Value(kv.first == "hq" ? 2.0 : 1.0));
            f.set("url", Value(kv.second.as_string()));
            formats.as_array().push_back(f);
        }
    }
    std::optional<long long> duration;
    if (const Value* d = jget(*video_data, "duration")) duration = int_or_none(*d);
    if (!duration) {
        if (auto ds = jstr(*video_data, "duration_format")) duration = parse_duration(*ds);
    }
    auto title = html_rx_opt(ctx, {R"RE(<h1[^>]+class=["']title[^>]+>([^<]+))RE",
                                  R"RE(<title>([^<]+)\s*@\s+DrTuber)RE",
                                  R"RE(class="title_watch"[^>]*><(?:p|h\d+)[^>]*>([^<]+)<)RE",
                                  R"RE(<p[^>]+class="title_substrate">([^<]+)</p>)RE",
                                  R"RE(<title>([^<]+) - \d+)RE"}, *webpage, "title");
    auto thumbnail = html_rx_opt(ctx, {R"RE(poster="([^"]+)")RE"}, *webpage, "thumbnail");
    auto extract_count = [&](const std::string& id, const std::string& name,
                             bool required) -> std::optional<long long> {
        auto s = html_rx_opt(ctx, {R"RE(<span[^>]+(?:class|id)=")RE" + id +
                                   R"RE("[^>]*>([\d,\.]+)</span>)RE"},
                             *webpage, name + " count");
        if (!s) {
            if (required) throw RegexNotFoundError("Unable to extract " + name + " count");
            return std::nullopt;
        }
        return str_to_int(*s);
    };
    auto like_count = extract_count("rate_likes", "like", true);
    auto dislike_count = extract_count("rate_dislikes", "dislike", false);
    auto comment_count = extract_count("comments_count", "comment", true);
    std::vector<std::string> categories;
    if (auto cats = rx_opt(ctx, {R"RE(<div[^>]+class="categories_list">(.+?)</div>)RE"},
                           *webpage, "categories")) {
        for (const auto& m : findall_regex(R"RE(<a title="([^"]+)")RE", *cats)) {
            if (m.size() > 1) categories.push_back(m[1]);
        }
    }
    Value out = Value::object({});
    out.set("id", Value(video_id));
    out.set("display_id", Value(display_id));
    out.set("formats", formats);
    if (title) out.set("title", Value(*title));
    if (thumbnail) out.set("thumbnail", Value(*thumbnail));
    if (like_count) out.set("like_count", Value(static_cast<double>(*like_count)));
    if (dislike_count) out.set("dislike_count", Value(static_cast<double>(*dislike_count)));
    if (comment_count) out.set("comment_count", Value(static_cast<double>(*comment_count)));
    out.set("categories", arr_from(categories));
    if (auto age = rta_search(*webpage)) out.set("age_limit", Value(static_cast<double>(*age)));
    if (duration) out.set("duration", Value(static_cast<double>(*duration)));
    return out;
IE_END

// ---- dropbox.py ----
// The password path needs the 't' cookie for the /sm/auth POST; the
// injected fetcher carries no cookies, so a password-protected link
// raises the same expected error Python raises when no password is
// given (even when --video-password is set).
std::vector<std::string> dropbox_decoded_parts(const std::string& webpage) {
    std::vector<std::string> out;
    for (const auto& m : findall_regex(
             R"RE(registerStreamedPrefetch\s*\(\s*"[\w/+=]+"\s*,\s*"([\w/+=]+)")RE", webpage)) {
        if (m.size() > 1) {
            try {
                out.push_back(base64_decode_str(m[1]));
            } catch (...) {
            }
        }
    }
    std::reverse(out.begin(), out.end());
    return out;
}

IE_CLASS(DropboxIE, "Dropbox",
         R"RE(https?://(?:www\.)?dropbox\.com/(?:(?:e/)?scl/f[io]|sh?)/(?P<id>\w+))RE")
    std::string video_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    // Python: os.path.splitext(fn)[0] where fn is the unquoted basename.
    std::string fn = url_unquote(url_basename(url));
    size_t dot = fn.rfind('.');
    std::string title = (dot == std::string::npos) ? fn : fn.substr(0, dot);
    std::optional<std::string> content_id;
    for (const auto& part : dropbox_decoded_parts(*webpage)) {
        if (part.find("/sm/password") != std::string::npos) {
            content_id = rx_group_opt(ctx, {R"RE(content_id=([\w.+=/-]+))RE"}, part,
                                      "content ID", "1");
            break;
        }
    }
    if (content_id) {
        throw ExtractorError("Password protected video, use --video-password <password>", true);
    }
    Value formats = Value::array({});
    Value subtitles = Value::object({});
    bool has_anonymous_download = false;
    std::optional<std::string> thumbnail;
    for (const auto& part : dropbox_decoded_parts(*webpage)) {
        if (!has_anonymous_download) {
            auto anon = rx_opt(ctx, {R"RE((anonymous:\tanonymous))RE"}, part, "anonymous");
            if (anon) has_anonymous_download = true;
        }
        auto transcode = rx_opt(ctx, {R"RE(\n.?((?:https://[^\x03\x08\x12\n]+\.m3u8)))RE"}, part,
                                "transcode url");
        if (!transcode) continue;
        auto [fmts, subs] = ctx.m3u8_formats_and_subtitles(*transcode, video_id);
        for (const auto& f : fmts) formats.as_array().push_back(f);
        subtitles = subs;
        thumbnail = rx_opt(ctx, {R"RE((https://www\.dropbox\.com/temp_thumb_from_token/[\w/?&=]+))RE"},
                           part, "thumbnail");
        break;
    }
    if (has_anonymous_download) {
        Value f = Value::object({});
        f.set("url", Value(update_url_query(url, {{"dl", {"1"}}})));
        f.set("format_id", Value("original"));
        f.set("format_note", Value("Original"));
        f.set("quality", Value(1.0));
        formats.as_array().push_back(f);
    }
    Value out = Value::object({});
    out.set("id", Value(video_id));
    out.set("title", Value(title));
    out.set("formats", formats);
    out.set("subtitles", subtitles);
    if (thumbnail) out.set("thumbnail", Value(*thumbnail));
    return out;
IE_END

// ---- dumpert.py ----
IE_CLASS(DumpertIE, "Dumpert",
         R"RE((?P<protocol>https?)://(?:(?:www|legacy)\.)?dumpert\.nl/(?:(?:mediabase|embed|item)/|[^#]*[?&]selectedId=)(?P<id>[0-9]+[/_][0-9a-zA-Z]+))RE")
    std::string video_id = match_id(url).value_or("");
    std::replace(video_id.begin(), video_id.end(), '_', '/');
    std::string api_id = video_id;
    std::replace(api_id.begin(), api_id.end(), '/', '_');
    auto data = ctx.json("http://api-live.dumpert.nl/mobile_api/json/info/" + api_id, video_id);
    if (!data) throw ExtractorError("Unable to download video info", false, "", video_id);
    const Value* items = jget(*data, "items");
    if (!items || !items->is_array() || items->as_array().empty())
        throw ExtractorError("No video items", false, "", video_id);
    const Value& item = items->as_array()[0];
    std::string title = jstr(item, "title").value_or("");
    const Value* media_list = jget(item, "media");
    const Value* media = nullptr;
    if (media_list && media_list->is_array()) {
        for (const auto& m : media_list->as_array()) {
            if (jstr(m, "mediatype") == std::optional<std::string>("VIDEO")) {
                media = &m;
                break;
            }
        }
    }
    if (!media) throw ExtractorError("No video media", false, "", video_id);
    static const std::vector<std::string> kQualities = {"flv", "mobile", "tablet", "720p", "1080p"};
    Value formats = Value::array({});
    const Value* variants = jget(*media, "variants");
    if (variants && variants->is_array()) {
        for (const auto& variant : variants->as_array()) {
            auto uri = jstr(variant, "uri");
            if (!uri) continue;
            std::string version = jstr(variant, "version").value_or("");
            int preference = qualities_quality(kQualities, version);
            auto ext = determine_ext(*uri);
            if (ext && *ext == "m3u8") {
                M3u8Opts mo;
                mo.ext = "mp4";
                mo.m3u8_id = version;
                mo.quality = static_cast<double>(preference);
                for (const auto& f : ctx.m3u8_formats(*uri, video_id, mo))
                    formats.as_array().push_back(f);
            } else {
                Value f = Value::object({});
                f.set("url", Value(*uri));
                f.set("format_id", Value(version));
                f.set("quality", Value(static_cast<double>(preference)));
                formats.as_array().push_back(f);
            }
        }
    }
    Value thumbnails = Value::array({});
    const Value* stills = jget(item, "stills");
    if (stills && stills->is_object()) {
        for (const std::string& t : {"thumb", "still"}) {
            for (const std::string& s : {"", "-medium", "-large"}) {
                std::string still_id = t + s;
                auto still_url = jstr(*stills, still_id);
                if (!still_url) continue;
                Value th = Value::object({});
                th.set("id", Value(still_id));
                th.set("url", Value(*still_url));
                thumbnails.as_array().push_back(th);
            }
        }
    }
    const Value* stats = jget(item, "stats");
    Value out = Value::object({});
    out.set("id", Value(video_id));
    out.set("title", Value(title));
    if (auto d = jstr(item, "description")) out.set("description", Value(*d));
    out.set("thumbnails", thumbnails);
    out.set("formats", formats);
    if (const Value* d = jget(*media, "duration"))
        if (auto v = int_or_none(*d)) out.set("duration", Value(static_cast<double>(*v)));
    if (stats) {
        if (const Value* v = jget(*stats, "kudos_total"))
            if (auto n = int_or_none(*v)) out.set("like_count", Value(static_cast<double>(*n)));
        if (const Value* v = jget(*stats, "views_total"))
            if (auto n = int_or_none(*v)) out.set("view_count", Value(static_cast<double>(*n)));
    }
    return out;
IE_END

// ---- drtv.py ----
// Python fetches the anonymous token in _real_initialize (once per
// instance); here it is fetched lazily inside _real_extract (once per
// extraction) because the C++ base has no _real_initialize hook.
std::string drtv_anonymous_token(ExtractContext& ctx) {
    std::string device_id = random_hex(8) + "-" + random_hex(4) + "-" + random_hex(4) + "-" +
                            random_hex(4) + "-" + random_hex(12);
    std::string body = "{\"deviceId\": \"" + device_id +
                       "\", \"scopes\": [\"Catalog\"], \"optout\": true}";
    auto resp = download_json(
        ctx.fetch, "https://isl.dr-massive.com/api/authorization/anonymous-sso", std::nullopt,
        std::nullopt, true, std::optional<std::string>(body),
        {{"content-type", "application/json"}},
        {{"device", "phone_android"}, {"lang", "da"}, {"supportFallbackToken", "true"}});
    if (!resp) throw ExtractorError("Unable to get anonymous token");
    // traverse_obj(response, (lambda _, x: x['type'] == 'UserAccount',
    // 'value', {str}), get_all=False): first value whose type is
    // UserAccount, recursively.
    std::function<std::optional<std::string>(const Value&)> find_token =
        [&](const Value& v) -> std::optional<std::string> {
        if (v.is_object()) {
            auto type = jstr(v, "type");
            if (type && *type == "UserAccount") {
                if (auto val = jstr(v, "value")) return val;
            }
            for (const auto& kv : v.as_object()) {
                if (auto t = find_token(kv.second)) return t;
            }
        } else if (v.is_array()) {
            for (const auto& el : v.as_array()) {
                if (auto t = find_token(el)) return t;
            }
        }
        return std::nullopt;
    };
    auto token = find_token(*resp);
    if (!token) throw ExtractorError("Unable to get anonymous token");
    return *token;
}
const Value* drtv_find_item(const Value& json_data) {
    const Value* cache = jget(json_data, "cache");
    const Value* page = cache ? jget(*cache, "page") : nullptr;
    if (!page || !page->is_object()) return nullptr;
    for (const auto& kv : page->as_object()) {
        const Value& v = kv.second;
        if (!v.is_object()) continue;
        const Value* entries = jget(v, "entries");
        if (entries && entries->is_array() && !entries->as_array().empty()) {
            const Value& first = entries->as_array()[0];
            const Value* item = jget(first, "item");
            if (item) return item;
        }
        const Value* item = jget(v, "item");
        if (item) return item;
    }
    return nullptr;
}

IE_CLASS(DRTVIE, "DRTV",
         R"RE(https?://(?:(?:www\.)?dr\.dk/tv/se(?:/ondemand)?/(?:[^/?#]+/)*|(?:www\.)?(?:dr\.dk|dr-massive\.com)/drtv/(?:se|episode|program)/)(?P<id>[\da-z_-]+))RE")
    std::string url_slug = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, url_slug);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", url_slug);
    auto json_data = search_json_opt(ctx, R"RE(window\.__data\s*=)RE", *webpage, "data", url_slug);
    const Value* item_ptr = json_data ? drtv_find_item(*json_data) : nullptr;
    Value item_owned;
    std::string item_id;
    if (item_ptr) {
        item_owned = *item_ptr;
        auto path = jstr(item_owned, "path");
        if (path) {
            auto m = rx_group_opt(ctx, {R"RE(_(\d+)$)RE"}, *path, "item ID", "1");
            if (m) item_id = *m;
        }
    }
    if (item_id.empty()) {
        size_t us = url_slug.rfind('_');
        item_id = (us == std::string::npos) ? url_slug : url_slug.substr(us + 1);
        auto backup = ctx.json(
            "https://production-cdn.dr-massive.com/api/items/" + item_id, item_id,
            true, std::nullopt,
            {{"device", "web_browser"}, {"expand", "all"}, {"ff", "idp,ldp,rpt"},
             {"geoLocation", "dk"}, {"isDeviceAbroad", "false"}, {"lang", "da"},
             {"segments", "drtv,optedout"}, {"sub", "Anonymous"}});
        if (!backup) throw ExtractorError("Unable to download backup item data", false, "", item_id);
        item_owned = *backup;
    }
    const Value& item = item_owned;
    std::string video_id = item_id;
    if (auto custom = jstr(item, "customId")) {
        size_t colon = custom->rfind(':');
        video_id = (colon == std::string::npos) ? *custom : custom->substr(colon + 1);
    }
    std::string token = drtv_anonymous_token(ctx);
    auto stream_data = ctx.json(
        "https://production.dr-massive.com/api/account/items/" + item_id + "/videos", video_id,
        true, std::nullopt,
        {{"delivery", "stream"}, {"device", "web_browser"}, {"ff", "idp,ldp,rpt"},
         {"lang", "da"}, {"resolution", "HD-1080"}, {"sub", "Anonymous"}},
        {{"authorization", "Bearer " + token}});
    Value formats = Value::array({});
    Value subtitles = Value::object({});
    static const std::map<std::string, std::string> kSubLangs = {
        {"DanishLanguageSubtitles", "da"},
        {"ForeignLanguageSubtitles", "da_foreign"},
        {"CombinedLanguageSubtitles", "da_combined"},
    };
    if (stream_data && stream_data->is_object()) {
        for (const auto& kv : stream_data->as_object()) {
            const Value& stream = kv.second;
            if (!stream.is_object()) continue;
            auto stream_url = jstr(stream, "url");
            if (!stream_url) continue;
            std::string format_id = jstr(stream, "format").value_or("na");
            std::string access_service = jstr(stream, "accessService").value_or("");
            std::optional<double> preference;
            std::string subtitle_suffix;
            if (access_service == "SpokenSubtitles" || access_service == "SignLanguage" ||
                access_service == "VisuallyInterpreted") {
                preference = -1;
                format_id += "-" + access_service;
                subtitle_suffix = "-" + access_service;
            } else if (access_service == "StandardVideo") {
                preference = 1;
            }
            M3u8Opts mo;
            mo.ext = "mp4";
            mo.preference = preference;
            mo.m3u8_id = format_id;
            mo.fatal = false;
            auto [fmts, subs] = ctx.m3u8_formats_and_subtitles(*stream_url, video_id, mo);
            for (const auto& f : fmts) formats.as_array().push_back(f);
            const Value* api_subs = jget(stream, "subtitles");
            std::vector<const Value*> sub_tracks;
            if (api_subs) {
                if (api_subs->is_array()) {
                    for (const auto& s : api_subs->as_array()) sub_tracks.push_back(&s);
                } else if (api_subs->is_object()) {
                    for (const auto& skv : api_subs->as_object()) sub_tracks.push_back(&skv.second);
                }
            }
            bool have_api = false;
            for (const Value* st : sub_tracks) {
                auto link = jstr(*st, "link");
                if (!link) continue;
                have_api = true;
                std::string lang = jstr(*st, "language").value_or("da");
                auto it = kSubLangs.find(lang);
                std::string key = (it == kSubLangs.end() ? lang : it->second) + subtitle_suffix;
                Value entry = Value::object({});
                entry.set("url", Value(*link));
                std::string ext = "vtt";
                if (auto fmt = jstr(*st, "format")) {
                    auto e = mimetype2ext(*fmt);
                    if (e) ext = *e;
                }
                entry.set("ext", Value(ext));
                if (!subtitles.find(key)) subtitles.set(key, Value::array({}));
                subtitles.find(key)->as_array().push_back(entry);
            }
            if (!have_api) subtitles = merge_subtitles({subtitles, subs});
        }
    }
    if (formats.as_array().empty()) {
        const Value* season = jget(item, "season");
        const Value* cf = season ? jget(*season, "customFields") : nullptr;
        const Value* geo = cf ? jget(*cf, "IsGeoRestricted") : nullptr;
        if (geo && geo->is_bool() && geo->as_bool())
            throw GeoRestrictedError("This video is only available in Denmark", {"DK"});
    }
    Value out = Value::object({});
    out.set("id", Value(video_id));
    out.set("formats", formats);
    out.set("subtitles", subtitles);
    if (auto t = jstr(item, "title")) out.set("title", Value(*t));
    if (auto t = jstr(item, "contextualTitle")) out.set("alt_title", Value(*t));
    if (auto d = jstr(item, "description")) out.set("description", Value(*d));
    const Value* images = jget(item, "images");
    if (images) {
        if (auto w = jstr(*images, "wallpaper")) out.set("thumbnail", Value(*w));
    }
    const Value* cf2 = jget(item, "customFields");
    if (cf2) {
        if (auto ts = jstr(*cf2, "AvailableFrom")) {
            if (auto v = parse_iso8601(*ts)) out.set("timestamp", Value(static_cast<double>(*v)));
        }
    }
    if (const Value* d = jget(item, "duration"))
        if (auto v = int_or_none(*d)) out.set("duration", Value(static_cast<double>(*v)));
    const Value* season = jget(item, "season");
    if (season) {
        const Value* show = jget(*season, "show");
        if (show) {
            if (auto s = jstr(*show, "title")) out.set("series", Value(*s));
        }
        if (auto s = jstr(*season, "title")) out.set("season", Value(*s));
        if (const Value* n = jget(*season, "seasonNumber"))
            if (auto v = int_or_none(*n)) out.set("season_number", Value(static_cast<double>(*v)));
        std::optional<std::string> season_id;
        if (auto p = jstr(*season, "path")) {
            auto m = rx_group_opt(ctx, {R"RE(_(\d+)$)RE"}, *p, "season ID", "1");
            if (m) season_id = *m;
        }
        if (!season_id) season_id = jstr_or_num(*season, "seasonId");
        if (season_id) out.set("season_id", Value(*season_id));
    }
    if (auto e = jstr(item, "episodeName")) out.set("episode", Value(*e));
    if (const Value* n = jget(item, "episodeNumber"))
        if (auto v = int_or_none(*n)) out.set("episode_number", Value(static_cast<double>(*v)));
    if (const Value* y = jget(item, "releaseYear"))
        if (auto v = int_or_none(*y)) out.set("release_year", Value(static_cast<double>(*v)));
    return out;
IE_END

IE_CLASS(DRTVLiveIE, "DRTVLive",
         R"RE(https?://(?:www\.)?dr\.dk/(?:tv|TV)/live/(?P<id>[\da-z-]+))RE")
    std::string channel_id = match_id(url).value_or("");
    auto channel_data = ctx.json("https://www.dr.dk/mu-online/api/1.0/channel/" + channel_id,
                                 channel_id);
    if (!channel_data) throw ExtractorError("Unable to download channel JSON", false, "", channel_id);
    std::string title = jstr(*channel_data, "Title").value_or("");
    Value formats = Value::array({});
    const Value* servers = jget(*channel_data, "StreamingServers");
    if (servers && servers->is_array()) {
        for (const auto& ss : servers->as_array()) {
            auto server = jstr(ss, "Server");
            if (!server) continue;
            std::string link_type = jstr(ss, "LinkType").value_or("");
            const Value* qualities = jget(ss, "Qualities");
            if (!qualities || !qualities->is_array()) continue;
            for (const auto& quality : qualities->as_array()) {
                const Value* streams = jget(quality, "Streams");
                if (!streams || !streams->is_array()) continue;
                for (const auto& stream : streams->as_array()) {
                    auto stream_path = jstr(stream, "Stream");
                    if (!stream_path) continue;
                    if (link_type == "HLS") {
                        std::string stream_url = update_url_query(
                            *server + "/" + *stream_path, {{"b", {""}}});
                        M3u8Opts mo;
                        mo.ext = "mp4";
                        mo.m3u8_id = link_type;
                        mo.fatal = false;
                        mo.live = true;
                        for (const auto& f : ctx.m3u8_formats(stream_url, channel_id, mo))
                            formats.as_array().push_back(f);
                    } else if (link_type == "HDS") {
                        std::string f4m_url = update_url_query(
                            *server + "/" + *stream_path, {{"hdcore", {"3.7.0"}}});
                        ManifestOpts mo;
                        mo.f4m_id = link_type;
                        mo.fatal = false;
                        for (const auto& f : ctx.f4m_formats(f4m_url, channel_id, mo))
                            formats.as_array().push_back(f);
                    }
                }
            }
        }
    }
    Value out = Value::object({});
    out.set("id", Value(channel_id));
    out.set("title", Value(title));
    if (auto th = jstr(*channel_data, "PrimaryImageUri")) out.set("thumbnail", Value(*th));
    out.set("formats", formats);
    out.set("is_live", Value(true));
    return out;
IE_END

Value drtv_series_entries(ExtractContext& ctx, const Value& data, bool seasons) {
    const Value* entries0 = nullptr;
    const Value* entries = jget(data, "entries");
    if (entries && entries->is_array() && !entries->as_array().empty())
        entries0 = &entries->as_array()[0];
    const Value* item = entries0 ? jget(*entries0, "item") : nullptr;
    Value out = Value::array({});
    if (!item) return out;
    std::string series_title;
    std::optional<long long> season_number;
    if (auto t = jstr(*item, "title")) series_title = *t;
    if (const Value* n = jget(*item, "seasonNumber"))
        season_number = int_or_none(*n);
    const Value* list = nullptr;
    if (seasons) {
        const Value* show = jget(*item, "show");
        list = show ? jget(*show, "seasons") : nullptr;
        if (list) list = jget(*list, "items");
    } else {
        const Value* episodes = jget(*item, "episodes");
        list = episodes ? jget(*episodes, "items") : nullptr;
    }
    if (!list || !list->is_array()) return out;
    for (const auto& ep : list->as_array()) {
        auto path = jstr(ep, "path");
        if (!path) continue;
        Value extra = Value::object({});
        if (auto t = jstr(ep, "title")) extra.set("title", Value(*t));
        if (auto t = jstr(ep, "contextualTitle")) extra.set("alt_title", Value(*t));
        if (!seasons) {
            if (auto t = jstr(ep, "episodeName")) extra.set("episode", Value(*t));
            if (auto t = jstr(ep, "shortDescription")) extra.set("description", Value(*t));
            if (const Value* n = jget(ep, "episodeNumber"))
                if (auto v = int_or_none(*n))
                    extra.set("episode_number", Value(static_cast<double>(*v)));
        }
        if (!series_title.empty()) extra.set("series", Value(series_title));
        if (season_number) extra.set("season_number", Value(static_cast<double>(*season_number)));
        out.as_array().push_back(url_result("https://www.dr.dk/drtv" + *path,
                                            std::string(seasons ? "DRTVSeason" : "DRTV"),
                                            std::nullopt, std::nullopt, false, extra));
    }
    return out;
}

IE_CLASS(DRTVSeasonIE, "DRTVSeason",
         R"RE(https?://(?:www\.)?(?:dr\.dk|dr-massive\.com)/drtv/saeson/(?P<display_id>[\w-]+)_(?P<id>\d+))RE")
    auto [named, groups] = match_valid_url(url);
    std::string display_id = named.count("display_id") ? named.at("display_id") : "";
    std::string season_id = named.count("id") ? named.at("id") : "";
    auto data = ctx.json(
        "https://production-cdn.dr-massive.com/api/page?device=web_browser&item_detail_expand=all&lang=da&max_list_prefetch=3&path=/saeson/" +
            display_id + "_" + season_id,
        display_id);
    if (!data) throw ExtractorError("Unable to download season JSON", false, "", display_id);
    Value entries = drtv_series_entries(ctx, *data, false);
    const Value* entries0 = nullptr;
    const Value* entries_arr = jget(*data, "entries");
    if (entries_arr && entries_arr->is_array() && !entries_arr->as_array().empty())
        entries0 = &entries_arr->as_array()[0];
    const Value* item = entries0 ? jget(*entries0, "item") : nullptr;
    Value extra = Value::object({});
    extra.set("display_id", Value(display_id));
    if (item) {
        if (auto t = jstr(*item, "contextualTitle")) extra.set("alt_title", Value(*t));
        if (auto t = jstr(*item, "title")) extra.set("series", Value(*t));
        if (const Value* n = jget(*item, "seasonNumber"))
            if (auto v = int_or_none(*n))
                extra.set("season_number", Value(static_cast<double>(*v)));
    }
    std::string title;
    if (item) title = jstr(*item, "title").value_or("");
    return playlist_result(entries, season_id, title, std::nullopt, false, extra);
IE_END

IE_CLASS(DRTVSeriesIE, "DRTVSeries",
         R"RE(https?://(?:www\.)?(?:dr\.dk|dr-massive\.com)/drtv/serie/(?P<display_id>[\w-]+)_(?P<id>\d+))RE")
    auto [named, groups] = match_valid_url(url);
    std::string display_id = named.count("display_id") ? named.at("display_id") : "";
    std::string series_id = named.count("id") ? named.at("id") : "";
    auto data = ctx.json(
        "https://production-cdn.dr-massive.com/api/page?device=web_browser&item_detail_expand=all&lang=da&max_list_prefetch=3&path=/serie/" +
            display_id + "_" + series_id,
        display_id);
    if (!data) throw ExtractorError("Unable to download series JSON", false, "", display_id);
    Value entries = drtv_series_entries(ctx, *data, true);
    const Value* entries0 = nullptr;
    const Value* entries_arr = jget(*data, "entries");
    if (entries_arr && entries_arr->is_array() && !entries_arr->as_array().empty())
        entries0 = &entries_arr->as_array()[0];
    const Value* item = entries0 ? jget(*entries0, "item") : nullptr;
    Value extra = Value::object({});
    extra.set("display_id", Value(display_id));
    if (item) {
        if (auto t = jstr(*item, "contextualTitle")) extra.set("alt_title", Value(*t));
        if (auto t = jstr(*item, "title")) extra.set("series", Value(*t));
    }
    std::string title;
    if (item) title = jstr(*item, "title").value_or("");
    return playlist_result(entries, series_id, title, std::nullopt, false, extra);
IE_END

// ---- dlf.py ----
Value dlf_parse_button_attrs(ExtractContext& ctx, const std::string& button,
                             const std::optional<std::string>& audio_id_in) {
    Value attrs = extract_attributes(button);
    std::string audio_id = audio_id_in.value_or("");
    if (audio_id.empty()) audio_id = jstr(attrs, "data-audio-diraid").value_or("");
    std::optional<std::string> url;
    for (const std::string& key : {"data-audio-download-src", "data-audio", "data-audioreference",
                                   "data-audio-src"}) {
        auto v = jstr(attrs, key);
        if (v) {
            // Python: traverse_obj(..., expected_type=url_or_none).
            if (v->find("://") != std::string::npos || v->rfind("/", 0) == 0) {
                url = *v;
                break;
            }
        }
    }
    std::string ext;
    if (url) {
        auto e = determine_ext(*url);
        if (e) ext = *e;
    }
    Value out = Value::object({});
    out.set("id", Value(audio_id));
    std::optional<std::string> title;
    for (const std::string& key : {"data-audiotitle", "data-audio-title",
                                   "data-audio-download-tracking-title"}) {
        if (auto v = jstr(attrs, key)) {
            title = *v;
            break;
        }
    }
    if (title) out.set("title", Value(*title));
    for (const std::string& key : {"data-audioduration", "data-audio-duration"}) {
        const Value* v = jget(attrs, key);
        if (v) {
            if (auto n = int_or_none(*v)) {
                out.set("duration", Value(static_cast<double>(*n)));
                break;
            }
        }
    }
    if (auto th = jstr(attrs, "data-audioimage")) out.set("thumbnail", Value(*th));
    if (auto u = jstr(attrs, "data-audio-producer")) out.set("uploader", Value(*u));
    if (auto s = jstr(attrs, "data-audio-series")) out.set("series", Value(*s));
    if (auto c = jstr(attrs, "data-audio-origin-site-name")) out.set("channel", Value(*c));
    if (auto w = jstr(attrs, "data-audio-download-tracking-path")) out.set("webpage_url", Value(*w));
    Value formats = Value::array({});
    if (url) {
        if (ext == "m3u8") {
            M3u8Opts mo;
            mo.fatal = false;
            for (const auto& f : ctx.m3u8_formats(*url, audio_id, mo))
                formats.as_array().push_back(f);
        } else {
            Value f = Value::object({});
            f.set("url", Value(*url));
            f.set("ext", Value(ext));
            f.set("vcodec", Value("none"));
            formats.as_array().push_back(f);
        }
    }
    out.set("formats", formats);
    return out;
}

IE_CLASS(DLFIE, "DLF",
         R"RE(https?://(?:www\.)?deutschlandfunk\.de/[\w-]+-dlf-(?P<id>[\da-f]{8})-100\.html)RE")
    std::string audio_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, audio_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", audio_id);
    std::string button = rx_fatal(
        ctx, {R"RE((<button[^>]+alt="Anhören"[^>]+data-audio-diraid[^>]*>))RE"}, *webpage, "button");
    return dlf_parse_button_attrs(ctx, button, audio_id);
IE_END

IE_CLASS(DLFCorpusIE, "DLFCorpus",
         // Python has (?![\w-]+-dlf-[\da-f]{8}) here; std::regex has no
         // lookahead, so the guard is dropped: a -dlf-<hex>-100.html URL
         // would also match this pattern, but DLFIE is registered first
         // and find_extractor returns the first suitable match.
         R"RE(https?://(?:www\.)?deutschlandfunk\.de/(?P<id>[\w-]+-\d+)\.html)RE")
    std::string playlist_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, playlist_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", playlist_id);
    Value entries = Value::array({});
    for (const auto& m : findall_regex(
             R"RE((<button[^>]+alt="Anhören"[^>]+data-audio-diraid[^>]*>))RE", *webpage)) {
        if (m.size() > 1)
            entries.as_array().push_back(dlf_parse_button_attrs(ctx, m[1], std::nullopt));
    }
    Value extra = Value::object({});
    auto desc = html_search_meta({"description", "og:description", "twitter:description"},
                                 *webpage, std::nullopt, nonfatal_opts(ctx));
    if (desc) extra.set("description", Value(*desc));
    auto title = html_search_meta({"og:title", "twitter:title"}, *webpage, std::nullopt,
                                  nonfatal_opts(ctx));
    return playlist_result(entries, playlist_id, title, std::nullopt, false, extra);
IE_END

// ---- disney.py ----
IE_CLASS(DisneyIE, "Disney",
         R"RE(https?://(?P<domain>(?:[^/]+\.)?(?:disney\.[a-z]{2,3}(?:\.[a-z]{2})?|disney(?:(?:me|latino)\.com|turkiye\.com\.tr|channel\.de)|(?:starwars|marvelkids)\.com))/(?:(?:embed/|(?:[^/]+/)+[\w-]+-)(?P<id>[a-z0-9]{24})|(?:[^/]+/)?(?P<display_id>[^/?#]+)))RE")
    auto [named, groups] = match_valid_url(url);
    std::string domain = named.count("domain") ? named.at("domain") : "";
    std::string video_id = named.count("id") ? named.at("id") : "";
    std::string display_id = named.count("display_id") ? named.at("display_id") : "";
    Value video_data;
    Value page_data;
    if (video_id.empty()) {
        auto webpage = ctx.webpage(url, display_id);
        if (!webpage) throw ExtractorError("Unable to download webpage", false, "", display_id);
        std::string grill = rx_fatal(ctx, {R"RE(Grill\.burger\s*=\s*({.+})\s*:)RE"}, *webpage,
                                     "grill data");
        grill = std::regex_replace(grill, std::regex(R"RE("\s*\+\s*")RE"), "");
        auto parsed = parse_json_ie(grill, display_id);
        if (!parsed) throw ExtractorError("Unable to parse grill data", false, "", display_id);
        page_data = *parsed;
        const Value* stack = jget(page_data, "stack");
        if (stack && stack->is_array()) {
            for (const auto& s : stack->as_array()) {
                if (jstr(s, "type") == std::optional<std::string>("video")) {
                    const Value* d = jget(s, "data");
                    if (d && d->is_array() && !d->as_array().empty()) video_data = d->as_array()[0];
                    break;
                }
            }
        }
    } else {
        auto webpage = ctx.webpage("http://" + domain + "/embed/" + video_id, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
        auto parsed_s = rx_fatal(ctx, {R"RE(Disney\.EmbedVideo\s*=\s*({.+});)RE"}, *webpage,
                                 "embed data");
        auto parsed = parse_json_ie(parsed_s, video_id);
        if (!parsed) throw ExtractorError("Unable to parse embed data", false, "", video_id);
        page_data = *parsed;
        const Value* v = jget(page_data, "video");
        if (v) video_data = *v;
    }
    if (!video_data.is_object()) throw ExtractorError("Unable to extract video data");
    const Value* externals = jget(video_data, "externals");
    if (externals && externals->is_array()) {
        for (const auto& external : externals->as_array()) {
            if (jstr(external, "source") == std::optional<std::string>("vevo")) {
                return url_result("vevo:" + jstr(external, "data_id").value_or(""),
                                  std::string("Vevo"));
            }
        }
    }
    video_id = jstr(video_data, "id").value_or(video_id);
    std::string title = jstr(video_data, "title").value_or("");
    Value formats = Value::array({});
    const Value* flavors = jget(video_data, "flavors");
    if (flavors && flavors->is_array()) {
        for (const auto& flavor : flavors->as_array()) {
            std::string flavor_format = jstr(flavor, "format").value_or("");
            auto flavor_url = jstr(flavor, "url");
            if (!flavor_url || flavor_url->rfind("http", 0) != 0 || flavor_format == "mp4_access")
                continue;
            std::optional<long long> tbr;
            if (const Value* b = jget(flavor, "bitrate")) tbr = int_or_none(*b);
            if (tbr && *tbr == 99999) {
                std::string no_ks = update_url_query(*flavor_url, {{"ks", {""}}});
                M3u8Opts mo;
                mo.ext = "mp4";
                mo.m3u8_id = flavor_format;
                mo.fatal = false;
                for (const auto& f : ctx.m3u8_formats(no_ks, video_id, mo)) {
                    auto fu = jstr(f, "url");
                    if (fu && fu->find("/fpshls/") != std::string::npos) continue;
                    formats.as_array().push_back(f);
                }
                continue;
            }
            auto ext = determine_ext(*flavor_url);
            std::string ext_s = ext.value_or("");
            if (flavor_format == "applehttp" || ext_s == "m3u8") ext_s = "mp4";
            std::optional<long long> width, height;
            if (const Value* w = jget(flavor, "width")) width = int_or_none(*w);
            if (const Value* h = jget(flavor, "height")) height = int_or_none(*h);
            Value f = Value::object({});
            f.set("format_id", Value(join_nonempty(
                {std::optional<std::string>(flavor_format),
                 tbr ? std::optional<std::string>(std::to_string(*tbr)) : std::nullopt}, "-")));
            f.set("url", Value(*flavor_url));
            if (width) f.set("width", Value(static_cast<double>(*width)));
            if (height) f.set("height", Value(static_cast<double>(*height)));
            if (tbr) f.set("tbr", Value(static_cast<double>(*tbr)));
            f.set("ext", Value(ext_s));
            if (width && height && *width == 0 && *height == 0) f.set("vcodec", Value("none"));
            formats.as_array().push_back(f);
        }
    }
    if (formats.as_array().empty()) {
        const Value* expired = jget(video_data, "expired");
        if (expired && expired->is_bool() && expired->as_bool()) {
            std::string msg = "Disney said: ";
            const Value* tr = jget(page_data, "translations");
            if (tr) msg += jstr(*tr, "video_expired").value_or("");
            throw ExtractorError(msg, true);
        }
    }
    Value subtitles = Value::object({});
    const Value* captions = jget(video_data, "captions");
    if (captions && captions->is_array()) {
        for (const auto& caption : captions->as_array()) {
            auto caption_url = jstr(caption, "url");
            std::string caption_format = jstr(caption, "format").value_or("");
            if (!caption_url || caption_format.rfind("unknown", 0) == 0) continue;
            std::string lang = jstr(caption, "language").value_or("en");
            Value entry = Value::object({});
            entry.set("url", Value(*caption_url));
            entry.set("ext", Value(caption_format == "webvtt" ? "vtt" : caption_format));
            if (!subtitles.find(lang)) subtitles.set(lang, Value::array({}));
            subtitles.find(lang)->as_array().push_back(entry);
        }
    }
    Value out = Value::object({});
    out.set("id", Value(video_id));
    out.set("title", Value(title));
    auto desc = jstr(video_data, "description");
    if (!desc) desc = jstr(video_data, "short_desc");
    if (desc) out.set("description", Value(*desc));
    auto thumb = jstr(video_data, "thumb");
    if (!thumb) thumb = jstr(video_data, "thumb_secure");
    if (thumb) out.set("thumbnail", Value(*thumb));
    if (const Value* d = jget(video_data, "duration_sec"))
        if (auto v = int_or_none(*d)) out.set("duration", Value(static_cast<double>(*v)));
    if (auto pd = jstr(video_data, "publish_date")) {
        if (auto d = unified_strdate(*pd)) out.set("upload_date", Value(*d));
    }
    out.set("formats", formats);
    out.set("subtitles", subtitles);
    return out;
IE_END

}  // namespace

void register_group20_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out) {
    out.push_back(std::make_shared<DacastVODIE>());
    out.push_back(std::make_shared<DacastPlaylistIE>());
    out.push_back(std::make_shared<DailyWireIE>());
    out.push_back(std::make_shared<DailyWirePodcastIE>());
    out.push_back(std::make_shared<DctpTvIE>());
    out.push_back(std::make_shared<DVTVIE>());
    // DW/Daum registration order matters: the playlist/user variants
    // must be found before the clip variant (Python suitable() guards).
    out.push_back(std::make_shared<DWIE>());
    out.push_back(std::make_shared<DWArticleIE>());
    out.push_back(std::make_shared<DamtomoVideoIE>());
    out.push_back(std::make_shared<DamtomoRecordIE>());
    out.push_back(std::make_shared<DigiviewIE>());
    out.push_back(std::make_shared<DaumUserIE>());
    out.push_back(std::make_shared<DaumPlaylistIE>());
    out.push_back(std::make_shared<DaumClipIE>());
    out.push_back(std::make_shared<DaumIE>());
    out.push_back(std::make_shared<DrTuberIE>());
    out.push_back(std::make_shared<DropboxIE>());
    out.push_back(std::make_shared<DumpertIE>());
    out.push_back(std::make_shared<DRTVIE>());
    out.push_back(std::make_shared<DRTVLiveIE>());
    out.push_back(std::make_shared<DRTVSeasonIE>());
    out.push_back(std::make_shared<DRTVSeriesIE>());
    out.push_back(std::make_shared<DLFIE>());
    out.push_back(std::make_shared<DLFCorpusIE>());
    out.push_back(std::make_shared<DisneyIE>());
}

}  // namespace ytdlp
