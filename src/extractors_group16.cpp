// Site extractors, group 16: xiaohongshu .. zype (small/simple,
// dependency-light). See extractor_base.hpp /
// extractors_group1.hpp for the conventions.
// Deferred from this range (heavy bases / auth / unported machinery):
//   XHamster (decipher_format_url + impersonate),
//   Youku (cookie + etag/cna header flow; the fetcher has no headers),
//   Zan (login CSRF flow + multiangle formats),
//   YandexMusic (8 classes, API + login),
//   ZDF (812 lines, token API),
//   ZingMp3 (11 classes),
//   Zattoo (54 classes, login + platform bases),
//   YahooSearchIE (SearchInfoExtractor subclass with its own
//     _real_extract; YahooJapanNewsIE covers the same code path).
// Deviations from Python are noted at each extractor.
#include "extractors_group16.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <openssl/evp.h>
#include <regex>
#include <set>
#include <sstream>
#include <string>

#include "cookies.hpp"
#include "extractor_common.hpp"
#include "extractor_manifests.hpp"
#include "extractor_net.hpp"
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
    auto v = rx_opt(ctx, pats, text, name);
    if (!v) throw RegexNotFoundError("Unable to extract " + name);
    return *v;
}
std::string html_rx_fatal(ExtractContext& ctx, const std::vector<std::string>& pats,
                          const std::string& text, const std::string& name) {
    auto v = html_rx_opt(ctx, pats, text, name);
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
std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}
std::string clean_or(const std::string& s) {
    auto c = clean_html(s);
    return c ? *c : s;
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
// RC4 (VideaIE.rc4 / Ximalaya _decrypt_url_params).
std::string rc4_str(const std::string& data, const std::string& key) {
    std::vector<int> s(256);
    for (int i = 0; i < 256; ++i) s[i] = i;
    int j = 0;
    for (int i = 0; i < 256; ++i) {
        j = (j + s[i] + static_cast<unsigned char>(key[i % key.size()])) % 256;
        std::swap(s[i], s[j]);
    }
    std::string out = data;
    int a = 0, b = 0;
    for (size_t n = 0; n < data.size(); ++n) {
        a = (a + 1) % 256;
        b = (b + s[a]) % 256;
        std::swap(s[a], s[b]);
        out[n] = static_cast<char>(static_cast<unsigned char>(data[n]) ^ s[(s[a] + s[b]) % 256]);
    }
    return out;
}
std::vector<std::string> split_char(const std::string& s, char c) {
    std::vector<std::string> out;
    std::string cur;
    for (char ch : s) {
        if (ch == c) {
            out.push_back(cur);
            cur.clear();
        } else {
            cur += ch;
        }
    }
    out.push_back(cur);
    return out;
}

std::string with_scheme(const std::string& url, const std::string& scheme) {
    size_t pos = url.find("://");
    if (pos == std::string::npos) return url;
    return scheme + "://" + url.substr(pos + 3);
}

// ---- JSON-LD (verbatim copy of the group6/10 port) ----

bool json_ld_is_type(const Value& e, const std::string& type) {
    if (!e.is_object()) return false;
    const Value* t = e.find("@type");
    if (!t) return false;
    if (t->is_string()) return t->as_string() == type;
    if (t->is_array()) {
        for (const auto& x : t->as_array()) {
            if (x.is_string() && x.as_string() == type) return true;
        }
    }
    return false;
}
void json_ld_add_thumb(Value& out, const Value& th) {
    if (th.is_string()) {
        out.as_array().push_back(Value::object({{"url", Value(th.as_string())}}));
    } else if (th.is_object()) {
        Value t = Value::object({{"url", jval_or_null(th.find("url"))},
                                 {"width", jval_or_null(th.find("width"))},
                                 {"height", jval_or_null(th.find("height"))}});
        out.as_array().push_back(t);
    }
}
Value json_ld_thumbnails(const Value& e) {
    Value out = Value::array({});
    // Python: thumbnailUrl / thumbnailURL / thumbnail_url (string or
    // list, plain URL or {url, width, height}).
    for (const char* k : {"thumbnailUrl", "thumbnailURL", "thumbnail_url"}) {
        const Value* thumb = e.find(k);
        if (!thumb) continue;
        if (thumb->is_array()) {
            for (const auto& th : thumb->as_array()) json_ld_add_thumb(out, th);
        } else {
            json_ld_add_thumb(out, *thumb);
        }
    }
    if (!out.as_array().empty()) return out;
    const Value* thumb = e.find("thumbnail");
    if (thumb) json_ld_add_thumb(out, *thumb);
    const Value* thumbs = e.find("thumbnails");
    if (thumbs && thumbs->is_array()) {
        for (const auto& th : thumbs->as_array()) json_ld_add_thumb(out, th);
    }
    return out;
}
Value json_ld_video_object(const Value& e) {
    Value info = Value::object({});
    auto add = [&info](const std::string& k, const Value& v) {
        if (!v.is_null()) info.set(k, v);
    };
    const Value* name = e.find("name");
    if (name) add("title", *name);
    const Value* desc = e.find("description");
    if (desc) add("description", *desc);
    const Value* dur = e.find("duration");
    if (dur) add("duration", num_or_null(parse_duration(*dur)));
    const Value* up = e.find("uploadDate");
    if (up && up->is_string()) add("timestamp", ll_or_null(parse_iso8601(up->as_string())));
    const Value* author = e.find("author");
    if (author && author->is_object()) {
        const Value* an = author->find("name");
        if (an) add("uploader", *an);
    } else if (author && author->is_string()) {
        add("uploader", *author);
    }
    // Python: interactionStatistic only counts when @type is
    // InteractionCounter and interactionType maps (WatchAction /
    // ViewAction / ListenAction -> view, LikeAction / AgreeAction ->
    // like, DislikeAction -> dislike, CommentAction -> comment).
    // interactionCount (top level) is view_count.
    auto inter_count = e.find("interactionCount");
    if (inter_count) add("view_count", ll_or_null(int_or_none(*inter_count)));
    const Value* inter = e.find("interactionStatistic");
    std::vector<const Value*> stats;
    if (inter && inter->is_object()) stats.push_back(inter);
    else if (inter && inter->is_array()) {
        for (const auto& st : inter->as_array()) stats.push_back(&st);
    }
    for (const Value* st : stats) {
        if (!st->is_object() || !json_ld_is_type(*st, "InteractionCounter")) continue;
        const Value* itype = st->find("interactionType");
        std::string itype_s;
        if (itype && itype->is_string()) itype_s = itype->as_string();
        else if (itype && itype->is_object()) {
            auto t = jstr(*itype, "@type");
            if (t) itype_s = *t;
        }
        std::string kind;
        auto slash = itype_s.rfind('/');
        std::string leaf = slash == std::string::npos ? itype_s : itype_s.substr(slash + 1);
        if (leaf == "WatchAction" || leaf == "ViewAction" || leaf == "ListenAction") kind = "view_count";
        else if (leaf == "LikeAction" || leaf == "AgreeAction") kind = "like_count";
        else if (leaf == "DislikeAction" || leaf == "DisagreeAction") kind = "dislike_count";
        else if (leaf == "CommentAction") kind = "comment_count";
        if (kind.empty()) continue;
        const Value* cnt = st->find("userInteractionCount");
        if (cnt) add(kind, ll_or_null(int_or_none(*cnt)));
    }
    Value thumbs = json_ld_thumbnails(e);
    if (!thumbs.as_array().empty()) add("thumbnails", thumbs);
    return info;
}
std::vector<Value> yield_json_ld(const std::string& webpage, const std::string& video_id) {
    std::vector<Value> out;
    std::vector<std::string> pats = {
        R"(<script[^>]+type=([\"\'])application/ld\+json\1[^>]*>(?P<json_ld>.+?)</script>)"};
    std::string rest = webpage;
    while (true) {
        SearchOpts o;
        o.fatal = false;
        o.dotall = true;
        auto v = search_regex_group(pats, rest, "json ld", "json_ld", o);
        if (!v || !v->is_string()) break;
        std::string js = v->as_string();
        size_t adv = rest.find(js);
        if (adv == std::string::npos) break;
        rest = rest.substr(adv + js.size());
        auto parsed = parse_json_ie(js, video_id, nullptr, false);
        if (!parsed) continue;
        if (parsed->is_array()) {
            for (const auto& el : parsed->as_array()) out.push_back(el);
        } else {
            out.push_back(*parsed);
        }
    }
    return out;
}
Value search_json_ld(const std::string& webpage, const std::string& video_id, bool fatal = true) {
    for (const auto& e : yield_json_ld(webpage, video_id)) {
        if (json_ld_is_type(e, "VideoObject")) return json_ld_video_object(e);
    }
    if (fatal) throw ExtractorError("Unable to extract JSON-LD");
    return Value::object({});
}
// Python: merge_dicts(a, b) — first non-null wins, empty string replaced.
Value merge_first(const Value& a, const Value& b) {
    Value out = Value::object({});
    if (b.is_object()) {
        for (const auto& kv : b.as_object()) out.set(kv.first, kv.second);
    }
    if (a.is_object()) {
        for (const auto& kv : a.as_object()) {
            const Value* cur = out.find(kv.first);
            if (!cur || cur->is_null() ||
                (cur->is_string() && cur->as_string().empty())) {
                out.set(kv.first, kv.second);
            }
        }
    }
    return out;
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

// ---- xiaohongshu.py: XiaoHongShuIE ----
// NOTE: the origin-video HEAD availability check is skipped (the
// injected fetcher has no HEAD); originVideoKey formats are not added.
IE_CLASS(XiaoHongShuIE, "XiaoHongShu", R"RE(https?://www\.xiaohongshu\.com/(?:explore|discovery/item)/(?P<id>[\da-f]+))RE")
    auto display_id = match_id(url);
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", display_id);
    Value initial_state = search_json(R"(window\.__INITIAL_STATE__\s*=)", *webpage, "initial state",
                                      display_id, "", R"({(?s:.+)})", true, std::nullopt,
                                      [](const std::string& s) { return js_to_json(s); }, ctx.warn);
    const Value* note_map = nullptr;
    const Value* note = nullptr;
    if (const Value* n = jget(initial_state, "note")) note_map = jget(*n, "noteDetailMap");
    if (note_map && display_id) {
        const Value* entry = jget(*note_map, *display_id);
        if (entry) note = jget(*entry, "note");
    }
    Value note_v = note ? *note : Value::object({});
    Value formats = Value::array({});
    const Value* video = jget(note_v, "video");
    const Value* media = video ? jget(*video, "media") : nullptr;
    const Value* stream = media ? jget(*media, "stream") : nullptr;
    if (stream && stream->is_object()) {
        for (const auto& kv : stream->as_object()) {
            if (!kv.second.is_array()) continue;
            for (const auto& info : kv.second.as_array()) {
                if (!info.is_object()) continue;
                Value fi = Value::object({});
                auto put_num = [&fi](const char* k, const Value* v, double scale = 1) {
                    if (!v) return;
                    auto d = float_or_none(*v, scale);
                    if (d) fi.set(k, Value(*d));
                };
                put_num("fps", jget(info, "fps"));
                put_num("width", jget(info, "width"));
                put_num("height", jget(info, "height"));
                auto vc = jstr(info, "videoCodec");
                if (vc) fi.set("vcodec", Value(*vc));
                auto ac = jstr(info, "audioCodec");
                if (ac) fi.set("acodec", Value(*ac));
                put_num("abr", jget(info, "audioBitrate"), 1000);
                put_num("vbr", jget(info, "videoBitrate"), 1000);
                put_num("audio_channels", jget(info, "audioChannels"));
                put_num("tbr", jget(info, "avgBitrate"), 1000);
                auto qt = jstr(info, "qualityType");
                if (qt) fi.set("format", Value(*qt));
                auto sz = jint_opt(jget(info, "size"));
                if (sz) fi.set("filesize", Value(static_cast<double>(*sz)));
                put_num("duration", jget(info, "duration"), 1000);
                std::vector<std::string> urls;
                auto mu = jstr(info, "masterUrl");
                if (mu && url_or_none(*mu)) urls.push_back(*mu);
                const Value* backs = jget(info, "backupUrls");
                if (backs && backs->is_array()) {
                    for (const auto& b : backs->as_array()) {
                        if (b.is_string() && url_or_none(b.as_string())) urls.push_back(b.as_string());
                    }
                }
                for (const auto& u : urls) {
                    Value f = fi.deep_copy();
                    f.set("url", Value(u));
                    formats.as_array().push_back(f);
                }
            }
        }
    }
    Value thumbnails = Value::array({});
    const Value* images = jget(note_v, "imageList");
    if (images && images->is_array()) {
        for (const auto& img : images->as_array()) {
            if (!img.is_object()) continue;
            Value ti = Value::object({});
            auto h = jint_opt(jget(img, "height"));
            if (h) ti.set("height", Value(static_cast<double>(*h)));
            auto w = jint_opt(jget(img, "width"));
            if (w) ti.set("width", Value(static_cast<double>(*w)));
            for (const char* k : {"urlDefault", "urlPre"}) {
                auto tu = jstr(img, k);
                if (tu && url_or_none(*tu)) {
                    Value t = ti.deep_copy();
                    t.set("url", Value(*tu));
                    thumbnails.as_array().push_back(t);
                }
            }
        }
    }
    Value info = Value::object({
        {"id", Value(display_id.value_or(""))},
        {"formats", formats},
        {"thumbnails", thumbnails},
        {"title", str_or_null(og_title(ctx, *webpage))},
    });
    auto nt = jstr(note_v, "title");
    if (nt) info.set("title", Value(*nt));
    auto nd = jstr(note_v, "description");
    // Python: note 'desc' key.
    auto ndesc = jstr(note_v, "desc");
    if (ndesc) info.set("description", Value(*ndesc));
    else if (nd) info.set("description", Value(*nd));
    const Value* tags = jget(note_v, "tagList");
    if (tags && tags->is_array()) {
        Value arr = Value::array({});
        for (const auto& t : tags->as_array()) {
            auto nm = jstr(t, "name");
            if (nm) arr.as_array().push_back(Value(*nm));
        }
        info.set("tags", arr);
    }
    const Value* user = jget(note_v, "user");
    auto uid = user ? jstr(*user, "userId") : std::nullopt;
    if (uid) info.set("uploader_id", Value(*uid));
    return info;
IE_END

// ---- xinpianchang.py: XinpianchangIE ----
IE_CLASS(XinpianchangIE, "Xinpianchang", R"RE(https?://(www\.)?xinpianchang\.com/(?P<id>a\d+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id, true, std::nullopt, {}, {{"Referer", url}});
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    Value nextjs = search_nextjs_data(*webpage, video_id, true, std::nullopt, ctx.warn);
    const Value* video_data = nullptr;
    if (const Value* props = jget(nextjs, "props")) {
        if (const Value* pp = jget(*props, "pageProps")) {
            if (const Value* detail = jget(*pp, "detail")) video_data = jget(*detail, "video");
        }
    }
    if (!video_data) throw ExtractorError("Unable to extract video data", false, "", video_id);
    auto vid = jstr(*video_data, "vid");
    auto app_key = jstr(*video_data, "appKey");
    std::map<std::string, std::string> q;
    if (app_key) q["appKey"] = *app_key;
    auto data_json = ctx.json("https://mod-api.xinpianchang.com/mod/api/v2/media/" + vid.value_or(""),
                               video_id, true, std::nullopt, q);
    if (!data_json) throw ExtractorError("Unable to download media JSON", false, "", video_id);
    const Value* data = jget(*data_json, "data");
    Value data_v = data ? *data : Value::object({});
    Value formats = Value::array({});
    Value subtitles = Value::object({});
    const Value* resource = jget(data_v, "resource");
    if (resource && resource->is_object()) {
        for (const auto& kv : resource->as_object()) {
            if (kv.first == "dash" || kv.first == "hls") {
                auto v_url = jstr(kv.second, "url");
                if (!v_url) continue;
                if (kv.first == "dash") {
                    ManifestOpts o;
                    auto r = ctx.mpd_formats_and_subtitles(*v_url, video_id, o);
                    for (const auto& f : r.first) formats.as_array().push_back(f);
                    subtitles = merge_subtitles({subtitles, r.second});
                } else {
                    M3u8Opts o;
                    auto r = ctx.m3u8_formats_and_subtitles(*v_url, video_id, o);
                    for (const auto& f : r.first) formats.as_array().push_back(f);
                    subtitles = merge_subtitles({subtitles, r.second});
                }
            } else if (kv.first == "progressive" && kv.second.is_array()) {
                for (const auto& prog : kv.second.as_array()) {
                    auto pu = jstr(prog, "url");
                    if (!pu || !url_or_none(*pu)) continue;
                    Value f = Value::object({
                        {"url", Value(*pu)},
                        {"width", jval_or_null(jget(prog, "width"))},
                        {"height", jval_or_null(jget(prog, "height"))},
                        {"ext", Value("mp4")},
                        {"http_headers", Value::object({{"Range", Value("bytes=0-")}})},
                    });
                    formats.as_array().push_back(f);
                }
            }
        }
    }
    Value info = Value::object({
        {"id", Value(video_id.value_or(""))},
        {"title", jval_or_null(jget(data_v, "title"))},
        {"description", jval_or_null(jget(data_v, "description"))},
        {"duration", ll_or_null(jint_opt(jget(data_v, "duration")))},
        {"categories", jval_or_null(jget(data_v, "categories"))},
        {"tags", jval_or_null(jget(data_v, "keywords"))},
        {"thumbnail", jval_or_null(jget(data_v, "cover"))},
        {"formats", formats},
        {"subtitles", subtitles},
    });
    const Value* owner = jget(data_v, "owner");
    auto uname = owner ? jstr(*owner, "username") : std::nullopt;
    if (uname) info.set("uploader", Value(*uname));
    if (owner) {
        auto oid = jstr_or_num(*owner, "id");
        if (oid) info.set("uploader_id", Value(*oid));
    }
    return info;
IE_END

// ---- xminus.py: XMinusIE ----
// NOTE: _WORKING = False upstream; the download URL embeds a
// time-based token (hour granularity), like Python.
IE_CLASS(XMinusIE, "XMinus", R"RE(https?://(?:www\.)?x-minus\.org/track/(?P<id>[0-9]+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    auto artist = html_rx_fatal(ctx, {R"RE(<a[^>]+href="/artist/\d+">([^<]+)</a>)RE"}, *webpage, "artist");
    auto song = html_rx_fatal(ctx, {R"RE(<span[^>]+class="minustrack-full-title(?:\s+[^"]+)?"[^>]*>([^<]+))RE"}, *webpage, "title");
    std::string title = artist + "-" + song;
    auto dur_s = html_rx_opt(ctx, {R"RE(<span[^>]+class="player-duration(?:\s+[^"]+)?"[^>]*>([^<]+))RE"}, *webpage, "duration");
    std::optional<double> duration;
    if (dur_s) duration = parse_duration(*dur_s);
    std::optional<double> tbr;
    std::optional<double> filesize_approx;
    {
        auto m = search_regex_groups({R"RE(<div[^>]+class="dw-info(?:\s+[^"]+)?"[^>]*>(?P<tbr>\d+)\s*кбит/c\s+(?P<filesize>[0-9.]+)\s*мб</div>)RE"},
                                     *webpage, "tbr/filesize", {"tbr", "filesize"}, nonfatal_opts(ctx));
        if (m && m->is_array() && m->as_array().size() == 2) {
            const Value& tv = m->as_array()[0];
            const Value& fv = m->as_array()[1];
            if (tv.is_string()) tbr = std::stod(tv.as_string());
            if (fv.is_string()) filesize_approx = std::stod(fv.as_string()) * 1000000;
        }
    }
    auto view_s = html_rx_opt(ctx, {R"RE(<span><[^>]+class="icon-chart-bar".*?>(\d+)</span>)RE"}, *webpage, "view count");
    std::optional<long long> view_count;
    if (view_s) view_count = int_or_none(Value(*view_s));
    auto desc = html_rx_opt(ctx, {R"RE((?s)<pre[^>]+id="lyrics-original"[^>]*>(.*?)</pre>)RE"}, *webpage, "song lyrics");
    if (desc) {
        // Python: re.sub(' *\\r *', '\\n', description); clean_html in
        // html_search_regex already collapsed the CR to a space, like
        // Python's clean_html, so nothing further to do.
    }
    auto k = rx_fatal(ctx, {R"RE(<div[^>]+id="player-bottom"[^>]+data-k="([^"]+)">)RE"}, *webpage, "encoded data");
    double h = static_cast<double>(std::time(nullptr)) / 3600;
    long long a = 0;
    for (char c : k) a += static_cast<unsigned char>(c);
    a += std::stoll(video_id.value_or("0")) + static_cast<long long>(h);
    std::string video_url = "http://x-minus.me/dl/minus?id=" + video_id.value_or("") +
                            "&tkn2=" + std::to_string(a) + "f" + std::to_string(static_cast<long long>(h));
    return Value::object({
        {"id", Value(video_id.value_or(""))},
        {"title", Value(title)},
        {"url", Value(video_url)},
        {"ext", Value("mp3")},
        {"duration", num_or_null(duration)},
        {"filesize_approx", num_or_null(filesize_approx)},
        {"tbr", num_or_null(tbr)},
        {"view_count", ll_or_null(view_count)},
        {"description", str_or_null(desc)},
    });
IE_END

// ---- xnxx.py: XNXXIE ----
IE_CLASS(XNXXIE, "XNXX", R"RE(https?://(?:video|www)\.xnxx3?\.com/video-?(?P<id>[0-9a-z]+)/)RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    auto get_meta = [&](const std::string& meta) -> std::optional<std::string> {
        // Python: set{meta}\s*\(\s*(["\'])(?P<value>(?:(?!\1).)+)\1
        // (PyRegex backreference in the lookahead is not supported by
        // std::regex; the two quote forms are tried separately.)
        for (const std::string& q : {"\"", "'"}) {
            std::string pat = "set" + meta + "\\s*\\(\\s*" + q + "([^" + q + "]+)" + q;
            auto v = rx_group_idx_opt(ctx, {pat}, *webpage, meta, 1);
            if (v) return v;
        }
        return std::nullopt;
    };
    auto title = og_title(ctx, *webpage);
    if (!title) title = get_meta("VideoTitle");
    Value formats = Value::array({});
    {
        // setVideo(?:Url(Low|High)|HLS)\s*\(\s*(["\'])(?P<url>(?:https?:)?//.+?)(?P=q)
        std::vector<std::string> pats = {
            R"RE(setVideoUrl(?P<id>Low|High)\s*\(\s*["\'](?P<url>(?:https?:)?//.+?)["\'])RE",
            R"RE(setVideoHLS\s*\(\s*["\'](?P<url>(?:https?:)?//.+?)["\'])RE"};
        // findall equivalent via repeated search on the remainder.
        std::string rest = *webpage;
        while (true) {
            bool found = false;
            for (size_t pi = 0; pi < pats.size(); ++pi) {
                SearchOpts o;
                o.fatal = false;
                auto m = search_regex_groups({pats[pi]}, rest, "video url",
                                             pi == 0 ? std::vector<std::string>{"id", "url"}
                                                     : std::vector<std::string>{"url"}, o);
                if (!m || !m->is_array()) continue;
                std::string furl;
                std::optional<std::string> fid;
                if (pi == 0) {
                    if (m->as_array().size() < 2) continue;
                    const Value& idv = m->as_array()[0];
                    const Value& uv = m->as_array()[1];
                    if (!uv.is_string()) continue;
                    furl = uv.as_string();
                    if (idv.is_string()) {
                        std::string l = idv.as_string();
                        for (auto& c : l) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                        fid = l;
                    }
                } else {
                    if (m->as_array().empty() || !m->as_array()[0].is_string()) continue;
                    furl = m->as_array()[0].as_string();
                }
                size_t adv = rest.find(furl);
                if (adv == std::string::npos) continue;
                rest = rest.substr(adv + furl.size());
                found = true;
                auto ext = determine_ext(furl, std::nullopt);
                if (ext && *ext == "m3u8") {
                    M3u8Opts o;
                    o.entry_protocol = "m3u8_native";
                    o.quality = 1;
                    o.m3u8_id = "hls";
                    o.fatal = false;
                    for (const auto& f : ctx.m3u8_formats(furl, video_id, o)) formats.as_array().push_back(f);
                } else {
                    Value f = Value::object({
                        {"url", Value(furl)},
                        {"format_id", str_or_null(fid)},
                        {"quality", Value(fid && *fid == "low" ? -1.0 : 0.0)},
                    });
                    formats.as_array().push_back(f);
                }
                break;
            }
            if (!found) break;
        }
    }
    auto thumbnail = og_thumb(ctx, *webpage);
    if (!thumbnail) thumbnail = get_meta("ThumbUrl");
    if (!thumbnail) thumbnail = get_meta("ThumbUrl169");
    auto dur_s = og_search_property({"duration"}, *webpage, std::nullopt, nonfatal_opts(ctx));
    std::optional<long long> duration;
    if (dur_s) duration = int_or_none(Value(*dur_s));
    auto view_s = rx_opt(ctx, {R"RE(id=["\']nb-views-number[^>]+>([\d,.]+))RE"}, *webpage, "view count");
    std::optional<long long> view_count;
    if (view_s) {
        std::string digits;
        for (char c : *view_s) {
            if (std::isdigit(static_cast<unsigned char>(c))) digits += c;
        }
        if (!digits.empty()) view_count = std::stoll(digits);
    }
    return Value::object({
        {"id", Value(video_id.value_or(""))},
        {"title", str_or_null(title)},
        {"thumbnail", str_or_null(thumbnail)},
        {"duration", ll_or_null(duration)},
        {"view_count", ll_or_null(view_count)},
        {"age_limit", Value(18)},
        {"formats", formats},
    });
IE_END

// ---- xxxymovies.py: XXXYMoviesIE ----
IE_CLASS(XXXYMoviesIE, "XXXYMovies", R"RE(https?://(?:www\.)?xxxymovies\.com/videos/(?P<id>\d+)/(?P<display_id>[^/]+))RE")
    auto [named, groups] = match_valid_url(url);
    std::string video_id = named.count("id") ? named["id"] : "";
    std::string display_id = named.count("display_id") ? named["display_id"] : "";
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", display_id);
    auto video_url = rx_fatal(ctx, {R"RE(video_url\s*:\s*'([^']+)')RE"}, *webpage, "video URL");
    auto title = html_rx_fatal(ctx, {R"RE(<div[^>]+class="block_header"[^>]*>\s*<h1>([^<]+)<)RE",
                                      R"RE(<title>(.*?)\s*-\s*(?:XXXYMovies\.com|XXX\s+Movies)</title>)RE"},
                               *webpage, "title");
    auto thumbnail = rx_opt(ctx, {R"RE(preview_url\s*:\s*'([^']+)')RE"}, *webpage, "thumbnail");
    auto cats_s = html_search_meta({"keywords"}, *webpage, std::nullopt, nonfatal_opts(ctx));
    Value categories = Value::array({});
    if (cats_s) {
        for (const auto& c : split_char(*cats_s, ',')) categories.as_array().push_back(Value(c));
    }
    auto dur_s = rx_opt(ctx, {R"RE(<span>Duration:</span>\s*(\d+:\d+))RE"}, *webpage, "duration");
    std::optional<double> duration;
    if (dur_s) duration = parse_duration(*dur_s);
    auto view_s = html_rx_opt(ctx, {R"RE(<div class="video_views">\s*(\d+))RE"}, *webpage, "view count");
    auto like_s = rx_opt(ctx, {R"RE(>\s*Likes? <b>\((\d+)\))RE"}, *webpage, "like count");
    auto dislike_s = rx_opt(ctx, {R"RE(>\s*Dislike <b>\((\d+)\)</b>)RE"}, *webpage, "dislike count");
    auto age = rta_search(*webpage);
    return Value::object({
        {"id", Value(video_id)},
        {"display_id", Value(display_id)},
        {"url", Value(video_url)},
        {"title", Value(title)},
        {"thumbnail", str_or_null(thumbnail)},
        {"categories", categories},
        {"duration", num_or_null(duration)},
        {"view_count", ll_or_null(view_s ? int_or_none(Value(*view_s)) : std::nullopt)},
        {"like_count", ll_or_null(like_s ? int_or_none(Value(*like_s)) : std::nullopt)},
        {"dislike_count", ll_or_null(dislike_s ? int_or_none(Value(*dislike_s)) : std::nullopt)},
        {"age_limit", age ? Value(*age) : Value()},
    });
IE_END

// ---- xboxclips.py: XboxClipsIE ----
IE_CLASS(XboxClipsIE, "XboxClips", R"RE(https?://(?:www\.)?(?:xboxclips\.com|gameclips\.io)/(?:video\.php\?.*vid=|[^/]+/)(?P<id>[\da-f]{8}-(?:[\da-f]{4}-){3}[\da-f]{12}))RE")
    auto video_id = match_id(url);
    std::string page_url = url;
    if (url.find("/video.php") != std::string::npos) {
        auto qs = parse_qs(url);
        auto gt = qs.get("gamertag");
        auto vd = qs.get("vid");
        if (gt && !gt->empty() && vd && !vd->empty()) {
            page_url = "https://gameclips.io/" + (*gt)[0] + "/" + (*vd)[0];
        }
    }
    auto webpage = ctx.webpage(page_url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    auto entries = ctx.html5_entries(page_url, *webpage, video_id);
    if (entries.empty()) throw ExtractorError("Unable to extract html5 media", false, "", video_id);
    Value info = entries[0];
    auto title = html_search_meta({"og:title", "twitter:title"}, *webpage, std::nullopt, nonfatal_opts(ctx));
    std::optional<std::string> upload_date;
    {
        auto m = search_regex_groups({R"RE(>Recorded: (?P<day>\d{2})-(?P<mon>Jan|Feb|Mar|Apr|May|Ju[nl]|Aug|Sep|Oct|Nov|Dec)-(?P<year>\d{4}))RE"},
                                     *webpage, "recorded date", {"day", "mon", "year"}, nonfatal_opts(ctx));
        if (m && m->is_array() && m->as_array().size() == 3 && m->as_array()[0].is_string() &&
            m->as_array()[1].is_string() && m->as_array()[2].is_string()) {
            auto mon = month_by_abbreviation(m->as_array()[1].as_string());
            if (mon) {
                char buf[16];
                std::snprintf(buf, sizeof(buf), "%s%02d%s", m->as_array()[2].as_string().c_str(), *mon,
                              m->as_array()[0].as_string().c_str());
                upload_date = buf;
            }
        }
    }
    auto size_s = html_rx_opt(ctx, {R"RE(>Size: ([^<]+)<)RE"}, *webpage, "file size");
    std::optional<long long> filesize;
    if (size_s) filesize = parse_filesize(*size_s);
    auto dur_s = html_rx_opt(ctx, {R"RE(>Duration: (\d+) Seconds<)RE"}, *webpage, "duration");
    auto view_s = html_rx_opt(ctx, {R"RE(>Views: (\d+)<)RE"}, *webpage, "view count");
    info.set("id", Value(video_id.value_or("")));
    info.set("title", str_or_null(title));
    info.set("upload_date", str_or_null(upload_date));
    info.set("filesize_approx", ll_or_null(filesize));
    info.set("duration", ll_or_null(dur_s ? int_or_none(Value(*dur_s)) : std::nullopt));
    info.set("view_count", ll_or_null(view_s ? int_or_none(Value(*view_s)) : std::nullopt));
    return info;
IE_END

// ---- xvideos.py: XVideosIE / XVideosQuickiesIE ----
IE_CLASS(XVideosIE, "XVideos", R"RE(https?://(?:(?:[^/]+\.)?xvideos2?\.com/video\.?|(?:www\.)?xvideos\.es/video\.?|(?:www|flashservice)\.xvideos\.com/embedframe/|static-hw\.xvideos\.com/swf/xv-player\.swf\?.*?id_video=)(?P<id>[0-9a-z]+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    {
        auto err = html_rx_opt(ctx, {R"RE(<h1 class="inlineError">(.+?)</h1>)RE"}, *webpage, "error");
        if (err) throw ExtractorError("XVideos said: " + *err, true);
    }
    std::optional<std::string> title;
    {
        auto t = html_rx_group_opt(ctx, {R"RE(<title>(?P<title>.+?)\s+-\s+XVID)RE",
                                          R"RE(setVideoTitle\s*\(\s*(["\'])(?P<title>(?:(?!\1).)+)\1)RE"},
                                   *webpage, "title", "title");
        if (t) title = t;
        else title = og_title(ctx, *webpage);
    }
    Value thumbnails = Value::array({});
    for (int pref = 0; pref < 2; ++pref) {
        std::string suffix = pref == 0 ? "" : "169";
        // Python uses a named group with a backreference lookahead
        // ((?:(?!\1).)+) that PyRegex cannot do; a plain quoted-string
        // pattern captures the same URL (group 1).
        auto tu = rx_opt(ctx, {"setThumbUrl" + suffix + "\\(\\s*[\"']([^\"']+)[\"']"}, *webpage, "thumbnail");
        if (tu) {
            thumbnails.as_array().push_back(Value::object({
                {"url", Value(*tu)}, {"preference", Value(static_cast<double>(pref))}}));
        }
    }
    std::optional<long long> duration;
    {
        auto d = og_search_property({"duration"}, *webpage, std::nullopt, nonfatal_opts(ctx));
        if (d) duration = int_or_none(Value(*d));
        if (!duration) {
            auto ds = rx_opt(ctx, {R"RE(<span[^>]+class=["\']duration["\'][^>]*>.*?(\d[^<]+))RE"}, *webpage, "duration");
            if (ds) {
                auto pd = parse_duration(*ds);
                if (pd) duration = static_cast<long long>(*pd);
            }
        }
    }
    Value formats = Value::array({});
    {
        auto flv = rx_opt(ctx, {R"RE(flv_url=(.+?)&)RE"}, *webpage, "video URL");
        if (flv && !flv->empty()) {
            formats.as_array().push_back(Value::object({
                {"url", Value(url_unquote(*flv))}, {"format_id", Value("flv")}}));
        }
    }
    {
        // setVideo([^(]+)\((["\'])(http.+?)\2\) — findall.
        std::string rest = *webpage;
        while (true) {
            auto m = search_regex_groups({R"RE(setVideo(?P<kind>[^(]+)\((["\'])(?P<url>http.+?)\2\))RE"}, rest, "video formats",
                                         {"kind", "url"}, nonfatal_opts(ctx));
            if (!m || !m->is_array() || m->as_array().size() < 2 ||
                !m->as_array()[0].is_string() || !m->as_array()[1].is_string()) break;
            std::string kind = m->as_array()[0].as_string();
            std::string furl = m->as_array()[1].as_string();
            size_t adv = rest.find(furl);
            if (adv == std::string::npos) break;
            rest = rest.substr(adv + furl.size());
            std::string kind_l = kind;
            for (auto& c : kind_l) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (kind_l == "hls") {
                M3u8Opts o;
                o.entry_protocol = "m3u8_native";
                o.m3u8_id = "hls";
                o.fatal = false;
                for (const auto& f : ctx.m3u8_formats(furl, video_id, o)) formats.as_array().push_back(f);
            } else if (kind_l == "urllow" || kind_l == "urlhigh") {
                auto ext = determine_ext(furl, "mp4");
                std::string fid = ext.value_or("mp4") + "-" + kind_l.substr(3);
                Value f = Value::object({
                    {"url", Value(furl)}, {"format_id", Value(fid)},
                    {"quality", kind_l.rfind("low") == kind_l.size() - 3 ? Value(-2.0) : Value()},
                });
                formats.as_array().push_back(f);
            }
        }
    }
    return Value::object({
        {"id", Value(video_id.value_or(""))},
        {"formats", formats},
        {"title", str_or_null(title)},
        {"duration", ll_or_null(duration)},
        {"thumbnails", thumbnails},
        {"age_limit", Value(18)},
    });
IE_END

IE_CLASS(XVideosQuickiesIE, "XVideosQuickies", R"RE(https?://(?P<domain>(?:[^/?#]+\.)?xvideos2?\.com)/(?:profiles/|amateur-channels/)?[^/?#]+#quickies/a/(?P<id>\w+))RE")
    auto [named, groups] = match_valid_url(url);
    std::string domain = named.count("domain") ? named["domain"] : "";
    std::string id_ = named.count("id") ? named["id"] : "";
    bool decimal = !id_.empty() && std::all_of(id_.begin(), id_.end(), [](char c) {
        return std::isdigit(static_cast<unsigned char>(c));
    });
    return url_result("https://" + domain + "/video" + (decimal ? "" : ".") + id_ + "/_", "XVideos", id_);
IE_END

// ---- ximalaya.py: XimalayaIE / XimalayaAlbumIE ----
std::string ximalaya_decrypt_filename_full(const std::string& file_id, long long seed) {
    std::string key = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ/\\:._-1234567890";
    std::string cgstr;
    double s = static_cast<double>(seed);
    std::string k = key;
    for (size_t i = 0; i < k.size(); ++i) {
        s = static_cast<double>(static_cast<long long>(211 * s + 30031) % 65536);
        int r = static_cast<int>(s / 65536 * static_cast<double>(k.size()));
        cgstr += k[static_cast<size_t>(r)];
        k.erase(k.begin() + r);
    }
    std::string filename;
    for (const auto& part : split_char(file_id, '*')) {
        bool dec = !part.empty() && std::all_of(part.begin(), part.end(), [](char c) {
            return std::isdigit(static_cast<unsigned char>(c));
        });
        if (dec) filename += cgstr[static_cast<size_t>(std::stoll(part))];
    }
    if (filename.empty() || filename[0] != '/') filename = "/" + filename;
    return filename;
}

IE_CLASS(XimalayaIE, "Ximalaya", R"RE(https?://(?:www\.|m\.)?ximalaya\.com/(?:\d+/)?sound/(?P<id>[0-9]+))RE")
    std::string scheme = url.rfind("https", 0) == 0 ? "https" : "http";
    auto audio_id = match_id(url);
    auto audio_info = ctx.json(scheme + "://m.ximalaya.com/tracks/" + audio_id.value_or("") + ".json",
                               audio_id);
    if (!audio_info) throw ExtractorError("Unable to download info file", false, "", audio_id);
    Value formats = Value::array({});
    const Value* is_paid = jget(*audio_info, "is_paid");
    if (is_paid && is_paid->truthy()) {
        long long ts = static_cast<long long>(std::time(nullptr));
        std::map<std::string, std::string> q = {{"device", "pc"}, {"isBackend", "true"}, {"_", std::to_string(ts)}};
        auto vip_info = ctx.json(scheme + "://mpay.ximalaya.com/mobile/track/pay/" + audio_id.value_or("") +
                                     "/" + std::to_string(ts),
                                 audio_id, true, std::nullopt, q);
        if (vip_info) {
            auto file_id = jstr(*vip_info, "fileId");
            auto seed = jint_opt(jget(*vip_info, "seed"));
            auto ep = jstr(*vip_info, "ep");
            std::string filename = (file_id && seed) ? ximalaya_decrypt_filename_full(*file_id, *seed) : "";
            std::vector<std::string> params;
            if (ep) {
                std::string dec = rc4_str(base64_decode_str(*ep), "xkt3a41psizxrh9l");
                params = split_char(dec, '-');
            }
            auto domain = jstr(*vip_info, "domain");
            auto api_ver = jstr(*vip_info, "apiVersion");
            std::string vip_url;
            if (domain && api_ver) {
                vip_url = *domain + "/download/" + *api_ver + filename;
                std::map<std::string, std::vector<std::string>> qp;
                if (params.size() > 3) {
                    qp["sign"] = {params[1]};
                    qp["token"] = {params[2]};
                    qp["timestamp"] = {params[3]};
                }
                auto buy_key = jstr(*vip_info, "buyKey");
                if (buy_key) qp["buy_key"] = {*buy_key};
                auto dur = jint_opt(jget(*vip_info, "duration"));
                if (dur) qp["duration"] = {std::to_string(*dur)};
                vip_url = update_url_query(vip_url, qp);
            }
            Value fmt = Value::object({
                {"format_id", Value("vip")}, {"url", Value(vip_url)}, {"vcodec", Value("none")}});
            if (vip_url.find("_preview_") != std::string::npos) {
                fmt.set("format_note", Value("Sample"));
                fmt.set("preference", Value(-10.0));
                auto sl = jint_opt(jget(*vip_info, "sampleLength"));
                if (sl) fmt.set("filesize", Value(static_cast<double>(*sl)));
                auto sd = jint_opt(jget(*vip_info, "sampleDuration"));
                if (sd) fmt.set("duration", Value(static_cast<double>(*sd)));
            } else {
                auto tl = jint_opt(jget(*vip_info, "totalLength"));
                if (tl) fmt.set("filesize", Value(static_cast<double>(*tl)));
                auto dd = jint_opt(jget(*vip_info, "duration"));
                if (dd) fmt.set("duration", Value(static_cast<double>(*dd)));
            }
            const Value* fsz = fmt.find("filesize");
            const Value* fdur = fmt.find("duration");
            if (fsz && fsz->is_number() && fdur && fdur->is_number() && fdur->as_number() != 0) {
                fmt.set("abr", Value(fsz->as_number() * 8 / fdur->as_number() / 1024));
            }
            formats.as_array().push_back(fmt);
        }
    }
    for (const auto& [bps, k] : std::vector<std::pair<int, const char*>>{{24, "play_path_32"}, {64, "play_path_64"}}) {
        auto u = jstr(*audio_info, k);
        if (!u) continue;
        formats.as_array().push_back(Value::object({
            {"format_id", Value(std::to_string(bps) + "k")},
            {"url", Value(*u)},
            {"abr", Value(static_cast<double>(bps))},
            {"vcodec", Value("none")},
        }));
    }
    Value thumbnails = Value::array({});
    if (audio_info->is_object()) {
        for (const auto& kv : audio_info->as_object()) {
            if (kv.first.rfind("cover_url", 0) != 0 || !kv.second.is_string()) continue;
            Value t = Value::object({{"id", Value(kv.first)}, {"url", Value(kv.second.as_string())}});
            if (kv.first == "cover_url_142") {
                t.set("width", Value(180.0));
                t.set("height", Value(180.0));
            }
            thumbnails.as_array().push_back(t);
        }
    }
    std::optional<std::string> description;
    auto intro = jstr(*audio_info, "intro");
    if (intro) {
        std::string d = *intro;
        // Python: .replace('\\r\\n\\r\\n\\r\\n ', '\\n').replace('\\r\\n', '\\n')
        const std::string from1 = "\r\n\r\n\r\n ";
        size_t pos = 0;
        while ((pos = d.find(from1, pos)) != std::string::npos) d.replace(pos, from1.size(), "\n");
        const std::string from2 = "\r\n";
        pos = 0;
        while ((pos = d.find(from2, pos)) != std::string::npos) d.replace(pos, from2.size(), "\n");
        description = d;
    }
    auto uid = jstr_or_num(*audio_info, "uid");
    Value cats = Value::array({});
    auto cat = jstr(*audio_info, "category_name");
    if (cat && !cat->empty()) cats.as_array().push_back(Value(*cat));
    Value info = Value::object({
        {"id", Value(audio_id.value_or(""))},
        {"title", jval_or_null(jget(*audio_info, "title"))},
        {"thumbnails", thumbnails},
        {"description", str_or_null(description)},
        {"categories", cats},
        {"duration", jval_or_null(jget(*audio_info, "duration"))},
        {"view_count", jval_or_null(jget(*audio_info, "play_count"))},
        {"like_count", jval_or_null(jget(*audio_info, "favorites_count"))},
        {"formats", formats},
    });
    auto nick = jstr(*audio_info, "nickname");
    if (nick) info.set("uploader", Value(*nick));
    if (uid) {
        info.set("uploader_id", Value(*uid));
        info.set("uploader_url", Value(scheme + "://www.ximalaya.com/zhubo/" + *uid + "/"));
    }
    return info;
IE_END

IE_CLASS(XimalayaAlbumIE, "XimalayaAlbum", R"RE(https?://(?:www\.|m\.)?ximalaya\.com/(?:\d+/)?album/(?P<id>[0-9]+))RE")
    auto playlist_id = match_id(url);
    auto fetch_page = [&](int page_idx) -> std::optional<Value> {
        std::map<std::string, std::string> q = {{"albumId", playlist_id.value_or("")},
                                                 {"pageNum", std::to_string(page_idx)}};
        auto j = ctx.json("https://www.ximalaya.com/revision/album/v1/getTracksList", playlist_id,
                          true, std::nullopt, q);
        if (!j) return std::nullopt;
        return jget(*j, "data") ? std::optional<Value>(*jget(*j, "data")) : std::nullopt;
    };
    auto first = fetch_page(1);
    if (!first) throw ExtractorError("Unable to download album page", false, "", playlist_id);
    long long total = jint_opt(jget(*first, "trackTotalCount")).value_or(0);
    long long page_size = jint_opt(jget(*first, "pageSize")).value_or(1);
    long long page_count = page_size > 0 ? (total + page_size - 1) / page_size : 1;
    Value entries = Value::array({});
    std::optional<std::string> title;
    for (long long idx = 0; idx < page_count; ++idx) {
        std::optional<Value> page = idx == 0 ? first : fetch_page(static_cast<int>(idx + 1));
        if (!page) continue;
        const Value* tracks = jget(*page, "tracks");
        if (!tracks || !tracks->is_array()) continue;
        for (const auto& e : tracks->as_array()) {
            if (!title) title = jstr(e, "albumTitle");
            auto eurl = jstr(e, "url");
            auto tid = jstr_or_num(e, "trackId");
            auto etitle = jstr(e, "title");
            if (!eurl) continue;
            entries.as_array().push_back(
                url_result(proto_relative_url("//www.ximalaya.com" + *eurl), "Ximalaya", tid, etitle));
        }
    }
    return playlist_result(entries, playlist_id, title);
IE_END

// ---- yapfiles.py: YapFilesIE ----
// NOTE: _WORKING = False upstream.
IE_CLASS(YapFilesIE, "YapFiles", R"RE(https?://(?:(?:www|api)\.)?yapfiles\.ru/get_player/\?[^#]*?\bv=(?P<id>\w+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id, false);
    std::optional<std::string> player_url;
    std::map<std::string, std::string> query;
    if (webpage) {
        // Python: player\.init\s*\(\s*(["\'])(?P<url>(?:(?!\1).)+)\1
        // (backreference lookahead is not supported by PyRegex; a
        // plain quoted-string match is equivalent here.)
        player_url = rx_group_opt(ctx, {R"RE(player\.init\s*\(\s*["\']([^"\']+)["\'])RE"}, *webpage,
                                  "player url", "url");
    }
    if (!player_url) {
        player_url = "http://api.yapfiles.ru/load/" + video_id.value_or("") + "/";
        query = {{"md5", "ded5f369be61b8ae5f88e2eeb2f3caff"},
                 {"type", "json"},
                 {"ref", url}};
    }
    auto player_json = ctx.json(*player_url, video_id, true, std::nullopt, query);
    if (!player_json) throw ExtractorError("Unable to download player JSON", false, "", video_id);
    const Value* player = jget(*player_json, "player");
    if (!player) throw ExtractorError("Unable to extract player data", false, "", video_id);
    auto playlist_url = jstr(*player, "playlist");
    auto title = jstr(*player, "title");
    auto thumbnail = jstr(*player, "poster");
    if (title && *title == "\xD0\xA0\xD0\xBE\xD0\xBB\xD0\xB8\xD0\xBA \xD1\x83\xD0\xB4\xD0\xB0\xD0\xBB\xD0\xB5\xD0\xBD") {
        throw ExtractorError("Video " + video_id.value_or("") + " has been removed", true);
    }
    if (thumbnail && thumbnail->find("deleted.jpg") != std::string::npos) {
        throw ExtractorError("Video " + video_id.value_or("") + " has been removed", true);
    }
    if (!playlist_url) throw ExtractorError("Unable to extract playlist URL", false, "", video_id);
    auto playlist_json = ctx.json(*playlist_url, video_id);
    if (!playlist_json) throw ExtractorError("Unable to download playlist JSON", false, "", video_id);
    const Value* main = nullptr;
    if (const Value* p = jget(*playlist_json, "player")) main = jget(*p, "main");
    Value formats = Value::array({});
    auto hd_height = jint_opt(jget(*player, "hd"));
    for (const auto& [fid, key, is_hd] : std::vector<std::tuple<const char*, const char*, bool>>{
             {"sd", "file", false}, {"hd", "file_hd", true}}) {
        if (!main) continue;
        auto fu = jstr(*main, key);
        if (!fu || !url_or_none(*fu)) continue;
        Value f = Value::object({
            {"url", Value(*fu)},
            {"format_id", Value(fid)},
            {"quality", Value(is_hd ? 1.0 : 0.0)},
            {"height", is_hd ? ll_or_null(hd_height) : Value()},
        });
        formats.as_array().push_back(f);
    }
    return Value::object({
        {"id", Value(video_id.value_or(""))},
        {"title", str_or_null(title)},
        {"thumbnail", str_or_null(thumbnail)},
        {"duration", ll_or_null(jint_opt(jget(*player, "length")))},
        {"formats", formats},
    });
IE_END

// ---- yfanefa.py: YfanefaIE ----
IE_CLASS(YfanefaIE, "Yfanefa", R"RE(https?://(?:www\.)?yfanefa\.com/(?P<id>[^?#]+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    Value player_data = search_json(R"RE(iwPlayer\.options\["[\w.]+"\]s*=)RE", *webpage, "player options",
                                    video_id, "", R"({(?s:.+)})", true, std::nullopt, nullptr, ctx.warn);
    auto purl = jstr(player_data, "url");
    auto sig = jstr(player_data, "signature");
    std::string video_url = join_nonempty({purl.value_or(""), sig.value_or("")}, "");
    Value formats = Value::array({});
    auto ext = determine_ext(video_url, std::nullopt);
    if (ext && *ext == "m3u8") {
        M3u8Opts o;
        o.m3u8_id = "hls";
        o.fatal = true;
        for (const auto& f : ctx.m3u8_formats(video_url, video_id, o)) formats.as_array().push_back(f);
    } else {
        formats.as_array().push_back(Value::object({{"url", Value(video_url)}, {"ext", Value("mp4")}}));
    }
    std::string id_norm = video_id.value_or("");
    while (!id_norm.empty() && id_norm.back() == '/') id_norm.pop_back();
    std::string id_out;
    for (char c : id_norm) id_out += (c == '/' ? '-' : c);
    std::optional<std::string> title = og_title(ctx, *webpage);
    if (!title) {
        auto t = html_extract_title(*webpage, "title", nonfatal_opts(ctx));
        if (t) title = remove_end(*t, " | Yorkshire Film Archive");
    }
    Value info = Value::object({
        {"id", Value(id_out)},
        {"title", str_or_null(title)},
        {"formats", formats},
    });
    auto thumb = jstr(player_data, "preview");
    if (thumb && url_or_none(*thumb)) info.set("thumbnail", Value(*thumb));
    auto dur = jint_opt(jget(player_data, "duration"));
    if (dur) info.set("duration", Value(static_cast<double>(*dur)));
    return info;
IE_END

// ---- yahoo.py: YahooIE ----
IE_CLASS(YahooIE, "Yahoo", R"RE(https?://(?:(?P<country>[a-zA-Z]{2}(?:-[a-zA-Z]{2})?|malaysia)\.)?(?:[\da-zA-Z_-]+\.)?yahoo\.com/(?:[^/]+/)*(?P<id>[^?&#]*-[0-9]+(?:-[a-z]+)?)\.html)RE")
    auto [named, groups] = match_valid_url(url);
    std::string country = named.count("country") ? named["country"] : "";
    std::string display_id = named.count("id") ? named["id"] : "";
    if (country.empty()) country = "us";
    else {
        auto dash = country.find('-');
        if (dash != std::string::npos) country = country.substr(0, dash);
    }
    auto caas = ctx.json("https://" + country + ".yahoo.com/caas/content/article", display_id,
                         true, std::nullopt, {{"url", url}});
    if (!caas) throw ExtractorError("Unable to download content JSON metadata", false, "", display_id);
    const Value* items = jget(*caas, "items");
    if (!items || !items->is_array() || items->as_array().empty())
        throw ExtractorError("Unable to extract content items", false, "", display_id);
    const Value& item0 = items->as_array()[0];
    const Value* pdata = jget(item0, "data");
    const Value* partner = pdata ? jget(*pdata, "partnerData") : nullptr;
    if (!partner) throw ExtractorError("Unable to extract partner data", false, "", display_id);
    auto ptype = jstr(*partner, "type");
    if (ptype && *ptype != "video") {
        Value entries = Value::array({});
        const Value* cover = jget(*partner, "cover");
        if (cover) {
            auto ctype = jstr(*cover, "type");
            if (ctype && *ctype == "yvideo") {
                auto curl = jstr(*cover, "url");
                auto cuuid = jstr(*cover, "uuid");
                if (curl) entries.as_array().push_back(url_result(*curl, "Yahoo", cuuid));
            }
        }
        const Value* body = jget(*partner, "body");
        if (body && body->is_array()) {
            for (const auto& e : body->as_array()) {
                auto et = jstr(e, "type");
                if (et && *et == "videoIframe") {
                    auto iu = jstr(e, "url");
                    if (iu) entries.as_array().push_back(url_result(*iu));
                }
            }
        }
        if (ptype && *ptype == "storywithleadvideo") {
            const Value* meta = jget(*partner, "meta");
            const Value* pl = meta ? jget(*meta, "player") : nullptr;
            auto iu = pl ? jstr(*pl, "url") : std::nullopt;
            if (iu) entries.as_array().push_back(url_result(*iu));
            else if (ctx.warn) ctx.warn("Yahoo didn't provide an iframe url for this storywithleadvideo");
        }
        auto uuid = jstr(*partner, "uuid");
        auto ptitle = jstr(*partner, "title");
        auto summary = jstr(*partner, "summary");
        return playlist_result(entries, uuid, ptitle, summary);
    }
    auto uuid = jstr(*partner, "uuid");
    if (!uuid) throw ExtractorError("Unable to extract video uuid", false, "", display_id);
    std::string video_id = *uuid;
    std::string meta_url = "https://video-api.yql.yahoo.com/v1/video/sapi/streams/" + video_id;
    auto meta_json = ctx.json(meta_url, video_id);
    if (!meta_json) throw ExtractorError("Unable to download video JSON metadata", false, "", video_id);
    const Value* meta = nullptr;
    if (const Value* q = jget(*meta_json, "query")) {
        if (const Value* r = jget(*q, "results")) {
            if (const Value* mo = jget(*r, "mediaObj")) {
                if (mo->is_array() && !mo->as_array().empty()) meta = jget(mo->as_array()[0], "meta");
            }
        }
    }
    if (!meta) throw ExtractorError("Unable to extract video metadata", false, "", video_id);
    std::string cc = country;
    if (cc == "malaysia") cc = "my";
    bool is_live = false;
    {
        const Value* ul = jget(*meta, "uplynk_live");
        if (ul && ul->is_bool()) is_live = ul->as_bool();
    }
    Value formats = Value::array({});
    Value subtitles = Value::object({});
    std::vector<std::string> seen_cc;
    std::optional<std::string> msg;
    for (const auto& fmt : is_live ? std::vector<std::string>{"m3u8"}
                                   : std::vector<std::string>{"webm", "mp4"}) {
        std::map<std::string, std::string> q = {{"format", fmt}};
        std::string region = cc;
        for (auto& c : region) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        q["region"] = region;
        auto mj = ctx.json(meta_url, video_id, true, std::nullopt, q);
        if (!mj) continue;
        const Value* mo = nullptr;
        if (const Value* qq = jget(*mj, "query")) {
            if (const Value* r = jget(*qq, "results")) {
                if (const Value* m = jget(*r, "mediaObj")) {
                    if (m->is_array() && !m->as_array().empty()) mo = &m->as_array()[0];
                }
            }
        }
        if (!mo) continue;
        const Value* st = jget(*mo, "status");
        if (st) {
            auto m = jstr(*st, "msg");
            if (m) msg = m;
        }
        const Value* streams = jget(*mo, "streams");
        if (streams && streams->is_array()) {
            for (const auto& s : streams->as_array()) {
                auto host = jstr(s, "host");
                auto path = jstr(s, "path");
                if (!host || !path) continue;
                std::string s_url = *host + *path;
                auto sformat = jstr(s, "format");
                if (sformat && *sformat == "m3u8") {
                    M3u8Opts o;
                    o.m3u8_id = "hls";
                    o.fatal = false;
                    for (const auto& f : ctx.m3u8_formats(s_url, video_id, o)) formats.as_array().push_back(f);
                    continue;
                }
                auto tbr = jint_opt(jget(s, "bitrate"));
                Value f = Value::object({
                    {"url", Value(s_url)},
                    {"format_id", Value(join_nonempty({fmt, tbr ? std::to_string(*tbr) : std::string("")}, "-"))},
                    {"width", ll_or_null(jint_opt(jget(s, "width")))},
                    {"height", ll_or_null(jint_opt(jget(s, "height")))},
                    {"tbr", ll_or_null(tbr)},
                    {"fps", ll_or_null(jint_opt(jget(s, "framerate")))},
                });
                formats.as_array().push_back(f);
            }
        }
        const Value* ccs = jget(*mo, "closedcaptions");
        if (ccs && ccs->is_array()) {
            for (const auto& c : ccs->as_array()) {
                auto cu = jstr(c, "url");
                if (!cu) continue;
                if (std::find(seen_cc.begin(), seen_cc.end(), *cu) != seen_cc.end()) continue;
                seen_cc.push_back(*cu);
                std::string lang = jstr(c, "lang").value_or("en-US");
                auto ct = jstr(c, "content_type");
                Value entry = Value::object({{"url", Value(*cu)},
                                             {"ext", str_or_null(mimetype2ext(ct.value_or("")))}});
                Value* subs = subtitles.find(lang);
                if (!subs) {
                    subtitles.set(lang, Value::array({}));
                    subs = subtitles.find(lang);
                }
                subs->as_array().push_back(entry);
            }
        }
    }
    if (formats.as_array().empty() && msg && *msg == "geo restricted") {
        throw ExtractorError("Geo restricted", true);
    }
    Value info = Value::object({
        {"id", Value(video_id)},
        {"formats", formats},
        {"subtitles", subtitles},
        {"is_live", Value(is_live)},
        {"display_id", Value(display_id)},
    });
    auto mtitle = jstr(*meta, "title");
    if (mtitle) info.set("title", Value(clean_or(*mtitle)));
    auto mdesc = jstr(*meta, "description");
    if (mdesc) info.set("description", Value(clean_or(*mdesc)));
    auto mthumb = jstr(*meta, "thumbnail");
    if (mthumb && url_or_none(*mthumb)) info.set("thumbnail", Value(with_scheme(*mthumb, "https")));
    auto mpub = jstr(*meta, "publish_time");
    if (mpub) info.set("timestamp", ll_or_null(parse_iso8601(*mpub)));
    auto mdur = jint_opt(jget(*meta, "duration"));
    if (mdur) info.set("duration", Value(static_cast<double>(*mdur)));
    auto mview = jint_opt(jget(*meta, "view_count"));
    if (mview) info.set("view_count", Value(static_cast<double>(*mview)));
    auto mshow = jstr(*meta, "show_name");
    if (mshow && !mshow->empty()) info.set("series", Value(*mshow));
    return info;
IE_END

// ---- yahoo.py: YahooJapanNewsIE ----
IE_CLASS(YahooJapanNewsIE, "YahooJapanNews", R"RE(https?://news\.yahoo\.co\.jp/(?:articles|feature)/(?P<id>[a-zA-Z0-9]+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    Value preloaded = search_json(R"RE(__PRELOADED_STATE__\s*=)RE", *webpage, "preloaded state", video_id,
                                  "", R"({(?s:.+)})", true, std::nullopt, nullptr, ctx.warn);
    std::optional<long long> content_id;
    {
        const Value* ad = jget(preloaded, "articleDetail");
        const Value* paras = ad ? jget(*ad, "paragraphs") : nullptr;
        if (paras && paras->is_array()) {
            for (const auto& p : paras->as_array()) {
                const Value* items = jget(p, "objectItems");
                if (!items || !items->is_array()) continue;
                for (const auto& it : items->as_array()) {
                    const Value* v = jget(it, "video");
                    auto vid = v ? jint_opt(jget(*v, "vid")) : std::nullopt;
                    if (vid) { content_id = vid; break; }
                }
                if (content_id) break;
            }
        }
    }
    if (!content_id) throw ExtractorError("This article does not contain a video", true, "", video_id);
    std::string host = "news.yahoo.co.jp";
    std::string space_id;
    {
        const Value* pd = jget(preloaded, "pageData");
        auto sid = pd ? jstr(*pd, "spaceId") : std::nullopt;
        if (sid) space_id = *sid;
    }
    std::string ak;
    if (!space_id.empty()) ak = md5_hex(space_id + "_" + host);
    std::map<std::string, std::string> q = {
        {"appid", "dj0zaiZpPVZMTVFJR0FwZWpiMyZzPWNvbnN1bWVyc2VjcmV0Jng9YjU-"},
        {"output", "json"},
        {"domain", host},
        {"ak", ak},
        {"device_type", "1100"},
    };
    auto json_data = ctx.json("https://feapi-yvpub.yahooapis.jp/v1/content/" + std::to_string(*content_id),
                              video_id, true, std::nullopt, q);
    if (!json_data) throw ExtractorError("Unable to download video JSON", false, "", video_id);
    Value formats = Value::array({});
    {
        const Value* rs = jget(*json_data, "ResultSet");
        const Value* res = rs ? jget(*rs, "Result") : nullptr;
        if (res && res->is_array()) {
            for (const auto& r : res->as_array()) {
                const Value* vus = jget(r, "VideoUrlSet");
                const Value* vu = vus ? jget(*vus, "VideoUrl") : nullptr;
                if (!vu || !vu->is_array()) continue;
                for (const auto& vid : vu->as_array()) {
                    auto delivery = jstr(vid, "delivery");
                    auto vurl = jstr(vid, "Url");
                    if (!delivery || !vurl || !url_or_none(*vurl)) continue;
                    if (*delivery == "hls") {
                        M3u8Opts o;
                        o.entry_protocol = "m3u8_native";
                        o.m3u8_id = "hls";
                        o.fatal = false;
                        for (const auto& f : ctx.m3u8_formats(*vurl, video_id, o)) formats.as_array().push_back(f);
                    } else {
                        auto bitrate = jint_opt(jget(vid, "bitrate"));
                        Value f = Value::object({
                            {"url", Value(*vurl)},
                            {"format_id", Value(join_nonempty({"http", bitrate ? std::to_string(*bitrate) : std::string("")}, "-"))},
                            {"height", ll_or_null(jint_opt(jget(vid, "height")))},
                            {"width", ll_or_null(jint_opt(jget(vid, "width")))},
                            {"tbr", ll_or_null(bitrate)},
                        });
                        formats.as_array().push_back(f);
                    }
                }
            }
        }
    }
    remove_duplicate_formats(formats);
    std::optional<std::string> title;
    {
        const Value* ad = jget(preloaded, "articleDetail");
        if (ad) title = jstr(*ad, "headline");
        if (!title) {
            const Value* pd = jget(preloaded, "pageData");
            const Value* pp = pd ? jget(*pd, "pageParam") : nullptr;
            if (pp) title = jstr(*pp, "title");
        }
        if (!title) title = html_search_meta({"og:title", "twitter:title"}, *webpage, std::nullopt, nonfatal_opts(ctx));
        if (!title) title = html_extract_title(*webpage, "title", nonfatal_opts(ctx));
    }
    std::optional<std::string> description;
    {
        const Value* pd = jget(preloaded, "pageData");
        if (pd) description = jstr(*pd, "description");
        if (!description) description = html_search_meta({"og:description", "description", "twitter:description"},
                                                          *webpage, std::nullopt, nonfatal_opts(ctx));
    }
    std::optional<std::string> thumbnail;
    {
        const Value* pd = jget(preloaded, "pageData");
        if (pd) thumbnail = jstr(*pd, "ogpImage");
        if (!thumbnail) thumbnail = og_thumb(ctx, *webpage);
        if (!thumbnail) thumbnail = html_search_meta({"twitter:image"}, *webpage, std::nullopt, nonfatal_opts(ctx));
    }
    return Value::object({
        {"id", Value(video_id.value_or(""))},
        {"title", str_or_null(title)},
        {"description", str_or_null(description)},
        {"thumbnail", str_or_null(thumbnail)},
        {"formats", formats},
    });
IE_END

// ---- yandexdisk.py: YandexDiskIE ----
// NOTE: the cookie-based API fallback (sk/yandexuid) is skipped: the
// injected fetcher has no cookie handling.
IE_CLASS(YandexDiskIE, "YandexDisk", R"RE(https?://(?P<domain>yadi\.sk|disk\.(?:360\.)?yandex\.(?:az|by|co(?:m(?:\.(?:am|ge|tr))?|\.il)|ee|fr|k[gz]|l[tv]|md|t[jm]|u[az]|ru))/(?:[di]/|public.*?\bhash=)(?P<id>[^/?#&]+))RE")
    auto [named, groups] = match_valid_url(url);
    std::string domain = named.count("domain") ? named["domain"] : "";
    std::string video_id = named.count("id") ? named["id"] : "";
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    auto store_s = rx_fatal(ctx, {R"RE(<script[^>]+id="store-prefetch"[^>]*>\s*(\{.+?\})\s*</script>)RE"},
                            *webpage, "store");
    auto store = parse_json_ie(store_s, video_id, nullptr, true);
    if (!store) throw ExtractorError("Unable to parse store JSON", false, "", video_id);
    auto root_id = jstr(*store, "rootResourceId");
    const Value* resources = jget(*store, "resources");
    const Value* resource = (resources && root_id) ? jget(*resources, *root_id) : nullptr;
    if (!resource) throw ExtractorError("Unable to extract resource", false, "", video_id);
    std::string title = jstr(*resource, "name").value_or("");
    const Value* meta = jget(*resource, "meta");
    Value meta_v = meta ? *meta : Value::object({});
    auto public_url = jstr(meta_v, "short_url");
    if (public_url) {
        auto mid = match_id(*public_url);
        if (mid) video_id = *mid;
    }
    auto dl_json = ctx.json("https://cloud-api.yandex.net/v1/disk/public/resources/download", video_id,
                            false, std::nullopt, {{"public_key", url}});
    std::optional<std::string> source_url;
    if (dl_json) source_url = jstr(*dl_json, "href");
    const Value* video_streams = jget(*resource, "videoStreams");
    Value vs_v = video_streams ? *video_streams : Value::object({});
    Value formats = Value::array({});
    if (source_url) {
        auto ext = determine_ext(title, jstr(meta_v, "ext").value_or(
            mimetype2ext(jstr(meta_v, "mime_type").value_or("")).value_or("")));
        Value f = Value::object({
            {"url", Value(*source_url)},
            {"format_id", Value("source")},
            {"ext", Value(ext.value_or("mp4"))},
            {"quality", Value(1.0)},
            {"filesize", ll_or_null(jint_opt(jget(meta_v, "size")))},
        });
        formats.as_array().push_back(f);
    }
    const Value* videos = jget(vs_v, "videos");
    if (videos && videos->is_array()) {
        for (const auto& v : videos->as_array()) {
            auto furl = jstr(v, "url");
            if (!furl) continue;
            auto dim = jstr(v, "dimension");
            if (dim && *dim == "adaptive") {
                M3u8Opts o;
                o.entry_protocol = "m3u8_native";
                o.m3u8_id = "hls";
                o.fatal = false;
                for (const auto& f : ctx.m3u8_formats(*furl, video_id, o)) formats.as_array().push_back(f);
            } else {
                const Value* size = jget(v, "size");
                auto height = size ? jint_opt(jget(*size, "height")) : std::nullopt;
                std::string fid = "hls";
                if (height) fid += "-" + std::to_string(*height) + "p";
                Value f = Value::object({
                    {"ext", Value("mp4")},
                    {"format_id", Value(fid)},
                    {"height", ll_or_null(height)},
                    {"protocol", Value("m3u8_native")},
                    {"url", Value(*furl)},
                    {"width", size ? ll_or_null(jint_opt(jget(*size, "width"))) : Value()},
                });
                formats.as_array().push_back(f);
            }
        }
    }
    auto uid = jstr(*resource, "uid");
    std::optional<std::string> display_name;
    if (uid) {
        const Value* users = jget(*store, "users");
        const Value* u = users ? jget(*users, *uid) : nullptr;
        if (u) display_name = jstr(*u, "displayName");
    }
    auto dur = fnum_opt(jget(vs_v, "duration"));
    return Value::object({
        {"id", Value(video_id)},
        {"title", Value(title)},
        {"duration", dur ? Value(*dur / 1000) : Value()},
        {"uploader", str_or_null(display_name)},
        {"uploader_id", str_or_null(uid)},
        {"view_count", ll_or_null(jint_opt(jget(meta_v, "views_counter")))},
        {"formats", formats},
    });
IE_END

// ---- yandexvideo.py: YandexVideoIE ----
IE_CLASS(YandexVideoIE, "YandexVideo", R"RE(https?://(?:yandex\.ru(?:/(?:portal/(?:video|efir)|efir))?/?\?.*?stream_id=|frontend\.vh\.yandex\.ru/player/)(?P<id>(?:[\da-f]{32}|[\w-]{12})))RE")
    auto video_id = match_id(url);
    std::string gql = "{\n  player(content_id: \"" + video_id.value_or("") + "\") {\n    computed_title\n    content_url\n    description\n    dislikes\n    duration\n    likes\n    program_title\n    release_date\n    release_date_ut\n    release_year\n    restriction_age\n    season\n    start_time\n    streams\n    thumbnail\n    title\n    views_count\n  }\n}";
    auto player_json = download_json(ctx.fetch, "https://frontend.vh.yandex.ru/graphql", video_id,
                                     std::nullopt, false, gql);
    const Value* content = nullptr;
    if (player_json) {
        // Python transform: x['player']['content'] -> {"content": {...fields...}};
        // then content = player['content'] (double-nested 'content').
        const Value* p = jget(*player_json, "player");
        if (p) content = jget(*p, "content");
    }
    if (!content || (content->is_object() && jget(*content, "error"))) {
        std::map<std::string, std::string> q = {{"stream_options", "hires"}, {"disable_trackings", "1"}};
        auto v23 = ctx.json("https://frontend.vh.yandex.ru/v23/player/" + video_id.value_or("") + ".json",
                            video_id, true, std::nullopt, q);
        if (!v23) throw ExtractorError("Unable to download player JSON", false, "", video_id);
        // v23 root has 'content' at top level; tolerate a nested 'player' too.
        content = jget(*v23, "content");
        if (!content) {
            const Value* p = jget(*v23, "player");
            if (p) content = jget(*p, "content");
        }
    } else {
        const Value* inner = jget(*content, "content");
        if (inner && inner->is_object()) content = inner;
    }
    if (!content) throw ExtractorError("Unable to extract player content", false, "", video_id);
    auto title = jstr(*content, "title");
    if (!title) title = jstr(*content, "computed_title");
    Value formats = Value::array({});
    const Value* streams = jget(*content, "streams");
    std::vector<const Value*> stream_list;
    if (streams && streams->is_array()) {
        for (const auto& s : streams->as_array()) stream_list.push_back(&s);
    }
    Value bare = Value::object({});
    auto c_url = jstr(*content, "content_url");
    if (c_url) bare.set("url", Value(*c_url));
    stream_list.push_back(&bare);
    for (const Value* s : stream_list) {
        auto curl = jstr(*s, "url");
        if (!curl || !url_or_none(*curl)) continue;
        auto ext = determine_ext(*curl, std::nullopt);
        if (ext && *ext == "ismc") continue;
        if (ext && *ext == "m3u8") {
            M3u8Opts o;
            o.entry_protocol = "m3u8_native";
            o.m3u8_id = "hls";
            o.fatal = false;
            for (const auto& f : ctx.m3u8_formats(*curl, video_id, o)) formats.as_array().push_back(f);
        } else if (ext && *ext == "mpd") {
            ManifestOpts o;
            o.mpd_id = "dash";
            o.fatal = false;
            for (const auto& f : ctx.mpd_formats(*curl, video_id, o)) formats.as_array().push_back(f);
        } else {
            formats.as_array().push_back(Value::object({{"url", Value(*curl)}}));
        }
    }
    std::optional<long long> timestamp;
    for (const char* k : {"release_date", "release_date_ut", "start_time"}) {
        auto v = jint_opt(jget(*content, k));
        if (v) { timestamp = v; break; }
    }
    const Value* season = jget(*content, "season");
    Value season_v = season ? *season : Value::object({});
    return Value::object({
        {"id", Value(video_id.value_or(""))},
        {"title", str_or_null(title)},
        {"description", jval_or_null(jget(*content, "description"))},
        {"thumbnail", jval_or_null(jget(*content, "thumbnail"))},
        {"timestamp", ll_or_null(timestamp)},
        {"duration", ll_or_null(jint_opt(jget(*content, "duration")))},
        {"series", jval_or_null(jget(*content, "program_title"))},
        {"age_limit", ll_or_null(jint_opt(jget(*content, "restriction_age")))},
        {"view_count", ll_or_null(jint_opt(jget(*content, "views_count")))},
        {"like_count", ll_or_null(jint_opt(jget(*content, "likes")))},
        {"dislike_count", ll_or_null(jint_opt(jget(*content, "dislikes")))},
        {"season_number", ll_or_null(jint_opt(jget(season_v, "season_number")))},
        {"season_id", jval_or_null(jget(season_v, "id"))},
        {"release_year", ll_or_null(jint_opt(jget(*content, "release_year")))},
        {"formats", formats},
    });
IE_END

// ---- yandexvideo.py: YandexVideoPreviewIE ----
IE_CLASS(YandexVideoPreviewIE, "YandexVideoPreview", R"RE(https?://(?:www\.)?yandex\.\w{2,3}(?:\.(?:am|ge|il|tr))?/video/preview(?:/?\?.*?filmId=|/)(?P<id>\d+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    auto data_raw = rx_fatal(ctx, {R"RE(window\.Ya\.__inline_params__\s*=\s*JSON\.parse\('([^"]+?\\u0022video\\u0022:[^"]+?})'\);)RE"},
                             *webpage, "data_raw");
    auto data_json = parse_json_ie(data_raw, video_id, [](const std::string& s) { return lowercase_escape(s); }, true);
    if (!data_json) throw ExtractorError("Unable to parse inline params", false, "", video_id);
    const Value* video = jget(*data_json, "video");
    auto vurl = video ? jstr(*video, "url") : std::nullopt;
    if (!vurl) throw ExtractorError("Unable to extract video URL", false, "", video_id);
    return url_result(*vurl);
IE_END

// ---- yandexvideo.py: ZenYandex base + ZenYandexIE / ZenYandexChannelIE ----
// NOTE: ZenYandexChannelIE's Python _VALID_URL uses (?!media|video), which
// PyRegex cannot do; the lookahead is dropped and ZenYandexIE (registered
// first) claims /media|/watch URLs instead.
Value zen_fetch_ssr(ExtractContext& ctx, const std::string& url, const std::string& video_id,
                    std::string& out_id) {
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    Value redirect = search_json(R"RE((?:var|let|const)\s+it\s*=)RE", *webpage, "redirect", video_id,
                                 "", R"({(?s:.+)})", true, Value::object({}), nullptr, ctx.warn);
    std::string vid = video_id;
    std::string page_url = url;
    std::string page = *webpage;
    auto retpath = jstr(redirect, "retpath");
    if (retpath) {
        auto mid = [&]() -> std::optional<std::string> {
            // ZenYandexIE._match_id on the redirect URL.
            std::string pat = R"RE(https?://(zen\.yandex|dzen)\.ru(?:/video)?/(media|watch)/(?:(?:id/[^/]+/|[^/]+/)(?:[a-z0-9-]+)-)?([a-z0-9-]+))RE";
            auto m = search_regex_group({pat}, *retpath, "id", 3, nonfatal_opts(ctx));
            if (m && m->is_string()) return m->as_string();
            return std::nullopt;
        }();
        if (mid) vid = *mid;
        page_url = *retpath;
        auto wp2 = ctx.webpage(page_url, vid);
        if (wp2) page = *wp2;
    }
    Value ssr = search_json(R"RE((?:var|let|const)\s+_params\s*=\s*\()RE", page, "metadata", vid,
                            "", R"({["\']ssrData.+})", true, std::nullopt, nullptr, ctx.warn);
    out_id = vid;
    const Value* sd = jget(ssr, "ssrData");
    return sd ? *sd : Value::object({});
}

IE_CLASS(ZenYandexIE, "ZenYandex", R"RE(https?://(zen\.yandex|dzen)\.ru(?:/video)?/(media|watch)/(?:(?:id/[^/]+/|[^/]+/)(?:[a-z0-9-]+)-)?(?P<id>[a-z0-9-]+))RE")
    auto video_id = match_id(url);
    std::string vid;
    Value ssr_data = zen_fetch_ssr(ctx, url, video_id.value_or(""), vid);
    const Value* video_data = jget(ssr_data, "videoMetaResponse");
    if (!video_data) throw ExtractorError("Unable to extract video metadata", false, "", video_id);
    // Deduplicate stream URLs, preserving first-seen order (Python
    // uses a set; order there is arbitrary — tests look formats up
    // by URL).
    std::vector<std::string> stream_urls;
    {
        const Value* video = jget(*video_data, "video");
        std::vector<std::string> candidates;
        if (video) {
            auto idv = jstr(*video, "id");
            if (idv) candidates.push_back(*idv);
            const Value* streams = jget(*video, "streams");
            if (streams && streams->is_array()) {
                for (const auto& s : streams->as_array()) {
                    if (s.is_string() && url_or_none(s.as_string())) candidates.push_back(s.as_string());
                }
            }
            const Value* mp4s = jget(*video, "mp4Streams");
            if (mp4s && mp4s->is_array()) {
                for (const auto& s : mp4s->as_array()) {
                    auto u = jstr(s, "url");
                    if (u && url_or_none(*u)) candidates.push_back(*u);
                }
            }
            const Value* one = jget(*video, "oneVideoStreams");
            if (one && one->is_array()) {
                for (const auto& s : one->as_array()) {
                    auto u = jstr(s, "url");
                    if (u && url_or_none(*u)) candidates.push_back(*u);
                }
            }
        }
        std::set<std::string> seen;
        for (const auto& u : candidates) {
            std::string clean = update_url_query(u, {{"dzen_dash", {}}});
            if (seen.insert(clean).second) stream_urls.push_back(clean);
        }
    }
    Value formats = Value::array({});
    Value subtitles = Value::object({});
    std::vector<std::string> quality_order = {"4", "0", "1", "2", "3", "5", "6", "7"};
    for (const auto& s_url : stream_urls) {
        auto ext = determine_ext(s_url, std::nullopt);
        auto qs = parse_qs(s_url);
        auto ct = qs.get("ct");
        std::string content_type = (ct && !ct->empty()) ? (*ct)[0] : "";
        if ((ext && *ext == "mpd") || content_type == "6") {
            ManifestOpts o;
            o.mpd_id = "dash";
            o.fatal = false;
            auto r = ctx.mpd_formats_and_subtitles(s_url, vid, o);
            for (const auto& f : r.first) formats.as_array().push_back(f);
            subtitles = merge_subtitles({subtitles, r.second});
        } else if ((ext && *ext == "m3u8") || content_type == "8") {
            M3u8Opts o;
            o.m3u8_id = "hls";
            o.fatal = false;
            auto r = ctx.m3u8_formats_and_subtitles(s_url, vid, o);
            for (const auto& f : r.first) formats.as_array().push_back(f);
            subtitles = merge_subtitles({subtitles, r.second});
        } else if (content_type == "0") {
            auto tp = qs.get("type");
            std::string format_type = (tp && !tp->empty()) ? (*tp)[0] : "";
            formats.as_array().push_back(Value::object({
                {"url", Value(s_url)},
                {"format_id", Value(format_type)},
                {"ext", Value("mp4")},
                {"quality", Value(static_cast<double>(qualities_quality(quality_order, format_type)))},
            }));
        } else {
            if (ctx.warn) ctx.warn("Unsupported stream URL: " + s_url);
        }
    }
    Value info = Value::object({
        {"id", Value(vid)},
        {"formats", formats},
        {"subtitles", subtitles},
    });
    auto t = jstr(*video_data, "title");
    if (t) info.set("title", Value(*t));
    auto d = jstr(*video_data, "description");
    if (d) info.set("description", Value(*d));
    auto img = jstr(*video_data, "image");
    if (img && url_or_none(*img)) info.set("thumbnail", Value(*img));
    const Value* video = jget(*video_data, "video");
    if (video) {
        auto dur = jint_opt(jget(*video, "duration"));
        if (dur) info.set("duration", Value(static_cast<double>(*dur)));
        auto views = jint_opt(jget(*video, "views"));
        if (views) info.set("view_count", Value(static_cast<double>(*views)));
    }
    auto pub = jint_opt(jget(*video_data, "publicationDate"));
    if (pub) info.set("timestamp", Value(static_cast<double>(*pub)));
    const Value* tags = jget(*video_data, "tags");
    if (tags && tags->is_array()) {
        Value arr = Value::array({});
        for (const auto& tg : tags->as_array()) {
            if (tg.is_string()) arr.as_array().push_back(Value(tg.as_string()));
        }
        info.set("tags", arr);
    }
    const Value* source = jget(*video_data, "source");
    auto up = source ? jstr(*source, "title") : std::nullopt;
    if (up) info.set("uploader", Value(*up));
    return info;
IE_END

IE_CLASS(ZenYandexChannelIE, "ZenYandexChannel", R"RE(https?://(zen\.yandex|dzen)\.ru/(?:id/)?(?P<id>[a-z0-9-_]+))RE")
    auto channel_id = match_id(url);
    std::string cid;
    Value ssr_data = zen_fetch_ssr(ctx, url, channel_id.value_or(""), cid);
    const Value* channel_data = jget(ssr_data, "exportResponse");
    if (!channel_data) throw ExtractorError("Unable to extract channel data", false, "", channel_id);
    const Value* feed_data = jget(*channel_data, "feedData");
    Value entries = Value::array({});
    Value feed = feed_data ? *feed_data : Value::object({});
    std::optional<std::string> next_page_id;
    for (int page = 1;; ++page) {
        const Value* items = jget(feed, "items");
        if (items && items->is_array()) {
            for (const auto& item : items->as_array()) {
                auto tab = jstr(item, "tab");
                if (!tab || (*tab != "shorts" && *tab != "longs")) continue;
                auto link = jstr(item, "link");
                if (!link || !url_or_none(*link)) continue;
                auto iid = jstr(item, "id");
                auto ititle = jstr(item, "title");
                entries.as_array().push_back(url_result(*link, "ZenYandex", iid, ititle));
            }
        }
        const Value* more = jget(feed, "more");
        auto more_link = more ? jstr(*more, "link") : std::nullopt;
        std::optional<std::string> new_page_id;
        if (more_link && url_or_none(*more_link)) {
            auto qs = parse_qs(*more_link);
            auto np = qs.get("next_page_id");
            if (np && !np->empty()) new_page_id = np->back();
        }
        if (!more_link || !new_page_id || new_page_id == next_page_id) break;
        next_page_id = new_page_id;
        auto j = ctx.json(*more_link, cid);
        if (!j) break;
        feed = *j;
    }
    std::optional<std::string> title;
    std::optional<std::string> description;
    const Value* channel = jget(*channel_data, "channel");
    const Value* source = channel ? jget(*channel, "source") : nullptr;
    if (source) {
        title = jstr(*source, "title");
        description = jstr(*source, "description");
    }
    return playlist_result(entries, cid, title, description);
IE_END

// ---- yappy.py: YappyIE / YappyProfileIE ----
IE_CLASS(YappyIE, "Yappy", R"RE(https?://yappy\.media/video/(?P<id>\w+))RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    Value json_ld = search_json_ld(*webpage, video_id.value_or(""), false);
    Value nextjs = search_nextjs_data(*webpage, video_id, true, std::nullopt, ctx.warn);
    Value media_data = Value::object({});
    {
        const Value* props = jget(nextjs, "props");
        const Value* pp = props ? jget(*props, "pageProps") : nullptr;
        if (pp) {
            const Value* d = jget(*pp, "data");
            if (d) media_data = *d;
            else {
                const Value* og = jget(*pp, "OpenGraphParameters");
                if (og) media_data = *og;
            }
        }
        if (media_data.is_object() && media_data.as_object().empty()) {
            auto j = ctx.json("https://yappy.media/api/video/" + video_id.value_or(""), video_id);
            if (j) media_data = *j;
        }
    }
    auto media_url = jstr(media_data, "link");
    if (media_url && !url_or_none(*media_url)) media_url = std::nullopt;
    bool has_watermark = media_url && media_url->size() >= 7 &&
                         media_url->compare(media_url->size() - 7, 7, "-wm.mp4") == 0;
    Value formats = Value::array({});
    if (media_url) {
        Value f = Value::object({
            {"url", Value(*media_url)},
            {"ext", Value("mp4")},
            {"format_note", has_watermark ? Value("Watermarked") : Value()},
            {"preference", has_watermark ? Value(-10.0) : Value()},
        });
        formats.as_array().push_back(f);
        if (has_watermark) {
            std::string clean = *media_url;
            size_t pos = clean.rfind("-wm.mp4");
            clean.replace(pos, 7, ".mp4");
            formats.as_array().push_back(Value::object({{"url", Value(clean)}, {"ext", Value("mp4")}}));
        }
    }
    const Value* audio = jget(media_data, "audio");
    auto audio_link = audio ? jstr(*audio, "link") : std::nullopt;
    if (audio_link) {
        formats.as_array().push_back(Value::object({
            {"url", Value(*audio_link)},
            {"ext", Value("mp3")},
            {"acodec", Value("mp3")},
            {"vcodec", Value("none")},
        }));
    }
    std::optional<std::string> title = jstr(json_ld, "description");
    if (!title) title = html_search_meta({"og:title"}, *webpage, std::nullopt, nonfatal_opts(ctx));
    if (!title) title = html_extract_title(*webpage, "title", nonfatal_opts(ctx));
    std::optional<std::string> thumbnail = jstr(media_data, "thumbnail");
    if (!thumbnail) thumbnail = html_search_meta({"og:image", "og:image:secure_url"}, *webpage, std::nullopt, nonfatal_opts(ctx));
    std::optional<std::string> description = jstr(media_data, "description");
    if (!description) description = jstr(json_ld, "description");
    if (!description) description = html_search_meta({"description", "og:description"}, *webpage, std::nullopt, nonfatal_opts(ctx));
    std::optional<long long> timestamp;
    {
        auto pa = jstr(media_data, "publishedAt");
        if (pa) timestamp = unified_timestamp(*pa);
        if (!timestamp) timestamp = jint_opt(jget(json_ld, "timestamp"));
    }
    std::optional<long long> view_count;
    {
        auto v = jint_opt(jget(media_data, "viewsCount"));
        if (v) view_count = v;
        else view_count = jint_opt(jget(json_ld, "view_count"));
    }
    std::optional<std::string> uploader;
    std::optional<std::string> uploader_id;
    {
        const Value* creator = jget(media_data, "creator");
        if (creator) {
            uploader = jstr(*creator, "firstName");
            uploader_id = jstr(*creator, "uuid");
            if (!uploader_id) uploader_id = jstr(*creator, "nickname");
        }
    }
    Value categories = Value();
    {
        const Value* cats = jget(media_data, "categories");
        if (cats && cats->is_array()) {
            Value arr = Value::array({});
            for (const auto& c : cats->as_array()) {
                auto nm = jstr(c, "name");
                if (nm) arr.as_array().push_back(Value(*nm));
            }
            if (!arr.as_array().empty()) categories = arr;
        }
    }
    return Value::object({
        {"id", Value(video_id.value_or(""))},
        {"title", str_or_null(title)},
        {"formats", formats},
        {"thumbnail", str_or_null(thumbnail)},
        {"description", str_or_null(description)},
        {"timestamp", ll_or_null(timestamp)},
        {"view_count", ll_or_null(view_count)},
        {"like_count", ll_or_null(jint_opt(jget(media_data, "likesCount")))},
        {"uploader", str_or_null(uploader)},
        {"uploader_id", str_or_null(uploader_id)},
        {"categories", categories},
        {"repost_count", ll_or_null(jint_opt(jget(media_data, "sharingCount")))},
    });
IE_END

IE_CLASS(YappyProfileIE, "YappyProfile", R"RE(https?://yappy\.media/profile/(?P<id>\w+))RE")
    auto profile_id = match_id(url);
    Value entries = Value::array({});
    for (int page_num = 1;; ++page_num) {
        auto j = ctx.json("https://yappy.media/api/video/list/" + profile_id.value_or("") +
                              "?page=" + std::to_string(page_num),
                          profile_id);
        if (!j) break;
        const Value* results = jget(*j, "results");
        if (!results || !results->is_array() || results->as_array().empty()) break;
        for (const auto& v : results->as_array()) {
            auto uuid = jstr(v, "uuid");
            if (!uuid) continue;
            auto desc = jstr(v, "description");
            entries.as_array().push_back(
                url_result("https://yappy.media/video/" + *uuid, "Yappy", uuid, desc));
        }
        if (results->as_array().size() < 15) break;
    }
    return playlist_result(entries, profile_id);
IE_END

// ---- yle_areena.py: YleAreenaIE ----
// NOTE: the Kaltura branch (externally-hosted content) is not ported:
// KalturaIE lives in another extractor family and the smuggled
// 'kaltura:1955031:<id>' URL is out of scope for this group.
IE_CLASS(YleAreenaIE, "YleAreena", R"RE(https?://areena\.yle\.fi/(?P<podcast>podcastit/)?(?P<id>[\d-]+))RE")
    auto [named, groups] = match_valid_url(url);
    std::string video_id = named.count("id") ? named["id"] : "";
    bool is_podcast = named.count("podcast") && !named["podcast"].empty();
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    Value json_ld = search_json_ld(*webpage, video_id, false);
    auto api_json = ctx.json("https://player.api.yle.fi/v1/preview/" + video_id +
                                 ".json?app_id=player_static_prod&app_key=8930d72170e48303cf5f3867780d549b",
                             video_id, true, std::nullopt, {},
                             {{"origin", "https://areena.yle.fi"},
                              {"referer", "https://areena.yle.fi/"},
                              {"content-type", "application/json"}});
    if (!api_json) throw ExtractorError("Unable to download preview JSON", false, "", video_id);
    const Value* video_data = jget(*api_json, "data");
    if (!video_data) throw ExtractorError("Unable to extract preview data", false, "", video_id);
    // Episode metadata from the JSON-LD title, e.g.
    // 'K1, J2: Pouchit | Modernit miehet'.
    std::optional<long long> season_number;
    std::optional<long long> episode_number;
    {
        auto ld_title = jstr(json_ld, "title");
        if (ld_title) {
            auto sn = rx_group_idx_opt(ctx, {R"RE(K(\d+),\s*J\d+)RE"}, *ld_title, "season number", 1);
            if (sn) season_number = int_or_none(Value(*sn));
            auto en = rx_group_idx_opt(ctx, {R"RE(K\d+,\s*J(\d+))RE"}, *ld_title, "episode number", 1);
            if (en) episode_number = int_or_none(Value(*en));
        }
    }
    const Value* ondemand = jget(*video_data, "ongoing_ondemand");
    const Value* event = jget(*video_data, "ongoing_event");
    std::optional<std::string> description;
    if (ondemand) {
        const Value* d = jget(*ondemand, "description");
        if (d) description = jstr(*d, "fin");
    }
    if (!season_number) {
        auto m = rx_group_idx_opt(ctx, {R"RE(Kausi (\d+))RE"}, description.value_or(""), "season number", 1);
        if (m) season_number = int_or_none(Value(*m));
    }
    Value subtitles = Value::object({});
    if (ondemand) {
        const Value* subs = jget(*ondemand, "subtitles");
        if (subs && subs->is_array()) {
            for (const auto& sub : subs->as_array()) {
                auto uri = jstr(sub, "uri");
                if (!uri || !url_or_none(*uri)) continue;
                std::string lang = jstr(sub, "language").value_or("und");
                Value entry = Value::object({{"url", Value(*uri)},
                                             {"ext", Value("srt")},
                                             {"name", jval_or_null(jget(sub, "kind"))}});
                Value* arr = subtitles.find(lang);
                if (!arr) {
                    subtitles.set(lang, Value::array({}));
                    arr = subtitles.find(lang);
                }
                arr->as_array().push_back(entry);
            }
        }
    }
    Value info_dict = Value::object({});
    const Value* metadata = nullptr;
    std::string live_status;
    if (is_podcast && ondemand) {
        const Value* mu = jget(*ondemand, "media_url");
        if (mu && mu->is_string() && url_or_none(mu->as_string())) {
            metadata = ondemand;
            info_dict.set("url", Value(mu->as_string()));
        }
    }
    if (!metadata && event) {
        const Value* mu = jget(*event, "manifest_url");
        if (mu && mu->is_string() && url_or_none(mu->as_string())) {
            metadata = event;
            live_status = "is_live";
        }
    }
    if (!metadata && ondemand) {
        const Value* mu = jget(*ondemand, "manifest_url");
        if (mu && mu->is_string() && url_or_none(mu->as_string())) metadata = ondemand;
    }
    if (!metadata) {
        const Value* gone = jget(*video_data, "gone");
        if (gone && gone->is_object()) {
            throw ExtractorError("The content is no longer available", true, "", video_id);
        }
        throw ExtractorError("Unable to extract content", false, "", video_id);
    }
    Value formats = Value::array({});
    if (!info_dict.find("url")) {
        auto mu = jstr(*metadata, "manifest_url");
        if (mu) {
            M3u8Opts o;
            o.m3u8_id = "hls";
            auto r = ctx.m3u8_formats_and_subtitles(*mu, video_id, o);
            for (const auto& f : r.first) formats.as_array().push_back(f);
            subtitles = merge_subtitles({subtitles, r.second});
        }
    }
    Value info = Value::object({
        {"id", Value(video_id)},
        {"title", jval_or_null(jget(json_ld, "title"))},
        {"thumbnails", jval_or_null(jget(json_ld, "thumbnails"))},
    });
    info.set("description", str_or_null(description));
    info.set("season_number", ll_or_null(season_number));
    info.set("episode_number", ll_or_null(episode_number));
    if (subtitles.is_object() && !subtitles.as_object().empty()) info.set("subtitles", subtitles);
    else info.set("subtitles", Value());
    // Metadata traverse (overrides title/description/series/episode).
    {
        auto mt = jstr(*metadata, "title");
        // ('title', 'fin', {str}) — title is a dict {fin: ...}.
        if (mt) info.set("title", Value(*mt));
        else {
            const Value* t = jget(*metadata, "title");
            if (t && t->is_object()) {
                auto fin = jstr(*t, "fin");
                if (fin) info.set("title", Value(*fin));
            }
        }
        const Value* d = jget(*metadata, "description");
        if (d && d->is_object()) {
            auto fin = jstr(*d, "fin");
            if (fin) info.set("description", Value(*fin));
        }
        const Value* series = jget(*metadata, "series");
        if (series && series->is_object()) {
            const Value* st = jget(*series, "title");
            if (st && st->is_object()) {
                auto fin = jstr(*st, "fin");
                if (fin) info.set("series", Value(*fin));
            }
        }
        auto ep = jint_opt(jget(*metadata, "episode_number"));
        if (ep) info.set("episode_number", Value(static_cast<double>(*ep)));
        const Value* cr = jget(*metadata, "content_rating");
        auto age = cr ? jint_opt(jget(*cr, "age_restriction")) : std::nullopt;
        if (age) info.set("age_limit", Value(static_cast<double>(*age)));
        auto st = jstr(*metadata, "start_time");
        if (st) info.set("release_timestamp", ll_or_null(parse_iso8601(*st)));
        const Value* dur = jget(*metadata, "duration");
        auto dsec = dur ? jint_opt(jget(*dur, "duration_in_seconds")) : std::nullopt;
        if (dsec) info.set("duration", Value(static_cast<double>(*dsec)));
    }
    if (!live_status.empty()) info.set("live_status", Value(live_status));
    if (!info_dict.find("url") && !formats.as_array().empty()) info.set("formats", formats);
    else if (info_dict.find("url")) info.set("url", *info_dict.find("url"));
    return info;
IE_END

// ---- youjizz.py: YouJizzIE ----
IE_CLASS(YouJizzIE, "YouJizz", R"RE(https?://(?:\w+\.)?youjizz\.com/videos/(?:[^/#?]*-(?P<id>\d+)\.html|embed/(?P<embed_id>\d+)))RE")
    auto [named, groups] = match_valid_url(url);
    std::string video_id = named.count("id") && !named["id"].empty() ? named["id"] : named["embed_id"];
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    auto title = html_extract_title(*webpage, "title", nonfatal_opts(ctx));
    Value formats = Value::array({});
    {
        auto enc_s = rx_opt(ctx, {R"RE([Ee]ncodings\s*=\s*(\[.+?\]);)RE"}, *webpage, "encodings");
        if (!enc_s) enc_s = std::string("[]");
        auto encodings = parse_json_ie(*enc_s, video_id, nullptr, false);
        if (encodings && encodings->is_array()) {
            for (const auto& enc : encodings->as_array()) {
                if (!enc.is_object()) continue;
                auto furl = jstr(enc, "filename");
                if (!furl || !url_or_none(*furl)) continue;
                auto ext = determine_ext(*furl, std::nullopt);
                if (ext && *ext == "m3u8") {
                    M3u8Opts o;
                    o.entry_protocol = "m3u8_native";
                    o.m3u8_id = "hls";
                    o.fatal = false;
                    for (const auto& f : ctx.m3u8_formats(*furl, video_id, o)) formats.as_array().push_back(f);
                } else {
                    auto fid = jstr(enc, "name");
                    if (!fid) fid = jstr(enc, "quality");
                    std::optional<long long> height;
                    if (fid) {
                        auto hm = rx_group_idx_opt(ctx, {R"RE(^(\d+)[pP])RE"}, *fid, "height", 1);
                        if (hm) height = int_or_none(Value(*hm));
                    }
                    formats.as_array().push_back(Value::object({
                        {"url", Value(*furl)},
                        {"format_id", str_or_null(fid)},
                        {"height", ll_or_null(height)},
                    }));
                }
            }
        }
    }
    Value info;
    if (!formats.as_array().empty()) {
        info = Value::object({{"formats", formats}});
    } else {
        // YouJizz's HTML5 player has invalid HTML.
        std::string fixed = *webpage;
        size_t pos = 0;
        while ((pos = fixed.find("\"controls", pos)) != std::string::npos) {
            fixed.replace(pos, 9, "\" controls");
            pos += 11;
        }
        auto entries = ctx.html5_entries(url, fixed, video_id);
        if (entries.empty()) throw ExtractorError("Unable to extract html5 media", false, "", video_id);
        info = entries[0];
    }
    auto dur_s = rx_opt(ctx, {R"RE(<strong>Runtime:</strong>([^<]+))RE"}, *webpage, "duration");
    std::optional<double> duration;
    if (dur_s) duration = parse_duration(*dur_s);
    auto uploader = rx_opt(ctx, {R"RE(<strong>Uploaded By:.*?<a[^>]*>([^<]+))RE"}, *webpage, "uploader");
    info.set("id", Value(video_id));
    info.set("title", str_or_null(title));
    info.set("age_limit", rta_search(*webpage) ? Value(*rta_search(*webpage)) : Value());
    info.set("duration", num_or_null(duration));
    info.set("uploader", str_or_null(uploader));
    return info;
IE_END

// ---- younow.py: YouNowLiveIE / YouNowChannelIE / YouNowMomentIE ----
// Registration order matters: Channel and Moment must come before
// Live (Live.suitable excludes them; dispatch is first-match).
Value younow_extract_moment(const Value& item, bool fatal = true) {
    auto moment_id = jstr_or_num(item, "momentId");
    if (!moment_id) {
        if (!fatal) return Value();
        throw ExtractorError("Unable to extract moment id");
    }
    std::optional<std::string> title = jstr(item, "text");
    if (!title || title->empty()) {
        auto mt = jstr(item, "momentType");
        if (!mt) mt = jstr(item, "titleType");
        title = "YouNow " + (mt ? *mt : std::string("moment"));
    }
    std::optional<std::string> uploader;
    std::optional<std::string> uploader_id;
    const Value* owner = jget(item, "owner");
    if (owner) {
        uploader = jstr(*owner, "name");
        auto uid = jstr_or_num(*owner, "userId");
        if (uid) uploader_id = *uid;
    }
    std::optional<std::string> uploader_url;
    if (uploader) uploader_url = "https://www.younow.com/" + *uploader;
    return Value::object({
        {"extractor_key", Value("YouNowMoment")},
        {"id", Value(*moment_id)},
        {"title", Value(*title)},
        {"view_count", ll_or_null(jint_opt(jget(item, "views")))},
        {"like_count", ll_or_null(jint_opt(jget(item, "likes")))},
        {"timestamp", ll_or_null(jint_opt(jget(item, "created")))},
        {"creator", str_or_null(uploader)},
        {"uploader", str_or_null(uploader)},
        {"uploader_id", str_or_null(uploader_id)},
        {"uploader_url", str_or_null(uploader_url)},
        {"formats", Value::array({Value::object({
            {"url", Value("https://hls.younow.com/momentsplaylists/live/" + *moment_id + "/" + *moment_id + ".m3u8")},
            {"ext", Value("mp4")},
            {"protocol", Value("m3u8_native")},
        })})},
    });
}

IE_CLASS(YouNowChannelIE, "YouNowChannel", R"RE(https?://(?:www\.)?younow\.com/(?P<id>[^/]+)/channel)RE")
    auto username = match_id(url);
    auto info_json = ctx.json("https://api.younow.com/php/api/broadcast/info/curId=0/user=" + username.value_or(""),
                              username);
    if (!info_json) throw ExtractorError("Unable to download user information", false, "", username);
    auto uid = jstr_or_num(*info_json, "userId");
    if (!uid) throw ExtractorError("Unable to extract user id", false, "", username);
    std::string channel_id = *uid;
    Value entries = Value::array({});
    std::optional<long long> created_before = 0;
    for (int page_num = 1;; ++page_num) {
        if (!created_before) break;
        auto page_json = ctx.json("https://cdn.younow.com/php/api/moment/profile/channelId=" + channel_id +
                                      "/createdBefore=" + std::to_string(*created_before) + "/records=20",
                                  username);
        if (!page_json) break;
        const Value* items = jget(*page_json, "items");
        if (!items || !items->is_array() || items->as_array().empty()) break;
        for (const auto& item : items->as_array()) {
            if (!item.is_object()) continue;
            auto itype = jstr(item, "type");
            if (itype && *itype == "moment") {
                Value entry = younow_extract_moment(item, false);
                if (!entry.is_null()) entries.as_array().push_back(entry);
            } else if (itype && *itype == "collection") {
                const Value* mids = jget(item, "momentsIds");
                if (mids && mids->is_array()) {
                    for (const auto& mid : mids->as_array()) {
                        std::string mid_s = mid.is_string() ? mid.as_string()
                                                            : std::to_string(static_cast<long long>(mid.as_number()));
                        auto mj = ctx.json("https://cdn.younow.com/php/api/moment/fetch/id=" + mid_s,
                                           username, false);
                        if (!mj || !mj->is_object()) continue;
                        const Value* it = jget(*mj, "item");
                        if (!it) continue;
                        Value entry = younow_extract_moment(*it);
                        if (!entry.is_null()) entries.as_array().push_back(entry);
                    }
                }
            }
            created_before = jint_opt(jget(item, "created"));
        }
    }
    return playlist_result(entries, channel_id, username.value_or("") + " moments");
IE_END

IE_CLASS(YouNowMomentIE, "YouNowMoment", R"RE(https?://(?:www\.)?younow\.com/[^/]+/(?P<id>[^/?#&]+))RE")
    auto video_id = match_id(url);
    auto j = ctx.json("https://cdn.younow.com/php/api/moment/fetch/id=" + video_id.value_or(""), video_id);
    if (!j) throw ExtractorError("Unable to download moment JSON", false, "", video_id);
    const Value* item = jget(*j, "item");
    if (!item) throw ExtractorError("Unable to extract moment", false, "", video_id);
    return younow_extract_moment(*item);
IE_END

IE_CLASS(YouNowLiveIE, "YouNowLive", R"RE(https?://(?:www\.)?younow\.com/(?P<id>[^/?#&]+))RE")
    auto username = match_id(url);
    auto data = ctx.json("https://api.younow.com/php/api/broadcast/info/curId=0/user=" + username.value_or(""),
                         username);
    if (!data) throw ExtractorError("Unable to download broadcast info", false, "", username);
    auto error_code = jint_opt(jget(*data, "errorCode"));
    if (error_code && *error_code != 0) {
        auto msg = jstr(*data, "errorMsg");
        throw ExtractorError(msg.value_or("YouNow error"), true);
    }
    std::optional<std::string> uploader;
    const Value* user = jget(*data, "user");
    if (user) uploader = jstr(*user, "profileUrlString");
    if (!uploader || uploader->empty()) uploader = username;
    auto user_id = jstr_or_num(*data, "userId");
    auto broadcast_id = jstr_or_num(*data, "broadcastId");
    Value formats = Value::array({});
    if (user_id && broadcast_id) {
        formats.as_array().push_back(Value::object({
            {"url", Value("https://cdn.younow.com/php/api/broadcast/videoPath/hls=1/broadcastId=" +
                          *broadcast_id + "/channelId=" + *user_id)},
            {"ext", Value("mp4")},
            {"protocol", Value("m3u8")},
        }));
    }
    Value info = Value::object({
        {"id", Value(*uploader)},
        {"is_live", Value(true)},
        {"title", Value(*uploader)},
        {"thumbnail", jval_or_null(jget(*data, "awsUrl"))},
        {"tags", jval_or_null(jget(*data, "tags"))},
        {"categories", jval_or_null(jget(*data, "tags"))},
        {"uploader", Value(*uploader)},
        {"uploader_id", user_id ? Value(*user_id) : Value()},
        {"uploader_url", Value("https://www.younow.com/" + username.value_or(""))},
        {"creator", Value(*uploader)},
        {"view_count", ll_or_null(jint_opt(jget(*data, "viewers")))},
        {"like_count", ll_or_null(jint_opt(jget(*data, "likes")))},
        {"formats", formats},
    });
    // Python keeps userId as a number when it is one; jstr_or_num
    // stringified it, so restore the numeric form when possible.
    if (user_id) {
        const Value* uid_v = jget(*data, "userId");
        if (uid_v && uid_v->is_number()) info.set("uploader_id", Value(uid_v->as_number()));
    }
    return info;
IE_END

// ---- youporn.py: YouPornIE ----
IE_CLASS(YouPornIE, "YouPorn", R"RE(https?://(?:www\.)?youporn\.com/(?:watch|embed)/(?P<id>\d+)(?:/(?P<display_id>[^/?#&]+))?/?(?:[#?]|$))RE")
    auto [named, groups] = match_valid_url(url);
    std::string video_id = named.count("id") ? named["id"] : "";
    std::string display_id = named.count("display_id") ? named["display_id"] : "";
    auto webpage = ctx.webpage("https://www.youporn.com/watch/" + video_id, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    // Python checks for a <div id="watch-container"> via a conditional-
    // group regex; PyRegex has no conditional groups, so a plain
    // substring check is used instead.
    if (webpage->find("watch-container") == std::string::npos) {
        throw ExtractorError("Video unavailable", true);
    }
    Value player_vars = search_json(R"RE(\bplayervars\s*:)RE", *webpage, "player vars", video_id,
                                    "", R"({(?s:.+)})", true, std::nullopt, nullptr, ctx.warn);
    const Value* definitions = jget(player_vars, "mediaDefinitions");
    auto get_format_data = [&](const std::string& stream_type) -> std::vector<Value> {
        std::vector<Value> out;
        if (!definitions || !definitions->is_array()) return out;
        std::optional<std::string> info_url;
        for (const auto& d : definitions->as_array()) {
            auto f = jstr(d, "format");
            if (f && *f == stream_type) {
                auto u = jstr(d, "videoUrl");
                if (u && url_or_none(*u)) { info_url = u; break; }
            }
        }
        if (!info_url) return out;
        auto j = ctx.json(*info_url, video_id, false);
        if (!j || !j->is_array()) return out;
        for (const auto& e : j->as_array()) {
            auto f = jstr(e, "format");
            auto u = jstr(e, "videoUrl");
            if (f && *f == stream_type && u && url_or_none(*u)) out.push_back(e);
        }
        return out;
    };
    Value formats = Value::array({});
    {
        auto hls_defs = get_format_data("hls");
        std::vector<std::string> hls_urls;
        std::vector<std::string> non_bool_urls;
        for (const auto& e : hls_defs) {
            auto u = jstr(e, "videoUrl");
            if (!u) continue;
            hls_urls.push_back(*u);
            const Value* dq = jget(e, "defaultQuality");
            if (!dq || !dq->is_bool()) non_bool_urls.push_back(*u);
        }
        // Python traverse: non-bool defaultQuality URLs win, else all.
        const auto& use_urls = non_bool_urls.empty() ? hls_urls : non_bool_urls;
        for (const auto& hu : use_urls) {
            M3u8Opts o;
            // Python: _extract_m3u8_formats(hls_url, video_id, 'mp4',
            // fatal=False, m3u8_id='hls') — ext is passed explicitly.
            o.ext = "mp4";
            o.m3u8_id = "hls";
            o.fatal = false;
            for (const auto& f : ctx.m3u8_formats(hu, video_id, o)) formats.as_array().push_back(f);
        }
    }
    {
        auto mp4_defs = get_format_data("mp4");
        for (const auto& def : mp4_defs) {
            auto vurl = jstr(def, "videoUrl");
            if (!vurl) continue;
            Value f = Value::object({
                {"url", Value(*vurl)},
                {"filesize", ll_or_null(jint_opt(jget(def, "videoSize")))},
            });
            std::optional<long long> height = jint_opt(jget(def, "quality"));
            auto m = search_regex_groups({R"RE((?P<height>\d{3,4})[pP]_(?P<bitrate>\d+)[kK]_\d+)RE"}, *vurl, "format metadata",
                                         {"height", "bitrate"}, nonfatal_opts(ctx));
            if (m && m->is_array() && m->as_array().size() == 2) {
                const Value& hv = m->as_array()[0];
                const Value& bv = m->as_array()[1];
                if (hv.is_string() && bv.is_string()) {
                    long long h = std::stoll(hv.as_string());
                    long long b = std::stoll(bv.as_string());
                    if (!height) height = h;
                    f.set("format_id", Value(std::to_string(h) + "p-" + std::to_string(b) + "k"));
                    f.set("tbr", Value(static_cast<double>(b)));
                }
            }
            f.set("height", ll_or_null(height));
            formats.as_array().push_back(f);
        }
    }
    std::optional<std::string> title = html_rx_opt(ctx, {R"RE((?s)<div[^>]+class=["\']watchVideoTitle[^>]+>(.+?)</div>)RE"},
                                                    *webpage, "title");
    if (!title) title = og_title(ctx, *webpage);
    if (!title) title = html_search_meta({"title"}, *webpage, std::nullopt, nonfatal_opts(ctx));
    std::optional<std::string> description = html_rx_opt(ctx, {R"RE((?s)<div[^>]+\bid=["\']description["\'][^>]*>(.+?)</div>)RE"},
                                                         *webpage, "description");
    if (!description) description = og_desc(ctx, *webpage);
    auto thumbnail = rx_group_opt(ctx, {R"RE((?:imageurl\s*=|poster\s*:)\s*(["\'])(?P<thumbnail>.+?)\1)RE"},
                                  *webpage, "thumbnail", "thumbnail");
    std::optional<long long> duration = jint_opt(jget(player_vars, "duration"));
    if (!duration) {
        auto md = html_search_meta({"video:duration"}, *webpage, std::nullopt, nonfatal_opts(ctx));
        if (md) duration = int_or_none(Value(*md));
    }
    auto uploader = html_rx_opt(ctx, {R"RE((?s)<div[^>]+class=["\']submitByLink["\'][^>]*>(.+?)</div>)RE"},
                                *webpage, "uploader");
    std::optional<std::string> upload_date;
    {
        auto ud = html_rx_opt(ctx, {R"RE(UPLOADED:\s*<span>([^<]+))RE",
                                     R"RE(Date\s+[Aa]dded:\s*<span>([^<]+))RE",
                                     R"RE((?s)<div[^>]+class=["\']videoInfo(?:Date|Time)\b[^>]*>(.+?)</div>)RE",
                                     R"RE((?s)<label\b[^>]*>Uploaded[^<]*</label>\s*<span\b[^>]*>(.+?)</span>)RE"},
                              *webpage, "upload date");
        if (ud) upload_date = unified_strdate(*ud);
    }
    auto age_limit = rta_search(*webpage);
    std::optional<long long> view_count;
    {
        auto views = rx_opt(ctx, {R"RE((<div [^>]*\bdata-value\s*=[^>]+>)\s*<label>Views:</label>)RE"},
                            *webpage, "views");
        if (views) {
            auto attrs = extract_attributes(*views);
            auto dv = attrs.find("data-value");
            if (dv) view_count = parse_count(dv->as_string());
        }
    }
    std::optional<long long> comment_count;
    {
        auto cc = rx_opt(ctx, {R"RE(>All [Cc]omments? \(([\d,.]+)\))RE"}, *webpage, "comment count");
        if (cc) comment_count = parse_count(*cc);
    }
    auto extract_tag_box = [&](const std::string& pat) -> Value {
        auto box = rx_opt(ctx, {pat}, *webpage, "tag box");
        Value out = Value::array({});
        if (!box) return out;
        std::string rest = *box;
        while (true) {
            auto m = rx_group_idx_opt(ctx, {R"RE(<a[^>]+href=[^>]+>([^<]+))RE"}, rest, "tag", 1);
            if (!m) break;
            out.as_array().push_back(Value(*m));
            size_t adv = rest.find(*m);
            if (adv == std::string::npos) break;
            rest = rest.substr(adv + m->size());
        }
        return out;
    };
    Value categories = extract_tag_box(R"RE((?s)Categories:.*?</[^>]+>(.+?)</div>)RE");
    Value tags = extract_tag_box(R"RE((?s)Tags:.*?</div>\s*<div[^>]+class=["\']tagBoxContent["\'][^>]*>(.+?)</div>)RE");
    Value ld = search_json_ld(*webpage, video_id, false);
    Value mine = Value::object({
        {"id", Value(video_id)},
        {"display_id", Value(display_id)},
        {"title", str_or_null(title)},
        {"description", str_or_null(description)},
        {"thumbnail", str_or_null(thumbnail)},
        {"duration", ll_or_null(duration)},
        {"uploader", str_or_null(uploader)},
        {"upload_date", str_or_null(upload_date)},
        {"view_count", ll_or_null(view_count)},
        {"comment_count", ll_or_null(comment_count)},
        {"categories", categories},
        {"tags", tags},
        {"age_limit", age_limit ? Value(*age_limit) : Value()},
        {"formats", formats},
    });
    // NOTE: this file's merge_first gives the SECOND argument priority
    // (matching group5/6/10 usage); Python merge_dicts(data, mine) gives
    // the JSON-LD priority, so pass mine first here.
    Value ld2 = ld;
    ld2.erase("url");
    Value result = merge_first(mine, ld2);
    auto rdesc = jstr(result, "description");
    auto rtitle = jstr(result, "title");
    if (rdesc && rtitle && rdesc->rfind("Watch " + *rtitle + " online", 0) == 0) {
        result.erase("description");
    }
    return result;
IE_END

// ---- youporn.py: list base helpers ----
std::optional<std::string> youporn_next_url(ExtractContext& ctx, const std::string& url,
                                            const std::string& html) {
    auto next_el = get_element_by_id("next", html);
    if (!next_el) return std::nullopt;
    // Python: <a [^>]*?\bhref\s*=\s*("|')(?P<url>(?:(?!\1)[^>])+)\1
    // (backreference lookahead is not supported by PyRegex).
    auto href = rx_group_idx_opt(ctx, {R"RE(<a[^>]+href=["\']([^"\']+)["\'])RE"}, *next_el, "next page", 1);
    if (!href) return std::nullopt;
    return urljoin(url, *href);
}
std::string youporn_slug_title(const std::string& slug) {
    std::string out;
    for (char c : slug) out += (c == '_' || c == '-') ? ' ' : c;
    return out;
}
Value youporn_list_entries(ExtractContext& ctx, const std::string& url, const std::string& pl_id,
                           const std::optional<std::string>& html_in,
                           const std::optional<long long>& page_num) {
    Value entries = Value::array({});
    std::optional<std::string> html = html_in;
    std::string cur_url = url;
    long long start = page_num.value_or(1);
    for (long long page = start;; ++page) {
        if (!html) {
            html = ctx.webpage(cur_url, pl_id, page == start);
            if (!html) return entries;
        }
        for (const auto& el : get_elements_html_by_class("video-title", *html)) {
            auto attrs = extract_attributes(el);
            const Value* href = attrs.find("href");
            if (href && href->is_string()) {
                auto joined = urljoin(cur_url, href->as_string());
                if (joined) entries.as_array().push_back(url_result(*joined));
            }
        }
        if (page_num) return entries;
        auto next_url = youporn_next_url(ctx, cur_url, *html);
        if (!next_url || *next_url == cur_url) return entries;
        cur_url = *next_url;
        html = std::nullopt;
    }
}
Value youporn_list_extract(ExtractContext& ctx, const std::string& url,
                           const std::string& type, const std::string& id,
                           const std::optional<std::string>& sort,
                           const std::function<std::string(const std::string&)>& slug_title,
                           const std::optional<std::string>& html_in = std::nullopt) {
    auto qs = parse_qs(url);
    std::map<std::string, std::string> qs_last;
    for (const auto& kv : qs.items) {
        if (!kv.second.empty()) qs_last[kv.first] = kv.second.back();
    }
    std::string base_id = id.empty() ? "YouPorn" : id;
    std::string title = slug_title(base_id);
    if (!type.empty()) {
        std::string cap = type;
        if (!cap.empty()) cap[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(cap[0])));
        title = cap + " " + title;
    }
    std::vector<std::string> base_parts;
    std::string base_lower = base_id;
    for (auto& c : base_lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    base_parts.push_back(base_lower);
    if (!sort) {
        title += " videos";
    } else {
        title = title + " videos by " + youporn_slug_title(*sort);
        base_parts.push_back(*sort);
    }
    if (!qs_last.empty()) {
        std::vector<std::string> filters;
        for (const auto& kv : qs_last) filters.push_back(kv.first + "=" + kv.second);
        std::string joined;
        for (size_t i = 0; i < filters.size(); ++i) {
            if (i) joined += ",";
            joined += filters[i];
        }
        title += " (" + joined + ")";
        for (const auto& f : filters) base_parts.push_back(f);
    }
    std::string pl_id;
    for (size_t i = 0; i < base_parts.size(); ++i) {
        if (i) pl_id += "/";
        pl_id += base_parts[i];
    }
    std::optional<long long> page_num;
    auto pg = qs_last.find("page");
    if (pg != qs_last.end()) page_num = int_or_none(Value(pg->second));
    Value entries = youporn_list_entries(ctx, url, pl_id, html_in, page_num);
    return playlist_result(entries, pl_id, title);
}

IE_CLASS(YouPornCategoryIE, "YouPornCategory", R"RE(https?://(?:www\.)?youporn\.com/(?P<type>category)/(?P<id>[^/?#&]+)(?:/(?P<sort>popular|views|rating|time|duration))?/?(?:[#?]|$))RE")
    auto [named, groups] = match_valid_url(url);
    return youporn_list_extract(ctx, url, named.count("type") ? named["type"] : "",
                                named.count("id") ? named["id"] : "",
                                named.count("sort") && !named["sort"].empty()
                                    ? std::optional<std::string>(named["sort"]) : std::nullopt,
                                youporn_slug_title);
IE_END

IE_CLASS(YouPornChannelIE, "YouPornChannel", R"RE(https?://(?:www\.)?youporn\.com/(?P<type>channel)/(?P<id>[^/?#&]+)(?:/(?P<sort>rating|views|duration))?/?(?:[#?]|$))RE")
    auto [named, groups] = match_valid_url(url);
    auto title_fn = [](const std::string& slug) {
        std::string s = youporn_slug_title(slug);
        // Python: re.sub(r'_', ' ', slug).title()
        bool cap = true;
        for (auto& c : s) {
            if (c == ' ') { cap = true; continue; }
            if (cap) { c = static_cast<char>(std::toupper(static_cast<unsigned char>(c))); cap = false; }
            else c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        return s;
    };
    return youporn_list_extract(ctx, url, named.count("type") ? named["type"] : "",
                                named.count("id") ? named["id"] : "",
                                named.count("sort") && !named["sort"].empty()
                                    ? std::optional<std::string>(named["sort"]) : std::nullopt,
                                title_fn);
IE_END

IE_CLASS(YouPornCollectionIE, "YouPornCollection", R"RE(https?://(?:www\.)?youporn\.com/(?P<type>collection)s/videos/(?P<id>\d+)(?:/(?P<sort>rating|views|time|duration))?/?(?:[#?]|$))RE")
    auto [named, groups] = match_valid_url(url);
    std::string pl_id = named.count("id") ? named["id"] : "";
    auto html = ctx.webpage(url, pl_id);
    if (!html) throw ExtractorError("Unable to download webpage", false, "", pl_id);
    Value playlist = youporn_list_extract(ctx, url, named.count("type") ? named["type"] : "", pl_id,
                                          named.count("sort") && !named["sort"].empty()
                                              ? std::optional<std::string>(named["sort"]) : std::nullopt,
                                          youporn_slug_title, html);
    auto infos_el = get_element_by_class("collection-infos", *html);
    std::string infos;
    if (infos_el) {
        std::string c = clean_or(*infos_el);
        // re.sub(r'\s+', ' ', ...)
        std::string flat;
        bool last_space = false;
        for (char ch : c) {
            if (std::isspace(static_cast<unsigned char>(ch))) {
                if (!last_space) flat += ' ';
                last_space = true;
            } else {
                flat += ch;
                last_space = false;
            }
        }
        infos = flat;
    }
    auto m = search_regex_groups({R"RE(^\s*Collection: (?P<title>.+?) \d+ VIDEOS \d+ VIEWS \d+ days LAST UPDATED From: (?P<uploader>[\w_-]+))RE"},
                                 infos, "title/uploader", {"title", "uploader"}, nonfatal_opts(ctx));
    if (m && m->is_array() && m->as_array().size() == 2 && m->as_array()[0].is_string()) {
        std::string ctitle = m->as_array()[0].as_string();
        std::string pid = jstr(playlist, "id").value_or("");
        std::string ptitle = jstr(playlist, "title").value_or("");
        size_t slash = pid.find('/');
        std::string first = slash == std::string::npos ? pid : pid.substr(0, slash);
        size_t pos = ptitle.find(first);
        if (pos != std::string::npos) ptitle.replace(pos, first.size(), ctitle);
        playlist.set("title", Value(ptitle));
        if (m->as_array()[1].is_string()) playlist.set("uploader", Value(m->as_array()[1].as_string()));
    }
    return playlist;
IE_END

IE_CLASS(YouPornTagIE, "YouPornTag", R"RE(https?://(?:www\.)?youporn\.com/porn(?P<type>tag)s/(?P<id>[^/?#&]+)(?:/(?P<sort>views|rating|time|duration))?/?(?:[#?]|$))RE")
    auto [named, groups] = match_valid_url(url);
    if (ctx.warn) ctx.warn("YouPorn tag pages are not correctly cached and often return incorrect results");
    return youporn_list_extract(ctx, url, named.count("type") ? named["type"] : "",
                                named.count("id") ? named["id"] : "",
                                named.count("sort") && !named["sort"].empty()
                                    ? std::optional<std::string>(named["sort"]) : std::nullopt,
                                youporn_slug_title);
IE_END

IE_CLASS(YouPornStarIE, "YouPornStar", R"RE(https?://(?:www\.)?youporn\.com/(?P<type>pornstar)/(?P<id>[^/?#&]+)(?:/(?P<sort>rating|views|duration))?/?(?:[#?]|$))RE")
    auto [named, groups] = match_valid_url(url);
    std::string pl_id = named.count("id") ? named["id"] : "";
    auto html = ctx.webpage(url, pl_id);
    if (!html) throw ExtractorError("Unable to download webpage", false, "", pl_id);
    auto title_fn = [](const std::string& slug) {
        std::string s = youporn_slug_title(slug);
        bool cap = true;
        for (auto& c : s) {
            if (c == ' ') { cap = true; continue; }
            if (cap) { c = static_cast<char>(std::toupper(static_cast<unsigned char>(c))); cap = false; }
            else c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        return s;
    };
    Value playlist = youporn_list_extract(ctx, url, named.count("type") ? named["type"] : "", pl_id,
                                          named.count("sort") && !named["sort"].empty()
                                              ? std::optional<std::string>(named["sort"]) : std::nullopt,
                                          title_fn, html);
    // Python extracts the pornstar-info-wrapper block with a verbose
    // regex and cleans it; here the element helper is used instead.
    std::optional<std::string> description;
    auto infos_el = get_element_by_class("pornstar-info-wrapper", *html);
    if (infos_el) {
        std::string c = clean_or(*infos_el);
        std::string flat;
        bool last_space = false;
        for (char ch : c) {
            if (std::isspace(static_cast<unsigned char>(ch))) {
                if (!last_space) flat += ' ';
                last_space = true;
            } else {
                flat += ch;
                last_space = false;
            }
        }
        std::string t = trim(flat);
        if (!t.empty()) description = t;
    }
    playlist.set("description", str_or_null(description));
    return playlist;
IE_END

IE_CLASS(YouPornVideosIE, "YouPornVideos", R"RE(https?://(?:www\.)?youporn\.com/(?:(?P<id>browse)/)?(?P<sort>duration|rating|time|views|most_(?:favou?rit|view)ed|recommended|top_rated)?(?:[/#?]|$))RE")
    auto [named, groups] = match_valid_url(url);
    // Python's _VALID_URL uses a conditional group (?(id)...) which
    // PyRegex cannot express; this pattern is a superset (it also
    // accepts e.g. /browse without a sort and /duration without
    // browse). The id/sort handling below is unchanged.
    std::string id = named.count("id") ? named["id"] : "";
    std::optional<std::string> sort = named.count("sort") && !named["sort"].empty()
                                          ? std::optional<std::string>(named["sort"]) : std::nullopt;
    auto title_fn = [](const std::string& slug) {
        return slug == "browse" ? std::string("YouPorn") : slug;
    };
    return youporn_list_extract(ctx, url, "", id, sort, title_fn);
IE_END

// ---- zaiko.py: ZaikoIE / ZaikoETicketIE ----
// NOTE: _download_real_webpage's login/_buy checks are skipped: the
// injected fetcher exposes no final URL. The unescapeHTML transform
// in _parse_vue_element_attr is also skipped (no entities in practice).
Value zaiko_parse_vue_attr(ExtractContext& ctx, const std::string& name, const std::string& text,
                           const std::string& video_id) {
    auto elem = rx_fatal(ctx, {"<" + name + "[^>]+>"}, text, name);
    auto attrs = extract_attributes(elem);
    Value out = Value::object({});
    for (const auto& kv : attrs.as_object()) {
        if (kv.first.empty() || kv.first[0] != ':') continue;
        if (!kv.second.is_string()) continue;
        auto parsed = parse_json_ie(kv.second.as_string(), video_id, nullptr, false);
        if (parsed) out.set(kv.first.substr(1), *parsed);
    }
    return out;
}

IE_CLASS(ZaikoIE, "Zaiko", R"RE(https?://(?:[\w-]+\.)?zaiko\.io/event/(?P<id>\d+)/stream(?:/\d+)+)RE")
    auto video_id = match_id(url);
    auto webpage = ctx.webpage(url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    Value stream_meta = zaiko_parse_vue_attr(ctx, "stream-page", *webpage, video_id.value_or(""));
    const Value* stream_access = jget(stream_meta, "stream-access");
    auto video_source = stream_access ? jstr(*stream_access, "video_source") : std::nullopt;
    if (!video_source) throw ExtractorError("Unable to extract video source", false, "", video_id);
    auto player_page = ctx.webpage(*video_source, video_id, true, std::nullopt, {},
                                   {{"referer", "https://zaiko.io/"}});
    if (!player_page) throw ExtractorError("Unable to download player page", false, "", video_id);
    Value player_meta = zaiko_parse_vue_attr(ctx, "player", *player_page, video_id.value_or(""));
    const Value* iei = jget(player_meta, "initial_event_info");
    Value initial_event_info = (iei && iei->is_object()) ? *iei : Value::object({});
    auto status = jstr(initial_event_info, "status");
    std::string live_status = "not_live";
    std::string msg = "Unknown event status \"" + status.value_or("") + "\"";
    bool expected = false;
    if (status) {
        if (*status == "vod") { live_status = "was_live"; msg = "No VOD stream URL was found"; expected = false; }
        else if (*status == "archiving" || *status == "deleting" || *status == "deleted" ||
                 *status == "error" || *status == "disconnected" || *status == "live_to_disconnected") {
            live_status = "post_live";
            msg = *status == "archiving" ? "Event VOD is still being processed"
                  : *status == "disconnected" || *status == "live_to_disconnected"
                      ? "Stream has been disconnected" : "This event has ended";
            expected = true;
        } else if (*status == "live") { live_status = "is_live"; msg = "No livestream URL found was found"; expected = false; }
        else if (*status == "waiting") { live_status = "is_upcoming"; msg = "Live event has not yet started"; expected = true; }
        else if (*status == "cancelled") { live_status = "not_live"; msg = "Event has been cancelled"; expected = true; }
    }
    std::optional<std::string> stream_url;
    const Value* jwt = jget(initial_event_info, "is_jwt_protected");
    if (jwt && jwt->truthy()) {
        auto token_url = jstr(initial_event_info, "jwt_token_url");
        if (token_url) {
            auto tj = ctx.json(*token_url, video_id);
            if (tj) stream_url = jstr(*tj, "playback_url");
        }
    } else {
        auto ep = jstr(initial_event_info, "endpoint");
        if (ep && url_or_none(*ep)) stream_url = ep;
    }
    Value formats = Value::array({});
    if (stream_url) {
        M3u8Opts o;
        o.live = true;
        o.fatal = false;
        for (const auto& f : ctx.m3u8_formats(*stream_url, video_id, o)) formats.as_array().push_back(f);
    }
    if (formats.as_array().empty()) {
        throw ExtractorError(msg, expected);
    }
    std::vector<std::string> thumbnail_urls;
    auto poster = jstr(initial_event_info, "poster_url");
    if (poster && url_or_none(*poster)) thumbnail_urls.push_back(*poster);
    {
        auto event_page = ctx.webpage("https://zaiko.io/event/" + video_id.value_or(""), video_id, false);
        if (event_page) {
            auto ogt = og_search_thumbnail(*event_page, nonfatal_opts(ctx));
            if (ogt) thumbnail_urls.push_back(*ogt);
        }
    }
    Value thumbnails = Value::array({});
    for (const auto& tu : thumbnail_urls) {
        if (!url_or_none(tu)) continue;
        thumbnails.as_array().push_back(Value::object({{"url", Value(tu)}, {"id", Value(url_basename(tu))}}));
    }
    Value info = Value::object({
        {"id", Value(video_id.value_or(""))},
        {"formats", formats},
        {"live_status", Value(live_status)},
        {"thumbnails", thumbnails},
    });
    const Value* event = jget(stream_meta, "event");
    if (event) {
        auto en = jstr(*event, "name");
        if (en) info.set("title", Value(*en));
        const Value* genres = jget(*event, "genres");
        if (genres) info.set("categories", *genres);
    }
    const Value* profile = jget(stream_meta, "profile");
    if (profile) {
        auto pn = jstr(*profile, "name");
        if (pn) info.set("uploader", Value(*pn));
        auto pid = jstr_or_num(*profile, "id");
        if (pid) info.set("uploader_id", Value(*pid));
    }
    const Value* stream = jget(stream_meta, "stream");
    const Value* start = stream ? jget(*stream, "start") : nullptr;
    auto ts = start ? jint_opt(jget(*start, "timestamp")) : std::nullopt;
    if (ts) info.set("release_timestamp", Value(static_cast<double>(*ts)));
    auto alt = jstr(initial_event_info, "title");
    if (alt) info.set("alt_title", Value(*alt));
    return info;
IE_END

IE_CLASS(ZaikoETicketIE, "ZaikoETicket", R"RE(https?://(?:www.)?zaiko\.io/account/eticket/(?P<id>[\w=-]{49}))RE")
    auto ticket_id = match_id(url);
    std::string decoded = ticket_id.value_or("");
    try {
        if (decoded.size() > 1) {
            std::string raw = base64_decode_str(decoded.substr(1));
            std::string out;
            for (char c : raw) out += (c == '|' ? '-' : c);
            decoded = out;
        }
    } catch (...) {
        decoded = ticket_id.value_or("");
    }
    auto webpage = ctx.webpage(url, decoded);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", decoded);
    Value eticket = zaiko_parse_vue_attr(ctx, "eticket", *webpage, decoded);
    Value entries = Value::array({});
    const Value* streams = jget(eticket, "streams");
    if (streams && streams->is_array()) {
        for (const auto& s : streams->as_array()) {
            auto su = jstr(s, "url");
            if (su) entries.as_array().push_back(url_result(*su, "Zaiko"));
        }
    }
    std::optional<std::string> title;
    std::optional<std::string> thumbnail;
    const Value* td = jget(eticket, "ticket-details");
    if (td) {
        title = jstr(*td, "event_name");
        thumbnail = jstr(*td, "event_img_url");
    }
    Value extra = Value::object({});
    if (thumbnail) extra.set("thumbnail", Value(*thumbnail));
    return playlist_result(entries, decoded, title, std::nullopt, false, extra);
IE_END

// ---- zapiks.py: ZapiksIE ----
// NOTE: the upstream data_playlist traverse evaluates to the FIRST
// VALUE of the parsed data-playlist dict (a plain string), so no
// formats/id/title/thumbnail are extracted from it — reproduced
// literally here.
IE_CLASS(ZapiksIE, "Zapiks", R"RE(https?://(?:www\.)?zapiks\.(?:com|fr)/(?:(?P<id>[\w-]+)\.html|index\.php\?(?:[^#]+&)?media_id=(?P<mid>\d+)))RE")
    auto display_id = match_id(url);
    if (!display_id) {
        // index.php?media_id= form: the id is in the 'mid' named group.
        auto m = search_regex_group({R"RE(media_id=(\d+))RE"}, url, "id", 1, nonfatal_opts(ctx));
        if (m && m->is_string()) display_id = m->as_string();
    }
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", display_id);
    // Embed container iframe.
    {
        auto embed_el = get_element_html_by_class("embed-container", *webpage);
        if (embed_el) {
            auto iframe = rx_opt(ctx, {R"RE(<iframe[^>]+>)RE"}, *embed_el, "iframe");
            if (iframe) {
                auto attrs = extract_attributes(*iframe);
                const Value* src = attrs.find("src");
                if (src && src->is_string()) {
                    std::string src_url = proto_relative_url(src->as_string());
                    if (url_or_none(src_url)) {
                        // Python: return url_result(embed_url) unless it
                        // is suitable for ZapiksIE itself.
                        return url_result(src_url);
                    }
                }
            }
        }
    }
    auto vr_html = get_element_html_by_class("video-responsive", *webpage);
    Value vr_attrs = Value::object({});
    if (vr_html) vr_attrs = extract_attributes(*vr_html);
    std::optional<std::string> data_media_url;
    {
        const Value* dmu = vr_attrs.find("data-media-url");
        if (dmu && dmu->is_string() && url_or_none(dmu->as_string())) data_media_url = dmu->as_string();
    }
    std::string url_path;
    {
        auto parsed = url_parse(url);
        url_path = parsed.path;
    }
    if (data_media_url && url_path == "/index.php") {
        return url_result(*data_media_url, "Zapiks");
    }
    // data_playlist: first value of the parsed dict (see note above).
    Value data_playlist = Value();
    {
        const Value* dp = vr_attrs.find("data-playlist");
        if (dp && dp->is_string()) {
            auto parsed = parse_json_ie(dp->as_string(), display_id, nullptr, false);
            if (parsed && parsed->is_object() && !parsed->as_object().empty()) {
                data_playlist = parsed->as_object()[0].second;
            } else if (parsed) {
                data_playlist = *parsed;
            }
        }
    }
    Value formats = Value::array({});
    if (data_playlist.is_object()) {
        const Value* sources = jget(data_playlist, "sources");
        if (sources && sources->is_array()) {
            for (const auto& source : sources->as_array()) {
                auto file = jstr(source, "file");
                if (!file || !url_or_none(*file)) continue;
                auto label = jstr(source, "label");
                Value f = Value::object({
                    {"format_id", str_or_null(label)},
                    {"url", Value(*file)},
                });
                if (label) {
                    auto res = parse_resolution(*label);
                    auto w = res.find("width");
                    auto h = res.find("height");
                    if (w != res.end()) f.set("width", Value(static_cast<double>(w->second)));
                    if (h != res.end()) f.set("height", Value(static_cast<double>(h->second)));
                }
                formats.as_array().push_back(f);
            }
        }
    }
    auto duration_s = html_search_meta({"duration"}, *webpage, std::nullopt, nonfatal_opts(ctx));
    std::optional<double> duration;
    if (duration_s) duration = parse_duration(*duration_s);
    auto upload_s = html_search_meta({"uploadDate"}, *webpage, std::nullopt, nonfatal_opts(ctx));
    std::optional<long long> timestamp;
    if (upload_s) timestamp = unified_timestamp(*upload_s);
    std::optional<std::string> description;
    {
        auto el = get_element_by_class("description-text", *webpage);
        if (el) {
            std::string c = clean_or(*el);
            if (!trim(c).empty()) description = c;
        }
    }
    Value tags = Value::array({});
    for (const auto& el : get_elements_html_by_class("bs-label", *webpage)) {
        auto attrs = extract_attributes(el);
        const Value* t = attrs.find("title");
        if (t && t->is_string()) {
            std::string c = clean_or(t->as_string());
            if (!trim(c).empty()) tags.as_array().push_back(Value(c));
        }
    }
    std::optional<long long> view_count;
    {
        auto el = get_element_by_class("video-content-view-counter", *webpage);
        if (el) {
            std::string c = clean_or(*el);
            std::string stripped;
            for (size_t i = 0; i < c.size();) {
                if (c.compare(i, 4, "vues") == 0) { i += 4; continue; }
                if (c.compare(i, 5, "views") == 0) { i += 5; continue; }
                if (std::isspace(static_cast<unsigned char>(c[i]))) { ++i; continue; }
                stripped += c[i++];
            }
            if (!stripped.empty()) view_count = int_or_none(Value(stripped));
        }
    }
    std::optional<std::string> uploader;
    std::optional<std::string> uploader_id;
    {
        auto el = get_element_html_by_class("video-content-user-link", *webpage);
        if (el) {
            std::string c = clean_or(*el);
            if (!trim(c).empty()) uploader = c;
            auto attrs = extract_attributes(*el);
            const Value* href = attrs.find("href");
            if (href && href->is_string()) {
                auto m = search_regex_group({R"RE(/pro(?:fil)?/([^/?#]+)/?)RE"}, href->as_string(),
                                            "uploader id", 1, nonfatal_opts(ctx));
                if (m && m->is_string()) uploader_id = m->as_string();
            }
        }
    }
    Value info = Value::object({
        {"display_id", Value(display_id.value_or(""))},
        {"duration", num_or_null(duration)},
        {"formats", formats},
        {"timestamp", ll_or_null(timestamp)},
        {"description", str_or_null(description)},
        {"tags", tags},
        {"view_count", ll_or_null(view_count)},
        {"uploader", str_or_null(uploader)},
        {"uploader_id", str_or_null(uploader_id)},
    });
    // traverse_obj(data_playlist, {id/title/thumbnail}) — a string
    // yields nothing (see note above); only an object would.
    if (data_playlist.is_object()) {
        auto mid = jstr(data_playlist, "mediaid");
        if (mid) info.set("id", Value(*mid));
        auto t = jstr(data_playlist, "title");
        if (t) {
            std::string c = clean_or(*t);
            if (!trim(c).empty()) info.set("title", Value(c));
        }
        auto img = jstr(data_playlist, "image");
        if (img && url_or_none(*img)) info.set("thumbnail", Value(*img));
    }
    return info;
IE_END

// ---- zeenews.py: ZeeNewsIE ----
// NOTE: _WORKING = False, _ENABLED = None upstream.
IE_CLASS(ZeeNewsIE, "ZeeNews", R"RE(https?://zeenews\.india\.com/[^#?]+/video/(?P<display_id>[^#/?]+)/(?P<id>\d+))RE")
    auto [named, groups] = match_valid_url(url);
    std::string content_id = named.count("id") ? named["id"] : "";
    std::string display_id = named.count("display_id") ? named["display_id"] : "";
    auto webpage = ctx.webpage(url, content_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", content_id);
    auto ld_list = yield_json_ld(*webpage, display_id);
    std::optional<std::string> embed_url;
    Value ld_video;
    for (const auto& e : ld_list) {
        if (json_ld_is_type(e, "VideoObject")) {
            ld_video = json_ld_video_object(e);
            auto eu = jstr(e, "embedUrl");
            if (eu) embed_url = eu;
            break;
        }
    }
    if (!embed_url) throw ExtractorError("No video found", true);
    Value formats = Value::array({});
    {
        M3u8Opts o;
        for (const auto& f : ctx.m3u8_formats(*embed_url, content_id, o)) formats.as_array().push_back(f);
    }
    Value info = ld_video.is_object() ? ld_video : Value::object({});
    info.set("id", Value(content_id));
    info.set("display_id", Value(display_id));
    info.set("formats", formats);
    return info;
IE_END

// ---- zenporn.py: ZenPornIE ----
IE_CLASS(ZenPornIE, "ZenPorn", R"RE(https?://(?:www\.)?zenporn\.com/video/(?P<id>\d+))RE")
    auto display_id = match_id(url);
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", display_id);
    auto m = search_regex_groups({R"RE(https://(?P<ext_domain>[\w.-]+\.\w{3})/embed/(?P<extr_id>\d+)/)RE"},
                                 *webpage, "embed info", {"ext_domain", "extr_id"}, nonfatal_opts(ctx));
    if (!m || !m->is_array() || m->as_array().size() < 2 || !m->as_array()[0].is_string() ||
        !m->as_array()[1].is_string()) {
        throw ExtractorError("Unable to extract embed info", false, "", display_id);
    }
    std::string ext_domain = m->as_array()[0].as_string();
    std::string video_id = m->as_array()[1].as_string();
    long long vid_num = std::stoll(video_id);
    std::string result;
    for (long long d : {1000000LL, 1000LL, 1LL}) {
        if (!result.empty()) result += "/";
        result += std::to_string(vid_num / d * d);
    }
    std::string info_url = "https://" + ext_domain + "/api/json/video/86400/" + result + ".json";
    auto info_json = ctx.json(info_url, video_id, false);
    auto video_json = ctx.json("https://" + ext_domain + "/api/videofile.php", video_id, true, std::nullopt,
                               {{"video_id", video_id}, {"lifetime", "8640000"}});
    if (!video_json || !video_json->is_array() || video_json->as_array().empty())
        throw ExtractorError("Unable to download video file JSON", false, "", video_id);
    const Value& first = video_json->as_array()[0];
    auto enc = jstr(first, "video_url");
    if (!enc) throw ExtractorError("Unable to decode the video url", false, "", video_id);
    // _decode_video_url: translate Cyrillic lookalikes to base64 chars
    // by replacing the UTF-8 sequences directly.
    std::string translated;
    {
        std::string t = *enc;
        const std::vector<std::pair<std::string, char>> table = {
            {"\xD0\x90", 'A'}, {"\xD0\x92", 'B'}, {"\xD0\xA1", 'C'},
            {"\xD0\x95", 'E'}, {"\xD0\x9C", 'M'}, {".", '+'}, {",", '/'}, {"~", '='},
        };
        for (const auto& [from, to] : table) {
            size_t pos = 0;
            while ((pos = t.find(from, pos)) != std::string::npos) {
                t.replace(pos, from.size(), 1, to);
                pos += 1;
            }
        }
        translated = t;
    }
    std::string decoded_url;
    try {
        decoded_url = base64_decode_str(translated);
    } catch (...) {
        throw ExtractorError("Unable to decode the video url", false, "", video_id);
    }
    if (decoded_url.empty()) throw ExtractorError("Unable to decode the video url", false, "", video_id);
    Value info = Value::object({
        {"id", Value(video_id)},
        {"display_id", Value(display_id.value_or(""))},
        {"ext", Value(determine_ext(jstr(first, "format").value_or(""), std::nullopt).value_or("unknown_video"))},
        {"url", Value("https://" + ext_domain + decoded_url)},
        {"age_limit", Value(18)},
    });
    if (info_json) {
        const Value* video = jget(*info_json, "video");
        if (video) {
            auto t = jstr(*video, "title");
            if (t) info.set("title", Value(*t));
            auto d = jstr(*video, "description");
            if (d) info.set("description", Value(*d));
            auto thumb = jstr(*video, "thumb");
            if (thumb && url_or_none(*thumb)) info.set("thumbnail", Value(*thumb));
            auto pd = jstr(*video, "post_date");
            if (pd) info.set("upload_date", str_or_null(unified_strdate(*pd)));
            const Value* user = jget(*video, "user");
            auto un = user ? jstr(*user, "username") : std::nullopt;
            if (un) info.set("uploader", Value(*un));
        }
    }
    return info;
IE_END

// ---- zetland.py: ZetlandDKArticleIE ----
IE_CLASS(ZetlandDKArticleIE, "ZetlandDKArticle", R"RE(https?://www\.zetland\.dk/\w+/(?P<id>(?P<story_id>\w{8})-(?P<uploader_id>\w{8})-(?:\w{5})))RE")
    auto [named, groups] = match_valid_url(url);
    std::string display_id = named.count("id") ? named["id"] : "";
    std::string uploader_id = named.count("uploader_id") ? named["uploader_id"] : "";
    auto webpage = ctx.webpage(url, display_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", display_id);
    Value nextjs = search_nextjs_data(*webpage, display_id, true, std::nullopt, ctx.warn);
    const Value* page_props = nullptr;
    if (const Value* props = jget(nextjs, "props")) page_props = jget(*props, "pageProps");
    Value pp = page_props ? *page_props : Value::object({});
    const Value* story_data = nullptr;
    {
        const Value* is = jget(pp, "initialState");
        const Value* consume = is ? jget(*is, "consume") : nullptr;
        const Value* story = consume ? jget(*consume, "story") : nullptr;
        if (story) story_data = jget(*story, "story");
    }
    Value story_v = story_data ? *story_data : Value::object({});
    Value formats = Value::array({});
    {
        const Value* sc = jget(story_v, "story_content");
        const Value* meta = sc ? jget(*sc, "meta") : nullptr;
        const Value* audio = meta ? jget(*meta, "audioFiles") : nullptr;
        if (audio && audio->is_array()) {
            for (const auto& au : audio->as_array()) {
                if (au.is_string() && url_or_none(au.as_string())) {
                    formats.as_array().push_back(Value::object({
                        {"url", Value(au.as_string())}, {"vcodec", Value("none")}}));
                }
            }
        }
    }
    Value d1 = Value::object({
        {"id", Value(display_id)},
        {"formats", formats},
        {"uploader_id", Value(uploader_id)},
    });
    // Story traverse.
    Value d2 = Value::object({});
    {
        const Value* sc = jget(story_v, "story_content");
        const Value* content = sc ? jget(*sc, "content") : nullptr;
        auto t = content ? jstr(*content, "title") : std::nullopt;
        if (!t) t = jstr(story_v, "title");
        if (t) d2.set("title", Value(*t));
        const Value* sharer = jget(story_v, "sharer");
        if (sharer) {
            auto sn = jstr(*sharer, "name");
            if (sn) d2.set("uploader", Value(*sn));
            auto sid = jstr(*sharer, "sharer_id");
            if (sid) d2.set("uploader_id", Value(*sid));
        }
        auto sd = content ? jstr(*content, "socialDescription") : std::nullopt;
        if (sd) d2.set("description", Value(*sd));
        const Value* meta = sc ? jget(*sc, "meta") : nullptr;
        if (meta) {
            auto sid = jstr(*meta, "seriesId");
            if (sid) d2.set("series_id", Value(*sid));
        }
        auto pub = jstr(story_v, "published_at");
        if (pub) d2.set("release_timestamp", ll_or_null(unified_timestamp(*pub)));
        auto rev = jstr(story_v, "revised_at");
        if (rev) d2.set("modified_timestamp", ll_or_null(unified_timestamp(*rev)));
    }
    // metaInfo traverse.
    Value d3 = Value::object({});
    {
        const Value* meta_info = jget(pp, "metaInfo");
        if (meta_info) {
            const Value* meta = jget(*meta_info, "meta");
            const Value* ld = jget(*meta_info, "ld");
            const Value* og = jget(*meta_info, "og");
            auto pick = [](std::vector<std::optional<std::string>> cands) -> std::optional<std::string> {
                for (auto& c : cands) if (c && !c->empty()) return c;
                return std::nullopt;
            };
            auto t = pick({meta ? jstr(*meta, "title") : std::nullopt,
                           ld ? jstr(*ld, "headline") : std::nullopt,
                           og ? jstr(*og, "og:title") : std::nullopt,
                           og ? jstr(*og, "twitter:title") : std::nullopt});
            if (t) d3.set("title", Value(*t));
            auto d = pick({meta ? jstr(*meta, "description") : std::nullopt,
                           ld ? jstr(*ld, "description") : std::nullopt,
                           og ? jstr(*og, "og:description") : std::nullopt,
                           og ? jstr(*og, "twitter:description") : std::nullopt});
            if (d) d3.set("description", Value(*d));
            auto u = pick({meta ? jstr(*meta, "author") : std::nullopt,
                           ld ? [&]() -> std::optional<std::string> {
                               const Value* a = jget(*ld, "author");
                               return a ? jstr(*a, "name") : std::nullopt;
                           }() : std::nullopt});
            if (u) d3.set("uploader", Value(*u));
            if (ld) {
                const Value* a = jget(*ld, "author");
                auto uu = a ? jstr(*a, "url") : std::nullopt;
                if (uu && url_or_none(*uu)) d3.set("uploader_url", Value(*uu));
                auto th = pick({jstr(*ld, "image"),
                                og ? jstr(*og, "og:image") : std::nullopt,
                                og ? jstr(*og, "twitter:image") : std::nullopt});
                if (th && url_or_none(*th)) d3.set("thumbnail", Value(*th));
                auto mt = jstr(*ld, "dateModified");
                if (mt) d3.set("modified_timestamp", ll_or_null(unified_timestamp(*mt)));
                auto rp = jstr(*ld, "datePublished");
                if (rp) d3.set("release_timestamp", ll_or_null(unified_timestamp(*rp)));
                auto cr = jstr(*ld, "dateCreated");
                if (cr) d3.set("timestamp", ll_or_null(unified_timestamp(*cr)));
            }
        }
    }
    // HTML meta fallback.
    Value d4 = Value::object({});
    {
        auto t = html_search_meta({"title", "og:title", "twitter:title"}, *webpage, std::nullopt, nonfatal_opts(ctx));
        if (t) d4.set("title", Value(*t));
        auto d = html_search_meta({"description", "og:description", "twitter:description"}, *webpage, std::nullopt, nonfatal_opts(ctx));
        if (d) d4.set("description", Value(*d));
        auto th = html_search_meta({"og:image", "twitter:image"}, *webpage, std::nullopt, nonfatal_opts(ctx));
        if (th) d4.set("thumbnail", Value(*th));
        auto u = html_search_meta({"author"}, *webpage, std::nullopt, nonfatal_opts(ctx));
        if (u) d4.set("uploader", Value(*u));
        auto rp = html_search_meta({"article:published_time"}, *webpage, std::nullopt, nonfatal_opts(ctx));
        if (rp) d4.set("release_timestamp", ll_or_null(unified_timestamp(*rp)));
    }
    Value ld = search_json_ld(*webpage, display_id, false);
    Value out = merge_first(merge_first(merge_first(merge_first(d1, d2), d3), d4), ld);
    return out;
IE_END

// ---- zhihu.py: ZhihuIE ----
IE_CLASS(ZhihuIE, "Zhihu", R"RE(https?://(?:www\.)?zhihu\.com/zvideo/(?P<id>[0-9]+))RE")
    auto video_id = match_id(url);
    auto zvideo = ctx.json("https://www.zhihu.com/api/v4/zvideos/" + video_id.value_or(""), video_id);
    if (!zvideo) throw ExtractorError("Unable to download video JSON", false, "", video_id);
    const Value* video = jget(*zvideo, "video");
    Value video_v = video ? *video : Value::object({});
    Value formats = Value::array({});
    const Value* playlist = jget(video_v, "playlist");
    if (playlist && playlist->is_object()) {
        for (const auto& kv : playlist->as_object()) {
            auto play_url = jstr(kv.second, "url");
            if (!play_url) play_url = jstr(kv.second, "play_url");
            if (!play_url) continue;
            Value f = Value::object({
                {"asr", ll_or_null(jint_opt(jget(kv.second, "sample_rate")))},
                {"filesize", ll_or_null(jint_opt(jget(kv.second, "size")))},
                {"format_id", Value(kv.first)},
                {"fps", ll_or_null(jint_opt(jget(kv.second, "fps")))},
                {"height", ll_or_null(jint_opt(jget(kv.second, "height")))},
                {"tbr", num_or_null(fnum_opt(jget(kv.second, "bitrate")))},
                {"url", Value(*play_url)},
                {"width", ll_or_null(jint_opt(jget(kv.second, "width")))},
            });
            formats.as_array().push_back(f);
        }
    }
    const Value* author = jget(*zvideo, "author");
    Value author_v = author ? *author : Value::object({});
    auto url_token = jstr(author_v, "url_token");
    Value info = Value::object({
        {"id", Value(video_id.value_or(""))},
        {"title", jval_or_null(jget(*zvideo, "title"))},
        {"formats", formats},
        {"thumbnail", jval_or_null(jget(video_v, "thumbnail"))},
        {"uploader", jval_or_null(jget(author_v, "name"))},
        {"timestamp", ll_or_null(jint_opt(jget(*zvideo, "published_at")))},
        {"uploader_id", jval_or_null(jget(author_v, "id"))},
        {"duration", num_or_null(fnum_opt(jget(video_v, "duration")))},
        {"view_count", ll_or_null(jint_opt(jget(*zvideo, "play_count")))},
        {"like_count", ll_or_null(jint_opt(jget(*zvideo, "liked_count")))},
        {"comment_count", ll_or_null(jint_opt(jget(*zvideo, "comment_count")))},
    });
    if (!jget(video_v, "thumbnail")) {
        auto img = jstr(*zvideo, "image_url");
        if (img) info.set("thumbnail", Value(*img));
    }
    if (url_token) info.set("uploader_url", Value("https://www.zhihu.com/people/" + *url_token));
    return info;
IE_END

std::optional<long long> zoom_clips_created(const Value* v) {
    if (!v) return std::nullopt;
    return int_or_none(*v, 1000);
}

// ---- zoom.py: ZoomIE / ZoomClipsIE ----
// NOTE: the passcode form flow (_get_real_webpage) is skipped: the
// injected fetcher has no interactive password input.
IE_CLASS(ZoomIE, "Zoom", R"RE((?P<base_url>https?://(?:[^.]+\.)?zoom\.us/)rec(?:ording)?/(?P<type>play|share)/(?P<id>[\w.-]+))RE")
    auto [named, groups] = match_valid_url(url);
    std::string base_url = named.count("base_url") ? named["base_url"] : "";
    std::string url_type = named.count("type") ? named["type"] : "";
    std::string video_id = named.count("id") ? named["id"] : "";
    std::map<std::string, std::string> query;
    std::map<std::string, std::string> start_params;
    {
        auto qs = parse_qs(url);
        auto st = qs.get("startTime");
        if (st && !st->empty()) start_params["startTime"] = st->back();
    }
    std::string play_url = url;
    if (url_type == "share") {
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
        Value page_data = search_json(R"RE(window\.__data__\s*=)RE", *webpage, "data", video_id,
                                      "", R"({(?s:.+)})", true, std::nullopt,
                                      [](const std::string& s) { return js_to_json(s); }, ctx.warn);
        auto meeting_id = jstr(page_data, "meetingId");
        if (!meeting_id) throw ExtractorError("Unable to extract meeting ID", false, "", video_id);
        auto share_info = ctx.json(base_url + "nws/recording/1.0/play/share-info/" + *meeting_id, video_id);
        if (!share_info) throw ExtractorError("Unable to download share info JSON", false, "", video_id);
        const Value* result = jget(*share_info, "result");
        auto redirect = result ? jstr(*result, "redirectUrl") : std::nullopt;
        if (!redirect) throw ExtractorError("Unable to extract redirect URL", false, "", video_id);
        play_url = update_url_query(urljoin(base_url, *redirect).value_or(*redirect), {});
        // start_params are kept (update_url_query with start_params):
        if (!start_params.empty()) {
            std::map<std::string, std::vector<std::string>> qp;
            for (const auto& kv : start_params) qp[kv.first] = {kv.second};
            play_url = update_url_query(play_url, qp);
        }
        query["continueMode"] = "true";
    }
    auto webpage = ctx.webpage(play_url, video_id);
    if (!webpage) throw ExtractorError("Unable to download webpage", false, "", video_id);
    Value page_data = search_json(R"RE(window\.__data__\s*=)RE", *webpage, "data", video_id,
                                  "", R"({(?s:.+)})", true, std::nullopt,
                                  [](const std::string& s) { return js_to_json(s); }, ctx.warn);
    auto file_id = jstr(page_data, "fileId");
    if (!file_id || file_id->empty()) throw ExtractorError("Unable to extract file ID", false, "", video_id);
    for (const auto& kv : start_params) query[kv.first] = kv.second;
    auto info_json = ctx.json(base_url + "nws/recording/1.0/play/info/" + *file_id, video_id,
                              true, std::nullopt, query);
    if (!info_json) throw ExtractorError("Unable to download play info JSON", false, "", video_id);
    const Value* data = jget(*info_json, "result");
    if (!data) throw ExtractorError("Unable to extract play info", false, "", video_id);
    Value subtitles = Value::object({});
    for (const char* t : {"transcript", "cc", "chapter"}) {
        auto u = jstr(*data, std::string(t) + "Url");
        if (u) {
            subtitles.set(t, Value::array({Value::object({
                {"url", Value(urljoin(base_url, *u).value_or(*u))}, {"ext", Value("vtt")}})}));
        }
    }
    Value formats = Value::array({});
    auto view_url = jstr(*data, "viewMp4Url");
    if (view_url) {
        const Value* vr = jget(*data, "viewResolvtions");
        std::optional<long long> fsize;
        const Value* rec = jget(*data, "recording");
        if (rec) {
            auto mb = jstr(*rec, "fileSizeInMB");
            if (mb) fsize = parse_filesize(*mb);
        }
        Value f = Value::object({
            {"format_note", Value("Camera stream")},
            {"url", Value(*view_url)},
            {"width", vr && vr->is_array() && vr->as_array().size() > 0
                        ? ll_or_null(jint_opt(&vr->as_array()[0])) : Value()},
            {"height", vr && vr->is_array() && vr->as_array().size() > 1
                         ? ll_or_null(jint_opt(&vr->as_array()[1])) : Value()},
            {"format_id", Value("view")},
            {"ext", Value("mp4")},
            {"filesize_approx", ll_or_null(fsize)},
            {"preference", Value(0.0)},
        });
        formats.as_array().push_back(f);
    }
    auto share_url = jstr(*data, "shareMp4Url");
    if (share_url) {
        const Value* sr = jget(*data, "shareResolvtions");
        Value f = Value::object({
            {"format_note", Value("Screen share stream")},
            {"url", Value(*share_url)},
            {"width", sr && sr->is_array() && sr->as_array().size() > 0
                        ? ll_or_null(jint_opt(&sr->as_array()[0])) : Value()},
            {"height", sr && sr->is_array() && sr->as_array().size() > 1
                         ? ll_or_null(jint_opt(&sr->as_array()[1])) : Value()},
            {"format_id", Value("share")},
            {"ext", Value("mp4")},
            {"preference", Value(-1.0)},
        });
        formats.as_array().push_back(f);
    }
    auto vws_url = jstr(*data, "viewMp4WithshareUrl");
    if (vws_url) {
        Value f = Value::object({
            {"format_note", Value("Screen share with camera")},
            {"url", Value(*vws_url)},
            {"format_id", Value("view_with_share")},
            {"ext", Value("mp4")},
            {"preference", Value(1.0)},
        });
        auto m = rx_group_idx_opt(ctx, {R"RE(_(\d+x\d+)\.mp4)RE"}, url_basename(*vws_url), "resolution", 1);
        if (m) {
            auto res = parse_resolution(*m);
            auto w = res.find("width");
            auto h = res.find("height");
            if (w != res.end()) f.set("width", Value(static_cast<double>(w->second)));
            if (h != res.end()) f.set("height", Value(static_cast<double>(h->second)));
        }
        formats.as_array().push_back(f);
    }
    std::optional<std::string> title;
    const Value* meet = jget(*data, "meet");
    if (meet) title = jstr(*meet, "topic");
    return Value::object({
        {"id", Value(video_id)},
        {"title", str_or_null(title)},
        {"duration", ll_or_null(jint_opt(jget(*data, "duration")))},
        {"subtitles", subtitles},
        {"formats", formats},
        {"http_headers", Value::object({{"Referer", Value(base_url)}})},
    });
IE_END

IE_CLASS(ZoomClipsIE, "ZoomClips", R"RE(https?://(?:[^.]+\.)?zoom\.us/clips/share/(?P<id>[\w.-]+))RE")
    auto clip_id = match_id(url);
    // NOTE: the API response sets cloudfront cookies needed for the
    // m3u8 format; the injected fetcher has no cookie handling.
    auto j = ctx.json("https://zoomclips.zoom.us/nws/marvel/2.0/clips/share/" + clip_id.value_or(""), clip_id);
    if (!j) throw ExtractorError("Unable to download share info JSON", false, "", clip_id);
    const Value* result = jget(*j, "result");
    if (!result) throw ExtractorError("Unable to extract result", false, "", clip_id);
    const Value* media_info = jget(*result, "mediaInfo");
    if (!media_info) throw ExtractorError("Unable to extract media info", false, "", clip_id);
    Value formats = Value::array({});
    auto play_url = jstr(*media_info, "playUrl");
    if (play_url) {
        formats.as_array().push_back(Value::object({
            {"url", Value(*play_url)}, {"protocol", Value("m3u8_native")}, {"ext", Value("mp4")}}));
    }
    const Value* stats = jget(*result, "statisticsInfo");
    return Value::object({
        {"id", Value(clip_id.value_or(""))},
        {"title", jval_or_null(jget(*media_info, "mediaTopic"))},
        {"uploader", jval_or_null(jget(*media_info, "ownerName"))},
        {"release_timestamp", ll_or_null(zoom_clips_created(jget(*media_info, "createdTime")))},
        {"duration", ll_or_null(jint_opt(jget(*media_info, "mediaDuration")))},
        {"view_count", stats ? ll_or_null(jint_opt(jget(*stats, "count"))) : Value()},
        {"formats", formats},
    });
IE_END

// ---- zype.py: ZypeIE ----
// NOTE: the string-body branch (uplynk / verizon-media sources) is
// not ported; only the dict-body branch is implemented.
IE_CLASS(ZypeIE, "Zype", R"RE(https?://player\.zype\.com/embed/(?P<id>[\da-fA-F]+)\.(?:js|json|html)\?.*?(?:access_token|(?:ap[ip]|player)_key)=[^&]+)RE")
    auto video_id = match_id(url);
    std::string json_url = url;
    {
        // re.sub(r'\.(?:js|html)\?', '.json?', url)
        static const std::regex re(R"RE(\.(?:js|html)\?)RE");
        json_url = std::regex_replace(url, re, ".json?");
    }
    auto resp_json = ctx.json(json_url, video_id);
    if (!resp_json) throw ExtractorError("Unable to download video JSON", false, "", video_id);
    const Value* response = jget(*resp_json, "response");
    if (!response) throw ExtractorError("Unable to extract response", false, "", video_id);
    const Value* body = jget(*response, "body");
    const Value* video = jget(*response, "video");
    if (!body || !video) throw ExtractorError("Unable to extract video data", false, "", video_id);
    Value formats = Value::array({});
    Value subtitles = Value::object({});
    if (body->is_object()) {
        const Value* outputs = jget(*body, "outputs");
        if (outputs && outputs->is_array()) {
            for (const auto& output : outputs->as_array()) {
                auto ourl = jstr(output, "url");
                if (!ourl) continue;
                auto name = jstr(output, "name");
                if (name && *name == "m3u8") {
                    M3u8Opts o;
                    o.entry_protocol = "m3u8_native";
                    o.m3u8_id = "hls";
                    o.fatal = false;
                    auto r = ctx.m3u8_formats_and_subtitles(*ourl, video_id, o);
                    formats = Value::array({});
                    for (const auto& f : r.first) formats.as_array().push_back(f);
                    subtitles = r.second;
                } else {
                    Value f = Value::object({
                        {"format_id", str_or_null(name)},
                        {"tbr", ll_or_null(jint_opt(jget(output, "bitrate")))},
                        {"url", Value(*ourl)},
                    });
                    if (name && (*name == "m4a" || *name == "mp3")) {
                        f.set("vcodec", Value("none"));
                    } else {
                        f.set("height", ll_or_null(jint_opt(jget(output, "height"))));
                        f.set("width", ll_or_null(jint_opt(jget(output, "width"))));
                    }
                    formats.as_array().push_back(f);
                }
            }
        }
        const Value* text_tracks = jget(*body, "subtitles");
        if (text_tracks && text_tracks->is_array()) {
            for (const auto& tt : text_tracks->as_array()) {
                auto tt_url = jstr(tt, "file");
                if (!tt_url) tt_url = jstr(tt, "src");
                if (!tt_url) continue;
                std::string label = jstr(tt, "label").value_or("English");
                Value* arr = subtitles.find(label);
                if (!arr) {
                    subtitles.set(label, Value::array({}));
                    arr = subtitles.find(label);
                }
                arr->as_array().push_back(Value::object({{"url", Value(*tt_url)}}));
            }
        }
    } else {
        throw ExtractorError("String-body Zype embeds are not supported", false, "", video_id);
    }
    Value thumbnails = Value::array({});
    const Value* thumbs = jget(*video, "thumbnails");
    if (thumbs && thumbs->is_array()) {
        for (const auto& th : thumbs->as_array()) {
            auto tu = jstr(th, "url");
            if (!tu) continue;
            thumbnails.as_array().push_back(Value::object({
                {"url", Value(*tu)},
                {"width", ll_or_null(jint_opt(jget(th, "width")))},
                {"height", ll_or_null(jint_opt(jget(th, "height")))},
            }));
        }
    }
    auto desc = jstr(*video, "description");
    if (!desc) desc = jstr(*video, "ott_description");
    if (!desc) desc = jstr(*video, "short_description");
    auto pub = jstr(*video, "published_at");
    return Value::object({
        {"id", Value(video_id.value_or(""))},
        {"display_id", jval_or_null(jget(*video, "friendly_title"))},
        {"title", jval_or_null(jget(*video, "title"))},
        {"thumbnails", thumbnails},
        {"description", str_or_null(desc)},
        {"timestamp", pub ? ll_or_null(parse_iso8601(*pub)) : Value()},
        {"duration", ll_or_null(jint_opt(jget(*video, "duration")))},
        {"view_count", ll_or_null(jint_opt(jget(*video, "request_count")))},
        {"average_rating", ll_or_null(jint_opt(jget(*video, "rating")))},
        {"season_number", ll_or_null(jint_opt(jget(*video, "season")))},
        {"episode_number", ll_or_null(jint_opt(jget(*video, "episode")))},
        {"formats", formats},
        {"subtitles", subtitles},
    });
IE_END

void register_group16_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out) {
    out.push_back(std::make_shared<XiaoHongShuIE>());
    out.push_back(std::make_shared<XinpianchangIE>());
    out.push_back(std::make_shared<XMinusIE>());
    out.push_back(std::make_shared<XNXXIE>());
    out.push_back(std::make_shared<XXXYMoviesIE>());
    out.push_back(std::make_shared<XboxClipsIE>());
    out.push_back(std::make_shared<XVideosIE>());
    out.push_back(std::make_shared<XVideosQuickiesIE>());
    out.push_back(std::make_shared<XimalayaIE>());
    out.push_back(std::make_shared<XimalayaAlbumIE>());
    out.push_back(std::make_shared<YapFilesIE>());
    out.push_back(std::make_shared<YfanefaIE>());
    out.push_back(std::make_shared<YahooIE>());
    out.push_back(std::make_shared<YahooJapanNewsIE>());
    out.push_back(std::make_shared<YandexDiskIE>());
    out.push_back(std::make_shared<YandexVideoIE>());
    out.push_back(std::make_shared<YandexVideoPreviewIE>());
    out.push_back(std::make_shared<ZenYandexIE>());
    out.push_back(std::make_shared<ZenYandexChannelIE>());
    out.push_back(std::make_shared<YappyIE>());
    out.push_back(std::make_shared<YappyProfileIE>());
    out.push_back(std::make_shared<YleAreenaIE>());
    out.push_back(std::make_shared<YouJizzIE>());
    out.push_back(std::make_shared<YouNowChannelIE>());
    out.push_back(std::make_shared<YouNowMomentIE>());
    out.push_back(std::make_shared<YouNowLiveIE>());
    out.push_back(std::make_shared<YouPornIE>());
    out.push_back(std::make_shared<YouPornCategoryIE>());
    out.push_back(std::make_shared<YouPornChannelIE>());
    out.push_back(std::make_shared<YouPornCollectionIE>());
    out.push_back(std::make_shared<YouPornTagIE>());
    out.push_back(std::make_shared<YouPornStarIE>());
    out.push_back(std::make_shared<YouPornVideosIE>());
    out.push_back(std::make_shared<ZaikoIE>());
    out.push_back(std::make_shared<ZaikoETicketIE>());
    out.push_back(std::make_shared<ZapiksIE>());
    out.push_back(std::make_shared<ZeeNewsIE>());
    out.push_back(std::make_shared<ZenPornIE>());
    out.push_back(std::make_shared<ZetlandDKArticleIE>());
    out.push_back(std::make_shared<ZhihuIE>());
    out.push_back(std::make_shared<ZoomIE>());
    out.push_back(std::make_shared<ZoomClipsIE>());
    out.push_back(std::make_shared<ZypeIE>());
}

}  // namespace ytdlp
