// Site extractors, group 25: Nexx, Cellebrite, RideHome, OneNewsNZ,
// SampleFocus, RadioKapital, HSE, IHeartRadio, Audiodraft, RinseFM,
// Gronkh, Markiza, Nate, PalcoMP3, Parti, WWE.
// See extractors_group25.hpp for the list and the deferred items.
#include "extractors_group25.hpp"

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
#include <utility>
#include <vector>

#include <openssl/evp.h>

#include "cookies.hpp"
#include "extractor_common.hpp"
#include "extractor_manifests.hpp"
#include "extractor_net.hpp"
#include "pp_ffmpeg.hpp"  // media_common_audio
#include "pp_metadataparser.hpp"  // PyRegex (re.sub)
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
    if (v && v->is_string()) {
        auto c = clean_html(v->as_string());
        return c ? c : v->as_string();
    }
    auto g0 = search_regex_group(pats, text, name, 0, o);
    if (!g0 || !g0->is_string()) return std::nullopt;
    auto c = clean_html(g0->as_string());
    return c ? c : g0->as_string();
}
std::string rx_fatal(ExtractContext& ctx, const std::vector<std::string>& pats,
                     const std::string& text, const std::string& name) {
    auto v = rx_opt(ctx, pats, text, name);
    if (!v) throw RegexNotFoundError("Unable to extract " + name);
    return *v;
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
Value jval_or_null(const Value* v) { return v ? *v : Value(); }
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
        std::ostringstream oss;
        oss << static_cast<long long>(f->as_number());
        return oss.str();
    }
    return std::nullopt;
}
std::optional<long long> jint_opt(const Value* v) {
    return v ? int_or_none(*v) : std::nullopt;
}
std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}
std::optional<double> fnum_opt(const Value* v) {
    return v ? float_or_none(*v) : std::nullopt;
}
// Python make_archive_id: f'{ie_key.lower()} {video_id}'.
std::string archive_id(const std::string& ie_key, const std::string& video_id) {
    std::string k = ie_key;
    for (auto& c : k) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return k + " " + video_id;
}
// md5 hex digest, like hashlib.md5(s.encode()).hexdigest().
std::string md5_hex(const std::string& s) {
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int len = 0;
    EVP_Digest(s.data(), s.size(), digest, &len, EVP_md5(), nullptr);
    static const char* hex = "0123456789abcdef";
    std::string out;
    for (unsigned int i = 0; i < len; ++i) {
        out += hex[digest[i] >> 4];
        out += hex[digest[i] & 15];
    }
    return out;
}
// Python str formatting with a single %s: replace the first "%s".
std::string pct_s(const std::string& fmt, const std::string& arg) {
    size_t p = fmt.find("%s");
    if (p == std::string::npos) return fmt;
    return fmt.substr(0, p) + arg + fmt.substr(p + 2);
}
// Python str % (a, b): replace the first two "%s" in order.
std::string pct_ss(const std::string& fmt, const std::string& a, const std::string& b) {
    return pct_s(pct_s(fmt, a), b);
}
// Split a string on a single char (Python str.split).
std::vector<std::string> split_char(const std::string& s, char c) {
    std::vector<std::string> out;
    size_t start = 0;
    for (size_t i = 0; i <= s.size(); ++i) {
        if (i == s.size() || s[i] == c) {
            out.push_back(s.substr(start, i - start));
            start = i + 1;
        }
    }
    return out;
}
bool starts_with(const std::string& s, const std::string& prefix) {
    return s.rfind(prefix, 0) == 0;
}
bool contains(const std::string& s, const std::string& sub) {
    return s.find(sub) != std::string::npos;
}

