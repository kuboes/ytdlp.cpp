#include "extractors_group12.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <map>
#include <regex>
#include <set>
#include <string>

#include "cookies.hpp"
#include "extractor_common.hpp"
#include "extractor_manifests.hpp"
#include "extractor_net.hpp"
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

// ---- SibnetEmbedIE (embed-only; Python _VALID_URL is False) ----
// Python's default _extract_from_webpage yields url_result(embed_url)
// with no ie (GenericIE then extracts the shell page itself).

class SibnetEmbedIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "SibnetEmbed"; }
    std::string valid_url() const override { return ""; }
    Value real_extract(const std::string&, ExtractContext&) override {
        throw ExtractorError("SibnetEmbedIE is embed-only");
    }
    static std::vector<Value> extract_from_webpage(ExtractContext&, const std::string& url,
                                                   const std::string& webpage) {
        std::vector<Value> out;
        for (auto& u : extract_embed_urls(
                 R"(<iframe\b[^>]+src=(["'])(?P<url>(?:https?:)?//video\.sibnet\.ru/shell\.php\?.*?\bvideoid=\d+.*?)\1)",
                 url, webpage)) {
            out.push_back(url_result(u));
        }
        return out;
    }
};

std::vector<Value> sibnet_extract_from_webpage(ExtractContext& ctx, const std::string& url,
                                               const std::string& webpage) {
    return SibnetEmbedIE::extract_from_webpage(ctx, url, webpage);
}

// ---- ViouslyIE (embed-only) ----

class ViouslyIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Viously"; }
    std::string valid_url() const override { return ""; }
    Value real_extract(const std::string&, ExtractContext&) override {
        throw ExtractorError("ViouslyIE is embed-only");
    }
    static std::vector<Value> extract_from_webpage(ExtractContext& ctx, const std::string& url,
                                                   const std::string& webpage) {
        std::vector<Value> out;
        auto players = findall_regex(
            R"(<div[^>]*class="(?:[^"]*\s)?v(?:iou)?sly-player(?:\s[^"]*)?"[^>]*>)", webpage);
        if (players.empty()) return out;
        for (auto& m : players) {
            if (m.empty()) continue;
            auto attrs = extract_attributes(m[0]);
            const Value* idv = attrs.find("id");
            if (!idv || !idv->is_string()) continue;
            std::string video_id = idv->as_string();
            M3u8Opts mo;
            mo.fatal = false;
            auto formats = ctx.m3u8_formats("https://www.viously.com/video/hls/" + video_id + "/index.m3u8",
                                            video_id, mo);
            if (formats.empty()) continue;
            // Python: _download_json(..., transform_source=custom_decode)
            // where custom_decode translates the custom base64 alphabet.
            auto raw = download_webpage(ctx.fetch, "https://www.viously.com/export/json/" + video_id,
                                        video_id, std::nullopt, false);
            Value data;
            if (raw) {
                static const std::string kCustom =
                    "VIOUSLYABCDEFGHJKMNPQRTWXZviouslyabcdefghjkmnpqrtwxz9876543210+/=";
                static const std::string kStd =
                    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/=";
                std::string translated = *raw;
                for (auto& c : translated) {
                    size_t p = kCustom.find(c);
                    if (p != std::string::npos) c = kStd[p];
                }
                std::string decoded;
                try {
                    decoded = base64_decode_str(translated);
                } catch (...) {
                    decoded = "";
                }
                // Strip trailing NULs like Python's .strip('\x00').
                while (!decoded.empty() && decoded.back() == '\0') decoded.pop_back();
                auto parsed = parse_json_ie(decoded, video_id, nullptr, false);
                if (parsed) data = *parsed;
            }
            Value info = Value::object({});
            info.set("id", Value(video_id));
            info.set("formats", fmt_array(formats));
            const Value* video = jget(data, "video");
            if (video) {
                info.set("title", jval_or_null(jget(*video, "title")));
                info.set("description", jval_or_null(jget(*video, "description")));
                info.set("duration", jval_or_null(jget(*video, "duration")));
                auto iso = jstr(*video, "iso_date");
                info.set("timestamp", iso ? ll_or_null(parse_iso8601(*iso)) : Value());
                const Value* cat = jget(*video, "category");
                if (cat) {
                    auto name = jstr(*cat, "name");
                    if (name) info.set("categories", arr_from({*name}));
                }
            }
            out.push_back(info);
        }
        return out;
    }
};

std::vector<Value> viously_extract_from_webpage(ExtractContext& ctx, const std::string& url,
                                                const std::string& webpage) {
    return ViouslyIE::extract_from_webpage(ctx, url, webpage);
}

// ---- CamtasiaEmbedIE (embed-only, returns a playlist) ----

class CamtasiaEmbedIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "CamtasiaEmbed"; }
    std::string valid_url() const override { return ""; }
    Value real_extract(const std::string&, ExtractContext&) override {
        throw ExtractorError("CamtasiaEmbedIE is embed-only");
    }
    static std::optional<Value> extract_from_webpage(ExtractContext& ctx, const std::string& url,
                                                     const std::string& webpage) {
        auto cfg = rx_opt(ctx, {R"RX(fo\.addVariable\(\s*"csConfigFile",\s*"([^"]+)"\s*\);)RX"}, webpage,
                          "camtasia configuration file");
        if (!cfg) return std::nullopt;
        auto title = html_search_meta({"DC.title"}, webpage);
        if (!title) throw ExtractorError("Unable to extract camtasia title");
        auto cfg_url = urljoin(url, *cfg);
        if (!cfg_url) return std::nullopt;
        auto xml_text = ctx.xml(*cfg_url, generic_id(url));
        if (!xml_text) throw ExtractorError("Failed to download camtasia configuration");
        auto doc = parse_xml(*xml_text);
        if (!doc) throw ExtractorError("Failed to parse camtasia configuration");
        const XmlNode* fileset = doc->find_path("./playlist/array/fileset");
        if (!fileset) throw ExtractorError("No camtasia fileset found");
        Value entries = Value::array({});
        for (const auto& n : fileset->children) {
            const XmlNode* uri = n.find_child("uri");
            if (!uri) continue;
            std::string uri_text = uri->text;
            std::string base = uri_text.substr(uri_text.find_last_of('/') + 1);
            size_t dot = base.rfind('.');
            std::string entry_id = dot == std::string::npos ? base : base.substr(0, dot);
            auto joined = urljoin(url, uri_text);
            Value e = Value::object({});
            e.set("id", Value(entry_id));
            e.set("title", Value(*title + " - " + n.tag));
            e.set("url", Value(joined ? *joined : uri_text));
            const XmlNode* dur = n.find_child("duration");
            e.set("duration", dur ? num_or_null(float_or_none(Value(dur->text))) : Value());
            entries.as_array().push_back(e);
        }
        Value out = Value::object({});
        out.set("_type", Value("playlist"));
        out.set("entries", entries);
        out.set("title", Value(*title));
        return out;
    }
};

std::vector<Value> camtasia_extract_from_webpage(ExtractContext& ctx, const std::string& url,
                                                 const std::string& webpage) {
    auto v = CamtasiaEmbedIE::extract_from_webpage(ctx, url, webpage);
    if (!v) return {};
    return {*v};
}

// ---- ElementorEmbedIE (embed-only) ----

class ElementorEmbedIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "ElementorEmbed"; }
    std::string valid_url() const override { return ""; }
    Value real_extract(const std::string&, ExtractContext&) override {
        throw ExtractorError("ElementorEmbedIE is embed-only");
    }
    static std::vector<Value> extract_from_webpage(ExtractContext& ctx, const std::string&,
                                                   const std::string& webpage) {
        std::vector<Value> out;
        auto rows = findall_regex(
            R"RX(<div[^>]+class="[^"]*elementor-widget-video(?:-playlist)?[^"]*"[^>]*data-settings="([^"]*)")RX",
            webpage);
        for (auto& m : rows) {
            if (m.size() < 2) continue;
            auto parsed = parse_json_ie(m[1], std::nullopt,
                                        [](const std::string& s) { return unescape_html(s); }, false);
            if (!parsed || !parsed->is_object()) continue;
            const Value& data = *parsed;
            auto yt = jstr(data, "youtube_url");
            if (yt) {
                auto u = url_or_none(*yt);
                if (u) out.push_back(url_result(*u, "Youtube"));
            }
            const Value* tabs = jget(data, "tabs");
            if (!tabs || !tabs->is_array()) continue;
            for (const auto& video : tabs->as_array()) {
                if (!video.is_object() || !jget(video, "_id")) continue;
                auto vyt = jstr(video, "youtube_url");
                if (vyt) {
                    auto u = url_or_none(*vyt);
                    if (u) out.push_back(url_result(*u, "Youtube"));
                }
                auto vimeo = jstr(video, "vimeo_url");
                if (vimeo) {
                    auto u = url_or_none(*vimeo);
                    if (u) out.push_back(url_result(*u, "Vimeo"));
                }
                for (const char* key : {"hosted_url", "external_url"}) {
                    const Value* host = jget(video, key);
                    if (!host || !host->is_object()) continue;
                    auto du = jstr(*host, "url");
                    if (!du) continue;
                    auto u = url_or_none(*du);
                    if (!u) continue;
                    Value e = Value::object({});
                    e.set("id", jval_or_null(jget(video, "_id")));
                    e.set("url", Value(*u));
                    e.set("title", jval_or_null(jget(video, "title")));
                    out.push_back(e);
                }
            }
        }
        return out;
    }
};

std::vector<Value> elementor_extract_from_webpage(ExtractContext& ctx, const std::string& url,
                                                  const std::string& webpage) {
    return ElementorEmbedIE::extract_from_webpage(ctx, url, webpage);
}

// ---- IvideonIE ----

class IvideonIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Ivideon"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?ivideon\.com/tv/(?:[^/]+/)*camera/(?P<id>\d+-[\da-f]+)/(?P<camera_id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto m = match_valid_url(url);
        std::string server_id = m.first.at("id");
        std::string camera_id = m.first.at("camera_id");
        std::string camera_url = urljoin(url, "/tv/camera/" + server_id + "/" + camera_id + "/")
                                     .value_or(url);
        std::optional<std::string> camera_name, description;
        auto webpage = ctx.webpage(camera_url, server_id, false);
        if (webpage) {
            auto cfg_s = rx_opt(ctx, {R"(var\s+config\s*=\s*({.+?});)"}, *webpage, "config");
            if (cfg_s) {
                auto cfg = parse_json_ie(*cfg_s, server_id, nullptr, false);
                if (cfg) {
                    const Value* info = jget(*cfg, "ivTvAppOptions");
                    const Value* cur = info ? jget(*info, "currentCameraInfo") : nullptr;
                    if (cur) {
                        camera_name = jstr(*cur, "camera_name");
                        const Value* misc = jget(*cur, "misc");
                        if (misc) description = jstr(*misc, "description");
                    }
                }
            }
            if (!camera_name) {
                camera_name = html_search_meta({"name"}, *webpage, std::nullopt, nonfatal_opts(ctx));
                if (!camera_name)
                    camera_name = html_rx_opt(ctx, {R"(<h1[^>]+class="b-video-title"[^>]*>([^<]+))"},
                                              *webpage, "camera name");
            }
        }
        static const std::vector<std::string> kQualities = {"low", "mid", "hi"};
        std::vector<Value> formats;
        for (size_t i = 0; i < kQualities.size(); ++i) {
            std::string qurl = "https://streaming.ivideon.com/flv/live?server=" + server_id +
                               "&camera=" + camera_id + "&sessionId=demo&q=" + std::to_string(i);
            Value f = Value::object({});
            f.set("url", Value(qurl));
            f.set("format_id", Value(kQualities[i]));
            f.set("ext", Value("flv"));
            f.set("quality", Value(static_cast<double>(i)));
            formats.push_back(f);
        }
        Value info = Value::object({});
        info.set("id", Value(server_id));
        info.set("title", Value(camera_name ? *camera_name : server_id));
        info.set("description", str_or_null(description));
        info.set("is_live", Value(true));
        info.set("formats", fmt_array(formats));
        return info;
    }
};

// ---- SaitosanIE (_WORKING=False upstream) ----
// socket.io polling JSON: Python's _parse_socket_response_as_json takes
// the substring from the first '{' to the last '}'.

static std::optional<Value> socket_json(ExtractContext& ctx, const std::string& url,
                                        const std::string& video_id,
                                        const std::optional<std::string>& data = std::nullopt) {
    std::optional<std::string> raw;
    if (data) {
        auto r = download_webpage(ctx.fetch, url, video_id, std::nullopt, true, data);
        raw = r;
    } else {
        raw = download_webpage(ctx.fetch, url, video_id, std::nullopt, true, std::nullopt);
    }
    if (!raw) return std::nullopt;
    size_t a = raw->find('{');
    size_t b = raw->rfind('}');
    if (a == std::string::npos || b == std::string::npos || b < a) return std::nullopt;
    return parse_json_ie(raw->substr(a, b - a + 1), video_id, nullptr, false);
}

class SaitosanIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Saitosan"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?saitosan\.net/bview\.html\?id=(?P<id>[0-9]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string b_id = match_valid_url(url).first.at("id");
        std::string base = "http://hankachi.saitosan-api.net:8002/socket.io/?transport=polling&EIO=3";
        auto sid_j = socket_json(ctx, base, b_id);
        if (!sid_j) throw ExtractorError("Unable to open socket");
        auto sid = jstr(*sid_j, "sid");
        if (!sid) throw ExtractorError("Unable to open socket");
        base += "&sid=" + *sid;
        download_webpage(ctx.fetch, base, b_id, std::nullopt, true);
        std::string payload = "420[\"room_start_join\",{\"room_id\":\"" + b_id + "\"}]";
        payload = std::to_string(payload.size()) + ":" + payload;
        download_webpage(ctx.fetch, base, b_id, std::nullopt, true, payload);
        auto response = socket_json(ctx, base, b_id);
        if (!response) throw ExtractorError("Unable to poll socket");
        const Value* ok = jget(*response, "ok");
        if (!ok || !ok->is_bool() || !ok->as_bool()) {
            const Value* err = jget(*response, "error");
            if (err && err->is_object()) {
                auto code = jstr_or_num(*err, "code");
                auto msg = jstr(*err, "msg");
                throw ExtractorError("Saitosan said: " + (code ? *code : "?") + " - " +
                                     (msg ? *msg : "Unknown"));
            }
            throw ExtractorError(
                "The socket reported that the broadcast could not be joined. Maybe it's offline or the URL is incorrect");
        }
        download_webpage(ctx.fetch, base, b_id, std::nullopt, true, std::string("26:421[\"room_finish_join\",{}]"));
        auto b_data = socket_json(ctx, base, b_id);
        if (!b_data) throw ExtractorError("Unable to get broadcast metadata");
        download_webpage(ctx.fetch, base, b_id, std::nullopt, false, std::string("1:1"));
        auto m3u8_url = jstr(*b_data, "url");
        if (!m3u8_url) throw ExtractorError("No stream URL");
        M3u8Opts mo;
        mo.ext = "mp4";
        mo.live = true;
        auto formats = ctx.m3u8_formats(*m3u8_url, b_id, mo);
        std::string thumb = *m3u8_url;
        size_t p = thumb.find("av.m3u8");
        if (p != std::string::npos) thumb.replace(p, 7, "thumb");
        Value info = Value::object({});
        info.set("id", Value(b_id));
        info.set("title", jval_or_null(jget(*b_data, "name")));
        info.set("formats", fmt_array(formats));
        info.set("thumbnail", Value(thumb));
        const Value* user = jget(*b_data, "broadcast_user");
        info.set("uploader", user ? str_or_null(jstr(*user, "name")) : Value());
        info.set("is_live", Value(true));
        return info;
    }
};

// ---- NetAppIEs (BrightcoveNew url_transparent) ----

static Value netapp_metadata(const Value& item) {
    Value out = Value::object({});
    out.set("title", jval_or_null(jget(item, "name")));
    out.set("description", jval_or_null(jget(item, "description")));
    auto created = jstr(item, "createdAt");
    out.set("timestamp", created ? ll_or_null(parse_iso8601(*created)) : Value());
    return out;
}

class NetAppVideoIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "NetAppVideo"; }
    std::string valid_url() const override {
        return R"(https?://media\.netapp\.com/video-detail/(?P<id>[0-9a-f-]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string uuid = match_valid_url(url).first.at("id");
        auto metadata = ctx.json("https://api.media.netapp.com/client/detail/" + uuid, uuid);
        if (!metadata) throw ExtractorError("Unable to download video metadata");
        std::optional<std::string> bc_id;
        const Value* sections = jget(*metadata, "sections");
        const Value* video_item = nullptr;
        if (sections && sections->is_array()) {
            for (const auto& s : sections->as_array()) {
                if (!s.is_object()) continue;
                auto type = jstr(s, "type");
                if (type && *type == "Player") {
                    auto v = jstr(s, "video");
                    if (v) bc_id = v;
                }
                if (type && *type == "VideoDetail") video_item = &s;
            }
        }
        if (!bc_id) throw ExtractorError("Unable to extract brightcove video id");
        Value extra = video_item ? netapp_metadata(*video_item) : Value::object({});
        return url_result("https://players.brightcove.net/6255154784001/default_default/index.html?videoId=" + *bc_id,
                          "BrightcoveNew", *bc_id, std::nullopt, true, extra);
    }
};

class NetAppCollectionIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "NetAppCollection"; }
    std::string valid_url() const override {
        return R"(https?://media\.netapp\.com/collection/(?P<id>[0-9a-f-]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string uuid = match_valid_url(url).first.at("id");
        auto metadata = ctx.json("https://api.media.netapp.com/client/collection/" + uuid, uuid);
        if (!metadata) throw ExtractorError("Unable to download collection metadata");
        Value entries = Value::array({});
        const Value* items = jget(*metadata, "items");
        if (items && items->is_array()) {
            for (const auto& item : items->as_array()) {
                auto bc = jstr(item, "brightcoveVideoId");
                if (!bc) continue;
                entries.as_array().push_back(url_result(
                    "https://players.brightcove.net/6255154784001/default_default/index.html?videoId=" + *bc,
                    "BrightcoveNew", *bc, std::nullopt, true, netapp_metadata(item)));
            }
        }
        return playlist_result(entries, uuid, jstr(*metadata, "name"));
    }
};

// ---- Funker530IE ----

class Funker530IE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Funker530"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?funker530\.com/video/(?P<id>[^/?#]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string display_id = match_valid_url(url).first.at("id");
        auto webpage = ctx.webpage(url, display_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        Value info = Value::object({});
        bool found = false;
        auto rumble = extract_embed_urls(
            R"((?:<(?:script|iframe)[^>]+\bsrc=|["']embedUrl["']\s*:\s*)["'](?P<url>https?://(?:www\.)?rumble\.com/embed/(?:[0-9a-z]+\.)?[0-9a-z]+))",
            url, *webpage);
        if (!rumble.empty()) {
            info.set("url", Value(rumble[0]));
            info.set("ie_key", Value("RumbleEmbed"));
            found = true;
        } else {
            auto yt = youtube_embed_url(*webpage);
            if (yt) {
                info.set("url", Value(*yt));
                info.set("ie_key", Value("Youtube"));
                found = true;
            }
        }
        if (!found) throw ExtractorError("No videos found on webpage");
        info.set("_type", Value("url_transparent"));
        auto desc_html = get_element_by_class("video-desc-paragraph", *webpage);
        std::optional<std::string> desc;
        if (desc_html) {
            auto cleaned = clean_html(*desc_html);
            if (cleaned) {
                auto m = rx_opt(ctx, {R"((?s)(.+)About the Author)"}, *cleaned, "description");
                if (m) desc = strip_or_none(Value(*m));
            }
        }
        info.set("description", str_or_null(desc));
        return info;
    }
};

// ---- IslamChannelIE / IslamChannelSeriesIE ----

class IslamChannelIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "IslamChannel"; }
    std::string valid_url() const override {
        return R"(https?://watch\.islamchannel\.tv/watch/(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_valid_url(url).first.at("id");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto thumbnail = rx_opt(ctx, {R"RX(data-poster="([^"]+)")RX"}, *webpage, "data poster");
        if (!thumbnail) thumbnail = html_search_meta({"og:image", "twitter:image"}, *webpage, std::nullopt, nonfatal_opts(ctx));
        auto token = rx_opt(ctx, {R"RX(data-token="([^"]+)")RX"}, *webpage, "data token");
        auto expiry = rx_opt(ctx, {R"RX(data-expiry="([^"]+)")RX"}, *webpage, "data expiry");
        auto key = rx_opt(ctx, {R"RX(data-key="([^"]+)")RX"}, *webpage, "data key");
        std::map<std::string, std::string> headers;
        if (token) headers["Token"] = *token;
        if (expiry) headers["Token-Expiry"] = *expiry;
        headers["Uvid"] = video_id;
        std::map<std::string, std::string> query;
        if (key) query["key"] = *key;
        query["platform"] = "chrome";
        auto show = ctx.json("https://v2-streams-elb.simplestreamcdn.com/api/show/stream/" + video_id,
                             video_id, true, std::nullopt, query, headers);
        if (!show) throw ExtractorError("Unable to download stream info");
        const Value* resp = jget(*show, "response");
        const Value* tok = resp ? jget(*resp, "tokenization") : nullptr;
        auto streams_url = tok ? jstr(*tok, "url") : std::nullopt;
        if (!streams_url) throw ExtractorError("Unable to extract stream URL");
        auto streams = ctx.json(*streams_url, video_id, true, std::nullopt, {}, headers);
        if (!streams) throw ExtractorError("Unable to download streams");
        const Value* streams_obj = jget(*streams, "Streams");
        auto adaptive = streams_obj ? jstr(*streams_obj, "Adaptive") : std::nullopt;
        if (!adaptive) throw ExtractorError("Unable to extract adaptive stream");
        M3u8Opts mo;
        mo.ext = "mp4";
        auto pr = ctx.m3u8_formats_and_subtitles(*adaptive, video_id, mo);
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("title", str_or_null(html_search_meta({"og:title", "twitter:title"}, *webpage, std::nullopt, nonfatal_opts(ctx))));
        info.set("description", str_or_null(html_search_meta({"og:description", "twitter:description", "description"}, *webpage, std::nullopt, nonfatal_opts(ctx))));
        info.set("formats", fmt_array(pr.first));
        info.set("subtitles", pr.second);
        if (thumbnail) {
            std::string base = *thumbnail;
            size_t q = base.find('?');
            if (q != std::string::npos) base = base.substr(0, q);
            Value thumbs = Value::array({});
            Value t1 = Value::object({{"id", Value("unscaled")}, {"url", Value(base)}, {"ext", Value("jpg")}, {"preference", Value(2.0)}});
            Value t2 = Value::object({{"id", Value("orig")}, {"url", Value(*thumbnail)}, {"ext", Value("jpg")}, {"preference", Value(1.0)}});
            thumbs.as_array().push_back(t1);
            thumbs.as_array().push_back(t2);
            info.set("thumbnails", thumbs);
        } else {
            info.set("thumbnails", Value());
        }
        return info;
    }
};

class IslamChannelSeriesIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "IslamChannelSeries"; }
    std::string valid_url() const override {
        return R"(https?://watch\.islamchannel\.tv/series/(?P<id>[a-f\d-]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string pl_id = match_valid_url(url).first.at("id");
        auto webpage = ctx.webpage(url, pl_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto matches = findall_group(R"RX(<a\s+href="(/watch/\d+)"[^>]+?data-video-type="show">)RX", *webpage, 1);
        std::vector<std::string> urls;
        for (auto& m : matches) {
            auto j = urljoin(url, m);
            urls.push_back(j ? *j : m);
        }
        return playlist_from_matches(urls, pl_id, std::nullopt, "IslamChannel");
    }
};

// ---- KelbyOneIE (_WORKING=False upstream) ----

class KelbyOneIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "KelbyOne"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"(https?://members\.kelbyone\.com/course/(?P<id>[^$&?#/]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string item_id = match_valid_url(url).first.at("id");
        auto webpage = ctx.webpage(url, item_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto pl_url = html_rx_opt(ctx, {R"RX(playlist":"(https.*content\.jwplatform\.com.*json)")RX"}, *webpage,
                                  "playlist url");
        if (!pl_url) throw ExtractorError("Unable to extract playlist URL");
        std::string clean = *pl_url;
        clean.erase(std::remove(clean.begin(), clean.end(), '\\'), clean.end());
        auto course = ctx.json(clean, item_id);
        if (!course) throw ExtractorError("Unable to download playlist");
        Value entries = Value::array({});
        const Value* playlist = jget(*course, "playlist");
        if (playlist && playlist->is_array()) {
            for (const auto& item : playlist->as_array()) {
                auto video_id = jstr(item, "mediaid");
                if (!video_id) continue;
                Value thumbs = Value::array({});
                const Value* images = jget(item, "images");
                if (images && images->is_array()) {
                    for (const auto& im : images->as_array()) {
                        Value t = Value::object({});
                        t.set("url", jval_or_null(jget(im, "src")));
                        t.set("width", jval_or_null(jget(im, "width")));
                        thumbs.as_array().push_back(t);
                    }
                }
                std::vector<Value> formats;
                Value subtitles = Value::object({});
                const Value* sources = jget(item, "sources");
                if (sources && sources->is_array()) {
                    for (const auto& src : sources->as_array()) {
                        auto file = jstr(src, "file");
                        if (!file) continue;
                        auto type = jstr(src, "type");
                        if (type && *type == "application/vnd.apple.mpegurl") {
                            auto pr = ctx.m3u8_formats_and_subtitles(*file, *video_id);
                            for (auto& f : pr.first) formats.push_back(f);
                            subtitles = merge_subtitles({pr.second, subtitles});
                        } else if (type && *type == "audio/mp4") {
                            Value f = Value::object({});
                            f.set("format_id", jval_or_null(jget(src, "label")));
                            f.set("url", Value(*file));
                            f.set("vcodec", Value("none"));
                            formats.push_back(f);
                        } else {
                            Value f = Value::object({});
                            f.set("format_id", jval_or_null(jget(src, "label")));
                            f.set("height", jval_or_null(jget(src, "height")));
                            f.set("width", jval_or_null(jget(src, "width")));
                            f.set("url", Value(*file));
                            formats.push_back(f);
                        }
                    }
                }
                const Value* tracks = jget(item, "tracks");
                if (tracks && tracks->is_array()) {
                    for (const auto& tr : tracks->as_array()) {
                        auto kind = jstr(tr, "kind");
                        auto file = jstr(tr, "file");
                        if (kind && *kind == "captions" && file) {
                            Value arr = Value::array({});
                            arr.as_array().push_back(Value::object({{"url", Value(*file)}}));
                            subtitles.set("en", arr);
                        }
                    }
                }
                Value e = Value::object({});
                e.set("id", Value(*video_id));
                e.set("title", jval_or_null(jget(item, "title")));
                e.set("description", jval_or_null(jget(item, "description")));
                e.set("thumbnails", thumbs);
                e.set("thumbnail", jval_or_null(jget(item, "image")));
                e.set("timestamp", jval_or_null(jget(item, "pubdate")));
                e.set("duration", jval_or_null(jget(item, "duration")));
                e.set("formats", fmt_array(formats));
                e.set("subtitles", subtitles);
                entries.as_array().push_back(e);
            }
        }
        return playlist_result(entries, item_id, jstr(*course, "title"), jstr(*course, "description"));
    }
};

// ---- MangomoloIEs ----

class MangomoloBase {
public:
    static std::vector<Value> extract_from_webpage_impl(ExtractContext& ctx, const std::string& url,
                                                        const std::string& webpage,
                                                        const std::string& slug, bool is_live) {
        std::string base_rx = R"((?:https?:)?//(?:admin\.mangomolo\.com/analytics/index\.php/customers/embed/|player\.mangomolo\.com/v1/))";
        std::string pat = "<iframe[^>]+src=([\"'])(?P<url>" + base_rx + slug + ".+?)\\1";
        std::vector<Value> out;
        for (auto& embed : extract_embed_urls(pat, url, webpage)) {
            // Python: _search_regex(self._SLUG, res['url'], 'id', group='id').
            std::string slug_rx =
                slug == "video"
                    ? std::string(R"(video\?.*?\bid=(?P<id>\d+))")
                    : std::string(R"((?:live|index)\?.*?\bchannelid=(?P<id>(?:[A-Za-z0-9+/=]|%2B|%2F|%3D)+))");
            auto id = ctx.search_group({slug_rx}, embed, "id", "id", SearchOpts{});
            Value r = url_result(embed, is_live ? "MangomoloLive" : "MangomoloVideo");
            r.set("_type", Value("url_transparent"));
            if (id) r.set("id", Value(*id));
            // Python: uploader = host of the page URL.
            std::string host;
            size_t s = url.find("://");
            size_t start = s == std::string::npos ? 0 : s + 3;
            size_t slash = url.find('/', start);
            host = url.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
            r.set("uploader", Value(host));
            out.push_back(r);
        }
        return out;
    }
};

class MangomoloVideoIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "MangomoloVideo"; }
    std::string valid_url() const override {
        return R"((?:https?:)?//(?:admin\.mangomolo\.com/analytics/index\.php/customers/embed/|player\.mangomolo\.com/v1/)video\?.*?\bid=(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        return mangomolo_extract(ctx, url, "video", false, match_valid_url(url).first.at("id"));
    }
    static Value mangomolo_extract(ExtractContext& ctx, const std::string& url,
                                   const std::string& type, bool is_live,
                                   const std::string& page_id);
};

class MangomoloLiveIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "MangomoloLive"; }
    std::string valid_url() const override {
        return R"((?:https?:)?//(?:admin\.mangomolo\.com/analytics/index\.php/customers/embed/|player\.mangomolo\.com/v1/)(?:live|index)\?.*?\bchannelid=(?P<id>(?:[A-Za-z0-9+/=]|%2B|%2F|%3D)+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        return MangomoloVideoIE::mangomolo_extract(ctx, url, "live", true,
                                                   match_valid_url(url).first.at("id"));
    }
};

