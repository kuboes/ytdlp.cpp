#include "extractors_group8.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <ctime>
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
std::string html_rx_fatal(ExtractContext& ctx, const std::vector<std::string>& pats,
                          const std::string& text, const std::string& name) {
    SearchOpts o;
    o.warn = ctx.warn;
    auto v = html_search_regex(pats, text, name, o);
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

// Python {**a, **b}: b's keys win.
Value merge_override(const Value& a, const Value& b) {
    Value out = a.deep_copy();
    if (!b.is_object()) return out;
    if (!out.is_object()) out = Value::object({});
    for (const auto& [k, v] : b.as_object()) out.set(k, v);
    return out;
}

// ---- class macro (same shape as extractors_group1.cpp) ----

#define IE_CLASS(name, key, valid)                                    \
    class name : public InfoExtractor {                              \
    public:                                                          \
        std::string ie_key() const override { return key; }         \
        std::string valid_url() const override { return valid; }    \
        Value real_extract(const std::string& url, ExtractContext& ctx) override {

#define IE_END } };

// Directory part of a URL (Python: base_url / urljoin(xspf_url, '.')).
std::string dir_url(const std::string& url) {
    size_t q = url.find_first_of("?#");
    std::string u = (q == std::string::npos) ? url : url.substr(0, q);
    size_t slash = u.rfind('/');
    if (slash == std::string::npos) return u;
    return u.substr(0, slash + 1);
}

// ---- dhm.py (_WORKING=False) ----
// _extract_xspf_playlist is not ported, so the XSPF parse is local here
// (download_xml_doc + xml_mini, namespace-expanded tags).
IE_CLASS(DHMIE, "DHM",
         R"RE(https?://(?:www\.)?dhm\.de/filmarchiv/(?:[^/]+/)+(?P<id>[^/]+))RE")
    std::string playlist_id = *match_id(url);
    auto webpage = ctx.webpage(url, playlist_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::string playlist_url =
        rx_fatal(ctx, {R"RE(file\s*:\s*'([^']+)')RE"}, *webpage, "playlist url");
    auto xspf_doc = download_xml_doc(ctx.fetch, playlist_url, playlist_id);
    if (!xspf_doc) throw ExtractorError("Unable to download xspf manifest");
    const XmlNode& root = xspf_doc->first;
    std::string xspf_base = dir_url(xspf_doc->second);
    std::vector<Value> entries;
    const std::string kNs = "{http://xspf.org/ns/0/}";
    for (const XmlNode* track : root.findall_path("./" + kNs + "trackList/" + kNs + "track")) {
        auto title = track->xpath_text({"./" + kNs + "title"});
        auto description = track->xpath_text({"./" + kNs + "annotation"});
        auto thumbnail = track->xpath_text({"./" + kNs + "image"});
        std::optional<double> duration;
        if (auto d = track->xpath_text({"./" + kNs + "duration"}))
            duration = float_or_none(Value(*d), 1000);
        std::vector<Value> formats;
        for (const XmlNode* loc : track->findall_path("./" + kNs + "location")) {
            auto fu = urljoin(xspf_base, trim(loc->text));
            if (!fu) continue;
            formats.push_back(Value::object({
                {"url", Value(*fu)},
                {"manifest_url", Value(playlist_url)},
                {"format_id", Value()},
                {"width", Value()},
                {"height", Value()},
            }));
        }
        entries.push_back(Value::object({
            {"id", Value(playlist_id)},
            {"title", str_or_null(title ? std::optional<std::string>(*title) : std::optional<std::string>(playlist_id))},
            {"description", str_or_null(description)},
            {"thumbnail", str_or_null(thumbnail)},
            {"duration", num_or_null(duration)},
            {"formats", Value(formats)},
        }));
    }
    if (entries.empty()) throw ExtractorError("No entries in xspf playlist");
    std::string title = rx_fatal(
        ctx, {R"RE(dc:title="([^"]+)")RE", R"RE(<title> &raquo;([^<]+)</title>)RE"}, *webpage, "title");
    auto description = html_rx_opt(
        ctx, {R"RE(<p><strong>Description:</strong>(.+?)</p>)RE"}, *webpage, "description");
    std::optional<double> duration;
    if (auto ds = rx_opt(ctx, {R"RE(<em>Length\s*</em>\s*:\s*</strong>([^<]+))RE"}, *webpage, "duration"))
        duration = parse_duration(*ds);
    entries[0].set("title", Value(trim(title)));
    entries[0].set("description", str_or_null(description));
    entries[0].set("duration", num_or_null(duration));
    return playlist_result(Value(entries), playlist_id);
IE_END

// ---- muenchentv.py (_WORKING=False) ----
IE_CLASS(MuenchenTVIE, "MuenchenTV",
         R"RE(https?://(?:www\.)?muenchen\.tv/livestream)RE")
    std::string display_id = "live";
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::string title = og_title(ctx, *webpage).value_or("");
    std::string data_js = rx_fatal(
        ctx, {R"RE((?s)\nplaylist:\s*(\[.*?}\]),)RE"}, *webpage, "playlist configuration");
    auto data = parse_json_ie(data_js, display_id,
                              [](const std::string& s) { return js_to_json(s); });
    if (!data || !data->is_array() || data->as_array().empty())
        throw ExtractorError("Unable to extract playlist data");
    const Value& first = data->as_array()[0];
    std::string video_id = jstr(first, "mediaid").value_or("");
    std::vector<Value> formats;
    if (const Value* sources = first.find("sources")) {
        int format_num = 0;
        for (const Value& s : sources->as_array()) {
            std::string file = jstr(s, "file").value_or("");
            auto ext = determine_ext(file);
            std::string label = jstr(s, "label").value_or("_" + std::to_string(format_num));
            std::string format_id = ext ? (*ext + "-" + label) : label;
            formats.push_back(Value::object({
                {"url", Value(file)},
                {"tbr", ll_or_null(jint_opt(s.find("label")))},
                {"ext", Value("mp4")},
                {"format_id", Value(format_id)},
                {"preference", Value(file.find(".smil") != std::string::npos ? -100.0 : 0.0)},
            }));
            ++format_num;
        }
    }
    return Value::object({
        {"id", Value(video_id)},
        {"display_id", Value(display_id)},
        {"title", Value(title)},
        {"formats", Value(formats)},
        {"is_live", Value(true)},
        {"thumbnail", str_or_null(jstr(first, "image"))},
    });
IE_END

// ---- lci.py ----
IE_CLASS(LCIIE, "LCI",
         R"RE(https?://(?:www\.)?(?:lci|tf1info)\.fr/(?:[^/?#]+/)+[\w-]+-(?P<id>\d+)\.html)RE")
    std::string video_id = *match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value next_data = search_nextjs_data(*webpage, video_id);
    // Python: traverse (props, pageProps, page, tms, videos, {dict.keys},
    // ..., {int_or_none}, any) — the first int-convertible video key.
    std::optional<std::string> wat_id;
    {
        Value v = traverse_obj(next_data, TravPath{TravKey::str_key("props"),
            TravKey::str_key("pageProps"), TravKey::str_key("page"), TravKey::str_key("tms"),
            TravKey::str_key("videos")});
        if (v.is_object()) {
            for (const auto& [k, val] : v.as_object()) {
                (void)val;
                if (int_or_none(Value(k))) { wat_id = k; break; }
            }
        }
    }
    if (!wat_id) throw ExtractorError("Could not find wat_id");
    return url_result("wat:" + *wat_id, "Wat", *wat_id);
IE_END

// ---- drtalks.py ----
IE_CLASS(DrTalksIE, "DrTalks",
         R"RE(https?://(?:www\.)?drtalks\.com/videos/(?P<id>[\w-]+))RE")
    std::string video_id = *match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value next_data = search_nextjs_data(*webpage, video_id);
    Value video = traverse_obj(next_data, TravPath{TravKey::str_key("props"),
        TravKey::str_key("pageProps"), TravKey::str_key("data"), TravKey::str_key("video")});
    std::string bc_url;
    {
        const Value* videos = video.find("videos");
        const Value* link = videos ? videos->find("brightcoveVideoLink") : nullptr;
        if (link && link->is_string()) bc_url = link->as_string();
    }
    Value extra = traverse_obj(video, TravPath{TravKey::dict_key({
        {Value("title"), {TravKey::str_key("title"), TravKey::types({"str"})}},
        {Value("description"), {TravKey::str_key("videos"), TravKey::str_key("summury"),
                                TravKey::types({"str"})}},
        {Value("thumbnail"), {TravKey::str_key("featuredImage"), TravKey::str_key("node"),
                              TravKey::str_key("sourceUrl"),
                              TravKey::transform([](const Value& v) -> std::optional<Value> {
                                  if (v.is_string()) {
                                      if (auto u = url_or_none(v.as_string())) return Value(*u);
                                  }
                                  return std::nullopt;
                              })}},
    })});
    return url_result(bc_url, "BrightcoveNew", video_id, std::nullopt, true, extra);
IE_END

// ---- lcp.py (_WORKING=False) ----
IE_CLASS(LcpPlayIE, "LcpPlay",
         R"RE(https?://play\.lcp\.fr/embed/(?P<id>[^/]+)/(?P<account_id>[^/]+)/[^/]+/[^/]+)RE")
    // Python: LcpPlayIE defines no _real_extract (InfoExtractor raises
    // NotImplementedError).
    throw ExtractorError("LcpPlayIE has no _real_extract in Python");
IE_END

IE_CLASS(LcpIE, "Lcp",
         R"RE(https?://(?:www\.)?lcp\.fr/(?:[^/]+/)*(?P<id>[^/]+))RE")
    std::string display_id = *match_id(url);
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    auto play_url = ctx.search_group(
        {R"RE(<iframe[^>]+src=(["\'])(https?://play\.lcp\.fr/embed/[^"\']+)\1)RE"},
         *webpage, "play iframe", "2", nonfatal_opts(ctx));
    if (!play_url) return url_result(url, "Generic");
    std::string title = og_title(ctx, *webpage).value_or("");
    if (title.empty()) title = meta_opt(ctx, "twitter:title", *webpage).value_or("");
    std::string description = meta_opt(ctx, "description", *webpage).value_or("");
    if (description.empty()) description = meta_opt(ctx, "twitter:description", *webpage).value_or("");
    Value out = Value::object({
        {"_type", Value("url_transparent")},
        {"ie_key", Value("LcpPlay")},
        {"url", Value(*play_url)},
        {"display_id", Value(display_id)},
        {"title", Value(title)},
        {"description", Value(description)},
    });
    return out;
IE_END

// ---- telemundo.py (_WORKING=False) ----
IE_CLASS(TelemundoIE, "Telemundo",
         R"RE(https?://(?:www\.)?telemundo\.com/.+?video/[^/]+(?P<id>tmvo\d{7}))RE")
    std::string video_id = *match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value metadata = search_nextjs_data(*webpage, video_id);
    // props.initialState.video.associatedPlaylists[0].videos[0]
    Value vid = traverse_obj(metadata, TravPath{TravKey::str_key("props"),
        TravKey::str_key("initialState"), TravKey::str_key("video"),
        TravKey::str_key("associatedPlaylists"), TravKey::int_key(0),
        TravKey::str_key("videos"), TravKey::int_key(0)});
    const Value* assets = vid.find("videoAssets");
    std::string redirect_url;
    if (assets && assets->is_array() && !assets->as_array().empty())
        redirect_url = jstr(assets->as_array()[0], "publicUrl").value_or("");
    if (redirect_url.empty()) throw ExtractorError("Unable to extract video URL");
    // Python: _request_webpage(HEADRequest(redirect_url + ...)).url — the
    // final URL after redirects. The C++ fetcher has no HEAD method, so a
    // plain request is used and its final_url taken (as in group7).
    auto resp = request_webpage(ctx.fetch,
        redirect_url + "?format=redirect&manifest=m3u&format=redirect&Tracking=true&Embedded=true&formats=MPEG4",
        video_id);
    std::string m3u8_url = resp ? resp->final_url : redirect_url;
    M3u8Opts mo;
    mo.ext = "mp4";
    auto formats = ctx.m3u8_formats(m3u8_url, video_id, mo);
    std::optional<long long> date;
    if (auto dp = jstr(vid, "datePublished")) {
        size_t sp = dp->find(' ');
        std::string rest = (sp == std::string::npos) ? *dp : dp->substr(sp + 1);
        date = unified_timestamp(rest);
    }
    auto uploader_id = ctx.search_group(
        {R"RE(https?://(?:[^/]+/){3}video/(?P<id>[^/]+))RE"},
         m3u8_url, "Akamai account", "id", nonfatal_opts(ctx));
    return Value::object({
        {"url", Value(url)},
        {"id", Value(video_id)},
        {"title", str_or_null(rx_opt(ctx, {R"RE(<h1[^>]+>([^<]+))RE"}, *webpage, "title"))},
        {"formats", Value(formats)},
        {"timestamp", ll_or_null(date)},
        {"uploader", Value("Telemundo")},
        {"uploader_id", str_or_null(uploader_id)},
    });
IE_END

// ---- freesound.py ----
IE_CLASS(FreesoundIE, "Freesound",
         R"RE(https?://(?:www\.)?freesound\.org/people/[^/]+/sounds/(?P<id>[^/]+))RE")
    std::string audio_id = *match_id(url);
    auto webpage = ctx.webpage(url, audio_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::string audio_url = og_prop(ctx, "audio", *webpage).value_or("");
    std::string title = og_prop(ctx, "audio:title", *webpage).value_or("");
    auto description = html_rx_opt(
        ctx, {R"RE((?s)id=["\']sound_description["\'][^>]*>(.+?)</div>)RE"}, *webpage, "description");
    std::optional<double> duration;
    if (auto d = get_element_by_class("duration", *webpage))
        duration = float_or_none(Value(*d), 1000);
    std::optional<std::string> upload_date;
    if (auto d = get_element_by_id("sound_date", *webpage)) upload_date = unified_strdate(*d);
    std::string uploader = og_prop(ctx, "audio:artist", *webpage).value_or("");
    std::optional<std::string> channels = html_rx_opt(
        ctx, {R"RE(Channels</dt><dd>(.+?)</dd>)RE"}, *webpage, "channels info");
    std::vector<std::string> tags;
    if (auto tags_html = get_element_by_class("tags", *webpage)) {
        for (const auto& row : findall_regex(R"RE(<a[^>]+>([^<]+))RE", *tags_html))
            if (row.size() > 1) tags.push_back(row[1]);
    }
    // Python: re.sub(r'^https?://freesound\.org(https?://)', r'\1', audio_url)
    {
        std::regex re(R"(^https?://freesound\.org(https?://))");
        audio_url = std::regex_replace(audio_url, re, "$1");
    }
    std::vector<std::string> audio_urls = {audio_url};
    const std::string kLq = "-lq.mp3";
    if (audio_url.find(kLq) != std::string::npos) {
        std::string hq = audio_url;
        size_t p = hq.find(kLq);
        hq.replace(p, kLq.size(), "-hq.mp3");
        audio_urls.push_back(hq);
    }
    std::vector<Value> formats;
    for (size_t i = 0; i < audio_urls.size(); ++i) {
        formats.push_back(Value::object({
            {"url", Value(audio_urls[i])},
            {"format_note", str_or_null(channels)},
            {"quality", Value(static_cast<double>(i))},
        }));
    }
    std::vector<Value> tag_vals;
    for (const auto& t : tags) tag_vals.push_back(Value(t));
    return Value::object({
        {"id", Value(audio_id)},
        {"title", Value(title)},
        {"description", str_or_null(description)},
        {"duration", num_or_null(duration)},
        {"uploader", Value(uploader)},
        {"upload_date", str_or_null(upload_date)},
        {"tags", Value(tag_vals)},
        {"formats", Value(formats)},
    });
IE_END

// ---- hypergryph.py ----
IE_CLASS(MonsterSirenHypergryphMusicIE, "monstersiren",
         R"RE(https?://monster-siren\.hypergryph\.com/music/(?P<id>\d+))RE")
    std::string audio_id = *match_id(url);
    auto song = ctx.json("https://monster-siren.hypergryph.com/api/song/" + audio_id, audio_id);
    if (!song) throw ExtractorError("Unable to download song JSON");
    if (auto code = jint_opt(song->find("code")); code && *code != 0) {
        std::string msg;
        Value m = traverse_obj(*song, TravPath{TravKey::str_key("msg"), TravKey::types({"str"})});
        if (m.is_string()) msg = m.as_string();
        throw ExtractorError(msg.empty() ? "API returned an error response" : msg);
    }
    std::optional<Value> album;
    if (auto album_id = traverse_obj(*song, TravPath{TravKey::str_key("data"),
            TravKey::str_key("albumCid"), TravKey::types({"str"})});
        album_id.is_string()) {
        album = ctx.json("https://monster-siren.hypergryph.com/api/album/" + album_id.as_string() +
                             "/detail",
                         album_id.as_string(), false);
    }
    Value song_data = traverse_obj(*song, TravPath{TravKey::dict_key({
        {Value("title"), {TravKey::str_key("data"), TravKey::str_key("name"), TravKey::types({"str"})}},
        {Value("artists"), {TravKey::str_key("data"), TravKey::str_key("artists"),
                            TravKey::ellipsis(), TravKey::types({"str"})}},
        {Value("url"), {TravKey::str_key("data"), TravKey::str_key("sourceUrl"),
                        TravKey::transform([](const Value& v) -> std::optional<Value> {
                            if (v.is_string()) {
                                if (auto u = url_or_none(v.as_string())) return Value(*u);
                            }
                            return std::nullopt;
                        })}},
    })});
    // subtitles: ({'url': 'lyricUrl'}, all, {subs_list_to_dict(lang='en')})
    Value subtitles = Value::object({});
    {
        const Value* data = song->find("data");
        const Value* lyric = data ? data->find("lyricUrl") : nullptr;
        if (lyric && lyric->is_string()) {
            subtitles = subs_list_to_dict(
                Value::array({Value::object({{"url", Value(lyric->as_string())}})}),
                std::optional<std::string>("en"), std::nullopt);
        }
    }
    song_data.set("subtitles", subtitles);
    song_data.set("vcodec", Value("none"));
    Value album_data = Value::object({});
    if (album) {
        album_data = traverse_obj(*album, TravPath{TravKey::dict_key({
            {Value("album"), {TravKey::str_key("data"), TravKey::str_key("name"), TravKey::types({"str"})}},
            {Value("description"), {TravKey::str_key("data"), TravKey::str_key("intro"),
                                    TravKey::transform([](const Value& v) -> std::optional<Value> {
                                        if (v.is_string()) {
                                            if (auto c = clean_html(v.as_string())) return Value(*c);
                                        }
                                        return std::nullopt;
                                    })}},
            {Value("thumbnail"), {TravKey::str_key("data"), TravKey::str_key("coverUrl"),
                                  TravKey::transform([](const Value& v) -> std::optional<Value> {
                                      if (v.is_string()) {
                                          if (auto u = url_or_none(v.as_string())) return Value(*u);
                                      }
                                      return std::nullopt;
                                  })}},
        })});
    }
    Value out = Value::object({{"id", Value(audio_id)}});
    out = merge_override(out, song_data);
    out = merge_override(out, album_data);
    return out;
IE_END

// ---- sunporno.py ----
IE_CLASS(SunPornoIE, "SunPorno",
         R"RE(https?://(?:(?:www\.)?sunporno\.com/videos|embeds\.sunporno\.com/embed)/(?P<id>\d+))RE")
    std::string video_id = *match_id(url);
    auto webpage = ctx.webpage("http://www.sunporno.com/videos/" + video_id, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::string title = html_extract_title(*webpage).value_or("");
    std::string description = meta_opt(ctx, "description", *webpage).value_or("");
    std::string thumbnail = html_rx_opt(ctx, {R"RE(poster="([^"]+)")RE"}, *webpage, "thumbnail").value_or("");
    std::optional<double> duration;
    if (auto ds = rx_opt(ctx, {R"RE(itemprop="duration"[^>]*>\s*(\d+:\d+)\s*<)RE",
                               R"RE(>Duration:\s*<span[^>]+>\s*(\d+:\d+)\s*<)RE"}, *webpage, "duration"))
        duration = parse_duration(*ds);
    std::optional<long long> view_count;
    if (auto v = html_rx_opt(ctx, {R"RE(class="views">(?:<noscript>)?\s*(\d+)\s*<)RE"}, *webpage, "view count"))
        view_count = int_or_none(Value(*v));
    std::optional<long long> comment_count;
    if (auto v = html_rx_opt(ctx, {R"RE((\d+)</b> Comments?)RE"}, *webpage, "comment count"))
        comment_count = int_or_none(Value(*v));
    std::vector<Value> formats;
    for (const auto& row : findall_regex(R"RE(<(?:source|video) src="([^"]+)")RE", *webpage)) {
        if (row.size() < 2) continue;
        std::string video_url = row[1];
        std::string video_ext = determine_ext(video_url).value_or("");
        formats.push_back(Value::object({
            {"url", Value(video_url)},
            {"format_id", Value(video_ext)},
            {"quality", Value(static_cast<double>(qualities_quality({"mp4", "flv"}, video_ext)))},
        }));
    }
    return Value::object({
        {"id", Value(video_id)},
        {"title", Value(title)},
        {"description", Value(description)},
        {"thumbnail", Value(thumbnail)},
        {"duration", num_or_null(duration)},
        {"view_count", ll_or_null(view_count)},
        {"comment_count", ll_or_null(comment_count)},
        {"formats", Value(formats)},
        {"age_limit", Value(18.0)},
    });
IE_END

std::optional<long long> podomatic_duration(const Value& data) {
    auto l = jint_opt(data.find("length"));
    if (!l) return std::nullopt;
    return *l / 1000;
}

// ---- podomatic.py (_WORKING=False) ----
// Python's _VALID_URL uses (?x); std::regex has no (?x), so the pattern
// is written out on one line.
IE_CLASS(PodomaticIE, "podomatic",
         R"RE((?P<proto>https?)://(?:(?P<channel>[^.]+)\.podomatic\.com/entry|(?:www\.)?podomatic\.com/podcasts/(?P<channel_2>[^/]+)/episodes)/(?P<id>[^/?#&]+))RE")
    // match_id only gives the id group; the channel/proto groups come from
    // a full match via match_valid_url groups.
    auto mv = match_valid_url(url);
    auto& groups = mv.first;
    std::string video_id = groups.count("id") ? groups["id"] : *match_id(url);
    std::string channel = groups.count("channel") && !groups["channel"].empty()
        ? groups["channel"] : groups["channel_2"];
    std::string proto = groups.count("proto") ? groups["proto"] : "http";
    std::string json_url = proto + "://" + channel + ".podomatic.com/entry/embed_params/" +
        video_id + "?permalink=true&rtmp=0";
    auto data_page = ctx.webpage(json_url, video_id);
    if (!data_page) throw ExtractorError("Unable to download video info");
    auto data = parse_json_ie(*data_page, video_id);
    if (!data) throw ExtractorError("Unable to parse video info");
    std::string video_url = jstr(*data, "downloadLink").value_or("");
    if (video_url.empty()) {
        std::string streamer = jstr(*data, "streamer").value_or("");
        // Python: streamer.replace('rtmp', 'http')
        size_t p = streamer.find("rtmp");
        if (p != std::string::npos) streamer.replace(p, 4, "http");
        video_url = streamer + "/" + jstr(*data, "mediaLocation").value_or("");
    }
    return Value::object({
        {"id", Value(video_id)},
        {"url", Value(video_url)},
        {"title", str_or_null(jstr(*data, "title"))},
        {"uploader", str_or_null(jstr(*data, "podcast"))},
        {"uploader_id", Value(channel)},
        {"thumbnail", str_or_null(jstr(*data, "imageLocation"))},
        {"duration", ll_or_null(podomatic_duration(*data))},
    });
IE_END

// ---- hellporno.py ----
IE_CLASS(HellPornoIE, "HellPorno",
         R"RE(https?://(?:www\.)?hellporno\.(?:com/videos|net/v)/(?P<id>[^/]+))RE")
    std::string display_id = *match_id(url);
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::string title = remove_end(html_extract_title(*webpage).value_or(""), " - Hell Porno");
    auto entries = ctx.html5_entries(url, *webpage, display_id);
    if (entries.empty()) throw ExtractorError("Unable to extract video info");
    Value info = entries[0];
    std::string video_id = rx_opt(ctx, {R"RE(chs_object\s*=\s*["\'](\d+))RE",
                                        R"RE(params\[["\']video_id["\']\]\s*=\s*(\d+))RE"},
                                  *webpage, "video id").value_or(display_id);
    std::optional<std::string> description = rx_opt(
        ctx, {R"RE(class=["\']desc_video_view_v2[^>]+>([^<]+))RE"}, *webpage, "description");
    std::vector<std::string> categories;
    {
        std::string kw = meta_opt(ctx, "keywords", *webpage).value_or("");
        size_t start = 0;
        while (start <= kw.size()) {
            size_t comma = kw.find(',', start);
            std::string part = trim(kw.substr(start, comma == std::string::npos ? std::string::npos : comma - start));
            if (!part.empty()) categories.push_back(part);
            if (comma == std::string::npos) break;
            start = comma + 1;
        }
    }
    std::optional<long long> duration;
    if (auto d = og_prop(ctx, "video:duration", *webpage)) duration = int_or_none(Value(*d));
    std::optional<long long> timestamp;
    if (auto d = og_prop(ctx, "video:release_date", *webpage)) timestamp = unified_timestamp(*d);
    std::optional<long long> view_count;
    if (auto v = rx_opt(ctx, {R"RE(>Views\s+(\d+))RE"}, *webpage, "view count"))
        view_count = int_or_none(Value(*v));
    std::vector<Value> cat_vals;
    for (const auto& c : categories) cat_vals.push_back(Value(c));
    Value extra = Value::object({
        {"id", Value(video_id)},
        {"display_id", Value(display_id)},
        {"title", Value(title)},
        {"description", str_or_null(description)},
        {"categories", Value(cat_vals)},
        {"duration", ll_or_null(duration)},
        {"timestamp", ll_or_null(timestamp)},
        {"view_count", ll_or_null(view_count)},
        {"age_limit", Value(18.0)},
    });
    return merge_dicts({info, extra});
IE_END

// ---- xxxymovies.py ----
IE_CLASS(XXXYMoviesIE, "XXXYMovies",
         R"RE(https?://(?:www\.)?xxxymovies\.com/videos/(?P<id>\d+)/(?P<display_id>[^/]+))RE")
    auto mv = match_valid_url(url);
    std::string video_id = mv.first["id"];
    std::string display_id = mv.first["display_id"];
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::string video_url = rx_fatal(ctx, {R"RE(video_url\s*:\s*'([^']+)')RE"}, *webpage, "video URL");
    std::string title = html_rx_fatal(
        ctx, {R"RE(<div[^>]+\bclass="block_header"[^>]*>\s*<h1>([^<]+)<)RE",
              R"RE(<title>(.*?)\s*-\s*(?:XXXYMovies\.com|XXX\s+Movies)</title>)RE"}, *webpage, "title");
    std::optional<std::string> thumbnail = rx_opt(
        ctx, {R"RE(preview_url\s*:\s*'([^']+)')RE"}, *webpage, "thumbnail");
    // Python: .split(',') without stripping (leading spaces kept).
    std::vector<std::string> categories;
    {
        std::string kw = meta_opt(ctx, "keywords", *webpage).value_or("");
        size_t start = 0;
        while (start <= kw.size()) {
            size_t comma = kw.find(',', start);
            categories.push_back(kw.substr(start, comma == std::string::npos ? std::string::npos : comma - start));
            if (comma == std::string::npos) break;
            start = comma + 1;
        }
    }
    std::optional<double> duration;
    if (auto ds = rx_opt(ctx, {R"RE(<span>Duration:</span>\s*(\d+:\d+))RE"}, *webpage, "duration"))
        duration = parse_duration(*ds);
    std::optional<long long> view_count, like_count, dislike_count;
    if (auto v = html_rx_opt(ctx, {R"RE(<div class="video_views">\s*(\d+))RE"}, *webpage, "view count"))
        view_count = int_or_none(Value(*v));
    if (auto v = rx_opt(ctx, {R"RE(>\s*Likes? <b>\((\d+)\))RE"}, *webpage, "like count"))
        like_count = int_or_none(Value(*v));
    if (auto v = rx_opt(ctx, {R"RE(>\s*Dislike <b>\((\d+)\)</b>)RE"}, *webpage, "dislike count"))
        dislike_count = int_or_none(Value(*v));
    std::optional<int> age_limit = rta_search(*webpage);
    std::vector<Value> cat_vals;
    for (const auto& c : categories) cat_vals.push_back(Value(c));
    return Value::object({
        {"id", Value(video_id)},
        {"display_id", Value(display_id)},
        {"url", Value(video_url)},
        {"title", Value(title)},
        {"thumbnail", str_or_null(thumbnail)},
        {"categories", Value(cat_vals)},
        {"duration", num_or_null(duration)},
        {"view_count", ll_or_null(view_count)},
        {"like_count", ll_or_null(like_count)},
        {"dislike_count", ll_or_null(dislike_count)},
        {"age_limit", age_limit ? Value(static_cast<double>(*age_limit)) : Value()},
    });
IE_END

// ---- massengeschmacktv.py ----
IE_CLASS(MassengeschmackTVIE, "massengeschmack.tv",
         R"RE(https?://(?:www\.)?massengeschmack\.tv/play/(?P<id>[^?&#]+))RE")
    std::string episode = *match_id(url);
    auto webpage = ctx.webpage(url, episode);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::string media_s = rx_fatal(ctx, {R"RE((?s)MEDIA\s*=\s*(\[.+?\]);)RE"}, *webpage, "media");
    auto sources = parse_json_ie(media_s, episode,
                                 [](const std::string& s) { return js_to_json(s); });
    std::vector<Value> formats;
    if (sources && sources->is_array()) {
        for (const Value& source : sources->as_array()) {
            std::string furl = jstr(source, "src").value_or("");
            if (furl.empty()) continue;
            furl = proto_relative_url(furl);
            std::string ext = determine_ext(furl).value_or("");
            if (ext.empty()) ext = mimetype2ext(jstr(source, "type")).value_or("");
            if (ext == "m3u8") {
                M3u8Opts o;
                o.ext = "mp4";
                o.m3u8_id = "hls";
                o.fatal = false;
                auto fmts = ctx.m3u8_formats(furl, episode, o);
                formats.insert(formats.end(), fmts.begin(), fmts.end());
            } else {
                formats.push_back(Value::object({
                    {"url", Value(furl)},
                    {"format_id", Value(determine_ext(furl).value_or(""))},
                }));
            }
        }
    }
    // Python's (?x) findall, one line here (std::regex has no (?x)).
    for (const auto& row : findall_regex(
             R"RE(<a[^>]+?href="((?:https:)?//[^"]+)".*?<strong>(.+?)</strong>.*?<small>(?:(\d+)x(\d+))?\s+?\(([\d,]+\s*[GM]iB)\)</small>)RE",
             *webpage)) {
        if (row.size() < 6) continue;
        std::string durl = row[1];
        std::string format_id = row[2];
        std::optional<long long> width = row[3].empty() ? std::nullopt : int_or_none(Value(row[3]));
        std::optional<long long> height = row[4].empty() ? std::nullopt : int_or_none(Value(row[4]));
        std::optional<long long> filesize = parse_filesize(row[5]);
        Value f = Value::object({
            {"url", Value(durl)},
            {"format_id", Value(format_id)},
            {"width", ll_or_null(width)},
            {"height", ll_or_null(height)},
            {"filesize", ll_or_null(filesize)},
            {"vcodec", format_id.rfind("Audio", 0) == 0 ? Value("none") : Value()},
        });
        formats.push_back(f);
    }
    std::optional<std::string> title = html_rx_opt(
        ctx, {R"RE(<span[^>]+\bid=["\']clip-title["\'][^>]*>([^<]+))RE"}, *webpage, "title");
    std::optional<std::string> clean_title;
    if (title) clean_title = clean_html(*title);
    return Value::object({
        {"id", Value(episode)},
        {"title", str_or_null(clean_title)},
        {"formats", Value(formats)},
        {"thumbnail", str_or_null(rx_opt(ctx, {R"RE(POSTER\s*=\s*"([^"]+))RE"}, *webpage, "thumbnail"))},
    });
IE_END

// ---- alphaporno.py ----
IE_CLASS(AlphaPornoIE, "AlphaPorno",
         R"RE(https?://(?:www\.)?alphaporno\.com/videos/(?P<id>[^/]+))RE")
    std::string display_id = *match_id(url);
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::optional<std::string> video_id = rx_opt(
        ctx, {R"RE(video_id\s*:\s*'([^']+)')RE"}, *webpage, "video id");
    std::string video_url = rx_fatal(ctx, {R"RE(video_url\s*:\s*'([^']+)')RE"}, *webpage, "video url");
    std::string ext = meta_opt(ctx, "encodingFormat", *webpage).value_or(".mp4");
    if (!ext.empty() && ext[0] == '.') ext = ext.substr(1);
    std::string title = rx_fatal(
        ctx, {R"RE(<meta content="([^"]+)" itemprop="description">)RE",
              R"RE(class="title" itemprop="name">([^<]+)<)RE"}, *webpage, "title");
    std::optional<std::string> thumbnail = meta_opt(ctx, "thumbnail", *webpage);
    std::optional<long long> timestamp;
    if (auto d = meta_opt(ctx, "uploadDate", *webpage)) timestamp = parse_iso8601(*d);
    std::optional<double> duration;
    if (auto d = meta_opt(ctx, "duration", *webpage)) duration = parse_duration(*d);
    std::optional<long long> filesize_approx;
    if (auto d = meta_opt(ctx, "contentSize", *webpage)) filesize_approx = parse_filesize(*d);
    std::optional<long long> bitrate;
    if (auto d = meta_opt(ctx, "bitrate", *webpage)) bitrate = int_or_none(Value(*d));
    std::vector<std::string> categories;
    {
        std::string kw = meta_opt(ctx, "keywords", *webpage).value_or("");
        size_t start = 0;
        while (start <= kw.size()) {
            size_t comma = kw.find(',', start);
            categories.push_back(kw.substr(start, comma == std::string::npos ? std::string::npos : comma - start));
            if (comma == std::string::npos) break;
            start = comma + 1;
        }
    }
    std::optional<int> age_limit = rta_search(*webpage);
    std::vector<Value> cat_vals;
    for (const auto& c : categories) cat_vals.push_back(Value(c));
    return Value::object({
        {"id", str_or_null(video_id)},
        {"display_id", Value(display_id)},
        {"url", Value(video_url)},
        {"ext", Value(ext)},
        {"title", Value(title)},
        {"thumbnail", str_or_null(thumbnail)},
        {"timestamp", ll_or_null(timestamp)},
        {"duration", num_or_null(duration)},
        {"filesize_approx", ll_or_null(filesize_approx)},
        {"tbr", ll_or_null(bitrate)},
        {"categories", Value(cat_vals)},
        {"age_limit", age_limit ? Value(static_cast<double>(*age_limit)) : Value()},
    });
IE_END

// ---- radiojavan.py (_WORKING=False) ----
IE_CLASS(RadioJavanIE, "RadioJavan",
         R"RE(https?://(?:www\.)?radiojavan\.com/videos/video/(?P<id>[^/]+)/?)RE")
    std::string video_id = *match_id(url);
    auto postdata = urlencode_postdata({{"id", {video_id}}});
    std::string postdata_str(postdata.begin(), postdata.end());
    auto host_json = download_json(ctx.fetch, "https://www.radiojavan.com/videos/video_host",
                                   video_id, std::nullopt, true, postdata_str,
                                   {{"Content-Type", "application/x-www-form-urlencoded"},
                                    {"Referer", url}});
    std::string download_host = "https://host1.rjmusicmedia.com";
    if (host_json) download_host = jstr(*host_json, "host").value_or(download_host);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::vector<Value> formats;
    // Python uses a backreference pattern; the equivalent without one.
    for (const auto& row : findall_regex(
             R"RE(RJ\.video(\d+[pPkK])\s*=\s*["\']([^"\']+)["\'])RE", *webpage)) {
        if (row.size() < 3) continue;
        std::string format_id = row[1];
        std::string video_path = row[2];
        Value f = Value::object({});
        for (const auto& [k, v] : parse_resolution(format_id))
            f.set(k, Value(static_cast<double>(v)));
        f.set("url", Value(urljoin(download_host, video_path).value_or(video_path)));
        f.set("format_id", Value(format_id));
        formats.push_back(f);
    }
    std::optional<std::string> upload_date;
    if (auto d = rx_opt(ctx, {R"RE(class="date_added">Date added: ([^<]+)<)RE"}, *webpage, "upload date"))
        upload_date = unified_strdate(*d);
    std::optional<long long> view_count, like_count, dislike_count;
    if (auto v = rx_opt(ctx, {R"RE(class="views">Plays: ([\d,]+))RE"}, *webpage, "view count"))
        view_count = str_to_int(*v);
    if (auto v = rx_opt(ctx, {R"RE(class="rating">([\d,]+) likes)RE"}, *webpage, "like count"))
        like_count = str_to_int(*v);
    if (auto v = rx_opt(ctx, {R"RE(class="rating">([\d,]+) dislikes)RE"}, *webpage, "dislike count"))
        dislike_count = str_to_int(*v);
    return Value::object({
        {"id", Value(video_id)},
        {"title", str_or_null(og_title(ctx, *webpage))},
        {"thumbnail", str_or_null(og_thumb(ctx, *webpage))},
        {"upload_date", str_or_null(upload_date)},
        {"view_count", ll_or_null(view_count)},
        {"like_count", ll_or_null(like_count)},
        {"dislike_count", ll_or_null(dislike_count)},
        {"formats", Value(formats)},
    });
IE_END


// ---- owncloud.py ----
IE_CLASS(OwnCloudIE, "OwnCloud",
         R"RE(https?://(?:(?:[^.]+\.)?sciebo\.de|cloud\.uni-koblenz-landau\.de)/s/(?P<id>[\w.-]+))RE")
    std::string video_id = *match_id(url);
    // Python: _download_webpage_handle (webpage + final URL). The fetcher
    // has no HEAD method; request_webpage gives the final URL the same way.
    auto resp = request_webpage(ctx.fetch, url, video_id);
    if (!resp) throw ExtractorError("Unable to download webpage");
    std::string webpage = resp->content;
    std::string final_url = resp->final_url;
    if (webpage.find("for=\"password\"") != std::string::npos) {
        // _verify_video_password: needs the videopassword param.
        std::optional<std::string> password;
        if (ctx.params.is_object()) {
            const Value* pw = ctx.params.find("videopassword");
            if (pw && pw->is_string()) password = pw->as_string();
        }
        if (!password) {
            throw ExtractorError(
                "This video is protected by a password, use the --video-password option");
        }
        Value inputs = hidden_inputs(webpage);
        std::string token = jstr(inputs, "requesttoken").value_or("");
        auto postdata = urlencode_postdata({{"requesttoken", {token}}, {"password", {*password}}});
        std::string postdata_str(postdata.begin(), postdata.end());
        auto validated = download_webpage(ctx.fetch, final_url, video_id,
                                          std::optional<std::string>("Wrong password?"), true,
                                          postdata_str);
        if (!validated) throw ExtractorError("Unable to validate password");
        webpage = *validated;
        if (webpage.find("for=\"password\"") != std::string::npos) {
            std::string warning = rx_opt(ctx, {R"RE(<div[^>]+class="warning">([^<]*)</div>)RE"},
                                         webpage, "warning").value_or("The password is wrong");
            throw ExtractorError("Opening the video failed, OwnCloud said: '" + warning + "'");
        }
    }
    Value inputs = hidden_inputs(webpage);
    std::optional<std::string> title = jstr(inputs, "filename");
    std::optional<std::string> dl = jstr(inputs, "downloadURL");
    std::string out_url;
    if (dl) {
        if (auto u = url_or_none(*dl)) out_url = *u;
    }
    if (out_url.empty()) {
        // Python: parsed_url._replace(path=urljoin(path, 'download')).geturl()
        out_url = urljoin(dir_url(final_url), "download").value_or(final_url);
    }
    return Value::object({
        {"id", Value(video_id)},
        {"title", str_or_null(title)},
        {"url", Value(out_url)},
        {"ext", str_or_null(title ? determine_ext(*title) : std::nullopt)},
    });
IE_END

// ---- dtube.py (_WORKING=False) ----
// Python checks each format URL with the downloader opener (HEAD-ish) and
// skips unreachable ones. The C++ port has no opener, so all formats from
// the metadata are returned (noted in the README).
IE_CLASS(DTubeIE, "DTube",
         R"RE(https?://(?:www\.)?d\.tube/(?:#!/)?v/(?P<uploader_id>[0-9a-z.-]+)/(?P<id>[0-9a-z]{8}))RE")
    auto mv = match_valid_url(url);
    std::string uploader_id = mv.first["uploader_id"];
    std::string video_id = mv.first["id"];
    std::string body = "{\"jsonrpc\": \"2.0\", \"method\": \"get_content\", \"params\": [\"" +
        uploader_id + "\", \"" + video_id + "\"]}";
    auto result_json = download_json(ctx.fetch, "https://api.steemit.com/", video_id,
                                     std::nullopt, true, body);
    if (!result_json) throw ExtractorError("Unable to download API JSON");
    const Value* result = result_json->find("result");
    if (!result) throw ExtractorError("Unable to extract result");
    std::optional<Value> metadata;
    if (auto jm = jstr(*result, "json_metadata")) metadata = parse_json_ie(*jm, video_id);
    Value video = Value::object({});
    if (metadata) {
        const Value* v = metadata->find("video");
        if (v) video = *v;
    }
    const Value* content = video.find("content");
    const Value* info = video.find("info");
    std::string title;
    if (info) title = jstr(*info, "title").value_or("");
    if (title.empty()) title = jstr(*result, "title").value_or("");
    auto canonical_url = [](const std::optional<std::string>& h) -> std::optional<std::string> {
        if (!h || h->empty()) return std::nullopt;
        return "https://video.dtube.top/ipfs/" + *h;
    };
    std::vector<Value> formats;
    for (const char* q : {"240", "480", "720", "1080", ""}) {
        std::string key = std::string("video") + q + "hash";
        auto video_url = content ? canonical_url(jstr(*content, key)) : std::nullopt;
        if (!video_url) continue;
        std::string format_id = q[0] ? (std::string(q) + "p") : "Source";
        formats.push_back(Value::object({
            {"format_id", Value(format_id)},
            {"url", Value(*video_url)},
            {"height", ll_or_null(q[0] ? int_or_none(Value(std::string(q))) : std::nullopt)},
            {"ext", Value("mp4")},
        }));
    }
    std::optional<long long> timestamp;
    if (auto c = jstr(*result, "created")) timestamp = parse_iso8601(*c);
    std::vector<Value> tags;
    if (content) {
        if (const Value* t = content->find("tags"); t && t->is_array())
            for (const Value& tv : t->as_array()) tags.push_back(tv);
        else if (metadata) {
            if (const Value* t = metadata->find("tags"); t && t->is_array())
                for (const Value& tv : t->as_array()) tags.push_back(tv);
        }
    }
    return Value::object({
        {"id", Value(video_id)},
        {"title", Value(title)},
        {"description", content ? str_or_null(jstr(*content, "description")) : Value()},
        {"thumbnail", str_or_null(canonical_url(info ? jstr(*info, "snaphash") : std::nullopt))},
        {"tags", Value(tags)},
        {"duration", info ? num_or_null(fnum_opt(info->find("duration"))) : Value()},
        {"formats", Value(formats)},
        {"timestamp", ll_or_null(timestamp)},
        {"uploader_id", Value(uploader_id)},
    });
IE_END

std::optional<std::string> veo_thumb(const Value& metadata) {
    auto t = jstr(metadata, "thumbnail");
    if (!t) return std::nullopt;
    return url_or_none(*t);
}

// ---- veo.py ----
IE_CLASS(VeoIE, "Veo",
         R"RE(https?://app\.veo\.co/matches/(?P<id>[0-9A-Za-z-_]+))RE")
    std::string video_id = *match_id(url);
    auto metadata = ctx.json("https://app.veo.co/api/app/matches/" + video_id, video_id);
    if (!metadata) throw ExtractorError("Unable to download metadata");
    auto video_data = ctx.json("https://app.veo.co/api/app/matches/" + video_id + "/videos",
                               video_id, true, std::optional<std::string>("Downloading video data"));
    std::vector<Value> formats;
    if (video_data && video_data->is_array()) {
        for (const Value& fmt : video_data->as_array()) {
            std::string mimetype = jstr(fmt, "mime_type").value_or("");
            std::optional<std::string> format_url;
            if (auto u = jstr(fmt, "url")) format_url = url_or_none(*u);
            if (!format_url || mimetype == "video/mp2t") continue;
            std::optional<long long> height = jint_opt(fmt.find("height"));
            std::optional<std::string> render_type = jstr(fmt, "render_type");
            std::optional<std::string> format_id;
            if (render_type && height)
                format_id = *render_type + "-" + std::to_string(*height) + "p";
            if (render_type && *render_type == "panorama") {
                if (!is_valid_url(ctx.fetch, *format_url, video_id, format_id.value_or("video"))) continue;
            }
            formats.push_back(Value::object({
                {"url", Value(*format_url)},
                {"format_id", str_or_null(format_id)},
                {"ext", str_or_null(mimetype2ext(mimetype))},
                {"width", ll_or_null(jint_opt(fmt.find("width")))},
                {"height", ll_or_null(height)},
                {"vbr", ll_or_null(fmt.find("bit_rate") ? int_or_none(*fmt.find("bit_rate"), 1000) : std::nullopt)},
            }));
        }
    }
    std::optional<long long> timestamp;
    if (auto c = jstr(*metadata, "created")) timestamp = unified_timestamp(*c);
    return Value::object({
        {"id", Value(video_id)},
        {"title", str_or_null(jstr(*metadata, "title"))},
        {"formats", Value(formats)},
        {"thumbnail", str_or_null(veo_thumb(*metadata))},
        {"timestamp", ll_or_null(timestamp)},
        {"view_count", ll_or_null(jint_opt(metadata->find("view_count")))},
        {"duration", ll_or_null(jint_opt(metadata->find("duration")))},
    });
IE_END

// ---- walla.py (_WORKING=False) ----
IE_CLASS(WallaIE, "Walla",
         R"RE(https?://vod\.walla\.co\.il/[^/]+/(?P<id>\d+)/(?P<display_id>.+))RE")
    auto mv = match_valid_url(url);
    std::string video_id = mv.first["id"];
    std::string display_id = mv.first["display_id"];
    auto doc = download_xml_doc(ctx.fetch,
        "http://video2.walla.co.il/?w=null/null/" + video_id + "/@@/video/flv_pl", display_id);
    if (!doc) throw ExtractorError("Unable to download XML");
    const XmlNode* item = doc->first.find_path("./items/item");
    if (!item) throw ExtractorError("Unable to extract item");
    auto title = item->xpath_text({"./title"});
    auto description = item->xpath_text({"./synopsis"});
    auto thumbnail = item->xpath_text({"./preview_pic"});
    std::optional<long long> duration;
    if (auto d = item->xpath_text({"./duration"})) duration = int_or_none(Value(*d));
    Value subtitles = Value::object({});
    static const std::map<std::string, std::string> kSubLangs = {{"עברית", "heb"}};
    for (const XmlNode* sub : item->findall_path("./subtitles/subtitle")) {
        auto lang = sub->xpath_text({"./title"});
        auto src = sub->xpath_text({"./src"});
        if (!src) continue;
        std::string key = lang ? lang.value() : "";
        auto it = kSubLangs.find(key);
        if (it != kSubLangs.end()) key = it->second;
        Value entry = Value::object({{"ext", Value("srt")}, {"url", Value(*src)}});
        Value arr = Value::array({entry});
        if (subtitles.contains(key)) {
            Value cur = *subtitles.find(key);
            cur.as_array().push_back(entry);
            subtitles.set(key, cur);
        } else {
            subtitles.set(key, arr);
        }
    }
    std::vector<Value> formats;
    for (const XmlNode* quality : item->findall_path("./qualities/quality")) {
        auto format_id = quality->xpath_text({"./title"});
        Value fmt = Value::object({
            {"url", Value("rtmp://wafla.walla.co.il/vod")},
            {"play_path", str_or_null(quality->xpath_text({"./src"}))},
            {"player_url", Value("http://isc.walla.co.il/w9/swf/video_swf/vod/WallaMediaPlayerAvod.swf")},
            {"page_url", Value(url)},
            {"ext", Value("flv")},
            {"format_id", str_or_null(format_id)},
        });
        if (format_id) {
            auto h = ctx.search_group({R"RE(^(?P<height>\d+)[Pp])RE"}, *format_id, "height",
                                      "height", nonfatal_opts(ctx));
            if (h) fmt.set("height", Value(static_cast<double>(std::stoll(*h))));
        }
        formats.push_back(fmt);
    }
    return Value::object({
        {"id", Value(video_id)},
        {"display_id", Value(display_id)},
        {"title", str_or_null(title)},
        {"description", str_or_null(description)},
        {"thumbnail", str_or_null(thumbnail)},
        {"duration", ll_or_null(duration)},
        {"formats", Value(formats)},
        {"subtitles", subtitles},
    });
IE_END

// ---- godresource.py ----
IE_CLASS(GodResourceIE, "GodResource",
         R"RE(https?://new\.godresource\.com/video/(?P<id>\w+))RE")
    std::string display_id = *match_id(url);
    auto api_data = ctx.json("https://api.godresource.com/api/Streams/" + display_id, display_id);
    if (!api_data) throw ExtractorError("Unable to download API JSON");
    std::string video_url = jstr(*api_data, "streamUrl").value_or("");
    bool is_live = false;
    if (const Value* l = api_data->find("isLive"); l && l->is_bool()) is_live = l->as_bool();
    std::vector<Value> formats;
    Value subtitles = Value::object({});
    std::string ext = determine_ext(video_url).value_or("");
    if (ext == "m3u8") {
        M3u8Opts o;
        o.live = is_live;
        auto res = ctx.m3u8_formats_and_subtitles(video_url, display_id, o);
        formats = res.first;
        subtitles = res.second;
    } else if (ext == "mp4") {
        formats.push_back(Value::object({{"url", Value(video_url)}, {"ext", Value(ext)}}));
    } else {
        throw ExtractorError("Unexpected video format " + ext);
    }
    Value extra = traverse_obj(*api_data, TravPath{TravKey::dict_key({
        {Value("title"), {TravKey::str_key("title"), TravKey::types({"str"})}},
        {Value("thumbnail"), {TravKey::str_key("thumbnail"),
                              TravKey::transform([](const Value& v) -> std::optional<Value> {
                                  if (v.is_string()) {
                                      if (auto u = url_or_none(v.as_string())) return Value(*u);
                                  }
                                  return std::nullopt;
                              })}},
        {Value("view_count"), {TravKey::str_key("views"), TravKey::transform([](const Value& v) -> std::optional<Value> {
                                  if (auto i = int_or_none(v)) return Value(static_cast<double>(*i));
                                  return std::nullopt;
                              })}},
        {Value("channel"), {TravKey::str_key("channelName"), TravKey::types({"str"})}},
        {Value("channel_id"), {TravKey::str_key("channelId"), TravKey::transform([](const Value& v) -> std::optional<Value> {
                                  if (auto s = str_or_none(v)) return Value(*s);
                                  return std::nullopt;
                              })}},
        {Value("timestamp"), {TravKey::str_key("streamDateCreated"),
                              TravKey::transform([](const Value& v) -> std::optional<Value> {
                                  if (v.is_string()) {
                                      if (auto t = unified_timestamp(v.as_string())) return Value(static_cast<double>(*t));
                                  }
                                  return std::nullopt;
                              })}},
        {Value("modified_timestamp"), {TravKey::str_key("streamDataModified"),
                                       TravKey::transform([](const Value& v) -> std::optional<Value> {
                                           if (v.is_string()) {
                                               if (auto t = unified_timestamp(v.as_string())) return Value(static_cast<double>(*t));
                                           }
                                           return std::nullopt;
                                       })}},
    })});
    Value out = Value::object({
        {"id", Value(display_id)},
        {"formats", Value(formats)},
        {"subtitles", subtitles},
        {"title", Value("")},
        {"is_live", Value(is_live)},
    });
    out = merge_override(out, extra);
    return out;
IE_END

// ---- cammodels.py ----
IE_CLASS(CamModelsIE, "CamModels",
         R"RE(https?://(?:www\.)?cammodels\.com/cam/(?P<id>[^/?#&]+))RE")
    std::string user_id = *match_id(url);
    auto manifest = ctx.json("https://manifest-server.naiadsystems.com/live/s:" + user_id + ".json",
                             user_id);
    if (!manifest) throw ExtractorError("Unable to download manifest");
    std::vector<Value> formats;
    std::vector<Value> thumbnails;
    const Value* fmts = manifest->find("formats");
    if (fmts && fmts->is_object()) {
        for (const auto& [format_id, format_dict] : fmts->as_object()) {
            if (!format_dict.is_object()) continue;
            const Value* encodings = format_dict.find("encodings");
            if (!encodings || !encodings->is_array()) continue;
            std::optional<std::string> vcodec = jstr(format_dict, "videoCodec");
            std::optional<std::string> acodec = jstr(format_dict, "audioCodec");
            for (const Value& media : encodings->as_array()) {
                if (!media.is_object()) continue;
                std::optional<std::string> media_url;
                if (auto u = jstr(media, "location")) media_url = url_or_none(*u);
                if (!media_url) continue;
                std::optional<long long> height = jint_opt(media.find("videoHeight"));
                std::string fid = format_id;
                if (height) fid += "-" + std::to_string(*height) + "p";
                Value f = Value::object({
                    {"url", Value(*media_url)},
                    {"format_id", Value(fid)},
                    {"width", ll_or_null(jint_opt(media.find("videoWidth")))},
                    {"height", ll_or_null(height)},
                    {"vbr", ll_or_null(jint_opt(media.find("videoKbps")))},
                    {"abr", ll_or_null(jint_opt(media.find("audioKbps")))},
                    {"fps", ll_or_null(jint_opt(media.find("fps")))},
                    {"vcodec", str_or_null(vcodec)},
                    {"acodec", str_or_null(acodec)},
                });
                if (format_id.find("rtmp") != std::string::npos) {
                    f.set("ext", Value("flv"));
                } else if (format_id.find("hls") != std::string::npos) {
                    f.set("ext", Value("mp4"));
                    f.set("quality", Value(-10.0));
                } else {
                    if (format_id == "jpeg") {
                        thumbnails.push_back(Value::object({
                            {"url", Value(*media_url)},
                            {"width", ll_or_null(jint_opt(media.find("videoWidth")))},
                            {"height", ll_or_null(height)},
                            {"format_id", Value(fid)},
                        }));
                    }
                    continue;
                }
                formats.push_back(f);
            }
        }
    }
    return Value::object({
        {"id", Value(user_id)},
        {"title", Value(user_id)},
        {"thumbnails", Value(thumbnails)},
        {"is_live", Value(true)},
        {"formats", Value(formats)},
        {"age_limit", Value(18.0)},
    });
IE_END

// ---- btvplus.py ----
IE_CLASS(BTVPlusIE, "BTVPlus",
         R"RE(https?://(?:www\.)?btvplus\.bg/produkt/(?:predavaniya|seriali|novini)/(?P<id>\d+))RE")
    std::string video_id = *match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::string player_url = rx_fatal(
        ctx, {R"RE(var\s+videoUrl\s*=\s*['"]([^'"]+)['"])RE"}, *webpage, "player URL");
    auto config_json = ctx.json(urljoin("https://btvplus.bg", player_url).value_or(player_url),
                                video_id);
    if (!config_json) throw ExtractorError("Unable to download player config");
    std::string player_config = jstr(*config_json, "config").value_or("");
    Value videojs_data = search_json(R"RE(videojs\(["\'][^"\']+["\'],)RE", player_config,
                                     "videojs data", video_id, "", R"RE({(?s:.+)})RE", true,
                                     std::nullopt,
                                     [](const std::string& s) { return js_to_json(s); }, ctx.warn);
    std::vector<Value> formats;
    Value subtitles = Value::object({});
    if (const Value* sources = videojs_data.find("sources")) {
        for (const Value& src : sources->as_array()) {
            if (!src.is_object()) continue;
            std::optional<std::string> src_url;
            if (auto u = jstr(src, "src")) src_url = url_or_none(*u);
            if (!src_url) continue;
            std::string ext = mimetype2ext(jstr(src, "type")).value_or("");
            if (ext == "m3u8") {
                M3u8Opts o;
                o.ext = "mp4";
                o.m3u8_id = "hls";
                o.fatal = false;
                auto res = ctx.m3u8_formats_and_subtitles(*src_url, video_id, o);
                formats.insert(formats.end(), res.first.begin(), res.first.end());
                subtitles = merge_subtitles({subtitles, res.second});
            } else {
                ctx.warn("Unknown format type " + ext);
            }
        }
    }
    std::optional<std::string> title = og_title(ctx, *webpage);
    if (!title) {
        if (auto t = get_element_by_class("product-title", *webpage)) title = clean_html(*t);
        if (title) title = trim(*title);
    }
    return Value::object({
        {"id", Value(video_id)},
        {"formats", Value(formats)},
        {"subtitles", subtitles},
        {"title", str_or_null(title)},
        {"thumbnail", str_or_null(og_thumb(ctx, *webpage))},
        {"description", str_or_null(og_desc(ctx, *webpage))},
    });
IE_END

// ---- digiteka.py ----
IE_CLASS(DigitekaIE, "Digiteka",
         R"RE(https?://(?:www\.)?(?:digiteka\.net|ultimedia\.com)/(?:deliver/(?:generic|musique)(?:/[^/]+)*/(?:src|article)|default/index/video(?:generic|music)/id)/(?P<id>[\d+a-z]+))RE")
    std::string video_id = *match_id(url);
    auto video_info_json = ctx.json(
        "https://www.ultimedia.com/player/getConf/01836272/1/" + video_id, video_id,
        true, std::optional<std::string>("Downloading player configuration"));
    if (!video_info_json) throw ExtractorError("Unable to download player configuration");
    const Value* video_info = video_info_json->find("video");
    if (!video_info) throw ExtractorError("Unable to extract video info");
    std::vector<Value> formats;
    Value subtitles = Value::object({});
    // hls: traverse (media_sources, hls, hls_auto, {url_or_none})
    {
        const Value* ms = video_info->find("media_sources");
        const Value* hls = ms ? ms->find("hls") : nullptr;
        std::optional<std::string> hls_url;
        if (hls) {
            if (auto u = jstr(*hls, "hls_auto")) hls_url = url_or_none(*u);
        }
        if (hls_url) {
            M3u8Opts o;
            o.ext = "mp4";
            o.m3u8_id = "hls";
            o.fatal = false;
            auto res = ctx.m3u8_formats_and_subtitles(*hls_url, video_id, o);
            formats.insert(formats.end(), res.first.begin(), res.first.end());
            subtitles = merge_subtitles({subtitles, res.second});
        }
    }
    // mp4: traverse (media_sources, mp4, {dict.items}, ...) — manual loop.
    {
        const Value* ms = video_info->find("media_sources");
        const Value* mp4 = ms ? ms->find("mp4") : nullptr;
        if (mp4 && mp4->is_object()) {
            for (const auto& [format_id, mp4_url_v] : mp4->as_object()) {
                if (!mp4_url_v.is_string() || mp4_url_v.as_string().empty()) continue;
                std::string mp4_url = mp4_url_v.as_string();
                std::optional<long long> height;
                size_t us = format_id.find('_');
                if (us != std::string::npos)
                    height = int_or_none(Value(format_id.substr(us + 1)));
                formats.push_back(Value::object({
                    {"url", Value(mp4_url)},
                    {"format_id", Value(format_id)},
                    {"height", ll_or_null(height)},
                    {"ext", Value("mp4")},
                }));
            }
        }
    }
    Value extra = traverse_obj(*video_info, TravPath{TravKey::dict_key({
        {Value("title"), {TravKey::str_key("title"), TravKey::types({"str"})}},
        {Value("thumbnail"), {TravKey::str_key("image"),
                              TravKey::transform([](const Value& v) -> std::optional<Value> {
                                  if (v.is_string()) {
                                      if (auto u = url_or_none(v.as_string())) return Value(*u);
                                  }
                                  return std::nullopt;
                              })}},
        {Value("duration"), {TravKey::str_key("duration"), TravKey::transform([](const Value& v) -> std::optional<Value> {
                                  if (auto i = int_or_none(v)) return Value(static_cast<double>(*i));
                                  return std::nullopt;
                              })}},
        {Value("timestamp"), {TravKey::str_key("creationDate"), TravKey::transform([](const Value& v) -> std::optional<Value> {
                                  if (auto i = int_or_none(v)) return Value(static_cast<double>(*i));
                                  return std::nullopt;
                              })}},
        {Value("uploader_id"), {TravKey::str_key("ownerId"), TravKey::types({"str"})}},
    })});
    Value out = Value::object({
        {"id", Value(video_id)},
        {"formats", Value(formats)},
        {"subtitles", subtitles},
    });
    out = merge_override(out, extra);
    return out;
IE_END

// ---- hollywoodreporter.py ----
IE_CLASS(HollywoodReporterIE, "HollywoodReporter",
         R"RE(https?://(?:www\.)?hollywoodreporter\.com/video/(?P<id>[\w-]+))RE")
    std::string display_id = *match_id(url);
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::string el = get_element_html_by_class("vlanding-video-card__link", *webpage).value_or("");
    Value data = extract_attributes(el);
    std::string video_id = jstr(data, "data-video-showcase-trigger").value_or("");
    std::string showcase_type = jstr(data, "data-video-showcase-type").value_or("");
    if (showcase_type == "jwplayer") {
        return url_result("jwplatform:" + video_id, "JWPlatform");
    } else if (showcase_type == "youtube") {
        return url_result(video_id, "Youtube");
    }
    throw ExtractorError("Unsupported showcase type \"" + showcase_type + "\"");
IE_END

IE_CLASS(HollywoodReporterPlaylistIE, "HollywoodReporterPlaylist",
         R"RE(https?://(?:www\.)?hollywoodreporter\.com/vcategory/(?P<slug>[\w-]+)-(?P<id>\d+))RE")
    auto mv = match_valid_url(url);
    std::string slug = mv.first["slug"];
    std::string pl_id = mv.first["id"];
    // Python uses OnDemandPagedList (lazy). Here pages are fetched eagerly
    // until one comes back empty (capped at 10 pages).
    std::vector<Value> entries;
    for (int page = 1; page <= 10; ++page) {
        auto page_webpage = ctx.webpage(
            "https://www.hollywoodreporter.com/vcategory/" + slug + "-" + pl_id +
                "/page/" + std::to_string(page) + "/",
            pl_id, false);
        if (!page_webpage) break;
        std::string section = get_element_by_class("video-playlist-river", *page_webpage).value_or("");
        size_t before = entries.size();
        for (const auto& row : findall_regex(
                 R"RE(<a[^>]+href="([^"]+)"[^>]+class="c-title__link)RE", section)) {
            if (row.size() < 2) continue;
            entries.push_back(url_result(row[1], "HollywoodReporter"));
        }
        if (entries.size() == before) break;
    }
    return playlist_result(Value(entries), pl_id, slug);
IE_END

// ---- xnxx.py ----
IE_CLASS(XNXXIE, "XNXX",
         R"RE(https?://(?:video|www)\.xnxx3?\.com/video-?(?P<id>[0-9a-z]+)/)RE")
    std::string video_id = *match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    auto get_meta = [&](const std::string& meta, bool fatal = true) -> std::optional<std::string> {
        SearchOpts o;
        o.fatal = fatal;
        o.warn = ctx.warn;
        // Python: set{meta}\s*\(\s*(["\'])(?P<value>(?:(?!\1).)+)\1 with group='value'.
        // std::regex has no (?P=...) backreference, so the quote is matched plainly.
        auto v = ctx.search_group({std::string("set") + meta + R"RE(\s*\(\s*["\']([^"\']+)["\'])RE"},
                                  *webpage, meta, "1", o);
        return v;
    };
    std::string title = og_title(ctx, *webpage).value_or("");
    if (title.empty()) title = get_meta("VideoTitle").value_or("");
    std::vector<Value> formats;
    // Python finditer with named groups; positional equivalent here.
    for (const auto& row : findall_regex(
             R"RE(setVideo(?:Url(Low|High)|HLS)\s*\(\s*["\']((?:https?:)?//.+?)["\'])RE", *webpage)) {
        if (row.size() < 3) continue;
        std::string format_url = row[2];
        if (determine_ext(format_url) == "m3u8") {
            M3u8Opts o;
            o.ext = "mp4";
            o.entry_protocol = "m3u8_native";
            o.quality = 1;
            o.m3u8_id = "hls";
            o.fatal = false;
            auto fmts = ctx.m3u8_formats(format_url, video_id, o);
            formats.insert(formats.end(), fmts.begin(), fmts.end());
        } else {
            std::string format_id = row[1];
            std::transform(format_id.begin(), format_id.end(), format_id.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            formats.push_back(Value::object({
                {"url", Value(format_url)},
                {"format_id", Value(format_id)},
                {"quality", Value(format_id == "low" ? -1.0 : 0.0)},
            }));
        }
    }
    std::optional<std::string> thumbnail = og_thumb(ctx, *webpage);
    if (!thumbnail) thumbnail = get_meta("ThumbUrl", false);
    if (!thumbnail) thumbnail = get_meta("ThumbUrl169", false);
    std::optional<long long> duration;
    if (auto d = og_prop(ctx, "duration", *webpage)) duration = int_or_none(Value(*d));
    std::optional<long long> view_count;
    if (auto v = rx_opt(ctx, {R"RE(id=["\']nb-views-number[^>]+>([\d,.]+))RE"}, *webpage, "view count"))
        view_count = str_to_int(*v);
    return Value::object({
        {"id", Value(video_id)},
        {"title", Value(title)},
        {"thumbnail", str_or_null(thumbnail)},
        {"duration", ll_or_null(duration)},
        {"view_count", ll_or_null(view_count)},
        {"age_limit", Value(18.0)},
        {"formats", Value(formats)},
    });
IE_END

// ---- telemb.py (_WORKING=False) ----
IE_CLASS(TeleMBIE, "TeleMB",
         R"RE(https?://(?:www\.)?telemb\.be/(?P<display_id>.+?)_d_(?P<id>\d+)\.html)RE")
    auto mv = match_valid_url(url);
    std::string video_id = mv.first["id"];
    std::string display_id = mv.first["display_id"];
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::vector<Value> formats;
    for (const auto& row : findall_regex(R"RE(file\s*:\s*"([^"]+)")RE", *webpage)) {
        if (row.size() < 2) continue;
        std::string video_url = row[1];
        Value fmt = Value::object({
            {"url", Value(video_url)},
            {"format_id", Value(video_url.substr(0, video_url.find(':')))},
        });
        auto rtmp = ctx.search_group(
            {R"RE(^(?P<url>rtmp://[^/]+/(?P<app>.+))/(?P<playpath>mp4:.+)$)RE"},
            video_url, "rtmp", "url", nonfatal_opts(ctx));
        if (rtmp) {
            auto app = ctx.search_group(
                {R"RE(^rtmp://[^/]+/(?P<app>.+)/(?P<playpath>mp4:.+)$)RE"},
                video_url, "rtmp app", "app", nonfatal_opts(ctx));
            auto playpath = ctx.search_group(
                {R"RE(^rtmp://[^/]+/(?P<app>.+)/(?P<playpath>mp4:.+)$)RE"},
                video_url, "rtmp playpath", "playpath", nonfatal_opts(ctx));
            fmt.set("play_path", str_or_null(playpath));
            fmt.set("app", str_or_null(app));
            fmt.set("player_url", Value("http://p.jwpcdn.com/6/10/jwplayer.flash.swf"));
            fmt.set("page_url", Value("http://www.telemb.be"));
            fmt.set("preference", Value(-10.0));
        }
        formats.push_back(fmt);
    }
    std::string title = remove_start(og_title(ctx, *webpage).value_or(""), "TéléMB : ");
    std::optional<std::string> description = html_rx_opt(
        ctx, {R"RE(<meta property="og:description" content="(.+?)" />)RE"}, *webpage, "description");
    return Value::object({
        {"id", Value(video_id)},
        {"display_id", Value(display_id)},
        {"title", Value(title)},
        {"description", str_or_null(description)},
        {"thumbnail", str_or_null(og_thumb(ctx, *webpage))},
        {"formats", Value(formats)},
    });
IE_END

// ---- xminus.py (_WORKING=False) ----
IE_CLASS(XMinusIE, "XMinus",
         R"RE(https?://(?:www\.)?x-minus\.org/track/(?P<id>[0-9]+))RE")
    std::string video_id = *match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::string artist = html_rx_fatal(
        ctx, {R"RE(<a[^>]+href="/artist/\d+">([^<]+)</a>)RE"}, *webpage, "artist");
    std::string track_title = html_rx_fatal(
        ctx, {R"RE(<span[^>]+class="minustrack-full-title(?:\s+[^"]+)?"[^>]*>([^<]+))RE"},
        *webpage, "title");
    std::optional<double> duration;
    if (auto ds = html_rx_opt(
            ctx, {R"RE(<span[^>]+class="player-duration(?:\s+[^"]+)?"[^>]*>([^<]+))RE"},
            *webpage, "duration"))
        duration = parse_duration(*ds);
    std::optional<double> tbr, filesize_approx;
    {
        auto m = ctx.search_group(
            {R"RE(<div[^>]+class="dw-info(?:\s+[^"]+)?"[^>]*>(?P<tbr>\d+)\s*кбит/c\s+(?P<filesize>[0-9.]+)\s*мб</div>)RE"},
            *webpage, "dw info", "tbr", nonfatal_opts(ctx));
        auto f = ctx.search_group(
            {R"RE(<div[^>]+class="dw-info(?:\s+[^"]+)?"[^>]*>(?P<tbr>\d+)\s*кбит/c\s+(?P<filesize>[0-9.]+)\s*мб</div>)RE"},
            *webpage, "dw info", "filesize", nonfatal_opts(ctx));
        if (m) tbr = std::stod(*m);
        if (f) filesize_approx = std::stod(*f) * 1000000;
    }
    std::optional<long long> view_count;
    if (auto v = html_rx_opt(
            ctx, {R"RE(<span><[^>]+class="icon-chart-bar".*?>(\d+)</span>)RE"}, *webpage, "view count"))
        view_count = int_or_none(Value(*v));
    std::optional<std::string> description = html_rx_opt(
        ctx, {R"RE((?s)<pre[^>]+id="lyrics-original"[^>]*>(.*?)</pre>)RE"}, *webpage, "song lyrics");
    if (description) {
        // Python: re.sub(' *\r *', '\n', description)
        description = std::regex_replace(*description, std::regex(" *\r *"), "\n");
    }
    std::string k = rx_fatal(
        ctx, {R"RE(<div[^>]+id="player-bottom"[^>]+data-k="([^"]+)">)RE"}, *webpage, "encoded data");
    double h = static_cast<double>(std::time(nullptr)) / 3600.0;
    long long sum = 0;
    for (unsigned char c : k) sum += c;
    long long a = sum + std::stoll(video_id) + static_cast<long long>(h);
    char url_buf[256];
    std::snprintf(url_buf, sizeof(url_buf),
                  "http://x-minus.me/dl/minus?id=%s&tkn2=%lldf%lld",
                  video_id.c_str(), a, static_cast<long long>(h));
    return Value::object({
        {"id", Value(video_id)},
        {"title", Value(artist + "-" + track_title)},
        {"url", Value(std::string(url_buf))},
        {"ext", Value("mp3")},
        {"duration", num_or_null(duration)},
        {"filesize_approx", num_or_null(filesize_approx)},
        {"tbr", num_or_null(tbr)},
        {"view_count", ll_or_null(view_count)},
        {"description", str_or_null(description)},
    });
IE_END

// ---- bitmovin.py ----
IE_CLASS(BitmovinIE, "Bitmovin",
         R"RE(https?://streams\.bitmovin\.com/(?P<id>\w+))RE")
    std::string video_id = *match_id(url);
    auto player_config_json = ctx.json(
        "https://streams.bitmovin.com/" + video_id + "/config", video_id);
    if (!player_config_json) throw ExtractorError("Unable to download player config");
    // Python: player_config = _download_json(...)['sources'] — the
    // title/poster traverse below therefore reads from the sources dict.
    const Value* player_config = player_config_json->find("sources");
    if (!player_config) throw ExtractorError("Unable to extract sources");
    std::string hls = jstr(*player_config, "hls").value_or("");
    M3u8Opts mo;
    mo.ext = "mp4";
    auto res = ctx.m3u8_formats_and_subtitles(hls, video_id, mo);
    Value extra = traverse_obj(*player_config, TravPath{TravKey::dict_key({
        {Value("title"), {TravKey::str_key("title"), TravKey::types({"str"})}},
        {Value("thumbnail"), {TravKey::str_key("poster"), TravKey::types({"str"})}},
    })});
    Value out = Value::object({
        {"id", Value(video_id)},
        {"formats", Value(res.first)},
        {"subtitles", res.second},
    });
    out = merge_override(out, extra);
    return out;
IE_END

// ---- screencastomatic.py ----
IE_CLASS(ScreencastOMaticIE, "ScreencastOMatic",
         R"RE(https?://screencast-o-matic\.com/(?:(?:watch|player)/|embed\?.*?\bsc=)(?P<id>[0-9a-zA-Z]+))RE")
    std::string video_id = *match_id(url);
    auto webpage = ctx.webpage("https://screencast-o-matic.com/player/" + video_id, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    if (html_extract_title(*webpage) == "Protected Content" ||
        webpage->find("This video is private and requires a password") != std::string::npos) {
        std::optional<std::string> password;
        if (ctx.params.is_object()) {
            const Value* pw = ctx.params.find("videopassword");
            if (pw && pw->is_string()) password = pw->as_string();
        }
        if (!password) {
            throw ExtractorError("Password protected video, use --video-password <password>");
        }
        auto form = ctx.search_group({R"RE((?is)<form[^>]*>(?P<form>.+?)</form>)RE"},
                                     *webpage, "login form", "form", nonfatal_opts(ctx));
        Value form_data = form ? hidden_inputs(*form) : Value::object({});
        form_data.set("scPassword", Value(*password));
        auto postdata = urlencode_postdata([&] {
            std::vector<std::pair<std::string, std::vector<std::string>>> params;
            if (form_data.is_object()) {
                for (const auto& [k, v] : form_data.as_object())
                    if (v.is_string()) params.push_back({k, {v.as_string()}});
            }
            return params;
        }());
        std::string postdata_str(postdata.begin(), postdata.end());
        auto logged = download_webpage(ctx.fetch,
            "https://screencast-o-matic.com/player/password", video_id,
            std::optional<std::string>("Logging in"), true, postdata_str);
        if (!logged) throw ExtractorError("Unable to log in");
        webpage = *logged;
        if (webpage->find("<small class=\"text-danger\">Invalid password</small>") != std::string::npos)
            throw ExtractorError("Unable to login: Invalid password");
    }
    auto entries = ctx.html5_entries(url, *webpage, video_id);
    if (entries.empty()) throw ExtractorError("Unable to extract video info");
    Value info = entries[0];
    std::optional<std::string> title = get_element_by_class("overlayTitle", *webpage);
    std::optional<std::string> description;
    if (auto d = get_element_by_class("overlayDescription", *webpage)) {
        description = strip_or_none(Value(*d));
    }
    std::optional<long long> duration;
    if (auto d = rx_opt(ctx, {R"RE(player\.duration\s*=\s*function\(\)\s*{\s*return\s+(\d+);\s*};)RE"},
                        *webpage, "duration"))
        duration = int_or_none(Value(*d));
    std::optional<std::string> upload_date;
    if (auto d = get_element_by_class("overlayPublished", *webpage))
        upload_date = unified_strdate(remove_start(*d, "Published: "));
    info.set("id", Value(video_id));
    info.set("title", str_or_null(title));
    info.set("description", str_or_null(description));
    info.set("duration", ll_or_null(duration));
    info.set("upload_date", str_or_null(upload_date));
    return info;
IE_END

// ---- flextv.py ----
IE_CLASS(FlexTVIE, "ttinglive",
         R"RE(https?://(?:www\.)?(?:ttinglive\.com|flextv\.co\.kr)/channels/(?P<id>\d+)/live)RE")
    std::string channel_id = *match_id(url);
    auto stream_data = ctx.json("https://api.ttinglive.com/api/channels/" + channel_id + "/stream",
                                channel_id, true, std::nullopt, {{"option", "all"}});
    if (!stream_data) throw ExtractorError("Channel is offline");
    std::vector<Value> formats;
    const Value* sources = stream_data->find("sources");
    if (sources && sources->is_array()) {
        for (const Value& stream : sources->as_array()) {
            if (!stream.is_object()) continue;
            if (jstr(stream, "format") == "ivs") {
                if (auto u = jstr(stream, "url"); u && url_or_none(*u)) {
                    M3u8Opts o;
                    o.ext = "mp4";
                    o.live = true;
                    o.fatal = false;
                    o.m3u8_id = "ivs";
                    auto fmts = ctx.m3u8_formats(*u, channel_id, o);
                    formats.insert(formats.end(), fmts.begin(), fmts.end());
                }
            }
            for (const char* format_type : {"hls", "flv"}) {
                const Value* url_detail = stream.find("urlDetail");
                const Value* typed = url_detail ? url_detail->find(format_type) : nullptr;
                const Value* resolution = typed ? typed->find("resolution") : nullptr;
                if (!resolution || !resolution->is_object()) continue;
                for (const auto& [res_key, data] : resolution->as_object()) {
                    (void)res_key;
                    if (!data.is_object()) continue;
                    std::optional<std::string> durl;
                    if (auto u = jstr(data, "url")) durl = url_or_none(*u);
                    if (!durl) continue;
                    std::string suffix = jstr(data, "suffixName").value_or("");
                    std::string fid = join_nonempty(
                        {std::optional<std::string>(format_type), std::optional<std::string>(suffix)}, "");
                    formats.push_back(Value::object({
                        {"format_id", Value(fid)},
                        {"url", Value(*durl)},
                        {"height", ll_or_null(jint_opt(data.find("resolution")))},
                        {"ext", Value(std::string(format_type) == "hls" ? "mp4" : "flv")},
                        {"protocol", Value(std::string(format_type) == "hls" ? "m3u8_native" : "http")},
                    }));
                }
            }
        }
    }
    Value extra = traverse_obj(*stream_data, TravPath{TravKey::dict_key({
        {Value("title"), {TravKey::str_key("stream"), TravKey::str_key("title"), TravKey::types({"str"})}},
        {Value("timestamp"), {TravKey::str_key("stream"), TravKey::str_key("createdAt"),
                              TravKey::transform([](const Value& v) -> std::optional<Value> {
                                  if (v.is_string()) {
                                      if (auto t = parse_iso8601(v.as_string())) return Value(static_cast<double>(*t));
                                  }
                                  return std::nullopt;
                              })}},
        {Value("thumbnail"), {TravKey::str_key("thumbUrl"),
                              TravKey::transform([](const Value& v) -> std::optional<Value> {
                                  if (v.is_string()) {
                                      if (auto u = url_or_none(v.as_string())) return Value(*u);
                                  }
                                  return std::nullopt;
                              })}},
        {Value("channel"), {TravKey::str_key("owner"), TravKey::str_key("name"), TravKey::types({"str"})}},
        {Value("channel_id"), {TravKey::str_key("owner"), TravKey::str_key("id"),
                               TravKey::transform([](const Value& v) -> std::optional<Value> {
                                   if (auto s = str_or_none(v)) return Value(*s);
                                   return std::nullopt;
                               })}},
    })});
    Value out = Value::object({
        {"id", Value(channel_id)},
        {"formats", Value(formats)},
        {"is_live", Value(true)},
    });
    out = merge_override(out, extra);
    return out;
IE_END

// ---- giantbomb.py ----
IE_CLASS(GiantBombIE, "GiantBomb",
         R"RE(https?://(?:www\.)?giantbomb\.com/(?:videos|shows)/(?P<display_id>[^/]+)/(?P<id>\d+-\d+))RE")
    auto mv = match_valid_url(url);
    std::string video_id = mv.first["id"];
    std::string display_id = mv.first["display_id"];
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::string title = og_title(ctx, *webpage).value_or("");
    std::string description = og_desc(ctx, *webpage).value_or("");
    std::string thumbnail = og_thumb(ctx, *webpage).value_or("");
    std::string data_video = rx_fatal(ctx, {R"RE(data-video="([^"]+)")RE"}, *webpage, "data-video");
    auto video = parse_json_ie(unescape_html(data_video), display_id);
    if (!video) throw ExtractorError("Unable to parse video data");
    std::optional<long long> duration = jint_opt(video->find("lengthSeconds"));
    std::vector<Value> formats;
    const Value* streams = video->find("videoStreams");
    if (streams && streams->is_object()) {
        for (const auto& [format_id, video_url_v] : streams->as_object()) {
            if (format_id == "f4m_stream") continue;
            if (!video_url_v.is_string()) continue;
            std::string video_url = video_url_v.as_string();
            std::string ext = determine_ext(video_url).value_or("");
            if (ext == "f4m") {
                auto f4m_formats = ctx.f4m_formats(video_url + "?hdcore=3.3.1", display_id);
                if (!f4m_formats.empty()) {
                    f4m_formats[0].set("quality", Value(static_cast<double>(
                        qualities_quality({"f4m_low", "progressive_low", "f4m_high",
                                           "progressive_high", "f4m_hd", "progressive_hd"},
                                          format_id))));
                    formats.insert(formats.end(), f4m_formats.begin(), f4m_formats.end());
                }
            } else if (ext == "m3u8") {
                M3u8Opts o;
                o.ext = "mp4";
                o.entry_protocol = "m3u8_native";
                o.m3u8_id = "hls";
                o.fatal = false;
                auto fmts = ctx.m3u8_formats(video_url, display_id, o);
                formats.insert(formats.end(), fmts.begin(), fmts.end());
            } else {
                formats.push_back(Value::object({
                    {"url", Value(video_url)},
                    {"format_id", Value(format_id)},
                    {"quality", Value(static_cast<double>(qualities_quality(
                        {"f4m_low", "progressive_low", "f4m_high", "progressive_high",
                         "f4m_hd", "progressive_hd"}, format_id)))},
                }));
            }
        }
    }
    if (formats.empty()) {
        if (auto yt = jstr(*video, "youtubeID")) return url_result(*yt, "Youtube");
    }
    return Value::object({
        {"id", Value(video_id)},
        {"display_id", Value(display_id)},
        {"title", Value(title)},
        {"description", Value(description)},
        {"thumbnail", Value(thumbnail)},
        {"duration", ll_or_null(duration)},
        {"formats", Value(formats)},
    });
IE_END

}  // namespace

namespace {
void add(std::vector<std::shared_ptr<InfoExtractor>>& out, InfoExtractor* ie) {
    out.emplace_back(ie);
}
}  // namespace

void register_group8_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out) {
    add(out, new DHMIE());
    add(out, new MuenchenTVIE());
    add(out, new LCIIE());
    add(out, new DrTalksIE());
    add(out, new LcpPlayIE());
    add(out, new LcpIE());
    add(out, new TelemundoIE());
    add(out, new FreesoundIE());
    add(out, new MonsterSirenHypergryphMusicIE());
    add(out, new SunPornoIE());
    add(out, new PodomaticIE());
    add(out, new HellPornoIE());
    add(out, new XXXYMoviesIE());
    add(out, new MassengeschmackTVIE());
    add(out, new AlphaPornoIE());
    add(out, new RadioJavanIE());
    add(out, new OwnCloudIE());
    add(out, new DTubeIE());
    add(out, new VeoIE());
    add(out, new WallaIE());
    add(out, new GodResourceIE());
    add(out, new CamModelsIE());
    add(out, new BTVPlusIE());
    add(out, new DigitekaIE());
    add(out, new HollywoodReporterIE());
    add(out, new HollywoodReporterPlaylistIE());
    add(out, new XNXXIE());
    add(out, new TeleMBIE());
    add(out, new XMinusIE());
    add(out, new BitmovinIE());
    add(out, new ScreencastOMaticIE());
    add(out, new FlexTVIE());
    add(out, new GiantBombIE());
}

}  // namespace ytdlp