// Boilerplate for the common one-class-per-file extractors.
#define IE_CLASS(name, key, valid)                                    \
    class name : public InfoExtractor {                              \
    public:                                                          \
        std::string ie_key() const override { return key; }         \
        std::string valid_url() const override { return valid; }    \
        Value real_extract(const std::string& url, ExtractContext& ctx) override {

#define IE_END } };

SearchOpts nonfatal_opts(ExtractContext& ctx) {
    SearchOpts o;
    o.fatal = false;
    o.warn = ctx.warn;
    return o;
}
std::optional<std::string> og_title(ExtractContext& ctx, const std::string& html) {
    return og_search_title(html, nonfatal_opts(ctx));
}

// ---- nexx.py ----
// The free/3q/azure format extractors are ported in full (URL construction
// plus the shared m3u8/mpd/ism manifest parsers); the manifest fetches are
// fatal=False, like Python.

Value nexx_call_api(ExtractContext& ctx, const std::string& domain_id,
                    const std::string& path, const std::string& video_id,
                    const std::vector<std::pair<std::string, std::string>>& data,
                    const std::map<std::string, std::string>& extra_headers) {
    std::map<std::string, std::string> headers = extra_headers;
    headers["Content-Type"] = "application/x-www-form-urlencoded; charset=UTF-8";
    std::vector<std::pair<std::string, std::vector<std::string>>> params;
    for (const auto& kv : data) params.push_back({kv.first, {kv.second}});
    auto body_bytes = urlencode_postdata(params);
    std::string body(body_bytes.begin(), body_bytes.end());
    auto result = download_json(ctx.fetch,
                                "https://api.nexx.cloud/v3/" + domain_id + "/" + path,
                                video_id, std::nullopt, true, body, headers);
    if (!result || !result->is_object()) throw ExtractorError("Unable to download API JSON");
    // Python: _handle_error.
    const Value* metadata = jget(*result, "metadata");
    if (metadata) {
        if (auto notice = jstr(*metadata, "notice")) {
            if (ctx.warn) ctx.warn("Nexx said: " + *notice);
        }
        long long status = 200;
        if (const Value* st = jget(*metadata, "status")) {
            if (auto n = int_or_none(*st)) status = *n;
        }
        if (status < 200 || status >= 300) {
            std::string hint = jstr(*metadata, "errorhint").value_or("");
            throw ExtractorError("Nexx said: " + hint, true);
        }
    }
    const Value* r = jget(*result, "result");
    if (!r) throw ExtractorError("Unable to extract API result");
    return *r;
}

const Value* nexx_find_video(const Value& result, const std::string& video_id) {
    if (result.is_object()) return &result;
    if (result.is_array()) {
        long long vid = -1;
        try { vid = std::stoll(video_id); } catch (...) {}
        for (const auto& v : result.as_array()) {
            if (!v.is_object()) continue;
            const Value* general = jget(v, "general");
            if (!general) continue;
            if (auto idv = jint_opt(jget(*general, "ID"))) {
                if (*idv == vid) return &v;
            }
        }
    }
    return nullptr;
}

std::vector<Value> nexx_free_formats(ExtractContext& ctx, const Value& video,
                                     const std::string& video_id) {
    const Value* stream_data = jget(video, "streamdata");
    const Value* general = jget(video, "general");
    if (!stream_data || !general) throw ExtractorError("Unable to extract stream data");
    std::string video_hash = jstr(*general, "hash").value_or("");
    std::string ps = jstr(*stream_data, "originalDomain").value_or("");
    auto apply_folder = jint_opt(jget(*stream_data, "applyFolderHierarchy")).value_or(0);
    if (apply_folder == 1) {
        char buf[8];
        std::snprintf(buf, sizeof(buf), "%04d", std::stoi(video_id));
        std::string s(buf);
        std::reverse(s.begin(), s.end());
        ps += "/" + s.substr(0, 2) + "/" + s.substr(2, 2);
    }
    ps += "/" + video_id + "/" + video_hash + "_";
    std::string t = "http://%s" + ps;
    std::string fd = jstr(*stream_data, "azureFileDistribution").value_or("");
    std::string cdn_provider = jstr(*stream_data, "cdnProvider").value_or("");
    auto apply_azure = jint_opt(jget(*stream_data, "applyAzureStructure")).value_or(0);
    auto p0 = [&](long long p) { return apply_azure == 1 ? "_" + std::to_string(p) : ""; };
    std::vector<Value> formats;
    if (cdn_provider == "ak") {
        t += ",";
        for (const auto& i : split_char(fd, ',')) {
            auto p = split_char(i, ':');
            if (p.size() < 2) continue;
            long long n = 0;
            try { n = std::stoll(p[0]); } catch (...) {}
            t += p[1] + p0(n) + ",";
        }
        t += ".mp4.csmil/master.%s";
    } else if (cdn_provider == "ce") {
        auto k = split_char(t, '/');
        std::string h = k.empty() ? "" : k.back();
        if (!k.empty()) k.pop_back();
        std::string http_base;
        for (size_t i = 0; i < k.size(); ++i) {
            if (i) http_base += "/";
            http_base += k[i];
        }
        // Python: http_base = t = '/'.join(k) — t loses the trailing part.
        t = http_base;
        http_base = pct_s(http_base, jstr(*stream_data, "cdnPathHTTP").value_or(""));
        t += "/asset.ism/manifest.%s?dcp_ver=aos4&videostream=";
        std::string a;
        for (const auto& i : split_char(fd, ',')) {
            auto p = split_char(i, ':');
            if (p.size() < 2) continue;
            long long tbr = 0;
            try { tbr = std::stoll(p[0]); } catch (...) {}
            std::string filename = h + p[1] + p0(tbr) + ".mp4";
            Value f = Value::object({
                {"url", Value(http_base + "/" + filename)},
                {"format_id", Value("free-http-" + std::to_string(tbr))},
                {"tbr", Value(static_cast<double>(tbr))},
            });
            auto wh = split_char(p[1], 'x');
            if (wh.size() == 2) {
                if (auto w = int_or_none(Value(wh[0]))) f.set("width", Value(static_cast<double>(*w)));
                if (auto hh = int_or_none(Value(wh[1]))) f.set("height", Value(static_cast<double>(*hh)));
            }
            formats.push_back(f);
            a = filename + ":" + std::to_string(tbr * 1000);
            t += a + ",";
        }
        if (!t.empty() && t.back() == ',') t.pop_back();
        std::string first = split_char(a, ':').empty() ? "" : split_char(a, ':')[0];
        t += "&audiostream=" + first;
    } else {
        throw ExtractorError("Unsupported free CDN provider: " + cdn_provider);
    }
    if (cdn_provider == "ce") {
        auto mpd = ctx.mpd_formats(
            pct_ss(t, jstr(*stream_data, "cdnPathDASH").value_or(""), "mpd"), video_id,
            [] { ManifestOpts o; o.mpd_id = "free-dash"; o.fatal = false; return o; }());
        for (auto& f : mpd) formats.push_back(f);
    }
    M3u8Opts mo;
    mo.ext = "mp4";
    mo.entry_protocol = "m3u8_native";
    mo.m3u8_id = "free-hls";
    mo.fatal = false;
    auto hls = ctx.m3u8_formats(pct_s(t, jstr(*stream_data, "cdnPathHLS").value_or("")), video_id, mo);
    for (auto& f : hls) formats.push_back(f);
    return formats;
}

std::vector<Value> nexx_3q_formats(ExtractContext& ctx, const Value& video,
                                   const std::string& video_id) {
    const Value* stream_data = jget(video, "streamdata");
    if (!stream_data) throw ExtractorError("Unable to extract stream data");
    std::string q_acc = jstr(*stream_data, "qAccount").value_or("");
    std::string q_prefix = jstr(*stream_data, "qPrefix").value_or("");
    std::string q_locator = jstr(*stream_data, "qLocator").value_or("");
    std::string q_hash = jstr(*stream_data, "qHash").value_or("");
    std::optional<std::string> protection_key;
    if (const Value* pd = jget(video, "protectiondata")) protection_key = jstr(*pd, "key");
    auto shield_base = [&](const std::string& shield_type) {
        for (const char* secure : {"", "s"}) {
            std::string key = "cdnShield" + shield_type + "HTTP" +
                              std::string(secure[0] ? "S" : "");
            if (auto v = jstr(*stream_data, key)) {
                return std::string("http") + secure + "://" + *v;
            }
        }
        std::string base = "http://sdn-global-";
        base += (shield_type == "prog" || shield_type == "Prog") ? "prog" : "streaming";
        base += "-cache.3qsdn.com/";
        if (protection_key) base += "s/" + *protection_key + "/";
        return base;
    };
    std::string stream_base = shield_base("");
    std::vector<Value> formats;
    std::string q_hevc = jstr(*stream_data, "qHEVCHash").value_or("");
    std::string hevc_hash = !q_hevc.empty() ? q_hevc : q_hash;
    M3u8Opts mo;
    mo.ext = "mp4";
    mo.m3u8_id = "3q-hls";
    mo.fatal = false;
    auto hls = ctx.m3u8_formats(
        stream_base + q_acc + "/files/" + q_prefix + "/" + q_locator + "/" + q_acc + "-" +
            hevc_hash + ".ism/manifest.m3u8",
        video_id, mo);
    for (auto& f : hls) formats.push_back(f);
    ManifestOpts mpo;
    mpo.mpd_id = "3q-dash";
    mpo.fatal = false;
    auto mpd = ctx.mpd_formats(
        stream_base + q_acc + "/files/" + q_prefix + "/" + q_locator + "/" + q_acc + "-" +
            q_hash + ".ism/manifest.mpd",
        video_id, mpo);
    for (auto& f : mpd) formats.push_back(f);
    std::string prog_base = shield_base("Prog");
    std::string q_refs = jstr(*stream_data, "qReferences").value_or("");
    // Python: f"-{tbr}" if tbr else "" — value-falsy (tbr 0 drops the suffix).
    auto tbr_suffix = [](const std::optional<long long>& t) {
        return (t && *t != 0) ? "-" + std::to_string(*t) : std::string("");
    };
    for (const auto& fd : split_char(q_refs, ',')) {
        auto ss = split_char(fd, ':');
        if (ss.size() != 3) continue;
        auto tbr = int_or_none(Value(ss[1]), 1000);
        Value f = Value::object({
            {"url", Value(prog_base + q_acc + "/uploads/" + q_acc + "-" + ss[2] + ".webm")},
            {"format_id", Value("3q-" + ss[0] + tbr_suffix(tbr))},
            {"tbr", Value(static_cast<double>(tbr.value_or(0)))},
        });
        formats.push_back(f);
    }
    std::string azfd = jstr(*stream_data, "azureFileDistribution").value_or("");
    for (const auto& fd : split_char(azfd, ',')) {
        auto ss = split_char(fd, ':');
        if (ss.size() != 3) continue;
        auto tbr = int_or_none(Value(ss[0]));
        auto wh = split_char(ss[1], 'x');
        Value f = Value::object({
            {"url", Value(prog_base + q_acc + "/files/" + q_prefix + "/" + q_locator + "/" +
                          ss[2] + ".mp4")},
            {"format_id", Value("3q-http-" + tbr_suffix(tbr))},
            {"tbr", Value(static_cast<double>(tbr.value_or(0)))},
        });
        if (wh.size() == 2) {
            if (auto w = int_or_none(Value(wh[0]))) f.set("width", Value(static_cast<double>(*w)));
            if (auto hh = int_or_none(Value(wh[1]))) f.set("height", Value(static_cast<double>(*hh)));
        }
        formats.push_back(f);
    }
    return formats;
}

std::vector<Value> nexx_azure_formats(ExtractContext& ctx, const Value& video,
                                      const std::string& video_id) {
    const Value* stream_data = jget(video, "streamdata");
    if (!stream_data) throw ExtractorError("Unable to extract stream data");
    std::string azure_locator = jstr(*stream_data, "azureLocator").value_or("");
    std::string azure_account = jstr(*stream_data, "azureAccount").value_or("");
    auto shield_base = [&](const std::string& shield_type, bool is_static) {
        for (const char* secure : {"", "s"}) {
            std::string key = "cdnShield" + shield_type + "HTTP" +
                              std::string(secure[0] ? "S" : "");
            if (auto v = jstr(*stream_data, key)) {
                return std::string("http") + secure + "://" + *v;
            }
        }
        std::string account = azure_account;
        // Python: .replace('nexxplayplus', '').replace('nexxplayfb', '').
        for (const char* rep : {"nexxplayplus", "nexxplayfb"}) {
            size_t p = 0;
            while ((p = account.find(rep, p)) != std::string::npos) account.erase(p, std::strlen(rep));
        }
        long long num = 0;
        try { num = std::stoll(account); } catch (...) {}
        char buf[64];
        bool fb = contains(azure_account, "fb");
        std::snprintf(buf, sizeof(buf), "http://nx-%s%02lld.akamaized.net/",
                      fb ? (is_static ? "df" : "f") : (is_static ? "d" : "p"),
                      num);
        return std::string(buf);
    };
    std::string language = "";
    if (const Value* general = jget(video, "general")) language = jstr(*general, "language_raw").value_or("");
    std::string azure_stream_base = shield_base("", false);
    bool is_ml = language.find(',') != std::string::npos;
    std::string azure_manifest_url = azure_stream_base + azure_locator + "/" + video_id +
                                     "_src" + (is_ml ? "_manifest" : "") + ".ism/Manifest%s";
    std::optional<std::string> protection_token;
    if (const Value* pd = jget(video, "protectiondata")) protection_token = jstr(*pd, "token");
    if (protection_token) azure_manifest_url += "?hdnts=" + *protection_token;
    std::vector<Value> formats;
    M3u8Opts mo;
    mo.ext = "mp4";
    mo.entry_protocol = "m3u8_native";
    mo.m3u8_id = "azure-hls";
    mo.fatal = false;
    auto hls = ctx.m3u8_formats(pct_s(azure_manifest_url, "(format=m3u8-aapl)"), video_id, mo);
    for (auto& f : hls) formats.push_back(f);
    ManifestOpts mpo;
    mpo.mpd_id = "azure-dash";
    mpo.fatal = false;
    auto mpd = ctx.mpd_formats(pct_s(azure_manifest_url, "(format=mpd-time-csf)"), video_id, mpo);
    for (auto& f : mpd) formats.push_back(f);
    ManifestOpts iso;
    iso.ism_id = "azure-mss";
    iso.fatal = false;
    auto ism = ctx.ism_formats(pct_s(azure_manifest_url, ""), video_id, iso);
    for (auto& f : ism) formats.push_back(f);
    std::string prog_base = shield_base("Prog", true);
    std::string azfd = jstr(*stream_data, "azureFileDistribution").value_or("");
    if (!azfd.empty()) {
        for (const auto& fd : split_char(azfd, ',')) {
            auto ss = split_char(fd, ':');
            if (ss.size() != 2) continue;
            auto tbr = int_or_none(Value(ss[0]));
            if (!tbr) continue;
            Value f = Value::object({
                {"url", Value(prog_base + azure_locator + "/" + video_id + "_src_" + ss[1] +
                              "_" + std::to_string(*tbr) + ".mp4")},
                {"format_id", Value("azure-http-" + std::to_string(*tbr))},
                {"tbr", Value(static_cast<double>(*tbr))},
            });
            auto wh = split_char(ss[1], 'x');
            if (wh.size() == 2) {
                if (auto w = int_or_none(Value(wh[0]))) f.set("width", Value(static_cast<double>(*w)));
                if (auto hh = int_or_none(Value(wh[1]))) f.set("height", Value(static_cast<double>(*hh)));
            }
            formats.push_back(f);
        }
    }
    return formats;
}

IE_CLASS(NexxIE, "Nexx",
         R"RE((?:https?://api\.nexx(?:\.cloud|cdn\.com)/v3(?:\.\d)?/(?P<domain_id>\d+)/videos/byid/|nexx:(?:(?P<domain_id_s>\d+):)?|https?://arc\.nexx\.cloud/api/video/)(?P<id>\d+))RE")
    auto m = match_valid_url(url);
    std::string domain_id;
    auto it = m.first.find("domain_id");
    if (it != m.first.end() && !it->second.empty()) domain_id = it->second;
    else {
        auto it2 = m.first.find("domain_id_s");
        if (it2 != m.first.end()) domain_id = it2->second;
    }
    std::string video_id = m.first["id"];
    const Value* video = nullptr;
    Value video_holder;
    auto arc = ctx.json("https://arc.nexx.cloud/api/video/" + video_id + ".json", video_id, false);
    if (arc && arc->is_object()) {
        const Value* result = jget(*arc, "result");
        if (result) {
            const Value* found = nexx_find_video(*result, video_id);
            if (found) {
                video_holder = *found;
                video = &video_holder;
            }
        }
    }
    if (!video) {
        // Reverse engineered from JS code (see getDeviceID function).
        std::random_device rd;
        std::mt19937 gen(rd());
        std::uniform_int_distribution<int> d14(1, 4);
        std::uniform_int_distribution<int> d5(10000, 99999);
        std::uniform_int_distribution<int> d19(1, 9);
        std::string device_id = std::to_string(d14(gen)) + ":" +
                                std::to_string(static_cast<long long>(std::time(nullptr))) + ":" +
                                std::to_string(d5(gen)) + std::to_string(d19(gen));
        Value result = nexx_call_api(ctx, domain_id, "session/init", video_id,
                                     {{"nxp_devh", device_id},
                                      {"nxp_userh", ""},
                                      {"precid", "0"},
                                      {"playlicense", "0"},
                                      {"screenx", "1920"},
                                      {"screeny", "1080"},
                                      {"playerversion", "6.0.00"},
                                      {"gateway", "html5"},
                                      {"adGateway", ""},
                                      {"explicitlanguage", "en-US"},
                                      {"addTextTemplates", "1"},
                                      {"addDomainData", "1"},
                                      {"addAdModel", "1"}},
                                     {{"X-Request-Enable-Auth-Fallback", "1"}});
        std::string cid;
        if (const Value* g = jget(result, "general")) cid = jstr(*g, "cid").value_or("");
        std::string secret;
        if (const Value* dev = jget(result, "device")) secret = jstr(*dev, "domaintoken").value_or("");
        // Reversed from JS: domaintoken sliced by device_id digits.
        if (!device_id.empty() && !secret.empty()) {
            int start = device_id[0] - '0';
            int cut = device_id.back() - '0';
            if (start < static_cast<int>(secret.size())) secret = secret.substr(start);
            if (cut < static_cast<int>(secret.size())) secret = secret.substr(0, secret.size() - cut);
        }
        std::string request_token = md5_hex("byid" + domain_id + secret);
        Value result2 = nexx_call_api(ctx, domain_id, "videos/byid/" + video_id, video_id,
                                      {{"additionalfields", "language,channel,format,licenseby,slug,fileversion,episode,season"},
                                       {"addInteractionOptions", "1"},
                                       {"addStatusDetails", "1"},
                                       {"addStreamDetails", "1"},
                                       {"addFeatures", "1"},
                                       {"addCaptions", "vtt"},
                                       {"addScenes", "1"},
                                       {"addChapters", "1"},
                                       {"addHotSpots", "1"},
                                       {"addConnectedMedia", "persons"},
                                       {"addBumpers", "1"}},
                                      {{"X-Request-CID", cid},
                                       {"X-Request-Token", request_token}});
        const Value* found = nexx_find_video(result2, video_id);
        if (!found) throw ExtractorError("Unable to extract video data");
        video_holder = *found;
        video = &video_holder;
    }
    const Value* general = jget(*video, "general");
    if (!general) throw ExtractorError("Unable to extract video data");
    std::string title = jstr(*general, "title").value_or("");
    std::string cdn;
    if (const Value* sd = jget(*video, "streamdata")) cdn = jstr(*sd, "cdnType").value_or("");
    std::vector<Value> formats;
    if (cdn == "azure") formats = nexx_azure_formats(ctx, *video, video_id);
    else if (cdn == "free") formats = nexx_free_formats(ctx, *video, video_id);
    else if (cdn == "3q") formats = nexx_3q_formats(ctx, *video, video_id);
    else throw ExtractorError(cdn + " formats are currently not supported", true);
    Value fmts = Value::array({});
    for (auto& f : formats) fmts.as_array().push_back(f);
    Value subtitles = Value::object({});
    if (const Value* caps = jget(*video, "captiondata")) {
        if (caps->is_array()) {
            for (const auto& sub : caps->as_array()) {
                if (!sub.is_object()) continue;
                std::string lang = jstr(sub, "language").value_or("en");
                Value* arr = subtitles.find(lang);
                if (!arr) {
                    subtitles.set(lang, Value::array({}));
                    arr = subtitles.find(lang);
                }
                const Value* data = jget(sub, "data");
                if (data && data->is_array()) {
                    std::string srt;
                    size_t i = 0;
                    for (const auto& line : data->as_array()) {
                        if (!line.is_object()) continue;
                        if (i) srt += "\n\n";
                        double from_ms = fnum_opt(jget(line, "fromms")).value_or(0);
                        double to_ms = fnum_opt(jget(line, "toms")).value_or(0);
                        srt += std::to_string(i + 1) + "\n" +
                               srt_subtitles_timecode(from_ms / 1000) + " --> " +
                               srt_subtitles_timecode(to_ms / 1000) + "\n" +
                               jstr(line, "caption").value_or("");
                        ++i;
                    }
                    Value e = Value::object({{"ext", Value("srt")}, {"data", Value(srt)}});
                    if (auto n = jstr(sub, "language_long")) e.set("name", Value(*n));
                    else if (auto n2 = jstr(sub, "title")) e.set("name", Value(*n2));
                    arr->as_array().push_back(e);
                } else if (auto u = jstr(sub, "url")) {
                    Value e = Value::object({{"url", Value(*u)}});
                    if (auto ext = jstr(sub, "format")) e.set("ext", Value(*ext));
                    if (auto n = jstr(sub, "language_long")) e.set("name", Value(*n));
                    else if (auto n2 = jstr(sub, "title")) e.set("name", Value(*n2));
                    arr->as_array().push_back(e);
                }
            }
        }
    }
    Value info = Value::object({});
    info.set("id", Value(video_id));
    info.set("title", Value(title));
    info.set("alt_title", str_or_null(jstr(*general, "subtitle")));
    info.set("description", str_or_null(jstr(*general, "description")));
    info.set("release_year", ll_or_null(jint_opt(jget(*general, "year"))));
    std::optional<std::string> creator = jstr(*general, "studio");
    if (!creator) creator = jstr(*general, "studio_adref");
    info.set("creator", str_or_null(creator));
    std::optional<std::string> thumb;
    if (const Value* im = jget(*video, "imagedata")) thumb = jstr(*im, "thumb");
    info.set("thumbnail", str_or_null(thumb));
    info.set("duration", num_or_null(parse_duration(jval_or_null(jget(*general, "runtime")))));
    info.set("timestamp", ll_or_null(jint_opt(jget(*general, "uploaded"))));
    // Python traverse (('episodedata', 'general'), 'episode'): the tuple is
    // a branch, so it tries video['episodedata']['episode'] first, then
    // video['general']['episode'] — it does NOT descend into
    // episodedata.general (the oracle confirms null for this fixture).
    auto ep_season = [&](const char* key) -> std::optional<long long> {
        if (const Value* ep = jget(*video, "episodedata")) {
            if (auto v = jint_opt(jget(*ep, key))) return v;
        }
        return jint_opt(jget(*general, key));
    };
    info.set("episode_number", ll_or_null(ep_season("episode")));
    info.set("season_number", ll_or_null(ep_season("season")));
    Value cast = Value::array({});
    if (const Value* cm = jget(*video, "connectedmedia")) {
        if (cm->is_array()) {
            for (const auto& p : cm->as_array()) {
                if (auto t = jstr(p, "title")) cast.as_array().push_back(Value(*t));
            }
        }
    }
    info.set("cast", cast);
    info.set("formats", fmts);
    info.set("subtitles", subtitles);
    return info;
IE_END

std::optional<std::string> nexx_extract_domain_id(const std::string& webpage) {
    auto m = findall_regex(
        R"RE(<script\b[^>]+\bsrc=["'](?:https?:)?//(?:require|arc)\.nexx(?:\.cloud|cdn\.com)/(?:sdk/)?(\d+))RE",
        webpage);
    if (!m.empty() && !m[0].empty() && m[0].size() > 1) return m[0][1];
    return std::nullopt;
}

std::vector<std::string> nexx_extract_embed_urls(const std::string& webpage) {
    std::vector<std::string> entries;
    auto domain_id = nexx_extract_domain_id(webpage);
    if (domain_id) {
        auto m = findall_regex(
            R"RE((?is)onPLAYReady.+?_play\.(?:init|(?:control\.)?addPlayer)\s*\(.+?\s*,\s*["']?(\d+))RE",
            webpage);
        for (const auto& row : m) {
            if (row.size() > 1 && !row[1].empty()) {
                entries.push_back("https://api.nexx.cloud/v3/" + *domain_id +
                                  "/videos/byid/" + row[1]);
            }
        }
    }
    return entries;
}

IE_CLASS(NexxEmbedIE, "NexxEmbed",
         R"RE(https?://embed\.nexx(?:\.cloud|cdn\.com)/\d+/(?:video/)?(?P<id>[^/?#&]+))RE")
    std::string embed_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, embed_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    auto urls = nexx_extract_embed_urls(*webpage);
    if (urls.empty()) throw ExtractorError("Unable to extract Nexx embed URL");
    return url_result(urls[0], "Nexx");
IE_END

// ---- vidyard.py (VidyardBaseIE helpers, re-implemented here) ----
// Group 15 keeps these in an anonymous namespace inside
// extractors_group15.cpp, so CellebriteIE below duplicates them
// (same deviation as group 15: no Referer header on the HLS requests,
// M3u8Opts has no headers).
// The ('small', 'normal') thumbnailUrls branch yields nothing in Python
// (see the note in group 15), so the additional-metadata thumbnails
// survive.

Value arr_from_strs(const std::vector<std::string>& strs) {
    Value a = Value::array({});
    for (const auto& s : strs) a.as_array().push_back(Value(s));
    return a;
}

std::pair<Value, Value> vidyard_formats_and_subtitles(const Value& sources_in,
                                                      const std::string& video_id,
                                                      ExtractContext& ctx) {
    Value formats = Value::array({});
    Value subtitles = Value::object({});
    Value sources = sources_in.deep_copy();
    const Value* hls_list = nullptr;
    if (sources.is_object()) hls_list = sources.find("hls");
    auto add_hls = [&](const std::string& m3u8_url) {
        M3u8Opts o;
        o.ext = "mp4";
        o.m3u8_id = "hls";
        o.fatal = false;
        auto [fmts, subs] = ctx.m3u8_formats_and_subtitles(m3u8_url, video_id, o);
        for (auto& f : fmts) formats.as_array().push_back(f);
        subtitles = merge_subtitles({subtitles, subs});
    };
    bool got_hls = false;
    if (hls_list && hls_list->is_array()) {
        for (const Value& v : hls_list->as_array()) {
            if (!v.is_object()) continue;
            if (jstr(v, "profile").value_or("") == "auto") {
                auto u = jstr(v, "url");
                if (u && url_or_none(*u)) { add_hls(*u); got_hls = true; }
                break;
            }
        }
        if (!got_hls) {
            for (const Value& v : hls_list->as_array()) {
                if (!v.is_object()) continue;
                auto u = jstr(v, "url");
                if (u && url_or_none(*u)) add_hls(*u);
            }
        }
    }
    if (sources.is_object()) {
        for (const auto& [source_type, source_list] : sources.as_object()) {
            if (source_type == "hls") continue;
            if (!source_list.is_array()) continue;
            for (const Value& source : source_list.as_array()) {
                if (!source.is_object()) continue;
                auto u = jstr(source, "url");
                if (!u || !url_or_none(*u)) continue;
                auto profile = jstr(source, "profile");
                auto res = profile ? parse_resolution(*profile) : std::map<std::string, long long>{};
                Value f = Value::object({
                    {"url", Value(*u)},
                    {"ext", str_or_null(mimetype2ext(jstr(source, "mimeType")))},
                    {"format_id", Value(join_nonempty({std::optional<std::string>("http"),
                                                       std::optional<std::string>(source_type),
                                                       profile}, "-"))},
                });
                auto wi = res.find("width");
                if (wi != res.end()) f.set("width", Value(static_cast<double>(wi->second)));
                auto hi = res.find("height");
                if (hi != res.end()) f.set("height", Value(static_cast<double>(hi->second)));
                formats.as_array().push_back(f);
            }
        }
    }
    Value deduped = Value::array({});
    std::set<std::string> seen;
    for (const Value& f : formats.as_array()) {
        auto u = jstr(f, "url");
        if (u && !seen.insert(*u).second) continue;
        deduped.as_array().push_back(f);
    }
    return {deduped, subtitles};
}

Value vidyard_direct_subtitles(const Value& caption_json) {
    Value subs = Value::object({});
    if (!caption_json.is_array()) return subs;
    for (const Value& caption : caption_json.as_array()) {
        if (!caption.is_object()) continue;
        auto vtt = jstr(caption, "vttUrl");
        if (!vtt || !url_or_none(*vtt)) continue;
        std::string lang = jstr(caption, "language").value_or("und");
        Value entry = Value::object({
            {"url", Value(*vtt)},
            {"name", str_or_null(jstr(caption, "name"))},
        });
        const Value* existing = subs.find(lang);
        Value arr = existing ? *existing : Value::array({});
        arr.as_array().push_back(entry);
        subs.set(lang, arr);
    }
    return subs;
}

Value vidyard_additional_metadata(const std::string& video_id, ExtractContext& ctx) {
    auto meta = ctx.json("https://play.vidyard.com/video/" + video_id, video_id, false);
    Value out = Value::object({});
    if (!meta) return out;
    if (auto t = jstr(*meta, "name")) out.set("title", Value(*t));
    if (auto d = jint_opt(jget(*meta, "seconds"))) out.set("duration", Value(static_cast<double>(*d)));
    if (auto thumb = jstr(*meta, "thumbnailUrl")) {
        out.set("thumbnails", Value::array({Value::object({{"url", Value(*thumb)}})}));
    }
    const Value* sections = jget(*meta, "videoSections");
    if (sections && sections->is_array()) {
        Value chapters = Value::array({});
        for (const Value& s : sections->as_array()) {
            if (!s.is_object()) continue;
            auto ms = fnum_opt(jget(s, "milliseconds"));
            if (!ms) continue;
            Value ch = Value::object({
                {"title", str_or_null(jstr(s, "title"))},
                {"start_time", Value(*ms / 1000.0)},
            });
            chapters.as_array().push_back(ch);
        }
        if (!chapters.as_array().empty()) out.set("chapters", chapters);
    }
    return out;
}

Value vidyard_process_video_json(const Value& json_data, const std::string& video_id,
                                 ExtractContext& ctx) {
    const Value* sources = jget(json_data, "sources");
    auto [formats, subtitles] = vidyard_formats_and_subtitles(
        sources ? *sources : Value::object({}), video_id, ctx);
    const Value* captions = jget(json_data, "captions");
    if (captions) {
        subtitles = merge_subtitles({subtitles, vidyard_direct_subtitles(*captions)});
    }
    auto facade = jstr(json_data, "facadeUuid").value_or("");
    Value info = vidyard_additional_metadata(facade, ctx);
    info.set("id", Value(facade));
    auto display_id = jstr_or_num(json_data, "videoId");
    if (display_id) info.set("display_id", Value(*display_id));
    if (auto t = jstr(json_data, "name")) info.set("title", Value(*t));
    auto desc = jstr(json_data, "description");
    if (desc) {
        auto c = clean_html(desc);
        if (c && !c->empty()) info.set("description", Value(*c));
    }
    auto ms = fnum_opt(jget(json_data, "milliseconds"));
    auto secs = jint_opt(jget(json_data, "seconds"));
    if (ms) info.set("duration", Value(*ms / 1000.0));
    else if (secs) info.set("duration", Value(static_cast<double>(*secs)));
    const Value* thumb_urls = jget(json_data, "thumbnailUrls");
    if (thumb_urls && thumb_urls->is_object()) {
        // Python: ('thumbnailUrls', ('small', 'normal'), {'url': {url_or_none}})
        // — the branch yields one {'url': ...} dict per size, overriding the
        // additional-metadata thumbnails (the cellebrite oracle shows
        // small+normal, not the meta thumbnail).
        Value thumbs = Value::array({});
        for (const char* k : {"small", "normal"}) {
            auto u = jstr(*thumb_urls, k);
            if (u && url_or_none(*u)) {
                thumbs.as_array().push_back(Value::object({{"url", Value(*u)}}));
            }
        }
        if (!thumbs.as_array().empty()) info.set("thumbnails", thumbs);
    }
    const Value* tags = jget(json_data, "tags");
    if (tags && tags->is_array()) {
        std::vector<std::string> names;
        for (const Value& t : tags->as_array()) {
            auto n = jstr(t, "name");
            if (n) names.push_back(*n);
        }
        if (!names.empty()) info.set("tags", arr_from_strs(names));
    }
    info.set("formats", formats);
    info.set("subtitles", subtitles);
    info.set("http_headers", Value::object({{"Referer", Value("https://play.vidyard.com/")}}));
    return info;
}

Value vidyard_fetch_video_json(ExtractContext& ctx, const std::string& video_id) {
    auto data = ctx.json("https://play.vidyard.com/player/" + video_id + ".json", video_id);
    if (!data) throw ExtractorError("Unable to download player JSON");
    const Value* payload = jget(*data, "payload");
    if (!payload) throw ExtractorError("No payload in player JSON");
    return *payload;
}

std::vector<std::string> vidyard_extract_embed_urls(const std::string& webpage) {
    std::vector<std::string> urls;
    for (const auto& m : findall_regex(
             R"RE(<iframe[^>]* src=["']((?:https?:)?//play\.vidyard\.com/[\w-]+))RE", webpage)) {
        if (m.size() > 1 && !m[1].empty()) {
            std::string u = m[1];
            if (starts_with(u, "//")) u = "https:" + u;
            urls.push_back(u);
        }
    }
    for (const auto& m : findall_regex(
             R"RE(<(?:img|div)[^>]* class=(["'])(?:[^>"']* )?vidyard-player-embed(?: [^>"']*)?\1[^>]+>)RE",
             webpage)) {
        if (m.empty()) continue;
        auto attrs = extract_attributes(m[0]);
        if (auto uuid = jstr(attrs, "data-uuid")) {
            urls.push_back("https://play.vidyard.com/" + *uuid);
        }
    }
    for (const auto& m : findall_regex(
             R"RE(<script[^>]* id=["']vidyard_embed_code_([\w-]+)["'])RE", webpage)) {
        if (m.size() > 1 && !m[1].empty()) urls.push_back("https://play.vidyard.com/" + m[1]);
    }
    return urls;
}

// ---- cellebrite.py ----
IE_CLASS(CellebriteIE, "Cellebrite",
         R"RE(https?://cellebrite\.com/(?:\w+)?/(?P<id>[\w-]+))RE")
    std::string slug = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, slug);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    auto embed_urls = vidyard_extract_embed_urls(*webpage);
    if (embed_urls.empty()) throw ExtractorError("No Vidyard video embeds found on page");
    std::string video_id = url_basename(embed_urls[0]);
    Value payload = vidyard_fetch_video_json(ctx, video_id);
    const Value* chapters = jget(payload, "chapters");
    if (!chapters || !chapters->is_array() || chapters->as_array().empty())
        throw ExtractorError("No chapters in player JSON");
    Value info = vidyard_process_video_json(chapters->as_array()[0], video_id, ctx);
    if (auto did = jstr(info, "display_id")) {
        info.set("_old_archive_ids",
                 Value::array({Value(archive_id("Cellebrite", *did))}));
    }
    if (auto thumb = og_search_thumbnail(*webpage, nonfatal_opts(ctx))) {
        const Value* thumbs = jget(info, "thumbnails");
        Value arr = thumbs ? *thumbs : Value::array({});
        arr.as_array().push_back(Value::object({{"url", Value(*thumb)}}));
        info.set("thumbnails", arr);
    }
    // Python returns {'description': og_desc, **info}, so the video
    // description wins when present and the og one is the fallback.
    const Value* cur_desc = jget(info, "description");
    if (!cur_desc || cur_desc->is_null()) {
        info.set("description", str_or_null(og_search_description(*webpage, nonfatal_opts(ctx))));
    }
    return info;
IE_END

// ---- ridehome.py ----
// Deviation: Python filters the iframeContainer divs' data-src attributes
// through Art19IE.suitable; the C++ port matches the same
// rss.art19.com/episodes/<uuid>.mp3 shape directly (Art19IE lives in
// group 24, its valid_url is the rss URL below).
IE_CLASS(RideHomeIE, "RideHome",
         R"RE(https?://(?:www\.)?ridehome\.info/show/[\w-]+/(?P<id>[\w-]+)/?(?:$|[?#]))RE")
    std::string article_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, article_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::vector<std::string> urls;
    for (const auto& el : get_elements_html_by_class("iframeContainer", *webpage)) {
        auto attrs = extract_attributes(el);
        auto src = jstr(attrs, "data-src");
        if (!src) continue;
        // Art19IE._VALID_URL (rss.art19.com/episodes/<id>.mp3).
        PyRegex art19(R"(https?://rss\.art19\.com/episodes/[\w-]+\.mp3)");
        std::map<std::string, std::string> groups;
        if (art19.search(*src, groups)) urls.push_back(*src);
    }
    return playlist_from_matches(urls, article_id, std::nullopt, "Art19");
IE_END

// ---- onenewsnz.py ----
IE_CLASS(OneNewsNZIE, "1News",
         R"RE(https?://(?:www\.)?(?:1|one)news\.co\.nz/\d+/\d+/\d+/(?P<id>[^/?#&]+))RE")
    std::string display_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value fusion = search_json(R"RE(Fusion\.globalContent\s*=)RE", *webpage,
                               "fusion metadata", display_id);
    Value entries = Value::array({});
    const Value* elements = jget(fusion, "content_elements");
    if (elements && elements->is_array()) {
        for (const Value& item : elements->as_array()) {
            if (!item.is_object()) continue;
            std::string subtype = jstr(item, "subtype").value_or("");
            if (subtype == "video") {
                std::string account = "963482464001";
                std::optional<std::string> video_id;
                if (const Value* embed = jget(item, "embed")) {
                    if (const Value* cfg = jget(*embed, "config")) {
                        if (auto a = jstr(*cfg, "brightcoveAccount")) account = *a;
                        video_id = jstr(*cfg, "brightcoveVideoId");
                    }
                }
                if (!video_id) continue;
                std::string bc_url = "http://players.brightcove.net/" + account +
                                     "/0xpHIR6IB_default/index.html?videoId=" + *video_id;
                entries.as_array().push_back(url_result(bc_url, "BrightcoveNew"));
            } else if (subtype == "youtube") {
                std::optional<std::string> video_id_or_url;
                if (const Value* ref = jget(item, "referent")) video_id_or_url = jstr(*ref, "id");
                if (!video_id_or_url) {
                    if (const Value* raw = jget(item, "raw_oembed")) video_id_or_url = jstr(*raw, "_id");
                }
                if (video_id_or_url) entries.as_array().push_back(url_result(*video_id_or_url, "Youtube"));
            }
        }
    }
    if (entries.as_array().empty()) throw ExtractorError("This article does not have a video.", true);
    std::optional<std::string> playlist_title;
    if (const Value* headlines = jget(fusion, "headlines")) playlist_title = jstr(*headlines, "basic");
    if (!playlist_title) playlist_title = og_title(ctx, *webpage);
    return playlist_result(entries, display_id, playlist_title);
IE_END

// ---- samplefocus.py ----
IE_CLASS(SampleFocusIE, "SampleFocus",
         R"RE(https?://(?:www\.)?samplefocus\.com/samples/(?P<id>[^/?&#]+))RE")
    std::string display_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::string sample_id = rx_group_opt(
        ctx, {R"RE(<input[^>]+id=(["'])sample_id\1[^>]+value=(?:["'])(?P<id>\d+))RE"},
        *webpage, "sample id", "id").value_or("");
    if (sample_id.empty()) throw RegexNotFoundError("Unable to extract sample id");
    std::optional<std::string> title = og_search_title(*webpage, nonfatal_opts(ctx));
    if (!title) {
        title = html_rx_opt(ctx, {R"RE(<h1>(.+?)</h1>)RE"}, *webpage, "title");
    }
    std::optional<std::string> mp3_url = rx_group_opt(
        ctx, {R"RE(<input[^>]+id=(["'])sample_mp3\1[^>]+value=(["'])(?P<url>[^"']+))RE"},
        *webpage, "mp3", "url");
    if (!mp3_url) {
        auto meta = rx_fatal(ctx, {R"RE(<meta[^>]+itemprop=(["'])contentUrl\1[^>]*>)RE"},
                             *webpage, "mp3 url");
        mp3_url = jstr(extract_attributes(meta), "content");
    }
    std::optional<std::string> thumbnail = og_search_thumbnail(*webpage, nonfatal_opts(ctx));
    if (!thumbnail) {
        // html_rx_opt would return the first (quote) group; use the named one.
        thumbnail = rx_group_opt(
            ctx, {R"RE(<img[^>]+class=(?:["'])waveform responsive-img[^>]+src=(["'])(?P<url>[^"']+))RE"},
            *webpage, "thumbnail", "url");
    }
    Value comments = Value::array({});
    for (const auto& row : findall_regex(
             R"RE((?s)<p[^>]+class="comment-author"><a[^>]+href="/users/([^"]+)">([^"]+)</a>.+?<p[^>]+class="comment-body">([^>]+)</p>)RE",
             *webpage)) {
        if (row.size() < 4) continue;
        comments.as_array().push_back(Value::object({
            {"author", Value(row[2])},
            {"author_id", Value(row[1])},
            {"text", Value(row[3])},
        }));
    }
    std::optional<std::string> uploader_id, uploader;
    {
        auto m = findall_regex(R"RE(>By <a[^>]+href="/users/([^"]+)"[^>]*>([^<]+))RE", *webpage);
        if (!m.empty() && m[0].size() >= 3) {
            uploader_id = m[0][1];
            uploader = m[0][2];
        }
    }
    Value categories = Value::array({});
    if (auto breadcrumb = get_element_by_attribute("typeof", "BreadcrumbList", *webpage)) {
        for (const auto& row : findall_regex(
                 R"RE(<span[^>]+property=(["'])name\1[^>]*>([^<]+))RE", *breadcrumb)) {
            if (row.size() >= 3) categories.as_array().push_back(Value(row[2]));
        }
    }
    auto extract_count = [&](const std::string& klass) -> std::optional<long long> {
        auto s = html_rx_opt(ctx, {"<span[^>]+class=(?:[\"\\'])?" + klass + "-count[^>]*>(\\d+)"},
                             *webpage, klass);
        if (!s) return std::nullopt;
        return int_or_none(Value(*s));
    };
    Value info = Value::object({});
    info.set("id", Value(sample_id));
    info.set("title", str_or_null(title));
    Value fmt = Value::object({
        {"url", str_or_null(mp3_url)},
        {"ext", Value("mp3")},
        {"vcodec", Value("none")},
        {"acodec", Value("mp3")},
        {"http_headers", Value::object({{"Referer", Value(url)}})},
    });
    info.set("formats", Value::array({fmt}));
    info.set("display_id", Value(display_id));
    info.set("thumbnail", str_or_null(thumbnail));
    info.set("uploader", str_or_null(uploader));
    info.set("license", str_or_null(rx_group_opt(
        ctx, {R"RE(<a[^>]+href=(["'])/license\1[^>]*>(?P<license>[^<]+)<)RE"},
        *webpage, "license", "license")));
    info.set("uploader_id", str_or_null(uploader_id));
    info.set("like_count", ll_or_null(extract_count("sample-" + sample_id + "-favorites")));
    info.set("comment_count", ll_or_null(extract_count("comments")));
    info.set("comments", comments);
    info.set("categories", categories);
    return info;
IE_END

// ---- radiokapital.py ----
Value rk_parse_episode(const Value& data) {
    std::string published = jstr(data, "published").value_or("");
    // Python: '{}{}{}'.format(published[6:11], published[3:6], published[:3])
    // — plain slicing, no length check (out-of-range slices are empty).
    auto slice = [](const std::string& s, size_t a, size_t n) {
        return a >= s.size() ? std::string() : s.substr(a, n);
    };
    std::string release = slice(published, 6, 5) + slice(published, 3, 3) + slice(published, 0, 3);
    Value tags = Value::array({});
    if (const Value* t = jget(data, "tags")) {
        if (t->is_array()) {
            for (const auto& tag : t->as_array()) {
                if (auto n = jstr(tag, "name")) tags.as_array().push_back(Value(*n));
            }
        }
    }
    std::optional<std::string> series;
    if (const Value* show = jget(data, "show")) series = jstr(*show, "title");
    Value extra = Value::object({});
    if (auto t = jstr(data, "title")) {
        extra.set("title", Value(unescape_html(*t)));
    }
    if (auto c = jstr(data, "content")) {
        auto clean = clean_html(*c);
        extra.set("description", Value(clean ? *clean : *c));
    }
    extra.set("tags", tags);
    extra.set("release_date", Value(release));
    extra.set("series", str_or_null(series));
    return url_result(jstr(data, "mixcloud_url").value_or(""), "Mixcloud",
                      std::nullopt, std::nullopt, true, extra);
}

Value rk_call_api(ExtractContext& ctx, const std::string& resource,
                  const std::string& video_id,
                  const std::map<std::string, std::string>& qs = {}) {
    auto r = ctx.json("https://www.radiokapital.pl/wp-json/kapital/v1/" + resource,
                      video_id, true, std::nullopt, qs);
    if (!r) throw ExtractorError("Unable to download API JSON");
    return *r;
}

IE_CLASS(RadioKapitalIE, "RadioKapital",
         R"RE(https?://(?:www\.)?radiokapital\.pl/shows/[a-z\d-]+/(?P<id>[a-z\d-]+))RE")
    std::string video_id = match_id(url).value_or("");
    Value episode = rk_call_api(ctx, "episodes/" + video_id, video_id);
    return rk_parse_episode(episode);
IE_END

IE_CLASS(RadioKapitalShowIE, "RadioKapitalShow",
         R"RE(https?://(?:www\.)?radiokapital\.pl/shows/(?P<id>[a-z\d-]+)/?(?:$|[?#]))RE")
    std::string series_id = match_id(url).value_or("");
    Value show = rk_call_api(ctx, "shows/" + series_id, series_id);
    Value entries = Value::array({});
    for (long long page_no = 1;; ++page_no) {
        Value list = rk_call_api(ctx, "episodes", series_id,
                                 {{"show", series_id}, {"page", std::to_string(page_no)}});
        const Value* items = jget(list, "items");
        if (items && items->is_array()) {
            for (const auto& ep : items->as_array()) entries.as_array().push_back(rk_parse_episode(ep));
        }
        const Value* next = jget(list, "next");
        if (!next || next->is_null()) break;
    }
    std::optional<std::string> description;
    if (auto c = jstr(show, "content")) {
        auto clean = clean_html(*c);
        description = clean ? clean : c;
    }
    return playlist_result(entries, jstr_or_num(show, "id"), jstr(show, "title"), description);
IE_END

// ---- hse.py ----
Value hse_extract_redux_data(ExtractContext& ctx, const std::string& url,
                             const std::string& video_id) {
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    std::string redux = rx_fatal(
        ctx, {R"RE(window\.__REDUX_DATA__\s*=\s*({.*});?)RE"}, *webpage, "redux data");
    std::string flat;
    for (char c : redux) {
        if (c != '\n') flat += c;
    }
    auto data = parse_json_ie(flat, video_id);
    if (!data) throw ExtractorError("Unable to parse redux data");
    return *data;
}

std::pair<Value, Value> hse_formats_and_subtitles(ExtractContext& ctx, const Value& sources,
                                                  const std::string& video_id) {
    if (sources.is_null()) throw ExtractorError("No video found", true);
    Value formats = Value::array({});
    Value subtitles = Value::object({});
    if (sources.is_array()) {
        for (const auto& src : sources.as_array()) {
            if (!src.is_object()) continue;
            if (jstr(src, "mimetype").value_or("") != "application/x-mpegURL") continue;
            auto src_url = jstr(src, "url");
            if (!src_url) continue;
            M3u8Opts o;
            o.ext = "mp4";
            auto [fmts, subs] = ctx.m3u8_formats_and_subtitles(*src_url, video_id, o);
            for (auto& f : fmts) formats.as_array().push_back(f);
            subtitles = merge_subtitles({subtitles, subs});
        }
    }
    return {formats, subtitles};
}

IE_CLASS(HSEShowIE, "HSEShow",
         R"RE(https?://(?:www\.)?hse\.de/dpl/c/tv-shows/(?P<id>[0-9]+))RE")
    std::string video_id = match_id(url).value_or("");
    Value json_data = hse_extract_redux_data(ctx, url, video_id);
    const Value* sources = nullptr;
    if (const Value* tsp = jget(json_data, "tvShowPage")) {
        if (const Value* tsv = jget(*tsp, "tvShowVideo")) sources = jget(*tsv, "sources");
    }
    auto [formats, subtitles] = hse_formats_and_subtitles(
        ctx, sources ? *sources : Value(), video_id);
    Value show = Value::object({});
    if (const Value* tsp = jget(json_data, "tvShowPage")) {
        if (const Value* ts = jget(*tsp, "tvShow")) show = *ts;
    }
    Value info = Value::object({});
    info.set("id", Value(video_id));
    info.set("title", Value(jstr(show, "title").value_or(video_id)));
    info.set("formats", formats);
    std::optional<long long> ts;
    {
        std::string when = jstr(show, "date").value_or("") + " " +
                           jstr(show, "hour").value_or("") + ":00";
        ts = unified_timestamp(when);
    }
    info.set("timestamp", ll_or_null(ts));
    std::optional<std::string> thumbnail;
    // Python traverses ('tvShowVideo', 'poster') at the TOP level of the
    // redux data, not under tvShowPage — so this is null for the fixture
    // (the poster lives under tvShowPage.tvShowVideo).
    if (const Value* tsv = jget(json_data, "tvShowVideo")) thumbnail = jstr(*tsv, "poster");
    info.set("thumbnail", str_or_null(thumbnail));
    info.set("channel", str_or_null(rx_group_opt(
        ctx, {R"RE(tvShow \| ([A-Z0-9]+)_)RE"}, jstr(show, "actionFieldText").value_or(""),
        video_id, "1")));
    info.set("uploader", str_or_null(jstr(show, "presenter")));
    info.set("subtitles", subtitles);
    return info;
IE_END

IE_CLASS(HSEProductIE, "HSEProduct",
         R"RE(https?://(?:www\.)?hse\.de/dpl/p/product/(?P<id>[0-9]+))RE")
    std::string video_id = match_id(url).value_or("");
    Value json_data = hse_extract_redux_data(ctx, url, video_id);
    Value video = Value::object({});
    if (const Value* pc = jget(json_data, "productContent")) {
        if (const Value* pc2 = jget(*pc, "productContent")) {
            if (const Value* videos = jget(*pc2, "videos")) {
                if (videos->is_array() && !videos->as_array().empty()) video = videos->as_array()[0];
            }
        }
    }
    const Value* sources = jget(video, "sources");
    auto [formats, subtitles] = hse_formats_and_subtitles(
        ctx, sources ? *sources : Value(), video_id);
    std::optional<std::string> title;
    if (const Value* pd = jget(json_data, "productDetail")) {
        if (const Value* p = jget(*pd, "product")) {
            if (const Value* name = jget(*p, "name")) title = jstr(*name, "short");
        }
    }
    std::optional<std::string> uploader;
    if (const Value* pd = jget(json_data, "productDetail")) {
        if (const Value* p = jget(*pd, "product")) {
            if (const Value* brand = jget(*p, "brand")) uploader = jstr(*brand, "brandName");
        }
    }
    Value info = Value::object({});
    info.set("id", Value(video_id));
    info.set("title", Value(title.value_or(video_id)));
    info.set("formats", formats);
    info.set("subtitles", subtitles);
    info.set("thumbnail", str_or_null(jstr(video, "poster")));
    info.set("uploader", str_or_null(uploader));
    return info;
IE_END

// ---- iheart.py ----
Value ih_call_api(ExtractContext& ctx, const std::string& path, const std::string& video_id,
                  bool fatal = true,
                  const std::map<std::string, std::string>& query = {}) {
    auto r = ctx.json("https://api.iheart.com/api/v3/podcast/" + path, video_id, fatal,
                      std::nullopt, query);
    if (!r && fatal) throw ExtractorError("Unable to download API JSON");
    return r ? *r : Value();
}

Value ih_extract_episode(const Value& episode) {
    Value info = Value::object({});
    info.set("thumbnail", str_or_null(jstr(episode, "imageUrl")));
    if (auto d = jstr(episode, "description")) {
        auto clean = clean_html(*d);
        info.set("description", Value(clean ? *clean : *d));
    } else {
        info.set("description", Value());
    }
    info.set("timestamp", ll_or_null(int_or_none(jval_or_null(jget(episode, "startDate")), 1000)));
    info.set("duration", ll_or_null(jint_opt(jget(episode, "duration"))));
    return info;
}

IE_CLASS(IHeartRadioIE, "IHeartRadio",
         R"RE((?:https?://(?:www\.)?iheart\.com/podcast/[^/]+/episode/(?P<display_id>[^/?&#]+)-|iheartradio:)(?P<id>\d+))RE")
    std::string episode_id = match_id(url).value_or("");
    Value data = ih_call_api(ctx, "episodes/" + episode_id, episode_id);
    const Value* episode = jget(data, "episode");
    if (!episode) throw ExtractorError("Unable to extract episode data");
    Value info = ih_extract_episode(*episode);
    info.set("id", Value(episode_id));
    info.set("title", str_or_null(jstr(*episode, "title")));
    info.set("url", Value(clean_podcast_url(jstr(*episode, "mediaUrl").value_or(""))));
    return info;
IE_END

IE_CLASS(IHeartRadioPodcastIE, "IHeartRadioPodcast",
         R"RE(https?://(?:www\.)?iheart(?:podcastnetwork)?\.com/podcast/[^/?&#]+-(?P<id>\d+)/?(?:[?#&]|$))RE")
    std::string podcast_id = match_id(url).value_or("");
    std::string path = "podcasts/" + podcast_id;
    Value eps = ih_call_api(ctx, path + "/episodes", podcast_id, true,
                            {{"limit", "1000000000"}});
    Value entries = Value::array({});
    const Value* data = jget(eps, "data");
    if (data && data->is_array()) {
        for (const auto& episode : data->as_array()) {
            if (!episode.is_object()) continue;
            auto episode_id = jstr_or_num(episode, "id");
            if (!episode_id) continue;
            Value info = ih_extract_episode(episode);
            info.set("_type", Value("url"));
            info.set("id", Value(*episode_id));
            info.set("title", str_or_null(jstr(episode, "title")));
            info.set("url", Value("iheartradio:" + *episode_id));
            info.set("ie_key", Value("IHeartRadio"));
            entries.as_array().push_back(info);
        }
    }
    Value podcast = ih_call_api(ctx, path, podcast_id, false);
    return playlist_result(entries, podcast_id, jstr(podcast, "title"),
                           jstr(podcast, "description"));
IE_END

// ---- audiodraft.py ----
Value ad_extract_from_id(ExtractContext& ctx, const std::string& player_entry_id) {
    std::map<std::string, std::string> headers = {
        {"Content-type", "application/x-www-form-urlencoded; charset=UTF-8"},
        {"X-Requested-With", "XMLHttpRequest"},
    };
    auto data_json = download_json(
        ctx.fetch, "https://www.audiodraft.com/scripts/general/player/getPlayerInfoNew.php",
        player_entry_id, std::nullopt, true, "id=" + player_entry_id, headers);
    if (!data_json || !data_json->is_object()) throw ExtractorError("Unable to download player JSON");
    Value info = Value::object({});
    info.set("id", Value(jstr_or_num(*data_json, "entry_id").value_or("")));
    info.set("title", str_or_null(jstr(*data_json, "entry_title")));
    info.set("url", str_or_null(jstr(*data_json, "path")));
    info.set("vcodec", Value("none"));
    info.set("ext", Value("mp3"));
    info.set("uploader", str_or_null(jstr(*data_json, "designer_name")));
    info.set("uploader_id", str_or_null(jstr(*data_json, "designer_id")));
    info.set("webpage_url", str_or_null(jstr(*data_json, "entry_url")));
    info.set("like_count", ll_or_null(jint_opt(jget(*data_json, "entry_likes"))));
    info.set("average_rating", ll_or_null(jint_opt(jget(*data_json, "entry_rating"))));
    return info;
}

IE_CLASS(AudiodraftCustomIE, "AudiodraftCustom",
         R"RE(https?://(?:[-\w]+)\.audiodraft\.com/entry/(?P<id>\d+))RE")
    std::string video_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    auto player_entry_id = rx_group_opt(
        ctx, {R"RE(playAudio\('(player_entry_\d+)'\);)RE"}, *webpage, video_id, "1");
    if (!player_entry_id) throw RegexNotFoundError("Unable to extract play entry id");
    return ad_extract_from_id(ctx, *player_entry_id);
IE_END

IE_CLASS(AudiodraftGenericIE, "AudiodraftGeneric",
         R"RE(https?://www\.audiodraft\.com/contests/[^/#]+#entries&eid=(?P<id>\d+))RE")
    std::string video_id = match_id(url).value_or("");
    return ad_extract_from_id(ctx, "player_entry_" + video_id);
IE_END

// ---- rinsefm.py ----
Value rinse_parse_entry(const Value& entry) {
    Value info = Value::object({});
    // Python traverse ('id', {str}): the type filter drops non-str ids.
    info.set("id", str_or_null(jstr(entry, "id")));
    info.set("title", str_or_null(jstr(entry, "title")));
    if (auto u = jstr(entry, "fileUrl")) {
        if (auto ok = url_or_none(*u)) info.set("url", Value(*ok));
    }
    info.set("release_timestamp", ll_or_null(
        jstr(entry, "episodeDate") ? parse_iso8601(*jstr(entry, "episodeDate")) : std::nullopt));
    std::optional<std::string> thumbnail;
    if (const Value* fi = jget(entry, "featuredImage")) {
        if (fi->is_array() && !fi->as_array().empty()) {
            if (auto fn = jstr(fi->as_array()[0], "filename")) {
                thumbnail = "https://rinse.imgix.net/media/" + *fn;
            }
        }
    }
    info.set("thumbnail", str_or_null(thumbnail));
    if (auto slug = jstr(entry, "slug")) {
        info.set("webpage_url", Value("https://rinse.fm/episodes/" + *slug));
    } else {
        info.set("webpage_url", Value());
    }
    info.set("vcodec", Value("none"));
    info.set("extractor_key", Value("RinseFM"));
    info.set("extractor", Value("RinseFM"));
    return info;
}

IE_CLASS(RinseFMIE, "RinseFM",
         R"RE(https?://(?:www\.)?rinse\.fm/episodes/(?P<id>[^/?#]+))RE")
    std::string display_id = match_id(url).value_or("");
    auto data = ctx.json("https://rinse.fm/api/query/v1/episodes/" + display_id, display_id);
    if (!data) throw ExtractorError("Unable to download episode data");
    const Value* entry = jget(*data, "entry");
    if (!entry) throw ExtractorError("Unable to extract episode data");
    return rinse_parse_entry(*entry);
IE_END

IE_CLASS(RinseFMArtistPlaylistIE, "RinseFMArtistPlaylist",
         R"RE(https?://(?:www\.)?rinse\.fm/shows/(?P<id>[^/?#]+))RE")
    std::string playlist_id = match_id(url).value_or("");
    auto api_data = ctx.json("https://rinse.fm/api/query/v1/shows/" + playlist_id, playlist_id);
    if (!api_data) throw ExtractorError("Unable to download show data");
    Value entries = Value::array({});
    const Value* episodes = jget(*api_data, "episodes");
    if (episodes && episodes->is_array()) {
        for (const auto& episode : episodes->as_array()) {
            if (!episode.is_object()) continue;
            auto file_url = jstr(episode, "fileUrl");
            if (!file_url) continue;
            auto ext = determine_ext(*file_url);
            if (!ext) continue;
            const auto& audio = media_common_audio();
            if (std::find(audio.begin(), audio.end(), *ext) == audio.end()) continue;
            entries.as_array().push_back(rinse_parse_entry(episode));
        }
    }
    std::optional<std::string> title, description;
    if (const Value* e = jget(*api_data, "entry")) {
        title = jstr(*e, "title");
        description = jstr(*e, "description");
    }
    return playlist_result(entries, playlist_id, title, description);
IE_END

// ---- gronkh.py ----
IE_CLASS(GronkhIE, "Gronkh",
         R"RE(https?://(?:www\.)?gronkh\.tv/(?:watch/)?streams?/(?P<id>\d+))RE")
    std::string video_id = match_id(url).value_or("");
    auto data_json = ctx.json("https://api.gronkh.tv/v1/video/info?episode=" + video_id, video_id);
    if (!data_json) throw ExtractorError("Unable to download video info");
    auto playlist = ctx.json("https://api.gronkh.tv/v1/video/playlist?episode=" + video_id, video_id);
    if (!playlist) throw ExtractorError("Unable to download playlist");
    std::string m3u8_url = jstr(*playlist, "playlist_url").value_or("");
    auto [formats, subtitles] = ctx.m3u8_formats_and_subtitles(m3u8_url, video_id);
    Value fmts = Value::array({});
    for (auto& f : formats) fmts.as_array().push_back(f);
    if (auto vtt = jstr(*data_json, "vtt_url")) {
        Value* arr = subtitles.find("en");
        if (!arr) {
            subtitles.set("en", Value::array({}));
            arr = subtitles.find("en");
        }
        arr->as_array().push_back(Value::object({
            {"url", Value(*vtt)}, {"ext", Value("vtt")},
        }));
    }
    Value chapters = Value::array({});
    if (const Value* chs = jget(*data_json, "chapters")) {
        if (chs->is_array()) {
            for (const auto& ch : chs->as_array()) {
                if (!ch.is_object()) continue;
                auto off = fnum_opt(jget(ch, "offset"));
                if (!off) continue;
                chapters.as_array().push_back(Value::object({
                    {"title", str_or_null(jstr(ch, "title"))},
                    {"start_time", Value(*off)},
                }));
            }
        }
    }
    Value info = Value::object({});
    info.set("id", Value(video_id));
    info.set("title", str_or_null(jstr(*data_json, "title")));
    info.set("view_count", ll_or_null(jint_opt(jget(*data_json, "views"))));
    info.set("thumbnail", str_or_null(jstr(*data_json, "preview_url")));
    info.set("upload_date", str_or_null(
        jstr(*data_json, "created_at") ? unified_strdate(*jstr(*data_json, "created_at")) : std::nullopt));
    info.set("formats", fmts);
    info.set("subtitles", subtitles);
    info.set("duration", num_or_null(fnum_opt(jget(*data_json, "source_length"))));
    if (!chapters.as_array().empty()) info.set("chapters", chapters);
    else info.set("chapters", Value());
    return info;
IE_END

IE_CLASS(GronkhFeedIE, "GronkhFeed",
         R"RE(https?://(?:www\.)?gronkh\.tv(?:/feed)?/?(?:#|$))RE")
    Value entries = Value::array({});
    for (const char* type_ : {"recent", "views"}) {
        auto info = ctx.json(std::string("https://api.gronkh.tv/v1/video/discovery/") + type_, "feed");
        if (!info) continue;
        const Value* discovery = jget(*info, "discovery");
        if (!discovery || !discovery->is_array()) continue;
        for (const auto& item : discovery->as_array()) {
            if (!item.is_object()) continue;
            auto episode = jstr_or_num(item, "episode");
            if (!episode) continue;
            entries.as_array().push_back(url_result(
                "https://gronkh.tv/watch/stream/" + *episode, "Gronkh",
                jstr(item, "title")));
        }
    }
    return playlist_result(entries, "feed");
IE_END

IE_CLASS(GronkhVodsIE, "GronkhVods",
         R"RE(https?://(?:www\.)?gronkh\.tv/vods/streams/?(?:#|$))RE")
    // Python uses OnDemandPagedList (lazy); the C++ port fetches eagerly
    // until an empty page, like group 14's Vice port.
    Value entries = Value::array({});
    for (long long page = 0;; ++page) {
        auto data = ctx.json("https://api.gronkh.tv/v1/search", "vods", true, std::nullopt,
                             {{"offset", std::to_string(25 * page)},
                              {"first", "25"}});
        if (!data) break;
        const Value* videos = nullptr;
        if (const Value* results = jget(*data, "results")) videos = jget(*results, "videos");
        if (!videos || !videos->is_array() || videos->as_array().empty()) break;
        for (const auto& item : videos->as_array()) {
            if (!item.is_object()) continue;
            auto episode = jstr_or_num(item, "episode");
            if (!episode) continue;
            entries.as_array().push_back(url_result(
                "https://gronkh.tv/watch/stream/" + *episode, "Gronkh",
                episode, jstr(item, "title")));
        }
    }
    return playlist_result(entries, "vods");
IE_END

// ---- markiza.py ----
class MarkizaIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Markiza"; }
    std::string valid_url() const override {
        return R"RE(https?://(?:www\.)?videoarchiv\.markiza\.sk/(?:video/(?:[^/]+/)*|embed/)(?P<id>\d+)(?:[_/]|$))RE";
    }
    bool working() const override { return false; }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
    std::string video_id = match_id(url).value_or("");
    auto data = ctx.json("http://videoarchiv.markiza.sk/json/video_jwplayer7.json",
                         video_id, true, std::nullopt, {{"id", video_id}});
    if (!data) throw ExtractorError("Unable to download video JSON");
    Value info = parse_jwplayer_data(*data, std::nullopt, true, "hls", "dash",
                                     std::nullopt, ctx.manifests, ctx.warn);
    if (jstr(info, "_type").value_or("") == "playlist") {
        std::optional<std::string> name;
        if (const Value* details = jget(*data, "details")) name = jstr(*details, "name");
        info.set("id", Value(video_id));
        info.set("title", str_or_null(name));
    } else {
        std::optional<std::string> dur;
        if (const Value* details = jget(*data, "details")) dur = jstr(*details, "duration");
        if (dur) info.set("duration", num_or_null(parse_duration(*dur)));
    }
    return info;
    }
};

class MarkizaPageIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "MarkizaPage"; }
    std::string valid_url() const override {
        return R"RE(https?://(?:www\.)?(?:(?:[^/]+\.)?markiza|tvnoviny)\.sk/(?:[^/]+/)*(?P<id>\d+)_)RE";
    }
    bool working() const override { return false; }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
    std::string playlist_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, playlist_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value entries = Value::array({});
    std::set<std::string> seen;
    for (const auto& row : findall_regex(
             R"RE((?:initPlayer_|data-entity=["']|id=["']player_)(\d+))RE", *webpage)) {
        if (row.size() < 2 || row[1].empty()) continue;
        if (!seen.insert(row[1]).second) continue;
        entries.as_array().push_back(url_result(
            "http://videoarchiv.markiza.sk/video/" + row[1]));
    }
    return playlist_result(entries, playlist_id);
    }
};

// ---- nate.py ----
IE_CLASS(NateIE, "Nate",
         R"RE(https?://tv\.nate\.com/clip/(?P<id>[0-9]+))RE")
    std::string video_id = match_id(url).value_or("");
    auto video_data = ctx.json("https://tv.nate.com/api/v1/clip/" + video_id, video_id);
    if (!video_data) throw ExtractorError("Unable to download clip JSON");
    static const std::map<std::string, long long> kQuality = {
        {"36", 2160}, {"35", 1080}, {"34", 720},
        {"33", 480}, {"32", 360}, {"31", 270},
    };
    Value formats = Value::array({});
    const Value* smc = jget(*video_data, "smcUriList");
    if (smc && smc->is_array()) {
        for (const auto& f_url_v : smc->as_array()) {
            if (!f_url_v.is_string()) continue;
            std::string f_url = f_url_v.as_string();
            if (f_url.size() < 2) continue;
            std::string code = f_url.substr(f_url.size() - 2);
            Value f = Value::object({
                {"format_id", Value(code)},
                {"url", Value(f_url)},
            });
            auto q = kQuality.find(code);
            if (q != kQuality.end()) f.set("height", Value(static_cast<double>(q->second)));
            if (auto n = int_or_none(Value(code))) f.set("quality", Value(static_cast<double>(*n)));
            formats.as_array().push_back(f);
        }
    }
    std::optional<std::string> upload_date;
    {
        std::optional<std::string> broad = jstr(*video_data, "broadDate");
        std::optional<std::string> reg = jstr(*video_data, "regDate");
        std::string d = broad.value_or(reg.value_or(""));
        if (!d.empty()) upload_date = unified_strdate(d);
    }
    Value info = Value::object({});
    info.set("id", Value(video_id));
    info.set("title", str_or_null(jstr(*video_data, "clipTitle")));
    info.set("description", str_or_null(jstr(*video_data, "synopsis")));
    info.set("thumbnail", str_or_null(jstr(*video_data, "contentImg")));
    info.set("upload_date", str_or_null(upload_date));
    info.set("age_limit", ll_or_null(jint_opt(jget(*video_data, "targetAge"))));
    info.set("duration", ll_or_null(jint_opt(jget(*video_data, "playTime"))));
    info.set("formats", formats);
    info.set("uploader", str_or_null(jstr(*video_data, "programTitle")));
    info.set("channel", str_or_null(jstr(*video_data, "programTitle")));
    info.set("channel_id", str_or_null(jstr_or_num(*video_data, "programSeq")));
    info.set("uploader_id", str_or_null(jstr_or_num(*video_data, "programSeq")));
    Value tags = Value::array({});
    if (auto ht = jstr(*video_data, "hashTag")) {
        for (const auto& t : split_char(*ht, ',')) tags.as_array().push_back(Value(t));
    }
    info.set("tags", tags);
    return info;
IE_END

IE_CLASS(NateProgramIE, "NateProgram",
         R"RE(https?://tv\.nate\.com/program/clips/(?P<id>[0-9]+))RE")
    std::string playlist_id = match_id(url).value_or("");
    Value entries = Value::array({});
    for (long long page_num = 1;; ++page_num) {
        auto program_data = ctx.json(
            "https://tv.nate.com/api/v1/program/" + playlist_id + "/clip/ranking?size=20&page=" +
                std::to_string(page_num),
            playlist_id);
        if (!program_data) break;
        const Value* content = jget(*program_data, "content");
        if (content && content->is_array()) {
            for (const auto& clip : content->as_array()) {
                if (!clip.is_object()) continue;
                auto clip_id = jstr_or_num(clip, "clipSeq");
                if (!clip_id) continue;
                entries.as_array().push_back(url_result(
                    "https://tv.nate.com/clip/" + *clip_id, "Nate", playlist_id));
            }
        }
        const Value* last = jget(*program_data, "last");
        if (last && last->is_bool() && last->as_bool()) break;
    }
    return playlist_result(entries, playlist_id);
IE_END

// ---- palcomp3.py ----
Value palco_call_api(ExtractContext& ctx, const std::string& artist_slug,
                     const std::string& artist_fields) {
    std::string query = "{\n  artist(slug: \"" + artist_slug + "\") {\n    " +
                        artist_fields + "\n  }\n}";
    auto data = ctx.json("https://www.palcomp3.com.br/graphql/", artist_slug, true,
                         std::nullopt, {{"query", query}});
    if (!data) throw ExtractorError("Unable to download GraphQL JSON");
    const Value* d = jget(*data, "data");
    if (!d) throw ExtractorError("Unable to extract GraphQL data");
    return *d;
}

Value palco_parse_music(const Value& music) {
    std::string music_id = jstr_or_num(music, "musicID").value_or("");
    std::string title = jstr(music, "title").value_or("");
    Value formats = Value::array({});
    if (auto hls = jstr(music, "hls")) {
        formats.as_array().push_back(Value::object({
            {"url", Value(*hls)},
            {"protocol", Value("m3u8_native")},
            {"ext", Value("mp4")},
        }));
    }
    if (auto mp3 = jstr(music, "mp3File")) {
        formats.as_array().push_back(Value::object({{"url", Value(*mp3)}}));
    }
    Value info = Value::object({});
    info.set("id", Value(music_id));
    info.set("title", Value(title));
    info.set("formats", formats);
    info.set("duration", ll_or_null(jint_opt(jget(music, "duration"))));
    info.set("view_count", ll_or_null(jint_opt(jget(music, "plays"))));
    return info;
}

IE_CLASS(PalcoMP3IE, "PalcoMP3",
         R"RE(https?://(?:www\.)?palcomp3\.com(?:\.br)?/(?P<artist>[^/]+)/(?P<id>[^/?&#]+))RE")
    auto m = match_valid_url(url);
    std::string artist_slug = m.first["artist"];
    std::string music_slug = m.first["id"];
    static const char* kMusicFields = "duration\n      hls\n      mp3File\n      musicID\n      plays\n      title";
    std::string artist_fields = "music(slug: \"" + music_slug + "\") {\n      " +
                                std::string(kMusicFields) + "\n    }";
    Value data = palco_call_api(ctx, artist_slug, artist_fields);
    const Value* artist = jget(data, "artist");
    if (!artist) throw ExtractorError("Unable to extract artist data");
    const Value* music = jget(*artist, "music");
    if (!music) throw ExtractorError("Unable to extract music data");
    return palco_parse_music(*music);
IE_END

IE_CLASS(PalcoMP3ArtistIE, "PalcoMP3Artist",
         R"RE(https?://(?:www\.)?palcomp3\.com(?:\.br)?/(?P<id>[^/?&#]+))RE")
    std::string artist_slug = match_id(url).value_or("");
    static const char* kArtistFields =
        "artistID\n    musics {\n      nodes {\n        duration\n      hls\n      mp3File\n      musicID\n      plays\n      title\n      }\n    }\n    name";
    Value data = palco_call_api(ctx, artist_slug, kArtistFields);
    const Value* artist = jget(data, "artist");
    if (!artist) throw ExtractorError("Unable to extract artist data");
    Value entries = Value::array({});
    const Value* musics = jget(*artist, "musics");
    if (musics) {
        const Value* nodes = jget(*musics, "nodes");
        if (nodes && nodes->is_array()) {
            for (const auto& music : nodes->as_array()) {
                if (music.is_object()) entries.as_array().push_back(palco_parse_music(music));
            }
        }
    }
    return playlist_result(entries, jstr_or_num(*artist, "artistID"), jstr(*artist, "name"));
IE_END

IE_CLASS(PalcoMP3VideoIE, "PalcoMP3Video",
         R"RE(https?://(?:www\.)?palcomp3\.com(?:\.br)?/(?P<artist>[^/]+)/(?P<id>[^/?&#]+)/?#clipe)RE")
    auto m = match_valid_url(url);
    std::string artist_slug = m.first["artist"];
    std::string music_slug = m.first["id"];
    std::string artist_fields = "music(slug: \"" + music_slug + "\") {\n      youtubeID\n    }";
    Value data = palco_call_api(ctx, artist_slug, artist_fields);
    const Value* artist = jget(data, "artist");
    if (!artist) throw ExtractorError("Unable to extract artist data");
    const Value* music = jget(*artist, "music");
    if (!music) throw ExtractorError("Unable to extract music data");
    std::string youtube_id = jstr(*music, "youtubeID").value_or("");
    return url_result(youtube_id, "Youtube", youtube_id);
IE_END

// ---- parti.py ----
Value parti_call_api(ExtractContext& ctx, const std::string& path,
                     const std::string& video_id) {
    std::map<std::string, std::string> headers = {
        {"Origin", "https://parti.com"},
        {"Referer", "https://parti.com/"},
    };
    auto r = ctx.json("https://prod-api.parti.com/parti_v2/profile/" + path, video_id,
                      true, std::nullopt, {}, headers);
    if (!r) throw ExtractorError("Unable to download API JSON");
    return *r;
}

IE_CLASS(PartiVideoIE, "PartiVideo",
         R"RE(https?://(?:www\.)?parti\.com/video/(?P<id>\d+))RE")
    std::string video_id = match_id(url).value_or("");
    Value data = parti_call_api(ctx, "get_livestream_channel_info/recent/" + video_id, video_id);
    std::string rec = jstr(data, "livestream_recording").value_or("");
    auto joined = urljoin("https://media.parti.com/", rec);
    auto formats = ctx.m3u8_formats(joined.value_or(""), video_id);
    Value fmts = Value::array({});
    for (auto& f : formats) fmts.as_array().push_back(f);
    Value info = Value::object({});
    info.set("id", Value(video_id));
    info.set("formats", fmts);
    if (auto t = jstr(data, "event_title")) info.set("title", Value(*t));
    if (auto c = jstr(data, "user_name")) info.set("channel", Value(*c));
    if (auto th = jstr(data, "event_file")) {
        if (auto ok = url_or_none(*th)) info.set("thumbnail", Value(*ok));
    }
    Value cats = Value::array({});
    if (auto c = jstr(data, "category_name")) cats.as_array().push_back(Value(*c));
    info.set("categories", cats);
    info.set("timestamp", ll_or_null(jint_opt(jget(data, "event_start_ts"))));
    return info;
IE_END

IE_CLASS(PartiLivestreamIE, "PartiLivestream",
         // Deviation: Python's (?!video/) negative lookahead is dropped
         // (PyRegex has no lookahead); PartiVideoIE is registered first
         // and claims /video/ URLs instead.
         R"RE(https?://(?:www\.)?parti\.com/(?P<id>[\w/-]+))RE")
    std::string creator_slug = match_id(url).value_or("");
    std::string encoded = creator_slug;
    {
        std::string out;
        for (size_t i = 0; i < encoded.size(); ++i) {
            if (encoded[i] == '/') out += "%23";
            else out += encoded[i];
        }
        encoded = out;
    }
    Value user = parti_call_api(ctx, "user_id_from_name/" + encoded, creator_slug);
    std::string creator_id = jstr(user, "user_id").value_or("");
    Value data = parti_call_api(ctx, "get_livestream_channel_info/" + creator_id, creator_id);
    const Value* channel_info = jget(data, "channel_info");
    if (!channel_info) throw ExtractorError("Unable to extract channel info");
    bool is_live = false;
    if (const Value* channel = jget(*channel_info, "channel")) {
        if (const Value* live = jget(*channel, "is_live")) {
            if (live->is_bool()) is_live = live->as_bool();
        }
    }
    if (!is_live) throw UserNotLive("Parti user is not live");
    const Value* channel = jget(*channel_info, "channel");
    std::string playback_url = channel ? jstr(*channel, "playback_url").value_or("") : "";
    M3u8Opts o;
    o.live = true;
    auto formats = ctx.m3u8_formats(playback_url, creator_slug, o);
    Value fmts = Value::array({});
    for (auto& f : formats) fmts.as_array().push_back(f);
    Value info = Value::object({});
    info.set("id", Value(creator_slug));
    info.set("formats", fmts);
    info.set("is_live", Value(true));
    if (const Value* ev = jget(*channel_info, "livestream_event_info")) {
        if (auto t = jstr(*ev, "event_name")) info.set("title", Value(*t));
        if (auto d = jstr(*ev, "event_description")) info.set("description", Value(*d));
        if (auto th = jstr(*ev, "livestream_preview_file")) {
            if (auto ok = url_or_none(*th)) info.set("thumbnail", Value(*ok));
        }
    }
    if (const Value* stream = jget(*channel_info, "stream")) {
        if (auto st = jstr(*stream, "start_time")) info.set("timestamp", ll_or_null(parse_iso8601(*st)));
        info.set("view_count", ll_or_null(jint_opt(jget(*stream, "viewer_count"))));
    }
    return info;
IE_END

// ---- wwe.py ----
Value wwe_extract_entry(ExtractContext& ctx, const Value& data, const std::string& url,
                        const std::optional<std::string>& video_id_in = std::nullopt) {
    std::string video_id = video_id_in.value_or(jstr_or_num(data, "nid").value_or(""));
    std::string title = jstr(data, "title").value_or("");
    M3u8Opts mo;
    mo.ext = "mp4";
    mo.m3u8_id = "hls";
    auto formats = ctx.m3u8_formats(jstr(data, "file").value_or(""), video_id, mo);
    Value fmts = Value::array({});
    for (auto& f : formats) fmts.as_array().push_back(f);
    Value subtitles = Value::object({});
    const Value* tracks = jget(data, "tracks");
    if (tracks && tracks->is_array()) {
        static const std::map<std::string, std::string> kLangs = {
            {"English", "en"}, {"Deutsch", "de"},
        };
        for (const Value& track : tracks->as_array()) {
            if (!track.is_object()) continue;
            if (jstr(track, "kind").value_or("") != "captions") continue;
            auto track_file = jstr(track, "file");
            if (!track_file || !url_or_none(*track_file)) continue;
            std::string label = jstr(track, "label").value_or("");
            auto it = kLangs.find(label);
            std::string lang = it != kLangs.end() ? it->second : (label.empty() ? "en" : label);
            Value* arr = subtitles.find(lang);
            if (!arr) {
                subtitles.set(lang, Value::array({}));
                arr = subtitles.find(lang);
            }
            arr->as_array().push_back(Value::object({{"url", Value(*track_file)}}));
        }
    }
    Value info = Value::object({});
    info.set("id", Value(video_id));
    info.set("title", Value(title));
    info.set("description", str_or_null(jstr(data, "description")));
    auto thumb = urljoin(url, jstr(data, "image").value_or(""));
    info.set("thumbnail", str_or_null(thumb));
    info.set("series", str_or_null(jstr(data, "show_name")));
    info.set("episode", str_or_null(jstr(data, "episode_name")));
    info.set("formats", fmts);
    info.set("subtitles", subtitles);
    return info;
}

IE_CLASS(WWEIE, "WWE",
         R"RE(https?://(?:[^/]+\.)?wwe\.com/(?:[^/]+/)*videos/(?P<id>[^/?#&]+))RE")
    std::string display_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    SearchOpts o;
    o.fatal = true;
    o.dotall = true;
    o.warn = ctx.warn;
    auto settings_s = ctx.search({R"RE((?s)Drupal\.settings\s*,\s*({.+?})\s*\)\s*;)RE"},
                                 *webpage, "drupal settings", o);
    if (!settings_s || !settings_s->is_string()) throw RegexNotFoundError("Unable to extract drupal settings");
    auto settings = parse_json_ie(settings_s->as_string(), display_id);
    if (!settings) throw ExtractorError("Unable to parse drupal settings");
    const Value* landing = jget(*settings, "WWEVideoLanding");
    if (!landing) throw ExtractorError("Unable to extract landing data");
    const Value* initial = jget(*landing, "initialVideo");
    if (!initial) throw ExtractorError("Unable to extract initial video");
    const Value* playlist = jget(*initial, "playlist");
    if (!playlist || !playlist->is_array() || playlist->as_array().empty())
        throw ExtractorError("Unable to extract playlist");
    std::optional<std::string> video_id = jstr_or_num(*landing, "initialVideoId");
    Value info = wwe_extract_entry(ctx, playlist->as_array()[0], url, video_id);
    info.set("display_id", Value(display_id));
    return info;
IE_END

IE_CLASS(WWEPlaylistIE, "WWEPlaylist",
         R"RE(https?://(?:[^/]+\.)?wwe\.com/(?:[^/]+/)*(?P<id>[^/?#&]+))RE")
    std::string display_id = match_id(url).value_or("");
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage");
    Value entries = Value::array({});
    for (const auto& row : findall_regex(
             R"RE(data-video\s*=\s*(["'])(?P<data>\{.+?\})\1)RE", *webpage)) {
        if (row.size() < 3) continue;
        auto video = parse_json_ie(unescape_html(row[2]), display_id, nullptr, false);
        if (!video) continue;
        const Value* playlist = jget(*video, "playlist");
        if (!playlist || !playlist->is_array() || playlist->as_array().empty()) continue;
        try {
            Value entry = wwe_extract_entry(ctx, playlist->as_array()[0], url);
            entry.set("extractor_key", Value("WWE"));
            entries.as_array().push_back(entry);
        } catch (...) {
            continue;
        }
    }
    return playlist_result(entries, display_id);
IE_END

}  // namespace

void register_group25_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out) {
    // Registration order matters where _VALID_URLs overlap (Python uses
    // classmethod suitable() overrides; C++ dispatch takes the first
    // suitable extractor): PalcoMP3Video before PalcoMP3 before
    // PalcoMP3Artist, Markiza before MarkizaPage, WWE before WWEPlaylist.
    out.push_back(std::make_shared<NexxIE>());
    out.push_back(std::make_shared<NexxEmbedIE>());
    out.push_back(std::make_shared<CellebriteIE>());
    out.push_back(std::make_shared<RideHomeIE>());
    out.push_back(std::make_shared<OneNewsNZIE>());
    out.push_back(std::make_shared<SampleFocusIE>());
    out.push_back(std::make_shared<RadioKapitalIE>());
    out.push_back(std::make_shared<RadioKapitalShowIE>());
    out.push_back(std::make_shared<HSEShowIE>());
    out.push_back(std::make_shared<HSEProductIE>());
    out.push_back(std::make_shared<IHeartRadioIE>());
    out.push_back(std::make_shared<IHeartRadioPodcastIE>());
    out.push_back(std::make_shared<AudiodraftCustomIE>());
    out.push_back(std::make_shared<AudiodraftGenericIE>());
    out.push_back(std::make_shared<RinseFMIE>());
    out.push_back(std::make_shared<RinseFMArtistPlaylistIE>());
    out.push_back(std::make_shared<GronkhIE>());
    out.push_back(std::make_shared<GronkhFeedIE>());
    out.push_back(std::make_shared<GronkhVodsIE>());
    out.push_back(std::make_shared<MarkizaIE>());
    out.push_back(std::make_shared<MarkizaPageIE>());
    out.push_back(std::make_shared<NateIE>());
    out.push_back(std::make_shared<NateProgramIE>());
    out.push_back(std::make_shared<PalcoMP3VideoIE>());
    out.push_back(std::make_shared<PalcoMP3IE>());
    out.push_back(std::make_shared<PalcoMP3ArtistIE>());
    out.push_back(std::make_shared<PartiVideoIE>());
    out.push_back(std::make_shared<PartiLivestreamIE>());
    out.push_back(std::make_shared<WWEIE>());
    out.push_back(std::make_shared<WWEPlaylistIE>());
}

}  // namespace ytdlp