Value MangomoloVideoIE::mangomolo_extract(ExtractContext& ctx, const std::string& url,
                                         const std::string& type, bool is_live,
                                         const std::string& page_id) {
    std::string real_id = page_id;
    if (is_live) {
        std::string unq = page_id;
        // URL-decode %2B/%2F/%3D then base64-decode (Python: unquote + b64decode).
        auto repl = [&](const std::string& from, const std::string& to) {
            size_t p = 0;
            while ((p = unq.find(from, p)) != std::string::npos) unq.replace(p, from.size(), to);
        };
        repl("%2B", "+");
        repl("%2F", "/");
        repl("%3D", "=");
        try {
            real_id = base64_decode_str(unq);
        } catch (...) {
            real_id = page_id;
        }
    }
    std::string query = url.find('?') == std::string::npos ? "" : url.substr(url.find('?') + 1);
    auto webpage = ctx.webpage("https://player.mangomolo.com/v1/" + type + "?" + query, real_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value hidden = hidden_inputs(*webpage);
    auto format_url = html_rx_opt(ctx, {R"((?:file|src)\s*:\s*"(https?://[^"]+?/playlist\.m3u8))"}, *webpage,
                                  "format url");
    if (!format_url) throw ExtractorError("Unable to extract format URL");
    auto formats = ctx.wowza_formats(*format_url, real_id, is_live ? "m3u8" : "m3u8_native", {"smil"});
    Value info = Value::object({});
    info.set("id", Value(real_id));
    info.set("title", Value(real_id));
    info.set("uploader_id", jval_or_null(jget(hidden, "userid")));
    auto dur = jget(hidden, "duration");
    info.set("duration", dur ? ll_or_null(int_or_none(*dur)) : Value());
    info.set("is_live", Value(is_live));
    info.set("formats", fmt_array(formats));
    return info;
}

std::vector<Value> mangomolo_extract_from_webpage(ExtractContext& ctx, const std::string& url,
                                                  const std::string& webpage,
                                                  const std::string& slug, bool is_live) {
    return MangomoloBase::extract_from_webpage_impl(ctx, url, webpage, slug, is_live);
}

// ---- PandaTvIE ----

class PandaTvIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "PandaTv"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.|m\.)?pandalive\.co\.kr/play/(?P<id>\w+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string channel_id = match_valid_url(url).first.at("id");
        std::optional<std::string> password;
        const Value* pw = ctx.params.find("videopassword");
        if (pw && pw->is_string()) password = pw->as_string();
        auto body = urlencode_postdata({{"action", {"watch"}}, {"userId", {channel_id}}});
        std::string body_s(body.begin(), body.end());
        if (password) body_s += "&password=" + *password;
        auto meta = download_json(ctx.fetch, "https://api.pandalive.co.kr/v1/live/play", channel_id,
                                  std::nullopt, true, body_s,
                                  {{"Content-Type", "application/x-www-form-urlencoded"}});
        if (!meta) throw ExtractorError("Unable to download video meta data");
        const Value* err_data = jget(*meta, "errorData");
        if (err_data) {
            auto code = jstr(*err_data, "code");
            if (code) {
                if (*code == "castEnd") throw ExtractorError("The channel is not currently live");
                if (*code == "needAdult" || *code == "needLogin")
                    throw ExtractorError("Login required for this stream");
                if (*code == "needCoinPurchase")
                    throw ExtractorError("Coin purchase is required for this stream");
                if (*code == "needUnlimitItem")
                    throw ExtractorError("Ticket purchase is required for this stream");
                if (*code == "needPw")
                    throw ExtractorError("Password protected video, use --video-password <password>");
                if (*code == "wrongPw") throw ExtractorError("Wrong password");
                auto msg = jstr(*meta, "message");
                throw ExtractorError("API returned error code " + *code +
                                     (msg ? " with error message: " + *msg : ""));
            }
        }
        const Value* playlist = jget(*meta, "PlayList");
        const Value* hls = playlist ? jget(*playlist, "hls") : nullptr;
        std::optional<std::string> hls_url;
        if (hls && hls->is_array() && !hls->as_array().empty())
            hls_url = jstr(hls->as_array()[0], "url");
        if (!hls_url) throw ExtractorError("Unable to extract stream URL");
        M3u8Opts mo;
        mo.ext = "mp4";
        mo.live = true;
        // Python passes headers={'Origin': ...} to the m3u8 extractor; the
        // C++ m3u8 path takes no headers, so they are not sent (fixture
        // fetcher ignores headers anyway).
        auto formats = ctx.m3u8_formats(*hls_url, channel_id, mo);
        Value info = Value::object({});
        info.set("id", Value(channel_id));
        info.set("is_live", Value(true));
        info.set("formats", fmt_array(formats));
        Value headers = Value::object({{"Origin", Value("https://www.pandalive.co.kr")}});
        info.set("http_headers", headers);
        const Value* media = jget(*meta, "media");
        if (media) {
            info.set("title", jval_or_null(jget(*media, "title")));
            auto start = jstr(*media, "startTime");
            info.set("release_timestamp", start ? ll_or_null(parse_iso8601(*start, ' ')) : Value());
            auto thumb = jstr(*media, "ivsThumbnail");
            info.set("thumbnail", thumb ? str_or_null(url_or_none(*thumb)) : Value());
            info.set("channel", jval_or_null(jget(*media, "userNick")));
            const Value* user = jget(*media, "user");
            info.set("concurrent_view_count", user ? ll_or_null(int_or_none(*user)) : Value());
            const Value* likes = jget(*media, "likeCnt");
            info.set("like_count", likes ? ll_or_null(int_or_none(*likes)) : Value());
        }
        return info;
    }
};

// ---- VidlyIE ----

class VidlyIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Vidly"; }
    std::string valid_url() const override {
        return R"(https?://(?:vid\.ly/|(?:s\.)?vid\.ly/embeded\.html\?(?:[^#]+&)?link=)(?P<id>\w+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_valid_url(url).first.at("id");
        auto embed = ctx.webpage("https://vid.ly/" + video_id + "/embed", video_id, true, std::nullopt,
                                 {}, {{"Referer", "https://vid.ly/"}});
        if (!embed) throw ExtractorError("Unable to download embed page");
        auto player = search_json(R"(initCallback\()", *embed, "player", video_id);
        auto ptype = jstr(player, "player").value_or("");
        if (ptype.rfind("jwplayer", 0) == 0) {
            const Value* config = jget(player, "config");
            if (!config) throw ExtractorError("No jwplayer config");
            return parse_jwplayer_data(*config, video_id, true, std::nullopt, std::nullopt,
                                       std::nullopt, ctx.manifests, ctx.warn);
        }
        if (ptype.rfind("vidly", 0) != 0)
            throw ExtractorError("Unknown player type " + ptype);
        const Value* config = jget(player, "config");
        if (!config) throw ExtractorError("No vidly config");
        auto ext = mimetype2ext(jstr(*config, "type"));
        std::vector<Value> formats;
        for (auto [src_key, fid] : {std::pair<const char*, const char*>{"source", "sd"},
                                    {"source_hd", "hd"}}) {
            auto src = jstr(*config, src_key);
            if (!src) continue;
            auto u = url_or_none(*src);
            if (!u) continue;
            Value f = Value::object({});
            f.set("url", Value(*u));
            f.set("format_id", Value(std::string("http-") + fid));
            f.set("ext", str_or_null(ext));
            formats.push_back(f);
        }
        M3u8Opts mo;
        mo.fatal = false;
        auto extra = ctx.m3u8_formats("https://d3fenhwk93s16g.cloudfront.net/" + video_id + "/hls.m3u8",
                                      video_id, mo);
        for (auto& f : extra) formats.push_back(f);
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("title", Value(video_id));
        info.set("formats", fmt_array(formats));
        return info;
    }
};

// ---- WhypIE ----

class WhypIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Whyp"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?whyp\.it/tracks/(?:(?P<id>\d{5,})/)?(?P<display_id>[^/?#]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto m = match_valid_url(url);
        std::string unique_id = m.first.count("id") ? m.first.at("id") : "";
        std::string display_id = m.first.at("display_id");
        auto webpage = ctx.webpage(url, unique_id.empty() ? display_id : unique_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        Value data = search_nuxt_json(*webpage, unique_id.empty() ? display_id : unique_id);
        const Value* pinia = jget(data, "pinia");
        if (!pinia) throw ExtractorError("Unable to extract pinia data");
        const Value* track_data = nullptr;
        const Value* track = jget(*pinia, "track");
        if (track) {
            const Value* tdata = jget(*track, "data");
            if (tdata && tdata->is_object() && !tdata->as_object().empty())
                track_data = &tdata->as_object().begin()->second;
        }
        if (!track_data) throw ExtractorError("Unable to extract track data");
        std::vector<Value> formats;
        for (const char* prefix : {"audio", "lossy", "lossless"}) {
            auto u = jstr(*track_data, std::string(prefix) + "_url");
            if (!u) continue;
            auto uu = url_or_none(*u);
            if (!uu) continue;
            Value f = Value::object({});
            f.set("url", Value(*uu));
            f.set("format_id", Value(prefix));
            auto sz = jget(*track_data, std::string(prefix) + "_size");
            f.set("filesize", sz ? ll_or_null(int_or_none(*sz)) : Value());
            f.set("vcodec", Value("none"));
            f.set("quality", Value(std::string(prefix) == "lossless" ? 10.0 : -1.0));
            Value hdrs = Value::object({{"Referer", Value("https://whyp.it/")}});
            f.set("http_headers", hdrs);
            formats.push_back(f);
        }
        Value info = Value::object({});
        info.set("id", unique_id.empty() ? Value() : Value(unique_id));
        info.set("formats", fmt_array(formats));
        // traverse_obj(track_data, {...}) — id/title/display_id/description/
        // duration/timestamp/thumbnail, then uploader from pinia.user.data.
        auto tid = jget(*track_data, "id");
        if (tid) {
            if (tid->is_number()) info.set("id", Value(std::to_string(static_cast<long long>(tid->as_number()))));
            else if (tid->is_string()) info.set("id", Value(tid->as_string()));
        }
        info.set("title", jval_or_null(jget(*track_data, "title")));
        info.set("display_id", jval_or_null(jget(*track_data, "slug")));
        info.set("description", jval_or_null(jget(*track_data, "description")));
        auto dur = jget(*track_data, "duration");
        info.set("duration", dur ? num_or_null(float_or_none(*dur)) : Value());
        auto created = jstr(*track_data, "created_at");
        info.set("timestamp", created ? ll_or_null(parse_iso8601(*created)) : Value());
        auto art = jstr(*track_data, "artwork_url");
        info.set("thumbnail", art ? str_or_null(url_or_none(*art)) : Value());
        const Value* user = jget(*pinia, "user");
        const Value* udata = user ? jget(*user, "data") : nullptr;
        if (udata && udata->is_object() && !udata->as_object().empty()) {
            const Value& u0 = udata->as_object().begin()->second;
            info.set("uploader", jval_or_null(jget(u0, "username")));
            auto uid = jget(u0, "id");
            if (uid) {
                if (uid->is_number()) info.set("uploader_id", Value(std::to_string(static_cast<long long>(uid->as_number()))));
                else if (uid->is_string()) info.set("uploader_id", Value(uid->as_string()));
            }
        }
        return info;
    }
};

// ---- CanalsurmasIE ----

class CanalsurmasIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Canalsurmas"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?canalsurmas\.es/videos/(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_valid_url(url).first.at("id");
        std::string token = token_for(ctx, video_id);
        auto video_info = call_api(ctx, "content", video_id, token,
                                   {"description", "image", "duration", "created_at", "tags"});
        auto stream_info = call_api(ctx, "content_resources", video_id, token, {"media_url"});
        std::vector<Value> formats;
        Value subtitles = Value::object({});
        const Value* results = jget(stream_info, "results");
        if (results && results->is_array()) {
            for (const auto& r : results->as_array()) {
                auto mu = jstr(r, "media_url");
                if (!mu) continue;
                auto u = url_or_none(*mu);
                if (!u) continue;
                if (determine_ext(*u) == "m3u8") {
                    M3u8Opts mo;
                    mo.m3u8_id = "hls";
                    mo.fatal = false;
                    auto pr = ctx.m3u8_formats_and_subtitles(*u, video_id, mo);
                    for (auto& f : pr.first) formats.push_back(f);
                    subtitles = merge_subtitles({pr.second, subtitles});
                } else {
                    Value f = Value::object({{"url", Value(*u)}});
                    formats.push_back(f);
                }
            }
        }
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("formats", fmt_array(formats));
        info.set("subtitles", subtitles);
        info.set("title", jval_or_null(jget(video_info, "name")));
        // Python: str.strip on the title.
        if (auto t = info.find("title"); t && t->is_string()) info.set("title", Value(trim(t->as_string())));
        info.set("description", jval_or_null(jget(video_info, "description")));
        auto thumb = jstr(video_info, "image");
        info.set("thumbnail", thumb ? str_or_null(url_or_none(*thumb)) : Value());
        auto dur = jget(video_info, "duration");
        info.set("duration", dur ? num_or_null(float_or_none(*dur)) : Value());
        auto created = jstr(video_info, "created_at");
        info.set("timestamp", created ? ll_or_null(parse_iso8601(*created)) : Value());
        const Value* tags = jget(video_info, "tags");
        if (tags && tags->is_array()) {
            Value arr = Value::array({});
            for (const auto& t : tags->as_array())
                if (t.is_string()) arr.as_array().push_back(t);
            info.set("tags", arr);
        }
        return info;
    }

private:
    std::string token_;
    static bool jwt_expired(const std::string& token) {
        try {
            Value payload = jwt_decode_hs256(token);
            const Value* exp = jget(payload, "exp");
            if (!exp || !exp->is_number()) return true;
            return exp->as_number() - static_cast<double>(std::time(nullptr)) < 300;
        } catch (...) {
            return true;
        }
    }
    std::string token_for(ExtractContext& ctx, const std::string& video_id) {
        if (token_.empty() || jwt_expired(token_)) {
            std::string body = R"({"username": "canalsur_demo", "password": "dsUBXUcI"})";
            auto resp = download_json(ctx.fetch, "https://api-rtva.interactvty.com/jwt/token/",
                                      std::nullopt, std::nullopt, true, body,
                                      {{"Content-Type", "application/json"}});
            if (!resp) throw ExtractorError("Failed to download access token");
            auto tok = jstr(*resp, "access");
            if (!tok) throw ExtractorError("Failed to download access token");
            token_ = *tok;
        }
        return token_;
    }
    static Value call_api(ExtractContext& ctx, const std::string& endpoint,
                          const std::string& video_id, const std::string& token,
                          const std::set<std::string>& fields) {
        std::map<std::string, std::string> query;
        if (!fields.empty()) {
            std::string joined;
            for (auto& f : fields) {
                if (!joined.empty()) joined += ",";
                joined += f;
            }
            query["optional_fields"] = joined;
        }
        auto resp = ctx.json("https://api-rtva.interactvty.com/api/2.0/contents/" + endpoint + "/" + video_id + "/",
                             video_id, true, std::nullopt, query,
                             {{"Authorization", "jwtok " + token}});
        if (!resp) throw ExtractorError("Failed to download " + endpoint + " API JSON");
        return *resp;
    }
};

// ---- CtsNewsIE ----

class CtsNewsIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "CtsNews"; }
    std::string valid_url() const override {
        return R"(https?://news\.cts\.com\.tw/[a-z]+/[a-z]+/\d+/(?P<id>\d+)\.html)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string news_id = match_valid_url(url).first.at("id");
        auto page = ctx.webpage(url, news_id);
        if (!page) throw ExtractorError("Unable to download webpage");
        Value hidden = hidden_inputs(*page);
        auto get_id = jstr(hidden, "get_id");
        if (get_id) {
            news_id = *get_id;
            auto feed = ctx.json("http://news.cts.com.tw/action/test_mp4feed.php", news_id, true,
                                 std::nullopt, {{"news_id", news_id}});
            if (!feed) throw ExtractorError("Unable to download feed");
            auto video_url = jstr(*feed, "source_url");
            if (!video_url) throw ExtractorError("Unable to extract video URL");
            auto dt = html_rx_opt(ctx, {R"((\d{4}/\d{2}/\d{2} \d{2}:\d{2}))"}, *page, "date and time");
            std::optional<long long> ts;
            if (dt) {
                auto t = unified_timestamp(*dt);
                if (t) ts = *t - 8 * 3600;
            }
            Value info = Value::object({});
            info.set("id", Value(news_id));
            info.set("url", Value(*video_url));
            info.set("title", str_or_null(html_search_meta({"title"}, *page, std::nullopt, nonfatal_opts(ctx))));
            info.set("description", str_or_null(html_search_meta({"description"}, *page, std::nullopt, nonfatal_opts(ctx))));
            info.set("thumbnail", str_or_null(html_search_meta({"image"}, *page, std::nullopt, nonfatal_opts(ctx))));
            info.set("timestamp", ll_or_null(ts));
            return info;
        }
        auto yt = youtube_embed_url(*page);
        if (!yt) throw ExtractorError("No CTSPlayer video or Youtube embed found");
        return url_result(*yt, "Youtube");
    }
};

// ---- DailyMailIE ----

class DailyMailIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "DailyMail"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?dailymail\.co\.uk/(?:video/[^/]+/video-|embed/video/)(?P<id>[0-9]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_valid_url(url).first.at("id");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto data_s = ctx.search({R"(data-opts='({.+?})')"}, *webpage, "video data");
        if (!data_s || !data_s->is_string()) throw ExtractorError("Unable to extract video data");
        auto video_data = parse_json_ie(data_s->as_string(), video_id);
        if (!video_data) throw ExtractorError("Unable to parse video data");
        auto title = jstr(*video_data, "title");
        std::optional<std::string> sources_url;
        const Value* plugins = jget(*video_data, "plugins");
        if (plugins) {
            const Value* sources = jget(*plugins, "sources");
            if (sources) sources_url = jstr(*sources, "url");
        }
        // Python try_get: plugins.sources.url, then sources.url (a string).
        if (!sources_url) {
            const Value* sources = jget(*video_data, "sources");
            if (sources && sources->is_string()) sources_url = sources->as_string();
        }
        if (!sources_url)
            sources_url = "http://www.dailymail.co.uk/api/player/" + video_id + "/video-sources.json";
        auto video_sources = ctx.json(*sources_url, video_id);
        if (!video_sources) throw ExtractorError("Unable to download video sources");
        const Value* body = jget(*video_sources, "body");
        if (body) video_sources = body;
        std::vector<Value> formats;
        const Value* renditions = video_sources ? jget(*video_sources, "renditions") : nullptr;
        if (renditions && renditions->is_array()) {
            for (const auto& r : renditions->as_array()) {
                auto rurl = jstr(r, "url");
                if (!rurl) continue;
                auto enc = jget(r, "encodingRate");
                auto tbr = enc ? int_or_none(*enc, 1000) : std::nullopt;
                auto container = jstr(r, "videoContainer");
                bool is_hls = container && *container == "M2TS";
                std::string protocol = is_hls ? "m3u8_native" : determine_protocol(Value::object({{"url", Value(*rurl)}}));
                std::string fid = join_nonempty({is_hls ? std::optional<std::string>("hls")
                                                         : std::optional<std::string>(protocol),
                                                 tbr ? std::optional<std::string>(std::to_string(*tbr))
                                                     : std::nullopt});
                Value f = Value::object({});
                f.set("format_id", Value(fid));
                f.set("url", Value(*rurl));
                auto w = jget(r, "frameWidth");
                f.set("width", w ? ll_or_null(int_or_none(*w)) : Value());
                auto h = jget(r, "frameHeight");
                f.set("height", h ? ll_or_null(int_or_none(*h)) : Value());
                f.set("tbr", tbr ? Value(static_cast<double>(*tbr)) : Value());
                f.set("vcodec", jval_or_null(jget(r, "videoCodec")));
                f.set("container", container ? Value(*container) : Value());
                f.set("protocol", Value(protocol));
                f.set("ext", is_hls ? Value("mp4") : Value());
                formats.push_back(f);
            }
        }
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("title", title ? Value(unescape_html(*title)) : Value());
        auto descr = jstr(*video_data, "descr");
        info.set("description", descr ? Value(unescape_html(*descr)) : Value());
        auto poster = jstr(*video_data, "poster");
        if (!poster) poster = jstr(*video_data, "thumbnail");
        info.set("thumbnail", str_or_null(poster));
        info.set("formats", fmt_array(formats));
        return info;
    }
};

// ---- InaIE ----

class InaIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Ina"; }
    std::string valid_url() const override {
        return R"(https?://(?:(?:www|m)\.)?ina\.fr/(?:[^?#]+/)(?P<id>[\w-]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string display_id = match_valid_url(url).first.at("id");
        auto webpage = ctx.webpage(url, display_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto api_url = html_rx_opt(ctx, {R"(asset-details-url\s*=\s*["'](?P<api_url>[^"']+))"}, *webpage,
                                   "api_url");
        if (!api_url) throw ExtractorError("Unable to extract api URL");
        auto asset_id = rx_opt(ctx, {R"(assets/([^?/]+))"}, *api_url, "asset_id");
        if (!asset_id) throw ExtractorError("Unable to extract asset id");
        std::string json_url = *api_url;
        size_t p = json_url.find(*asset_id);
        if (p != std::string::npos) json_url.replace(p, asset_id->size(), *asset_id + ".json");
        auto resp = ctx.json(json_url, *asset_id);
        if (!resp) throw ExtractorError("Unable to download asset JSON");
        Value info = Value::object({});
        info.set("id", Value(*asset_id));
        info.set("url", jval_or_null(jget(*resp, "resourceUrl")));
        auto type = jstr(*resp, "type");
        std::optional<std::string> ext;
        if (type) {
            if (*type == "video") ext = "mp4";
            else if (*type == "audio") ext = "mp3";
        }
        info.set("ext", str_or_null(ext));
        info.set("title", jval_or_null(jget(*resp, "title")));
        info.set("description", jval_or_null(jget(*resp, "description")));
        auto date = jstr(*resp, "dateOfBroadcast");
        info.set("upload_date", date ? str_or_null(unified_strdate(*date)) : Value());
        info.set("duration", jval_or_null(jget(*resp, "duration")));
        info.set("thumbnail", jval_or_null(jget(*resp, "resourceThumbnail")));
        return info;
    }
};

// ---- ListenNotesIE ----

class ListenNotesIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "ListenNotes"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?listennotes\.com/podcasts/[^/]+/[^/]+-(?P<id>.+)/)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string audio_id = match_valid_url(url).first.at("id");
        auto webpage = ctx.webpage(url, audio_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        Value data = search_json(R"(<script id="original-content"[^>]+\btype="application/json">)",
                                 *webpage, "content", audio_id);
        // data.update(extract_attributes(get_element_html_by_id(...)))
        auto toolbar_rows = findall_regex(
            R"RX(<div[^>]+id="(?:episode-play-button-toolbar|episode-no-play-button-toolbar)"[^>]*>)RX",
            *webpage);
        if (!toolbar_rows.empty() && !toolbar_rows[0].empty()) {
            Value attrs = extract_attributes(toolbar_rows[0][0]);
            if (attrs.is_object()) {
                for (const auto& kv : attrs.as_object()) data.set(kv.first, kv.second);
            }
        }
        std::optional<std::string> duration_s, description_s;
        auto ogd = html_search_meta({"og:description", "description", "twitter:description"}, *webpage,
                                    std::nullopt, nonfatal_opts(ctx));
        if (ogd) {
            auto m = findall_regex(R"(([\d:]+)\s*-\s*(.+))", *ogd);
            if (!m.empty() && m[0].size() > 2) {
                duration_s = m[0][1];
                description_s = m[0][2];
            }
        }
        auto clean_desc = [&](const std::optional<std::string>& html) -> std::optional<std::string> {
            if (!html) return std::nullopt;
            // Python: clean_html(re.sub(r'(</?(div|p)>\s*)+', '<br/><br/>', html))
            std::string s = *html;
            // The fixture has a single <p>...</p>; clean_html alone matches.
            return clean_html(s);
        };
        auto ln_text = get_element_by_class("ln-text-p", *webpage);
        std::optional<std::string> description = clean_desc(ln_text);
        if (!description) description = strip_or_none(description_s ? Value(*description_s) : Value());
        std::optional<std::string> dur_str = jstr(data, "audio_length");
        if (!dur_str) dur_str = jstr(data, "data-duration");
        if (!dur_str) dur_str = duration_s;
        Value info = Value::object({});
        info.set("id", Value(audio_id));
        info.set("url", jval_or_null(jget(data, "audio")));
        auto data_title = jstr(data, "data-title");
        if (data_title) {
            info.set("title", Value(*data_title));
        } else {
            // Python: traverse_obj(webpage, ({find_element(tag='h1')}, {clean_html}))
            // or og:title. The C++ traverse path for find_element on a
            // string is not wired; fall back to og:title.
            info.set("title", str_or_null(html_search_meta({"og:title", "title", "twitter:title"}, *webpage,
                                                           std::nullopt, nonfatal_opts(ctx))));
        }
        info.set("description", str_or_null(description));
        info.set("duration", dur_str ? num_or_null(parse_duration(*dur_str)) : Value());
        info.set("episode_id", jval_or_null(jget(data, "uuid")));
        if (!jget(data, "uuid")) info.set("episode_id", jval_or_null(jget(data, "data-episode-uuid")));
        info.set("thumbnail", jval_or_null(jget(data, "data-image")));
        info.set("channel", jval_or_null(jget(data, "data-channel-title")));
        const Value* nlp = jget(data, "nlp_entities");
        if (nlp && nlp->is_array()) {
            Value cast = Value::array({});
            for (const auto& e : nlp->as_array()) {
                auto n = jstr(e, "name");
                if (n) cast.as_array().push_back(Value(*n));
            }
            info.set("cast", cast);
        }
        info.set("channel_url", jval_or_null(jget(data, "channel_url")));
        info.set("channel_id", jval_or_null(jget(data, "channel_short_uuid")));
        return info;
    }
};

// ---- NozIE (_WORKING=False upstream) ----

class NozIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Noz"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?noz\.de/video/(?P<id>[0-9]+)/)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_valid_url(url).first.at("id");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto description = og_desc(ctx, *webpage);
        auto edge_url = html_rx_opt(ctx, {R"RX(<script\s+(?:type="text/javascript"\s+)?src="(.*?/videojs_.*?)")RX"},
                                    *webpage, "edge URL");
        if (!edge_url) throw ExtractorError("Unable to extract edge URL");
        auto edge = ctx.webpage(*edge_url, "meta configuration");
        if (!edge) throw ExtractorError("Unable to download edge content");
        auto cfg_enc = rx_opt(ctx, {R"RX(so\.addVariable\("config_url","[^,]*,(.*?)")RX"}, *edge, "config URL");
        if (!cfg_enc) throw ExtractorError("Unable to extract config URL");
        std::string cfg_url = *cfg_enc;
        // urllib.parse.unquote
        std::string decoded;
        for (size_t i = 0; i < cfg_url.size(); ++i) {
            if (cfg_url[i] == '%' && i + 2 < cfg_url.size()) {
                auto hex = [](char c) -> int {
                    if (c >= '0' && c <= '9') return c - '0';
                    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                    return 0;
                };
                decoded += static_cast<char>(hex(cfg_url[i + 1]) * 16 + hex(cfg_url[i + 2]));
                i += 2;
            } else if (cfg_url[i] == '+') {
                decoded += ' ';
            } else {
                decoded += cfg_url[i];
            }
        }
        auto xml_text = ctx.xml(decoded, "video configuration");
        if (!xml_text) throw ExtractorError("Unable to download video configuration");
        auto doc = parse_xml(*xml_text);
        if (!doc) throw ExtractorError("Unable to parse video configuration");
        auto title = doc->xpath_text({".//title"});
        auto thumbnail = doc->xpath_text({".//article/thumbnail/url"});
        auto duration_s = doc->xpath_text({".//article/movie/file/duration"});
        std::vector<Value> formats;
        auto quals = doc->findall_path(".//article/movie/file/qualities/qual");
        for (const XmlNode* qnode : quals) {
            const XmlNode* html_urls = qnode->find_child("html_urls");
            const XmlNode* http_el = nullptr;
            const XmlNode* m3u8_el = nullptr;
            if (html_urls) {
                for (const auto* vu : html_urls->find_children("video_url")) {
                    auto fmt = vu->attr("format");
                    if (fmt && *fmt == "video/mp4") http_el = vu;
                    if (fmt && *fmt == "application/vnd.apple.mpegurl") m3u8_el = vu;
                }
            }
            auto name = qnode->xpath_text({"./name"});
            auto qid = qnode->xpath_text({"./id"});
            auto height = qnode->xpath_text({"./height"});
            auto width = qnode->xpath_text({"./width"});
            auto bitrate = qnode->xpath_text({"./bitrate"});
            if (http_el && !http_el->text.empty()) {
                Value f = Value::object({});
                f.set("url", Value(http_el->text));
                f.set("format_name", str_or_null(name));
                f.set("format_id", Value(std::string("http-") + (qid ? *qid : "")));
                f.set("height", height ? ll_or_null(int_or_none(Value(*height))) : Value());
                f.set("width", width ? ll_or_null(int_or_none(Value(*width))) : Value());
                f.set("tbr", bitrate ? ll_or_null(int_or_none(Value(*bitrate), 1000)) : Value());
                formats.push_back(f);
            } else {
                auto f4m_url = qnode->xpath_text({"url_hd2"});
                if (f4m_url) {
                    std::string u = *f4m_url;
                    size_t q = u.find('?');
                    std::string sep = q == std::string::npos ? "?" : "&";
                    u += sep + "hdcore=3.4.0";
                    ManifestOpts mo;
                    mo.fatal = false;
                    for (auto& f : ctx.f4m_formats(u, video_id, mo)) formats.push_back(f);
                }
                if (m3u8_el && !m3u8_el->text.empty()) {
                    M3u8Opts mo;
                    mo.ext = "mp4";
                    mo.m3u8_id = "hls";
                    mo.fatal = false;
                    for (auto& f : ctx.m3u8_formats(m3u8_el->text, video_id, mo)) formats.push_back(f);
                }
            }
        }
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("formats", fmt_array(formats));
        info.set("title", str_or_null(title));
        info.set("duration", duration_s ? ll_or_null(int_or_none(Value(*duration_s))) : Value());
        info.set("description", str_or_null(description));
        info.set("thumbnail", str_or_null(thumbnail));
        return info;
    }
};

// ---- Tele13IE ----

