// Site extractors, group 17: the deferred leftovers of the x..z range
// (XHamster, Youku, Zan, YandexMusic, ZDF, ZingMp3, Zattoo,
// YahooSearchIE).
// Deviations from Python are noted at each extractor.
#include "extractors_group17.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <regex>
#include <set>
#include <sstream>
#include <string>

#include "cookies.hpp"
#include "extractor_common.hpp"
#include "extractor_manifests.hpp"
#include "extractor_net.hpp"
#include "extractor_search.hpp"
#include "iso639_map.hpp"
#include "pp_metadataparser.hpp"
#include "traversal.hpp"
#include "utils_date.hpp"
#include "utils_errors.hpp"
#include "utils_html.hpp"
#include "utils_misc.hpp"
#include "utils_networking.hpp"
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
std::optional<std::string> rx_group_idx_opt(ExtractContext& ctx, const std::vector<std::string>& pats,
                                            const std::string& text, const std::string& name, int group) {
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
std::optional<long long> jint_opt(const Value* v) {
    return v ? int_or_none(*v) : std::nullopt;
}
std::optional<double> fnum_opt(const Value* v) {
    return v ? float_or_none(*v) : std::nullopt;
}
Value jval_or_null(const Value* v) {
    return v ? *v : Value();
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
// md5 hex digest, like hashlib.md5(s.encode()).hexdigest().
std::string md5_hex(const std::string& s) {
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int len = 0;
    EVP_Digest(s.data(), s.size(), digest, &len, EVP_md5(), nullptr);
    std::string out;
    const char* hex = "0123456789abcdef";
    for (unsigned int i = 0; i < len; ++i) {
        out += hex[(digest[i] >> 4) & 0xf];
        out += hex[digest[i] & 0xf];
    }
    return out;
}
// sha256 hex digest, like hashlib.sha256(s.encode()).hexdigest().
std::string sha256_hex(const std::string& s) {
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int len = 0;
    EVP_Digest(s.data(), s.size(), digest, &len, EVP_sha256(), nullptr);
    std::string out;
    const char* hex = "0123456789abcdef";
    for (unsigned int i = 0; i < len; ++i) {
        out += hex[(digest[i] >> 4) & 0xf];
        out += hex[digest[i] & 0xf];
    }
    return out;
}
// hmac-sha512 hex digest, like hmac.new(key, msg, hashlib.sha512).hexdigest().
std::string hmac_sha512_hex(const std::string& key, const std::string& msg) {
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int len = 0;
    HMAC(EVP_sha512(), key.data(), static_cast<int>(key.size()),
         reinterpret_cast<const unsigned char*>(msg.data()), msg.size(), digest, &len);
    std::string out;
    const char* hex = "0123456789abcdef";
    for (unsigned int i = 0; i < len; ++i) {
        out += hex[(digest[i] >> 4) & 0xf];
        out += hex[digest[i] & 0xf];
    }
    return out;
}
// Python f-string ":g" float formatting (used by Zan's multiangle crop).
std::string g_fmt(double v) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%g", v);
    return buf;
}

// Boilerplate for the common one-class-per-file extractors.
#define IE_CLASS(name, key, valid)                                    \
    class name : public InfoExtractor {                              \
    public:                                                          \
        std::string ie_key() const override { return key; }         \
        std::string valid_url() const override { return valid; }    \
        Value real_extract(const std::string& url, ExtractContext& ctx) override {

#define IE_END } };

// ---- yahoo.py: YahooSearchIE ----
// SearchInfoExtractor subclass (see extractor_search.hpp); the C++
// search framework collects up to `limit` entries eagerly.
class YahooSearchIE : public SearchInfoExtractor {
public:
    std::string ie_key() const override { return "YahooSearch"; }
    std::string search_key() const override { return "yvsearch"; }
    double max_results() const override { return 1000; }
    std::vector<Value> search_results(const std::string& query, ExtractContext& ctx,
                                      long long limit) override {
        std::vector<Value> out;
        for (long long pagenum = 0;; ++pagenum) {
            auto info = ctx.json("https://video.search.yahoo.com/search/", query, true,
                                 std::nullopt,
                                 {{"p", query},
                                  {"fr", "screen"},
                                  {"o", "js"},
                                  {"gs", "0"},
                                  {"b", std::to_string(pagenum * 30)}});
            if (!info) break;
            const Value* results = jget(*info, "results");
            if (results && results->is_array()) {
                for (const auto& r : results->as_array()) {
                    auto u = jstr(r, "rurl");
                    if (!u) continue;
                    out.push_back(url_result(*u));
                    if (limit >= 0 && static_cast<long long>(out.size()) >= limit) return out;
                }
            }
            const Value* m = jget(*info, "m");
            auto last = m ? jint_opt(jget(*m, "last")) : std::nullopt;
            auto total = m ? jint_opt(jget(*m, "total")) : std::nullopt;
            if (last && total && *last >= *total - 1) break;
            if (!last || !total) break;
        }
        return out;
    }
};


// ---- youku.py: YoukuIE ----
// NOTE: the cookie setting (_set_cookie __ysuid/xreferrer) and the
// log.mmstat.com/eg.js etag fetch for the `utid` (cna) parameter are
// skipped: the injected fetcher has no cookie jar and no response
// headers. The ups API is called without `utid`.
IE_CLASS(YoukuIE, "Youku",
         R"RE((?:https?://(?:(?:v|play(?:er)?)\.(?:youku|tudou)\.com/(?:v_show/id_|player\.php/sid/)|video\.tudou\.com/v/)|youku:)(?P<id>[A-Za-z0-9]+)(?:\.html|/v\.swf|))RE")
    auto video_id = match_id(url);
    if (!video_id) throw ExtractorError("Unable to extract video id", false, "", std::nullopt);
    std::map<std::string, std::string> query = {
        {"vid", *video_id},
        {"ccode", "0564"},
        {"client_ip", "192.168.1.1"},
        {"client_ts", std::to_string(static_cast<double>(std::time(nullptr)) / 1000.0)},
    };
    const Value* pw = ctx.params.find("videopassword");
    if (pw && pw->is_string()) query["password"] = pw->as_string();
    auto data = ctx.json("https://ups.youku.com/ups/get.json", video_id, true, std::nullopt, query,
                         {{"Referer", url}});
    if (!data) throw ExtractorError("Unable to download JSON metadata", false, "", video_id);
    const Value* data_obj = jget(*data, "data");
    if (!data_obj) throw ExtractorError("Unable to extract video data", false, "", video_id);
    const Value* error = jget(*data_obj, "error");
    if (error && error->is_object()) {
        auto note = jstr(*error, "note");
        if (note && note->find("因版权原因无法观看此视频") != std::string::npos)
            throw ExtractorError("Youku said: Sorry, this video is available in China only", true, "", video_id);
        if (note && note->find("该视频被设为私密") != std::string::npos)
            throw ExtractorError("Youku said: Sorry, this video is private", true, "", video_id);
        std::string msg = "Youku server reported error " + std::to_string(jint_opt(jget(*error, "code")).value_or(0));
        if (note) {
            auto clean = clean_html(*note);
            msg += ": " + (clean ? *clean : *note);
        }
        throw ExtractorError(msg, false, "", video_id);
    }
    const Value* video_data = jget(*data_obj, "video");
    if (!video_data) throw ExtractorError("Unable to extract video data", false, "", video_id);
    auto format_name = [](const std::string& fm) -> std::optional<std::string> {
        static const std::map<std::string, std::string> kMap = {
            {"3gp", "h6"}, {"3gphd", "h5"}, {"flv", "h4"}, {"flvhd", "h4"},
            {"mp4", "h3"}, {"mp4hd", "h3"}, {"mp4hd2", "h4"}, {"mp4hd3", "h4"},
            {"hd2", "h2"}, {"hd3", "h1"},
        };
        auto it = kMap.find(fm);
        return it == kMap.end() ? std::nullopt : std::optional<std::string>(it->second);
    };
    Value formats = Value::array({});
    const Value* streams = jget(*data_obj, "stream");
    if (streams && streams->is_array()) {
        for (const auto& stream : streams->as_array()) {
            if (!stream.is_object()) continue;
            auto channel = jstr(stream, "channel_type");
            if (channel && *channel == "tail") continue;
            auto m3u8 = jstr(stream, "m3u8_url");
            if (!m3u8) continue;
            Value f = Value::object({});
            f.set("url", Value(*m3u8));
            auto st = jstr(stream, "stream_type");
            if (st) {
                auto fn = format_name(*st);
                if (fn) f.set("format_id", Value(*fn));
            }
            f.set("ext", Value("mp4"));
            f.set("protocol", Value("m3u8_native"));
            auto sz = jint_opt(jget(stream, "size"));
            if (sz) f.set("filesize", Value(static_cast<double>(*sz)));
            auto w = jint_opt(jget(stream, "width"));
            if (w) f.set("width", Value(static_cast<double>(*w)));
            auto h = jint_opt(jget(stream, "height"));
            if (h) f.set("height", Value(static_cast<double>(*h)));
            formats.as_array().push_back(f);
        }
    }
    Value out = Value::object({});
    out.set("id", Value(*video_id));
    auto title = jstr(*video_data, "title");
    if (title) out.set("title", Value(*title));
    out.set("formats", formats);
    auto dur = fnum_opt(jget(*video_data, "seconds"));
    if (dur) out.set("duration", Value(*dur));
    auto logo = jstr(*video_data, "logo");
    if (logo) out.set("thumbnail", Value(*logo));
    auto username = jstr(*video_data, "username");
    if (username) out.set("uploader", Value(*username));
    auto userid = jget(*video_data, "userid");
    if (userid) {
        auto s = str_or_none(*userid);
        if (s) out.set("uploader_id", Value(*s));
    }
    const Value* uploader = jget(*data_obj, "uploader");
    if (uploader) {
        auto hp = jstr(*uploader, "homepage");
        if (hp) out.set("uploader_url", Value(*hp));
    }
    const Value* tags = jget(*video_data, "tags");
    if (tags) out.set("tags", *tags);
    return out;
IE_END

// ---- youku.py: YoukuShowIE ----
IE_CLASS(YoukuShowIE, "YoukuShow", R"RE(https?://list\.youku\.com/show/id_(?P<id>[0-9a-z]+)\.html)RE")
    auto show_id = match_id(url);
    if (!show_id) throw ExtractorError("Unable to extract show id", false, "", std::nullopt);
    auto webpage = ctx.webpage(url, show_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", show_id);
    auto page_config = parse_json_ie(
        rx_fatal(ctx, {R"(var\s+PageConfig\s*=\s*({.+});)"}, *webpage, "page config"),
        show_id, [](const std::string& s) { return js_to_json(s); });
    if (!page_config) throw ExtractorError("Unable to extract page config", false, "", show_id);
    auto extract_entries = [&](const std::string& playlist_data_url,
                               const std::map<std::string, std::string>& q) {
        std::map<std::string, std::string> query = q;
        query["callback"] = "cb";
        auto playlist_data = download_json(
            ctx.fetch, playlist_data_url, show_id, std::nullopt, true, std::nullopt, {}, query,
            [](const std::string& s) { return js_to_json(strip_jsonp(s)); }, ctx.warn);
        if (!playlist_data) throw ExtractorError("Unable to download playlist data", false, "", show_id);
        const Value* html = jget(*playlist_data, "html");
        if (!html || !html->is_string()) return std::pair<std::optional<std::string>, Value>{std::nullopt, Value::array({})};
        auto drama_list = get_element_by_class("p-drama-grid", html->as_string());
        if (!drama_list) drama_list = get_element_by_class("p-drama-half-row", html->as_string());
        if (!drama_list) throw ExtractorError("No episodes found", false, "", show_id);
        Value entries = Value::array({});
        for (const auto& m : findall_regex(R"rx(<a[^>]+href="([^"]+)")rx", *drama_list)) {
            if (m.size() < 2) continue;
            entries.as_array().push_back(url_result(proto_relative_url(m[1], "http:"), "Youku"));
        }
        return std::pair<std::optional<std::string>, Value>{html->as_string(), entries};
    };
    auto showid = jstr(*page_config, "showid");
    auto first = extract_entries("http://list.youku.com/show/module",
                                 {{"id", showid ? *showid : ""}, {"tab", "showInfo"}});
    if (!first.first) throw ExtractorError("No episodes found", false, "", show_id);
    auto first_reload = rx_opt(ctx, {R"(<div[^>]+id="(reload_\d+))"}, *first.first, "first page reload id");
    auto reload_ids = findall_regex(R"rx(<li[^>]+data-id="([^"]+)">)rx", *first.first);
    Value entries = first.second;
    int idx = 0;
    for (const auto& m : reload_ids) {
        if (m.size() < 2) continue;
        const std::string& reload_id = m[1];
        ++idx;
        if (first_reload && reload_id == *first_reload) continue;
        auto next = extract_entries("http://list.youku.com/show/episode",
                                    {{"id", showid ? *showid : ""}, {"stage", reload_id}});
        if (next.second.is_array()) {
            for (const auto& e : next.second.as_array()) entries.as_array().push_back(e);
        }
    }
    std::optional<std::string> playlist_title;
    auto desc = html_search_meta({"description"}, *webpage, std::nullopt, nonfatal_opts(ctx));
    if (desc) {
        auto comma = desc->find(',');
        playlist_title = comma == std::string::npos ? *desc : desc->substr(0, comma);
    }
    std::optional<std::string> playlist_description;
    auto detail_li = get_element_by_class("p-intro", *webpage);
    if (detail_li) playlist_description = get_element_by_class("intro-more", *detail_li);
    return playlist_result(entries, show_id, playlist_title, playlist_description);
IE_END

// ---- zan.py: ZanIE ----
// NOTE: the login flow is reduced to the extractor's own check: when the
// csrf/pct/token metas are missing Python raises login-required; the C++
// port throws the same ExtractorError. The multiangle split is honored
// via the extractor arg zan:split_angles (default false).
IE_CLASS(ZanIE, "Zan", R"RE(https?://(www\.)?zan-live\.com/[^/?#]+/live/play/\d+/(?P<id>\d+))RE")
    auto video_id = match_id(url);
    if (!video_id) throw ExtractorError("Unable to extract video id", false, "", std::nullopt);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    {
        auto err_el = get_element_by_class("p-common_message__headline--error", *webpage);
        if (err_el) {
            auto clean = clean_html(*err_el);
            if (clean && !clean->empty())
                throw GeoRestrictedError(*clean, {"JP"});
        }
    }
    auto meta = [&](const char* name) {
        return html_search_meta({name}, *webpage, std::nullopt, nonfatal_opts(ctx));
    };
    auto csrf_token = meta("csrf-token");
    auto pct = meta("vod-pct");
    auto token = meta("live-player-token");
    if (!csrf_token || !pct || !token)
        throw ExtractorError("Login required for this video", true, "", video_id);
    std::string post_data;
    {
        auto encoded = urlencode_postdata({{"pct", {*pct}}, {"token", {*token}}});
        post_data.assign(reinterpret_cast<const char*>(encoded.data()), encoded.size());
    }
    auto status = download_json(ctx.fetch, "https://www.zan-live.com/api/live/" + *video_id + "/getLiveStatus",
                                video_id, std::nullopt, true, post_data,
                                {{"X-Csrf-Token", *csrf_token}});
    if (!status) throw ExtractorError("Unable to download live status", false, "", video_id);
    auto is_success = jget(*status, "isSuccess");
    if (!is_success || !is_success->is_bool() || !is_success->as_bool())
        throw ExtractorError("Unexpected error", false, "", video_id);
    const Value* result = jget(*status, "result");
    if (!result || !result->is_object()) throw ExtractorError("Unexpected error", false, "", video_id);
    auto bool_field = [](const Value& v, const char* k) -> std::optional<bool> {
        const Value* f = jget(v, k);
        if (!f || !f->is_bool()) return std::nullopt;
        return f->as_bool();
    };
    if (bool_field(*result, "isFinished") != std::optional<bool>(false))
        throw ExtractorError("This video is no longer available", true, "", video_id);
    if (bool_field(*result, "canPlay") != std::optional<bool>(true))
        throw ExtractorError("Ticket has expired", true, "", video_id);
    bool is_live = bool_field(*result, "isVod") != std::optional<bool>(true);
    auto release_timestamp = parse_iso8601(meta("open-live-date").value_or(""));
    long long srv_time = jint_opt(jget(*status, "srvTime")).value_or(0);
    if (is_live && release_timestamp && srv_time < *release_timestamp) {
        std::time_t t = static_cast<std::time_t>(*release_timestamp);
        std::tm tmv{};
        localtime_r(&t, &tmv);
        char buf[64];
        std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S %Z", &tmv);
        throw ExtractorError(std::string("This livestream is scheduled to start at ") + buf, true, "", video_id);
    }
    auto m3u8_url = meta("live-url");
    if (!m3u8_url) throw ExtractorError("Unable to extract live URL", false, "", video_id);
    auto m3u8_res = request_webpage(ctx.fetch, *m3u8_url, video_id);
    if (!m3u8_res) throw ExtractorError("Unable to download m3u8 information", false, "", video_id);
    M3u8Opts m3u8_opts;
    m3u8_opts.ext = "mp4";
    auto parsed = parse_m3u8_formats_and_subtitles(m3u8_res->content, m3u8_res->final_url, m3u8_opts, nullptr, ctx.warn);
    std::vector<Value> formats = parsed.first;
    // _fixup_m3u8_formats: copy DISPLAY-NAME resolutions from the master
    // playlist onto the matching formats.
    {
        std::vector<std::string> lines;
        std::istringstream iss(m3u8_res->content);
        std::string line;
        while (std::getline(iss, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            lines.push_back(trim(line));
        }
        for (size_t i = 0; i + 1 < lines.size(); ++i) {
            const std::string& stream_inf = lines[i];
            const std::string& media_url = lines[i + 1];
            if (stream_inf.rfind("#EXT-X-STREAM-INF:", 0) != 0 || media_url.empty()) continue;
            auto attrs = parse_m3u8_attributes(stream_inf.substr(std::string("#EXT-X-STREAM-INF:").size()));
            auto dn = attrs.find("DISPLAY-NAME");
            if (dn == attrs.end()) continue;
            auto res = parse_resolution(dn->second);
            if (res.empty()) continue;
            auto format_url = urljoin(m3u8_res->final_url, media_url);
            for (auto& fmt : formats) {
                auto u = jstr(fmt, "url");
                if (!u || *u != format_url) continue;
                for (const auto& kv : res) fmt.set(kv.first, Value(static_cast<double>(kv.second)));
            }
        }
    }
    if (auto ma_type = meta("multiangle-type")) {
        std::optional<long long> ma_number;
        if (auto n = meta("multiangle-number")) ma_number = int_or_none(*n);
        double ma_margin = 0;
        if (auto m = meta("multiangle-margin")) ma_margin = float_or_none(*m).value_or(0);
        auto split_arg = configuration_arg(ctx.params, "split_angles", "Zan",
                                           std::vector<std::string>{"false"});
        if (!split_arg.empty() && split_arg[0] == "false") {
            if (ctx.screen)
                ctx.screen("Multi-angle formats are available. Use --extractor-args "
                           "\"zan:split_angles=true\" to extract separate angle formats");
        } else {
            // _get_multiangle_layout
            long long divisions = 0;
            {
                auto us = ma_type->find('_');
                auto head = us == std::string::npos ? *ma_type : ma_type->substr(0, us);
                divisions = int_or_none(head).value_or(0);
            }
            std::optional<long long> unit;
            std::vector<std::array<long long, 4>> areas;
            if (divisions > 0) {
                long long u = static_cast<long long>(std::sqrt(static_cast<double>(divisions)));
                while ((u + 1) * (u + 1) <= divisions) ++u;
                while (u * u > divisions) --u;
                if (u * u == divisions) {
                    unit = u;
                    for (long long k = 0; k < divisions; ++k)
                        areas.push_back({k % u, k / u, 1, 1});
                } else if (divisions == 6) {
                    unit = 3;
                    areas = {{0, 0, 2, 2}, {2, 0, 1, 1}, {2, 1, 1, 1},
                             {0, 2, 1, 1}, {1, 2, 1, 1}, {2, 2, 1, 1}};
                }
            }
            if (!unit) {
                if (ctx.warn) ctx.warn("Unsupported multiangle type: " + *ma_type);
            } else {
                long long ma_num = ma_number.value_or(0);
                if (!(ma_num >= 1 && ma_num <= static_cast<long long>(areas.size())))
                    ma_num = static_cast<long long>(areas.size());
                areas.resize(static_cast<size_t>(ma_num));
                double margin_x = ma_margin * 9.0 / 16.0;
                std::vector<Value> angle_formats;
                for (const auto& fmt : formats) {
                    auto vc = jstr(fmt, "vcodec");
                    if (vc && *vc == "none") continue;
                    auto height = jint_opt(jget(fmt, "height"));
                    auto fid = jstr(fmt, "format_id");
                    if (!fid) continue;
                    for (size_t ai = 0; ai < areas.size(); ++ai) {
                        const auto& a = areas[ai];
                        double x = a[0], y = a[1], w = a[2], h = a[3];
                        double u = static_cast<double>(*unit);
                        std::string crop = "crop=trunc((iw*" + g_fmt(w) + "/" + g_fmt(u) + "-" +
                            g_fmt(margin_x * 2) + ")/2)*2:trunc((ih*" + g_fmt(h) + "/" + g_fmt(u) + "-" +
                            g_fmt(ma_margin * 2) + ")/2)*2:trunc(iw*" + g_fmt(x) + "/" + g_fmt(u) + "+" +
                            g_fmt(margin_x) + "):trunc(ih*" + g_fmt(y) + "/" + g_fmt(u) + "+" +
                            g_fmt(ma_margin) + ")";
                        Value af = fmt.deep_copy();
                        Value dopts = Value::object({});
                        Value fargs = Value::array({});
                        fargs.as_array().push_back(Value("-vf"));
                        fargs.as_array().push_back(Value(crop));
                        fargs.as_array().push_back(Value("-c:v"));
                        fargs.as_array().push_back(Value("libx264"));
                        fargs.as_array().push_back(Value("-c:a"));
                        fargs.as_array().push_back(Value("copy"));
                        dopts.set("ffmpeg_args_out", fargs);
                        af.set("downloader_options", dopts);
                        af.set("format_id", Value(*fid + "-angle" + std::to_string(ai + 1)));
                        if (height) {
                            double nh = std::floor((*height * h / u - ma_margin * 2) / 2) * 2;
                            af.set("height", Value(nh));
                        }
                        af.set("protocol", Value("m3u8"));
                        af.set("source_preference", Value(static_cast<double>(-(static_cast<long long>(ai) + 1))));
                        angle_formats.push_back(af);
                    }
                }
                formats = angle_formats;
            }
        }
    }
    std::string detail;
    {
        auto detail_url_v = traverse_obj(
            Value(*webpage),
            TravPath{
                TravKey::transform(find_element(std::nullopt, std::nullopt, "linkTxt",
                                                std::nullopt, std::nullopt, false, false)),
                // NOTE: the shared get_element_by_class matches a single
                // whitespace-separated token only, so 'd-flex' (not the
                // two-token 'd-flex align-items-center') is used here.
                TravKey::transform(find_element(std::nullopt, std::nullopt, "d-flex",
                                                std::nullopt, std::nullopt, true, false)),
                TravKey::transform([](const Value& v) -> std::optional<Value> {
                    if (!v.is_string()) return std::nullopt;
                    return extract_attributes(v.as_string());
                }),
                TravKey::str_key("href"),
                TravKey::transform([](const Value& v) -> std::optional<Value> {
                    if (!v.is_string()) return std::nullopt;
                    auto u = urljoin("https://www.zan-live.com/", v.as_string());
                    if (!u) return std::nullopt;
                    return Value(*u);
                }),
            });
        if (detail_url_v.is_string()) {
            auto d = ctx.webpage(detail_url_v.as_string(), video_id, false);
            if (d) detail = *d;
        }
    }
    Value out = Value::object({});
    out.set("id", Value(*video_id));
    {
        auto t = og_title(ctx, *webpage);
        if (t) {
            auto c = clean_html(*t);
            if (c && !c->empty()) out.set("alt_title", Value(*c));
        }
    }
    out.set("formats", [&] {
        Value a = Value::array({});
        for (auto& f : formats) a.as_array().push_back(f);
        return a;
    }());
    out.set("is_live", Value(is_live));
    if (release_timestamp) out.set("release_timestamp", Value(static_cast<double>(*release_timestamp)));
    auto thumb = og_thumb(ctx, detail);
    if (thumb) out.set("thumbnail", Value(*thumb));
    {
        auto t = og_title(ctx, detail);
        if (t) {
            auto c = clean_html(*t);
            if (c && !c->empty()) out.set("title", Value(*c));
        }
    }
    {
        auto d1 = get_element_by_class("p-eventinfo__detail", detail);
        if (d1) {
            auto d2 = get_element_by_class("groupDetail", *d1);
            if (d2) {
                auto c = clean_html(*d2);
                if (c && !c->empty()) out.set("description", Value(*c));
            }
        }
    }
    return out;
IE_END

// ---- yandexmusic.py ----
// NOTE: _download_webpage_handle's captcha detection is not ported: the
// port never downloads webpages here (all API calls go through
// ctx.json). _handle_error reproduces the API error/captcha behaviour.
class YandexMusicBaseIE : public InfoExtractor {
public:
    // Never registered; only a helper container for the concrete classes.
    std::string ie_key() const override { return "YandexMusicBase"; }
    std::string valid_url() const override { return ""; }
    Value real_extract(const std::string&, ExtractContext&) override {
        throw ExtractorError("YandexMusicBaseIE is not directly usable");
    }
    virtual Value call_api(ExtractContext& ctx, const std::string& ep, const std::string& tld,
                           const std::string& url, const std::optional<std::string>& item_id,
                           const std::optional<std::string>& note,
                           const std::map<std::string, std::string>& query = {}) {
        auto r = ctx.json("https://music.yandex." + tld + "/handlers/" + ep + ".jsx", item_id, false, note,
                          query,
                          {{"Referer", url},
                           {"X-Requested-With", "XMLHttpRequest"},
                           {"X-Retpath-Y", url}});
        if (!r) throw ExtractorError("Unable to download API data", false, "", item_id);
        handle_error(*r);
        return *r;
    }
    static void handle_error(const Value& response) {
        if (!response.is_object()) return;
        const Value* err = jget(response, "error");
        if (err && err->is_string() && !err->as_string().empty())
            throw ExtractorError(err->as_string(), true, "", std::nullopt);
        auto type = jstr(response, "type");
        if ((type && *type == "captcha") || jget(response, "captcha"))
            throw ExtractorError("Yandex Music said: captcha required", true, "", std::nullopt);
    }
    static std::string extract_artist_name(const Value& artist) {
        const Value* decomp = jget(artist, "decomposed");
        if (!decomp || !decomp->is_array()) return jstr(artist, "name").value_or("");
        std::string out;
        const Value* name_v = jget(artist, "name");
        if (name_v && name_v->is_string()) out += name_v->as_string();
        for (const auto& el : decomp->as_array()) {
            if (el.is_string()) out += el.as_string();
            else if (el.is_object()) {
                auto n = jstr(el, "name");
                if (n) out += *n;
            }
        }
        return out;
    }
    static std::optional<std::string> extract_artists(const Value& artists) {
        if (!artists.is_array()) return std::nullopt;
        std::vector<std::optional<std::string>> names;
        for (const auto& a : artists.as_array()) {
            if (!a.is_object() || !jget(a, "name")) continue;
            names.push_back(extract_artist_name(a));
        }
        if (names.empty()) return std::nullopt;
        return join_nonempty(names, ", ");
    }
    Value extract_tracks(ExtractContext& ctx, const Value& source, const std::string& item_id,
                         const std::string& url, const std::string& tld) {
        std::vector<Value> tracks;
        const Value* t = jget(source, "tracks");
        if (t && t->is_array()) tracks = t->as_array();
        const Value* tids = jget(source, "trackIds");
        if (tids && tids->is_array()) {
            std::vector<std::string> track_ids;
            for (const auto& idv : tids->as_array()) {
                auto n = jint_opt(&idv);
                if (n) track_ids.push_back(std::to_string(*n));
                else if (idv.is_string()) track_ids.push_back(idv.as_string());
            }
            std::set<std::string> present;
            for (const auto& tr : tracks) {
                auto idv = jget(tr, "id");
                if (!idv) continue;
                auto n = jint_opt(idv);
                if (n) present.insert(std::to_string(*n));
                else if (idv->is_string()) present.insert(idv->as_string());
            }
            std::vector<std::string> missing;
            for (const auto& id : track_ids) {
                if (!present.count(id)) missing.push_back(id);
            }
            for (size_t off = 0; off < missing.size(); off += 250) {
                size_t end = std::min(missing.size(), off + 250);
                std::string entries;
                for (size_t i = off; i < end; ++i) {
                    if (!entries.empty()) entries += ",";
                    entries += missing[i];
                }
                auto resp = call_api(ctx, "track-entries", tld, url, item_id, std::nullopt,
                                     {{"entries", entries},
                                      {"lang", tld},
                                      {"external-domain", "music.yandex." + tld},
                                      {"overembed", "false"},
                                      {"strict", "true"}});
                if (resp.is_array()) {
                    for (const auto& tr : resp.as_array()) tracks.push_back(tr);
                }
            }
        }
        return build_playlist_entries(tracks);
    }
    static Value build_playlist_entries(const std::vector<Value>& tracks) {
        Value entries = Value::array({});
        for (const auto& track : tracks) {
            if (!track.is_object()) continue;
            auto tid = jint_opt(jget(track, "id"));
            if (!tid) tid = jint_opt(jget(track, "realId"));
            if (!tid) continue;
            const Value* albums = jget(track, "albums");
            if (!albums || !albums->is_array() || albums->as_array().empty()) continue;
            const Value& album0 = albums->as_array()[0];
            if (!album0.is_object()) continue;
            auto album_id = jint_opt(jget(album0, "id"));
            if (!album_id) continue;
            Value entry = url_result("http://music.yandex.ru/album/" + std::to_string(*album_id) +
                                         "/track/" + std::to_string(*tid),
                                     "YandexMusicTrack", std::nullopt);
            entry.set("id", Value(static_cast<double>(*tid)));
            entries.as_array().push_back(entry);
        }
        return entries;
    }
};

IE_CLASS(YandexMusicTrackIE, "YandexMusicTrack",
         R"RE(https?://music\.yandex\.(?:ru|com|by|kz|ua)/album/(?P<album_id>[0-9]+)/track/(?P<track_id>[0-9]+))RE")
    auto m = match_valid_url(url).first;
    std::string tld = rx_opt(ctx, {R"(https?://music\.yandex\.(\w+)/album/)"}, url, "tld").value_or("ru");
    std::string album_id = m.count("album_id") ? m["album_id"] : "";
    std::string track_id = m.count("track_id") ? m["track_id"] : "";
    YandexMusicBaseIE base;
    auto data = base.call_api(ctx, "track", tld, url, track_id, std::nullopt,
                              {{"track", track_id + ":" + album_id}});
    const Value* track = jget(data, "track");
    if (!track || !track->is_object()) throw ExtractorError("Unable to extract track data", false, "", track_id);
    auto download_data = ctx.json(
        "https://music.yandex.ru/api/v2.1/handlers/track/" + track_id + ":" + album_id +
            "/web-album_track-track-track-main/download/m",
        track_id, true, std::nullopt, {{"hq", "1"}},
        {{"Referer", url},
         {"X-Requested-With", "XMLHttpRequest"},
         {"X-Retpath-Y", url}});
    if (!download_data || !download_data->is_object())
        throw ExtractorError("Unable to extract download data", false, "", track_id);
    auto track_title = jstr(*track, "title").value_or("");
    auto version = jstr(*track, "version");
    if (version) track_title += " (" + *version + ")";
    Value out = Value::object({});
    out.set("id", Value(track_id));
    out.set("ext", Value("mp3"));
    {
        std::string src = jstr(*download_data, "src").value_or("");
        auto dd = ctx.json(src, track_id, true, std::nullopt, {{"format", "json"}},
                           {{"Referer", url},
                            {"X-Requested-With", "XMLHttpRequest"},
                            {"X-Retpath-Y", url}});
        if (!dd) throw ExtractorError("Unable to download track data", false, "", track_id);
        auto path = jstr(*dd, "path").value_or("");
        auto host = jstr(*dd, "host").value_or("");
        auto s = jstr(*dd, "s").value_or("");
        auto ts = jstr(*dd, "ts").value_or("");
        std::string key = md5_hex("XGRlBW9FXlekgbPrRHuSiA" + (path.empty() ? path : path.substr(1)) + s);
        out.set("url", Value("http://" + host + "/get-mp3/" + key + "/" + ts + path + "?track-id=" + track_id));
    }
    auto filesize = jint_opt(jget(*track, "fileSize"));
    if (filesize) out.set("filesize", Value(static_cast<double>(*filesize)));
    auto dur = jint_opt(jget(*track, "durationMs"));
    if (dur) out.set("duration", Value(static_cast<double>(*dur) / 1000.0));
    {
        const Value* albums = jget(*track, "albums");
        if (albums && albums->is_array() && !albums->as_array().empty()) {
            const Value& album0 = albums->as_array()[0];
            if (album0.is_object()) {
                auto cover = jstr(album0, "coverUri");
                if (cover) {
                    std::string thumb = *cover;
                    size_t p = 0;
                    while ((p = thumb.find("%%", p)) != std::string::npos) thumb.replace(p, 2, "orig");
                    if (thumb.rfind("http", 0) != 0) thumb = "http://" + thumb;
                    out.set("thumbnail", Value(thumb));
                }
            }
        }
    }
    out.set("track", Value(track_title));
    auto acodec = jstr(*download_data, "codec");
    if (acodec) out.set("acodec", Value(*acodec));
    auto abr = jint_opt(jget(*download_data, "bitrate"));
    if (abr) out.set("abr", Value(static_cast<double>(*abr)));
    const Value* albums = jget(*track, "albums");
    if (albums && albums->is_array() && !albums->as_array().empty()) {
        const Value& album = albums->as_array()[0];
        if (album.is_object()) {
            auto at = jstr(album, "title");
            if (at) out.set("album", Value(*at));
            const Value* aartists = jget(album, "artists");
            if (aartists) {
                auto aa = YandexMusicBaseIE::extract_artists(*aartists);
                if (aa) out.set("album_artist", Value(*aa));
            }
            auto year = jint_opt(jget(album, "year"));
            if (year) out.set("release_year", Value(static_cast<double>(*year)));
            auto genre = jstr(album, "genre");
            if (genre) out.set("genre", Value(*genre));
            const Value* tp = jget(album, "trackPosition");
            if (tp) {
                auto disc = jint_opt(jget(*tp, "volume"));
                if (disc) out.set("disc_number", Value(static_cast<double>(*disc)));
                auto idx = jint_opt(jget(*tp, "index"));
                if (idx) out.set("track_number", Value(static_cast<double>(*idx)));
            }
        }
    }
    const Value* artists = jget(*track, "artists");
    auto track_artist = artists ? YandexMusicBaseIE::extract_artists(*artists) : std::nullopt;
    if (track_artist) {
        out.set("artist", Value(*track_artist));
        out.set("title", Value(*track_artist + " - " + track_title));
    } else {
        out.set("title", Value(track_title));
    }
    return out;
IE_END

IE_CLASS(YandexMusicAlbumIE, "YandexMusicAlbum",
         R"RE(https?://music\.yandex\.(?:ru|com|by|kz|ua)/album/(?P<album_id>[0-9]+)(?:[?#]|$))RE")
    auto m = match_valid_url(url).first;
    std::string tld = rx_opt(ctx, {R"(https?://music\.yandex\.(\w+)/album/)"}, url, "tld").value_or("ru");
    std::string album_id = m.count("album_id") ? m["album_id"] : "";
    YandexMusicBaseIE base;
    auto album = base.call_api(ctx, "album", tld, url, album_id, std::nullopt,
                               {{"album", album_id}});
    if (!album.is_object()) throw ExtractorError("Unable to extract album data", false, "", album_id);
    std::vector<Value> entries_vec;
    const Value* volumes = jget(album, "volumes");
    if (volumes && volumes->is_array()) {
        for (const auto& vol : volumes->as_array()) {
            if (!vol.is_array()) continue;
            for (const auto& tr : vol.as_array()) entries_vec.push_back(tr);
        }
    }
    auto entries = YandexMusicBaseIE::build_playlist_entries(entries_vec);
    std::string title = jstr(album, "title").value_or("");
    const Value* artists = jget(album, "artists");
    if (artists && artists->is_array() && !artists->as_array().empty()) {
        auto first = jstr(artists->as_array()[0], "name");
        if (first) title = *first + " - " + title;
    }
    auto year = jint_opt(jget(album, "year"));
    if (year) title += " (" + std::to_string(*year) + ")";
    return playlist_result(entries, album_id, title);
IE_END

IE_CLASS(YandexMusicPlaylistIE, "YandexMusicPlaylist",
         R"RE(https?://music\.yandex\.(?:ru|com|by|kz|ua)/users/(?P<user_id>[^/]+)/playlists/(?P<playlist_id>[0-9]+))RE")
    auto m = match_valid_url(url).first;
    std::string tld = rx_opt(ctx, {R"(https?://music\.yandex\.(\w+)/users/)"}, url, "tld").value_or("ru");
    std::string user_id = m.count("user_id") ? m["user_id"] : "";
    std::string playlist_id = m.count("playlist_id") ? m["playlist_id"] : "";
    YandexMusicBaseIE base;
    auto data = base.call_api(ctx, "playlist", tld, url, playlist_id, std::nullopt,
                              {{"owner", user_id},
                               {"kinds", playlist_id},
                               {"light", "true"},
                               {"lang", tld},
                               {"external-domain", "music.yandex." + tld},
                               {"overembed", "false"}});
    const Value* playlist = jget(data, "playlist");
    if (!playlist || !playlist->is_object())
        throw ExtractorError("Unable to extract playlist data", false, "", playlist_id);
    auto entries = base.extract_tracks(ctx, *playlist, playlist_id, url, tld);
    auto title = jstr(*playlist, "title");
    auto description = jstr(*playlist, "description");
    return playlist_result(entries, playlist_id, title, description);
IE_END

IE_CLASS(YandexMusicArtistTracksIE, "YandexMusicArtistTracks",
         R"RE(https?://music\.yandex\.(?:ru|com|by|kz|ua)/artist/(?P<artist_id>[0-9]+)/tracks)RE")
    auto m = match_valid_url(url).first;
    std::string tld = rx_opt(ctx, {R"(https?://music\.yandex\.(\w+)/artist/)"}, url, "tld").value_or("ru");
    std::string artist_id = m.count("artist_id") ? m["artist_id"] : "";
    YandexMusicBaseIE base;
    auto data = base.call_api(ctx, "artist", tld, url, artist_id, std::nullopt,
                              {{"artist", artist_id},
                               {"what", "tracks"},
                               {"sort", ""},
                               {"dir", ""},
                               {"period", ""},
                               {"lang", tld},
                               {"external-domain", "music.yandex." + tld},
                               {"overembed", "false"}});
    const Value* artist = jget(data, "artist");
    if (!artist) throw ExtractorError("Unable to extract artist data", false, "", artist_id);
    auto entries = base.extract_tracks(ctx, data, artist_id, url, tld);
    std::string name = jstr(*artist, "name").value_or(artist_id);
    return playlist_result(entries, artist_id, name + " - Треки");
IE_END

IE_CLASS(YandexMusicArtistAlbumsIE, "YandexMusicArtistAlbums",
         R"RE(https?://music\.yandex\.(?:ru|com|by|kz|ua)/artist/(?P<artist_id>[0-9]+)/albums)RE")
    auto m = match_valid_url(url).first;
    std::string tld = rx_opt(ctx, {R"(https?://music\.yandex\.(\w+)/artist/)"}, url, "tld").value_or("ru");
    std::string artist_id = m.count("artist_id") ? m["artist_id"] : "";
    YandexMusicBaseIE base;
    auto data = base.call_api(ctx, "artist", tld, url, artist_id, std::nullopt,
                              {{"artist", artist_id},
                               {"what", "albums"},
                               {"sort", "year"},
                               {"dir", ""},
                               {"period", ""},
                               {"lang", tld},
                               {"external-domain", "music.yandex." + tld},
                               {"overembed", "false"}});
    const Value* artist = jget(data, "artist");
    if (!artist) throw ExtractorError("Unable to extract artist data", false, "", artist_id);
    Value entries = Value::array({});
    const Value* albums = jget(data, "albums");
    if (albums && albums->is_array()) {
        for (const auto& al : albums->as_array()) {
            if (!al.is_object()) continue;
            auto aid = jint_opt(jget(al, "id"));
            if (!aid) continue;
            Value entry = url_result("http://music.yandex.ru/album/" + std::to_string(*aid),
                                     "YandexMusicAlbum", std::nullopt);
            entry.set("id", Value(static_cast<double>(*aid)));
            entries.as_array().push_back(entry);
        }
    }
    std::string name = jstr(*artist, "name").value_or(artist_id);
    return playlist_result(entries, artist_id, name + " - Альбомы");
IE_END

// ---- zingmp3.py ----
// NOTE: _real_initialize's cookie-update request is skipped: the injected
// fetcher has no cookie jar. The signed API URL (SHA-256 + HMAC-SHA512)
// is reproduced exactly, including the `ctime=1` parameter.
class ZingMp3BaseIE : public InfoExtractor {
public:
    // Never registered; only a helper container for the concrete classes.
    std::string ie_key() const override { return "ZingMp3Base"; }
    std::string valid_url() const override { return ""; }
    Value real_extract(const std::string&, ExtractContext&) override {
        throw ExtractorError("ZingMp3BaseIE is not directly usable");
    }
    static const std::map<std::string, std::string>& api_slugs() {
        static const std::map<std::string, std::string> kSlugs = {
            {"bai-hat", "/api/v2/page/get/song"},
            {"embed", "/api/v2/page/get/song"},
            {"video-clip", "/api/v2/page/get/video"},
            {"lyric", "/api/v2/lyric/get/lyric"},
            {"song-streaming", "/api/v2/song/get/streaming"},
            {"liveradio", "/api/v2/livestream/get/info"},
            {"eps", "/api/v2/page/get/podcast-episode"},
            {"episode-streaming", "/api/v2/podcast/episode/get/streaming"},
            {"playlist", "/api/v2/page/get/playlist"},
            {"album", "/api/v2/page/get/playlist"},
            {"pgr", "/api/v2/page/get/podcast-program"},
            {"pgr-list", "/api/v2/podcast/episode/get/list"},
            {"cgr", "/api/v2/page/get/podcast-category"},
            {"cgr-list", "/api/v2/podcast/program/get/list-by-cate"},
            {"cgrs", "/api/v2/page/get/podcast-categories"},
            {"zing-chart", "/api/v2/page/get/chart-home"},
            {"zing-chart-tuan", "/api/v2/page/get/week-chart"},
            {"moi-phat-hanh", "/api/v2/page/get/newrelease-chart"},
            {"the-loai-video", "/api/v2/video/get/list"},
            {"info-artist", "/api/v2/page/get/artist"},
            {"user-list-song", "/api/v2/song/get/list"},
            {"user-list-video", "/api/v2/video/get/list"},
            {"hub", "/api/v2/page/get/hub-detail"},
            {"new-release", "/api/v2/chart/get/new-release"},
            {"top100", "/api/v2/page/get/top-100"},
            {"podcast-new", "/api/v2/podcast/program/get/list-by-type"},
            {"top-podcast", "/api/v2/podcast/program/get/top-episode"},
        };
        return kSlugs;
    }
    static std::string api_url(const std::string& url_type,
                               std::map<std::string, std::string> params) {
        auto it = api_slugs().find(url_type);
        if (it == api_slugs().end())
            throw ExtractorError("Unknown ZingMp3 API slug: " + url_type);
        params["ctime"] = "1";
        std::vector<std::pair<std::string, std::string>> sorted_params(params.begin(), params.end());
        std::sort(sorted_params.begin(), sorted_params.end());
        std::string joined;
        for (const auto& kv : sorted_params) joined += kv.first + "=" + kv.second;
        std::string sha = sha256_hex(joined);
        std::string sig = hmac_sha512_hex("acOrvUS15XRW2o9JksiK1KgQ6Vbds8ZW", it->second + sha);
        std::string query;
        for (const auto& kv : params) {
            if (!query.empty()) query += "&";
            query += url_quote_plus(kv.first) + "=" + url_quote_plus(kv.second);
        }
        query += "&apiKey=X5BM3w8N7MKozC0B85o4KMlzLZKhV00y&sig=" + sig;
        return "https://zingmp3.vn" + it->second + "?" + query;
    }
    // Returns the API response's `data` field, or {} when missing/falsy.
    Value call_api(ExtractContext& ctx, const std::string& url_type,
                   std::map<std::string, std::string> params,
                   const std::optional<std::string>& display_id = std::nullopt,
                   const std::map<std::string, std::string>& extra_query = {},
                   bool fatal = true) {
        std::string id = display_id.value_or(params.count("id") ? params["id"] : "");
        auto resp = ctx.json(api_url(url_type, params), id, fatal, std::nullopt, extra_query);
        if (!resp) return Value::object({});
        const Value* data = jget(*resp, "data");
        if (!data || !data->truthy()) return Value::object({});
        return *data;
    }
    static Value parse_items(const Value& items) {
        Value entries = Value::array({});
        if (!items.is_array()) return entries;
        for (const auto& item : items.as_array()) {
            if (!item.is_object()) continue;
            auto link = jstr(item, "link");
            if (!link) continue;
            auto u = urljoin("https://zingmp3.vn", *link);
            if (u) entries.as_array().push_back(url_result(*u));
        }
        return entries;
    }
    // Python _paged_list: fetch_page(page) returns one page's data dict.
    static Value paged_list(ExtractContext& ctx, const std::function<Value(int)>& fetch_page) {
        Value entries = Value::array({});
        long long count = 0;
        for (int page = 1;; ++page) {
            Value data = fetch_page(page);
            const Value* items = jget(data, "items");
            Value page_entries = items ? parse_items(*items) : Value::array({});
            long long n = static_cast<long long>(page_entries.as_array().size());
            for (auto& e : page_entries.as_array()) entries.as_array().push_back(e);
            count += n;
            const Value* has_more = jget(data, "hasMore");
            if (!has_more || !has_more->is_bool() || !has_more->as_bool()) break;
            auto total = jint_opt(jget(data, "total"));
            if (total && count > *total) break;
        }
        return entries;
    }
};

IE_CLASS(ZingMp3IE, "ZingMp3",
         R"RE(https?://(?:mp3\.zing|zingmp3)\.vn/(?P<type>(?:bai-hat|video-clip|embed|eps))/[^/?#]+/(?P<id>\w+)(?:\.html|\?))RE")
    auto m = match_valid_url(url).first;
    std::string song_id = m.count("id") ? m["id"] : "";
    std::string url_type = m.count("type") ? m["type"] : "";
    ZingMp3BaseIE base;
    Value item = base.call_api(ctx, url_type, {{"id", song_id}});
    auto item_id = jstr(item, "encodeId").value_or(song_id);
    Value source;
    if (url_type == "video-clip") {
        const Value* streaming = jget(item, "streaming");
        source = streaming ? streaming->deep_copy() : Value::object({});
        auto resp = ctx.json("http://api.mp3.zing.vn/api/mobile/video/getvideoinfo", item_id, true,
                             std::nullopt,
                             {{"requestdata", Value::object({{"id", Value(item_id)}}).dump()}});
        if (resp) {
            const Value* src = jget(*resp, "source");
            if (src) source.set("mp4", *src);
        }
    } else if (url_type == "eps") {
        source = base.call_api(ctx, "episode-streaming", {{"id", item_id}});
    } else {
        source = base.call_api(ctx, "song-streaming", {{"id", item_id}});
    }
    Value formats = Value::array({});
    if (source.is_object()) {
        for (const auto& kv : source.as_object()) {
            const std::string& k = kv.first;
            const Value& v = kv.second;
            if (!v.truthy() || (v.is_string() && v.as_string() == "VIP")) continue;
            if (k != "mp4" && k != "hls") {
                Value f = Value::object({});
                f.set("ext", Value("mp3"));
                f.set("format_id", Value(k));
                auto tbr = int_or_none(k);
                if (tbr) f.set("tbr", Value(static_cast<double>(*tbr)));
                if (v.is_string()) f.set("url", Value(proto_relative_url(v.as_string())));
                f.set("vcodec", Value("none"));
                formats.as_array().push_back(f);
                continue;
            }
            if (!v.is_object()) continue;
            for (const auto& rv : v.as_object()) {
                const std::string& res = rv.first;
                const Value& video_url = rv.second;
                if (!video_url.is_string() || video_url.as_string().empty()) continue;
                if (k == "hls") {
                    M3u8Opts o;
                    o.ext = "mp4";
                    o.m3u8_id = "hls";
                    o.fatal = false;
                    auto p = ctx.m3u8_formats_and_subtitles(video_url.as_string(), item_id, o);
                    for (auto& f : p.first) formats.as_array().push_back(f);
                    continue;
                }
                Value f = Value::object({});
                f.set("format_id", Value("mp4-" + res));
                f.set("url", Value(video_url.as_string()));
                auto h = int_or_none(res);
                if (h) f.set("height", Value(static_cast<double>(*h)));
                formats.as_array().push_back(f);
            }
        }
    }
    if (formats.as_array().empty()) {
        auto msg = jstr(item, "msg");
        if (msg && *msg == "Sorry, this content is not available in your country.")
            throw GeoRestrictedError("This content is not available in your country.", {"VN"});
        throw ExtractorError("The song is only for VIP accounts.", true, "", song_id);
    }
    std::optional<std::string> lyric = jstr(item, "lyric");
    if (!lyric) {
        auto lr = base.call_api(ctx, "lyric", {{"id", item_id}}, std::nullopt, {}, false);
        lyric = jstr(lr, "file");
    }
    Value out = Value::object({});
    out.set("id", Value(item_id));
    auto title = jstr(item, "title");
    if (!title) title = jstr(item, "alias");
    if (title) out.set("title", Value(*title));
    auto thumb = jstr(item, "thumbnail");
    if (!thumb) thumb = jstr(item, "thumbnailM");
    if (thumb) out.set("thumbnail", Value(*thumb));
    auto dur = jint_opt(jget(item, "duration"));
    if (dur) out.set("duration", Value(static_cast<double>(*dur)));
    if (title) out.set("track", Value(*title));
    std::optional<std::string> artist = jstr(item, "artistsNames");
    if (!artist) artist = jstr(item, "artists_names");
    if (!artist) {
        const Value* artists = jget(item, "artists");
        if (artists && artists->is_array() && !artists->as_array().empty())
            artist = jstr(artists->as_array()[0], "name");
    }
    if (artist) out.set("artist", Value(*artist));
    std::optional<std::string> album;
    {
        const Value* al = jget(item, "album");
        if (al && al->is_object()) {
            album = jstr(*al, "name");
            if (!album) album = jstr(*al, "title");
        }
        if (!album) {
            const Value* genres = jget(item, "genres");
            if (genres && genres->is_array() && !genres->as_array().empty())
                album = jstr(genres->as_array()[0], "name");
        }
    }
    if (album) out.set("album", Value(*album));
    std::optional<std::string> album_artist;
    {
        const Value* al = jget(item, "album");
        if (al && al->is_object()) {
            album_artist = jstr(*al, "artistsNames");
            if (!album_artist) album_artist = jstr(*al, "artists_names");
        }
        if (!album_artist) {
            const Value* artists = jget(item, "artists");
            if (artists && artists->is_array() && !artists->as_array().empty())
                album_artist = jstr(artists->as_array()[0], "name");
        }
    }
    if (album_artist) out.set("album_artist", Value(*album_artist));
    out.set("formats", formats);
    if (lyric) {
        Value subs = Value::object({});
        Value origin = Value::array({});
        Value entry = Value::object({});
        entry.set("url", Value(*lyric));
        origin.as_array().push_back(entry);
        subs.set("origin", origin);
        out.set("subtitles", subs);
    } else {
        out.set("subtitles", Value());
    }
    return out;
IE_END

IE_CLASS(ZingMp3AlbumIE, "ZingMp3Album",
         R"RE(https?://(?:mp3\.zing|zingmp3)\.vn/(?P<type>(?:album|playlist))/[^/?#]+/(?P<id>\w+)(?:\.html|\?))RE")
    auto m = match_valid_url(url).first;
    std::string song_id = m.count("id") ? m["id"] : "";
    std::string url_type = m.count("type") ? m["type"] : "";
    ZingMp3BaseIE base;
    Value data = base.call_api(ctx, url_type, {{"id", song_id}});
    const Value* song = jget(data, "song");
    Value entries = Value::array({});
    if (song) {
        const Value* items = jget(*song, "items");
        if (items) entries = ZingMp3BaseIE::parse_items(*items);
    }
    auto pid = jstr(data, "id");
    if (!pid) pid = jstr(data, "encodeId");
    auto title = jstr(data, "name");
    if (!title) title = jstr(data, "title");
    return playlist_result(entries, pid, title);
IE_END

IE_CLASS(ZingMp3ChartHomeIE, "ZingMp3ChartHome",
         R"RE(https?://(?:mp3\.zing|zingmp3)\.vn/(?P<id>(?:zing-chart|moi-phat-hanh|top100|podcast-discover))/?(?:[#?]|$))RE")
    auto url_type = match_id(url);
    if (!url_type) throw ExtractorError("Unable to extract chart id", false, "", std::nullopt);
    std::map<std::string, std::string> params = {{"id", *url_type}};
    if (*url_type == "podcast-discover") params["type"] = "discover";
    ZingMp3BaseIE base;
    Value data = base.call_api(ctx, *url_type, params);
    std::vector<Value> items;
    if (*url_type == "top100") {
        if (data.is_object()) {
            for (const auto& kv : data.as_object()) {
                if (!kv.second.is_object()) continue;
                const Value* it = jget(kv.second, "items");
                if (it && it->is_array()) {
                    for (const auto& e : it->as_array()) {
                        if (e.is_object()) items.push_back(e);
                    }
                }
            }
        }
    } else if (*url_type == "zing-chart") {
        const Value* rt = jget(data, "RTChart");
        if (rt) {
            const Value* it = jget(*rt, "items");
            if (it && it->is_array()) {
                for (const auto& e : it->as_array()) {
                    if (e.is_object()) items.push_back(e);
                }
            }
        }
    } else {
        const Value* it = jget(data, "items");
        if (it && it->is_array()) {
            for (const auto& e : it->as_array()) {
                if (e.is_object()) items.push_back(e);
            }
        }
    }
    Value items_v = Value::array({});
    for (auto& e : items) items_v.as_array().push_back(e);
    return playlist_result(ZingMp3BaseIE::parse_items(items_v), url_type);
IE_END

IE_CLASS(ZingMp3WeekChartIE, "ZingMp3WeekChart",
         R"RE(https?://(?:mp3\.zing|zingmp3)\.vn/(?P<type>(?:zing-chart-tuan))/[^/?#]+/(?P<id>\w+)(?:\.html|\?))RE")
    auto m = match_valid_url(url).first;
    std::string song_id = m.count("id") ? m["id"] : "";
    std::string url_type = m.count("type") ? m["type"] : "";
    ZingMp3BaseIE base;
    Value data = base.call_api(ctx, url_type, {{"id", song_id}});
    const Value* items = jget(data, "items");
    Value entries = items ? ZingMp3BaseIE::parse_items(*items) : Value::array({});
    auto country = jstr(data, "country").value_or("");
    return playlist_result(entries, song_id, "zing-chart-" + country);
IE_END

IE_CLASS(ZingMp3ChartMusicVideoIE, "ZingMp3ChartMusicVideo",
         R"RE(https?://(?:mp3\.zing|zingmp3)\.vn/(?P<type>the-loai-video)/(?P<regions>[^/]+)/(?P<id>[^\.]+))RE")
    auto m = match_valid_url(url).first;
    std::string song_id = m.count("id") ? m["id"] : "";
    std::string regions = m.count("regions") ? m["regions"] : "";
    std::string url_type = m.count("type") ? m["type"] : "";
    ZingMp3BaseIE base;
    Value entries = ZingMp3BaseIE::paged_list(ctx, [&](int page) {
        return base.call_api(ctx, url_type,
                             {{"id", song_id},
                              {"type", "genre"},
                              {"page", std::to_string(page)},
                              {"count", "50"}});
    });
    return playlist_result(entries, song_id, url_type + "_" + regions);
IE_END

IE_CLASS(ZingMp3UserIE, "ZingMp3User",
         R"RE(https?://(?:mp3\.zing|zingmp3)\.vn/(?P<user>[^/]+)/(?P<type>bai-hat|single|album|video|song)/?(?:[?#]|$))RE")
    auto m = match_valid_url(url).first;
    std::string alias = m.count("user") ? m["user"] : "";
    std::string url_type = m.count("type") ? m["type"] : "bai-hat";
    ZingMp3BaseIE base;
    Value user_info = base.call_api(ctx, "info-artist", {}, alias, {{"alias", alias}});
    if (alias == "new-release" && (url_type == "song" || url_type == "album")) {
        std::string nid = alias + "-" + url_type;
        Value data = base.call_api(ctx, "new-release", {{"type", url_type}}, nid);
        return playlist_result(ZingMp3BaseIE::parse_items(data), nid);
    }
    Value entries;
    if (url_type == "bai-hat" || url_type == "video") {
        auto user_id = jstr(user_info, "id").value_or("");
        entries = ZingMp3BaseIE::paged_list(ctx, [&](int page) {
            std::string api_type = url_type == "bai-hat" ? "user-list-song" : "user-list-video";
            return base.call_api(ctx, api_type,
                                 {{"id", user_id},
                                  {"type", "artist"},
                                  {"page", std::to_string(page)},
                                  {"count", "50"}});
        });
    } else {
        std::string section_id = url_type == "album" ? "aAlbum" : "aSingle";
        Value items = Value::array({});
        const Value* sections = jget(user_info, "sections");
        if (sections && sections->is_array()) {
            for (const auto& sec : sections->as_array()) {
                if (!sec.is_object()) continue;
                auto sid = jstr(sec, "sectionId");
                if (!sid || *sid != section_id) continue;
                const Value* it = jget(sec, "items");
                if (it && it->is_array()) {
                    for (const auto& e : it->as_array()) items.as_array().push_back(e);
                }
            }
        }
        entries = ZingMp3BaseIE::parse_items(items);
    }
    auto name = jstr(user_info, "name");
    auto bio = jstr(user_info, "biography");
    auto uid = jstr(user_info, "id");
    return playlist_result(entries, uid, join_nonempty({name.value_or(""), url_type}, " - "), bio);
IE_END

IE_CLASS(ZingMp3HubIE, "ZingMp3Hub",
         R"RE(https?://(?:mp3\.zing|zingmp3)\.vn/(?P<type>hub)/[^/?#]+/(?P<id>[^./?#]+))RE")
    auto m = match_valid_url(url).first;
    std::string song_id = m.count("id") ? m["id"] : "";
    std::string url_type = m.count("type") ? m["type"] : "";
    ZingMp3BaseIE base;
    Value hub_detail = base.call_api(ctx, url_type, {{"id", song_id}});
    Value items = Value::array({});
    const Value* sections = jget(hub_detail, "sections");
    if (sections && sections->is_array()) {
        for (const auto& sec : sections->as_array()) {
            if (!sec.is_object()) continue;
            auto sid = jstr(sec, "sectionId");
            if (!sid || *sid != "hub") continue;
            const Value* it = jget(sec, "items");
            if (it && it->is_array()) {
                for (const auto& e : it->as_array()) items.as_array().push_back(e);
            }
        }
    }
    auto title = jstr(hub_detail, "title");
    auto description = jstr(hub_detail, "description");
    return playlist_result(ZingMp3BaseIE::parse_items(items), song_id, title, description);
IE_END

IE_CLASS(ZingMp3LiveRadioIE, "ZingMp3LiveRadio",
         R"RE(https?://(?:mp3\.zing|zingmp3)\.vn/(?P<type>(?:liveradio))/(?P<id>\w+)(?:\.html|\?))RE")
    auto m = match_valid_url(url).first;
    std::string live_radio_id = m.count("id") ? m["id"] : "";
    std::string url_type = m.count("type") ? m["type"] : "";
    ZingMp3BaseIE base;
    Value info = base.call_api(ctx, url_type, {{"id", live_radio_id}});
    auto manifest_url = jstr(info, "streaming");
    if (!manifest_url) throw ExtractorError("This radio is offline.", true, "", live_radio_id);
    M3u8Opts o;
    o.fatal = false;
    auto p = ctx.m3u8_formats_and_subtitles(*manifest_url, live_radio_id, o);
    Value out = Value::object({});
    out.set("id", Value(live_radio_id));
    out.set("is_live", Value(true));
    Value formats = Value::array({});
    for (auto& f : p.first) formats.as_array().push_back(f);
    out.set("formats", formats);
    out.set("subtitles", p.second);
    auto title = jstr(info, "title");
    if (title) out.set("title", Value(*title));
    std::optional<std::string> thumb;
    for (const char* k : {"thumbnail", "thumbnailM", "thumbnailV", "thumbnailH"}) {
        auto t = jstr(info, k);
        if (t) {
            auto u = url_or_none(*t);
            if (u) { thumb = u; break; }
        }
    }
    if (thumb) out.set("thumbnail", Value(*thumb));
    auto vc = jint_opt(jget(info, "activeUsers"));
    if (vc) out.set("view_count", Value(static_cast<double>(*vc)));
    auto lc = jint_opt(jget(info, "totalReaction"));
    if (lc) out.set("like_count", Value(static_cast<double>(*lc)));
    auto desc = jstr(info, "description");
    if (desc) out.set("description", Value(*desc));
    return out;
IE_END

IE_CLASS(ZingMp3PodcastEpisodeIE, "ZingMp3PodcastEpisode",
         R"RE(https?://(?:mp3\.zing|zingmp3)\.vn/(?P<type>(?:pgr|cgr))/[^/?#]+/(?P<id>\w+)(?:\.html|\?))RE")
    auto m = match_valid_url(url).first;
    std::string podcast_id = m.count("id") ? m["id"] : "";
    std::string url_type = m.count("type") ? m["type"] : "";
    ZingMp3BaseIE base;
    Value podcast_info = base.call_api(ctx, url_type, {{"id", podcast_id}});
    std::string list_type = url_type == "pgr" ? "pgr-list" : "cgr-list";
    Value entries = ZingMp3BaseIE::paged_list(ctx, [&](int page) {
        return base.call_api(ctx, list_type,
                             {{"id", podcast_id},
                              {"page", std::to_string(page)},
                              {"count", "50"}});
    });
    auto title = jstr(podcast_info, "title");
    auto description = jstr(podcast_info, "description");
    return playlist_result(entries, podcast_id, title, description);
IE_END

IE_CLASS(ZingMp3PodcastIE, "ZingMp3Podcast",
         R"RE(https?://(?:mp3\.zing|zingmp3)\.vn/(?P<id>(?:cgr|top-podcast|podcast-new))/?(?:[#?]|$))RE")
    auto url_type = match_id(url);
    if (!url_type) throw ExtractorError("Unable to extract podcast id", false, "", std::nullopt);
    std::map<std::string, std::string> params = {{"id", *url_type}};
    if (*url_type == "podcast-new") params["type"] = "new";
    ZingMp3BaseIE base;
    Value data = base.call_api(ctx, *url_type == "cgr" ? "cgrs" : *url_type, params);
    const Value* items = jget(data, "items");
    Value entries = items ? ZingMp3BaseIE::parse_items(*items) : Value::array({});
    return playlist_result(entries, url_type);
IE_END

// ---- xhamster.py ----
// NOTE: impersonate=True is ignored (the injected fetcher has no
// impersonation); the desktop URL (m. stripped) is still requested and
// its final URL is used as the Referer, like Python's urlh.url.
class XHamsterByteGenerator {
public:
    XHamsterByteGenerator(int algo_id, int32_t seed) : s_(seed) {
        switch (algo_id) {
            case 1: algo_ = 1; break;
            case 2: algo_ = 2; break;
            case 3: algo_ = 3; break;
            case 4: algo_ = 4; break;
            case 5: algo_ = 5; break;
            case 6: algo_ = 6; break;
            case 7: algo_ = 7; break;
            default: throw ExtractorError("Unknown algorithm ID \"" + std::to_string(algo_id) + "\"");
        }
    }
    int next_byte() {
        uint32_t s = static_cast<uint32_t>(s_);
        switch (algo_) {
            case 1:
                s = s * 1664525u + 1013904223u;
                s_ = static_cast<int32_t>(s);
                break;
            case 2:
                s ^= (s << 13);
                s ^= (s >> 17);
                s ^= (s << 5);
                s_ = static_cast<int32_t>(s);
                break;
            case 3:
                s = s + 0x9e3779b9u;
                s ^= (s >> 16);
                s = s * 0x85ebca77u;
                s ^= (s >> 13);
                s = s * 0xc2b2ae3du;
                s_ = static_cast<int32_t>(s);
                return static_cast<int>((s ^ (s >> 16)) & 0xFF);
            case 4:
                s = s + 0x6d2b79f5u;
                s = (s << 7) | (s >> 25);
                s = s + 0x9e3779b9u;
                s ^= (s >> 11);
                s_ = static_cast<int32_t>(s);
                return static_cast<int>((s * 0x27d4eb2du) & 0xFF);
            case 5:
                s ^= (s << 7);
                s ^= (s >> 9);
                s ^= (s << 8);
                s = s + 0xa5a5a5a5u;
                s_ = static_cast<int32_t>(s);
                break;
            case 6:
                s = s * 0x2c9277b5u + 0xac564b05u;
                s_ = static_cast<int32_t>(s);
                {
                    uint32_t s2 = s ^ (s >> 18);
                    uint32_t shift = (s >> 27) & 31u;
                    return static_cast<int>((s2 >> shift) & 0xFF);
                }
            case 7:
                s = s + 0x9e3779b9u;
                s_ = static_cast<int32_t>(s);
                {
                    uint32_t e = s ^ (s << 5);
                    e = e * 0x7feb352du;
                    e ^= (e >> 15);
                    return static_cast<int>((e * 0x846ca68bu) & 0xFF);
                }
        }
        return static_cast<int>(static_cast<uint32_t>(s_) & 0xFF);
    }

private:
    int algo_ = 1;
    int32_t s_ = 0;
};

struct XHamsterSplitUrl {
    std::string scheme, netloc, path, query, fragment;
};
static XHamsterSplitUrl xh_split_url(const std::string& u) {
    XHamsterSplitUrl r;
    std::string rest = u;
    auto f = rest.find('#');
    if (f != std::string::npos) { r.fragment = rest.substr(f + 1); rest = rest.substr(0, f); }
    auto q = rest.find('?');
    if (q != std::string::npos) { r.query = rest.substr(q + 1); rest = rest.substr(0, q); }
    auto c = rest.find("://");
    if (c != std::string::npos) {
        r.scheme = rest.substr(0, c);
        rest = rest.substr(c + 3);
        auto s = rest.find('/');
        if (s != std::string::npos) { r.netloc = rest.substr(0, s); r.path = rest.substr(s); }
        else r.netloc = rest;
    } else {
        r.path = rest;
    }
    return r;
}
static std::string xh_unsplit_url(const XHamsterSplitUrl& p) {
    std::string out;
    if (!p.scheme.empty()) out += p.scheme + "://";
    out += p.netloc + p.path;
    if (!p.query.empty()) out += "?" + p.query;
    if (!p.fragment.empty()) out += "#" + p.fragment;
    return out;
}

IE_CLASS(XHamsterIE, "XHamster",
         R"RE(https?://(?:[^/?#]+\.)?(?:xhamster\.(?:com|one|desi)|xhms\.pro|xhamster\d+\.(?:com|desi)|xhday\.com|xhvid\.com)/(?:movies/(?P<id>[\dA-Za-z]+)/(?P<display_id>[^/]*)\.html|videos/(?P<display_id_2>[^/]*)-(?P<id_2>[\dA-Za-z]+)))RE")
    auto m = match_valid_url(url).first;
    auto gid = [&](const char* k) -> std::optional<std::string> {
        auto it = m.find(k);
        if (it == m.end() || it->second.empty()) return std::nullopt;
        return it->second;
    };
    auto video_id = gid("id").value_or(gid("id_2").value_or(""));
    auto display_id = gid("display_id").value_or(gid("display_id_2").value_or(""));
    std::string desktop_url = url;
    {
        size_t p = url.find("://");
        if (p != std::string::npos) {
            size_t h = p + 3;
            if (url.compare(h, 2, "m.") == 0) {
                desktop_url = url.substr(0, h) + url.substr(h + 2);
            } else {
                size_t mpos = url.find(".m.", h);
                size_t slash = url.find('/', h);
                if (mpos != std::string::npos && (slash == std::string::npos || mpos < slash))
                    desktop_url = url.substr(0, mpos) + url.substr(mpos + 2);
            }
        }
    }
    auto page_res = request_webpage(ctx.fetch, desktop_url, video_id);
    if (!page_res) throw ExtractorError("Unable to download webpage", false, "", video_id);
    std::string webpage = page_res->content;
    std::string final_url = page_res->final_url;
    {
        auto err = rx_opt(ctx, {R"(<div[^>]+id=["']videoClosed["'][^>]*>(.+?)</div>)"}, webpage, "error");
        if (err) throw ExtractorError(*err, true, "", video_id);
    }
    auto age_limit = rta_search(webpage);
    auto get_height = [](const std::string& s) -> std::optional<long long> {
        if (s.empty() || !std::isdigit(static_cast<unsigned char>(s[0]))) return std::nullopt;
        size_t i = 0;
        while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) ++i;
        if (i >= s.size() || (s[i] != 'p' && s[i] != 'P')) return std::nullopt;
        return std::stoll(s.substr(0, i));
    };
    auto decipher_hex_string = [&](const std::string& hex_string,
                                   const std::string& format_id) -> std::optional<std::string> {
        if (hex_string.size() % 2 != 0 || hex_string.size() < 10) return std::nullopt;
        std::vector<uint8_t> bytes;
        for (size_t i = 0; i + 1 < hex_string.size(); i += 2) {
            auto hv = [](char c) -> int {
                if (c >= '0' && c <= '9') return c - '0';
                if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                return -1;
            };
            int hi = hv(hex_string[i]), lo = hv(hex_string[i + 1]);
            if (hi < 0 || lo < 0) return std::nullopt;
            bytes.push_back(static_cast<uint8_t>((hi << 4) | lo));
        }
        if (bytes.size() < 5) return std::nullopt;
        uint32_t seed_u = static_cast<uint32_t>(bytes[1]) | (static_cast<uint32_t>(bytes[2]) << 8) |
                          (static_cast<uint32_t>(bytes[3]) << 16) | (static_cast<uint32_t>(bytes[4]) << 24);
        int32_t seed = static_cast<int32_t>(seed_u);
        std::unique_ptr<XHamsterByteGenerator> gen;
        try {
            gen = std::make_unique<XHamsterByteGenerator>(bytes[0], seed);
        } catch (const ExtractorError& e) {
            if (ctx.warn) ctx.warn("Skipping format \"" + format_id + "\": " + e.msg());
            return std::nullopt;
        }
        std::string out;
        for (size_t i = 5; i < bytes.size(); ++i)
            out.push_back(static_cast<char>(bytes[i] ^ gen->next_byte()));
        return out;
    };
    auto decipher_format_url = [&](const std::string& format_url,
                                   const std::string& format_id) -> std::optional<std::string> {
        static const std::string kHexRe = "[0-9a-fA-F]{12,}";
        auto is_hex = [&](const std::string& s) {
            if (s.empty()) return false;
            for (char c : s) {
                if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
            }
            return true;
        };
        if (is_hex(format_url) && format_url.size() >= 12)
            return decipher_hex_string(format_url, format_id);
        if (!url_or_none(format_url)) {
            if (is_hex(format_url)) {
                // dummy ciphertext: expected, no warning (Python write_debug)
            } else if (ctx.warn) {
                ctx.warn("Skipping format \"" + format_id + "\": invalid ciphertext");
            }
            return std::nullopt;
        }
        auto parts = xh_split_url(format_url);
        std::optional<std::string> hex_string, remainder;
        {
            auto groups = findall_regex(R"(^/([0-9a-fA-F]{12,})([/,].+)$)", parts.path);
            if (!groups.empty() && groups[0].size() >= 3) {
                hex_string = groups[0][1];
                remainder = groups[0][2];
            }
        }
        if (!hex_string) {
            if (ctx.warn)
                ctx.warn("Skipping format \"" + format_id + "\": unsupported URL format");
            return std::nullopt;
        }
        auto deciphered = decipher_hex_string(*hex_string, format_id);
        if (!deciphered) return std::nullopt;
        parts.path = "/" + *deciphered + *remainder;
        return xh_unsplit_url(parts);
    };
    auto initials_raw = rx_opt(ctx, {R"(window\.initials\s*=\s*({.+?})\s*;\s*</script>)",
                                    R"(window\.initials\s*=\s*({.+?})\s*;)"},
                               webpage, "initials");
    Value initials = Value::object({});
    if (initials_raw) { auto p = parse_json_ie(*initials_raw, video_id, nullptr, false); if (p) initials = *p; }
    if (initials.is_object() && !initials.as_object().empty()) {
        const Value* video = jget(initials, "videoModel");
        if (!video || !video->is_object())
            throw ExtractorError("Unable to extract video data", false, "", video_id);
        auto title = jstr(*video, "title").value_or("");
        Value formats = Value::array({});
        std::set<std::string> format_urls;
        std::map<std::string, std::optional<double>> format_sizes;
        const Value* sources = jget(*video, "sources");
        if (sources && sources->is_object()) {
            const Value* dl = jget(*sources, "download");
            if (dl && dl->is_object()) {
                for (const auto& kv : dl->as_object()) {
                    if (!kv.second.is_object()) continue;
                    format_sizes[kv.first] = fnum_opt(jget(kv.second, "size"));
                }
            }
            for (const auto& kv : sources->as_object()) {
                const std::string& format_id = kv.first;
                const Value& formats_dict = kv.second;
                if (!formats_dict.is_object()) continue;
                if (format_id == "download") continue;
                for (const auto& qk : formats_dict.as_object()) {
                    const std::string& quality = qk.first;
                    const Value& format_item = qk.second;
                    if (!format_item.is_string()) continue;
                    auto format_url = url_or_none(format_item.as_string());
                    if (!format_url || format_urls.count(*format_url)) continue;
                    format_urls.insert(*format_url);
                    Value f = Value::object({});
                    f.set("format_id", Value(format_id + "-" + quality));
                    f.set("url", Value(*format_url));
                    auto ext = determine_ext(*format_url, "mp4");
                    if (ext) f.set("ext", Value(*ext));
                    auto h = get_height(quality);
                    if (h) f.set("height", Value(static_cast<double>(*h)));
                    auto fs = format_sizes.find(quality);
                    if (fs != format_sizes.end() && fs->second) f.set("filesize", Value(*fs->second));
                    Value headers = Value::object({});
                    headers.set("Referer", Value(final_url));
                    f.set("http_headers", headers);
                    formats.as_array().push_back(f);
                }
            }
        }
        const Value* xplayer = jget(initials, "xplayerSettings");
        const Value* xplayer_sources = xplayer ? jget(*xplayer, "sources") : nullptr;
        if (xplayer_sources && xplayer_sources->is_object()) {
            const Value* hls_sources = jget(*xplayer_sources, "hls");
            if (hls_sources && hls_sources->is_object()) {
                for (const char* key : {"url", "fallback"}) {
                    auto hls_url_v = jget(*hls_sources, key);
                    if (!hls_url_v || !hls_url_v->is_string()) continue;
                    auto hls_url = decipher_format_url(hls_url_v->as_string(),
                                                       std::string("hls-") + key);
                    if (!hls_url || format_urls.count(*hls_url)) continue;
                    format_urls.insert(*hls_url);
                    M3u8Opts o;
                    o.ext = "mp4";
                    o.m3u8_id = "hls";
                    o.fatal = false;
                    auto p = ctx.m3u8_formats_and_subtitles(*hls_url, video_id, o);
                    for (auto& f : p.first) formats.as_array().push_back(f);
                }
            }
            const Value* standard_sources = jget(*xplayer_sources, "standard");
            if (standard_sources && standard_sources->is_object()) {
                for (const auto& kv : standard_sources->as_object()) {
                    const std::string& identifier = kv.first;
                    const Value& formats_list = kv.second;
                    if (!formats_list.is_array()) continue;
                    for (const auto& standard_format : formats_list.as_array()) {
                        if (!standard_format.is_object()) continue;
                        for (const char* key : {"url", "fallback"}) {
                            auto sv = jget(standard_format, key);
                            if (!sv || !sv->is_string()) continue;
                            std::string quality;
                            {
                                const Value* qv = jget(standard_format, "quality");
                                if (qv) quality = str_or_none(*qv).value_or("");
                                if (quality.empty()) {
                                    const Value* lv = jget(standard_format, "label");
                                    if (lv) quality = str_or_none(*lv).value_or("");
                                }
                            }
                            std::string format_id = join_nonempty({identifier, quality}, "-");
                            auto standard_url = decipher_format_url(sv->as_string(), format_id);
                            if (!standard_url || format_urls.count(*standard_url)) continue;
                            format_urls.insert(*standard_url);
                            auto ext = determine_ext(*standard_url, "mp4");
                            if (ext && *ext == "m3u8") {
                                M3u8Opts o;
                                o.ext = "mp4";
                                o.m3u8_id = "hls";
                                o.fatal = false;
                                auto p = ctx.m3u8_formats_and_subtitles(*standard_url, video_id, o);
                                for (auto& f : p.first) formats.as_array().push_back(f);
                                continue;
                            }
                            Value f = Value::object({});
                            f.set("format_id", Value(format_id));
                            f.set("url", Value(*standard_url));
                            if (ext) f.set("ext", Value(*ext));
                            auto h = get_height(quality);
                            if (h) f.set("height", Value(static_cast<double>(*h)));
                            auto fs = format_sizes.find(quality);
                            if (fs != format_sizes.end() && fs->second) f.set("filesize", Value(*fs->second));
                            Value headers = Value::object({});
                            headers.set("Referer", Value(final_url));
                            f.set("http_headers", headers);
                            f.set("__needs_testing", Value(true));
                            formats.as_array().push_back(f);
                        }
                    }
                }
            }
        }
        // _fixup_formats
        for (auto& f : formats.as_array()) {
            if (jget(f, "vcodec")) continue;
            auto u = jstr(f, "url").value_or("");
            auto mu = jstr(f, "manifest_url").value_or("");
            for (const char* vc : {"av1", "h264"}) {
                std::string needle = std::string(".") + vc + ".";
                if (u.find(needle) != std::string::npos || mu.find(needle) != std::string::npos) {
                    f.set("vcodec", Value(vc));
                    break;
                }
            }
        }
        std::optional<std::vector<std::string>> categories;
        {
            const Value* cl = jget(*video, "categories");
            if (cl && cl->is_array()) {
                std::vector<std::string> names;
                for (const auto& c : cl->as_array()) {
                    if (!c.is_object()) continue;
                    auto n = jstr(c, "name");
                    if (n) names.push_back(*n);
                }
                categories = names;
            }
        }
        std::optional<std::string> uploader_url;
        {
            const Value* author = jget(*video, "author");
            if (author) {
                auto pu = jstr(*author, "pageURL");
                if (pu) uploader_url = url_or_none(*pu);
            }
        }
        Value out = Value::object({});
        out.set("id", Value(video_id));
        if (!display_id.empty()) out.set("display_id", Value(display_id));
        else out.set("display_id", Value());
        out.set("title", Value(title));
        auto desc = jstr(*video, "description");
        if (desc) out.set("description", Value(*desc));
        else out.set("description", Value());
        auto ts = jint_opt(jget(*video, "created"));
        if (ts) out.set("timestamp", Value(static_cast<double>(*ts)));
        const Value* author = jget(*video, "author");
        if (author) {
            auto an = jstr(*author, "name");
            if (an) out.set("uploader", Value(*an));
        }
        if (uploader_url) {
            out.set("uploader_url", Value(*uploader_url));
            auto slash = uploader_url->rfind('/');
            if (slash != std::string::npos && slash + 1 < uploader_url->size())
                out.set("uploader_id", Value(uploader_url->substr(slash + 1)));
        }
        auto thumb = jstr(*video, "thumbURL");
        if (thumb) out.set("thumbnail", Value(*thumb));
        auto dur = jint_opt(jget(*video, "duration"));
        if (dur) out.set("duration", Value(static_cast<double>(*dur)));
        auto vc = jint_opt(jget(*video, "views"));
        if (vc) out.set("view_count", Value(static_cast<double>(*vc)));
        const Value* rating = jget(*video, "rating");
        if (rating) {
            auto likes = jint_opt(jget(*rating, "likes"));
            if (likes) out.set("like_count", Value(static_cast<double>(*likes)));
            auto dislikes = jint_opt(jget(*rating, "dislikes"));
            if (dislikes) out.set("dislike_count", Value(static_cast<double>(*dislikes)));
        }
        auto cc = jint_opt(jget(*video, "comments"));
        if (cc) out.set("comment_count", Value(static_cast<double>(*cc)));
        out.set("age_limit", Value(static_cast<double>(age_limit.value_or(18))));
        if (categories) {
            Value cats = Value::array({});
            for (auto& c : *categories) cats.as_array().push_back(Value(c));
            out.set("categories", cats);
        }
        out.set("formats", formats);
        Value fsf = Value::array({});
        fsf.as_array().push_back(Value("res"));
        fsf.as_array().push_back(Value("proto:m3u8"));
        fsf.as_array().push_back(Value("tbr"));
        out.set("_format_sort_fields", fsf);
        return out;
    }
    // Old layout fallback
    auto title = rx_fatal(ctx, {R"(<h1[^>]*>([^<]+)</h1>)",
                                R"rx(<meta[^>]+itemprop=".*?caption.*?"[^>]+content="(.+?)")rx",
                                R"(<title[^>]*>(.+?)(?:,\s*[^,]*?\s*Porn\s*[^,]*?:\s*xHamster[^<]*| - xHamster\.com)</title>)"},
                          webpage, "title");
    Value formats = Value::array({});
    std::set<std::string> format_urls;
    {
        auto sources_raw = rx_opt(ctx, {R"(sources\s*:\s*({.+?})\s*,?\s*\n)"}, webpage, "sources");
        Value sources = Value::object({});
        if (sources_raw) { auto p = parse_json_ie(*sources_raw, video_id, nullptr, false); if (p) sources = *p; }
        if (sources.is_object()) {
            for (const auto& kv : sources.as_object()) {
                if (!kv.second.is_string()) continue;
                auto format_url = url_or_none(kv.second.as_string());
                if (!format_url || format_urls.count(*format_url)) continue;
                format_urls.insert(*format_url);
                Value f = Value::object({});
                f.set("format_id", Value(kv.first));
                f.set("url", Value(*format_url));
                auto h = get_height(kv.first);
                if (h) f.set("height", Value(static_cast<double>(*h)));
                formats.as_array().push_back(f);
            }
        }
    }
    {
        auto video_url = rx_opt(ctx, {R"(file\s*:\s*["'](.+?)["'])",
                                      R"(<a\s+href=["'](.+?)["']\s+class=["']mp4Thumb)",
                                      R"(<video[^>]+file=["'](.+?)["'][^>]*>)"},
                                webpage, "video url");
        if (video_url && !format_urls.count(*video_url)) {
            Value f = Value::object({});
            f.set("url", Value(*video_url));
            formats.as_array().push_back(f);
        }
    }
    auto description = rx_opt(ctx, {R"(<span>Description: </span>([^<]+))"}, webpage, "description");
    auto upload_date_raw = rx_opt(ctx, {R"(hint=["'](\d{4}-\d{2}-\d{2}) \d{2}:\d{2}:\d{2} [A-Z]{3,4})"},
                                  webpage, "upload date");
    std::optional<std::string> upload_date;
    if (upload_date_raw) upload_date = unified_strdate(*upload_date_raw);
    auto uploader = rx_opt(ctx, {R"(<span[^>]+itemprop=["']author[^>]+><a[^>]+><span[^>]+>([^<]+))"},
                           webpage, "uploader").value_or("anonymous");
    auto thumbnail = rx_opt(ctx, {R"(["']thumbUrl["']\s*:\s*["'](.+?)["'])",
                                  R"(<video[^>]+poster=["'](.+?)["'][^>]*>)"},
                            webpage, "thumbnail");
    auto duration_raw = rx_opt(ctx, {R"(<[^<]+\bitemprop=["']duration["'][^<]+\bcontent=["'](.+?)["'])",
                                     R"(Runtime:\s*</span>\s*([\d:]+))"},
                               webpage, "duration");
    std::optional<double> duration;
    if (duration_raw) duration = parse_duration(*duration_raw);
    auto view_count_raw = rx_opt(ctx, {R"(content=["']User(?:View|Play)s:(\d+))"}, webpage, "view count");
    std::optional<long long> view_count;
    if (view_count_raw) view_count = int_or_none(*view_count_raw);
    std::optional<long long> like_count, dislike_count;
    {
        auto groups = findall_regex(R"(hint=['"](\d+) Likes / (\d+) Dislikes)", webpage);
        if (!groups.empty() && groups[0].size() >= 3) {
            like_count = int_or_none(groups[0][1]);
            dislike_count = int_or_none(groups[0][2]);
        }
    }
    long long comment_count = 0;
    {
        auto cc = rx_opt(ctx, {R"(</label>Comments \((\d+)\)</div>)"}, webpage, "comment count");
        if (cc) comment_count = int_or_none(*cc).value_or(0);
    }
    std::optional<std::vector<std::string>> categories;
    {
        auto cats_html = rx_opt(ctx, {R"(<table.+?(<span>Categories:.+?)</table>)"}, webpage, "categories");
        if (cats_html) {
            std::vector<std::string> names;
            for (const auto& m : findall_regex(R"(<a[^>]+>(.+?)</a>)", *cats_html)) {
                if (m.size() < 2) continue;
                auto c = clean_html(m[1]);
                if (c) names.push_back(*c);
            }
            categories = names;
        }
    }
    Value out = Value::object({});
    out.set("id", Value(video_id));
    if (!display_id.empty()) out.set("display_id", Value(display_id));
    else out.set("display_id", Value());
    out.set("title", Value(title));
    if (description) out.set("description", Value(*description));
    else out.set("description", Value());
    if (upload_date) out.set("upload_date", Value(*upload_date));
    out.set("uploader", Value(uploader));
    {
        std::string lower = uploader;
        for (auto& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        out.set("uploader_id", Value(lower));
    }
    if (thumbnail) out.set("thumbnail", Value(*thumbnail));
    if (duration) out.set("duration", Value(*duration));
    if (view_count) out.set("view_count", Value(static_cast<double>(*view_count)));
    if (like_count) out.set("like_count", Value(static_cast<double>(*like_count)));
    if (dislike_count) out.set("dislike_count", Value(static_cast<double>(*dislike_count)));
    out.set("comment_count", Value(static_cast<double>(comment_count)));
    if (age_limit) out.set("age_limit", Value(static_cast<double>(*age_limit)));
    else out.set("age_limit", Value());
    if (categories) {
        Value cats = Value::array({});
        for (auto& c : *categories) cats.as_array().push_back(Value(c));
        out.set("categories", cats);
    }
    out.set("formats", formats);
    return out;
IE_END

IE_CLASS(XHamsterEmbedIE, "XHamsterEmbed",
         R"RE(https?://(?:[^/?#]+\.)?(?:xhamster\.(?:com|one|desi)|xhms\.pro|xhamster\d+\.(?:com|desi)|xhday\.com|xhvid\.com)/xembed\.php\?video=(?P<id>\d+))RE")
    auto video_id = match_id(url);
    if (!video_id) throw ExtractorError("Unable to extract video id", false, "", std::nullopt);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    std::string pattern = "href=\"(https?://xhamster\\.com/(?:movies/" + *video_id +
                          "/[^\"]*\\.html|videos/[^/]*-" + *video_id + ")[^\"]*)\"";
    auto video_url = rx_opt(ctx, {pattern}, *webpage, "xhamster url");
    if (!video_url) {
        auto vars_raw = rx_fatal(ctx, {R"(vars\s*:\s*({.+?})\s*,\s*\n)"}, *webpage, "vars");
        auto player_vars = parse_json_ie(vars_raw, video_id).value_or(Value::object({}));
        for (const char* k : {"downloadLink", "homepageLink", "commentsLink", "shareUrl"}) {
            auto v = jstr(player_vars, k);
            if (v) { video_url = *v; break; }
        }
    }
    if (!video_url) throw ExtractorError("Unable to extract video URL", false, "", video_id);
    return url_result(*video_url, "XHamster");
IE_END

IE_CLASS(XHamsterUserIE, "XHamsterUser",
         R"RE(https?://(?:[^/?#]+\.)?(?:xhamster\.(?:com|one|desi)|xhms\.pro|xhamster\d+\.(?:com|desi)|xhday\.com|xhvid\.com)/(?:(?P<user>users)|creators)/(?P<id>[^/?#&]+))RE")
    auto m = match_valid_url(url).first;
    auto gid = [&](const char* k) -> std::optional<std::string> {
        auto it = m.find(k);
        if (it == m.end() || it->second.empty()) return std::nullopt;
        return it->second;
    };
    auto user_id = gid("id").value_or("");
    bool is_user = gid("user").has_value();
    std::string prefix = is_user ? "users" : "creators";
    std::string suffix = is_user ? "videos" : "exclusive";
    std::string next_page_url = "https://xhamster.com/" + prefix + "/" + user_id + "/" + suffix + "/1";
    Value entries = Value::array({});
    const std::string kXhPattern =
        R"RE(https?://(?:[^/?#]+\.)?(?:xhamster\.(?:com|one|desi)|xhms\.pro|xhamster\d+\.(?:com|desi)|xhday\.com|xhvid\.com)/(?:movies/[\dA-Za-z]+/[^/]*\.html|videos/[^/]*-[\dA-Za-z]+))RE";
    for (long long pagenum = 1;; ++pagenum) {
        auto page = ctx.webpage(next_page_url, user_id);
        if (!page) break;
        for (const auto& mtag : findall_regex(R"((<a[^>]+class=["'].*?\bvideo-thumb__image-container[^>]+>))", *page)) {
            if (mtag.size() < 2) continue;
            auto attrs = extract_attributes(mtag[1]);
            auto href = jstr(attrs, "href");
            if (!href) continue;
            auto video_url = url_or_none(*href);
            if (!video_url) continue;
            // XHamsterIE.suitable: the URL must match the video pattern.
            std::map<std::string, std::string> sg;
            if (!PyRegex(kXhPattern).search(*video_url, sg)) continue;
            entries.as_array().push_back(url_result(*video_url, "XHamster"));
        }
        auto next_tag = rx_opt(ctx, {R"(<a[^>]+data-page=["']next[^>]+>)"}, *page, "next page");
        if (!next_tag) break;
        auto attrs = extract_attributes(*next_tag);
        auto href = jstr(attrs, "href");
        if (!href) break;
        auto next_url = url_or_none(*href);
        if (!next_url) break;
        next_page_url = *next_url;
    }
    return playlist_result(entries, user_id);
IE_END

// ---- zdf.py ----
// NOTE: the API token is cached per extractor instance (member token_ +
// expiry), not persistently: ExtractContext has no cache store.
class ZDFBaseIE : public InfoExtractor {
public:
    // Never registered; only a helper container for the concrete classes.
    std::string ie_key() const override { return "ZDFBase"; }
    std::string valid_url() const override { return ""; }
    Value real_extract(const std::string&, ExtractContext&) override {
        throw ExtractorError("ZDFBaseIE is not directly usable");
    }
    std::string get_api_token(ExtractContext& ctx) {
        long long now = static_cast<long long>(std::time(nullptr));
        if (token_.empty() || token_expires_ < now) {
            auto r = ctx.json("https://zdf-prod-futura.zdf.de/mediathekV2/token", std::nullopt, true,
                              "Failed to download API token");
            if (!r) throw ExtractorError("Failed to download API token");
            token_type_ = jstr(*r, "type").value_or("");
            token_ = jstr(*r, "token").value_or("");
            token_expires_ = jint_opt(jget(*r, "expires")).value_or(0);
        }
        return token_type_ + " " + token_;
    }
    static Value call_api(ExtractContext& ctx, const std::string& url,
                          const std::optional<std::string>& video_id, const std::string& item,
                          const std::string& api_token) {
        auto r = ctx.json(url, video_id, true, "Failed to download " + item, {},
                          {{"Api-Auth", api_token}});
        if (!r) throw ExtractorError("Failed to download " + item, false, "", video_id);
        return *r;
    }
    static std::optional<double> parse_aspect_ratio(const std::optional<std::string>& ar) {
        if (!ar) return std::nullopt;
        auto g = findall_regex(R"(^(\d+):(\d+))", *ar);
        if (g.empty() || g[0].size() < 3) return std::nullopt;
        double w = std::stod(g[0][1]), h = std::stod(g[0][2]);
        if (h == 0) return std::nullopt;
        return w / h;
    }
    // Python _extract_chapters: the lambda filter drops falsy anchorOffset
    // values, so an offset-0 chapter is dropped (reproduced here).
    static Value extract_chapters(const Value& data) {
        Value out = Value::array({});
        if (!data.is_array()) return Value();
        for (const auto& v : data.as_array()) {
            if (!v.is_object()) continue;
            const Value* ao = jget(v, "anchorOffset");
            if (!ao || !ao->truthy()) continue;
            Value ch = Value::object({});
            auto st = fnum_opt(ao);
            if (st) ch.set("start_time", Value(*st));
            else ch.set("start_time", Value());
            auto tl = jstr(v, "anchorLabel");
            if (tl) ch.set("title", Value(*tl));
            else ch.set("title", Value());
            out.as_array().push_back(ch);
        }
        if (out.as_array().empty()) return Value();
        return out;
    }
    static Value extract_subtitles(const Value& src) {
        Value subs = Value::object({});
        std::set<std::string> seen;
        if (!src.is_array()) return subs;
        for (const auto& caption : src.as_array()) {
            if (!caption.is_object()) continue;
            auto u = jstr(caption, "uri");
            if (!u) continue;
            auto url = url_or_none(*u);
            if (!url || seen.count(*url)) continue;
            seen.insert(*url);
            std::string lang = jstr(caption, "language").value_or("deu");
            Value* arr = subs.find(lang);
            if (!arr) {
                subs.set(lang, Value::array({}));
                arr = subs.find(lang);
            }
            Value e = Value::object({});
            e.set("url", Value(*url));
            arr->as_array().push_back(e);
        }
        return subs;
    }
    static std::string expand_ptmd_template(const std::string& api_base_url,
                                            const std::string& templ) {
        std::string t = templ;
        size_t p = 0;
        while ((p = t.find("{playerId}", p)) != std::string::npos) {
            t.replace(p, 10, "android_native_6");
            p += 16;
        }
        auto u = urljoin(api_base_url, t);
        return u.value_or(t);
    }
    static void apply_codecs_local(Value& f, const ParseCodecsResult& c) {
        if (!c.present) return;
        f.set("vcodec", Value(c.vcodec.value_or("none")));
        f.set("acodec", Value(c.acodec.value_or("none")));
        if (c.scodec) f.set("scodec", Value(*c.scodec));
        f.set("dynamic_range", c.dynamic_range ? Value(*c.dynamic_range) : Value());
    }
    Value extract_ptmd(ExtractContext& ctx, const Value& ptmd_urls,
                       const std::optional<std::string>& video_id, const std::string& api_token,
                       std::optional<double> aspect_ratio = std::nullopt) {
        std::vector<std::string> urls;
        if (ptmd_urls.is_string()) urls.push_back(ptmd_urls.as_string());
        else if (ptmd_urls.is_array()) {
            for (const auto& u : ptmd_urls.as_array()) {
                if (u.is_string()) urls.push_back(u.as_string());
            }
        }
        std::optional<std::string> content_id;
        std::optional<double> duration;
        std::vector<Value> formats;
        std::vector<Value> src_captions;
        std::set<std::string> seen_urls;
        for (const auto& ptmd_url_raw : urls) {
            auto un = unsmuggle_url(ptmd_url_raw, Value());
            std::string ptmd_url = un.first;
            bool is_dgs = false;
            if (un.second && un.second->is_object()) {
                auto vmt = jstr(*un.second, "vod_media_type");
                is_dgs = vmt && *vmt == "DGS";
            }
            auto ptmd = call_api(ctx, ptmd_url, video_id, "PTMD data", api_token);
            if (!content_id && !is_dgs) {
                auto bn = jstr(ptmd, "basename");
                if (bn) content_id = bn;
                else {
                    auto g = rx_opt(ctx, {R"(/vod/ptmd/[^/?#]+/(\w+))"}, ptmd_url, "content ID");
                    if (g) content_id = g;
                }
            }
            if (!duration) {
                const Value* attrs = jget(ptmd, "attributes");
                if (attrs) {
                    const Value* dur = jget(*attrs, "duration");
                    if (dur) {
                        const Value* val = jget(*dur, "value");
                        if (val) {
                            auto d = fnum_opt(val);
                            if (d) duration = *d / 1000.0;
                        }
                    }
                }
            }
            const Value* captions = jget(ptmd, "captions");
            if (captions && captions->is_array()) {
                for (const auto& c : captions->as_array()) {
                    if (c.is_object()) src_captions.push_back(c);
                }
            }
            std::vector<const Value*> streams;
            const Value* pl = jget(ptmd, "priorityList");
            if (pl && pl->is_array()) {
                for (const auto& s : pl->as_array()) {
                    if (!s.is_object()) continue;
                    const Value* fm = jget(s, "formitaeten");
                    if (!fm || !fm->is_array()) continue;
                    for (const auto& q : fm->as_array()) {
                        if (q.is_object()) streams.push_back(&q);
                    }
                }
            }
            for (const Value* stream : streams) {
                const Value* qualities = jget(*stream, "qualities");
                if (!qualities || !qualities->is_array()) continue;
                for (const auto& quality : qualities->as_array()) {
                    if (!quality.is_object()) continue;
                    const Value* audio = jget(quality, "audio");
                    if (!audio) continue;
                    const Value* tracks = jget(*audio, "tracks");
                    if (!tracks || !tracks->is_array()) continue;
                    for (const auto& variant : tracks->as_array()) {
                        if (!variant.is_object()) continue;
                        auto uri = jstr(variant, "uri");
                        if (!uri) continue;
                        auto format_url = url_or_none(*uri);
                        if (!format_url) continue;
                        if (seen_urls.count(*format_url)) continue;
                        seen_urls.insert(*format_url);
                        auto ext = determine_ext(*format_url);
                        std::vector<Value> fmts;
                        if (ext && *ext == "m3u8") {
                            M3u8Opts o;
                            o.ext = "mp4";
                            o.m3u8_id = "hls";
                            o.fatal = false;
                            auto p = ctx.m3u8_formats_and_subtitles(*format_url, video_id, o);
                            fmts = p.first;
                        } else if (ext && (*ext == "mp4" || *ext == "webm")) {
                            Value f = Value::object({});
                            f.set("url", Value(*format_url));
                            auto mc = jstr(quality, "mimeCodec").value_or("");
                            apply_codecs_local(f, parse_codecs(mc));
                            auto height = jint_opt(jget(quality, "highestVerticalResolution"));
                            if (height) f.set("height", Value(static_cast<double>(*height)));
                            else f.set("height", Value());
                            if (aspect_ratio && height)
                                f.set("width", Value(static_cast<double>(std::llround(*aspect_ratio * *height))));
                            else f.set("width", Value());
                            auto filesize = jint_opt(jget(variant, "filesize"));
                            if (filesize) f.set("filesize", Value(static_cast<double>(*filesize)));
                            else f.set("filesize", Value());
                            auto stype = jstr(*stream, "type").value_or("");
                            f.set("format_id", Value(join_nonempty({"http", stype}, "-")));
                            auto tbr = rx_opt(ctx, {R"(_(\d+)k_)"}, *format_url, "tbr");
                            if (tbr) {
                                auto n = int_or_none(*tbr);
                                if (n) f.set("tbr", Value(static_cast<double>(*n)));
                                else f.set("tbr", Value());
                            } else {
                                f.set("tbr", Value());
                            }
                            fmts.push_back(f);
                        } else {
                            if (ctx.warn && ext)
                                ctx.warn("Skipping unsupported extension \"" + *ext + "\"");
                            continue;
                        }
                        auto f_class = jstr(variant, "class");
                        for (auto& f : fmts) {
                            std::string lang_raw;
                            auto fl = jget(f, "language");
                            if (fl && fl->is_string()) lang_raw = fl->as_string();
                            if (lang_raw.empty()) {
                                auto vl = jstr(variant, "language");
                                if (vl) lang_raw = *vl;
                            }
                            for (auto& c : lang_raw) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                            std::string f_lang = iso639_short2long(lang_raw);
                            auto vc = jstr(f, "vcodec");
                            bool is_audio_only = vc && *vc == "none";
                            std::string orig_note = jstr(f, "format_note").value_or("");
                            std::vector<std::optional<std::string>> note_parts;
                            if (!is_audio_only && f_class) note_parts.push_back(*f_class);
                            if (is_dgs) note_parts.push_back("German Sign Language");
                            if (!orig_note.empty()) note_parts.push_back(orig_note);
                            std::string format_note = join_nonempty(note_parts, ", ");
                            long long lang_pref;
                            if ((is_audio_only && orig_note == "Audiodeskription") ||
                                (!is_audio_only && f_class && *f_class == "ad")) {
                                lang_pref = -10;
                            } else if (f_lang == "deu" && f_class && *f_class == "main") {
                                lang_pref = 10;
                            } else if (f_lang == "deu") {
                                lang_pref = 5;
                            } else if (f_class && *f_class == "main") {
                                lang_pref = 1;
                            } else {
                                lang_pref = -1;
                            }
                            auto fid = jstr(f, "format_id").value_or("");
                            f.set("format_id", Value(join_nonempty({fid, is_dgs ? "dgs" : ""}, "-")));
                            f.set("format_note", Value(format_note));
                            f.set("preference", Value(is_dgs ? -2.0 : -1.0));
                            if (f_lang.empty()) f.set("language", Value());
                            else f.set("language", Value(f_lang));
                            f.set("language_preference", Value(static_cast<double>(lang_pref)));
                            formats.push_back(f);
                        }
                    }
                }
            }
        }
        Value out = Value::object({});
        if (content_id) out.set("id", Value(*content_id));
        else if (video_id) out.set("id", Value(*video_id));
        if (duration) out.set("duration", Value(*duration));
        Value fmts_v = Value::array({});
        for (auto& f : formats) fmts_v.as_array().push_back(f);
        out.set("formats", fmts_v);
        Value caps = Value::array({});
        for (auto& c : src_captions) caps.as_array().push_back(c);
        out.set("subtitles", extract_subtitles(caps));
        return out;
    }
    // ZDFIE's _extract_ptmd override: pop 'id' into _old_archive_ids.
    Value extract_ptmd_zdf(ExtractContext& ctx, const Value& ptmd_urls,
                           const std::optional<std::string>& video_id, const std::string& api_token,
                           std::optional<double> aspect_ratio = std::nullopt) {
        Value data = extract_ptmd(ctx, ptmd_urls, video_id, api_token, aspect_ratio);
        std::string old_id = jstr(data, "id").value_or(video_id.value_or(""));
        data.erase("id");
        Value arr = Value::array({});
        arr.as_array().push_back(Value("zdf " + old_id));
        data.set("_old_archive_ids", arr);
        return data;
    }
    Value download_graphql(ExtractContext& ctx, const std::string& item_id,
                           const std::string& data_desc,
                           const std::map<std::string, std::string>& query,
                           const std::optional<Value>& body) {
        std::string api_token = get_api_token(ctx);
        std::map<std::string, std::string> headers = {
            {"Api-Auth", api_token},
            {"Apollo-Require-Preflight", "True"},
        };
        std::optional<std::string> data;
        if (body) {
            data = body->dump();
            headers["Content-Type"] = "application/json";
        }
        auto r = download_json(ctx.fetch, "https://api.zdf.de/graphql", item_id,
                               "Failed to download " + data_desc, true, data, headers, query,
                               nullptr, ctx.warn);
        if (!r) throw ExtractorError("Failed to download " + data_desc, false, "", item_id);
        return *r;
    }
    static Value extract_thumbnails(const Value& source) {
        Value out = Value::array({});
        if (!source.is_object()) return out;
        for (const auto& kv : source.as_object()) {
            if (!kv.second.is_string()) continue;
            auto url = url_or_none(kv.second.as_string());
            if (!url) continue;
            Value t = Value::object({});
            t.set("id", Value(kv.first));
            t.set("url", Value(*url));
            t.set("preference", Value(kv.first == "original" ? 1.0 : 0.0));
            auto groups = findall_regex(R"((\d+|auto)[Xx](\d+|auto))", kv.first);
            if (!groups.empty() && groups[0].size() >= 3) {
                auto w = int_or_none(groups[0][1]);
                if (w) t.set("width", Value(static_cast<double>(*w)));
                auto h = int_or_none(groups[0][2]);
                if (h) t.set("height", Value(static_cast<double>(*h)));
            }
            out.as_array().push_back(t);
        }
        return out;
    }

private:
    std::string token_type_;
    std::string token_;
    long long token_expires_ = 0;
};

const char* kZdfGraphqlQuery = R"ZDFQ(
query VideoByCanonical($canonical: String!) {
  videoByCanonical(canonical: $canonical) {
    canonical
    title
    leadParagraph
    editorialDate
    teaser {
      description
      image {
        list
      }
    }
    episodeInfo {
      episodeNumber
      seasonNumber
    }
    smartCollection {
      canonical
      title
    }
    currentMedia {
      nodes {
        ptmdTemplate
        ... on VodMedia {
          duration
          aspectRatio
          streamAnchorTags {
            nodes {
              anchorOffset
              anchorLabel
            }
          }
          vodMediaType
          label
        }
        ... on LiveMedia {
          start
          stop
          encryption
          liveMediaType
          label
        }
        id
      }
    }
  }
}
)ZDFQ";

IE_CLASS(ZDFIE, "ZDF",
         R"RE(https?://(?:www\.)?zdf\.de/(?:video|play)/(?:[^/?#]+/)*(?P<id>[^/?#]+)|https?://(?:www\.)?zdf\.de/(?:[^/?#]+/)*(?P<id2>[^/?#]+)\.html|https?://(?:www\.)?(?:zdfheute|logo)\.de/(?:[^/?#]+/)*(?P<id3>[^/?#]+)\.html)RE")
    auto m = match_valid_url(url).first;
    auto gid = [&](const char* k) -> std::optional<std::string> {
        auto it = m.find(k);
        if (it == m.end() || it->second.empty()) return std::nullopt;
        return it->second;
    };
    std::string video_id = gid("id").value_or(gid("id2").value_or(gid("id3").value_or("")));
    ZDFBaseIE base;
    Value body = Value::object({
        {"operationName", Value("VideoByCanonical")},
        {"query", Value(kZdfGraphqlQuery)},
        {"variables", Value::object({{"canonical", Value(video_id)}})},
    });
    auto resp = base.download_graphql(ctx, video_id, "video metadata", {}, body);
    const Value* data = jget(resp, "data");
    if (!data) throw ExtractorError("Unable to extract video data", false, "", video_id);
    const Value* video_data = jget(*data, "videoByCanonical");
    if (!video_data || video_data->is_null()) {
        // Fallback path (usually zdfheute.de / logo.de pages)
        auto video = ctx.json("https://zdf-prod-futura.zdf.de/mediathekV2/document/" + video_id,
                              video_id, true, "Failed to download fallback metadata");
        if (!video) throw ExtractorError("Failed to download fallback metadata", false, "", video_id);
        const Value* document = jget(*video, "document");
        if (!document || !document->is_object())
            throw ExtractorError("Unable to extract fallback data", false, "", video_id);
        std::optional<std::string> ptmd_url;
        auto sau = jstr(*document, "streamApiUrlAndroid");
        if (sau) ptmd_url = url_or_none(*sau);
        if (!ptmd_url) {
            const Value* streams = jget(*document, "streams");
            if (streams && streams->is_array() && !streams->as_array().empty()) {
                auto u2 = jstr(streams->as_array()[0], "streamApiUrlAndroid");
                if (u2) ptmd_url = url_or_none(*u2);
            }
        }
        if (!ptmd_url) throw ExtractorError("Unable to extract PTMD URL", false, "", video_id);
        Value thumbnails = Value::array({});
        const Value* teaser = jget(*document, "teaserBild");
        if (teaser && teaser->is_object()) {
            for (const auto& kv : teaser->as_object()) {
                if (!kv.second.is_object()) continue;
                auto u = jstr(kv.second, "url");
                if (!u) continue;
                auto uu = url_or_none(*u);
                if (!uu) continue;
                Value t = Value::object({});
                t.set("url", Value(*uu));
                t.set("id", Value(kv.first));
                auto w = jint_opt(jget(kv.second, "width"));
                if (w) t.set("width", Value(static_cast<double>(*w)));
                auto h = jint_opt(jget(kv.second, "height"));
                if (h) t.set("height", Value(static_cast<double>(*h)));
                thumbnails.as_array().push_back(t);
            }
        }
        Value out = Value::object({});
        out.set("thumbnails", thumbnails);
        auto fb_title = jstr(*document, "titel");
        if (fb_title) out.set("title", Value(*fb_title));
        auto fb_desc = jstr(*document, "beschreibung");
        if (fb_desc) out.set("description", Value(*fb_desc));
        std::optional<long long> fb_ts;
        auto d1 = jstr(*document, "date");
        if (d1) fb_ts = unified_timestamp(*d1);
        if (!fb_ts) {
            const Value* meta = jget(*video, "meta");
            if (meta) {
                auto d2 = jstr(*meta, "editorialDate");
                if (d2) fb_ts = unified_timestamp(*d2);
            }
        }
        if (fb_ts) out.set("timestamp", Value(static_cast<double>(*fb_ts)));
        const Value* fb_captions = jget(*document, "captions");
        if (fb_captions) out.set("subtitles", ZDFBaseIE::extract_subtitles(*fb_captions));
        auto ptmd = base.extract_ptmd_zdf(ctx, Value(*ptmd_url), video_id, base.get_api_token(ctx));
        for (const auto& kv : ptmd.as_object()) out.set(kv.first, kv.second);
        out.set("id", Value(video_id));
        return out;
    }
    if (!video_data->is_object()) throw ExtractorError("Unable to extract video data", false, "", video_id);
    std::optional<double> aspect_ratio;
    bool is_live = false;
    Value ptmd_urls = Value::array({});
    {
        const Value* cm = jget(*video_data, "currentMedia");
        if (cm) {
            const Value* nodes = jget(*cm, "nodes");
            if (nodes && nodes->is_array()) {
                for (const auto& node : nodes->as_array()) {
                    if (!node.is_object()) continue;
                    auto tmpl = jstr(node, "ptmdTemplate");
                    if (!tmpl) continue;
                    std::string ptmd_url = ZDFBaseIE::expand_ptmd_template("https://api.zdf.de", *tmpl);
                    auto vmt = jstr(node, "vodMediaType");
                    if (vmt) ptmd_url = smuggle_url(ptmd_url, Value::object({{"vod_media_type", Value(*vmt)}}));
                    if (jget(node, "liveMediaType")) is_live = true;
                    ptmd_urls.as_array().push_back(Value(ptmd_url));
                    if (!aspect_ratio) aspect_ratio = ZDFBaseIE::parse_aspect_ratio(jstr(node, "aspectRatio"));
                }
            }
        }
    }
    Value out = Value::object({});
    auto v_title = jstr(*video_data, "title");
    if (v_title) out.set("title", Value(*v_title));
    std::optional<std::string> v_desc = jstr(*video_data, "leadParagraph");
    if (!v_desc) {
        const Value* teaser = jget(*video_data, "teaser");
        if (teaser) v_desc = jstr(*teaser, "description");
    }
    if (v_desc) out.set("description", Value(*v_desc));
    auto ed = jstr(*video_data, "editorialDate");
    if (ed) {
        auto ts = parse_iso8601(*ed);
        if (ts) out.set("timestamp", Value(static_cast<double>(*ts)));
    }
    const Value* teaser = jget(*video_data, "teaser");
    if (teaser) {
        const Value* image = jget(*teaser, "image");
        if (image) {
            const Value* list = jget(*image, "list");
            if (list) out.set("thumbnails", ZDFBaseIE::extract_thumbnails(*list));
        }
    }
    const Value* ep_info = jget(*video_data, "episodeInfo");
    if (ep_info) {
        auto en = jint_opt(jget(*ep_info, "episodeNumber"));
        if (en) out.set("episode_number", Value(static_cast<double>(*en)));
        auto sn = jint_opt(jget(*ep_info, "seasonNumber"));
        if (sn) out.set("season_number", Value(static_cast<double>(*sn)));
    }
    const Value* sc = jget(*video_data, "smartCollection");
    if (sc) {
        auto st = jstr(*sc, "title");
        if (st) out.set("series", Value(*st));
        auto scn = jstr(*sc, "canonical");
        if (scn) out.set("series_id", Value(*scn));
    }
    {
        const Value* cm = jget(*video_data, "currentMedia");
        if (cm) {
            const Value* nodes = jget(*cm, "nodes");
            if (nodes && nodes->is_array() && !nodes->as_array().empty()) {
                const Value& node0 = nodes->as_array()[0];
                const Value* sat = jget(node0, "streamAnchorTags");
                if (sat) {
                    const Value* snodes = jget(*sat, "nodes");
                    if (snodes) {
                        auto chapters = ZDFBaseIE::extract_chapters(*snodes);
                        if (!chapters.is_null()) out.set("chapters", chapters);
                    }
                }
            }
        }
    }
    auto ptmd = base.extract_ptmd_zdf(ctx, ptmd_urls, video_id, base.get_api_token(ctx), aspect_ratio);
    for (const auto& kv : ptmd.as_object()) out.set(kv.first, kv.second);
    out.set("is_live", Value(is_live));
    out.set("id", Value(video_id));
    return out;
IE_END

IE_CLASS(ZDFChannelIE, "ZDFChannel",
         R"RE(https?://www\.zdf\.de/(?:[^/?#]+/)*(?P<id>[^/?#]+))RE")
    auto canonical_id0 = match_id(url);
    if (!canonical_id0) throw ExtractorError("Unable to extract channel id", false, "", std::nullopt);
    std::string canonical_id = *canonical_id0;
    {
        auto res = request_webpage(ctx.fetch, url, canonical_id);
        if (res) {
            auto cid = rx_opt(ctx, {R"(https?://www\.zdf\.de/(?:[^/?#]+/)*([^/?#]+))"}, res->final_url,
                              "channel id");
            if (cid) canonical_id = *cid;
        }
    }
    std::optional<long long> season_number;
    {
        auto qs = parse_qs(url);
        auto staffel = qs.get("staffel");
        if (staffel && !staffel->empty()) {
            season_number = int_or_none(staffel->back());
        }
    }
    std::string playlist_id = canonical_id;
    if (season_number) playlist_id += "-s" + std::to_string(*season_number);
    ZDFBaseIE base;
    auto fetch_page = [&](int season_idx, long long season_num, int page_number,
                          const std::optional<std::string>& cursor) {
        Value variables = Value::object({
            {"seasonIndex", Value(static_cast<double>(season_idx))},
            {"canonical", Value(canonical_id)},
            {"episodesPageSize", Value(24.0)},
        });
        if (cursor) variables.set("episodesAfter", Value(*cursor));
        Value extensions = Value::object({
            {"persistedQuery", Value::object({
                {"version", Value(1.0)},
                {"sha256Hash", Value("729eaf9b7dc4d3b4540366dec086729b56b467fd45a4ff900a260d739004ba11")},
            })},
        });
        auto resp = base.download_graphql(
            ctx, playlist_id, "season " + std::to_string(season_num) + " page " + std::to_string(page_number) + " JSON",
            {{"operationName", "seasonByCanonical"},
             {"variables", variables.dump()},
             {"extensions", extensions.dump()}},
            std::nullopt);
        const Value* data = jget(resp, "data");
        if (!data) throw ExtractorError("Unable to extract season data", false, "", playlist_id);
        const Value* scbc = jget(*data, "smartCollectionByCanonical");
        if (!scbc) throw ExtractorError("Unable to extract season data", false, "", playlist_id);
        return *scbc;
    };
    Value collection_variables = Value::object({
        {"canonical", Value(canonical_id)},
        {"videoPageSize", Value(100.0)},
    });
    Value collection_extensions = Value::object({
        {"persistedQuery", Value::object({
            {"version", Value(1.0)},
            {"sha256Hash", Value("f9cd12864be90dd97d015b59fb515ea9d464b14db543ae349fc474a96e49de0b")},
        })},
    });
    auto collection_resp = base.download_graphql(
        ctx, playlist_id, "smart collection data",
        {{"operationName", "GetSmartCollectionByCanonical"},
         {"variables", collection_variables.dump()},
         {"extensions", collection_extensions.dump()}},
        std::nullopt);
    const Value* cdata = jget(collection_resp, "data");
    if (!cdata) throw ExtractorError("Unable to extract collection data", false, "", playlist_id);
    const Value* collection_data = jget(*cdata, "smartCollectionByCanonical");
    if (!collection_data || !collection_data->is_object())
        throw ExtractorError("Unable to extract collection data", false, "", playlist_id);
    const Value* video_data_v = jget(*collection_data, "video");
    Value video_data = (video_data_v && video_data_v->is_object()) ? *video_data_v : Value::object({});
    std::vector<long long> season_numbers;
    {
        const Value* seasons = jget(*collection_data, "seasons");
        if (seasons) {
            const Value* seasons_list = jget(*seasons, "seasons");
            if (seasons_list && seasons_list->is_array()) {
                for (const auto& s : seasons_list->as_array()) {
                    if (!s.is_object()) continue;
                    auto n = jint_opt(jget(s, "number"));
                    if (n) season_numbers.push_back(*n);
                }
            }
        }
    }
    std::optional<std::string> sharing_url;
    {
        auto su = jstr(video_data, "sharingUrl");
        if (su) sharing_url = url_or_none(*su);
    }
    std::optional<std::string> video_canonical;
    if (sharing_url) video_canonical = jstr(video_data, "canonical");
    if (!yes_playlist(ctx.params,
                      season_numbers.empty() ? std::nullopt : std::optional<std::string>(playlist_id),
                      video_canonical, Value(), "playlist", "video", ctx.screen)) {
        if (!sharing_url || !video_canonical)
            throw ExtractorError("Unable to extract video data", false, "", playlist_id);
        return url_result(*sharing_url, "ZDF", video_canonical);
    }
    if (season_number) {
        bool found = false;
        for (auto n : season_numbers) {
            if (n == *season_number) found = true;
        }
        if (!found)
            throw ExtractorError("Season " + std::to_string(*season_number) +
                                     " was not found in the collection data",
                                 false, "", playlist_id);
    }
    Value entries = Value::array({});
    for (size_t season_idx = 0; season_idx < season_numbers.size(); ++season_idx) {
        long long season_num = season_numbers[season_idx];
        if (season_number && *season_number != season_num) continue;
        std::optional<std::string> cursor;
        for (int page_number = 1;; ++page_number) {
            Value page = fetch_page(static_cast<int>(season_idx), season_num, page_number, cursor);
            const Value* seasons = jget(page, "seasons");
            std::vector<const Value*> nodes;
            if (seasons) {
                const Value* nodes_v = jget(*seasons, "nodes");
                if (nodes_v && nodes_v->is_array()) {
                    for (const auto& n : nodes_v->as_array()) nodes.push_back(&n);
                }
            }
            for (const Value* node : nodes) {
                if (!node->is_object()) continue;
                const Value* episodes = jget(*node, "episodes");
                if (!episodes) continue;
                const Value* ep_nodes = jget(*episodes, "nodes");
                if (!ep_nodes || !ep_nodes->is_array()) continue;
                for (const auto& episode : ep_nodes->as_array()) {
                    if (!episode.is_object()) continue;
                    auto su = jstr(episode, "sharingUrl");
                    if (!su) continue;
                    auto eurl = url_or_none(*su);
                    if (!eurl) continue;
                    Value extra = Value::object({});
                    auto eid = jstr(episode, "canonical");
                    if (eid) extra.set("id", Value(*eid));
                    const Value* teaser = jget(episode, "teaser");
                    if (teaser) {
                        auto et = jstr(*teaser, "title");
                        if (et) extra.set("title", Value(*et));
                    }
                    std::optional<std::string> edesc = jstr(episode, "leadParagraph");
                    if (!edesc && teaser) edesc = jstr(*teaser, "description");
                    if (edesc) extra.set("description", Value(*edesc));
                    auto eed = jstr(episode, "editorialDate");
                    if (eed) {
                        auto ets = parse_iso8601(*eed);
                        if (ets) extra.set("timestamp", Value(static_cast<double>(*ets)));
                    }
                    const Value* ep_info = jget(episode, "episodeInfo");
                    if (ep_info) {
                        auto en = jint_opt(jget(*ep_info, "episodeNumber"));
                        if (en) extra.set("episode_number", Value(static_cast<double>(*en)));
                        auto sn = jint_opt(jget(*ep_info, "seasonNumber"));
                        if (sn) extra.set("season_number", Value(static_cast<double>(*sn)));
                    }
                    entries.as_array().push_back(url_result(*eurl, "ZDF", std::nullopt, std::nullopt, false, extra));
                }
            }
            Value page_info = Value::object({});
            if (!nodes.empty()) {
                const Value* last = nodes.back();
                const Value* episodes = jget(*last, "episodes");
                if (episodes) {
                    const Value* pi = jget(*episodes, "pageInfo");
                    if (pi && pi->is_object()) page_info = *pi;
                }
            }
            auto has_next = jget(page_info, "hasNextPage");
            auto end_cursor = jget(page_info, "endCursor");
            if (!has_next || !has_next->is_bool() || !has_next->as_bool() || !end_cursor ||
                !end_cursor->is_string() || end_cursor->as_string().empty())
                break;
            cursor = end_cursor->as_string();
        }
    }
    auto ctitle = jstr(*collection_data, "title");
    std::string title = ctitle.value_or("");
    if (season_number) title = join_nonempty({title, "Season " + std::to_string(*season_number)}, " - ");
    auto info_text = jstr(*collection_data, "infoText");
    return playlist_result(entries, playlist_id, title, info_text);
IE_END

// ---- zattoo.py ----
// NOTE: no login machinery or cookie jar is available, so _perform_login
// and _initialize_pre_login are not ported. The power_guide_hash is read
// from the ctx params key "zattoo_power_guide_hash"; without it the
// extractor raises the same login-required error Python raises in
// _real_initialize. The 40 concrete classes (13 platforms x video/live/
// recordings + ZattooMovies) share one parameterized implementation.
static std::string zattoo_url_pattern(const std::string& host, const std::string& match,
                                      const std::string& qs, const std::string& base_re = "") {
    std::string esc_host;
    for (char c : host) {
        if (c == '.') esc_host += "\\.";
        else esc_host += c;
    }
    std::string pat = "https?://(?:www\\.)?" + esc_host + "/(?:[^?#]+\\?(?:[^#]+&)?" + qs +
                      "=(?P<vid2>" + match + ")";
    if (!base_re.empty()) pat += "|" + base_re + "/(?P<vid1>" + match + ")";
    else pat += "(?P<vid1>)";
    pat += ")";
    return pat;
}

static std::string zattoo_pgh(ExtractContext& ctx) {
    auto pgh = jstr(ctx.params, "zattoo_power_guide_hash");
    if (!pgh || pgh->empty())
        throw ExtractorError("An account is needed to access this media", true, "", std::nullopt);
    return *pgh;
}

static void zattoo_merge_subtitles(Value& target, const Value& subs) {
    if (!subs.is_object()) return;
    for (const auto& kv : subs.as_object()) {
        if (!kv.second.is_array()) continue;
        Value* arr = target.find(kv.first);
        if (!arr) {
            target.set(kv.first, Value::array({}));
            arr = target.find(kv.first);
        }
        for (const auto& e : kv.second.as_array()) arr->as_array().push_back(e);
    }
}

static std::pair<Value, Value> zattoo_extract_formats(
    ExtractContext& ctx, const std::string& api_host, const std::optional<std::string>& cid,
    const std::string& video_id, const std::optional<std::string>& record_id = std::nullopt,
    const std::optional<std::string>& ondemand_id = std::nullopt,
    const std::optional<std::string>& ondemand_termtoken = std::nullopt,
    const std::optional<std::string>& ondemand_type = std::nullopt, bool is_live = false) {
    std::string base = "https://" + api_host;
    std::string postdata_common = "https_watch_urls=True";
    std::string url;
    if (is_live) {
        postdata_common += "&timeshift=10800";
        url = base + "/zapi/watch/live/" + cid.value_or("");
    } else if (record_id) {
        url = base + "/zapi/watch/recording/" + *record_id;
    } else if (ondemand_id) {
        postdata_common += "&teasable_id=" + url_quote_plus(*ondemand_id) +
                           "&term_token=" + url_quote_plus(ondemand_termtoken.value_or("")) +
                           "&teasable_type=" + url_quote_plus(ondemand_type.value_or(""));
        url = base + "/zapi/watch/vod/video";
    } else {
        url = base + "/zapi/v3/watch/replay/" + cid.value_or("") + "/" + video_id;
    }
    Value formats = Value::array({});
    Value subtitles = Value::object({});
    for (const char* stream_type : {"dash", "hls7"}) {
        std::string postdata = postdata_common + "&stream_type=" + stream_type;
        auto data = download_json(ctx.fetch, url, video_id, std::nullopt, false, postdata);
        if (!data) continue;
        const Value* stream = jget(*data, "stream");
        if (!stream) continue;
        const Value* watch_urls = jget(*stream, "watch_urls");
        if (!watch_urls || !watch_urls->is_array()) continue;
        for (const auto& watch : watch_urls->as_array()) {
            if (!watch.is_object()) continue;
            auto watch_url = jstr(watch, "url");
            if (!watch_url) continue;
            auto wurl = url_or_none(*watch_url);
            if (!wurl) continue;
            auto audio_channel = jstr(watch, "audio_channel");
            std::optional<double> preference = (audio_channel && *audio_channel == "A")
                                                   ? std::optional<double>(1.0)
                                                   : std::nullopt;
            auto maxrate = jint_opt(jget(watch, "maxrate"));
            std::vector<std::optional<std::string>> fid_parts = {stream_type};
            if (maxrate) fid_parts.push_back(std::to_string(*maxrate));
            if (audio_channel) fid_parts.push_back(*audio_channel);
            std::string format_id = join_nonempty(fid_parts, "-");
            std::vector<Value> this_formats;
            if (std::string(stream_type) == "dash") {
                ManifestOpts o;
                o.mpd_id = format_id;
                o.fatal = false;
                auto p = ctx.mpd_formats_and_subtitles(*wurl, video_id, o);
                this_formats = p.first;
                zattoo_merge_subtitles(subtitles, p.second);
            } else {
                M3u8Opts o;
                o.ext = "mp4";
                o.m3u8_id = format_id;
                o.fatal = false;
                auto p = ctx.m3u8_formats_and_subtitles(*wurl, video_id, o);
                this_formats = p.first;
                zattoo_merge_subtitles(subtitles, p.second);
            }
            for (auto& f : this_formats) {
                if (preference) f.set("quality", Value(*preference));
                else f.set("quality", Value());
                formats.as_array().push_back(f);
            }
        }
    }
    return {formats, subtitles};
}

static std::pair<std::string, Value> zattoo_cid_and_video_info(
    ExtractContext& ctx, const std::string& api_host, const std::string& pgh,
    const std::string& video_id) {
    auto data = ctx.json("https://" + api_host + "/zapi/v2/cached/program/power_details/" + pgh,
                         video_id, true, std::nullopt,
                         {{"program_ids", video_id}, {"complete", "True"}});
    if (!data) throw ExtractorError("Unable to download video information", false, "", video_id);
    const Value* programs = jget(*data, "programs");
    if (!programs || !programs->is_array() || programs->as_array().empty())
        throw ExtractorError("Unable to extract video information", false, "", video_id);
    const Value& p = programs->as_array()[0];
    std::string cid = jstr(p, "cid").value_or("");
    Value info = Value::object({});
    info.set("id", Value(video_id));
    std::optional<std::string> title = jstr(p, "t");
    if (!title) title = jstr(p, "et");
    if (title) info.set("title", Value(*title));
    auto desc = jstr(p, "d");
    if (desc) info.set("description", Value(*desc));
    auto thumb = jstr(p, "i_url");
    if (thumb) info.set("thumbnail", Value(*thumb));
    auto creator = jstr(p, "channel_name");
    if (creator) info.set("creator", Value(*creator));
    auto episode = jstr(p, "et");
    if (episode) info.set("episode", Value(*episode));
    auto en = jint_opt(jget(p, "e_no"));
    if (en) info.set("episode_number", Value(static_cast<double>(*en)));
    auto sn = jint_opt(jget(p, "s_no"));
    if (sn) info.set("season_number", Value(static_cast<double>(*sn)));
    auto year = jint_opt(jget(p, "year"));
    if (year) info.set("release_year", Value(static_cast<double>(*year)));
    const Value* cats = jget(p, "c");
    if (cats && cats->is_array()) info.set("categories", *cats);
    const Value* tags = jget(p, "g");
    if (tags && tags->is_array()) info.set("tags", *tags);
    return {cid, info};
}

static std::string zattoo_extract_cid(ExtractContext& ctx, const std::string& api_host,
                                      const std::string& pgh, const std::string& video_id,
                                      const std::string& channel_name) {
    auto data = ctx.json("https://" + api_host + "/zapi/v2/cached/channels/" + pgh, video_id, true,
                         std::nullopt, {{"details", "False"}});
    if (!data) throw ExtractorError("Unable to download channel list", false, "", video_id);
    const Value* groups = jget(*data, "channel_groups");
    if (!groups || !groups->is_array())
        throw ExtractorError("Could not extract channel id", false, "", video_id);
    for (const auto& grp : groups->as_array()) {
        if (!grp.is_object()) continue;
        const Value* channels = jget(grp, "channels");
        if (!channels || !channels->is_array()) continue;
        for (const auto& chan : channels->as_array()) {
            if (!chan.is_object()) continue;
            auto cid = jstr(chan, "cid");
            if (!cid) continue;
            auto alias = jstr(chan, "display_alias");
            if ((alias && *alias == channel_name) || *cid == channel_name) return *cid;
        }
    }
    throw ExtractorError("Could not extract channel id", false, "", video_id);
}

class ZattooGenericIE : public InfoExtractor {
public:
    ZattooGenericIE(std::string key, std::string api_host, std::string pattern, std::string type)
        : key_(std::move(key)), api_host_(std::move(api_host)), pattern_(std::move(pattern)),
          type_(std::move(type)) {}
    std::string ie_key() const override { return key_; }
    std::string valid_url() const override { return pattern_; }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string pgh = zattoo_pgh(ctx);
        auto mv = match_valid_url(url);
        const auto& groups = mv.second;
        std::string vid2 = groups.size() > 1 ? groups[1] : "";
        std::string vid1 = groups.size() > 2 ? groups[2] : "";
        std::string eff_id = !vid2.empty() ? vid2 : vid1;
        if (type_ == "video") {
            auto [cid, info] = zattoo_cid_and_video_info(ctx, api_host_, pgh, eff_id);
            auto [formats, subtitles] =
                zattoo_extract_formats(ctx, api_host_, cid, eff_id, std::nullopt);
            info.set("formats", formats);
            info.set("subtitles", subtitles);
            return info;
        }
        if (type_ == "live") {
            std::string cid = zattoo_extract_cid(ctx, api_host_, pgh, eff_id, eff_id);
            auto [formats, subtitles] =
                zattoo_extract_formats(ctx, api_host_, cid, cid, std::nullopt, std::nullopt,
                                       std::nullopt, std::nullopt, true);
            Value out = Value::object({});
            out.set("id", Value(eff_id));
            out.set("title", Value(eff_id));
            out.set("is_live", Value(true));
            out.set("formats", formats);
            out.set("subtitles", subtitles);
            return out;
        }
        if (type_ == "record") {
            auto playlist = ctx.json("https://" + api_host_ + "/zapi/v2/playlist", eff_id, true);
            if (!playlist) throw ExtractorError("Unable to download playlist", false, "", eff_id);
            std::optional<std::string> video_id;
            const Value* recordings = jget(*playlist, "recordings");
            if (recordings && recordings->is_array()) {
                for (const auto& item : recordings->as_array()) {
                    if (!item.is_object()) continue;
                    auto pid = jget(item, "program_id");
                    if (!pid) continue;
                    auto iid = jget(item, "id");
                    if (!iid) continue;
                    std::string pid_s, iid_s;
                    if (pid->is_number()) pid_s = std::to_string(static_cast<long long>(pid->as_number()));
                    else if (pid->is_string()) pid_s = pid->as_string();
                    if (iid->is_number()) iid_s = std::to_string(static_cast<long long>(iid->as_number()));
                    else if (iid->is_string()) iid_s = iid->as_string();
                    if (!pid_s.empty() && iid_s == eff_id) { video_id = pid_s; break; }
                }
            }
            if (!video_id) throw ExtractorError("Could not extract video id from recording", false, "", eff_id);
            auto [cid, info] = zattoo_cid_and_video_info(ctx, api_host_, pgh, *video_id);
            auto [formats, subtitles] =
                zattoo_extract_formats(ctx, api_host_, cid, *video_id, eff_id);
            info.set("formats", formats);
            info.set("subtitles", subtitles);
            return info;
        }
        // ondemand
        auto data = ctx.json("https://" + api_host_ + "/zapi/vod/movies/" + eff_id, eff_id, true);
        if (!data) throw ExtractorError("Unable to download ondemand information", false, "", eff_id);
        Value info = Value::object({});
        info.set("id", Value(eff_id));
        auto title = jstr(*data, "title");
        if (title) info.set("title", Value(*title));
        auto desc = jstr(*data, "description");
        if (desc) info.set("description", Value(*desc));
        auto dur = jint_opt(jget(*data, "duration"));
        if (dur) info.set("duration", Value(static_cast<double>(*dur)));
        auto year = jint_opt(jget(*data, "year"));
        if (year) info.set("release_year", Value(static_cast<double>(*year)));
        auto en = jint_opt(jget(*data, "episode_number"));
        if (en) info.set("episode_number", Value(static_cast<double>(*en)));
        auto sn = jint_opt(jget(*data, "season_number"));
        if (sn) info.set("season_number", Value(static_cast<double>(*sn)));
        const Value* cats = jget(*data, "categories");
        if (cats && cats->is_array()) info.set("categories", *cats);
        std::string token, otype;
        const Value* tc = jget(*data, "terms_catalog");
        if (tc && tc->is_array() && !tc->as_array().empty()) {
            const Value* terms = jget(tc->as_array()[0], "terms");
            if (terms && terms->is_array() && !terms->as_array().empty())
                token = jstr(terms->as_array()[0], "token").value_or("");
        }
        otype = jstr(*data, "type").value_or("");
        auto [formats, subtitles] = zattoo_extract_formats(ctx, api_host_, std::nullopt, eff_id,
                                                           std::nullopt, eff_id, token, otype);
        info.set("formats", formats);
        info.set("subtitles", subtitles);
        return info;
    }

private:
    std::string key_;
    std::string api_host_;
    std::string pattern_;
    std::string type_;
};

}  // namespace

void register_group17_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out) {
    out.push_back(std::make_shared<YahooSearchIE>());
    out.push_back(std::make_shared<YoukuIE>());
    out.push_back(std::make_shared<YoukuShowIE>());
    out.push_back(std::make_shared<ZanIE>());
    // Track before Album: Album.suitable() is False when Track matches.
    out.push_back(std::make_shared<YandexMusicTrackIE>());
    out.push_back(std::make_shared<YandexMusicAlbumIE>());
    out.push_back(std::make_shared<YandexMusicPlaylistIE>());
    out.push_back(std::make_shared<YandexMusicArtistTracksIE>());
    out.push_back(std::make_shared<YandexMusicArtistAlbumsIE>());
    out.push_back(std::make_shared<ZingMp3IE>());
    out.push_back(std::make_shared<ZingMp3AlbumIE>());
    out.push_back(std::make_shared<ZingMp3ChartHomeIE>());
    out.push_back(std::make_shared<ZingMp3WeekChartIE>());
    out.push_back(std::make_shared<ZingMp3ChartMusicVideoIE>());
    out.push_back(std::make_shared<ZingMp3UserIE>());
    out.push_back(std::make_shared<ZingMp3HubIE>());
    out.push_back(std::make_shared<ZingMp3LiveRadioIE>());
    out.push_back(std::make_shared<ZingMp3PodcastEpisodeIE>());
    out.push_back(std::make_shared<ZingMp3PodcastIE>());
    out.push_back(std::make_shared<XHamsterIE>());
    out.push_back(std::make_shared<XHamsterEmbedIE>());
    out.push_back(std::make_shared<XHamsterUserIE>());
    // ZDFIE before ZDFChannelIE: Channel.suitable() is False when ZDFIE matches.
    out.push_back(std::make_shared<ZDFIE>());
    out.push_back(std::make_shared<ZDFChannelIE>());
    // Zattoo: 13 platforms x video/live/recordings + ZattooMovies.
    // Video before Live: Live.suitable() is False when Video matches.
    struct ZattooPlatform {
        const char* prefix;
        const char* host;
        const char* api_host;
    };
    static const ZattooPlatform kPlatforms[] = {
        {"Zattoo", "zattoo.com", "zattoo.com"},
        {"NetPlusTV", "netplus.tv", "www.netplus.tv"},
        {"MNetTV", "tvplus.m-net.de", "tvplus.m-net.de"},
        {"WalyTV", "player.waly.tv", "player.waly.tv"},
        {"BBVTV", "bbv-tv.net", "www.bbv-tv.net"},
        {"VTXTV", "vtxtv.ch", "www.vtxtv.ch"},
        {"GlattvisionTV", "iptv.glattvision.ch", "iptv.glattvision.ch"},
        {"SAKTV", "saktv.ch", "www.saktv.ch"},
        {"EWETV", "tvonline.ewe.de", "tvonline.ewe.de"},
        {"QuantumTV", "quantum-tv.com", "www.quantum-tv.com"},
        {"OsnatelTV", "tvonline.osnatel.de", "tvonline.osnatel.de"},
        {"EinsUndEinsTV", "1und1.tv", "www.1und1.tv"},
        {"SaltTV", "tv.salt.ch", "tv.salt.ch"},
    };
    for (const auto& p : kPlatforms) {
        out.push_back(std::make_shared<ZattooGenericIE>(
            p.prefix, p.api_host,
            zattoo_url_pattern(p.host, R"(\d+)", "program", "(?:program|watch)/[^/]+"), "video"));
        out.push_back(std::make_shared<ZattooGenericIE>(
            std::string(p.prefix) + "Live", p.api_host,
            zattoo_url_pattern(p.host, R"([^/?&#]+)", "channel", "live"), "live"));
        out.push_back(std::make_shared<ZattooGenericIE>(
            std::string(p.prefix) + "Recordings", p.api_host,
            zattoo_url_pattern(p.host, R"(\d+)", "recording"), "record"));
    }
    out.push_back(std::make_shared<ZattooGenericIE>(
        "ZattooMovies", "zattoo.com",
        zattoo_url_pattern("zattoo.com", R"(\w+)", "movie_id", "vod/movies"), "ondemand"));
}

}  // namespace ytdlp
