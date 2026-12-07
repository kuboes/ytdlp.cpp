// Site extractors, group 14: udemy .. vidio (small/simple,
// dependency-light). See extractor_base.hpp /
// extractors_group1.hpp for the conventions.
// Deferred from this range (heavy auth bases, unported):
//   VH1 (MTVServicesBaseIE: JWT auth suite + AdobePass MVPD flow),
//   USANetwork (NBCIE/ThePlatformBaseIE).
// Deviations from Python are noted at each extractor.
#include "extractors_group14.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <map>
#include <regex>
#include <set>
#include <string>

#include <openssl/sha.h>

#include "aes.hpp"
#include "cookies.hpp"
#include "extractor_common.hpp"
#include "extractor_manifests.hpp"
#include "extractor_net.hpp"
#include "iso639_map.hpp"
#include "pp_metadataparser.hpp"  // PyRegex (subn)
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
        R"(<(?:[0-9A-Za-z-]+?)?iframe[^>]+?src=([\"'])(?P<url>(?:https?:)?//(?:www\.)?youtube(?:-nocookie)?\.com/(?:embed|v|p)/[0-9A-Za-z_-]{11}.*?)\1)",
        webpage);
    if (!rows.empty() && rows[0].size() > 1) {
        // findall_regex returns groups 0..n; the named group is the last one.
        return rows[0].back();
    }
    return std::nullopt;
}
// Python's ViceIE._extract_url: first vice.com embed iframe on the page.
std::optional<std::string> vice_embed_url(const std::string& webpage) {
    auto rows = findall_regex(
        R"(<iframe\b[^>]+?src=[\"'](?P<url>(?:https?:)?//video\.vice\.com/[^/]+/embed/[\da-f]{24})[\"'])",
        webpage);
    if (!rows.empty() && !rows[0].empty()) return rows[0].back();
    return std::nullopt;
}

std::string value_to_string(const Value& v) {
    if (v.is_string()) return v.as_string();
    if (v.is_number()) return std::to_string(static_cast<long long>(v.as_number()));
    if (v.is_bool()) return v.as_bool() ? "true" : "false";
    return "";
}

// Python make_archive_id: f'{ie_key.lower()} {video_id}'.
std::string archive_id(const std::string& ie_key, const std::string& video_id) {
    std::string k = ie_key;
    std::transform(k.begin(), k.end(), k.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return k + " " + video_id;
}

// Later dict wins (Python's {**a, **b}); nulls in b do not overwrite.
Value merge_over(const Value& a, const Value& b) {
    Value out = a.deep_copy();
    if (!b.is_object()) return out;
    if (!out.is_object()) out = Value::object({});
    for (const auto& [k, v] : b.as_object()) {
        if (!v.is_null()) out.set(k, v);
    }
    return out;
}

// hashlib.sha512(data).hexdigest().
std::string sha512_hex(const std::string& data) {
    unsigned char digest[SHA512_DIGEST_LENGTH];
    SHA512(reinterpret_cast<const unsigned char*>(data.data()), data.size(), digest);
    static const char* hex = "0123456789abcdef";
    std::string out;
    out.reserve(2 * SHA512_DIGEST_LENGTH);
    for (unsigned char b : digest) {
        out += hex[b >> 4];
        out += hex[b & 15];
    }
    return out;
}

// Python's qualities(): index of qid in the list, or -1.
int quality_of(const std::vector<std::string>& ids, const std::string& qid) {
    return qualities_quality(ids, qid);
}

// Python: _search_json_ld's merge of a JSON-LD dict into the info dict
// (only present fields are set; see group13's copy of the helpers).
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

}  // namespace


// ---- UdemyIE ----
// Python: lecture API + download/stream urls + view_html sources +
// captions; login/enrol flow is not ported (no auth in this context:
// _perform_login / _enroll_course are skipped; a 403 from the lecture
// API surfaces as a plain ExtractorError instead of the enrol retry).
// _download_json's Udemy headers (X-Udemy-*) need the cookiejar, which
// the injected fetcher does not expose, so they are not sent.

class UdemyIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Udemy"; }
    std::string valid_url() const override {
        return R"(https?://(?:[^/]+\.)?udemy\.com/(?:[^#]+\#/lecture/|lecture/view/?\?lectureId=|[^/]+/learn/v4/t/lecture/)(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string lecture_id = match_id(url).value_or("");
        // smuggled course_id (from UdemyCourseIE) or None.
        std::string course_id;
        {
            auto [clean, smuggled] = unsmuggle_url(url, std::nullopt);
            (void)clean;
            if (smuggled) {
                if (const Value* c = jget(*smuggled, "course_id"))
                    course_id = value_to_string(*c);
            }
        }
        std::optional<std::string> webpage;
        if (course_id.empty()) {
            webpage = ctx.webpage(url, lecture_id);
            if (!webpage) throw ExtractorError("Unable to download webpage");
            auto course_json = parse_json_ie(
                unescape_html(rx_opt(ctx, {R"(ng-init=[\"'].*\bcourse=(\{.+?\})[;\"'])"}, *webpage, "course").value_or("{}")),
                lecture_id, nullptr, false);
            if (course_json && course_json->is_object()) {
                if (auto id = jstr_or_num(*course_json, "id")) course_id = *id;
            }
            if (course_id.empty()) {
                auto cid = rx_opt(ctx, {R"(data-course-id=[\"'](\d+))", R"(&quot;courseId&quot;\s*:\s*(\d+))"},
                                  *webpage, "course id");
                if (!cid) throw RegexNotFoundError("Unable to extract course id");
                course_id = *cid;
            }
        }
        std::map<std::string, std::string> q = {
            {"fields[lecture]", "title,description,view_html,asset"},
            {"fields[asset]", "asset_type,stream_url,thumbnail_url,download_urls,stream_urls,captions,data,course_is_drmed"},
        };
        auto lecture = ctx.json(
            "https://www.udemy.com/api-2.0/users/me/subscribed-courses/" + course_id +
                "/lectures/" + lecture_id + "?",
            lecture_id, true, std::string("Downloading lecture JSON"), q);
        if (!lecture) throw ExtractorError("Unable to download lecture JSON");
        std::string title = jstr(*lecture, "title").value_or("");
        auto description = jstr(*lecture, "description");
        const Value* asset = jget(*lecture, "asset");
        if (!asset) throw ExtractorError("No asset in lecture JSON");
        std::string asset_type = jstr(*asset, "asset_type").value_or(jstr(*asset, "assetType").value_or(""));
        if (asset_type != "Video")
            throw ExtractorError("Lecture " + lecture_id + " is not a video", true);
        std::string stream_url = jstr(*asset, "stream_url").value_or(jstr(*asset, "streamUrl").value_or(""));
        if (!stream_url.empty()) {
            auto yt = rx_opt(ctx, {R"((https?://www\.youtube\.com/watch\?v=.*))"}, stream_url, "youtube URL");
            if (yt) return url_result(*yt, "Youtube");
        }
        std::string video_id = jstr_or_num(*asset, "id").value_or("");
        auto thumbnail = jstr(*asset, "thumbnail_url").value_or(jstr(*asset, "thumbnailUrl").value_or(""));
        std::optional<double> duration;
        const Value* data = jget(*asset, "data");
        if (data && data->is_object()) duration = fnum_opt(jget(*data, "duration"));

        Value formats = Value::array({});
        Value subtitles = Value::object({});
        Value automatic_captions = Value::object({});
        const Value* outputs = data ? jget(*data, "outputs") : nullptr;
        auto extract_output_format = [&](const Value& src, const std::string& f_id) {
            Value f = Value::object({
                {"url", jval_or_null(jget(src, "url"))},
                {"format_id", Value((jstr_or_num(src, "height").value_or(f_id)) + "p")},
                {"width", ll_or_null(jint_opt(jget(src, "width")))},
                {"height", ll_or_null(jint_opt(jget(src, "height")))},
                {"vbr", ll_or_null(jint_opt(jget(src, "video_bitrate_in_kbps")))},
                {"vcodec", str_or_null(jstr(src, "video_codec"))},
                {"fps", ll_or_null(jint_opt(jget(src, "frame_rate")))},
                {"abr", ll_or_null(jint_opt(jget(src, "audio_bitrate_in_kbps")))},
                {"acodec", str_or_null(jstr(src, "audio_codec"))},
                {"asr", ll_or_null(jint_opt(jget(src, "audio_sample_rate")))},
                {"tbr", ll_or_null(jint_opt(jget(src, "total_bitrate_in_kbps")))},
                {"filesize", ll_or_null(jint_opt(jget(src, "file_size_in_bytes")))},
            });
            return f;
        };
        auto add_output_meta = [&](Value f, const std::string& key) {
            if (outputs && outputs->is_object()) {
                if (const Value* out = jget(*outputs, key)) {
                    if (out->is_object()) {
                        Value meta = extract_output_format(*out, key);
                        for (const auto& [k, v] : meta.as_object()) f.set(k, v);
                    }
                }
            }
            return f;
        };
        std::function<void(const Value&)> extract_formats = [&](const Value& source_list) {
            if (!source_list.is_array()) return;
            for (const Value& source : source_list.as_array()) {
                if (!source.is_object()) continue;
                auto video_url = url_or_none(jstr(source, "file").value_or(jstr(source, "src").value_or("")));
                if (!video_url) continue;
                std::string type = jstr(source, "type").value_or("");
                if (type == "application/x-mpegURL" || determine_ext(*video_url) == "m3u8") {
                    M3u8Opts o;
                    o.ext = "mp4";
                    o.entry_protocol = "m3u8_native";
                    o.m3u8_id = "hls";
                    o.fatal = false;
                    auto fmts = ctx.m3u8_formats(*video_url, video_id, o);
                    for (auto& f : fmts) formats.as_array().push_back(f);
                    continue;
                }
                auto format_id = jstr(source, "label");
                Value f = Value::object({
                    {"url", Value(*video_url)},
                    {"format_id", Value(format_id ? *format_id + "p" : "")},
                    {"height", ll_or_null(jint_opt(jget(source, "label")))},
                });
                // Python: int_or_none(format_id) for the height; label is
                // a string like "720", so re-parse it as an int here.
                if (format_id) {
                    if (auto h = int_or_none(Value(*format_id))) f.set("height", Value(static_cast<double>(*h)));
                    f = add_output_meta(f, *format_id);
                }
                formats.as_array().push_back(f);
            }
        };
        auto extract_subtitles = [&](const Value& track_list, bool is_data_tracks) {
            if (!track_list.is_array()) return;
            for (const Value& track : track_list.as_array()) {
                if (!track.is_object()) continue;
                if (is_data_tracks && jstr(track, "kind") != "captions") continue;
                auto src = url_or_none(jstr(track, "src").value_or(""));
                if (!src) continue;
                std::string lang = jstr(track, "language").value_or(
                    jstr(track, "srclang").value_or(jstr(track, "label").value_or("")));
                bool auto_gen = jget(track, "autogenerated") && jget(track, "autogenerated")->is_bool() &&
                                jget(track, "autogenerated")->as_bool();
                Value& dest = auto_gen ? automatic_captions : subtitles;
                Value arr = dest.find(lang) ? *dest.find(lang) : Value::array({});
                arr.as_array().push_back(Value::object({{"url", Value(*src)}}));
                dest.set(lang, arr);
            }
        };
        for (const char* kind : {"download", "stream"}) {
            const Value* urls = jget(*asset, std::string(kind) + "_urls");
            if (urls && urls->is_object()) {
                if (const Value* v = jget(*urls, "Video")) extract_formats(*v);
            }
        }
        if (const Value* captions = jget(*asset, "captions")) {
            if (captions->is_array()) {
                for (const Value& cc : captions->as_array()) {
                    if (!cc.is_object()) continue;
                    auto cc_url = url_or_none(jstr(cc, "url").value_or(""));
                    if (!cc_url) continue;
                    std::string lang = "en";
                    if (const Value* loc = jget(cc, "locale")) {
                        if (auto l = jstr(*loc, "locale")) lang = *l;
                    }
                    bool auto_gen = jstr(cc, "source") == "auto";
                    Value& dest = auto_gen ? automatic_captions : subtitles;
                    Value arr = dest.find(lang) ? *dest.find(lang) : Value::array({});
                    arr.as_array().push_back(Value::object({{"url", Value(*cc_url)}}));
                    dest.set(lang, arr);
                }
            }
        }
        if (auto view_html = jstr(*lecture, "view_html")) {
            std::set<std::string> seen;
            for (auto& m : findall_regex(R"(<source[^>]+>)", *view_html)) {
                if (m.empty()) continue;
                auto attrs = extract_attributes(m[0]);
                auto src = jstr(attrs, "src");
                if (!src) continue;
                auto res = jstr(attrs, "data-res");
                auto height = res ? int_or_none(Value(*res)) : std::nullopt;
                if (seen.count(*src)) continue;
                seen.insert(*src);
                if (jstr(attrs, "type") == "application/x-mpegURL" || determine_ext(*src) == "m3u8") {
                    M3u8Opts o;
                    o.ext = "mp4";
                    o.entry_protocol = "m3u8_native";
                    o.m3u8_id = "hls";
                    o.fatal = false;
                    auto fmts = ctx.m3u8_formats(*src, video_id, o);
                    for (auto& f : fmts) {
                        auto u = jstr(f, "url");
                        if (u) {
                            auto hm = findall_regex(R"(/hls_(\d{3,4})_(\d{2,})/)", *u);
                            if (!hm.empty() && hm[0].size() > 2) {
                                if (!jget(f, "height")) {
                                    if (auto h = int_or_none(Value(hm[0][1]))) f.set("height", Value(static_cast<double>(*h)));
                                }
                                if (!jget(f, "tbr")) {
                                    if (auto t = int_or_none(Value(hm[0][2]))) f.set("tbr", Value(static_cast<double>(*t)));
                                }
                            }
                        }
                        formats.as_array().push_back(f);
                    }
                } else {
                    Value f = Value::object({
                        {"url", Value(*src)},
                        {"format_id", Value(height ? std::to_string(*height) + "p" : "")},
                        {"height", height ? Value(static_cast<double>(*height)) : Value()},
                    });
                    formats.as_array().push_back(add_output_meta(f, res.value_or("")));
                }
            }
            auto setup_str = ctx.search_group(
                {R"(videojs-setup-data=([\"'])(?P<data>\{.+?\})\1)"}, *view_html, "setup data", "data",
                nonfatal_opts(ctx));
            auto setup = parse_json_ie(unescape_html(setup_str.value_or("{}")), video_id, nullptr, false);
            // The named group is the last one; fall back to the whole match.
            if (setup && setup->is_object()) {
                if (const Value* srcs = jget(*setup, "sources")) extract_formats(*srcs);
                if (!duration) duration = fnum_opt(jget(*setup, "duration"));
                if (const Value* tr = jget(*setup, "tracks")) extract_subtitles(*tr, true);
            }
            if (subtitles.as_object().empty() && automatic_captions.as_object().empty()) {
                auto tt_str = ctx.search_group(
                    {R"(text-tracks=([\"'])(?P<data>\[.+?\])\1)"}, *view_html, "text tracks", "data",
                    nonfatal_opts(ctx));
                auto tt = parse_json_ie(
                    tt_str.value_or("{}"), video_id,
                    [](const std::string& s) { return js_to_json(unescape_html(s)); }, false);
                if (tt) extract_subtitles(*tt, true);
            }
        }
        if (formats.as_array().empty() && outputs && outputs->is_object()) {
            for (const auto& [fid, output] : outputs->as_object()) {
                if (!output.is_object()) continue;
                Value f = extract_output_format(output, fid);
                if (jget(f, "url") && !jget(f, "url")->is_null())
                    formats.as_array().push_back(f);
            }
        }
        if (formats.as_array().empty()) {
            if (const Value* drmed = jget(*asset, "course_is_drmed")) {
                if (drmed->is_bool() && drmed->as_bool() && ctx.warn)
                    ctx.warn(video_id + ": This video is DRM protected.");
            }
        }
        return Value::object({
            {"id", Value(video_id)},
            {"title", Value(title)},
            {"description", description ? Value(*description) : Value()},
            {"thumbnail", Value(thumbnail)},
            {"duration", duration ? Value(*duration) : Value()},
            {"formats", formats},
            {"subtitles", subtitles},
            {"automatic_captions", automatic_captions},
        });
    }
};

class UdemyCourseIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "UdemyCourse"; }
    std::string valid_url() const override {
        return R"(https?://(?:[^/]+\.)?udemy\.com/(?P<id>[^/?#&]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string course_path = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, course_path);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto course_json = parse_json_ie(
            unescape_html(rx_opt(ctx, {R"(ng-init=[\"'].*\bcourse=(\{.+?\})[;\"'])"}, *webpage, "course").value_or("{}")),
            course_path, nullptr, false);
        std::string course_id;
        std::optional<std::string> title;
        if (course_json && course_json->is_object()) {
            if (auto id = jstr_or_num(*course_json, "id")) course_id = *id;
            title = jstr(*course_json, "title");
        }
        if (course_id.empty()) {
            auto cid = rx_opt(ctx, {R"(data-course-id=[\"'](\d+))", R"(&quot;courseId&quot;\s*:\s*(\d+))"},
                              *webpage, "course id");
            if (!cid) throw RegexNotFoundError("Unable to extract course id");
            course_id = *cid;
        }
        // _enroll_course: a checkout link means the course is not free.
        auto checkout = rx_opt(ctx, {R"(href=([\"'])(?P<url>(?:https?://(?:www\.)?udemy\.com)?/(?:payment|cart)/checkout/.+?)\1)"},
                               *webpage, "checkout url");
        if (checkout)
            throw ExtractorError("Course " + course_id + " is not free. You have to pay for it before you can download.", true);
        std::map<std::string, std::string> q = {
            {"fields[chapter]", "title,object_index"},
            {"fields[lecture]", "title,asset"},
            {"page_size", "1000"},
        };
        auto response = ctx.json(
            "https://www.udemy.com/api-2.0/courses/" + course_id + "/cached-subscriber-curriculum-items",
            course_id, true, std::string("Downloading course curriculum"), q);
        if (!response) throw ExtractorError("Unable to download course curriculum");
        Value entries = Value::array({});
        std::optional<std::string> chapter;
        std::optional<long long> chapter_number;
        const Value* results = jget(*response, "results");
        if (results && results->is_array()) {
            for (const Value& entry : results->as_array()) {
                if (!entry.is_object()) continue;
                std::string clazz = jstr(entry, "_class").value_or("");
                if (clazz == "lecture") {
                    if (const Value* asset = jget(entry, "asset")) {
                        if (asset->is_object()) {
                            std::string at = jstr(*asset, "asset_type").value_or(jstr(*asset, "assetType").value_or(""));
                            if (at != "Video") continue;
                        }
                    }
                    auto lid = jstr_or_num(entry, "id");
                    if (!lid) continue;
                    Value e = url_result(
                        smuggle_url("https://www.udemy.com/" + course_path + "/learn/v4/t/lecture/" + *lid,
                                    Value::object({{"course_id", Value(course_id)}})),
                        "Udemy");
                    e.set("_type", Value("url_transparent"));
                    e.set("ie_key", Value("Udemy"));
                    if (auto t = jstr(entry, "title")) e.set("title", Value(*t));
                    if (chapter_number) e.set("chapter_number", Value(static_cast<double>(*chapter_number)));
                    if (chapter) e.set("chapter", Value(*chapter));
                    entries.as_array().push_back(e);
                } else if (clazz == "chapter") {
                    chapter_number = jint_opt(jget(entry, "object_index"));
                    chapter = jstr(entry, "title");
                }
            }
        }
        return playlist_result(entries, course_id, title);
    }
};

// ---- UDNEmbedIE ----

class UDNEmbedIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "UDNEmbed"; }
    std::string valid_url() const override {
        return R"(https?://video\.udn\.com/(?:embed|play)/news/(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto page = ctx.webpage(url, video_id);
        if (!page) throw ExtractorError("Unable to download webpage");
        auto options_str = rx_opt(ctx, {R"(var\s+options\s*=\s*([^;]+);)"}, *page, "options");
        if (!options_str) throw RegexNotFoundError("Unable to extract options");
        auto options = parse_json_ie(js_to_json(*options_str), video_id, nullptr, false);
        if (!options) options = Value::object({});
        Value video_urls;
        std::string title;
        std::optional<std::string> poster;
        if (options->is_object() && !options->as_object().empty()) {
            if (const Value* v = jget(*options, "video")) video_urls = *v;
            title = jstr(*options, "title").value_or("");
            poster = jstr(*options, "poster");
        } else {
            auto video_str = rx_opt(ctx, {R"(\"video\"\s*:\s*(\{.+?\})\s*,)"}, js_to_json(*options_str), "video urls");
            if (!video_str) throw RegexNotFoundError("Unable to extract video urls");
            auto parsed = parse_json_ie(*video_str, video_id);
            if (parsed) video_urls = *parsed;
            title = rx_opt(ctx, {R"(title\s*:\s*'(.+?)'\s*,)"}, *options_str, "title").value_or("");
            poster = rx_opt(ctx, {R"(poster\s*:\s*'(.+?)'\s*,)"}, *options_str, "poster");
        }
        if (const Value* yt = jget(video_urls, "youtube")) {
            if (yt->is_string() && !yt->as_string().empty())
                return url_result(yt->as_string(), "Youtube");
        }
        Value formats = Value::array({});
        if (video_urls.is_object()) {
            for (const auto& [video_type, api_url_v] : video_urls.as_object()) {
                if (!api_url_v.is_string() || api_url_v.as_string().empty()) continue;
                auto joined = urljoin(url, api_url_v.as_string());
                auto video_url = ctx.webpage(joined.value_or(api_url_v.as_string()), video_id);
                if (!video_url) continue;
                auto ext = determine_ext(*video_url);
                if (ext == "m3u8") {
                    M3u8Opts o;
                    o.ext = "mp4";
                    o.m3u8_id = "hls";
                    auto fmts = ctx.m3u8_formats(*video_url, video_id, o);
                    for (auto& f : fmts) formats.as_array().push_back(f);
                } else if (ext == "f4m") {
                    ManifestOpts mo;
                    mo.fatal = true;
                    auto fmts = ctx.f4m_formats(*video_url, video_id, mo);
                    for (auto& f : fmts) formats.as_array().push_back(f);
                } else {
                    Value f = Value::object({
                        {"url", Value(*video_url)},
                        {"format_id", Value("http-" + video_type)},
                    });
                    auto m = findall_regex(R"(_(\d+)p_(\d+)\.mp4)", *video_url);
                    if (!m.empty() && m[0].size() > 2) {
                        if (auto h = int_or_none(Value(m[0][1]))) f.set("height", Value(static_cast<double>(*h)));
                        if (auto t = int_or_none(Value(m[0][2]))) f.set("tbr", Value(static_cast<double>(*t)));
                    }
                    formats.as_array().push_back(f);
                }
            }
        }
        return Value::object({
            {"id", Value(video_id)},
            {"formats", formats},
            {"title", Value(title)},
            {"thumbnail", poster ? Value(*poster) : Value()},
        });
    }
};

// ---- UFCTVIE (ImgGamingBaseIE inlined) ----
// Python: _real_initialize raises login-required without an Authorization
// header and _perform_login does the login; the C++ port has no login
// flow, so the gate is skipped and the API is called with the Realm +
// x-api-key headers only.

class UFCTVIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "UFCTV"; }
    std::string valid_url() const override {
        return R"(https?://(?P<domain>(?:(?:app|www)\.)?(?:ufc\.tv|(?:ufc)?fightpass\.com)|ufcfightpass\.img(?:dge|gaming)\.com)/(?P<type>live|playlist|video)/(?P<id>\d+)(?:\?.*?\bplaylistId=(?P<playlist_id>\d+))?)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [groups, pos] = match_valid_url(url);
        std::string domain = groups.count("domain") ? groups.at("domain") : "";
        std::string media_type = groups.count("type") ? groups.at("type") : "";
        std::string media_id = groups.count("id") ? groups.at("id") : "";
        std::string playlist_id = groups.count("playlist_id") ? groups.at("playlist_id") : "";
        std::map<std::string, std::string> headers = {
            {"Realm", "dce.ufc"},
            {"x-api-key", "857a1e5d-e35e-4fdf-805b-a87b6f8364bf"},
        };
        auto call_api = [&](const std::string& path, const std::string& mid) {
            auto v = ctx.json("https://dce-frontoffice.imggaming.com/api/v2/" + path + mid, mid,
                              true, std::nullopt, {}, headers);
            if (!v) throw ExtractorError("Unable to download API JSON");
            return *v;
        };
        if (!playlist_id.empty()) {
            // Python: _yes_playlist(playlist_id, media_id) — the C++ port
            // always treats a playlistId query as a playlist request.
            media_type = "playlist";
            media_id = playlist_id;
        }
        if (media_type == "playlist") {
            auto playlist = call_api("vod/playlist/", media_id);
            Value entries = Value::array({});
            const Value* videos = nullptr;
            if (const Value* v = jget(playlist, "videos")) videos = jget(*v, "vods");
            if (videos && videos->is_array()) {
                for (const Value& video : videos->as_array()) {
                    auto vid = jstr_or_num(video, "id");
                    if (!vid) continue;
                    entries.as_array().push_back(
                        url_result("https://" + domain + "/video/" + *vid, ie_key(), *vid));
                }
            }
            return playlist_result(entries, media_id, jstr(playlist, "title"),
                                   jstr(playlist, "description"));
        }
        std::string stream_path = "stream";
        if (media_type == "video") stream_path += "/vod/";
        else stream_path += "?eventId=";
        auto dve = call_api(stream_path, media_id);
        auto dve_api_url = jstr(dve, "playerUrlCallback");
        if (!dve_api_url) throw ExtractorError("No playerUrlCallback in API response");
        auto video_data = ctx.json(*dve_api_url, media_id);
        if (!video_data) throw ExtractorError("Unable to download video data");
        bool is_live = media_type == "live";
        std::string title;
        if (is_live) {
            auto ev = call_api("event/", media_id);
            title = jstr(ev, "title").value_or("");
        } else {
            title = jstr(*video_data, "name").value_or("");
        }
        Value formats = Value::array({});
        std::map<std::string, std::string> manifest_headers = {{"Accept-Encoding", "identity"}};
        for (const char* proto : {"hls", "dash"}) {
            std::string media_url;
            if (auto u = jstr(*video_data, std::string(proto) + "Url")) {
                media_url = *u;
            } else if (const Value* p = jget(*video_data, proto)) {
                if (auto u = jstr(*p, "url")) media_url = *u;
            }
            if (media_url.empty()) continue;
            if (std::string(proto) == "hls") {
                M3u8Opts o;
                o.ext = "mp4";
                o.live = is_live;
                o.m3u8_id = "hls";
                o.fatal = false;
                auto fmts = ctx.m3u8_formats(media_url, media_id, o);
                for (auto& f : fmts) {
                    Value hh = Value::object({{"Accept-Encoding", Value("identity")}});
                    f.set("http_headers", hh);
                    formats.as_array().push_back(f);
                }
            } else {
                ManifestOpts mo;
                mo.mpd_id = "dash";
                mo.fatal = false;
                auto fmts = ctx.mpd_formats(media_url, media_id, mo);
                for (auto& f : fmts) formats.as_array().push_back(f);
            }
        }
        (void)manifest_headers;
        Value subtitles = Value::object({});
        if (const Value* subs = jget(*video_data, "subtitles")) {
            if (subs->is_array()) {
                for (const Value& sub : subs->as_array()) {
                    auto u = jstr(sub, "url");
                    if (!u) continue;
                    std::string lang = jstr(sub, "lang").value_or("en_US");
                    Value arr = subtitles.find(lang) ? *subtitles.find(lang) : Value::array({});
                    arr.as_array().push_back(Value::object({{"url", Value(*u)}}));
                    subtitles.set(lang, arr);
                }
            }
        }
        return Value::object({
            {"id", Value(media_id)},
            {"title", Value(title)},
            {"formats", formats},
            {"thumbnail", str_or_null(jstr(*video_data, "thumbnailUrl"))},
            {"description", str_or_null(jstr(*video_data, "description"))},
            {"duration", ll_or_null(jint_opt(jget(*video_data, "duration")))},
            {"tags", jval_or_null(jget(*video_data, "tags"))},
            {"is_live", Value(is_live)},
            {"subtitles", subtitles},
        });
    }
};

// ---- UlizaPlayerIE / UlizaPortalIE ----

class UlizaPlayerIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "UlizaPlayer"; }
    std::string valid_url() const override {
        return R"(https://player-api\.p\.uliza\.jp/v1/players/[^?#]+\?(?:[^#]*&)?name=(?P<id>[^#&]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string display_id = match_id(url).value_or("");
        auto player_data = ctx.webpage(url, display_id, true, std::string("Fetching player data"),
                                       {}, {{"Referer", "https://player-api.p.uliza.jp/"}});
        if (!player_data) throw ExtractorError("Unable to fetch player data");
        auto m3u8_url = rx_opt(ctx, {R"([\"'](https://vms-api\.p\.uliza\.jp/v1/prog-index\.m3u8[^\"']+))"},
                               *player_data, "m3u8 url");
        if (!m3u8_url) throw RegexNotFoundError("Unable to extract m3u8 url");
        std::string video_id = display_id;
        {
            auto qs = parse_qs(*m3u8_url);
            if (auto ss = qs.get("ss")) {
                if (!ss->empty()) video_id = (*ss)[0];
            }
        }
        auto formats = ctx.m3u8_formats(*m3u8_url, video_id);
        std::string first_url;
        if (!formats.empty()) {
            if (auto u = jstr(formats[0], "url")) first_url = *u;
        }
        std::string m3u8_type = rx_opt(ctx, {R"(/hls/(dvr|video)/)"}, first_url, "m3u8 type").value_or("");
        std::string live_status = "not_live";
        if (m3u8_type == "video") live_status = "is_live";
        else if (m3u8_type == "dvr") live_status = "was_live";
        return Value::object({
            {"id", Value(video_id)},
            {"title", Value(video_id)},
            {"formats", fmt_array(formats)},
            {"live_status", Value(live_status)},
            {"_old_archive_ids", Value::array({Value(archive_id("PIAULIZAPortal", video_id))})},
        });
    }
};

class UlizaPortalIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "UlizaPortal"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?ulizaportal\.jp/pages/(?P<id>[\da-f]{8}-(?:[\da-f]{4}-){3}[\da-f]{12}))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto qs = parse_qs(url);
        if (auto exp_v = qs.get("expires")) {
            if (!exp_v->empty()) {
                auto expires = int_or_none(Value((*exp_v)[0]));
                if (expires && *expires <= std::time(nullptr))
                    throw ExtractorError("The link is expired", true);
            }
        }
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto player_data_url = rx_opt(
            ctx, {R"(<script [^>]*\bsrc=\"(https://player-api\.p\.uliza\.jp/v1/players/[^\"]+)\")"},
            *webpage, "player data url");
        if (!player_data_url) throw RegexNotFoundError("Unable to extract player data url");
        Value extra = Value::object({
            {"display_id", Value(video_id)},
            {"video_title", str_or_null(html_extract_title(*webpage))},
        });
        return url_result(*player_data_url, "UlizaPlayer", std::nullopt, std::nullopt, true, extra);
    }
};

// ---- UOLIE ----

class UOLIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "UOL"; }
    std::string valid_url() const override {
        return R"(https?://(?:.+?\.)?uol\.com\.br/.*?(?:(?:mediaId|v)=|view/(?:[a-z0-9]+/)?|video(?:=|/(?:\d{4}/\d{2}/\d{2}/)?))(?P<id>\d+|[\w-]+-[A-Z0-9]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto detail = ctx.json("https://api.mais.uol.com.br/apiuol/v3/media/detail/" + video_id, video_id);
        if (!detail) throw ExtractorError("Unable to download media detail");
        const Value* item = jget(*detail, "item");
        if (!item) throw ExtractorError("No item in media detail");
        const Value& video_data = *item;
        std::string media_id = jstr_or_num(video_data, "mediaId").value_or("");
        std::string title = jstr(video_data, "title").value_or("");
        long long ver = jint_opt(jget(video_data, "revision")).value_or(2);
        auto uol_formats = ctx.json("https://croupier.mais.uol.com.br/v3/formats/" + media_id + "/jsonp",
                                    media_id);
        if (!uol_formats) throw ExtractorError("Unable to download formats");
        static const std::vector<std::string> kQualities = {"mobile", "WEBM", "360p", "720p", "1080p"};
        Value formats = Value::array({});
        if (uol_formats->is_object()) {
            for (const auto& [format_id, f] : uol_formats->as_object()) {
                if (!f.is_object()) continue;
                auto f_url = jstr(f, "url").value_or(jstr(f, "secureUrl").value_or(""));
                if (f_url.empty()) continue;
                // Python's update_url_query preserves dict order
                // (ver, r, token, sign); the shared update_url_query takes
                // a std::map (alphabetical), so build the query string
                // from an ordered QueryParams instead.
                QueryParams qp;
                qp.items.push_back({"ver", {std::to_string(ver)}});
                qp.items.push_back({"r", {"http://mais.uol.com.br"}});
                for (const char* k : {"token", "sign"}) {
                    if (auto v = jstr(f, k)) qp.items.push_back({k, {*v}});
                }
                std::string encoded_query = urlencode_query(qp);
                auto with_query = [&](const std::string& u) {
                    if (u.find('?') == std::string::npos) return u + "?" + encoded_query;
                    std::map<std::string, std::vector<std::string>> m;
                    for (auto& [k, vs] : qp.items) m[k] = vs;
                    return update_url_query(u, m);
                };
                f_url = with_query(f_url);
                if (format_id == "HLS") {
                    M3u8Opts o;
                    o.ext = "mp4";
                    o.entry_protocol = "m3u8_native";
                    o.m3u8_id = "hls";
                    o.fatal = false;
                    auto m3u8_fmts = ctx.m3u8_formats(f_url, media_id, o);
                    for (auto& mf : m3u8_fmts) {
                        mf.set("extra_param_to_segment_url", Value(encoded_query));
                        if (auto u = jstr(mf, "url")) {
                            mf.set("url", Value(with_query(*u)));
                        }
                        formats.as_array().push_back(mf);
                    }
                    continue;
                }
                Value nf = Value::object({
                    {"format_id", Value(format_id)},
                    {"url", Value(f_url)},
                    {"quality", Value(static_cast<double>(quality_of(kQualities, format_id)))},
                });
                formats.as_array().push_back(nf);
            }
        }
        Value tags = Value::array({});
        if (const Value* tag_list = jget(video_data, "tags")) {
            if (tag_list->is_array()) {
                for (const Value& tag : tag_list->as_array()) {
                    if (auto d = jstr(tag, "description")) tags.as_array().push_back(Value(*d));
                }
            }
        }
        Value thumbnails = Value::array({});
        for (const char* q : {"Small", "Medium", "Wmedium", "Large", "Wlarge", "Xlarge"}) {
            if (auto u = jstr(video_data, std::string("thumb") + q)) {
                thumbnails.as_array().push_back(Value::object({
                    {"id", Value(q)}, {"url", Value(*u)}}));
            }
        }
        return Value::object({
            {"id", Value(media_id)},
            {"title", Value(title)},
            {"description", str_or_null(clean_html(jstr(video_data, "description")))},
            {"thumbnails", thumbnails},
            {"duration", num_or_null(parse_duration(jstr(video_data, "duration").value_or("")))},
            {"tags", tags},
            {"formats", formats},
            {"timestamp", ll_or_null(parse_iso8601(jstr(video_data, "publishDate").value_or(""), ' '))},
            {"view_count", ll_or_null(jint_opt(jget(video_data, "viewsQtty")))},
        });
    }
};

// ---- UplynkBaseIE (helper) / UplynkIE / UplynkPreplayIE ----

Value uplynk_extract_info(ExtractContext& ctx, const std::string& url) {
    auto [clean_url, smuggled] = unsmuggle_url(url, std::nullopt);
    (void)smuggled;
    auto m = findall_regex(
        R"(https?://[\w-]+\.uplynk\.com/(?P<path>ext/[0-9a-f]{32}/(?P<external_id>[^/?&]+)|(?P<id>[0-9a-f]{32}))\.(?:m3u8|json)(?:.*?\bpbs=(?P<session_id>[^&]+))?)",
        clean_url);
    if (m.empty()) throw ExtractorError("Necessary parameters not found in Uplynk URL");
    // findall_regex groups: [0]=whole, [1]=path, [2]=external_id, [3]=id, [4]=session_id.
    std::string path = m[0].size() > 1 ? m[0][1] : "";
    std::string external_id = m[0].size() > 2 ? m[0][2] : "";
    std::string video_id = m[0].size() > 3 ? m[0][3] : "";
    std::string session_id = m[0].size() > 4 ? m[0][4] : "";
    std::string display_id = video_id.empty() ? external_id : video_id;
    // Headers from the smuggled data (Referer/Origin), if any.
    std::map<std::string, std::string> headers;
    if (smuggled && smuggled->is_object()) {
        for (const auto& [k, v] : smuggled->as_object()) {
            if (v.is_string() && (k == "Referer" || k == "Origin")) headers[k] = v.as_string();
        }
    }
    auto [formats, subtitles] = ctx.m3u8_formats_and_subtitles(
        "http://content.uplynk.com/" + path + ".m3u8", display_id, M3u8Opts());
    if (!session_id.empty()) {
        for (auto& f : formats) f.set("extra_param_to_segment_url", Value("pbs=" + session_id));
    }
    auto asset = ctx.json("http://content.uplynk.com/player/assetinfo/" + path + ".json", display_id);
    if (!asset) throw ExtractorError("Unable to download asset info");
    if (const Value* err = jget(*asset, "error")) {
        if (err->is_number() && err->as_number() == 1) {
            throw ExtractorError("uplynk said: " + jstr(*asset, "msg").value_or("unknown error"), true);
        }
    }
    return Value::object({
        {"id", str_or_null(jstr(*asset, "asset"))},
        {"title", str_or_null(jstr(*asset, "desc"))},
        {"thumbnail", str_or_null(jstr(*asset, "default_poster_url"))},
        {"duration", num_or_null(fnum_opt(jget(*asset, "duration")))},
        {"uploader_id", str_or_null(jstr(*asset, "owner"))},
        {"formats", fmt_array(formats)},
        {"subtitles", subtitles},
    });
}

class UplynkIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Uplynk"; }
    std::string valid_url() const override {
        return R"(https?://[\w-]+\.uplynk\.com/(?P<path>ext/[0-9a-f]{32}/(?P<external_id>[^/?&]+)|(?P<id>[0-9a-f]{32}))\.(?:m3u8|json)(?:.*?\bpbs=(?P<session_id>[^&]+))?)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        return uplynk_extract_info(ctx, url);
    }
};

class UplynkPreplayIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "UplynkPreplay"; }
    std::string valid_url() const override {
        return R"(https?://[\w-]+\.uplynk\.com/preplay2?/(?P<path>ext/[0-9a-f]{32}/(?P<external_id>[^/?&]+)|(?P<id>[0-9a-f]{32}))\.json)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [clean_url, smuggled] = unsmuggle_url(url, std::nullopt);
        auto [groups, pos] = match_valid_url(clean_url);
        std::string path = groups.count("path") ? groups.at("path") : "";
        std::string external_id = groups.count("external_id") ? groups.at("external_id") : "";
        std::string video_id = groups.count("id") ? groups.at("id") : "";
        std::string display_id = video_id.empty() ? external_id : video_id;
        auto preplay = ctx.json(clean_url, display_id);
        if (!preplay) throw ExtractorError("Unable to download preplay JSON");
        std::string content_url = "http://content.uplynk.com/" + path + ".m3u8";
        if (auto sid = jstr(*preplay, "sid")) {
            content_url = update_url_query(content_url, {{"pbs", {*sid}}});
        }
        Value smuggle_data = smuggled ? *smuggled : Value::object({});
        return uplynk_extract_info(ctx, smuggle_url(content_url, smuggle_data));
    }
};

// ---- UrortIE ----

class UrortIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Urort"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?urort\.p3\.no/#!/Band/(?P<id>[^/]+)$)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string playlist_id = match_id(url).value_or("");
        std::string json_url =
            "http://urort.p3.no/breeze/urort/TrackDTOViews?$filter=InternalBandUrl%20eq%20%27" +
            playlist_id + "%27&$orderby=Released%20desc&$expand=Tags%2CFiles";
        auto songs = ctx.json(json_url, playlist_id);
        if (!songs) throw ExtractorError("Unable to download track list");
        Value entries = Value::array({});
        if (songs->is_array()) {
            for (const Value& s : songs->as_array()) {
                Value formats = Value::array({});
                if (const Value* files = jget(s, "Files")) {
                    if (files->is_array()) {
                        for (const Value& f : files->as_array()) {
                            std::string ftype = jstr(f, "FileType").value_or("");
                            std::string quality = jstr_or_num(f, "Quality").value_or("");
                            formats.as_array().push_back(Value::object({
                                {"tbr", ll_or_null(jint_opt(jget(f, "Quality")))},
                                {"ext", Value(ftype)},
                                {"format_id", Value(ftype + "-" + quality)},
                                {"url", Value("http://p3urort.blob.core.windows.net/tracks/" +
                                                     jstr(f, "FileRef").value_or(""))},
                                {"quality", Value(ftype == "mp3" ? 3.0 : 2.0)},
                            }));
                        }
                    }
                }
                std::string sid = jstr_or_num(s, "BandId").value_or("") + "-" +
                                  jstr_or_num(s, "$id").value_or("");
                Value e = Value::object({
                    {"id", Value(sid)},
                    {"title", str_or_null(jstr(s, "Title"))},
                    {"uploader_id", Value(playlist_id)},
                    {"uploader", Value(jstr(s, "BandName").value_or(playlist_id))},
                    {"thumbnail", Value("http://urort.p3.no/cloud/images/" + jstr(s, "Image").value_or(""))},
                    {"upload_date", str_or_null(unified_strdate(jstr(s, "Released").value_or("")))},
                    {"formats", formats},
                });
                entries.as_array().push_back(e);
            }
        }
        return playlist_result(entries, playlist_id, playlist_id);
    }
};

// ---- URPlayIE ----

class URPlayIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "URPlay"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?ur(?:play|skola)\.se/(?:program|Produkter)/(?P<id>[0-9]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        std::string fixed_url = url;
        {
            const std::string from = "skola.se/Produkter";
            size_t p = fixed_url.find(from);
            if (p != std::string::npos) fixed_url.replace(p, from.size(), "play.se/program");
        }
        auto webpage = ctx.webpage(fixed_url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        Value urplayer_data = search_nextjs_data(*webpage, video_id, false);
        if (!urplayer_data.is_null()) {
            const Value* props = jget(urplayer_data, "props");
            const Value* page_props = props ? jget(*props, "pageProps") : nullptr;
            const Value* product = page_props ? jget(*page_props, "productData") : nullptr;
            if (!product || !product->is_object())
                throw ExtractorError("Unable to parse __NEXT_DATA__");
            urplayer_data = *product;
        } else {
            auto react_str = rx_opt(ctx, {R"(data-react-class=\"routes/Product/components/ProgramContainer/ProgramContainer\"[^>]+data-react-props=\"(\{.+?\})\")"},
                                    *webpage, "urplayer data");
            if (!react_str) throw RegexNotFoundError("Unable to extract urplayer data");
            auto parsed = parse_json_ie(*react_str, video_id);
            if (!parsed) throw ExtractorError("Unable to parse urplayer data");
            const Value* episodes = jget(*parsed, "accessibleEpisodes");
            bool found = false;
            if (episodes && episodes->is_array()) {
                for (const Value& e : episodes->as_array()) {
                    auto eid = jint_opt(jget(e, "id"));
                    if (eid && std::to_string(*eid) == video_id) {
                        urplayer_data = e;
                        found = true;
                        break;
                    }
                }
            }
            if (!found) throw ExtractorError("Unable to find episode in urplayer data");
        }
        std::string episode = jstr(urplayer_data, "title").value_or("");
        auto sources = ctx.json(
            "https://media-api.urplay.se/config-streaming/v1/urplay/sources/" + video_id,
            video_id, true, std::string("Downloading streaming information"));
        if (!sources) throw ExtractorError("Unable to download streaming information");
        std::string hls_url;
        if (const Value* s = jget(*sources, "sources")) {
            if (auto h = jstr(*s, "hls")) hls_url = *h;
        }
        if (hls_url.empty()) throw ExtractorError("Unable to extract HLS URL");
        M3u8Opts o;
        o.ext = "mp4";
        o.m3u8_id = "hls";
        auto [formats, subtitles] = ctx.m3u8_formats_and_subtitles(hls_url, video_id, o);
        // streamingInfo subtitles: {lang-group: {kind: {language, location}}}.
        if (const Value* si = jget(urplayer_data, "streamingInfo")) {
            if (si->is_object()) {
                for (const auto& [group_key, stream] : si->as_object()) {
                    (void)group_key;
                    if (!stream.is_object()) continue;
                    for (const auto& [k, v] : stream.as_object()) {
                        if (k == "sd" || k == "hd" || !v.is_object()) continue;
                        auto lang_code = jstr(v, "language");
                        auto sttl_url = jstr(v, "location");
                        if (!sttl_url) continue;
                        std::optional<std::string> lang;
                        if (lang_code) {
                            std::string lc = *lang_code;
                            std::transform(lc.begin(), lc.end(), lc.begin(),
                                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                            if (iso639_long2short(lc).empty())
                                lang = iso639_short2long(lc);
                            else
                                lang = lc;
                            if (lang && lang->empty()) lang = std::nullopt;
                        }
                        if (!lang) continue;
                        Value arr = subtitles.find(*lang) ? *subtitles.find(*lang) : Value::array({});
                        arr.as_array().push_back(Value::object({
                            {"ext", Value(k)}, {"url", Value(*sttl_url)}}));
                        subtitles.set(*lang, arr);
                    }
                }
            }
        }
        Value thumbnails = Value::array({});
        if (const Value* image = jget(urplayer_data, "image")) {
            if (image->is_object()) {
                for (const auto& [k, v] : image->as_object()) {
                    if (!v.is_string()) continue;
                    Value t = Value::object({{"id", Value(k)}, {"url", Value(v.as_string())}});
                    size_t x = k.find('x');
                    if (x != std::string::npos) {
                        if (auto w = int_or_none(Value(k.substr(0, x)))) t.set("width", Value(static_cast<double>(*w)));
                        if (auto h = int_or_none(Value(k.substr(x + 1)))) t.set("height", Value(static_cast<double>(*h)));
                    }
                    thumbnails.as_array().push_back(t);
                }
            }
        }
        const Value* series = jget(urplayer_data, "series");
        std::optional<std::string> series_title;
        if (series && series->is_object())
            series_title = jstr(*series, "seriesTitle").value_or(jstr(*series, "title").value_or(""));
        if (!series_title) {
            series_title = jstr(urplayer_data, "seriesTitle").value_or(jstr(urplayer_data, "mainTitle").value_or(""));
        }
        std::string title = series_title ? *series_title + " : " + episode : episode;
        std::optional<int> age_limit;
        if (const Value* ranges = jget(urplayer_data, "ageRanges")) {
            if (ranges->is_array()) {
                long long min_from = 0;
                bool first = true;
                for (const Value& a : ranges->as_array()) {
                    auto from = jint_opt(jget(a, "from")).value_or(0);
                    if (first || from < min_from) min_from = from;
                    first = false;
                }
                if (!ranges->as_array().empty()) age_limit = parse_age_limit(Value(static_cast<double>(min_from)));
            }
        }
        return Value::object({
            {"id", Value(video_id)},
            {"title", Value(title)},
            {"description", str_or_null(jstr(urplayer_data, "description"))},
            {"thumbnails", thumbnails},
            {"timestamp", ll_or_null(unified_timestamp(jstr(urplayer_data, "publishedAt").value_or("")))},
            {"series", series_title ? Value(*series_title) : Value()},
            {"formats", fmt_array(formats)},
            {"duration", ll_or_null(jint_opt(jget(urplayer_data, "duration")))},
            {"categories", jval_or_null(jget(urplayer_data, "categories"))},
            {"tags", jval_or_null(jget(urplayer_data, "keywords"))},
            {"season", series && series->is_object() ? str_or_null(jstr(*series, "label")) : Value()},
            {"episode", Value(episode)},
            {"episode_number", ll_or_null(jint_opt(jget(urplayer_data, "episodeNumber")))},
            {"age_limit", age_limit ? Value(static_cast<double>(*age_limit)) : Value()},
            {"subtitles", subtitles},
        });
    }
};

// ---- USATodayIE ----

class USATodayIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "USAToday"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?usatoday\.com/(?:[^/]+/)*(?P<id>[^?/#]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string display_id = match_id(url).value_or("");
        std::string ajax_url = update_url_query(url, {{"ajax", {"true"}}});
        auto webpage = ctx.webpage(ajax_url, display_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto ui_video_data = get_element_by_attribute("class", "ui-video-data", *webpage);
        if (!ui_video_data) throw ExtractorError("no video on the webpage", true);
        auto video_data = parse_json_ie(*ui_video_data, display_id);
        if (!video_data) throw ExtractorError("Unable to parse video data");
        std::string account = "29906170001";
        std::string bc_id;
        if (const Value* am = jget(*video_data, "asset_metadata")) {
            if (const Value* items = jget(*am, "items")) {
                if (auto a = jstr(*items, "brightcoveaccount")) account = *a;
                if (auto b = jstr(*items, "brightcoveid")) bc_id = *b;
            }
        }
        if (bc_id.empty()) bc_id = jstr_or_num(*video_data, "brightcove_id").value_or("");
        std::string bc_url = "http://players.brightcove.net/" + account +
                             "/default_default/index.html?videoId=" + bc_id;
        Value extra = Value::object({
            {"id", Value(jstr_or_num(*video_data, "id").value_or(""))},
            {"title", str_or_null(jstr(*video_data, "title"))},
            {"thumbnail", str_or_null(jstr(*video_data, "thumbnail"))},
            {"description", str_or_null(jstr(*video_data, "description"))},
            {"duration", num_or_null(parse_duration(jstr(*video_data, "length").value_or("")))},
        });
        return url_result(bc_url, "BrightcoveNew", std::nullopt, std::nullopt, true, extra);
    }
};

// ---- UstreamIE / UstreamChannelIE ----

class UstreamIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Ustream"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?(?:ustream\.tv|video\.ibm\.com)/(?P<type>recorded|embed|embed/recorded)/(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [groups, pos] = match_valid_url(url);
        std::string type = groups.count("type") ? groups.at("type") : "";
        std::string video_id = groups.count("id") ? groups.at("id") : "";
        if (type == "embed/recorded") {
            return url_result("http://www.ustream.tv/recorded/" + video_id, "Ustream");
        }
        if (type == "embed") {
            auto webpage = ctx.webpage(url, video_id);
            if (!webpage) throw ExtractorError("Unable to download webpage");
            auto ids_str = rx_opt(ctx, {R"(ustream\.vars\.offAirContentVideoIds=([^;]+);)"},
                                  *webpage, "content video IDs");
            if (!ids_str) throw RegexNotFoundError("Unable to extract content video IDs");
            auto ids = parse_json_ie(*ids_str, video_id);
            Value entries = Value::array({});
            if (ids && ids->is_array()) {
                for (const Value& u : ids->as_array()) {
                    if (u.is_string())
                        entries.as_array().push_back(url_result("http://www.ustream.tv/recorded/" + u.as_string(), "Ustream"));
                }
            }
            return playlist_result(entries, video_id);
        }
        auto params = ctx.json("https://api.ustream.tv/videos/" + video_id + ".json", video_id);
        if (!params) throw ExtractorError("Unable to download video info");
        if (const Value* err = jget(*params, "error")) {
            if (err->is_string() && !err->as_string().empty())
                throw ExtractorError("ustream returned error: " + err->as_string(), true);
        }
        const Value* video = jget(*params, "video");
        if (!video) throw ExtractorError("No video in API response");
        std::string title = jstr(*video, "title").value_or("");
        auto filesize = fnum_opt(jget(*video, "file_size"));
        Value formats = Value::array({});
        if (const Value* media_urls = jget(*video, "media_urls")) {
            if (media_urls->is_object()) {
                for (const auto& [format_id, video_url] : media_urls->as_object()) {
                    if (!video_url.is_string() || video_url.as_string().empty()) continue;
                    formats.as_array().push_back(Value::object({
                        {"id", Value(video_id)},
                        {"url", Value(video_url.as_string())},
                        {"ext", Value(format_id)},
                        {"filesize", filesize ? Value(*filesize) : Value()},
                    }));
                }
            }
        }
        if (formats.as_array().empty()) {
            // Python falls back to the UMS connection-info dance (random
            // host / rsid / rpin) to fetch HLS streams; that handshake is
            // not ported, so no formats are produced here.
            if (ctx.warn) ctx.warn(video_id + ": No direct formats; UMS stream fallback not ported");
        }
        const Value* owner = jget(*video, "owner");
        Value thumbnails = Value::array({});
        if (const Value* thumbs = jget(*video, "thumbnail")) {
            if (thumbs->is_object()) {
                for (const auto& [tid, turl] : thumbs->as_object()) {
                    if (turl.is_string())
                        thumbnails.as_array().push_back(Value::object({
                            {"id", Value(tid)}, {"url", Value(turl.as_string())}}));
                }
            }
        }
        return Value::object({
            {"id", Value(video_id)},
            {"title", Value(title)},
            {"description", str_or_null(jstr(*video, "description"))},
            {"thumbnails", thumbnails},
            {"timestamp", ll_or_null(jint_opt(jget(*video, "created_at")))},
            {"duration", num_or_null(fnum_opt(jget(*video, "length")))},
            {"view_count", ll_or_null(jint_opt(jget(*video, "views")))},
            {"uploader", owner ? str_or_null(jstr(*owner, "username")) : Value()},
            {"uploader_id", owner ? str_or_null(jstr(*owner, "id")) : Value()},
            {"formats", formats},
        });
    }
};

class UstreamChannelIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "UstreamChannel"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?ustream\.tv/channel/(?P<slug>.+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [groups, pos] = match_valid_url(url);
        std::string display_id = groups.count("slug") ? groups.at("slug") : "";
        auto webpage = ctx.webpage(url, display_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto channel_id = html_search_meta({"ustream:channel_id"}, *webpage);
        if (!channel_id) throw RegexNotFoundError("Unable to extract channel id");
        const std::string base = "http://www.ustream.tv";
        std::string next_url = "/ajax/socialstream/videos/" + *channel_id + "/1.json";
        std::vector<std::string> video_ids;
        while (!next_url.empty()) {
            auto reply = ctx.json(base + next_url, display_id);
            if (!reply) break;
            auto data = jstr(*reply, "data");
            if (data) {
                for (auto& id : findall_group(R"(data-content-id=\"(\d.*)\")", *data))
                    video_ids.push_back(id);
            }
            auto next = jstr(*reply, "nextUrl");
            next_url = next.value_or("");
        }
        Value entries = Value::array({});
        for (auto& vid : video_ids)
            entries.as_array().push_back(url_result("http://www.ustream.tv/recorded/" + vid, "Ustream"));
        Value out = playlist_result(entries, *channel_id);
        out.set("display_id", Value(display_id));
        return out;
    }
};

// ---- Vbox7IE ----

class Vbox7IE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Vbox7"; }
    std::string valid_url() const override {
        return R"(https?://(?:[^/]+\.)?vbox7\.com/(?:play:|(?:emb/external\.php|player/ext\.swf)\?.*?\bvid=)(?P<id>[\da-fA-F]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto data = ctx.json("https://www.vbox7.com/aj/player/item/options", video_id,
                             true, std::nullopt, {{"vid", {video_id}}});
        if (!data) throw ExtractorError("Unable to download player options");
        const Value* options = jget(*data, "options");
        if (!options) throw ExtractorError("No options in player response");
        auto src_url = jstr(*options, "src");
        if (!src_url || src_url->empty() || *src_url == "blank")
            throw ExtractorError("Video is unavailable", true);
        std::string base = base_url(*src_url);
        std::string bn = url_basename(*src_url);
        size_t dot = bn.rfind('.');
        std::string stem = dot == std::string::npos ? bn : bn.substr(0, dot);
        size_t us = stem.rfind('_');
        std::string fmt_base = stem.substr(0, us == std::string::npos ? stem.size() : us);
        if (fmt_base == "vn") throw GeoRestrictedError("Video is geo-restricted", {"BG"});
        fmt_base = base + fmt_base;
        Value formats = Value::array({});
        {
            M3u8Opts o;
            o.m3u8_id = "hls";
            o.fatal = false;
            auto fmts = ctx.m3u8_formats(fmt_base + ".m3u8", video_id, o);
            for (auto& f : fmts) formats.as_array().push_back(f);
        }
        if (const Value* resolutions = jget(*options, "resolutions")) {
            if (resolutions->is_array()) {
                for (const Value& res : resolutions->as_array()) {
                    auto r = int_or_none(res);
                    if (!r || *r == 0) continue;
                    formats.as_array().push_back(Value::object({
                        {"url", Value(fmt_base + "_" + std::to_string(*r) + ".mp4")},
                        {"format_id", Value("http-" + std::to_string(*r))},
                        {"height", Value(static_cast<double>(*r))},
                    }));
                }
            }
        }
        auto webpage = ctx.webpage("https://www.vbox7.com/play:" + video_id, video_id, false);
        Value info = search_json_ld(webpage.value_or(""), video_id, false);
        Value extra = Value::object({});
        if (auto t = jstr(*options, "title")) extra.set("title", Value(*t));
        if (auto u = jstr(*options, "uploader")) extra.set("uploader", Value(*u));
        if (auto d = jint_opt(jget(*options, "duration"))) extra.set("duration", Value(static_cast<double>(*d)));
        info = merge_over(info, extra);
        info.set("id", Value(video_id));
        info.set("formats", formats);
        return info;
    }
};

// ---- VevoIE / VevoPlaylistIE ----

class VevoIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Vevo"; }
    std::string valid_url() const override {
        // No negative lookahead (PyRegex cannot translate it): playlist /
        // genre URLs are kept out by registering VevoPlaylistIE first.
        return R"((?:https?://(?:www\.)?vevo\.com/watch/(?:[^/]+/(?:[^/]+/)?)?|https?://cache\.vevo\.com/m/html/embed\.html\?video=|https?://videoplayer\.vevo\.com/embed/embedded\?videoId=|https?://embed\.vevo\.com/.*?[?&]isrc=|https?://tv\.vevo\.com/watch/artist/(?:[^/]+)/|vevo:)(?P<id>[^&?#]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        std::string token_body =
            R"({"client_id": "SPupX1tvqFEopQ1YS6SS", "grant_type": "urn:vevo:params:oauth:grant-type:anonymous"})";
        auto token_page = download_webpage(ctx.fetch, "https://accounts.vevo.com/token", video_id,
                                           std::string("Unable to retrieve oauth token"), true,
                                           token_body, {{"Content-Type", "application/json"}});
        if (!token_page) throw ExtractorError("Unable to retrieve oauth token");
        if (token_page->find("THIS PAGE IS CURRENTLY UNAVAILABLE IN YOUR REGION") != std::string::npos)
            throw GeoRestrictedError("Vevo said: This page is currently unavailable in your region");
        auto auth_info = parse_json_ie(*token_page, video_id);
        if (!auth_info) throw ExtractorError("Unable to parse oauth token");
        std::string legacy_token = jstr(*auth_info, "legacy_token").value_or("");
        std::string api_base = "https://apiv2.vevo.com/";
        auto call_api = [&](const std::string& path, const std::string& vid,
                            const std::string& note, const std::string& errnote, bool fatal) {
            return ctx.json(api_base + path + "?token=" + legacy_token, vid, fatal, errnote);
        };
        auto video_info = call_api("video/" + video_id, video_id, "Downloading api video info",
                                   "Failed to download video info", true);
        if (!video_info) throw ExtractorError("Failed to download video info");
        auto video_versions = call_api("video/" + video_id + "/streams", video_id,
                                       "Downloading video versions info",
                                       "Failed to download video versions info", false);
        if (!video_versions) {
            auto webpage = ctx.webpage(url, video_id);
            if (!webpage) throw ExtractorError("Unable to download webpage");
            auto json_data = parse_json_ie(
                rx_opt(ctx, {R"(window\.__INITIAL_STORE__\s*=\s*(\{.+?\});\s*</script>)"}, *webpage, "initial store").value_or("{}"),
                video_id);
            if (!json_data) throw ExtractorError("Unable to parse initial store");
            const Value* def = jget(*json_data, "default");
            const Value* streams = def ? jget(*def, "streams") : nullptr;
            if (streams && streams->is_object()) {
                if (const Value* v = jget(*streams, video_id)) {
                    if (v->is_array() && !v->as_array().empty()) video_versions = v->as_array()[0];
                }
            }
            if (!video_versions) {
                if (const Value* apollo = jget(*json_data, "apollo")) {
                    if (const Value* apollo_data = jget(*apollo, "data")) {
                        if (apollo_data->is_object()) {
                            for (const auto& [k, v] : apollo_data->as_object()) {
                                if (k.rfind(video_id + ".streams", 0) == 0) {
                                    video_versions = v;
                                    break;
                                }
                            }
                        }
                    }
                }
            }
        }
        static const std::map<long long, std::string> kVersions = {
            {0, "youtube"}, {1, "level3"}, {2, "akamai"}, {3, "level3"}, {4, "amazon"}};
        std::optional<std::string> uploader;
        std::optional<std::string> artist;
        std::optional<std::string> featured_artist;
        if (const Value* artists = jget(*video_info, "artists")) {
            if (artists->is_array()) {
                for (const Value& a : artists->as_array()) {
                    if (jstr(a, "role") == "Featured") {
                        featured_artist = jstr(a, "name");
                    } else {
                        artist = jstr(a, "name");
                        uploader = artist;
                    }
                }
            }
        }
        Value formats = Value::array({});
        if (video_versions && video_versions->is_array()) {
            for (const Value& vv : video_versions->as_array()) {
                long long version_num = jint_opt(jget(vv, "version")).value_or(-1);
                auto vit = kVersions.find(version_num);
                std::string version = vit == kVersions.end() ? "generic" : vit->second;
                auto version_url = jstr(vv, "url");
                if (!version_url) continue;
                if (version_url->find(".ism") != std::string::npos) continue;
                if (version_url->find(".mpd") != std::string::npos) {
                    ManifestOpts mo;
                    mo.mpd_id = "dash-" + version;
                    mo.fatal = false;
                    auto fmts = ctx.mpd_formats(*version_url, video_id, mo);
                    for (auto& f : fmts) formats.as_array().push_back(f);
                } else if (version_url->find(".m3u8") != std::string::npos) {
                    M3u8Opts o;
                    o.ext = "mp4";
                    o.entry_protocol = "m3u8_native";
                    o.m3u8_id = "hls-" + version;
                    o.fatal = false;
                    auto fmts = ctx.m3u8_formats(*version_url, video_id, o);
                    for (auto& f : fmts) formats.as_array().push_back(f);
                } else {
                    auto m = findall_regex(
                        R"((?i)_([a-z0-9]+)_([0-9]+)x([0-9]+)_([a-z0-9]+)_([0-9]+)_([a-z0-9]+)_([0-9]+)\.([a-z0-9]+))",
                        *version_url);
                    if (m.empty() || m[0].size() < 9) continue;
                    std::string quality = jstr(vv, "quality").value_or(m[0][1]);
                    formats.as_array().push_back(Value::object({
                        {"url", Value(*version_url)},
                        {"format_id", Value("http-" + version + "-" + quality)},
                        {"vcodec", Value(m[0][4])},
                        {"acodec", Value(m[0][6])},
                        {"vbr", ll_or_null(int_or_none(Value(m[0][5])))},
                        {"abr", ll_or_null(int_or_none(Value(m[0][7])))},
                        {"ext", Value(m[0][8])},
                        {"width", ll_or_null(int_or_none(Value(m[0][2])))},
                        {"height", ll_or_null(int_or_none(Value(m[0][3])))},
                    }));
                }
            }
        }
        std::string track = jstr(*video_info, "title").value_or("");
        if (featured_artist && artist) artist = *artist + " ft. " + *featured_artist;
        std::string title = artist ? *artist + " - " + track : track;
        std::optional<std::string> genre;
        if (const Value* genres = jget(*video_info, "genres")) {
            if (genres->is_array() && !genres->as_array().empty() && genres->as_array()[0].is_string())
                genre = genres->as_array()[0].as_string();
        }
        std::optional<int> age_limit;
        if (const Value* ex = jget(*video_info, "isExplicit")) {
            if (ex->is_bool()) age_limit = ex->as_bool() ? 18 : 0;
        }
        std::optional<long long> view_count;
        if (const Value* views = jget(*video_info, "views")) {
            view_count = jint_opt(jget(*views, "total"));
        }
        return Value::object({
            {"id", Value(video_id)},
            {"title", Value(title)},
            {"formats", formats},
            {"thumbnail", str_or_null(jstr(*video_info, "imageUrl").value_or(jstr(*video_info, "thumbnailUrl").value_or("")))},
            {"timestamp", ll_or_null(parse_iso8601(jstr(*video_info, "releaseDate").value_or("")))},
            {"uploader", uploader ? Value(*uploader) : Value()},
            {"duration", ll_or_null(jint_opt(jget(*video_info, "duration")))},
            {"view_count", view_count ? Value(static_cast<double>(*view_count)) : Value()},
            {"age_limit", age_limit ? Value(static_cast<double>(*age_limit)) : Value()},
            {"track", Value(track)},
            {"artist", uploader ? Value(*uploader) : Value()},
            {"genre", genre ? Value(*genre) : Value()},
        });
    }
};

class VevoPlaylistIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "VevoPlaylist"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?vevo\.com/watch/(?P<kind>playlist|genre)/(?P<id>[^/?#&]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [groups, pos] = match_valid_url(url);
        std::string playlist_id = groups.count("id") ? groups.at("id") : "";
        std::string kind = groups.count("kind") ? groups.at("kind") : "";
        auto webpage = ctx.webpage(url, playlist_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto qs = parse_qs(url);
        std::optional<std::string> index;
        if (auto idx = qs.get("index")) {
            if (!idx->empty()) index = (*idx)[0];
        }
        if (index) {
            auto video_id = ctx.search_group(
                {R"(<meta[^>]+content=([\"'])vevo://video/(?P<id>.+?)\1[^>]*>)"}, *webpage,
                "video id", "id", nonfatal_opts(ctx));
            if (video_id) return url_result("vevo:" + *video_id, "Vevo");
        }
        auto json_data = parse_json_ie(
            rx_opt(ctx, {R"(window\.__INITIAL_STORE__\s*=\s*(\{.+?\});\s*</script>)"}, *webpage, "initial store").value_or("{}"),
            playlist_id);
        if (!json_data) throw ExtractorError("Unable to parse initial store");
        const Value* def = jget(*json_data, "default");
        const Value* playlists = def ? jget(*def, kind + "s") : nullptr;
        if (!playlists) throw ExtractorError("No playlists in initial store");
        const Value* playlist = nullptr;
        if (kind == "playlist") {
            if (playlists->is_object() && !playlists->as_object().empty())
                playlist = &playlists->as_object().begin()->second;
        } else {
            playlist = jget(*playlists, playlist_id);
        }
        if (!playlist) throw ExtractorError("Unable to find playlist");
        Value entries = Value::array({});
        if (const Value* isrcs = jget(*playlist, "isrcs")) {
            if (isrcs->is_array()) {
                for (const Value& src : isrcs->as_array()) {
                    if (src.is_string())
                        entries.as_array().push_back(url_result("vevo:" + src.as_string(), "Vevo"));
                }
            }
        }
        return playlist_result(entries,
                               jstr(*playlist, "playlistId").value_or(playlist_id),
                               jstr(*playlist, "name"),
                               jstr(*playlist, "description"));
    }
};

// ---- VGTVIE / BTArticleIE / BTVestlendingenIE ----

class VGTVIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "VGTV"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"((?:https?://(?:www\.)?(?P<host>tv\.vg\.no|vgtv\.no|bt\.no/tv|aftenbladet\.no/tv|fvn\.no/fvntv|aftenposten\.no/webtv|ap\.vgtv\.no/webtv|tv\.aftonbladet\.se/abtv|tv\.aftonbladet\.se|www\.aftonbladet\.se/tv)/?(?:(?:\#!/)?(?:video|live)/|embed?.*id=|a(?:rticles)?/)|(?P<appname>vgtv|bttv|satv|fvntv|aptv|abtv):)(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [groups, pos] = match_valid_url(url);
        std::string video_id = groups.count("id") ? groups.at("id") : "";
        std::string host = groups.count("host") ? groups.at("host") : "";
        std::string appname = groups.count("appname") ? groups.at("appname") : "";
        static const std::map<std::string, std::string> kHostToApp = {
            {"tv.vg.no", "vgtv"}, {"vgtv.no", "vgtv"}, {"bt.no/tv", "bttv"},
            {"aftenbladet.no/tv", "satv"}, {"fvn.no/fvntv", "fvntv"},
            {"aftenposten.no/webtv", "aptv"}, {"ap.vgtv.no/webtv", "aptv"},
            {"tv.aftonbladet.se/abtv", "abtv"}, {"tv.aftonbladet.se", "abtv"}, {"www.aftonbladet.se/tv", "abtv"},
        };
        static const std::map<std::string, std::string> kAppToVendor = {
            {"vgtv", "vgtv"}, {"bttv", "bt"}, {"satv", "sa"},
            {"fvntv", "fvn"}, {"aptv", "ap"}, {"abtv", "ab"},
        };
        if (!host.empty()) {
            auto it = kHostToApp.find(host);
            if (it != kHostToApp.end()) appname = it->second;
        }
        std::string vendor = kAppToVendor.count(appname) ? kAppToVendor.at(appname) : "";
        auto data = ctx.json(
            "http://svp.vg.no/svp/api/v1/" + vendor + "/assets/" + video_id + "?appName=" + appname + "-website",
            video_id, true, std::string("Downloading media JSON"));
        if (!data) throw ExtractorError("Downloading media JSON failed");
        if (jstr(*data, "status") == "inactive")
            throw ExtractorError("Video " + video_id + " is no longer available", true);
        // Python calls the nonexistent _extract_video_info for 5-digit bttv
        // ids; that branch raises AttributeError upstream, so it is skipped.
        Value formats = Value::array({});
        const Value* streams = jget(*data, "streamUrls");
        std::string stream_type = jstr(*data, "streamType").value_or("");
        bool is_live = stream_type == "live";
        if (streams && streams->is_object()) {
            if (auto hls_url = jstr(*streams, "hls")) {
                M3u8Opts o;
                o.ext = "mp4";
                o.live = is_live;
                o.m3u8_id = "hls";
                o.fatal = false;
                auto fmts = ctx.m3u8_formats(*hls_url, video_id, o);
                for (auto& f : fmts) formats.as_array().push_back(f);
            }
            if (auto hds_url = jstr(*streams, "hds")) {
                ManifestOpts mo;
                mo.f4m_id = "hds";
                mo.fatal = false;
                auto fmts = ctx.f4m_formats(*hds_url + "?hdcore=3.7.0", video_id, mo);
                for (auto& f : fmts) {
                    f.set("extra_param_to_segment_url", Value("hdcore=3.7.0"));
                    formats.as_array().push_back(f);
                }
            }
            std::vector<std::string> mp4_urls;
            if (const Value* pseudo = jget(*streams, "pseudostreaming")) {
                if (pseudo->is_array()) {
                    for (const Value& u : pseudo->as_array())
                        if (u.is_string()) mp4_urls.push_back(u.as_string());
                }
            }
            if (auto mp4_url = jstr(*streams, "mp4")) mp4_urls.push_back(*mp4_url);
            for (auto& mp4_url : mp4_urls) {
                Value f = Value::object({{"url", Value(mp4_url)}});
                auto m = findall_regex(R"((\d+)_(\d+)_(\d+))", mp4_url);
                if (!m.empty() && m[0].size() > 3) {
                    long long tbr = std::stoll(m[0][3]);
                    f.set("width", Value(static_cast<double>(std::stoll(m[0][1]))));
                    f.set("height", Value(static_cast<double>(std::stoll(m[0][2]))));
                    f.set("tbr", Value(static_cast<double>(tbr)));
                    f.set("format_id", Value("mp4-" + std::to_string(tbr)));
                }
                formats.as_array().push_back(f);
            }
        }
        if (formats.as_array().empty()) {
            if (const Value* props = jget(*data, "streamConfiguration")) {
                if (const Value* plist = jget(*props, "properties")) {
                    if (plist->is_array()) {
                        for (const Value& p : plist->as_array()) {
                            if (p.is_string() && p.as_string() == "geoblocked") {
                                std::string country = host;
                                size_t dot = country.rfind('.');
                                if (dot != std::string::npos) country = country.substr(dot + 1);
                                size_t slash = country.find('/');
                                if (slash != std::string::npos) country = country.substr(0, slash);
                                std::transform(country.begin(), country.end(), country.begin(),
                                               [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
                                throw GeoRestrictedError("Video is geo-restricted", {country});
                            }
                        }
                    }
                }
            }
        }
        std::string thumbnail;
        if (const Value* images = jget(*data, "images")) {
            if (auto main = jstr(*images, "main")) thumbnail = *main + "?t[]=900x506q80";
        }
        return Value::object({
            {"id", Value(video_id)},
            {"title", str_or_null(jstr(*data, "title"))},
            {"description", str_or_null(jstr(*data, "description"))},
            {"thumbnail", Value(thumbnail)},
            {"timestamp", ll_or_null(jint_opt(jget(*data, "published")))},
            {"duration", num_or_null(fnum_opt(jget(*data, "duration")).has_value()
                                         ? std::optional<double>(*fnum_opt(jget(*data, "duration")) / 1000.0)
                                         : std::nullopt)},
            {"view_count", ll_or_null(jint_opt(jget(*data, "displays")))},
            {"is_live", Value(is_live)},
            {"formats", formats},
        });
    }
};

class BTArticleIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "BTArticle"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?bt\.no/(?:[^/]+/)+(?P<id>[^/]+)-\d+\.html)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string display_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, display_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto video_id = rx_opt(ctx, {R"(<video[^>]+data-id=\"(\d+)\")"}, *webpage, "video id");
        if (!video_id) throw RegexNotFoundError("Unable to extract video id");
        return url_result("bttv:" + *video_id, "VGTV");
    }
};

class BTVestlendingenIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "BTVestlendingen"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?bt\.no/spesial/vestlendingen/#!/(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        return url_result("bttv:" + match_id(url).value_or(""), "VGTV");
    }
};

// ---- ViceIE / ViceShowIE / ViceArticleIE ----
// Python: ViceIE also inherits AdobePassIE for locked videos
// (_get_mvpd_resource / _extract_mvpd_auth); the AdobePass flow is not
// ported, so locked videos raise instead of authenticating.

Value vice_call_api(ExtractContext& ctx, const std::string& resource,
                    const std::string& resource_key, const std::string& resource_id,
                    const std::string& locale, const std::string& fields,
                    const std::string& args = "") {
    std::string query = "{\n  " + resource + "(locale: \"" + locale + "\", " + resource_key +
                        ": \"" + resource_id + "\"" + args + ") {\n    " + fields + "\n  }\n}";
    auto data = ctx.json("https://video.vice.com/api/v1/graphql", resource_id, true, std::nullopt,
                         {{"query", {query}}});
    if (!data) throw ExtractorError("Unable to download Vice API JSON");
    const Value* d = jget(*data, "data");
    const Value* res = d ? jget(*d, resource) : nullptr;
    if (!res) throw ExtractorError("No " + resource + " in Vice API response");
    return *res;
}

class ViceIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Vice"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"(https?://(?:(?:video|vms)\.vice|(?:www\.)?vice(?:land|tv))\.com/(?P<locale>[^/]+)/(?:video/[^/]+|embed)/(?P<id>[\da-f]{24}))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [groups, pos] = match_valid_url(url);
        std::string locale = groups.count("locale") ? groups.at("locale") : "";
        std::string video_id = groups.count("id") ? groups.at("id") : "";
        auto videos = vice_call_api(ctx, "videos", "id", video_id, locale,
                                    "body\n    locked\n    rating\n    thumbnail_url\n    title");
        if (!videos.is_array() || videos.as_array().empty())
            throw ExtractorError("No video in Vice API response");
        const Value& video = videos.as_array()[0];
        std::string title = trim(jstr(video, "title").value_or(""));
        auto rating = jstr(video, "rating");
        bool locked = jget(video, "locked") && jget(video, "locked")->is_bool() &&
                      jget(video, "locked")->as_bool();
        if (locked)
            throw ExtractorError("This video is locked (AdobePass MVPD auth is not ported)", true);
        long long exp = static_cast<long long>(std::time(nullptr)) + 1440;
        std::string sign_input = video_id + ":GET:" + std::to_string(exp);
        std::map<std::string, std::string> query = {
            {"exp", std::to_string(exp)},
            {"sign", sha512_hex(sign_input)},
            {"skipadstitching", "1"},
            {"platform", "desktop"},
            {"rn", std::to_string(10000 + (std::rand() % 90001))},
        };
        auto preplay = ctx.json("https://vms.vice.com/" + locale + "/video/preplay/" + video_id,
                                video_id, true, std::nullopt, query);
        if (!preplay) throw ExtractorError("Unable to download preplay JSON");
        const Value* video_data = jget(*preplay, "video");
        if (!video_data) throw ExtractorError("No video in preplay JSON");
        auto play_url = jstr(*preplay, "playURL");
        if (!play_url) throw ExtractorError("No playURL in preplay JSON");
        M3u8Opts o;
        o.ext = "mp4";
        o.entry_protocol = "m3u8_native";
        auto formats = ctx.m3u8_formats(*play_url, video_id, o);
        const Value* episode = jget(*video_data, "episode");
        const Value* channel = jget(*video_data, "channel");
        const Value* season = jget(*video_data, "season");
        Value subtitles = Value::object({});
        if (const Value* subs = jget(*preplay, "subtitleURLs")) {
            if (subs->is_array()) {
                for (const Value& sub : subs->as_array()) {
                    auto cc_url = jstr(sub, "url");
                    if (!cc_url) continue;
                    std::string lang = "en";
                    if (const Value* langs = jget(sub, "languages")) {
                        if (langs->is_array() && !langs->as_array().empty()) {
                            if (auto lc = jstr(langs->as_array()[0], "language_code")) lang = *lc;
                        }
                    }
                    Value arr = subtitles.find(lang) ? *subtitles.find(lang) : Value::array({});
                    arr.as_array().push_back(Value::object({{"url", Value(*cc_url)}}));
                    subtitles.set(lang, arr);
                }
            }
        }
        std::optional<std::string> series;
        if (const Value* show = jget(*video_data, "show")) {
            if (const Value* base = jget(*show, "base")) series = jstr(*base, "display_title");
        }
        std::optional<int> age_limit = parse_age_limit(
            jstr(*video_data, "video_rating").value_or(rating.value_or("")));
        return Value::object({
            {"formats", fmt_array(formats)},
            {"id", Value(video_id)},
            {"title", Value(title)},
            {"description", str_or_null(clean_html(jstr(video, "body")))},
            {"thumbnail", str_or_null(jstr(video, "thumbnail_url"))},
            {"duration", ll_or_null(jint_opt(jget(*video_data, "video_duration")))},
            {"timestamp", ll_or_null(jint_opt(jget(*video_data, "created_at")).has_value()
                                         ? std::optional<long long>(*jint_opt(jget(*video_data, "created_at")) / 1000)
                                         : std::nullopt)},
            {"age_limit", age_limit ? Value(static_cast<double>(*age_limit)) : Value()},
            {"series", series ? Value(*series) : Value()},
            {"episode_number", episode ? ll_or_null(jint_opt(jget(*episode, "episode_number"))) : Value()},
            {"episode_id", episode ? str_or_null(jstr_or_num(*episode, "id").value_or(
                                      jstr_or_num(*video_data, "episode_id").value_or(""))) : Value()},
            {"season_number", season ? ll_or_null(jint_opt(jget(*season, "season_number"))) : Value()},
            {"season_id", season ? str_or_null(jstr_or_num(*season, "id").value_or(
                                    jstr_or_num(*video_data, "season_id").value_or(""))) : Value()},
            {"uploader", channel ? str_or_null(jstr(*channel, "name")) : Value()},
            {"uploader_id", channel ? str_or_null(jstr_or_num(*channel, "id").value_or("")) : Value()},
            {"subtitles", subtitles},
        });
    }
};

class ViceShowIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "ViceShow"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"(https?://(?:video\.vice|(?:www\.)?vice(?:land|tv))\.com/(?P<locale>[^/]+)/show/(?P<id>[^/?#&]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [groups, pos] = match_valid_url(url);
        std::string locale = groups.count("locale") ? groups.at("locale") : "";
        std::string display_id = groups.count("id") ? groups.at("id") : "";
        auto shows = vice_call_api(ctx, "shows", "slug", display_id, locale, "dek\n    id\n    title");
        if (!shows.is_array() || shows.as_array().empty())
            throw ExtractorError("No show in Vice API response");
        const Value& show = shows.as_array()[0];
        std::string show_id = jstr(show, "id").value_or("");
        Value entries = Value::array({});
        // Python uses OnDemandPagedList (lazy); the C++ port fetches
        // eagerly until an empty page.
        for (long long page = 0;; ++page) {
            auto videos = vice_call_api(ctx, "videos", "show_id", show_id, locale,
                                        "body\n    id\n    url",
                                        ", page: " + std::to_string(page + 1) + ", per_page: 25");
            if (!videos.is_array() || videos.as_array().empty()) break;
            for (const Value& video : videos.as_array()) {
                auto u = jstr(video, "url");
                if (!u) continue;
                entries.as_array().push_back(
                    url_result(*u, "Vice", jstr_or_num(video, "id")));
            }
        }
        return playlist_result(entries, show_id, jstr(show, "title"), jstr(show, "dek"));
    }
};

class ViceArticleIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "ViceArticle"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?vice\.com/(?P<locale>[^/]+)/article/(?:[0-9a-z]{6}/)?(?P<id>[^?#]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [groups, pos] = match_valid_url(url);
        std::string locale = groups.count("locale") ? groups.at("locale") : "";
        std::string display_id = groups.count("id") ? groups.at("id") : "";
        auto articles = vice_call_api(ctx, "articles", "slug", display_id, locale,
                                      "body\n    embed_code");
        if (!articles.is_array() || articles.as_array().empty())
            throw ExtractorError("No article in Vice API response");
        const Value& article = articles.as_array()[0];
        std::string body = jstr(article, "body").value_or("");
        auto make_res = [&](const std::string& video_url, const std::string& key) {
            Value out = Value::object({
                {"_type", Value("url_transparent")},
                {"url", Value(video_url)},
                {"display_id", Value(display_id)},
                {"ie_key", Value(key)},
            });
            return out;
        };
        if (auto vice_url = vice_embed_url(body)) return make_res(*vice_url, "Vice");
        if (auto yt_url = youtube_embed_url(body)) return make_res(*yt_url, "Youtube");
        std::string embed_code = jstr(article, "embed_code").value_or("");
        auto video_url = rx_opt(ctx, {R"(data-video-url=\"([^\"]+)\")"}, embed_code, "video URL");
        if (!video_url) throw RegexNotFoundError("Unable to extract video URL");
        return make_res(*video_url, "Vice");
    }
};

// ---- ViddlerIE ----

class ViddlerIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Viddler"; }
    bool working() const override { return false; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?viddler\.com/(?:v|embed|player)/(?P<id>[a-z0-9]+)(?:.+?\bsecret=(\d+))?)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [groups, pos] = match_valid_url(url);
        std::string video_id = groups.count("id") ? groups.at("id") : "";
        std::string secret = pos.size() > 2 ? pos[2] : "";
        std::map<std::string, std::string> query = {
            {"video_id", video_id},
            {"key", "v0vhrt7bg2xq1vyxhkct"},
        };
        if (!secret.empty()) query["secret"] = secret;
        auto data = ctx.json("http://api.viddler.com/api/v2/viddler.videos.getPlaybackDetails.json",
                             video_id, true, std::nullopt, query,
                             {{"Referer", url}});
        if (!data) throw ExtractorError("Unable to download playback details");
        const Value* video = jget(*data, "video");
        if (!video) throw ExtractorError("No video in API response");
        Value formats = Value::array({});
        if (const Value* files = jget(*video, "files")) {
            if (files->is_array()) {
                for (const Value& filed : files->as_array()) {
                    if (!filed.is_object()) continue;
                    if (jstr(filed, "status").value_or("ready") != "ready") continue;
                    std::string format_id = jstr(filed, "profile_id").value_or(jstr(filed, "profile_name").value_or(""));
                    Value f = Value::object({
                        {"format_id", Value(format_id)},
                        {"format_note", str_or_null(jstr(filed, "profile_name"))},
                        {"url", Value(proto_relative_url(jstr(filed, "url").value_or("")))},
                        {"width", ll_or_null(jint_opt(jget(filed, "width")))},
                        {"height", ll_or_null(jint_opt(jget(filed, "height")))},
                        {"filesize", ll_or_null(jint_opt(jget(filed, "size")))},
                        {"ext", str_or_null(jstr(filed, "ext"))},
                        {"source_preference", Value(-1.0)},
                    });
                    formats.as_array().push_back(f);
                    if (auto cdn = jstr(filed, "cdn_url")) {
                        Value g = f.deep_copy();
                        g.set("url", Value(proto_relative_url(*cdn, "http:")));
                        g.set("format_id", Value(format_id + "-cdn"));
                        g.set("source_preference", Value(1.0));
                        formats.as_array().push_back(g);
                    }
                    if (auto html5 = jstr(filed, "html5_video_source")) {
                        Value g = f.deep_copy();
                        g.set("url", Value(proto_relative_url(*html5)));
                        g.set("format_id", Value(format_id + "-html5"));
                        g.set("source_preference", Value(0.0));
                        formats.as_array().push_back(g);
                    }
                }
            }
        }
        Value categories = Value::array({});
        if (const Value* tags = jget(*video, "tags")) {
            if (tags->is_array()) {
                for (const Value& t : tags->as_array()) {
                    if (auto txt = jstr(t, "text")) categories.as_array().push_back(Value(*txt));
                }
            }
        }
        return Value::object({
            {"id", Value(video_id)},
            {"title", str_or_null(jstr(*video, "title"))},
            {"formats", formats},
            {"description", str_or_null(jstr(*video, "description"))},
            {"timestamp", ll_or_null(jint_opt(jget(*video, "upload_time")))},
            {"thumbnail", str_or_null(jstr(*video, "thumbnail_url").has_value()
                                          ? std::optional<std::string>(proto_relative_url(*jstr(*video, "thumbnail_url")))
                                          : std::nullopt)},
            {"uploader", str_or_null(jstr(*video, "author"))},
            {"duration", num_or_null(fnum_opt(jget(*video, "length")))},
            {"view_count", ll_or_null(jint_opt(jget(*video, "view_count")))},
            {"comment_count", ll_or_null(jint_opt(jget(*video, "comment_count")))},
            {"categories", categories},
        });
    }
};

// ---- VideaIE ----
// Python's encrypted (RC4) branch needs the response header x-videa-xs
// from _download_webpage_handle; the injected fetcher carries no headers,
// so only the plain-XML branch is ported (the RC4 path throws).

class VideaIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Videa"; }
    std::string valid_url() const override {
        return R"(https?://videa(?:kid)?\.hu/(?:videok/(?:[^/]+/)*[^?#&]+-|(?:videojs_)?player\?.*?\bv=|player/v/)(?P<id>[^?#&]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        static const std::string kStaticSecret = "xHb0ZvME5q8CBcoQi6AngerDu3FGO9fkUlwPmLVY_RTzj2hJIS4NasXWKy1td7p";
        std::string video_id = match_id(url).value_or("");
        auto video_page = ctx.webpage(url, video_id);
        if (!video_page) throw ExtractorError("Unable to download webpage");
        std::string player_url;
        std::optional<std::string> player_page;
        if (url.find("videa.hu/player") != std::string::npos) {
            player_url = url;
            player_page = video_page;
        } else {
            auto iframe = rx_opt(ctx, {R"(<iframe.*?src=\"(/player\?[^\"]+)\")"}, *video_page, "player url");
            if (!iframe) throw RegexNotFoundError("Unable to extract player url");
            auto joined = urljoin(url, *iframe);
            player_url = joined.value_or(*iframe);
            player_page = ctx.webpage(player_url, video_id);
            if (!player_page) throw ExtractorError("Unable to download player page");
        }
        auto nonce = rx_opt(ctx, {R"(_xt\s*=\s*\"([^\"]+)\")"}, *player_page, "nonce");
        if (!nonce) throw RegexNotFoundError("Unable to extract nonce");
        std::string l = nonce->substr(0, 32);
        std::string s = nonce->size() > 32 ? nonce->substr(32) : "";
        std::string result;
        for (size_t i = 0; i < 32; ++i) {
            size_t idx = kStaticSecret.find(l[i]);
            if (idx == std::string::npos) throw ExtractorError("Invalid nonce");
            long long j = static_cast<long long>(i) - (static_cast<long long>(idx) - 31);
            if (j < 0 || j >= static_cast<long long>(s.size()))
                throw ExtractorError("Invalid nonce");
            result += s[static_cast<size_t>(j)];
        }
        static const char* kAlnum = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
        std::string random_seed;
        for (int i = 0; i < 8; ++i) random_seed += kAlnum[std::rand() % 62];
        std::map<std::string, std::string> query = {
            {"_s", random_seed},
            {"_t", result.substr(0, 16)},
        };
        // _download_webpage_handle('http://videa.hu/player/xml', query=query)
        auto b64_info = ctx.webpage("http://videa.hu/player/xml", video_id, true, std::nullopt, query);
        if (!b64_info) throw ExtractorError("Unable to download player XML");
        std::string xml_text;
        if (b64_info->rfind("<?xml", 0) == 0) {
            xml_text = *b64_info;
        } else {
            throw ExtractorError("Videa RC4-encrypted player XML needs the x-videa-xs response header, which the injected fetcher does not provide", true);
        }
        auto doc = parse_xml(xml_text);
        if (!doc) throw ExtractorError("Unable to parse player XML");
        const XmlNode* video = doc->find_path("./video");
        if (!video) {
            auto err = doc->xpath_text({"./error"});
            throw ExtractorError(err.value_or("Unknown Videa error"), true);
        }
        const XmlNode* sources = doc->find_path("./video_sources");
        if (!sources) throw ExtractorError("No video sources in player XML");
        const XmlNode* hash_values = doc->find_path("./hash_values");
        std::string title = video->xpath_text({"./title"}).value_or("");
        Value formats = Value::array({});
        for (const XmlNode* source : sources->find_children("video_source")) {
            std::string source_url = trim(source->text);
            auto source_name = source->attr("name");
            auto source_exp = source->attr("exp");
            if (source_url.empty() || !source_name) continue;
            std::optional<std::string> hash_value;
            if (hash_values) hash_value = hash_values->xpath_text({"hash_value_" + *source_name});
            if (hash_value && source_exp) {
                source_url = update_url_query(source_url, {{"md5", {*hash_value}}, {"expires", {*source_exp}}});
            }
            Value f = Value::object({
                {"url", Value(proto_relative_url(source_url))},
                {"ext", Value(mimetype2ext(source->attr("mimetype")).value_or("mp4"))},
                {"format_id", Value(*source_name)},
                {"vcodec", str_or_null(parse_codecs(source->attr("codecs").value_or("")).vcodec)},
                {"acodec", str_or_null(parse_codecs(source->attr("codecs").value_or("")).acodec)},
            });
            if (auto w = source->attr("width")) {
                if (auto n = int_or_none(Value(*w))) f.set("width", Value(static_cast<double>(*n)));
            }
            if (auto h = source->attr("height")) {
                if (auto n = int_or_none(Value(*h))) f.set("height", Value(static_cast<double>(*n)));
            }
            formats.as_array().push_back(f);
        }
        auto thumbnail = video->xpath_text({"./poster_src"});
        std::optional<int> age_limit;
        if (auto is_adult = video->xpath_text({"./is_adult_content"})) {
            age_limit = *is_adult == "1" ? 18 : 0;
        }
        return Value::object({
            {"id", Value(video_id)},
            {"title", Value(title)},
            {"thumbnail", thumbnail ? Value(proto_relative_url(*thumbnail)) : Value()},
            {"duration", ll_or_null(int_or_none(Value(video->xpath_text({"./duration"}).value_or(""))))},
            {"age_limit", age_limit ? Value(static_cast<double>(*age_limit)) : Value()},
            {"formats", formats},
        });
    }
};

// ---- VideocampusSachsenIE / ViMPPlaylistIE ----

class VideocampusSachsenIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "VideocampusSachsen"; }
    std::string valid_url() const override {
        return R"(https?://(?P<host>bergauf\.tv|campus\.demo\.vimp\.com|corporate\.demo\.vimp\.com|dancehalldatabase\.com|drehzahl\.tv|educhannel\.hs-gesundheit\.de|emedia\.ls\.haw-hamburg\.de|globale-evolution\.net|hohu\.tv|htvideos\.hightechhigh\.org|k210039\.vimp\.mivitec\.net|media\.cmslegal\.com|media\.fh-swf\.de|media\.hs-furtwangen\.de|media\.hwr-berlin\.de|mediathek\.dkfz\.de|mediathek\.htw-berlin\.de|mediathek\.polizei-bw\.de|medien\.hs-merseburg\.de|mitmedia\.manukau\.ac\.nz|mportal\.europa-uni\.de|pacific\.demo\.vimp\.com|slctv\.com|streaming\.prairiesouth\.ca|tube\.isbonline\.cn|univideo\.uni-kassel\.de|ursula2\.genetics\.emory\.edu|ursulablicklevideoarchiv\.com|v\.agrarumweltpaedagogik\.at|video\.eplay-tv\.de|video\.fh-dortmund\.de|video\.hs-nb\.de|video\.hs-offenburg\.de|video\.hs-pforzheim\.de|video\.hspv\.nrw\.de|video\.irtshdf\.fr|video\.pareygo\.de|video\.tu-dortmund\.de|video\.tu-freiberg\.de|videocampus\.sachsen\.de|videoportal\.uni-freiburg\.de|videoportal\.vm\.uni-freiburg\.de|videos\.duoc\.cl|videos\.uni-paderborn\.de|vimp-bemus\.udk-berlin\.de|vimp\.aekwl\.de|vimp\.hs-mittweida\.de|vimp\.landesfilmdienste\.de|vimp\.oth-regensburg\.de|vimp\.ph-heidelberg\.de|vimp\.sma-events\.com|vimp\.weka-fachmedien\.de|vimpdesk\.com|webtv\.univ-montp3\.fr|www\.b-tu\.de/media|www\.bergauf\.tv|www\.bigcitytv\.de|www\.cad-videos\.de|www\.drehzahl\.tv|www\.hohu\.tv|www\.hsbi\.de/medienportal|www\.logistic\.tv|www\.orvovideo\.com|www\.printtube\.co\.uk|www\.rwe\.tv|www\.salzi\.tv|www\.signtube\.co\.uk|www\.twb-power\.com|www\.wenglor-media\.com|www2\.univ-sba\.dz)/(?:m/(?P<tmp_id>[0-9a-f]+)|(?:category/)?video/(?P<display_id>[\w-]+)/(?P<id>[0-9a-f]{32})|media/embed.*(?:\?|&)key=(?P<embed_id>[0-9a-f]{32}&?)))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [groups, pos] = match_valid_url(url);
        std::string host = groups.count("host") ? groups.at("host") : "";
        std::string video_id = groups.count("id") ? groups.at("id") : "";
        std::string tmp_id = groups.count("tmp_id") ? groups.at("tmp_id") : "";
        std::string display_id = groups.count("display_id") ? groups.at("display_id") : "";
        std::string embed_id = groups.count("embed_id") ? groups.at("embed_id") : "";
        auto webpage = ctx.webpage(url, video_id.empty() ? tmp_id : video_id, false);
        std::string page = webpage.value_or("");
        if (video_id.empty()) {
            if (!embed_id.empty()) {
                video_id = embed_id;
                if (!video_id.empty() && video_id.back() == '&') video_id.pop_back();
            } else {
                std::string pat = "src=\"https?://" + host + "/media/embed.*(?:\\?|&)key=([0-9a-f]+)&?";
                auto found = rx_opt(ctx, {pat}, page, "video_id");
                if (!found) throw RegexNotFoundError("Unable to extract video_id");
                video_id = *found;
            }
        }
        std::optional<std::string> title;
        std::optional<std::string> description;
        std::optional<std::string> thumbnail;
        if (display_id.empty() && tmp_id.empty()) {
            title = rx_opt(ctx, {R"(<video-js[^>]* data-piwik-title=\"([^\"<]+)\")"}, page, "title");
        } else {
            title = html_search_meta({"og:title", "twitter:title", "title"}, page, std::nullopt, nonfatal_opts(ctx));
            description = html_search_meta({"og:description", "twitter:description", "description"}, page, std::nullopt, nonfatal_opts(ctx));
            thumbnail = html_search_meta({"og:image", "twitter:image"}, page, std::nullopt, nonfatal_opts(ctx));
        }
        Value formats = Value::array({});
        Value subtitles = Value::object({});
        try {
            M3u8Opts o;
            o.ext = "mp4";
            o.m3u8_id = "hls";
            auto res = ctx.m3u8_formats_and_subtitles(
                "https://" + host + "/media/hlsMedium/key/" + video_id + "/format/auto/ext/mp4/learning/0/path/m3u8",
                video_id, o);
            formats = fmt_array(res.first);
            subtitles = res.second;
        } catch (const ExtractorError&) {
            // Python only falls back on HTTP 404/500; the C++ port has no
            // status on fetch errors, so any m3u8 failure falls back.
        }
        formats.as_array().push_back(Value::object({
            {"url", Value("https://" + host + "/getMedium/" + video_id + ".mp4")}}));
        return Value::object({
            {"id", Value(video_id)},
            {"title", title ? Value(*title) : Value()},
            {"description", description ? Value(*description) : Value()},
            {"thumbnail", thumbnail ? Value(*thumbnail) : Value()},
            {"display_id", display_id.empty() ? Value() : Value(display_id)},
            {"formats", formats},
            {"subtitles", subtitles},
        });
    }
};

class ViMPPlaylistIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "ViMPPlaylist"; }
    std::string valid_url() const override {
        return R"((?P<host>https?://(?:bergauf\.tv|campus\.demo\.vimp\.com|corporate\.demo\.vimp\.com|dancehalldatabase\.com|drehzahl\.tv|educhannel\.hs-gesundheit\.de|emedia\.ls\.haw-hamburg\.de|globale-evolution\.net|hohu\.tv|htvideos\.hightechhigh\.org|k210039\.vimp\.mivitec\.net|media\.cmslegal\.com|media\.fh-swf\.de|media\.hs-furtwangen\.de|media\.hwr-berlin\.de|mediathek\.dkfz\.de|mediathek\.htw-berlin\.de|mediathek\.polizei-bw\.de|medien\.hs-merseburg\.de|mitmedia\.manukau\.ac\.nz|mportal\.europa-uni\.de|pacific\.demo\.vimp\.com|slctv\.com|streaming\.prairiesouth\.ca|tube\.isbonline\.cn|univideo\.uni-kassel\.de|ursula2\.genetics\.emory\.edu|ursulablicklevideoarchiv\.com|v\.agrarumweltpaedagogik\.at|video\.eplay-tv\.de|video\.fh-dortmund\.de|video\.hs-nb\.de|video\.hs-offenburg\.de|video\.hs-pforzheim\.de|video\.hspv\.nrw\.de|video\.irtshdf\.fr|video\.pareygo\.de|video\.tu-dortmund\.de|video\.tu-freiberg\.de|videocampus\.sachsen\.de|videoportal\.uni-freiburg\.de|videoportal\.vm\.uni-freiburg\.de|videos\.duoc\.cl|videos\.uni-paderborn\.de|vimp-bemus\.udk-berlin\.de|vimp\.aekwl\.de|vimp\.hs-mittweida\.de|vimp\.landesfilmdienste\.de|vimp\.oth-regensburg\.de|vimp\.ph-heidelberg\.de|vimp\.sma-events\.com|vimp\.weka-fachmedien\.de|vimpdesk\.com|webtv\.univ-montp3\.fr|www\.b-tu\.de/media|www\.bergauf\.tv|www\.bigcitytv\.de|www\.cad-videos\.de|www\.drehzahl\.tv|www\.hohu\.tv|www\.hsbi\.de/medienportal|www\.logistic\.tv|www\.orvovideo\.com|www\.printtube\.co\.uk|www\.rwe\.tv|www\.salzi\.tv|www\.signtube\.co\.uk|www\.twb-power\.com|www\.wenglor-media\.com|www2\.univ-sba\.dz))/(?:(?P<mode1>album)/view/aid/(?P<album_id>[0-9]+)|(?P<mode2>category|channel)/(?P<name>[\w-]+)/(?P<channel_id>[0-9]+)|(?P<mode3>tag)/(?P<tag_id>[0-9]+)))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [groups, pos] = match_valid_url(url);
        std::string host = groups.count("host") ? groups.at("host") : "";
        std::string album_id = groups.count("album_id") ? groups.at("album_id") : "";
        std::string name = groups.count("name") ? groups.at("name") : "";
        std::string channel_id = groups.count("channel_id") ? groups.at("channel_id") : "";
        std::string tag_id = groups.count("tag_id") ? groups.at("tag_id") : "";
        std::string mode1 = groups.count("mode1") ? groups.at("mode1") : "";
        std::string mode2 = groups.count("mode2") ? groups.at("mode2") : "";
        std::string mode3 = groups.count("mode3") ? groups.at("mode3") : "";
        std::string mode = !mode1.empty() ? mode1 : (!mode2.empty() ? mode2 : mode3);
        std::string playlist_id = !album_id.empty() ? album_id : (!channel_id.empty() ? channel_id : tag_id);
        auto webpage = ctx.webpage(url, playlist_id, false);
        std::string page = webpage.value_or("");
        std::optional<std::string> title = html_search_meta({"title"}, page, std::nullopt, nonfatal_opts(ctx));
        if (!title) title = html_extract_title(page);
        std::string url_part;
        if (!album_id.empty()) url_part = "aid/" + album_id;
        else if (mode == "category") url_part = "category/" + name + "/category_id/" + channel_id;
        else if (mode == "channel") url_part = "title/" + name + "/channel/" + channel_id;
        else url_part = "tag/" + tag_id;
        std::string context = !album_id.empty() ? "4" : (mode == "category" ? "1" : (mode == "album" ? "3" : "0"));
        std::vector<std::pair<std::string, std::vector<std::string>>> post_params = {
            {"vars[mode]", {mode}},
            {"vars[" + mode + "]", {playlist_id}},
            {"vars[context]", {context}},
            {"vars[context_id]", {playlist_id}},
            {"vars[layout]", {"thumb"}},
            {"vars[per_page][thumb]", {"10"}},
        };
        std::string post_data;
        {
            auto encoded = urlencode_postdata(post_params);
            post_data.assign(reinterpret_cast<const char*>(encoded.data()), encoded.size());
        }
        Value entries = Value::array({});
        // Python uses OnDemandPagedList (lazy); the C++ port fetches
        // eagerly until a page yields no video URLs.
        for (long long page_no = 0;; ++page_no) {
            std::map<std::string, std::string> query = {
                {"page", std::to_string(page_no)},
                {"page_only", "1"},
            };
            auto ajax = download_webpage(ctx.fetch, host + "/media/ajax/component/boxList/" + url_part,
                                         playlist_id, std::nullopt, false, post_data, {}, query);
            if (!ajax) break;
            auto urls = findall_group(R"RX("([^"]*/video/[^"]+)")RX", *ajax);
            if (urls.empty()) break;
            for (auto& u : urls)
                entries.as_array().push_back(url_result(host + u, "VideocampusSachsen"));
        }
        return playlist_result(entries, mode + "-" + playlist_id, title);
    }
};

// ---- VideoPressIE ----
// Python sends random_birthday() params (random date); the C++ port sends
// a fixed adult birthday (1990-01-01), which satisfies the age gate the
// same way.

class VideoPressIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "VideoPress"; }
    std::string valid_url() const override {
        return R"(https?://video(?:\.word)?press\.com/embed/(?P<id>[\da-zA-Z]{8}))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        std::map<std::string, std::string> query = {
            {"birth_year", "1990"},
            {"birth_month", "1"},
            {"birth_day", "1"},
            {"fields", "description,duration,file_url_base,files,height,original,poster,rating,title,upload_date,width"},
        };
        auto video = ctx.json("https://public-api.wordpress.com/rest/v1.1/videos/" + video_id,
                              video_id, true, std::nullopt, query);
        if (!video) throw ExtractorError("Unable to download video info");
        std::string title = jstr(*video, "title").value_or("");
        std::string base_url_str;
        if (const Value* fub = jget(*video, "file_url_base")) {
            base_url_str = jstr(*fub, "https").value_or(jstr(*fub, "http").value_or(""));
        }
        static const std::vector<std::string> kQualities = {"std", "dvd", "hd"};
        Value formats = Value::array({});
        if (const Value* files = jget(*video, "files")) {
            if (files->is_object()) {
                for (const auto& [format_id, f] : files->as_object()) {
                    if (!f.is_object()) continue;
                    for (const auto& [ext, path] : f.as_object()) {
                        if (ext != "mp4" && ext != "ogg") continue;
                        if (!path.is_string()) continue;
                        auto joined = urljoin(base_url_str, path.as_string());
                        formats.as_array().push_back(Value::object({
                            {"url", Value(joined.value_or(path.as_string()))},
                            {"format_id", Value(format_id + "-" + ext)},
                            {"ext", Value(determine_ext(path.as_string(), ext).value_or(ext))},
                            {"quality", Value(static_cast<double>(quality_of(kQualities, format_id)))},
                        }));
                    }
                }
            }
        }
        if (auto original = jstr(*video, "original")) {
            formats.as_array().push_back(Value::object({
                {"url", Value(*original)},
                {"format_id", Value("original")},
                {"quality", Value(3.0)},
                {"width", ll_or_null(jint_opt(jget(*video, "width")))},
                {"height", ll_or_null(jint_opt(jget(*video, "height")))},
            }));
        }
        std::optional<int> age_limit;
        if (const Value* rating = jget(*video, "rating")) age_limit = parse_age_limit(*rating);
        std::optional<double> duration_ms = fnum_opt(jget(*video, "duration"));
        return Value::object({
            {"id", Value(video_id)},
            {"title", Value(title)},
            {"description", str_or_null(jstr(*video, "description"))},
            {"thumbnail", str_or_null(jstr(*video, "poster"))},
            {"duration", duration_ms ? Value(*duration_ms / 1000.0) : Value()},
            {"timestamp", ll_or_null(unified_timestamp(jstr(*video, "upload_date").value_or("")))},
            {"age_limit", age_limit ? Value(static_cast<double>(*age_limit)) : Value()},
            {"formats", formats},
        });
    }
};

// ---- VidflexIE ----

class VidflexIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Vidflex"; }
    std::string valid_url() const override {
        return R"(https?://(?:[^.]+\.vidflex\.tv|(?:www\.)?acactv\.ca|(?:www\.)?albertalacrossetv\.com|(?:www\.)?cjfltv\.com|(?:www\.)?figureitoutbaseball\.com|(?:www\.)?ocaalive\.com|(?:www\.)?pegasussports\.tv|(?:www\.)?praxisseries\.ca|(?:www\.)?silenticetv\.com|(?:www\.)?tuffhedemantv\.com|(?:www\.)?watchfuntv\.com|live\.ofsaa\.on\.ca|tv\.procoro\.ca|tv\.realcastmedia\.net|tv\.fringetheatre\.ca|video\.haisla\.ca|video\.hockeycanada\.ca|video\.huuayaht\.org|video\.turningpointensemble\.ca|videos\.livingworks\.net|videos\.telusworldofscienceedmonton\.ca|watch\.binghamtonbulldogs\.com|watch\.rekindle\.tv|watch\.wpca\.com)/[a-z]{2}(?:-[a-z]{2})?/c/[\w-]+\.(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        // Python uses a tempered-greedy content_api regex; the C++ port
        // uses a plain quoted-URL pattern (same result for normal URLs).
        auto data_url = rx_opt(ctx, {R"(content_api:\s*[\"'](https?://[^\"']+?)[\"'])"}, *webpage, "content api url");
        if (!data_url) throw RegexNotFoundError("Unable to extract content api url");
        auto data = ctx.json(*data_url, video_id);
        if (!data) throw ExtractorError("Unable to download content JSON");
        Value media_config;
        if (const Value* config = jget(*data, "config")) {
            if (config->is_string()) {
                try {
                    auto decoded = base64_decode_str(config->as_string());
                    auto parsed = parse_json_ie(decoded, video_id, nullptr, false);
                    if (parsed && parsed->is_object()) media_config = *parsed;
                } catch (...) {
                }
            }
        }
        Value formats = Value::array({});
        const Value* media = jget(media_config, "media");
        const Value* source = media ? jget(*media, "source") : nullptr;
        if (source && source->is_array()) {
            for (const Value& media_source : source->as_array()) {
                auto media_url = url_or_none(jstr(media_source, "src").value_or(""));
                if (!media_url) continue;
                auto media_type = mimetype2ext(jstr(media_source, "type").value_or(""));
                if (media_type == "m3u8") {
                    M3u8Opts o;
                    o.fatal = false;
                    o.m3u8_id = "hls";
                    auto fmts = ctx.m3u8_formats(*media_url, video_id, o);
                    for (auto& f : fmts) formats.as_array().push_back(f);
                } else if (media_type == "mp4") {
                    auto bitrate = rx_opt(ctx, {R"(_(\d+)k\.mp4)"}, *media_url, "bitrate");
                    std::string fid = "http";
                    if (bitrate) fid += "-" + *bitrate;
                    formats.as_array().push_back(Value::object({
                        {"format_id", Value(fid)},
                        {"url", Value(*media_url)},
                        {"ext", Value("mp4")},
                        {"tbr", bitrate ? ll_or_null(int_or_none(Value(*bitrate))) : Value()},
                    }));
                } else {
                    formats.as_array().push_back(Value::object({
                        {"url", Value(*media_url)},
                        {"ext", Value(media_type.value_or(""))},
                    }));
                }
            }
        }
        std::string cleaned = *webpage;
        {
            const std::string from = "/*<![CDATA[*/";
            size_t p;
            while ((p = cleaned.find(from)) != std::string::npos) cleaned.erase(p, from.size());
        }
        {
            const std::string from = "/*]]>*/";
            size_t p;
            while ((p = cleaned.find(from)) != std::string::npos) cleaned.erase(p, from.size());
        }
        Value info = search_json_ld(cleaned, video_id);
        info.set("id", Value(video_id));
        info.set("formats", formats);
        return info;
    }
};

// ---- VidioIE / VidioPremierIE / VidioLiveIE ----
// Python: _initialize_pre_login POSTs to /auth for the API key and
// _perform_login does the login; the C++ port has no login flow and
// fetches the API key lazily on each API call instead.

std::string vidio_api_key(ExtractContext& ctx) {
    auto auth = download_json(ctx.fetch, "https://www.vidio.com/auth", std::nullopt,
                              std::nullopt, true, std::string(""), {}, {}, nullptr, ctx.warn);
    if (!auth) throw ExtractorError("Unable to retrieve Vidio API key");
    return jstr(*auth, "api_key").value_or("");
}

Value vidio_call_api(ExtractContext& ctx, const std::string& url, const std::string& video_id,
                     const std::string& note = "") {
    std::string key = vidio_api_key(ctx);
    auto v = ctx.json(url, video_id, true,
                      note.empty() ? std::nullopt : std::optional<std::string>(note), {},
                      {{"Content-Type", "application/vnd.api+json"}, {"X-API-KEY", key}});
    if (!v) throw ExtractorError("Unable to download Vidio API JSON");
    return *v;
}

class VidioIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Vidio"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?vidio\.com/(watch|embed)/(?P<id>\d+)-(?P<display_id>[^/?#&]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [groups, pos] = match_valid_url(url);
        std::string video_id = groups.count("id") ? groups.at("id") : "";
        std::string display_id = groups.count("display_id") ? groups.at("display_id") : "";
        auto data = vidio_call_api(ctx, "https://api.vidio.com/videos/" + video_id, display_id);
        const Value* videos = jget(data, "videos");
        if (!videos || !videos->is_array() || videos->as_array().empty())
            throw ExtractorError("No video in Vidio API response");
        const Value& video = videos->as_array()[0];
        std::string title = trim(jstr(video, "title").value_or(""));
        bool is_premium = jget(video, "is_premium") && jget(video, "is_premium")->is_bool() &&
                          jget(video, "is_premium")->as_bool();
        Value formats = Value::array({});
        Value subs = Value::object({});
        if (is_premium) {
            auto sources = ctx.json(
                "https://www.vidio.com/interactions_stream.json?video_id=" + video_id + "&type=videos",
                display_id, true, std::string("Downloading premier API JSON"));
            if (!sources) throw ExtractorError("Unable to download premier API JSON");
            bool has_source = jstr(*sources, "source").has_value() || jstr(*sources, "source_dash").has_value();
            if (!has_source)
                throw ExtractorError("This video is only available for registered users with the appropriate subscription", true);
            if (auto src = jstr(*sources, "source")) {
                M3u8Opts o;
                o.ext = "mp4";
                o.entry_protocol = "m3u8_native";
                auto res = ctx.m3u8_formats_and_subtitles(*src, display_id, o);
                formats = fmt_array(res.first);
                subs = res.second;
            }
            if (auto dash = jstr(*sources, "source_dash")) {
                ManifestOpts mo;
                mo.mpd_id = "dash";
                auto res = ctx.mpd_formats_and_subtitles(*dash, display_id, mo);
                for (auto& f : res.first) formats.as_array().push_back(f);
                if (res.second.is_object()) {
                    for (const auto& [k, v] : res.second.as_object()) subs.set(k, v);
                }
            }
        } else {
            const Value* clips = jget(data, "clips");
            std::string hls_url;
            if (clips && clips->is_array() && !clips->as_array().empty())
                hls_url = jstr(clips->as_array()[0], "hls_url").value_or("");
            if (hls_url.empty()) throw ExtractorError("No HLS URL in Vidio API response");
            M3u8Opts o;
            o.ext = "mp4";
            o.entry_protocol = "m3u8_native";
            auto res = ctx.m3u8_formats_and_subtitles(hls_url, display_id, o);
            formats = fmt_array(res.first);
            subs = res.second;
        }
        auto get_first = [&](const std::string& key) -> const Value* {
            const Value* arr = jget(data, key + "s");
            if (arr && arr->is_array() && !arr->as_array().empty()) return &arr->as_array()[0];
            return nullptr;
        };
        const Value* channel = get_first("channel");
        const Value* user = get_first("user");
        std::string username = user ? jstr(*user, "username").value_or("") : "";
        auto get_count = [&](const std::string& x) {
            return ll_or_null(jint_opt(jget(video, "total_" + x)));
        };
        return Value::object({
            {"id", Value(video_id)},
            {"display_id", Value(display_id)},
            {"title", Value(title)},
            {"description", str_or_null(strip_or_none(jstr(video, "description").has_value() ? Value(*jstr(video, "description")) : Value()))},
            {"thumbnail", str_or_null(jstr(video, "image_url_medium"))},
            {"duration", ll_or_null(jint_opt(jget(video, "duration")))},
            {"like_count", get_count("likes")},
            {"formats", formats},
            {"subtitles", subs},
            {"uploader", user ? str_or_null(jstr(*user, "name")) : Value()},
            {"timestamp", ll_or_null(parse_iso8601(jstr(video, "created_at").value_or("")))},
            {"uploader_id", Value(username)},
            {"uploader_url", username.empty() ? Value() : Value("https://www.vidio.com/@" + username)},
            {"channel", channel ? str_or_null(jstr(*channel, "name")) : Value()},
            {"channel_id", channel ? str_or_null(jstr_or_num(*channel, "id").value_or("")) : Value()},
            {"view_count", get_count("view_count")},
            {"dislike_count", get_count("dislikes")},
            {"comment_count", get_count("comments")},
            {"tags", jval_or_null(jget(video, "tag_list"))},
        });
    }
};

class VidioPremierIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "VidioPremier"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?vidio\.com/premier/(?P<id>\d+)/(?P<display_id>[^/?#&]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [clean_url, idata] = unsmuggle_url(url, std::nullopt);
        auto [groups, pos] = match_valid_url(clean_url);
        std::string playlist_id = groups.count("id") ? groups.at("id") : "";
        std::string display_id = groups.count("display_id") ? groups.at("display_id") : "";
        if (idata && idata->is_object()) {
            if (auto playlist_url = jstr(*idata, "url")) {
                playlist_id = jstr(*idata, "id").value_or(playlist_id);
                std::string pl_url = *playlist_url;
                Value entries = Value::array({});
                long long index = 1;
                while (!pl_url.empty()) {
                    auto playlist_json = vidio_call_api(
                        ctx, pl_url, playlist_id,
                        "Downloading API JSON page " + std::to_string(index));
                    if (const Value* data_arr = jget(playlist_json, "data")) {
                        if (data_arr->is_array()) {
                            for (const Value& video_json : data_arr->as_array()) {
                                const Value* links = jget(video_json, "links");
                                auto link = links ? jstr(*links, "watchpage") : std::nullopt;
                                if (!link) continue;
                                entries.as_array().push_back(url_result(
                                    *link, "Vidio", jstr_or_num(video_json, "id")));
                            }
                        }
                    }
                    std::string next;
                    if (const Value* links = jget(playlist_json, "links"))
                        next = jstr(*links, "next").value_or("");
                    pl_url = next;
                    ++index;
                }
                return playlist_result(entries, playlist_id, jstr(*idata, "title"));
            }
        }
        auto playlist_data = vidio_call_api(
            ctx, "https://api.vidio.com/content_profiles/" + playlist_id + "/playlists", display_id);
        Value entries = Value::array({});
        if (const Value* data_arr = jget(playlist_data, "data")) {
            if (data_arr->is_array()) {
                for (const Value& d : data_arr->as_array()) {
                    std::string related;
                    std::optional<std::string> name;
                    if (const Value* rel = jget(d, "relationships")) {
                        if (const Value* videos = jget(*rel, "videos")) {
                            if (const Value* links = jget(*videos, "links"))
                                related = jstr(*links, "related").value_or("");
                        }
                    }
                    if (const Value* attrs = jget(d, "attributes"))
                        name = jstr(*attrs, "name");
                    Value smuggle_data = Value::object({
                        {"url", Value(related)},
                        {"id", jval_or_null(jget(d, "id"))},
                        {"title", name ? Value(*name) : Value()},
                    });
                    entries.as_array().push_back(
                        url_result(smuggle_url(url, smuggle_data), ie_key()));
                }
            }
        }
        return playlist_result(entries, playlist_id);
    }
};

class VidioLiveIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "VidioLive"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?vidio\.com/live/(?P<id>\d+)-(?P<display_id>[^/?#&]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [groups, pos] = match_valid_url(url);
        std::string video_id = groups.count("id") ? groups.at("id") : "";
        std::string display_id = groups.count("display_id") ? groups.at("display_id") : "";
        auto stream_data = vidio_call_api(
            ctx, "https://www.vidio.com/api/livestreamings/" + video_id + "/detail", display_id);
        const Value* streams = jget(stream_data, "livestreamings");
        if (!streams || !streams->is_array() || streams->as_array().empty())
            throw ExtractorError("No livestream in Vidio API response");
        const Value& stream_meta = streams->as_array()[0];
        const Value* users = jget(stream_data, "users");
        const Value* user = (users && users->is_array() && !users->as_array().empty())
                                ? &users->as_array()[0]
                                : nullptr;
        std::string title = jstr(stream_meta, "title").value_or("");
        std::string username = user ? jstr(*user, "username").value_or("") : "";
        Value formats = Value::array({});
        bool is_drm = jget(stream_meta, "is_drm") && jget(stream_meta, "is_drm")->is_bool() &&
                      jget(stream_meta, "is_drm")->as_bool();
        if (is_drm && ctx.warn) ctx.warn(video_id + ": This video is DRM protected.");
        bool is_premium = jget(stream_meta, "is_premium") && jget(stream_meta, "is_premium")->is_bool() &&
                          jget(stream_meta, "is_premium")->as_bool();
        if (is_premium) {
            auto sources = ctx.json(
                "https://www.vidio.com/interactions_stream.json?video_id=" + video_id + "&type=livestreamings",
                display_id, true, std::string("Downloading premier API JSON"));
            if (!sources) throw ExtractorError("Unable to download premier API JSON");
            bool has_source = jstr(*sources, "source").has_value() || jstr(*sources, "source_dash").has_value();
            if (!has_source)
                throw ExtractorError("This video is only available for registered users with the appropriate subscription", true);
            if (auto src = jstr(*sources, "source")) {
                auto token_json = download_json(ctx.fetch,
                                                "https://www.vidio.com/live/" + video_id + "/tokens",
                                                display_id, std::string("Downloading HLS token JSON"),
                                                true, std::string(""), {}, {}, nullptr, ctx.warn);
                std::string token = token_json ? jstr(*token_json, "token").value_or("") : "";
                M3u8Opts o;
                o.ext = "mp4";
                o.entry_protocol = "m3u8_native";
                auto fmts = ctx.m3u8_formats(*src + "?" + token, display_id, o);
                for (auto& f : fmts) formats.as_array().push_back(f);
            }
        } else {
            if (auto token_url = jstr(stream_meta, "stream_token_url")) {
                auto token_json = download_json(ctx.fetch,
                                                "https://www.vidio.com/live/" + video_id + "/tokens",
                                                display_id, std::string("Downloading HLS token JSON"),
                                                true, std::string(""), {}, {}, nullptr, ctx.warn);
                std::string token = token_json ? jstr(*token_json, "token").value_or("") : "";
                M3u8Opts o;
                o.ext = "mp4";
                o.entry_protocol = "m3u8_native";
                auto fmts = ctx.m3u8_formats(*token_url + "?" + token, display_id, o);
                for (auto& f : fmts) formats.as_array().push_back(f);
            }
            if (auto stream_url = jstr(stream_meta, "stream_url")) {
                M3u8Opts o;
                o.ext = "mp4";
                o.entry_protocol = "m3u8_native";
                auto fmts = ctx.m3u8_formats(*stream_url, display_id, o);
                for (auto& f : fmts) formats.as_array().push_back(f);
            }
        }
        return Value::object({
            {"id", Value(video_id)},
            {"display_id", Value(display_id)},
            {"title", Value(title)},
            {"is_live", Value(true)},
            {"description", str_or_null(strip_or_none(jstr(stream_meta, "description").has_value() ? Value(*jstr(stream_meta, "description")) : Value()))},
            {"thumbnail", str_or_null(jstr(stream_meta, "image"))},
            {"like_count", ll_or_null(jint_opt(jget(stream_meta, "like")))},
            {"dislike_count", ll_or_null(jint_opt(jget(stream_meta, "dislike")))},
            {"formats", formats},
            {"uploader", user ? str_or_null(jstr(*user, "name")) : Value()},
            {"timestamp", ll_or_null(parse_iso8601(jstr(stream_meta, "start_time").value_or("")))},
            {"uploader_id", Value(username)},
            {"uploader_url", username.empty() ? Value() : Value("https://www.vidio.com/@" + username)},
        });
    }
};

// ---- UstudioIE / UstudioEmbedIE ----

class UstudioIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Ustudio"; }
    std::string valid_url() const override {
        return R"(https?://(?:(?:www|v1)\.)?ustudio\.com/video/(?P<id>[^/]+)/(?P<display_id>[^/?#&]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [groups, pos] = match_valid_url(url);
        std::string video_id = groups.count("id") ? groups.at("id") : "";
        std::string display_id = groups.count("display_id") ? groups.at("display_id") : "";
        auto xml_text = ctx.xml("http://v1.ustudio.com/embed/" + video_id + "/ustudio/config.xml",
                                display_id);
        if (!xml_text) throw ExtractorError("Unable to download config XML");
        auto config = parse_xml(*xml_text);
        if (!config) throw ExtractorError("Unable to parse config XML");
        auto extract_kind = [&](const std::string& kind) {
            Value out = Value::array({});
            for (const XmlNode* item : config->findall_path("./qualities/quality/" + kind)) {
                auto u = item->attr("url");
                if (!u) continue;
                Value e = Value::object({
                    {"url", Value(unescape_html(*u))},
                    {"width", item->attr("width") ? ll_or_null(int_or_none(Value(*item->attr("width")))) : Value()},
                    {"height", item->attr("height") ? ll_or_null(int_or_none(Value(*item->attr("height")))) : Value()},
                });
                out.as_array().push_back(e);
            }
            return out;
        };
        Value formats = extract_kind("video");
        auto webpage = ctx.webpage(url, display_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto title = og_title(ctx, *webpage);
        auto upload_date = unified_strdate(
            rx_opt(ctx, {R"((?s)Uploaded by\s*.+?\s*on\s*<span>([^<]+)</span>)"}, *webpage, "upload date").value_or(""));
        auto uploader = rx_opt(ctx, {R"(Uploaded by\s*<a[^>]*>([^<]+)<)"}, *webpage, "uploader");
        return Value::object({
            {"id", Value(video_id)},
            {"display_id", Value(display_id)},
            {"title", title ? Value(*title) : Value()},
            {"description", og_desc(ctx, *webpage) ? Value(*og_desc(ctx, *webpage)) : Value()},
            {"thumbnails", extract_kind("image")},
            {"upload_date", upload_date ? Value(*upload_date) : Value()},
            {"uploader", uploader ? Value(*uploader) : Value()},
            {"formats", formats},
        });
    }
};

class UstudioEmbedIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "UstudioEmbed"; }
    std::string valid_url() const override {
        return R"(https?://(?:(?:app|embed)\.)?ustudio\.com/embed/(?P<uid>[^/]+)/(?P<id>[^/]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [groups, pos] = match_valid_url(url);
        std::string uploader_id = groups.count("uid") ? groups.at("uid") : "";
        std::string video_id = groups.count("id") ? groups.at("id") : "";
        auto data = ctx.json("http://app.ustudio.com/embed/" + uploader_id + "/" + video_id + "/config.json",
                             video_id);
        if (!data) throw ExtractorError("Unable to download config JSON");
        const Value* videos = jget(*data, "videos");
        if (!videos || !videos->is_array() || videos->as_array().empty())
            throw ExtractorError("No videos in config JSON");
        const Value& video_data = videos->as_array()[0];
        std::string title = jstr(video_data, "name").value_or("");
        Value formats = Value::array({});
        if (const Value* transcodes = jget(video_data, "transcodes")) {
            if (transcodes->is_object()) {
                for (const auto& [ext, qualities] : transcodes->as_object()) {
                    if (!qualities.is_array()) continue;
                    for (const Value& quality : qualities.as_array()) {
                        auto quality_url = jstr(quality, "url");
                        if (!quality_url) continue;
                        auto height = jint_opt(jget(quality, "height"));
                        formats.as_array().push_back(Value::object({
                            {"format_id", Value(height ? ext + "-" + std::to_string(*height) + "p" : ext)},
                            {"url", Value(*quality_url)},
                            {"width", ll_or_null(jint_opt(jget(quality, "width")))},
                            {"height", height ? Value(static_cast<double>(*height)) : Value()},
                        }));
                    }
                }
            }
        }
        Value thumbnails = Value::array({});
        if (const Value* images = jget(video_data, "images")) {
            if (images->is_array()) {
                for (const Value& image : images->as_array()) {
                    if (auto u = jstr(image, "url"))
                        thumbnails.as_array().push_back(Value::object({{"url", Value(*u)}}));
                }
            }
        }
        return Value::object({
            {"id", Value(video_id)},
            {"title", Value(title)},
            {"description", str_or_null(jstr(video_data, "description"))},
            {"duration", ll_or_null(jint_opt(jget(video_data, "duration")))},
            {"uploader_id", Value(uploader_id)},
            {"tags", jval_or_null(jget(video_data, "keywords"))},
            {"thumbnails", thumbnails},
            {"formats", formats},
        });
    }
};

void register_group14_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out) {
    out.push_back(std::make_shared<UdemyIE>());
    out.push_back(std::make_shared<UdemyCourseIE>());
    out.push_back(std::make_shared<UDNEmbedIE>());
    out.push_back(std::make_shared<UFCTVIE>());
    out.push_back(std::make_shared<UlizaPlayerIE>());
    out.push_back(std::make_shared<UlizaPortalIE>());
    out.push_back(std::make_shared<UOLIE>());
    out.push_back(std::make_shared<UplynkIE>());
    out.push_back(std::make_shared<UplynkPreplayIE>());
    out.push_back(std::make_shared<UrortIE>());
    out.push_back(std::make_shared<URPlayIE>());
    out.push_back(std::make_shared<USATodayIE>());
    out.push_back(std::make_shared<UstreamIE>());
    out.push_back(std::make_shared<UstreamChannelIE>());
    out.push_back(std::make_shared<Vbox7IE>());
    out.push_back(std::make_shared<VevoPlaylistIE>());
    out.push_back(std::make_shared<VevoIE>());
    out.push_back(std::make_shared<VGTVIE>());
    out.push_back(std::make_shared<BTArticleIE>());
    out.push_back(std::make_shared<BTVestlendingenIE>());
    out.push_back(std::make_shared<ViceIE>());
    out.push_back(std::make_shared<ViceShowIE>());
    out.push_back(std::make_shared<ViceArticleIE>());
    out.push_back(std::make_shared<ViddlerIE>());
    out.push_back(std::make_shared<VideaIE>());
    out.push_back(std::make_shared<VideocampusSachsenIE>());
    out.push_back(std::make_shared<ViMPPlaylistIE>());
    out.push_back(std::make_shared<VideoPressIE>());
    out.push_back(std::make_shared<VidflexIE>());
    out.push_back(std::make_shared<VidioIE>());
    out.push_back(std::make_shared<VidioPremierIE>());
    out.push_back(std::make_shared<VidioLiveIE>());
    // UstudioIE / UstudioEmbedIE are registered after VidioLiveIE: their
    // _VALID_URLs do not overlap with any earlier extractor, so order
    // between them does not matter.
    out.push_back(std::make_shared<UstudioIE>());
    out.push_back(std::make_shared<UstudioEmbedIE>());
}

}  // namespace ytdlp