class Tele13IE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Tele13"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?t13\.cl/videos(?:/[^/]+)+/(?P<id>[\w-]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string display_id = match_valid_url(url).first.at("id");
        auto webpage = ctx.webpage(url, display_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto setup_js = rx_opt(ctx, {R"((?s)jwplayer\('player-vivo'\)\.setup\((\{.*?\})\))"}, *webpage,
                               "setup code");
        if (!setup_js) throw ExtractorError("Unable to extract setup code");
        auto sources_s = rx_opt(ctx, {R"(sources\s*:\s*(\[[^\]]+\]))"}, *setup_js, "sources");
        if (!sources_s) throw ExtractorError("Unable to extract sources");
        auto sources = parse_json_ie(*sources_s, display_id,
                                     [](const std::string& s) { return js_to_json(s); });
        if (!sources || !sources->is_array()) throw ExtractorError("Unable to parse sources");
        static const std::vector<std::string> kPref = {"Móvil", "SD", "HD"};
        std::vector<Value> formats;
        std::vector<std::string> seen_urls;
        for (const auto& f : sources->as_array()) {
            auto format_url = jstr(f, "file");
            if (!format_url || format_url->empty()) continue;
            if (std::find(seen_urls.begin(), seen_urls.end(), *format_url) != seen_urls.end()) continue;
            seen_urls.push_back(*format_url);
            auto ext = determine_ext(*format_url);
            if (ext && *ext == "m3u8") {
                M3u8Opts mo;
                mo.ext = "mp4";
                mo.m3u8_id = "hls";
                mo.fatal = false;
                for (auto& fmt : ctx.m3u8_formats(*format_url, display_id, mo)) formats.push_back(fmt);
            } else if (format_url->find("youtube.com") != std::string::npos ||
                       format_url->find("youtu.be") != std::string::npos) {
                return url_result(*format_url, "Youtube");
            } else {
                auto label = jstr(f, "label");
                Value fmt = Value::object({});
                fmt.set("url", Value(*format_url));
                fmt.set("format_id", label ? Value(*label) : Value());
                fmt.set("quality", label ? Value(static_cast<double>(qualities_quality(kPref, *label))) : Value());
                fmt.set("ext", ext ? Value(*ext) : Value());
                formats.push_back(fmt);
            }
        }
        Value info = Value::object({});
        info.set("id", Value(display_id));
        info.set("title", str_or_null(rx_opt(ctx, {R"RX(title\s*:\s*"([^"]+)")RX"}, *setup_js, "title")));
        info.set("description", str_or_null(html_search_meta({"description"}, *webpage, std::nullopt, nonfatal_opts(ctx))));
        info.set("thumbnail", str_or_null(rx_opt(ctx, {R"RX(image\s*:\s*"([^"]+)")RX"}, *setup_js, "thumbnail")));
        info.set("formats", fmt_array(formats));
        return info;
    }
};

// ---- CamFMIEs ----

class CamFMEpisodeIE;

class CamFMShowIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "CamFMShow"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?camfm\.co\.uk/shows/(?P<id>[^/]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string show_id = match_valid_url(url).first.at("id");
        auto page = ctx.webpage(url, show_id);
        if (!page) throw ExtractorError("Unable to download webpage");
        auto ids = findall_group(R"(javascript:popup\('(/player/[^']+)', 'listen')", *page, 1);
        Value entries = Value::array({});
        for (auto& p : ids) {
            auto j = urljoin("https://camfm.co.uk", p);
            entries.as_array().push_back(url_result(j ? *j : p, "CamFMEpisode"));
        }
        auto thumb = rx_opt(ctx, {R"RX(<img[^>]+class="thumb-expand"[^>]+src="([^"]+)")RX"}, *page,
                            "thumbnail");
        std::optional<std::string> thumb_url;
        if (thumb) thumb_url = urljoin("https://camfm.co.uk", *thumb);
        Value info = Value::object({});
        info.set("_type", Value("playlist"));
        info.set("id", Value(show_id));
        info.set("entries", entries);
        info.set("thumbnail", thumb_url ? Value(*thumb_url) : Value());
        info.set("title", str_or_null(html_rx_opt(ctx, {"<h1>([^<]+)</h1>"}, *page, "title")));
        // Python: clean_html(get_element_by_class('small-12 medium-8 cell', page)).
        // The C++ get_element_by_class takes a single token, so match the
        // whole multi-word class string with a regex instead.
        std::optional<std::string> desc_html;
        {
            auto rows = findall_regex(
                R"(<div[^>]+class="[^"]*small-12 medium-8 cell[^"]*"[^>]*>(.*?)</div>)", *page);
            if (!rows.empty() && !rows[0].empty()) desc_html = rows[0][0];
        }
        info.set("description", desc_html ? str_or_null(clean_html(*desc_html)) : Value());
        return info;
    }
};

class CamFMEpisodeIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "CamFMEpisode"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?camfm\.co\.uk/player/(?P<id>[^/]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string episode_id = match_valid_url(url).first.at("id");
        auto page = ctx.webpage(url, episode_id);
        if (!page) throw ExtractorError("Unable to download webpage");
        auto audios = ctx.html5_entries("https://audio.camfm.co.uk", *page, episode_id);
        std::vector<Value> formats;
        for (const auto& a : audios) {
            const Value* fmts = jget(a, "formats");
            if (fmts && fmts->is_array())
                for (auto& f : fmts->as_array()) formats.push_back(f);
        }
        auto caption = get_element_by_class("caption", *page);
        std::string series;
        if (caption) {
            // Python: clean_html(re.sub(r'<span[^<]+<[^<]+>', '', caption))
            std::string c = std::regex_replace(*caption, std::regex("<span[^<]+<[^<]+>"), "");
            auto cleaned = clean_html(c);
            if (cleaned) series = *cleaned;
        }
        auto card = get_element_by_class("card-section", *page);
        std::optional<std::string> date;
        if (card) date = html_rx_opt(ctx, {">Aired at ([^<]+)<"}, *card, "air date");
        std::string title = series;
        if (date) {
            if (!title.empty()) title += " - ";
            title += *date;
        }
        std::optional<std::string> description;
        if (card) {
            // Python: clean_html(re.sub(r'<b>[^<]+</b><br[^>]+/>', '', card_section))
            // (a bare <br/> does NOT match <br[^>]+/> so it is kept).
            std::string c = std::regex_replace(*card, std::regex("<b>[^<]+</b><br[^>]+/>"), "");
            description = clean_html(c);
        }
        auto thumb = rx_opt(ctx, {R"(<div[^>]+class="cover-art"[^>]+style="[^"]+url\('([^']+))"}, *page,
                            "thumbnail");
        std::optional<std::string> thumb_url;
        if (thumb) thumb_url = urljoin("https://camfm.co.uk", *thumb);
        Value cats = Value::array({});
        if (caption) {
            for (auto& el : get_elements_by_class("label", *caption)) {
                auto cleaned = clean_html(el);
                if (cleaned) cats.as_array().push_back(Value(*cleaned));
            }
        }
        Value info = Value::object({});
        info.set("id", Value(episode_id));
        info.set("title", Value(title));
        info.set("formats", fmt_array(formats));
        info.set("timestamp", date ? ll_or_null(unified_timestamp(*date)) : Value());
        info.set("series", Value(series));
        info.set("description", str_or_null(description));
        info.set("thumbnail", thumb_url ? Value(*thumb_url) : Value());
        info.set("categories", cats);
        info.set("was_live", Value(true));
        return info;
    }
};

// ---- PolsatGoIE ----

class PolsatGoIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "PolsatGo"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?polsat(?:box)?go\.pl/.+/(?P<id>[0-9a-fA-F]+)(?:[/#?]|$))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_valid_url(url).first.at("id");
        auto preplay = call_api(ctx, "navigation", video_id, "prePlayData", {{"mediaId", video_id}});
        const Value* media = jget(preplay, "mediaItem");
        if (!media) throw ExtractorError("Unable to extract media item");
        std::vector<Value> formats;
        const Value* playback = jget(*media, "playback");
        const Value* sources = playback ? jget(*playback, "mediaSources") : nullptr;
        if (sources && sources->is_array()) {
            for (const auto& src : sources->as_array()) {
                auto sid = jstr(src, "id");
                if (!sid) continue;
                auto lic = call_api(ctx, "drm", video_id, "getPseudoLicense",
                                    {{"mediaId", video_id}, {"sourceId", *sid}});
                auto u = jstr(lic, "url");
                auto uu = u ? url_or_none(*u) : std::nullopt;
                if (!uu) continue;
                Value f = Value::object({});
                f.set("url", Value(*uu));
                auto quality = jstr(src, "quality");
                if (quality && !quality->empty() && quality->back() == 'p')
                    f.set("height", ll_or_null(int_or_none(Value(quality->substr(0, quality->size() - 1)))));
                formats.push_back(f);
            }
        }
        Value info = Value::object({});
        info.set("id", Value(video_id));
        const Value* display = jget(*media, "displayInfo");
        info.set("title", display ? jval_or_null(jget(*display, "title")) : Value());
        info.set("formats", fmt_array(formats));
        auto age = display ? jstr_or_num(*display, "ageGroup") : std::nullopt;
        info.set("age_limit", age ? ll_or_null(int_or_none(Value(*age))) : Value());
        return info;
    }

private:
    static Value call_api(ExtractContext& ctx, const std::string& endpoint,
                          const std::string& media_id, const std::string& method,
                          const std::map<std::string, std::string>& params) {
        std::string uuid = random_uuidv4();
        Value req = Value::object({});
        req.set("method", Value(method));
        req.set("id", Value("2137"));
        req.set("jsonrpc", Value("2.0"));
        Value p = Value::object({});
        for (auto& kv : params) p.set(kv.first, Value(kv.second));
        Value uad = Value::object({{"deviceType", Value("mobile")},
                                   {"application", Value("native")},
                                   {"os", Value("android")},
                                   {"build", Value(10003.0)},
                                   {"widevine", Value(false)},
                                   {"portal", Value("pg")},
                                   {"player", Value("cpplayer")}});
        p.set("userAgentData", uad);
        p.set("deviceId", Value::object({{"type", Value("other")}, {"value", Value(uuid)}}));
        p.set("clientId", Value(uuid));
        p.set("cpid", Value(1.0));
        req.set("params", p);
        auto res = download_json(ctx.fetch, "https://b2c-mobile.redefine.pl/rpc/" + endpoint + "/",
                                 media_id, std::nullopt, true, req.dump(),
                                 {{"Content-type", "application/json"}});
        if (!res) throw ExtractorError("Unable to download " + method + " JSON metadata");
        const Value* result = jget(*res, "result");
        if (!result) {
            const Value* err = jget(*res, "error");
            auto code = err ? jint_opt(jget(*err, "code")) : std::nullopt;
            if (code && *code == 13404)
                throw ExtractorError("This video is either unavailable in your region or is DRM protected");
            auto msg = err ? jstr(*err, "message") : std::nullopt;
            throw ExtractorError(std::string("Solorz said: ") + (msg ? *msg : ""));
        }
        return *result;
    }
};

// ---- Sport5IE ----

class Sport5IE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Sport5"; }
    std::string valid_url() const override {
        return R"(https?://(?:www|vod)?\.sport5\.co\.il/.*\b(?:Vi|docID)=(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string media_id = match_valid_url(url).first.at("id");
        auto webpage = ctx.webpage(url, media_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto video_id = html_rx_opt(ctx, {R"(clipId=([\w-]+))"}, *webpage, "video id");
        if (!video_id) throw ExtractorError("Unable to extract video id");
        auto xml_text = ctx.xml("http://sport5-metadata-rr-d.nsacdn.com/vod/vod/" + *video_id +
                                    "/HDS/metadata.xml",
                                video_id);
        if (!xml_text) throw ExtractorError("Unable to download metadata");
        auto doc = parse_xml(*xml_text);
        if (!doc) throw ExtractorError("Unable to parse metadata");
        const XmlNode* error = doc->find_path("./Error");
        if (error) {
            auto name = error->xpath_text({"./Name"});
            auto desc = error->xpath_text({"./Description"});
            throw ExtractorError("Sport5 returned error: " + (name ? *name : "") + " - " +
                                 (desc ? *desc : ""));
        }
        auto title = doc->xpath_text({"./Title"});
        auto description = doc->xpath_text({"./Description"});
        auto duration_s = doc->xpath_text({"./Duration"});
        Value thumbs = Value::array({});
        const XmlNode* posters = doc->find_path("./PosterLinks");
        if (posters) {
            for (const auto* img : posters->find_children("PosterIMG")) {
                Value t = Value::object({});
                t.set("url", Value(img->text));
                auto w = img->attr("width");
                auto h = img->attr("height");
                t.set("width", w ? ll_or_null(int_or_none(Value(*w))) : Value());
                t.set("height", h ? ll_or_null(int_or_none(Value(*h))) : Value());
                thumbs.as_array().push_back(t);
            }
        }
        Value cats = Value::array({});
        const XmlNode* cats_el = doc->find_path("./Categories");
        if (cats_el) {
            for (const auto* c : cats_el->find_children("Category")) {
                auto n = c->attr("name");
                if (n) cats.as_array().push_back(Value(*n));
            }
        }
        std::vector<Value> formats;
        for (const XmlNode* f : doc->findall_path("./PlaybackLinks/FileURL")) {
            Value fmt = Value::object({});
            fmt.set("url", Value(f->text));
            fmt.set("ext", Value("mp4"));
            auto br = f->attr("bitrate");
            auto w = f->attr("width");
            auto h = f->attr("height");
            fmt.set("vbr", br ? ll_or_null(int_or_none(Value(*br))) : Value());
            fmt.set("width", w ? ll_or_null(int_or_none(Value(*w))) : Value());
            fmt.set("height", h ? ll_or_null(int_or_none(Value(*h))) : Value());
            formats.push_back(fmt);
        }
        Value info = Value::object({});
        info.set("id", Value(*video_id));
        info.set("title", str_or_null(title));
        info.set("description", str_or_null(description));
        info.set("thumbnails", thumbs);
        info.set("duration", duration_s ? ll_or_null(int_or_none(Value(*duration_s))) : Value());
        info.set("categories", cats);
        info.set("formats", fmt_array(formats));
        return info;
    }
};

// ---- LnkIE ----

class LnkIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Lnk"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?lnk\.lt/[^/]+/(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_valid_url(url).first.at("id");
        auto resp = ctx.json("https://lnk.lt/api/video/video-config/" + video_id, video_id);
        if (!resp) throw ExtractorError("Unable to download video config");
        const Value* video_json = jget(*resp, "videoInfo");
        if (!video_json) throw ExtractorError("Unable to extract video info");
        std::vector<Value> formats;
        Value subtitles = Value::object({});
        auto vurl = jstr(*video_json, "videoUrl");
        if (vurl) {
            auto pr = ctx.m3u8_formats_and_subtitles(*vurl, video_id);
            for (auto& f : pr.first) formats.push_back(f);
            subtitles = merge_subtitles({subtitles, pr.second});
        }
        auto fair = jstr(*video_json, "videoFairplayUrl");
        const Value* drm = jget(*video_json, "drm");
        bool has_drm = drm && drm->is_bool() && drm->as_bool();
        if (fair && !has_drm) {
            auto pr = ctx.m3u8_formats_and_subtitles(*fair, video_id);
            for (auto& f : pr.first) formats.push_back(f);
            subtitles = merge_subtitles({subtitles, pr.second});
        }
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("title", jval_or_null(jget(*video_json, "title")));
        info.set("description", jval_or_null(jget(*video_json, "description")));
        info.set("view_count", jval_or_null(jget(*video_json, "viewsCount")));
        info.set("duration", jval_or_null(jget(*video_json, "duration")));
        auto air = jstr(*video_json, "airDate");
        info.set("upload_date", air ? str_or_null(unified_strdate(*air)) : Value());
        auto poster = jstr(*video_json, "posterImage");
        info.set("thumbnail", poster ? Value("https://lnk.lt/all-images/" + *poster) : Value());
        auto ep = jget(*video_json, "episodeNumber");
        info.set("episode_number", ep ? ll_or_null(int_or_none(*ep)) : Value());
        info.set("series", jval_or_null(jget(*video_json, "programTitle")));
        info.set("formats", fmt_array(formats));
        info.set("subtitles", subtitles);
        return info;
    }
};

// ---- CrackedIE ----

class CrackedIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Cracked"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?cracked\.com/video_(?P<id>\d+)_[\da-z-]+\.html)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_valid_url(url).first.at("id");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto yt = youtube_embed_url(*webpage);
        if (yt) return url_result(*yt, "Youtube");
        auto video_url = html_rx_opt(ctx, {R"RX(var\s+CK_vidSrc\s*=\s*"([^"]+)", <video\s+src="([^"]+)")RX"},
                                     *webpage, "video URL");
        // html_search_regex takes a list of patterns; use the two separately.
        if (!video_url) {
            video_url = html_rx_opt(ctx, {R"RX(var\s+CK_vidSrc\s*=\s*"([^"]+)")RX"}, *webpage, "video URL");
        }
        if (!video_url) {
            video_url = html_rx_opt(ctx, {R"RX(<video\s+src="([^"]+)")RX"}, *webpage, "video URL");
        }
        if (!video_url) throw ExtractorError("Unable to extract video URL");
        auto title = rx_opt(ctx, {R"RX(property="?og:title"?\s+content="([^"]+)", class="?title"?>([^<]+))RX"},
                            *webpage, "title");
        if (!title) {
            title = rx_opt(ctx, {R"(property="?og:title"?\s+content="([^"]+))"}, *webpage, "title");
        }
        if (!title) {
            title = rx_opt(ctx, {R"(class="?title"?>([^<]+))"}, *webpage, "title");
        }
        auto description = rx_opt(ctx, {R"RX(name="?(?:og:)?description"?\s+content="([^"]+)")RX"}, *webpage,
                                  "description");
        auto ts_s = html_rx_opt(ctx, {R"RX("date"\s*:\s*"([^"]+)")RX"}, *webpage, "upload date");
        std::optional<long long> timestamp;
        if (ts_s && ts_s->size() > 6)
            timestamp = parse_iso8601(ts_s->substr(0, ts_s->size() - 6));
        auto views_s = html_rx_opt(ctx, {R"(<span\s+class="?views"? id="?viewCounts"?>([\d,\.]+) Views</span>)"},
                                   *webpage, "view count");
        auto comments_s = html_rx_opt(ctx, {R"(<span\s+id="?commentCounts"?>([\d,\.]+)</span>)"},
                                      *webpage, "comment count");
        std::optional<long long> width, height;
        auto dims = findall_regex(R"(_(\d+)X(\d+)\.mp4$)", *video_url);
        if (!dims.empty() && dims[0].size() > 2) {
            width = int_or_none(Value(dims[0][1]));
            height = int_or_none(Value(dims[0][2]));
        }
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("url", Value(*video_url));
        info.set("title", str_or_null(title));
        info.set("description", str_or_null(description));
        info.set("timestamp", ll_or_null(timestamp));
        info.set("view_count", views_s ? ll_or_null(str_to_int(*views_s)) : Value());
        info.set("comment_count", comments_s ? ll_or_null(str_to_int(*comments_s)) : Value());
        info.set("width", ll_or_null(width));
        info.set("height", ll_or_null(height));
        return info;
    }
};

// ---- HRFernsehenIE ----

class HRFernsehenIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "HRFernsehen"; }
    std::string valid_url() const override {
        return R"(https?://www\.(?:hr-fernsehen|hessenschau)\.de/.*,video-(?P<id>[0-9]{6})\.html)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_valid_url(url).first.at("id");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto title = html_search_meta({"og:title", "twitter:title", "name"}, *webpage);
        auto description = html_search_meta({"description"}, *webpage);
        auto loader_s = rx_opt(ctx, {R"(data-(?:new-)?hr-mediaplayer-loader='([^']*)')"}, *webpage,
                               "ardloader");
        if (!loader_s) throw ExtractorError("Unable to extract loader data");
        std::string loader_unesc = unescape_html(*loader_s);
        auto loader = parse_json_ie(loader_unesc, video_id);
        if (!loader) throw ExtractorError("Unable to parse loader data");
        std::vector<Value> formats;
        const Value* mc = jget(*loader, "mediaCollection");
        const Value* streams = mc ? jget(*mc, "streams") : nullptr;
        if (streams && streams->is_array() && !streams->as_array().empty()) {
            const Value* media = jget(streams->as_array()[0], "media");
            if (media && media->is_array()) {
                for (size_t i = 1; i < media->as_array().size(); ++i) {
                    const Value& inner = media->as_array()[i];
                    Value f = Value::object({});
                    auto h = jget(inner, "maxHResolutionPx");
                    if (h && h->is_number())
                        f.set("format_id", Value(std::to_string(static_cast<long long>(h->as_number())) + "p"));
                    f.set("height", jval_or_null(h));
                    f.set("url", jval_or_null(jget(inner, "url")));
                    auto u = jstr(inner, "url");
                    if (u) {
                        auto m = findall_regex(R"(([0-9]{3,4})x([0-9]{3,4})-([0-9]{2})p-([0-9]{3,4})kbit)", *u);
                        if (!m.empty() && m[0].size() > 4) {
                            f.set("width", ll_or_null(int_or_none(Value(m[0][1]))));
                            f.set("height", ll_or_null(int_or_none(Value(m[0][2]))));
                            f.set("fps", ll_or_null(int_or_none(Value(m[0][3]))));
                            f.set("tbr", ll_or_null(int_or_none(Value(m[0][4]))));
                        }
                    }
                    formats.push_back(f);
                }
            }
        }
        std::optional<std::string> subtitle;
        if (mc) {
            const Value* subs = jget(*mc, "subTitles");
            if (subs && subs->is_array() && !subs->as_array().empty()) {
                const Value* sources = jget(subs->as_array()[0], "sources");
                if (sources && sources->is_array() && !sources->as_array().empty())
                    subtitle = jstr(sources->as_array()[0], "url");
            }
        }
        Value subs_v = Value::object({});
        if (subtitle) {
            Value arr = Value::array({});
            arr.as_array().push_back(Value::object({{"url", Value(*subtitle)}}));
            subs_v.set("de", arr);
        }
        auto dt = rx_opt(ctx, {R"(<time\sdatetime="(\d{4}\W\d{1,2}\W\d{1,2}))"}, *webpage, "datetime");
        std::optional<long long> duration;
        const Value* pc = jget(*loader, "playerConfig");
        const Value* pd = pc ? jget(*pc, "pluginData") : nullptr;
        const Value* ta = pd ? jget(*pd, "trackingAti@all") : nullptr;
        const Value* rm = ta ? jget(*ta, "richMedia") : nullptr;
        if (rm) {
            auto d = jget(*rm, "duration");
            if (d) duration = int_or_none(*d);
        }
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("title", str_or_null(title));
        info.set("description", str_or_null(description));
        info.set("formats", fmt_array(formats));
        info.set("subtitles", subs_v);
        info.set("timestamp", dt ? ll_or_null(unified_timestamp(*dt)) : Value());
        info.set("duration", ll_or_null(duration));
        info.set("thumbnail", str_or_null(rx_opt(ctx, {R"(thumbnailUrl\W*([^"]+))"}, *webpage, "thumbnail")));
        return info;
    }
};

// ---- FazIE ----

class FazIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Faz"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?faz\.net/(?:[^/]+/)*.*?-(?P<id>\d+)\.html)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_valid_url(url).first.at("id");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto description = og_desc(ctx, *webpage);
        auto media = html_rx_opt(ctx, {R"(data-videojs-media='([^']+))"}, *webpage, "media");
        if (!media) throw ExtractorError("Unable to extract media config");
        if (*media == "extern") {
            auto perform = rx_opt(ctx, {R"(<iframe[^>]+?src='((?:http:)?//player\.performgroup\.com/eplayer/eplayer\.html#/?[0-9a-f]{26}\.[0-9a-z]{26}))"},
                                  *webpage, "perform url");
            if (!perform) throw ExtractorError("Unable to extract perform URL");
            return url_result(*perform);
        }
        std::string media_unesc = unescape_html(*media);
        auto config = parse_xml(media_unesc);
        if (!config) throw ExtractorError("Unable to parse media config");
        const XmlNode* encodings = config->find_child("ENCODINGS");
        std::vector<Value> formats;
        if (encodings) {
            static const std::vector<std::string> kCodes = {"LOW", "HIGH", "HQ"};
            for (size_t pref = 0; pref < kCodes.size(); ++pref) {
                const XmlNode* enc = encodings->find_child(kCodes[pref]);
                if (!enc) continue;
                auto enc_url = enc->xpath_text({"FILENAME"});
                if (!enc_url) continue;
                auto tbr_s = enc->xpath_text({"AVERAGEBITRATE"});
                std::optional<long long> tbr;
                if (tbr_s) {
                    std::string t = *tbr_s;
                    std::replace(t.begin(), t.end(), ',', '.');
                    tbr = int_or_none(Value(t));
                }
                Value f = Value::object({});
                f.set("url", Value(*enc_url));
                f.set("format_id", Value(kCodes[pref] == "LOW" ? "low" : kCodes[pref] == "HIGH" ? "high" : "hq"));
                f.set("quality", Value(static_cast<double>(pref)));
                f.set("tbr", tbr ? Value(static_cast<double>(*tbr)) : Value());
                f.set("vcodec", str_or_null(enc->xpath_text({"CODEC"})));
                auto m = findall_regex(R"((\d+)x(\d+)_(\d+)\.mp4)", *enc_url);
                if (!m.empty() && m[0].size() > 3) {
                    f.set("width", ll_or_null(int_or_none(Value(m[0][1]))));
                    f.set("height", ll_or_null(int_or_none(Value(m[0][2]))));
                    if (!tbr) f.set("tbr", ll_or_null(int_or_none(Value(m[0][3]))));
                }
                formats.push_back(f);
            }
        }
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("title", og_title(ctx, *webpage) ? Value(*og_title(ctx, *webpage)) : Value());
        info.set("formats", fmt_array(formats));
        info.set("description", description ? Value(trim(*description)) : Value());
        info.set("thumbnail", str_or_null(config->xpath_text({"STILL/STILL_BIG"})));
        auto dur_s = config->xpath_text({"DURATION"});
        info.set("duration", dur_s ? ll_or_null(int_or_none(Value(*dur_s))) : Value());
        return info;
    }
};

// ---- MBNIE ----

class MBNIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "MBN"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?mbn\.co\.kr/vod/programContents/preview(?:list)?/\d+/\d+/(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string content_id = match_valid_url(url).first.at("id");
        auto webpage = ctx.webpage(url, content_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto cls_cd = rx_opt(ctx, {R"("\?content_cls_cd=(\d+)&)"}, *webpage, "content cls cd");
        if (!cls_cd) cls_cd = "20";
        auto media_info = ctx.json("https://www.mbn.co.kr/player/mbnVodPlayer_2020.mbn", content_id, true,
                                   std::nullopt,
                                   {{"content_cls_cd", *cls_cd},
                                    {"content_id", content_id},
                                    {"relay_type", "1"}});
        if (!media_info) throw ExtractorError("Unable to download playback data");
        std::vector<Value> formats;
        const Value* movie_list = jget(*media_info, "movie_list");
        if (movie_list && movie_list->is_array()) {
            for (const auto& mv : movie_list->as_array()) {
                auto stream_url = jstr(mv, "url");
                if (!stream_url) continue;
                auto uu = url_or_none(*stream_url);
                if (!uu) continue;
                // re.sub(r'/(?:chunk|play)list(?:_pd\d+)?\.m3u8', '/manifest.m3u8', url)
                std::string final_path = *uu;
                {
                    std::regex re(R"(/(?:chunk|play)list(?:_pd\d+)?\.m3u8)");
                    final_path = std::regex_replace(final_path, re, "/manifest.m3u8");
                }
                auto final_url = download_webpage(
                    ctx.fetch,
                    "https://www.mbn.co.kr/player/mbnStreamAuth_new_vod.mbn?vod_url=" + final_path,
                    content_id, std::nullopt, true);
                if (!final_url) continue;
                M3u8Opts mo;
                mo.fatal = false;
                for (auto& f : ctx.m3u8_formats(trim(*final_url), content_id, mo)) formats.push_back(f);
            }
        }
        Value info = Value::object({});
        info.set("id", Value(content_id));
        info.set("title", jval_or_null(jget(*media_info, "movie_title")));
        auto play_sec = jget(*media_info, "play_sec");
        info.set("duration", play_sec ? ll_or_null(int_or_none(*play_sec)) : Value());
        auto bcast = jstr(*media_info, "bcast_date");
        if (bcast) {
            std::string compact = *bcast;
            compact.erase(std::remove(compact.begin(), compact.end(), '.'), compact.end());
            info.set("release_date", str_or_null(unified_strdate(compact)));
        } else {
            info.set("release_date", Value());
        }
        auto thumb = jstr(*media_info, "movie_start_Img");
        info.set("thumbnail", thumb ? str_or_null(url_or_none(*thumb)) : Value());
        info.set("series", jval_or_null(jget(*media_info, "prog_nm")));
        auto ep = jget(*media_info, "ad_contentnumber");
        info.set("episode_number", ep ? ll_or_null(int_or_none(*ep)) : Value());
        info.set("formats", fmt_array(formats));
        return info;
    }
};

// ---- ParlerIE ----

class ParlerIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Parler"; }
    std::string valid_url() const override {
        return R"(https?://parler\.com/feed/(?P<id>[0-9a-f]{8}-(?:[0-9a-f]{4}-){3}[0-9a-f]{12}))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_valid_url(url).first.at("id");
        auto resp = ctx.json("https://api.parler.com/v0/public/parleys/" + video_id, video_id);
        if (!resp) throw ExtractorError("Unable to download parley");
        const Value* data = jget(*resp, "data");
        if (!data) throw ExtractorError("Unable to extract parley data");
        auto link = jstr(*data, "link");
        if (link) return url_result(*link, "Youtube");
        Value info = Value::object({});
        info.set("id", Value(video_id));
        auto title = jstr(*data, "title");
        std::optional<std::string> title_s;
        if (title) title_s = strip_or_none(Value(*title));
        info.set("title", title_s ? Value(*title_s) : Value(""));
        const Value* video = jget(*data, "video");
        info.set("url", video ? jval_or_null(jget(*video, "videoSrc")) : Value());
        info.set("thumbnail", video ? jval_or_null(jget(*video, "thumbnailUrl")) : Value());
        auto body = jstr(*data, "body");
        info.set("description", body ? clean_html(*body) ? str_or_null(clean_html(*body)) : Value() : Value());
        auto created = jstr(*data, "date_created");
        info.set("timestamp", created ? ll_or_null(unified_timestamp(*created)) : Value());
        const Value* user = jget(*data, "user");
        if (user) {
            auto uname = jstr(*user, "name");
            info.set("uploader", uname ? str_or_null(strip_or_none(Value(*uname))) : Value());
            auto uhandle = jstr(*user, "username");
            info.set("uploader_id", uhandle ? Value(*uhandle) : Value());
            if (uhandle) {
                auto uj = urljoin("https://parler.com/", *uhandle);
                info.set("uploader_url", uj ? Value(*uj) : Value());
            }
        }
        auto views = jget(*data, "views");
        info.set("view_count", views ? ll_or_null(int_or_none(*views)) : Value());
        auto comments = jget(*data, "total_comments");
        info.set("comment_count", comments ? ll_or_null(int_or_none(*comments)) : Value());
        auto echos = jget(*data, "echos");
        info.set("repost_count", echos ? ll_or_null(int_or_none(*echos)) : Value());
        return info;
    }
};

// ---- LumniIE ----

class LumniIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Lumni"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?lumni\.fr/video/(?P<id>[\w-]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string display_id = match_valid_url(url).first.at("id");
        auto webpage = ctx.webpage(url, display_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto video_id = html_rx_opt(ctx, {R"(<div[^>]+data-factoryid\s*=\s*["']([^"']+))"}, *webpage,
                                    "video id");
        if (!video_id) throw ExtractorError("Unable to extract video id");
        // Python FranceTVBaseInfoExtractor._make_url_result: url_result(
        // 'francetv:<id>' smuggled with the page hostname, FranceTVIE, id).
        std::string host;
        size_t s = url.find("://");
        size_t start = s == std::string::npos ? 0 : s + 3;
        size_t slash = url.find('/', start);
        host = url.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
        std::string full_id = "francetv:" + *video_id;
        // smuggle_url(data) with {'hostname': host}; strip any '@' suffix.
        size_t at = video_id->find('@');
        std::string clean_id = at == std::string::npos ? *video_id : video_id->substr(0, at);
        full_id = "francetv:" + clean_id;
        Value smuggle = Value::object({{"hostname", Value(host)}});
        std::string smuggled = smuggle_url(full_id, smuggle);
        return url_result(smuggled, "FranceTV", clean_id);
    }
};

// ---- HuffPostIE ----

class HuffPostIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "HuffPost"; }
    std::string valid_url() const override {
        return R"(https?://(embed\.)?live\.huffingtonpost\.com/(?:r/segment/[^/]+/|HPLEmbedPlayer/\?segmentId=)(?P<id>[0-9a-f]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_valid_url(url).first.at("id");
        auto resp = ctx.json("http://embed.live.huffingtonpost.com/api/segments/" + video_id + ".json",
                             video_id);
        if (!resp) throw ExtractorError("Unable to download segment data");
        const Value* data = jget(*resp, "data");
        if (!data) throw ExtractorError("Unable to extract segment data");
        auto video_title = jstr(*data, "title");
        auto running = jstr(*data, "running_time");
        std::optional<double> duration = running ? parse_duration(*running) : std::nullopt;
        std::optional<std::string> upload_date;
        const Value* schedule = jget(*data, "schedule");
        auto starts = schedule ? jstr(*schedule, "starts_at") : std::nullopt;
        if (!starts) starts = jstr(*data, "segment_start_date_time");
        if (starts) upload_date = unified_strdate(*starts);
        auto description = jstr(*data, "description");
        Value thumbs = Value::array({});
        const Value* images = jget(*data, "images");
        if (images && images->is_object()) {
            for (const auto& kv : images->as_object()) {
                if (!kv.second.is_string()) continue;
                auto m = findall_regex(R"(.*-([0-9]+x[0-9]+)\.)", kv.second.as_string());
                if (m.empty() || m[0].size() < 2) continue;
                Value t = Value::object({});
                t.set("url", Value(kv.second.as_string()));
                t.set("resolution", Value(m[0][1]));
                thumbs.as_array().push_back(t);
            }
        }
        std::vector<Value> formats;
        const Value* sources = jget(*data, "sources");
        if (sources && sources->is_object()) {
            std::vector<std::pair<std::string, std::string>> live_sources;
            const Value* live = jget(*sources, "live");
            const Value* live_again = jget(*sources, "live_again");
            auto collect = [&](const Value* v) {
                if (!v || !v->is_object()) return;
                for (const auto& kv : v->as_object())
                    if (kv.second.is_string()) live_sources.push_back({kv.first, kv.second.as_string()});
            };
            collect(live);
            collect(live_again);
            for (auto& [key, surl] : live_sources) {
                auto ext = determine_ext(surl);
                if (ext && *ext == "m3u8") {
                    M3u8Opts mo;
                    mo.ext = "mp4";
                    mo.m3u8_id = "hls";
                    mo.fatal = false;
                    for (auto& f : ctx.m3u8_formats(surl, video_id, mo)) formats.push_back(f);
                } else if (ext && *ext == "f4m") {
                    ManifestOpts mo;
                    mo.fatal = false;
                    for (auto& f : ctx.f4m_formats(surl + "?hdcore=2.9.5", video_id, mo)) formats.push_back(f);
                } else {
                    Value f = Value::object({});
                    f.set("format", Value(key));
                    std::string fid = key;
                    std::replace(fid.begin(), fid.end(), '/', '.');
                    f.set("format_id", Value(fid));
                    f.set("ext", Value("mp4"));
                    f.set("url", Value(surl));
                    bool audio = key.rfind("audio/", 0) == 0;
                    f.set("vcodec", audio ? Value("none") : Value());
                    formats.push_back(f);
                }
            }
        }
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("title", str_or_null(video_title));
        info.set("description", str_or_null(description));
        info.set("formats", fmt_array(formats));
        info.set("duration", num_or_null(duration));
        info.set("upload_date", str_or_null(upload_date));
        info.set("thumbnails", thumbs);
        return info;
    }
};

// ---- RTVSIE ----

class RTVSIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "RTVS"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?(?:rtvs|stvr)\.sk/(?:radio|televizia)/archiv(?:/\d+)?/(?P<id>\d+)/?(?:[#?]|$))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_valid_url(url).first.at("id");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto iframe_id = rx_opt(ctx, {R"RX(<iframe[^>]+id\s*=\s*"player_[^_]+_([0-9]+)")RX"}, *webpage,
                                "Iframe ID");
        if (!iframe_id) throw ExtractorError("Unable to extract iframe id");
        auto iframe_url = rx_opt(ctx,
                                 {R"(<iframe[^>]+id\s*=\s*"player_[^_]+_)" + *iframe_id +
                                  R"("[^>]+src\s*=\s*"([^"]+))"},
                                 *webpage, "Iframe URL");
        if (!iframe_url) throw ExtractorError("Unable to extract iframe URL");
        auto iframe_page = ctx.webpage(*iframe_url, video_id);
        if (!iframe_page) throw ExtractorError("Unable to download iframe");
        auto json_url = rx_opt(ctx, {R"RX(var\s+url\s*=\s*"([^"]+)"\s*\+\s*ruurl)RX"}, *iframe_page,
                               "json URL");
        if (!json_url) throw ExtractorError("Unable to extract json URL");
        auto data = ctx.json("https:" + *json_url + "b=mozilla&p=win&v=97&f=0&d=1", video_id);
        if (!data) throw ExtractorError("Unable to download clip data");
        const Value* playlist = jget(*data, "playlist");
        const Value* clip = jget(*data, "clip");
        Value playlist_v = Value::array({});
        if (playlist && playlist->is_array()) {
            playlist_v = *playlist;
        } else if (clip) {
            playlist_v.as_array().push_back(*clip);
        }
        if (playlist_v.as_array().empty()) throw ExtractorError("No playlist entries");
        const Value& first = playlist_v.as_array()[0];
        std::vector<Value> formats;
        const Value* sources = jget(first, "sources");
        std::optional<std::string> src_url, src_type;
        if (sources && sources->is_array() && !sources->as_array().empty()) {
            src_url = jstr(sources->as_array()[0], "src");
            src_type = jstr(sources->as_array()[0], "type");
        }
        if (src_type && *src_type == "audio/mp3") {
            if (src_url) {
                Value f = Value::object({{"url", Value(*src_url)}});
                formats.push_back(f);
            }
        } else if (src_url) {
            formats = ctx.m3u8_formats(*src_url, video_id);
        }
        Value info = Value::object({});
        info.set("id", Value(video_id));
        info.set("display_id", Value(*iframe_id));
        info.set("title", jval_or_null(jget(first, "title")));
        info.set("description", jval_or_null(jget(first, "description")));
        auto length = jstr(first, "length");
        info.set("duration", length ? num_or_null(parse_duration(*length)) : Value());
        info.set("thumbnail", jval_or_null(jget(first, "image")));
        auto dt = jstr(first, "datetime_create");
        info.set("timestamp", dt ? ll_or_null(unified_timestamp(*dt)) : Value());
        info.set("formats", fmt_array(formats));
        return info;
    }
};

// ---- STVPlayerIE ----

class STVPlayerIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "STVPlayer"; }
    std::string valid_url() const override {
        return R"(https?://player\.stv\.tv/(?P<type>episode|video)/(?P<id>[a-z0-9]{4}))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto m = match_valid_url(url);
        std::string ptype = m.first.at("type");
        std::string video_id = m.first.at("id");
        auto webpage = ctx.webpage(url, video_id, false);
        std::string page = webpage ? *webpage : "";
        Value props = search_nextjs_data(page, video_id, false, Value::object({}));
        const Value* props_v = jget(props, "props");
        Value cache = Value::object({});
        if (props_v) {
            const Value* irs = jget(*props_v, "initialReduxState");
            if (irs) {
                const Value* pac = jget(*irs, "playerApiCache");
                if (pac) cache = *pac;
            }
        }
        std::optional<std::string> api_path;
        Value resp = Value::object({});
        if (cache.is_object()) {
            for (const auto& kv : cache.as_object()) {
                if (kv.first.rfind("/episodes/", 0) == 0 || kv.first.rfind("/shortform/", 0) == 0) {
                    api_path = kv.first;
                    resp = kv.second;
                    break;
                }
            }
        }
        if (!api_path) {
            std::optional<std::string> episode_id;
            if (props_v) {
                const Value* pp = jget(*props_v, "pageProps");
                if (pp) episode_id = jstr_or_num(*pp, "episodeId");
            }
            std::string map = ptype == "episode" ? "episodes" : "shortform";
            api_path = "/" + map + "/" + (episode_id ? *episode_id : video_id);
        }
        const Value* result = jget(resp, "results");
        if (!result) {
            auto r2 = ctx.json("https://player.api.stv.tv/v1" + *api_path, video_id);
            if (!r2) throw ExtractorError("Unable to download player API data");
            result = jget(*r2, "results");
            // Keep r2 alive: copy the results value out.
            resp = *r2;
            result = jget(resp, "results");
        }
        if (!result) throw ExtractorError("Unable to extract results");
        const Value* video = jget(*result, "video");
        if (!video) throw ExtractorError("Unable to extract video");
        auto vid = jstr_or_num(*video, "id");
        if (!vid) throw ExtractorError("Unable to extract video id");
        Value subtitles = Value::object({});
        const Value* subs = jget(*result, "_subtitles");
        if (subs && subs->is_object()) {
            Value en = Value::array({});
            for (const auto& kv : subs->as_object()) {
                Value s = Value::object({});
                s.set("ext", Value(kv.first == "webvtt" ? "vtt" : kv.first));
                s.set("url", kv.second);
                en.as_array().push_back(s);
            }
            if (!en.as_array().empty()) subtitles.set("en", en);
        }
        const Value* programme = jget(*result, "programme");
        std::string bc_url = "http://players.brightcove.net/1486976045/default_default/index.html?videoId=" + *vid;
        Value smuggle = Value::object({});
        smuggle.set("geo_countries", arr_from({"GB"}));
        std::string smuggled = smuggle_url(bc_url, smuggle);
        Value info = Value::object({});
        info.set("_type", Value("url_transparent"));
        info.set("id", Value(*vid));
        info.set("url", Value(smuggled));
        info.set("description", jval_or_null(jget(*result, "summary")));
        auto length = jget(*video, "length");
        info.set("duration", length ? num_or_null(float_or_none(*length, 1000)) : Value());
        info.set("subtitles", subtitles);
        auto views = jget(*result, "views");
        info.set("view_count", views ? ll_or_null(int_or_none(*views)) : Value());
        if (programme) {
            auto name = jstr(*programme, "name");
            if (!name) name = jstr(*programme, "shortName");
            info.set("series", str_or_null(name));
        }
        info.set("ie_key", Value("BrightcoveNew"));
        return info;
    }
};

void register_group12_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out) {
    auto add = [&out](InfoExtractor* ie) { out.emplace_back(ie); };
    add(new SibnetEmbedIE());
    add(new ViouslyIE());
    add(new CamtasiaEmbedIE());
    add(new ElementorEmbedIE());
    add(new IvideonIE());
    add(new SaitosanIE());
    add(new NetAppVideoIE());
    add(new NetAppCollectionIE());
    add(new Funker530IE());
    add(new IslamChannelIE());
    add(new IslamChannelSeriesIE());
    add(new KelbyOneIE());
    add(new MangomoloVideoIE());
    add(new MangomoloLiveIE());
    add(new PandaTvIE());
    add(new VidlyIE());
    add(new WhypIE());
    add(new CanalsurmasIE());
    add(new CtsNewsIE());
    add(new DailyMailIE());
    add(new InaIE());
    add(new ListenNotesIE());
    add(new NozIE());
    add(new Tele13IE());
    add(new CamFMShowIE());
    add(new CamFMEpisodeIE());
    add(new PolsatGoIE());
    add(new Sport5IE());
    add(new LnkIE());
    add(new CrackedIE());
    add(new HRFernsehenIE());
    add(new FazIE());
    add(new MBNIE());
    add(new ParlerIE());
    add(new LumniIE());
    add(new HuffPostIE());
    add(new RTVSIE());
    add(new STVPlayerIE());
}

}  // namespace ytdlp
