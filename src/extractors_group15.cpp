// Site extractors, group 15: vidlii .. wimtv (small/simple,
// dependency-light). See extractor_base.hpp /
// extractors_group1.hpp for the conventions.
// Deferred from this range (heavy auth bases, unported):
//   Viously (webpage-only extractor, no _VALID_URL; no generic
//     _extract_from_webpage dispatch in C++),
//   VTM (MedialaanBaseIE unported + login-required),
//   Weibo / WeiboVideo / WeiboUser (visitor-cookie flow, POST, _yes_playlist).
// Already ported in earlier groups, not repeated here: Vidly (group12),
// Vocaroo (group5), VODPlatform (group3), Walla (group8),
// Webcamerapl (group1), WeiqiTV (group1), Whyp (group12),
// Wimbledon (group5).
// Deviations from Python are noted at each extractor.
#include "extractors_group15.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <regex>
#include <set>
#include <sstream>
#include <string>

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
std::string rx_fatal(ExtractContext& ctx, const std::vector<std::string>& pats,
                     const std::string& text, const std::string& name) {
    auto v = ctx.search(pats, text, name);
    if (!v || !v->is_string()) throw ExtractorError("Unable to extract " + name);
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
std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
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
std::string rot13(const std::string& s) {
    std::string out = s;
    for (char& c : out) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>('a' + (c - 'a' + 13) % 26);
        else if (c >= 'A' && c <= 'Z') c = static_cast<char>('A' + (c - 'A' + 13) % 26);
    }
    return out;
}
std::string value_to_string(const Value& v) {
    if (v.is_string()) return v.as_string();
    if (v.is_number()) return std::to_string(static_cast<long long>(v.as_number()));
    if (v.is_bool()) return v.as_bool() ? "true" : "false";
    return "";
}
// Python: orderedSet (dedup preserving order).
std::vector<std::string> ordered_set(const std::vector<std::string>& in) {
    std::vector<std::string> out;
    std::set<std::string> seen;
    for (auto& s : in) {
        if (seen.insert(s).second) out.push_back(s);
    }
    return out;
}

}  // namespace

// ---- vidlii.py: VidLiiIE ----
// Deviation: Python HEAD-checks each source URL and drops dead ones;
// the injected fetcher has no HEAD, so all sources are kept.

class VidLiiIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "VidLii"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?vidlii\.com/(?:watch|embed)\?.*?\bv=(?P<id>[0-9A-Za-z_-]{11}))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage("https://www.vidlii.com/watch?v=" + video_id, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        Value formats = Value::array({});
        for (auto& src : findall_group(R"(src\s*:\s*["\']([^"\']+)["\'])", *webpage)) {
            auto joined = urljoin_opt(url, src);
            if (!joined) continue;
            auto height_s = rx_opt(ctx, {R"((\d+)\.mp4)"}, *joined, "height");
            long long height = height_s ? std::stoll(*height_s) : 360;
            formats.as_array().push_back(Value::object({
                {"url", Value(*joined)},
                {"format_id", Value(std::to_string(height) + "p")},
                {"height", Value(static_cast<double>(height))},
            }));
        }
        auto title = ctx.search({R"(<h1>([^<]+)</h1>)", R"(<title>([^<]+) - VidLii<)"}, *webpage, "title");
        std::optional<std::string> description =
            html_search_meta({"description", "twitter:description"}, *webpage, std::nullopt, nonfatal_opts(ctx));
        if (!description) {
            auto d = get_element_by_id("des_text", *webpage);
            if (d) description = strip_or_none(Value(*d));
        }
        std::optional<std::string> thumbnail =
            html_search_meta({"twitter:image"}, *webpage, std::nullopt, nonfatal_opts(ctx));
        if (!thumbnail) {
            auto tp = rx_opt(ctx, {R"(img\s*:\s*["\']([^"\']+)["\'])"}, *webpage, "thumbnail");
            if (tp) thumbnail = urljoin_opt(url, *tp);
        }
        auto uploader = rx_opt(ctx, {R"(<div[^>]+class=["\']wt_person[^>]+>\s*<a[^>]+href=["\']/user/[^>]+>([^<]+))"}, *webpage, "uploader");
        auto date_meta = html_search_meta({"datePublished"}, *webpage, std::nullopt, nonfatal_opts(ctx));
        auto date_s = date_meta ? date_meta : rx_opt(ctx, {R"(<date>([^<]+))"}, *webpage, "upload date");
        auto dur_meta = html_search_meta({"video:duration"}, *webpage, std::nullopt, nonfatal_opts(ctx));
        auto dur_s = dur_meta ? dur_meta : rx_opt(ctx, {R"(duration\s*:\s*(\d+))"}, *webpage, "duration");
        auto views_s = rx_opt(ctx, {R"(<strong>([,0-9]+)</strong> views)", R"(Views\s*:\s*<strong>([,0-9]+)</strong>)"}, *webpage, "view count");
        auto comments_s = rx_opt(ctx, {R"(<span[^>]+id=["\']cmt_num[^>]+>(\d+))", R"(Comments\s*:\s*<strong>(\d+))"}, *webpage, "comment count");
        auto rating_s = rx_opt(ctx, {R"(rating\s*:\s*([\d.]+))"}, *webpage, "average rating");
        auto category = html_rx_opt(ctx, {R"(<div>Category\s*:\s*</div>\s*<div>\s*<a[^>]+>([^<]+))"}, *webpage, "category");
        std::vector<std::string> tags;
        for (auto& t : findall_group(R"(<a[^>]+href=["\']/results\?[^>]*>([^<]+))", *webpage)) {
            auto s = strip_or_none(Value(t));
            if (s) tags.push_back(*s);
        }
        return Value::object({
            {"id", Value(video_id)},
            {"title", title ? *title : Value()},
            {"description", str_or_null(description)},
            {"thumbnail", str_or_null(thumbnail)},
            {"uploader", str_or_null(uploader)},
            {"formats", formats},
            {"uploader_url", uploader ? Value("https://www.vidlii.com/user/" + *uploader) : Value()},
            {"upload_date", date_s ? str_or_null(unified_strdate(*date_s)) : Value()},
            {"duration", dur_s ? ll_or_null(int_or_none(Value(*dur_s))) : Value()},
            {"view_count", views_s ? ll_or_null(str_to_int(*views_s)) : Value()},
            {"comment_count", comments_s ? ll_or_null(int_or_none(Value(*comments_s))) : Value()},
            {"average_rating", rating_s ? num_or_null(float_or_none(Value(*rating_s))) : Value()},
            {"categories", category ? arr_from({*category}) : Value()},
            {"tags", tags.empty() ? Value() : arr_from(tags)},
        });
    }
};


// ---- viqeo.py: ViqeoIE ----

class ViqeoIE : public InfoExtractor {
public:
    bool working() const override { return false; }
    std::string ie_key() const override { return "Viqeo"; }
    std::string valid_url() const override {
        return R"((?:viqeo:|https?://cdn\.viqeo\.tv/embed/*\?.*?\bvid=|https?://api\.viqeo\.tv/v\d+/data/startup\?.*?\bvideo(?:%5B%5D|\[\])=)(?P<id>[\da-f]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage("https://cdn.viqeo.tv/embed/?vid=" + video_id, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto slot = rx_fatal(ctx, {R"(SLOT_DATA\s*=\s*({.+?})\s*;)"}, *webpage, "slot data");
        auto data = parse_json_ie(slot, video_id);
        if (!data) throw ExtractorError("Unable to parse slot data");
        Value formats = Value::array({});
        Value thumbnails = Value::array({});
        const Value* media_files = jget(*data, "mediaFiles");
        if (media_files && media_files->is_array()) {
            for (const Value& mf : media_files->as_array()) {
                if (!mf.is_object()) continue;
                auto media_url = jstr(mf, "url");
                if (!media_url || !url_or_none(*media_url)) continue;
                if (media_url->rfind("http", 0) != 0 && media_url->rfind("//", 0) != 0) continue;
                auto media_type = jstr(mf, "type");
                if (!media_type) continue;
                std::string kind = media_type->substr(0, media_type->find('/'));
                std::transform(kind.begin(), kind.end(), kind.begin(),
                               [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                auto quality = jstr(mf, "quality");
                if (kind == "image") {
                    Value f = Value::object({
                        {"url", Value(*media_url)},
                        {"id", str_or_null(quality)},
                        {"width", ll_or_null(jint_opt(jget(mf, "width")))},
                        {"height", ll_or_null(jint_opt(jget(mf, "height")))},
                    });
                    thumbnails.as_array().push_back(f);
                } else if (kind == "video" || kind == "audio") {
                    bool is_audio = kind == "audio";
                    Value f = Value::object({
                        {"url", Value(*media_url)},
                        {"width", ll_or_null(jint_opt(jget(mf, "width")))},
                        {"height", ll_or_null(jint_opt(jget(mf, "height")))},
                        {"format_id", Value(is_audio ? "audio" : quality.value_or(""))},
                        {"fps", ll_or_null(jint_opt(jget(mf, "fps")))},
                        {"vcodec", is_audio ? Value("none") : Value()},
                    });
                    formats.as_array().push_back(f);
                }
            }
        }
        return Value::object({
            {"id", Value(video_id)},
            {"title", Value(video_id)},
            {"duration", ll_or_null(jint_opt(jget(*data, "duration")))},
            {"thumbnails", thumbnails},
            {"formats", formats},
        });
    }
};

// ---- visir.py: VisirIE ----

class VisirIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Visir"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?visir\.is/(?P<type>k|player)/(?P<id>[\da-f-]+)(?:/(?P<slug>[\w.-]+))?)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [named, groups] = match_valid_url(url);
        std::string video_type = named.count("type") ? named.at("type") : "";
        std::string video_id = named.count("id") ? named.at("id") : "";
        std::string display_id = named.count("slug") ? named.at("slug") : "";
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        if (video_type == "player") {
            auto real_url = og_search_url(*webpage, nonfatal_opts(ctx));
            std::string target = real_url.value_or("");
            std::string target_type;
            if (real_url) {
                auto [n2, g2] = match_valid_url(*real_url);
                target_type = n2.count("type") ? n2.at("type") : "";
            }
            if (!real_url || !suitable(*real_url) || target_type == "player")
                throw UnsupportedError(target);
            return url_result(target, ie_key());
        }
        std::optional<std::string> upload_date;
        auto date_text = get_element_by_class("article-item__date", *webpage);
        if (date_text) {
            auto cleaned = clean_html(date_text);
            if (cleaned) {
                std::vector<std::string> parts;
                std::string cur;
                for (char c : *cleaned) {
                    if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
                        if (!cur.empty()) { parts.push_back(cur); cur.clear(); }
                    } else cur += c;
                }
                if (!cur.empty()) parts.push_back(cur);
                if (parts.size() == 3) {
                    std::string day_s = parts[0];
                    if (!day_s.empty() && day_s.back() == '.') day_s.pop_back();
                    auto day = int_or_none(Value(day_s));
                    int month = month_by_name(parts[1], "is");
                    std::string year = parts[2];
                    bool year_ok = year.size() == 4 &&
                        std::all_of(year.begin(), year.end(), [](unsigned char c) { return std::isdigit(c); });
                    if (day && month > 0 && year_ok) {
                        char buf[16];
                        std::snprintf(buf, sizeof(buf), "%s%02d%02lld", year.c_str(), month,
                                      static_cast<long long>(*day));
                        upload_date = buf;
                    }
                }
            }
        }
        Value player = search_json(R"(App\.Player\.Init\()", webpage, "player", video_id, "",
                                   R"({(?s:.+)})", true, std::nullopt,
                                   [](const std::string& s) { return js_to_json(s); });
        auto file = jstr(player, "File");
        auto m3u8_url = file ? urljoin_opt("https://vod.visir.is/", *file) : std::nullopt;
        if (!m3u8_url) throw ExtractorError("Unable to extract m3u8 URL");
        M3u8Opts o;
        o.ext = "mp4";
        auto formats = ctx.m3u8_formats(*m3u8_url, video_id, o);
        std::optional<std::string> description;
        std::optional<long long> view_count;
        // Python find_element(cls='article-item press-ads') matches both
        // tokens; the C++ class lookup is single-token, so use 'press-ads'.
        auto press = get_element_html_by_class("press-ads", *webpage);
        if (press) {
            auto d = get_element_by_class("-large", *press);
            if (d) description = clean_html(d);
            auto vc = get_element_by_class("article-item__viewcount", *press);
            if (vc) {
                auto c = clean_html(vc);
                if (c) view_count = int_or_none(Value(*c));
            }
        }
        auto title = jstr(player, "Title");
        auto title_clean = title ? clean_html(title) : std::nullopt;
        auto category = jstr(player, "Categoryname");
        auto category_clean = category ? clean_html(category) : std::nullopt;
        auto thumb = jstr(player, "Image");
        auto desc_clean = description ? clean_html(description) : std::nullopt;
        return Value::object({
            {"id", Value(video_id)},
            {"display_id", str_or_null(display_id.empty() ? std::nullopt : std::optional<std::string>(display_id))},
            {"formats", [&] { Value a = Value::array({}); for (auto& f : formats) a.as_array().push_back(f); return a; }()},
            {"upload_date", str_or_null(upload_date)},
            {"description", str_or_null(desc_clean)},
            {"view_count", ll_or_null(view_count)},
            {"title", str_or_null(title_clean)},
            {"categories", category_clean && !category_clean->empty() ? arr_from({*category_clean}) : Value()},
            {"duration", ll_or_null(jint_opt(jget(player, "MediaDuration")))},
            {"thumbnail", thumb && url_or_none(*thumb) ? Value(*thumb) : Value()},
        });
    }
};



// ---- vidyard.py: VidyardIE ----
// Deviation: Python sends Referer: https://play.vidyard.com/ on the HLS
// requests; M3u8Opts has no headers, so the C++ port sends none.

class VidyardIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Vidyard"; }
    std::string valid_url() const override {
        return R"(https?://(?:[\w-]+(?:\.hubs)?\.vidyard\.com/watch/|(?:embed|share)\.vidyard\.com/share/|play\.vidyard\.com/(?:player/)?)(?P<id>[\w-]+))";
    }

    std::pair<Value, Value> get_formats_and_subtitles(const Value& sources_in,
                                                      const std::string& video_id,
                                                      ExtractContext& ctx) {
        Value formats = Value::array({});
        Value subtitles = Value::object({});
        Value sources = sources_in.deep_copy();
        const Value* hls_list = nullptr;
        if (sources.is_object()) {
            hls_list = sources.find("hls");
        }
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
                                                           std::optional<std::string>(source_type), profile}, "-"))},
                    });
                    auto wi = res.find("width");
                    if (wi != res.end()) f.set("width", Value(static_cast<double>(wi->second)));
                    auto hi = res.find("height");
                    if (hi != res.end()) f.set("height", Value(static_cast<double>(hi->second)));
                    formats.as_array().push_back(f);
                }
            }
        }
        // Python: _remove_duplicate_formats (by URL).
        Value deduped = Value::array({});
        std::set<std::string> seen;
        for (const Value& f : formats.as_array()) {
            auto u = jstr(f, "url");
            if (u && !seen.insert(*u).second) continue;
            deduped.as_array().push_back(f);
        }
        return {deduped, subtitles};
    }

    Value get_direct_subtitles(const Value& caption_json) {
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

    Value get_additional_metadata(const std::string& video_id, ExtractContext& ctx) {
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

    Value process_video_json(const Value& json_data, const std::string& video_id,
                             ExtractContext& ctx) {
        const Value* sources = jget(json_data, "sources");
        auto [formats, subtitles] = get_formats_and_subtitles(
            sources ? *sources : Value::object({}), video_id, ctx);
        const Value* captions = jget(json_data, "captions");
        if (captions) {
            subtitles = merge_subtitles({subtitles, get_direct_subtitles(*captions)});
        }
        auto facade = jstr(json_data, "facadeUuid").value_or("");
        Value info = get_additional_metadata(facade, ctx);
        // Traverse of json_data wins over the additional metadata.
        auto set_str = [&](const char* key, const char* jkey) {
            auto v = jstr(json_data, jkey);
            if (v) info.set(key, Value(*v));
        };
        info.set("id", Value(facade));
        auto display_id = jstr_or_num(json_data, "videoId");
        if (display_id) info.set("display_id", Value(*display_id));
        set_str("title", "name");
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
        (void)thumb_urls;
        // NOTE: Python's traverse_obj for thumbnailUrls yields [] (the
        // ('small', 'normal') branch with a dict transform produces
        // nothing), so the additional-metadata thumbnails survive.
        const Value* tags = jget(json_data, "tags");
        if (tags && tags->is_array()) {
            std::vector<std::string> names;
            for (const Value& t : tags->as_array()) {
                auto n = jstr(t, "name");
                if (n) names.push_back(*n);
            }
            if (!names.empty()) info.set("tags", arr_from(names));
        }
        info.set("formats", formats);
        info.set("subtitles", subtitles);
        info.set("http_headers", Value::object({{"Referer", Value("https://play.vidyard.com/")}}));
        return info;
    }

    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto data = ctx.json("https://play.vidyard.com/player/" + video_id + ".json", video_id);
        if (!data) throw ExtractorError("Unable to download player JSON");
        const Value* payload = jget(*data, "payload");
        if (!payload) throw ExtractorError("No payload in player JSON");
        const Value* chapters = jget(*payload, "chapters");
        if (!chapters || !chapters->is_array() || chapters->as_array().empty())
            throw ExtractorError("No chapters in player JSON");
        if (chapters->as_array().size() == 1)
            return process_video_json(chapters->as_array()[0], video_id, ctx);
        Value entries = Value::array({});
        for (const Value& chapter : chapters->as_array())
            entries.as_array().push_back(process_video_json(chapter, video_id, ctx));
        return playlist_result(entries, jstr_or_num(*payload, "playerUuid"),
                               jstr(*payload, "name"));
    }
};

// ---- viewlift.py: ViewLiftEmbedIE / ViewLiftIE ----
// Deviation: Python gates the API behind a token cookie
// (_fetch_token raises login-required without one); the injected
// fetcher has no cookies, so the C++ port calls the API without an
// Authorization token.

class ViewLiftEmbedIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "ViewLiftEmbed"; }
    std::string valid_url() const override {
        return R"(https?://(?:(?:www|embed)\.)?(?P<domain>(?:(?:main\.)?snagfilms|snagxtreme|funnyforfree|kiddovid|winnersview|(?:monumental|lax)sportsnetwork|vayafilm|failarmy|ftfnext|lnppass\.legapallacanestro|moviespree|app\.myoutdoortv|neoufitness|pflmma|theidentitytb|chorki)\.com|(?:hoichoi|app\.horseandcountry|kronon|marquee|supercrosslive)\.tv)/embed/player\?.*\bfilmId=(?P<id>[\da-f]{8}-(?:[\da-f]{4}-){3}[\da-f]{12}))";
    }
    static std::string site_for_domain(const std::string& domain) {
        std::string site = domain;
        size_t dot = site.rfind('.');
        if (dot != std::string::npos) {
            std::string without_tld = site.substr(0, dot);
            size_t dot2 = without_tld.rfind('.');
            site = dot2 == std::string::npos ? without_tld : without_tld.substr(dot2 + 1);
        }
        static const std::map<std::string, std::string> kMap = {
            {"ftfnext", "lax"}, {"funnyforfree", "snagfilms"}, {"hoichoi", "hoichoitv"},
            {"kiddovid", "snagfilms"}, {"laxsportsnetwork", "lax"},
            {"legapallacanestro", "lnp"}, {"marquee", "marquee-tv"},
            {"monumentalsportsnetwork", "monumental-network"}, {"moviespree", "bingeflix"},
            {"pflmma", "pfl"}, {"snagxtreme", "snagfilms"}, {"theidentitytb", "tampabay"},
            {"vayafilm", "snagfilms"}, {"chorki", "prothomalo"},
        };
        auto it = kMap.find(site);
        return it == kMap.end() ? site : it->second;
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [named, groups] = match_valid_url(url);
        std::string domain = named.count("domain") ? named.at("domain") : "";
        std::string film_id = named.count("id") ? named.at("id") : "";
        std::string site = site_for_domain(domain);
        auto data = ctx.json("https://prod-api.viewlift.com/entitlement/video/status", film_id,
                             true, std::nullopt, {{"id", film_id}});
        if (!data) throw ExtractorError("Unable to download video status");
        const Value* content = jget(*data, "video");
        if (!content) throw ExtractorError("No video in status response");
        const Value* gist = jget(*content, "gist");
        std::string title = gist ? jstr(*gist, "title").value_or("") : "";
        const Value* streaming = jget(*content, "streamingInfo");
        const Value* assets = streaming ? jget(*streaming, "videoAssets") : nullptr;
        Value formats = Value::array({});
        Value subtitles = Value::object({});
        if (assets) {
            auto hls = jstr(*assets, "hls");
            if (hls) {
                M3u8Opts o;
                o.ext = "mp4";
                o.entry_protocol = "m3u8_native";
                o.m3u8_id = "hls";
                o.fatal = false;
                auto [fmts, subs] = ctx.m3u8_formats_and_subtitles(*hls, film_id, o);
                for (auto& f : fmts) formats.as_array().push_back(f);
                subtitles = subs;
            }
            const Value* mpeg = jget(*assets, "mpeg");
            if (mpeg && mpeg->is_array()) {
                for (const Value& asset : mpeg->as_array()) {
                    if (!asset.is_object()) continue;
                    auto u = jstr(asset, "url");
                    if (!u) continue;
                    auto bitrate = jint_opt(jget(asset, "bitrate"));
                    auto rendition = jstr(asset, "renditionValue");
                    std::optional<long long> height;
                    if (rendition) {
                        auto h = rx_opt(ctx, {R"(^_?(\d+)[pP]$)"}, *rendition, "height");
                        if (h) height = std::stoll(*h);
                    }
                    Value f = Value::object({
                        {"url", Value(*u)},
                        {"format_id", Value(join_nonempty({std::optional<std::string>("http"),
                                                           bitrate ? std::optional<std::string>(std::to_string(*bitrate)) : std::nullopt}, "-"))},
                        {"tbr", ll_or_null(bitrate)},
                        {"height", ll_or_null(height)},
                        {"vcodec", str_or_null(jstr(asset, "codec"))},
                    });
                    formats.as_array().push_back(f);
                }
            }
        }
        Value subs = Value::object({});
        const Value* details = jget(*content, "contentDetails");
        const Value* captions = details ? jget(*details, "closedCaptions") : nullptr;
        if (captions && captions->is_array()) {
            for (const Value& sub : captions->as_array()) {
                if (!sub.is_object()) continue;
                auto u = jstr(sub, "url");
                if (!u) continue;
                std::string lang = jstr(sub, "language").value_or("English");
                const Value* existing = subs.find(lang);
                Value arr = existing ? *existing : Value::array({});
                arr.as_array().push_back(Value::object({{"url", Value(*u)}}));
                subs.set(lang, arr);
            }
        }
        subtitles = merge_subtitles({subs, subtitles});
        std::vector<std::string> categories, tags;
        const Value* cats = jget(*content, "categories");
        if (cats && cats->is_array())
            for (const Value& c : cats->as_array()) { auto t = jstr(c, "title"); if (t) categories.push_back(*t); }
        const Value* tagv = jget(*content, "tags");
        if (tagv && tagv->is_array())
            for (const Value& t : tagv->as_array()) { auto n = jstr(t, "title"); if (n) tags.push_back(*n); }
        return Value::object({
            {"id", Value(film_id)},
            {"title", Value(title)},
            {"description", gist ? str_or_null(jstr(*gist, "description")) : Value()},
            {"thumbnail", gist ? str_or_null(jstr(*gist, "videoImageUrl")) : Value()},
            {"duration", gist ? ll_or_null(jint_opt(jget(*gist, "runtime"))) : Value()},
            {"age_limit", ll_or_null(parse_age_limit(jval_or_null(jget(*content, "parentalRating"))))},
            {"timestamp", gist && jget(*gist, "publishDate") ? ll_or_null(int_or_none(*jget(*gist, "publishDate"), 1000)) : Value()},
            {"formats", formats},
            {"subtitles", subtitles},
            {"categories", categories.empty() ? Value() : arr_from(categories)},
            {"tags", tags.empty() ? Value() : arr_from(tags)},
        });
    }
};

class ViewLiftIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "ViewLift"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?(?P<domain>(?:(?:main\.)?snagfilms|snagxtreme|funnyforfree|kiddovid|winnersview|(?:monumental|lax)sportsnetwork|vayafilm|failarmy|ftfnext|lnppass\.legapallacanestro|moviespree|app\.myoutdoortv|neoufitness|pflmma|theidentitytb|chorki)\.com|(?:hoichoi|app\.horseandcountry|kronon|marquee|supercrosslive)\.tv)(?P<path>(?:/(?:films/title|show|(?:news/)?videos?|watch))?/(?P<id>[^?#]+)))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [named, groups] = match_valid_url(url);
        std::string domain = named.count("domain") ? named.at("domain") : "";
        std::string path = named.count("path") ? named.at("path") : "";
        std::string display_id = named.count("id") ? named.at("id") : "";
        std::string site = ViewLiftEmbedIE::site_for_domain(domain);
        auto data = ctx.json("https://prod-api-cached-2.viewlift.com/content/pages", display_id,
                             true, std::nullopt,
                             {{"includeContent", "true"}, {"moduleOffset", "1"},
                              {"path", path}, {"site", site}});
        if (!data) throw ExtractorError("Unable to download page modules");
        const Value* modules = jget(*data, "modules");
        if (!modules || !modules->is_array()) throw ExtractorError("No modules in response");
        for (const Value& m : modules->as_array()) {
            if (!m.is_object()) continue;
            if (jstr(m, "moduleType").value_or("") != "ShowDetailModule") continue;
            const Value* content_data = jget(m, "contentData");
            if (!content_data || !content_data->is_array() || content_data->as_array().empty()) continue;
            const Value* seasons = jget(content_data->as_array()[0], "seasons");
            if (!seasons || !seasons->is_array()) continue;
            Value entries = Value::array({});
            for (const Value& season : seasons->as_array()) {
                if (!season.is_object()) continue;
                const Value* episodes = jget(season, "episodes");
                if (!episodes || !episodes->is_array()) continue;
                for (const Value& ep : episodes->as_array()) {
                    if (!ep.is_object()) continue;
                    const Value* gist = jget(ep, "gist");
                    auto permalink = gist ? jstr(*gist, "permalink") : std::nullopt;
                    if (!permalink) continue;
                    entries.as_array().push_back(
                        url_result("https://www." + domain + *permalink, ie_key()));
                }
            }
            return playlist_result(entries, display_id);
        }
        for (const Value& m : modules->as_array()) {
            if (!m.is_object()) continue;
            if (jstr(m, "moduleType").value_or("") != "VideoDetailModule") continue;
            const Value* content_data = jget(m, "contentData");
            if (!content_data || !content_data->is_array() || content_data->as_array().empty()) continue;
            const Value* gist = jget(content_data->as_array()[0], "gist");
            auto film_id = gist ? jstr(*gist, "id") : std::nullopt;
            if (!film_id) continue;
            return url_result("http://" + domain + "/embed/player?filmId=" + *film_id,
                              "ViewLiftEmbed", *film_id,
                              std::nullopt, true,
                              Value::object({{"display_id", Value(display_id)}}));
        }
        throw ExtractorError("Unable to extract film ID");
    }
};

// ---- viidea.py: ViideaIE ----

class ViideaIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Viidea"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?(?:videolectures\.net|flexilearn\.viidea\.net|presentations\.ocwconsortium\.org|video\.travel-zoom\.si|video\.pomp-forum\.si|tv\.nil\.si|video\.hekovnik\.com|video\.szko\.si|kpk\.viidea\.com|inside\.viidea\.net|video\.kiberpipa\.org|bvvideo\.si|kongres\.viidea\.net|edemokracija\.viidea\.com)(?:/lecture)?/(?P<id>[^/]+)(?:/video/(?P<part>\d+))?/*(?:[#?].*)?$)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [named, groups] = match_valid_url(url);
        std::string lecture_slug = named.count("id") ? named.at("id") : "";
        std::string explicit_part = named.count("part") ? named.at("part") : "";
        auto webpage = ctx.webpage(url, lecture_slug);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto cfg_s = rx_fatal(ctx, {R"(cfg\s*:\s*({.+?})\s*,\s*[\da-zA-Z_]+\s*:\s*\(?\s*function)",
                                    R"(cfg\s*:\s*({[^}]+}))"}, *webpage, "cfg");
        auto cfg = parse_json_ie(cfg_s, lecture_slug,
                                 [](const std::string& s) { return js_to_json(s); });
        if (!cfg) throw ExtractorError("Unable to parse cfg");
        std::string lecture_id = jstr_or_num(*cfg, "obj_id").value_or("");
        std::string base_url = jstr(*cfg, "livepipe").value_or("");
        if (base_url.rfind("//", 0) == 0) base_url = "http:" + base_url;
        auto lecture_data_w = ctx.json(base_url + "/site/api/lecture/" + lecture_id + "?format=json",
                                       lecture_id);
        if (!lecture_data_w) throw ExtractorError("Unable to download lecture data");
        const Value* lecture_arr = jget(*lecture_data_w, "lecture");
        if (!lecture_arr || !lecture_arr->is_array() || lecture_arr->as_array().empty())
            throw ExtractorError("No lecture in response");
        const Value& lecture_data = lecture_arr->as_array()[0];
        Value lecture_info = Value::object({
            {"id", Value(lecture_id)},
            {"display_id", Value(lecture_slug)},
            {"title", str_or_null(jstr(lecture_data, "title"))},
            {"timestamp", [&] { auto t = jstr(lecture_data, "time"); auto ts = t ? parse_iso8601(*t) : std::nullopt; return ll_or_null(ts); }()},
            {"description", str_or_null(jstr(lecture_data, "description_wiki"))},
            {"thumbnail", str_or_null(jstr(lecture_data, "thumb"))},
        });
        std::string lecture_type = jstr(lecture_data, "type").value_or("");
        std::vector<std::string> parts;
        const Value* videos = jget(*cfg, "videos");
        if (videos && videos->is_array())
            for (const Value& v : videos->as_array()) parts.push_back(value_to_string(v));
        Value playlist_entries = Value::array({});
        auto extract_part = [&](const std::string& part_id, bool multipart) {
            std::string smil_url = base_url + "/" + lecture_slug + "/video/" + part_id + "/smil.xml";
            Value info = ctx.smil_info(smil_url, lecture_id);
            info.set("id", Value(multipart ? lecture_id + "_part" + part_id : lecture_id));
            info.set("display_id", Value(multipart ? lecture_slug + "_part" + part_id : lecture_slug));
            if (multipart) {
                auto t = jstr(info, "title");
                info.set("title", Value((t ? *t : "") + " (Part " + part_id + ")"));
            }
            auto smil_xml = ctx.xml(smil_url, lecture_id, false);
            if (smil_xml) {
                auto doc = parse_xml(*smil_xml);
                if (doc) {
                    const XmlNode* sw = doc->find_path(".//switch");
                    if (sw) {
                        auto dur = sw->attr("dur");
                        if (dur) info.set("duration", num_or_null(parse_duration(*dur)));
                    }
                }
            }
            Value item = lecture_info.deep_copy();
            // Python: item_info.update(info) — nulls overwrite too.
            for (const auto& [k, v] : info.as_object()) item.set(k, v);
            return item;
        };
        if (!parts.empty()) {
            bool multipart = parts.size() > 1;
            if (!explicit_part.empty() || !multipart) {
                Value result = extract_part(explicit_part.empty() ? parts[0] : explicit_part, multipart);
                if (!explicit_part.empty() || lecture_type != "evt") return result;
                playlist_entries.as_array().push_back(result);
            } else {
                Value entries = Value::array({});
                for (auto& p : parts) entries.as_array().push_back(extract_part(p, true));
                Value result = Value::object({
                    {"_type", Value("multi_video")},
                    {"entries", entries},
                });
                for (const auto& [k, v] : lecture_info.as_object()) result.set(k, v);
                if (lecture_type != "evt") return result;
                playlist_entries.as_array().push_back(result);
            }
        }
        if (parts.empty() || lecture_type == "evt") {
            auto playlist_webpage = ctx.webpage(
                base_url + "/site/ajax/drilldown/?id=" + lecture_id, lecture_id);
            if (playlist_webpage) {
                for (auto& m : findall_regex(R"(<a[^>]+href=(["\'])(.+?)\1[^>]+id=["\']lec=\d+)", *playlist_webpage)) {
                    if (m.size() < 3) continue;
                    auto joined = urljoin_opt(url, m[2]);
                    if (joined) playlist_entries.as_array().push_back(url_result(*joined, "Viidea"));
                }
            }
        }
        Value playlist = playlist_result(playlist_entries, lecture_id);
        for (const auto& [k, v] : lecture_info.as_object()) playlist.set(k, v);
        return playlist;
    }
};

// ---- voicy.py: VoicyIE / VoicyChannelIE ----

class VoicyBaseIE : public InfoExtractor {
protected:
    Value call_api(const std::string& url, const std::string& video_id, ExtractContext& ctx) {
        auto response = ctx.json(url, video_id);
        if (!response) throw ExtractorError("Unable to download API response");
        auto status = jint_opt(jget(*response, "Status"));
        if (!status || *status != 0) {
            std::string message = "There was a error in the response: " +
                std::to_string(status.value_or(0));
            const Value* value = jget(*response, "Value");
            if (value) {
                const Value* err = jget(*value, "Error");
                if (err) {
                    auto msg = jstr(*err, "Message");
                    if (msg && !msg->empty()) message = *msg;
                }
            }
            throw ExtractorError(message);
        }
        const Value* value = jget(*response, "Value");
        return value ? *value : Value();
    }
    Value extract_single_article(const Value& entry) {
        Value formats = Value::array({});
        auto hls = jstr(entry, "VoiceHlsFile");
        if (hls) {
            formats.as_array().push_back(Value::object({
                {"url", Value(*hls)},
                {"format_id", Value("hls")},
                {"ext", Value("m4a")},
                {"acodec", Value("aac")},
                {"vcodec", Value("none")},
                {"protocol", Value("m3u8_native")},
            }));
        }
        auto mp3 = jstr(entry, "VoiceFile");
        if (mp3) {
            formats.as_array().push_back(Value::object({
                {"url", Value(*mp3)},
                {"format_id", Value("mp3")},
                {"ext", Value("mp3")},
                {"acodec", Value("mp3")},
                {"vcodec", Value("none")},
            }));
        }
        return Value::object({
            {"id", jstr_or_num(entry, "ArticleId") ? Value(*jstr_or_num(entry, "ArticleId")) : Value()},
            {"title", str_or_null(jstr(entry, "ArticleTitle"))},
            {"description", str_or_null(jstr(entry, "MediaName"))},
            {"formats", formats},
        });
    }
    Value extract_from_playlist_data(const Value& value) {
        std::string voice_id = jstr_or_num(value, "PlaylistId").value_or("");
        Value items = Value::array({});
        const Value* voice_data = jget(value, "VoiceData");
        if (voice_data && voice_data->is_array())
            for (const Value& vd : voice_data->as_array())
                items.as_array().push_back(extract_single_article(vd));
        auto published = jstr(value, "Published");
        return playlist_result(items, voice_id, jstr(value, "PlaylistName"),
                               std::nullopt, true,
                               Value::object({
                                   {"uploader", str_or_null(jstr(value, "SpeakerName"))},
                                   {"uploader_id", str_or_null(jstr_or_num(value, "SpeakerId"))},
                                   {"channel", str_or_null(jstr(value, "ChannelName"))},
                                   {"channel_id", str_or_null(jstr_or_num(value, "ChannelId"))},
                                   {"upload_date", published ? str_or_null(unified_strdate(*published, false)) : Value()},
                               }));
    }
};

class VoicyIE : public VoicyBaseIE {
public:
    bool working() const override { return false; }
    std::string ie_key() const override { return "Voicy"; }
    std::string valid_url() const override {
        return R"(https?://voicy\.jp/channel/(?P<channel_id>\d+)/(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [named, groups] = match_valid_url(url);
        std::string voice_id = named.count("id") ? named.at("id") : "";
        std::string channel_id = named.count("channel_id") ? named.at("channel_id") : "";
        auto [clean_url, article_list] = unsmuggle_url(url);
        Value list;
        if (article_list && article_list->is_object()) {
            list = *article_list;
        } else {
            list = call_api("https://vmw.api.voicy.jp/articles_list?channel_id=" + channel_id +
                                "&pid=" + voice_id,
                            voice_id, ctx);
        }
        return extract_from_playlist_data(list);
    }
};

class VoicyChannelIE : public VoicyBaseIE {
public:
    bool working() const override { return false; }
    std::string ie_key() const override { return "VoicyChannel"; }
    std::string valid_url() const override {
        return R"(https?://voicy\.jp/channel/(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string channel_id = match_id(url).value_or("");
        std::vector<Value> pages;
        std::string pager;
        for (int count = 1; count <= 100; ++count) {
            Value article_list = call_api(
                "https://vmw.api.voicy.jp/program_list/all?channel_id=" + channel_id +
                    "&limit=20&public_type=3" + pager,
                channel_id, ctx);
            const Value* playlist_data = jget(article_list, "PlaylistData");
            if (!playlist_data || !playlist_data->is_array() || playlist_data->as_array().empty())
                break;
            pages.push_back(article_list);
            const Value& last = playlist_data->as_array().back();
            std::string pid = jstr_or_num(last, "PlaylistId").value_or("");
            std::string published = jstr(last, "Published").value_or("");
            std::string play_count = jstr_or_num(last, "PlayCount").value_or("");
            pager = "&pid=" + pid + "&p_date=" + published + "&play_count=" + play_count;
        }
        std::optional<std::string> title, speaker_name;
        if (!pages.empty()) {
            const Value* first_data = jget(pages[0], "PlaylistData");
            if (first_data && first_data->is_array() && !first_data->as_array().empty()) {
                const Value& first = first_data->as_array()[0];
                title = jstr(first, "ChannelName");
                speaker_name = jstr(first, "SpeakerName");
            }
        }
        std::string playlist_title;
        if (title && !title->empty()) {
            playlist_title = *title;
        } else if (speaker_name && !speaker_name->empty()) {
            playlist_title = "Uploads from " + *speaker_name;
        } else {
            playlist_title = "Uploads from channel ID " + channel_id;
        }
        Value entries = Value::array({});
        for (const Value& page : pages) {
            const Value* playlist_data = jget(page, "PlaylistData");
            if (!playlist_data || !playlist_data->is_array()) continue;
            for (const Value& value : playlist_data->as_array()) {
                if (!value.is_object()) continue;
                std::string pid = jstr_or_num(value, "PlaylistId").value_or("");
                entries.as_array().push_back(url_result(
                    smuggle_url("https://voicy.jp/channel/" + channel_id + "/" + pid, value),
                    "Voicy"));
            }
        }
        return playlist_result(entries, channel_id, playlist_title, std::nullopt,
                               false,
                               Value::object({
                                   {"channel", str_or_null(speaker_name)},
                                   {"channel_id", Value(channel_id)},
                               }));
    }
};

// ---- volejtv.py: VolejTVIE / VolejTVClubPlaylistIE / VolejTVCategoryPlaylistIE ----

class VolejTVBaseIE : public InfoExtractor {
protected:
    Value call_api(const std::string& endpoint, const std::string& display_id,
                   ExtractContext& ctx,
                   const std::map<std::string, std::string>& query = {}) {
        auto data = ctx.json("https://api-volejtv-prod.apps.okd4.devopsie.cloud/api/" + endpoint,
                             display_id, true, std::nullopt, query);
        if (!data) throw ExtractorError("Unable to download API response");
        return *data;
    }
};

class VolejTVIE : public VolejTVBaseIE {
public:
    std::string ie_key() const override { return "VolejTV"; }
    std::string valid_url() const override {
        return R"(https?://volej\.tv/match/(?P<id>\d+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        Value json_data = call_api("match/" + video_id, video_id, ctx);
        Value formats = Value::array({});
        const Value* videos = jget(json_data, "videos");
        if (videos && videos->is_array() && !videos->as_array().empty()) {
            const Value* qualities = jget(videos->as_array()[0], "qualities");
            if (qualities && qualities->is_array()) {
                static const std::map<std::string, long long> kHeights = {
                    {"6000", 1080}, {"2400", 720}, {"1500", 480}, {"800", 360},
                };
                for (const Value& video : qualities->as_array()) {
                    if (!video.is_object()) continue;
                    auto path = jstr(video, "cloud_front_path");
                    if (!path || !url_or_none(*path)) continue;
                    std::string quality = jstr_or_num(video, "quality").value_or("");
                    // Upstream quirk: TBR_HEIGHT_MAPPING.get is called with
                    // the raw (int) quality, so the str-keyed map never
                    // matches and height is always dropped.
                    const Value* quality_v = jget(video, "quality");
                    std::optional<long long> height;
                    if (quality_v && quality_v->is_string()) {
                        auto hi = kHeights.find(quality_v->as_string());
                        if (hi != kHeights.end()) height = hi->second;
                    }
                    formats.as_array().push_back(Value::object({
                        {"url", Value(*path)},
                        {"tbr", quality.empty() ? Value() : ll_or_null(int_or_none(Value(quality)))},
                        {"format_id", str_or_null(jstr_or_num(video, "id"))},
                        {"height", height ? Value(static_cast<double>(*height)) : Value()},
                    }));
                }
            }
        }
        auto match_time = jstr(json_data, "match_time");
        auto timestamp = match_time ? unified_timestamp(*match_time) : std::nullopt;
        std::vector<std::string> teams;
        const Value* teams_v = jget(json_data, "teams");
        if (teams_v && teams_v->is_array()) {
            for (const Value& t : teams_v->as_array()) {
                auto s = jstr(t, "shortcut");
                if (s) teams.push_back(*s);
            }
        }
        teams = ordered_set(teams);
        if (teams.size() > 2) {
            auto it = std::find(teams.begin(), teams.end(), "FIN");
            if (it != teams.end()) teams.erase(it);
        }
        std::vector<std::string> categories;
        const Value* cat = jget(json_data, "category");
        if (cat && cat->is_object()) {
            auto t = jstr(*cat, "title");
            if (t) categories.push_back(*t);
        }
        std::string title = join_nonempty(
            {std::optional<std::string>(join_nonempty(
                 [&] { std::vector<std::optional<std::string>> v; for (auto& t : teams) v.push_back(t); return v; }(), "-")),
             timestamp ? strftime_or_none(*timestamp, "(%Y-%m-%d)") : std::nullopt},
            " ");
        return Value::object({
            {"id", Value(video_id)},
            {"series", str_or_null(jstr(json_data, "competition_name"))},
            {"season", str_or_null(jstr(json_data, "season"))},
            {"timestamp", ll_or_null(timestamp)},
            {"categories", categories.empty() ? Value() : arr_from(categories)},
            {"thumbnail", str_or_null(jstr(json_data, "poster"))},
            {"formats", formats},
            {"title", Value(title)},
        });
    }
};

class VolejTVPlaylistBaseIE : public VolejTVBaseIE {
protected:
    virtual std::string api_filter() const = 0;
    virtual int page_size() const = 0;
    Value get_page(const std::string& playlist_id, int page, ExtractContext& ctx) {
        return call_api("match/" + api_filter() + "/" + playlist_id, playlist_id, ctx,
                        {{"page", std::to_string(page + 1)},
                         {"take", std::to_string(page_size())},
                         {"order", "DESC"}});
    }
    Value entries_for(const std::string& playlist_id, const Value& first_page_data,
                      int total_pages, ExtractContext& ctx) {
        Value entries = Value::array({});
        for (int page = 0; page < total_pages && page < 100; ++page) {
            Value data = page == 0 ? first_page_data : get_page(playlist_id, page, ctx);
            const Value* items = jget(data, "data");
            if (!items || !items->is_array()) continue;
            for (const Value& item : items->as_array()) {
                auto id = jstr_or_num(item, "id");
                if (!id) continue;
                entries.as_array().push_back(
                    url_result("https://volej.tv/match/" + *id, "VolejTV"));
            }
        }
        return entries;
    }
};

class VolejTVClubPlaylistIE : public VolejTVPlaylistBaseIE {
public:
    std::string ie_key() const override { return "VolejTVClubPlaylist"; }
    std::string valid_url() const override {
        return R"(https?://volej\.tv/klub/(?P<id>\d+))";
    }
protected:
    std::string api_filter() const override { return "by-team-id-paginated"; }
    int page_size() const override { return 6; }
public:
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string playlist_id = match_id(url).value_or("");
        Value team = call_api("team/show/" + playlist_id, playlist_id, ctx);
        std::string title = jstr(team, "title").value_or("");
        Value first_page = get_page(playlist_id, 0, ctx);
        const Value* meta = jget(first_page, "meta");
        auto total_pages = meta ? jint_opt(jget(*meta, "pageCount")) : std::nullopt;
        if (!total_pages) throw ExtractorError("Unable to extract page count");
        return playlist_result(entries_for(playlist_id, first_page, (int)*total_pages, ctx),
                               playlist_id, title);
    }
};

class VolejTVCategoryPlaylistIE : public VolejTVPlaylistBaseIE {
public:
    std::string ie_key() const override { return "VolejTVCategoryPlaylist"; }
    std::string valid_url() const override {
        return R"(https?://volej\.tv/kategorie/(?P<id>[^/$?]+))";
    }
protected:
    std::string api_filter() const override { return "by-category-id-paginated"; }
    int page_size() const override { return 10; }
public:
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string playlist_id = match_id(url).value_or("");
        Value categories = call_api("category", playlist_id, ctx);
        std::string category_id, title;
        if (categories.is_array()) {
            for (const Value& category : categories.as_array()) {
                if (!category.is_object()) continue;
                if (!jstr(category, "slug") || !jstr_or_num(category, "id") || !jstr(category, "title"))
                    continue;
                if (jstr(category, "slug").value_or("") == playlist_id) {
                    category_id = jstr_or_num(category, "id").value_or("");
                    title = jstr(category, "title").value_or("");
                    break;
                }
            }
        }
        if (category_id.empty()) throw ExtractorError("Unable to extract category");
        Value first_page = get_page(category_id, 0, ctx);
        const Value* meta = jget(first_page, "meta");
        auto total_pages = meta ? jint_opt(jget(*meta, "pageCount")) : std::nullopt;
        if (!total_pages) throw ExtractorError("Unable to extract page count");
        return playlist_result(entries_for(category_id, first_page, (int)*total_pages, ctx),
                               playlist_id, title);
    }
};

// ---- voxmedia.py: VoxMediaVolumeIE / VoxMediaIE ----

class VoxMediaVolumeIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "VoxMediaVolume"; }
    std::string valid_url() const override {
        return R"(https?://volume\.vox-cdn\.com/embed/(?P<id>[0-9a-f]{9}))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto setup_s = rx_fatal(ctx, {R"(setup\s*=\s*({.+});)"}, *webpage, "setup");
        auto setup = parse_json_ie(setup_s, video_id);
        if (!setup) throw ExtractorError("Unable to parse setup JSON");
        const Value* player_setup = jget(*setup, "player_setup");
        if (!player_setup) player_setup = &*setup;
        const Value* video_data_v = jget(*player_setup, "video");
        Value video_data = video_data_v ? *video_data_v : Value::object({});
        const Value* formatted = jget(video_data, "formatted_metadata");
        Value formatted_metadata = formatted ? *formatted : Value::object({});
        auto first_present = [](const std::optional<std::string>& a,
                                const std::optional<std::string>& b) {
            if (a && !a->empty()) return a;
            if (b && !b->empty()) return b;
            return std::optional<std::string>();
        };
        Value info = Value::object({
            {"id", Value(video_id)},
            {"title", str_or_null(first_present(jstr(*player_setup, "title"), jstr(video_data, "title_short")))},
            {"description", str_or_null(first_present(jstr(video_data, "description_long"), jstr(video_data, "description_short")))},
            {"thumbnail", str_or_null(first_present(jstr(formatted_metadata, "thumbnail"), jstr(video_data, "brightcove_thumbnail")))},
            {"timestamp", [&] { auto d = jstr(formatted_metadata, "video_publish_date"); auto ts = d ? unified_timestamp(*d) : std::nullopt; return ll_or_null(ts); }()},
        });
        const Value* embed_assets = jget(*setup, "embed_assets");
        const Value* chorus = embed_assets ? jget(*embed_assets, "chorus") : nullptr;
        Value asset = chorus ? *chorus : Value::object({});
        Value formats = Value::array({});
        auto hls_url = jstr(asset, "hls_url");
        if (hls_url) {
            M3u8Opts o;
            o.ext = "mp4";
            o.entry_protocol = "m3u8_native";
            o.m3u8_id = "hls";
            o.fatal = false;
            for (auto& f : ctx.m3u8_formats(*hls_url, video_id, o)) formats.as_array().push_back(f);
        }
        auto mp4_url = jstr(asset, "mp4_url");
        if (mp4_url) {
            auto tbr = rx_opt(ctx, {R"(-(\d+)k\.)"}, *mp4_url, "bitrate");
            std::string format_id = "http";
            if (tbr) format_id += "-" + *tbr;
            formats.as_array().push_back(Value::object({
                {"format_id", Value(format_id)},
                {"url", Value(*mp4_url)},
                {"tbr", tbr ? ll_or_null(int_or_none(Value(*tbr))) : Value()},
            }));
        }
        if (!formats.as_array().empty()) {
            info.set("formats", formats);
            info.set("duration", ll_or_null(jint_opt(jget(asset, "duration"))));
            return info;
        }
        for (const char* provider : {"youtube", "brightcove"}) {
            auto provider_id = jstr(video_data, std::string(provider) + "_id");
            if (!provider_id) continue;
            if (std::string(provider) == "brightcove")
                throw ExtractorError("Vox Brightcove embeds are currently unsupported");
            // Deviation: Python returns the bare video id as url; the C++
            // dispatcher cannot resolve a bare id, so use the watch URL.
            info.set("_type", Value("url_transparent"));
            info.set("url", Value("https://www.youtube.com/watch?v=" + *provider_id));
            info.set("ie_key", Value("Youtube"));
            return info;
        }
        throw ExtractorError("Unable to find provider video id");
    }
};

class VoxMediaIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "VoxMedia"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?(?:(?:theverge|vox|sbnation|eater|polygon|curbed|racked|funnyordie)\.com|recode\.net)/(?:[^/]+/)*(?P<id>[^/?]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string display_id = match_id(url).value_or("");
        auto webpage_raw = ctx.webpage(url, display_id);
        if (!webpage_raw) throw ExtractorError("Unable to download webpage");
        std::string webpage = url_unquote(*webpage_raw);
        auto make_entry = [&](const std::string& provider_id, const std::string& provider_type,
                              const std::optional<std::string>& title,
                              const std::optional<std::string>& description) {
            std::string video_url;
            std::string ie;
            if (provider_type == "youtube") {
                // Deviation: Python uses the bare id as url (see VolumeIE).
                video_url = "https://www.youtube.com/watch?v=" + provider_id;
                ie = "Youtube";
            } else {
                video_url = "http://volume.vox-cdn.com/embed/" + provider_id;
                ie = "VoxMediaVolume";
            }
            Value entry = url_result(video_url, ie, std::nullopt, std::nullopt, true);
            if (title) entry.set("title", Value(*title));
            else { auto t = og_title(ctx, webpage); if (t) entry.set("title", Value(*t)); }
            if (description) entry.set("description", Value(*description));
            else { auto d = og_desc(ctx, webpage); if (d) entry.set("description", Value(*d)); }
            return entry;
        };
        Value entries = Value::array({});
        auto entries_s = rx_opt(ctx, {R"(Chorus\.VideoContext\.addVideo\((\[{.+}\])\);)",
                                      R"(var\s+entry\s*=\s*({.+});)",
                                      R"(SBN\.VideoLinkset\.entryGroup\(\s*(\[.+\]))"}, webpage, "video data");
        if (entries_s) {
            auto entries_data = parse_json_ie(*entries_s, display_id);
            if (entries_data) {
                std::vector<Value> items;
                if (entries_data->is_object()) items.push_back(*entries_data);
                else if (entries_data->is_array()) items = entries_data->as_array();
                for (const Value& video_data : items) {
                    if (!video_data.is_object()) continue;
                    auto pid = jstr(video_data, "provider_video_id");
                    auto ptype = jstr(video_data, "provider_video_type");
                    if (!pid || !ptype) continue;
                    if (ptype != "youtube" && ptype != "volume") continue;
                    entries.as_array().push_back(make_entry(
                        *pid, *ptype, jstr(video_data, "title"), jstr(video_data, "description")));
                }
            }
        }
        auto volume_uuid = rx_opt(ctx, {R"(data-volume-uuid="([^"]+))"}, webpage, "volume uuid");
        if (volume_uuid) entries.as_array().push_back(make_entry(*volume_uuid, "volume", std::nullopt, std::nullopt));
        if (entries.as_array().size() == 1) return entries.as_array()[0];
        return playlist_result(entries, display_id, og_title(ctx, webpage), og_desc(ctx, webpage));
    }
};

// ---- vrsquare.py: VrSquareIE / VrSquareChannelIE / VrSquareSearchIE / VrSquareSectionIE ----

class VrSquareIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "VrSquare"; }
    std::string valid_url() const override {
        return R"(https?://livr\.jp/contents/(?P<id>[\w-]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto status = ctx.json("https://livr.jp/webApi/contentsStatus/" + video_id, video_id,
                               false);
        if (status && jstr(*status, "result_code") == "40407")
            // Deviation: no login-required error type in C++; plain error.
            throw ExtractorError("Unable to access this video (login required)");
        // Deviation: the injected fetcher has no HTTP status, so the
        // upstream HTTP-500 -> 'app-only videos are not supported' mapping
        // is lost; a failed play-URL fetch raises a generic error.
        auto web_api = ctx.json("https://livr.jp/webApi/play/url/" + video_id, video_id);
        if (!web_api) throw ExtractorError("Unable to download play URL");
        std::optional<std::string> m3u8_url;
        const Value* urls = jget(*web_api, "urls");
        if (urls && urls->is_array()) {
            for (const Value& u : urls->as_array()) {
                auto s = jstr(u, "url");
                if (s) { m3u8_url = s; break; }
            }
        }
        Value formats = Value::array({});
        if (m3u8_url) {
            M3u8Opts o;
            o.ext = "mp4";
            o.fatal = false;
            for (auto& f : ctx.m3u8_formats(*m3u8_url, video_id, o)) formats.as_array().push_back(f);
        }
        std::optional<double> duration;
        auto time_el = find_element(std::nullopt, std::nullopt, std::string("layout-product-data-time"),
                                    std::nullopt, std::nullopt)(Value(*webpage));
        if (time_el && time_el->is_string()) duration = parse_duration(*time_el);
        Value tags = Value::array({});
        auto tag_els = find_elements(std::nullopt, std::string("search-tag"), std::nullopt,
                                     std::nullopt)(Value(*webpage));
        if (tag_els && tag_els->is_array()) {
            for (const Value& t : tag_els->as_array()) {
                if (!t.is_string()) continue;
                auto cleaned = clean_html(t.as_string());
                if (cleaned) tags.as_array().push_back(Value(*cleaned));
            }
        }
        return Value::object({
            {"id", Value(video_id)},
            {"title", str_or_null(html_search_meta({"og:title", "twitter:title"}, *webpage,
                                                   std::nullopt, nonfatal_opts(ctx)))},
            {"description", str_or_null(html_search_meta({"description"}, *webpage,
                                                         std::nullopt, nonfatal_opts(ctx)))},
            {"formats", formats},
            {"thumbnail", str_or_null(og_thumb(ctx, *webpage))},
            {"duration", num_or_null(duration)},
            {"tags", tags},
        });
    }
};

class VrSquarePlaylistBaseIE : public InfoExtractor {
protected:
    Value fetch_vids_from_html(const std::string& html, ExtractContext& ctx) {
        Value entries = Value::array({});
        auto elements = find_elements(std::nullopt, std::string("video"), std::nullopt,
                                      std::nullopt, true)(Value(html));
        if (!elements || !elements->is_array()) return entries;
        for (const Value& el : elements->as_array()) {
            if (!el.is_string()) continue;
            Value attrs = extract_attributes(el.as_string());
            auto data_url = jstr(attrs, "data-url");
            if (!data_url) continue;
            std::string path = remove_start(*data_url, "/contents/");
            entries.as_array().push_back(
                url_result("https://livr.jp/contents/" + path, "VrSquare"));
        }
        return entries;
    }
    Value fetch_vids_from_ajax(const Value& ajax, ExtractContext& ctx) {
        Value entries = Value::array({});
        const Value* list = jget(ajax, "contents_render_list");
        if (!list || !list->is_array()) return entries;
        for (const Value& item : list->as_array()) {
            if (!item.is_string()) continue;
            // Keep the returned Value in a named local: ranging over
            // .as_array() of a temporary would dangle (use-after-free).
            Value vids = fetch_vids_from_html(item.as_string(), ctx);
            for (auto& e : vids.as_array())
                entries.as_array().push_back(e);
        }
        return entries;
    }
    Value entries_paged(const std::string& path, const std::string& display_id,
                        ExtractContext& ctx,
                        const std::map<std::string, std::string>& extra_query = {}) {
        Value entries = Value::array({});
        for (int page = 1; page <= 100; ++page) {
            std::map<std::string, std::string> query = {{"p", std::to_string(page)}};
            for (auto& kv : extra_query) query[kv.first] = kv.second;
            auto ajax = ctx.json("https://livr.jp" + path, display_id, true, std::nullopt, query);
            if (!ajax) break;
            Value page_entries = fetch_vids_from_ajax(*ajax, ctx);
            for (auto& e : page_entries.as_array())
                entries.as_array().push_back(e);
            bool has_next = false;
            const Value* hn = jget(*ajax, "has_next");
            if (!hn) hn = jget(*ajax, "hasNext");
            if (hn && hn->is_bool()) has_next = hn->as_bool();
            if (!has_next) break;
        }
        return entries;
    }
};

class VrSquareChannelIE : public VrSquarePlaylistBaseIE {
public:
    std::string ie_key() const override { return "VrSquareChannel"; }
    std::string valid_url() const override {
        return R"(https?://livr\.jp/channel/(?P<id>\w+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string playlist_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, playlist_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        return playlist_result(entries_paged("/ajax/channel/" + playlist_id, playlist_id, ctx),
                               playlist_id, og_title(ctx, *webpage));
    }
};

class VrSquareSearchIE : public VrSquarePlaylistBaseIE {
public:
    std::string ie_key() const override { return "VrSquareSearch"; }
    std::string valid_url() const override {
        return R"(https?://livr\.jp/web-search/?\?(?:[^#]+&)?w=[^#]+)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto qs = parse_qs(url);
        const std::vector<std::string>* w = qs.get("w");
        if (!w || w->empty()) throw ExtractorError("Unable to extract search query");
        std::string search_query = (*w)[0];
        return playlist_result(
            entries_paged("/ajax/web-search", search_query, ctx, {{"w", search_query}}),
            search_query);
    }
};

class VrSquareSectionIE : public VrSquarePlaylistBaseIE {
public:
    std::string ie_key() const override { return "VrSquareSection"; }
    std::string valid_url() const override {
        return R"(https?://livr\.jp/(?:category|headline)/(?P<id>\w+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string playlist_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, playlist_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        return playlist_result(fetch_vids_from_html(*webpage, ctx),
                               playlist_id, og_title(ctx, *webpage));
    }
};

// ---- vtv.py: VTVGoIE / VTVIE ----

class VTVGoIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "VTVGo"; }
    std::string valid_url() const override {
        // Python has two _VALID_URL patterns; combined here with a second
        // named group (id2) since one name cannot be defined twice.
        return R"(https?://(?:www\.)?vtvgo\.vn/(?:(?:kho-video|tin-tuc)/[\w.-]*?(?P<id>\d+)(?:\.[a-z]+|/)?(?:$|[?#])|digital/detail\.php\?(?:[^#]+&)?content_id=(?P<id2>\d+)))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [named, groups] = match_valid_url(url);
        std::string video_id = named.count("id") ? named.at("id")
            : (named.count("id2") ? named.at("id2") : "");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        std::string m3u8_url = rx_fatal(ctx, {R"((?:var\s+link\s*=\s*|addPlayer\()["'](https://[^"']+/index\.m3u8)["'])"},
                                        *webpage, "m3u8 url");
        M3u8Opts o;
        o.ext = "mp4";
        Value formats = Value::array({});
        for (auto& f : ctx.m3u8_formats(m3u8_url, video_id, o)) formats.as_array().push_back(f);
        return Value::object({
            {"id", Value(video_id)},
            {"title", str_or_null(og_title(ctx, *webpage))},
            {"description", str_or_null(og_desc(ctx, *webpage))},
            {"thumbnail", str_or_null(og_thumb(ctx, *webpage))},
            {"formats", formats},
        });
    }
};

class VTVIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "VTV"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?vtv\.vn/video/[\w-]*?(?P<id>\d+)\.htm)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto inner = get_element_html_by_class("VCSortableInPreviewMode",
                       get_element_html_by_class("video-highlight-box", *webpage).value_or(""));
        if (!inner) throw ExtractorError("Unable to extract video data");
        Value attrs = extract_attributes(*inner);
        auto data_vid = jstr(attrs, "data-vid");
        if (!data_vid) throw ExtractorError("Unable to extract data-vid");
        std::string m3u8_url = "https://cdn-videos.vtv.vn/" +
            remove_start(*data_vid, "vtv.mediacdn.vn/") + "/master.m3u8";
        M3u8Opts o;
        o.ext = "mp4";
        Value formats = Value::array({});
        for (auto& f : ctx.m3u8_formats(m3u8_url, video_id, o)) formats.as_array().push_back(f);
        return Value::object({
            {"id", Value(video_id)},
            {"title", str_or_null(og_title(ctx, *webpage))},
            {"description", str_or_null(og_desc(ctx, *webpage))},
            {"thumbnail", str_or_null(og_thumb(ctx, *webpage))},
            {"formats", formats},
        });
    }
};

// ---- washingtonpost.py: WashingtonPostIE / WashingtonPostArticleIE ----

class WashingtonPostIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "WashingtonPost"; }
    std::string valid_url() const override {
        return R"((?:washingtonpost:|https?://(?:www\.)?washingtonpost\.com/(?:video|posttv)/(?:[^/]+/)*)(?P<id>[\da-f]{8}-[\da-f]{4}-[\da-f]{4}-[\da-f]{4}-[\da-f]{12}))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        return url_result("arcpublishing:wapo:" + video_id, "ArcPublishing", video_id);
    }
};

class WashingtonPostArticleIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "WashingtonPostArticle"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?washingtonpost\.com/(?:[^/]+/)*(?P<id>[^/?#]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string page_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, page_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto title = og_title(ctx, *webpage);
        if (!title) throw ExtractorError("Unable to extract title");
        std::vector<std::string> uuids;
        for (auto& m : findall_regex(
                 R"RX((?:<div\s+class="posttv-video-embed[^>]*?data-uuid=|data-video-uuid=)"([^"]+)")RX",
                 *webpage)) {
            if (m.size() > 1 && !m[1].empty()) uuids.push_back(m[1]);
        }
        if (uuids.empty()) {
            auto json_data = search_nextjs_data(*webpage, page_id);
            const Value* content_elements = nullptr;
            const Value* props = jget(json_data, "props");
            const Value* page_props = props ? jget(*props, "pageProps") : nullptr;
            const Value* global_content = page_props ? jget(*page_props, "globalContent") : nullptr;
            if (global_content) content_elements = jget(*global_content, "content_elements");
            if (content_elements && content_elements->is_array()) {
                for (const Value& el : content_elements->as_array()) {
                    if (!el.is_object()) continue;
                    if (jstr(el, "type") != "video") continue;
                    auto id = jstr(el, "_id");
                    if (id) uuids.push_back(*id);
                }
            }
        }
        Value entries = Value::array({});
        for (auto& uuid : uuids)
            entries.as_array().push_back(url_result("washingtonpost:" + uuid, "WashingtonPost", uuid));
        return playlist_result(entries, page_id, title);
    }
};

// ---- wat.py: WatIE ----

class WatIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Wat"; }
    std::string valid_url() const override {
        return R"((?:wat:|https?://(?:www\.)?wat\.tv/video/.*-)(?P<id>[0-9a-z]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        bool digits = !video_id.empty() &&
            std::all_of(video_id.begin(), video_id.end(), [](char c) { return std::isdigit((unsigned char)c); });
        if (!digits || video_id.size() <= 6) {
            // Python: str(int(video_id, 36)).
            long long n = 0;
            for (char c : video_id) {
                int d;
                if (c >= '0' && c <= '9') d = c - '0';
                else if (c >= 'a' && c <= 'z') d = c - 'a' + 10;
                else if (c >= 'A' && c <= 'Z') d = c - 'A' + 10;
                else throw ExtractorError("Invalid video id");
                n = n * 36 + d;
            }
            video_id = std::to_string(n);
        }
        auto video_data = ctx.json("https://mediainfo.tf1.fr/mediainfocombo/" + video_id,
                                   video_id, true, std::nullopt, {{"pver", "5010000"}});
        if (!video_data) throw ExtractorError("Unable to download media info");
        const Value* media_v = jget(*video_data, "media");
        if (!media_v) throw ExtractorError("Unable to extract media info");
        const Value& video_info = *media_v;
        auto error_desc = jstr(video_info, "error_desc");
        if (error_desc) {
            auto error_code = jstr(video_info, "error_code");
            if (error_code == "GEOBLOCKED")
                throw ExtractorError(*error_desc);
            if (error_code == "DELIVERY_ERROR") {
                const Value* delivery = jget(*video_data, "delivery");
                auto code = delivery ? jint_opt(jget(*delivery, "code")) : std::nullopt;
                if (code && (*code == 403 || *code == 500))
                    throw ExtractorError("This video is DRM protected");
                std::string desc = *error_desc;
                if (delivery) {
                    const Value* err = jget(*delivery, "error");
                    if (err && err->is_string()) desc += ": " + err->as_string();
                }
                throw ExtractorError(desc);
            }
            throw ExtractorError(*error_desc);
        }
        std::string title = jstr(video_info, "title").value_or("");
        Value formats = Value::array({});
        Value subtitles = Value::object({});
        auto extract_formats = [&](const std::map<std::string, std::string>& manifest_urls) {
            for (auto& [f, f_url] : manifest_urls) {
                if (f_url.empty()) continue;
                if (f == "dash" || f == "mpd") {
                    std::string fixed = f_url;
                    const std::string from = "://das-q1.tf1.fr/", to = "://das-q1-ssl.tf1.fr/";
                    auto pos = fixed.find(from);
                    if (pos != std::string::npos) fixed.replace(pos, from.size(), to);
                    ManifestOpts o;
                    o.mpd_id = "dash";
                    o.fatal = false;
                    auto [fmts, subs] = ctx.mpd_formats_and_subtitles(fixed, video_id, o);
                    for (auto& fmt : fmts) formats.as_array().push_back(fmt);
                    subtitles = merge_subtitles({subtitles, subs});
                } else if (f == "hls") {
                    M3u8Opts o;
                    o.ext = "mp4";
                    o.entry_protocol = "m3u8_native";
                    o.m3u8_id = "hls";
                    o.fatal = false;
                    auto [fmts, subs] = ctx.m3u8_formats_and_subtitles(f_url, video_id, o);
                    for (auto& fmt : fmts) formats.as_array().push_back(fmt);
                    subtitles = merge_subtitles({subtitles, subs});
                }
            }
        };
        const Value* delivery_v = jget(*video_data, "delivery");
        Value delivery = delivery_v ? *delivery_v : Value::object({});
        {
            std::map<std::string, std::string> one;
            auto fmt = jstr(delivery, "format");
            auto durl = jstr(delivery, "url");
            if (fmt && durl) one[*fmt] = *durl;
            extract_formats(one);
        }
        if (formats.as_array().empty()) {
            const Value* drm = jget(delivery, "drm");
            if (drm && drm->is_bool() && drm->as_bool())
                throw ExtractorError("This video is DRM protected");
            auto manifest_urls = ctx.json("http://www.wat.tv/get/webhtml/" + video_id,
                                          video_id, false);
            if (manifest_urls && manifest_urls->is_object()) {
                std::map<std::string, std::string> urls;
                for (auto& [k, v] : manifest_urls->as_object())
                    if (v.is_string()) urls[k] = v.as_string();
                extract_formats(urls);
            }
        }
        std::optional<std::string> upload_date;
        const Value* mediametrie = jget(*video_data, "mediametrie");
        const Value* chapters = mediametrie ? jget(*mediametrie, "chapters") : nullptr;
        if (chapters && chapters->is_array() && !chapters->as_array().empty()) {
            auto estat = jstr(chapters->as_array()[0], "estatS4");
            if (estat) upload_date = unified_strdate(*estat);
        }
        return Value::object({
            {"id", Value(video_id)},
            {"title", Value(title)},
            {"thumbnail", str_or_null(jstr(video_info, "preview"))},
            {"upload_date", str_or_null(upload_date)},
            {"duration", ll_or_null(jint_opt(jget(video_info, "duration")))},
            {"formats", formats},
            {"subtitles", subtitles},
        });
    }
};

// ---- wdr.py: WDRIE / WDRPageIE / WDRElefantIE ----

static std::string wdr_asset_url(const std::string& wdr_id) {
    size_t id_len = std::max(wdr_id.size(), (size_t)5);
    return "https://deviceids-medp.wdr.de/ondemand/" + wdr_id.substr(0, id_len - 4) +
           "/" + wdr_id + ".js";
}

class WDRIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "WDR"; }
    std::string valid_url() const override {
        // Flattened (?x) pattern; the upstream (?!mediathek/) negative
        // lookahead is dropped (PyRegex has no lookahead), so a
        // kinder.wdr.de/mediathek/... .js URL would also match here.
        return R"(https?://(?:deviceids-medp\.wdr\.de/ondemand/\d+/|kinder\.wdr\.de/[^#?]+-)(?P<id>\d+)\.(?:js|assetjsonp))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        std::string fetch_url = url;
        if (url.rfind("wdr:", 0) == 0) {
            video_id = url.substr(4);
            fetch_url = wdr_asset_url(video_id);
        }
        auto metadata = download_json(ctx.fetch, fetch_url, video_id, std::nullopt, true,
                                      std::nullopt, {}, {},
                                      [](const std::string& s) { return strip_jsonp(s); });
        if (!metadata) throw ExtractorError("Unable to download metadata");
        bool is_live = jstr(*metadata, "mediaType") == "live";
        const Value* tracker_data_v = jget(*metadata, "trackerData");
        if (!tracker_data_v) throw ExtractorError("Unable to extract tracker data");
        const Value& tracker_data = *tracker_data_v;
        std::string title = jstr(tracker_data, "trackerClipTitle").value_or("");
        const Value* media_resource_v = jget(*metadata, "mediaResource");
        Value media_resource = media_resource_v ? *media_resource_v : Value::object({});
        Value formats = Value::array({});
        Value subtitles = Value::object({});
        auto add_sub = [&](const std::string& lang, const std::string& sub_url,
                           const std::string& ext) {
            Value* arr = subtitles.find(lang);
            if (!arr) {
                subtitles.set(lang, Value::array({}));
                arr = subtitles.find(lang);
            }
            arr->as_array().push_back(Value::object({
                {"url", Value(sub_url)},
                {"ext", Value(ext)},
            }));
        };
        if (media_resource.is_object()) {
            for (auto& [kind, media] : media_resource.as_object()) {
                if (kind == "captionsHash") {
                    if (!media.is_object()) continue;
                    for (auto& [ext, sub_url] : media.as_object()) {
                        if (sub_url.is_string()) add_sub("de", sub_url.as_string(), ext);
                    }
                    continue;
                }
                if (kind != "dflt" && kind != "alt") continue;
                if (!media.is_object()) continue;
                for (auto& [tag_name, medium_url_v] : media.as_object()) {
                    if (tag_name != "videoURL" && tag_name != "audioURL") continue;
                    if (!medium_url_v.is_string()) continue;
                    std::string medium_url = medium_url_v.as_string();
                    auto ext = determine_ext(medium_url);
                    if (ext == "m3u8") {
                        M3u8Opts o;
                        o.ext = "mp4";
                        o.entry_protocol = "m3u8_native";
                        o.m3u8_id = "hls";
                        for (auto& f : ctx.m3u8_formats(medium_url, video_id, o))
                            formats.as_array().push_back(f);
                    } else if (ext == "f4m") {
                        std::string manifest_url = update_url_query(
                            medium_url, {{"hdcore", {"3.2.0"}}, {"plugin", {"aasp-3.2.0.77.18"}}});
                        ManifestOpts o;
                        o.f4m_id = "hds";
                        o.fatal = false;
                        for (auto& f : ctx.f4m_formats(manifest_url, video_id, o))
                            formats.as_array().push_back(f);
                    } else if (ext == "smil") {
                        ManifestOpts o;
                        o.fatal = false;
                        for (auto& f : ctx.smil_formats(medium_url, video_id, o))
                            formats.as_array().push_back(f);
                    } else {
                        Value a_format = Value::object({{"url", Value(medium_url)}});
                        // Deviation: Python HEAD-sniffs unknown_video URLs
                        // to detect the extension; the injected fetcher
                        // has no HEAD, so the ext stays unset.
                        formats.as_array().push_back(a_format);
                    }
                }
            }
        }
        auto caption_url = jstr(media_resource, "captionURL");
        if (caption_url) {
            // Python assigns (overwrites) subtitles['de'] here.
            subtitles.set("de", Value::array({Value::object({
                {"url", Value(*caption_url)},
                {"ext", Value("ttml")},
            })}));
        }
        const Value* captions_hash = jget(media_resource, "captionsHash");
        if (captions_hash && captions_hash->is_object()) {
            for (auto& [ext, format_url_v] : captions_hash->as_object()) {
                if (!format_url_v.is_string()) continue;
                auto format_url = url_or_none(format_url_v.as_string());
                if (!format_url) continue;
                auto det = determine_ext(*format_url);
                add_sub("de", *format_url, det ? *det : ext);
            }
        }
        return Value::object({
            {"id", Value(jstr(tracker_data, "trackerClipId").value_or(video_id))},
            {"title", Value(title)},
            {"alt_title", str_or_null(jstr(tracker_data, "trackerClipSubcategory"))},
            {"formats", formats},
            {"subtitles", subtitles},
            {"upload_date", [&] { auto t = jstr(tracker_data, "trackerClipAirTime"); return str_or_null(t ? unified_strdate(*t) : std::nullopt); }()},
            {"is_live", Value(is_live)},
        });
    }
};

class WDRPageIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "WDRPage"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\d?\.)?(?:(?:kinder\.)?wdr\d?|sportschau)\.de/(?:mediathek/)?(?:[^/]+/)*(?P<display_id>[^/]+)\.html|https?://(?:www\.)wdrmaus\.de/(?:[^/]+/)*?(?P<maus_id>[^/?#.]+)(?:/?|/index\.php5|\.php5)$)";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [named, groups] = match_valid_url(url);
        std::string display_id = "wdrmaus";
        if (named.count("display_id")) display_id = named.at("display_id");
        else if (named.count("maus_id")) display_id = named.at("maus_id");
        auto webpage = ctx.webpage(url, display_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        Value entries = Value::array({});
        // Python uses one verbose regex with backreferences and a
        // negative lookahead; PyRegex has no lookahead, so single- and
        // double-quoted data-extension attributes are matched separately
        // (the multiline videoLink variant is dropped).
        for (const std::string& q : {"'", "\""}) {
            std::string pat = "class=[\"'](?:mediaLink|wdrrPlayerPlayBtn|videoButton)\\b[^>]*?"
                              "data-extension(?:-ard)?=" + q + "([^" + q + "]+)" + q;
            for (auto& m : findall_regex(pat, *webpage)) {
                if (m.size() < 2 || m[1].empty()) continue;
                auto media_link_obj = parse_json_ie(
                    m[1], display_id,
                    [](const std::string& s) { return js_to_json(s); }, false);
                if (!media_link_obj) continue;
                const Value* media_obj = jget(*media_link_obj, "mediaObj");
                if (!media_obj) continue;
                auto jsonp_url = jstr(*media_obj, "url");
                if (!jsonp_url) continue;
                std::optional<std::string> clip_id = jstr(*media_obj, "ref");
                if (jsonp_url->size() >= 11 &&
                    jsonp_url->compare(jsonp_url->size() - 11, 11, ".assetjsonp") == 0) {
                    auto asset = download_json(ctx.fetch, *jsonp_url, display_id,
                                               std::nullopt, false, std::nullopt, {}, {},
                                               [](const std::string& s) { return strip_jsonp(s); });
                    if (asset) {
                        const Value* td = jget(*asset, "trackerData");
                        if (td) clip_id = jstr(*td, "trackerClipId");
                    }
                }
                if (clip_id && clip_id->size() > 4)
                    jsonp_url = wdr_asset_url(clip_id->substr(4));
                entries.as_array().push_back(url_result(*jsonp_url, "WDR"));
            }
        }
        if (entries.as_array().empty()) {
            for (auto& m : findall_regex(
                     R"(<a[^>]+href=["']([^"']+)["'][^>]+data-extension(?:-ard)?=)", *webpage)) {
                if (m.size() < 2 || m[1].empty()) continue;
                // Filter to page URLs matching _PAGE_REGEX.
                auto page_match = rx_opt(ctx, {R"(/(?:mediathek/)?(?:[^/]+/)*([^/]+)\.html)"},
                                         m[1], "page url");
                if (!page_match) continue;
                auto joined = urljoin(url, m[1]);
                if (joined) entries.as_array().push_back(url_result(*joined, "WDRPage"));
            }
        }
        return playlist_result(entries, display_id);
    }
};

class WDRElefantIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "WDRElefant"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)wdrmaus\.de/elefantenseite/#(?P<id>.+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string display_id = match_id(url).value_or("");
        auto table_of_contents = ctx.json(
            "https://www.wdrmaus.de/elefantenseite/data/tableOfContentsJS.php5", display_id);
        if (!table_of_contents) throw ExtractorError("Unable to download table of contents");
        const Value* entry = jget(*table_of_contents, display_id);
        if (!entry) throw ExtractorError(
            "No entry in site's table of contents for this URL. "
            "Is the fragment part of the URL (after the #) correct?");
        auto xml_path = jstr(*entry, "xmlPath");
        if (!xml_path) throw ExtractorError("Unable to extract xml path");
        auto xml_text = ctx.xml("https://www.wdrmaus.de/elefantenseite/" + *xml_path, display_id);
        if (!xml_text) throw ExtractorError("Unable to download XML metadata");
        auto xml_metadata = parse_xml(*xml_text);
        if (!xml_metadata) throw ExtractorError("Unable to parse XML metadata");
        auto zmdb_url = xml_metadata->xpath_text({"./movie/zmdb_url"});
        if (!zmdb_url) throw ExtractorError(display_id + " is not a video");
        return url_result(*zmdb_url, "WDR");
    }
};

// ---- webcaster.py: WebcasterIE / WebcasterFeedIE ----

class WebcasterIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Webcaster"; }
    std::string valid_url() const override {
        return R"(https?://bl\.webcaster\.pro/(?:quote|media)/start/free_(?P<id>[^/]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto xml_text = ctx.xml(url, video_id);
        if (!xml_text) throw ExtractorError("Unable to download XML");
        auto video = parse_xml(*xml_text);
        if (!video) throw ExtractorError("Unable to parse XML");
        auto title = video->xpath_text({".//event_name"});
        if (!title) throw ExtractorError("Unable to extract event name");
        Value formats = Value::array({});
        for (const std::optional<std::string>& format_id :
             {std::optional<std::string>(), std::optional<std::string>("noise")}) {
            std::string track_tag = join_nonempty(
                {std::optional<std::string>("track"), format_id}, "_");
            std::string m3u8_id = join_nonempty(
                {std::optional<std::string>("hls"), format_id}, "-");
            for (const XmlNode* track : video->findall_path(".//iphone/" + track_tag)) {
                if (track->text.empty()) continue;
                if (determine_ext(track->text) != "m3u8") continue;
                M3u8Opts o;
                o.ext = "mp4";
                o.entry_protocol = "m3u8_native";
                o.m3u8_id = m3u8_id;
                o.fatal = false;
                for (auto& f : ctx.m3u8_formats(track->text, video_id, o)) {
                    f.set("source_preference", Value(format_id ? 0.0 : 1.0));
                    auto note = track->attr("title");
                    f.set("format_note", note ? Value(*note) : Value());
                    formats.as_array().push_back(f);
                }
            }
        }
        return Value::object({
            {"id", Value(video_id)},
            {"title", Value(*title)},
            {"thumbnail", str_or_null(video->xpath_text({".//image"}))},
            {"formats", formats},
        });
    }
};

class WebcasterFeedIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "WebcasterFeed"; }
    std::string valid_url() const override {
        return R"(https?://bl\.webcaster\.pro/feed/start/free_(?P<id>[^/]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto xml_text = ctx.xml(url, video_id);
        if (!xml_text) throw ExtractorError("Unable to download XML");
        auto feed = parse_xml(*xml_text);
        if (!feed) throw ExtractorError("Unable to parse XML");
        auto video_url = feed->xpath_text({"video_hd", "video"});
        if (!video_url) throw ExtractorError("Unable to extract video url");
        return url_result(*video_url, "Webcaster");
    }
};

// ---- webofstories.py: WebOfStoriesIE / WebOfStoriesPlaylistIE ----

class WebOfStoriesIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "WebOfStories"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?webofstories\.com/play/(?:[^/]+/)?(?P<id>[0-9]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto title = og_title(ctx, *webpage);
        if (!title) title = rx_opt(ctx, {R"((?s)<strong>Title:\s*</strong>(.+?)<)"}, *webpage, "title");
        if (!title) throw ExtractorError("Unable to extract title");
        auto description = html_search_meta({"description"}, *webpage, std::nullopt,
                                            nonfatal_opts(ctx));
        auto thumbnail = og_thumb(ctx, *webpage);
        std::string params_s = rx_fatal(ctx, {R"RX((?s)\$\("#embedCode"\)\.html\(getEmbedCode\((.*?)\))RX"}, *webpage, "embed params");
        std::vector<std::string> embed_params;
        {
            std::string cur;
            std::stringstream ss(params_s);
            while (std::getline(ss, cur, ',')) {
                size_t a = cur.find_first_not_of(" \r\n\t'");
                size_t b = cur.find_last_not_of(" \r\n\t'");
                embed_params.push_back(a == std::string::npos ? "" : cur.substr(a, b - a + 1));
            }
        }
        if (embed_params.size() < 10) throw ExtractorError("Unable to extract embed params");
        std::string speaker_id = embed_params[1];
        std::string story_id = embed_params[2];
        auto duration = int_or_none(Value(embed_params[3]));
        std::string speaker_type = embed_params[4];
        bool is_great_life = embed_params[5] == "true";
        std::string story_filename = embed_params[8];
        std::string ms_prefix;
        {
            std::string lower = speaker_type;
            std::transform(lower.begin(), lower.end(), lower.begin(),
                           [](unsigned char c) { return std::tolower(c); });
            if (lower == "ms") ms_prefix = "mini_sites/";
        }
        std::string mp4_url, streamer, play_path, rtmp_ext;
        if (is_great_life) {
            mp4_url = "http://eu-mobile.webofstories.com/lives/" + speaker_id + "/" + story_filename + ".mp4";
            rtmp_ext = "flv";
            streamer = "rtmp://eu-cdn1.webofstories.com/cfx/st/";
            play_path = "stories/" + speaker_id + "/" + story_filename;
        } else {
            mp4_url = "http://eu-mobile.webofstories.com/" + ms_prefix + speaker_id + "/" + story_filename + ".mp4";
            rtmp_ext = "mp4";
            streamer = "rtmp://eu-users.webofstories.com/cfx/st/";
            play_path = "mp4:" + ms_prefix + speaker_id + "/" + story_filename + ".mp4";
        }
        Value formats = Value::array({
            Value::object({{"format_id", Value("mp4_sd")}, {"url", Value(mp4_url)}}),
            Value::object({
                {"format_id", Value("rtmp_sd")},
                {"page_url", Value(url)},
                {"url", Value(streamer)},
                {"ext", Value(rtmp_ext)},
                {"play_path", Value(play_path)},
            }),
        });
        return Value::object({
            {"id", Value(story_id)},
            {"title", Value(*title)},
            {"formats", formats},
            {"thumbnail", str_or_null(thumbnail)},
            {"description", str_or_null(description)},
            {"duration", ll_or_null(duration)},
        });
    }
};

class WebOfStoriesPlaylistIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "WebOfStoriesPlaylist"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?webofstories\.com/playAll/(?P<id>[^/]+))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string playlist_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, playlist_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        Value entries = Value::array({});
        for (auto& vid : ordered_set([&] {
                 std::vector<std::string> v;
                 for (auto& m : findall_regex(R"(\bid=["']td_(\d+))", *webpage))
                     if (m.size() > 1) v.push_back(m[1]);
                 return v;
             }())) {
            entries.as_array().push_back(
                url_result("http://www.webofstories.com/play/" + vid, "WebOfStories", vid));
        }
        auto title = rx_opt(ctx, {R"(<div id="speakerName">\s*<span>([^<]+)</span>)"}, *webpage, "speaker");
        if (title) {
            auto field = rx_opt(ctx, {R"(<span id="primaryField">([^<]+)</span>)"}, *webpage, "field");
            if (field) *title += " (" + *field + ")";
        }
        if (!title) title = rx_fatal(ctx, {R"(<title>Play\s+all\s+stories\s*-\s*([^<]+)\s*-\s*Web\s+of\s+Stories</title>)"}, *webpage, "title");
        return playlist_result(entries, playlist_id, title);
    }
};

// ---- wevidi.py: WeVidiIE ----

class WeVidiIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "WeVidi"; }
    std::string valid_url() const override {
        return R"(https?://(?:www\.)?wevidi\.net/watch/(?P<id>[\w-]{11}))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string video_id = match_id(url).value_or("");
        auto webpage = ctx.webpage(url, video_id);
        if (!webpage) throw ExtractorError("Unable to download webpage");
        auto props_v = search_json(
            R"(WVPlayer\()", *webpage, "player", video_id, "", R"({(?s:.+)})", true,
            std::nullopt,
            [](const std::string& x) {
                std::string y = x;
                size_t pos = 0;
                while ((pos = y.find("||", pos)) != std::string::npos) y.replace(pos, 2, "}");
                return js_to_json(y);
            });
        if (!props_v.is_object()) throw ExtractorError("Unable to extract player props");
        const Value& props = props_v;
        std::string src_path = jstr(props, "srcVID").value_or("") + "/" +
            jstr(props, "srcUID").value_or("") + "/" + jstr(props, "srcNAME").value_or("");
        static const std::map<long long, long long> kResMap = {
            {1, 144}, {2, 240}, {3, 360}, {4, 480}, {5, 720}, {6, 1080},
        };
        Value formats = Value::array({});
        const Value* resolutions = jget(props, "resolutions");
        if (resolutions && resolutions->is_array()) {
            for (const Value& r : resolutions->as_array()) {
                auto res = int_or_none(r);
                if (!res) continue;
                // Python: str(-(res // -2) - 1) == str((res - 1) // 2).
                std::string format_id = std::to_string((*res - 1) / 2);
                auto hi = kResMap.find(*res);
                formats.as_array().push_back(Value::object({
                    {"acodec", Value("mp4a.40.2")},
                    {"ext", Value("mp4")},
                    {"format_id", Value(format_id)},
                    {"height", hi == kResMap.end() ? Value() : Value(static_cast<double>(hi->second))},
                    {"url", Value("https://www.wevidi.net/videoplayback/" + src_path + "/" + format_id)},
                    {"vcodec", Value("avc1.42E01E")},
                }));
            }
        }
        return Value::object({
            {"id", Value(video_id)},
            {"title", str_or_null(clean_html(get_element_by_class("video_title", *webpage)))},
            {"description", str_or_null(clean_html(get_element_by_class("descr_long", *webpage)))},
            {"uploader", str_or_null(clean_html(get_element_by_class("username", *webpage)))},
            {"formats", formats},
            {"thumbnail", str_or_null(og_thumb(ctx, *webpage))},
            {"duration", num_or_null(fnum_opt(jget(props, "duration")))},
        });
    }
};

// ---- whowatch.py: WhoWatchIE ----

class WhoWatchIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "WhoWatch"; }
    std::string valid_url() const override {
        return R"(https?://whowatch\.tv/(?P<type>archives|viewer)/(?P<id>\d+))";
    }
    Value call_api(const std::string& video_id, ExtractContext& ctx,
                   const std::optional<std::string>& endpoint = std::nullopt,
                   const std::map<std::string, std::string>& query = {}) {
        std::string api_url = join_nonempty(
            {std::optional<std::string>("https://api.whowatch.tv/lives"),
             std::optional<std::string>(video_id), endpoint}, "/");
        auto data = ctx.json(api_url, video_id, true, std::nullopt, query);
        if (!data) throw ExtractorError("Unable to download API response");
        return *data;
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [named, groups] = match_valid_url(url);
        std::string video_type = named.count("type") ? named.at("type") : "";
        std::string video_id = named.count("id") ? named.at("id") : "";
        Value live_info = call_api(video_id, ctx);
        auto err_code = jstr(live_info, "error_code");
        if (err_code) {
            auto err_msg = clean_html(jstr(live_info, "error_message"));
            throw ExtractorError(join_nonempty({err_code, err_msg}, ": "));
        }
        const Value* live_v = jget(live_info, "live");
        Value live = live_v ? *live_v : Value::object({});
        std::string live_status_key = jstr(live, "live_status").value_or("");
        std::optional<std::string> live_status;
        if (live_status_key == "DELETED" || live_status_key == "FINISHED") live_status = "was_live";
        else if (live_status_key == "PUBLISHING") live_status = "is_live";
        std::string user_path = [&] {
            const Value* user = jget(live, "user");
            return user ? jstr(*user, "user_path").value_or("") : std::string("");
        }();
        Value stream_info;
        Value playback_data = Value::object({});
        if (video_type == "archives") {
            if (live_status_key == "DELETED")
                throw ExtractorError("This video is no longer available");
            stream_info = call_api(video_id, ctx, "play_archive");
            playback_data.set("duration", ll_or_null(jint_opt(jget(live, "running_time"))));
            playback_data.set("view_count", ll_or_null(jint_opt(jget(live_info, "archive_play_count"))));
        } else {
            // Deviation: no UserNotLive error type in C++; plain error.
            if (live_status != "is_live") throw ExtractorError("This video is not live");
            stream_info = call_api(video_id, ctx, "watch_info", {{"hls", "true"}});
            playback_data.set("concurrent_view_count", ll_or_null(jint_opt(jget(live, "view_count"))));
            playback_data.set("view_count", ll_or_null(jint_opt(jget(live, "total_view_count"))));
        }
        auto m3u8_url = jstr(stream_info, "hls_url");
        if (!m3u8_url || !url_or_none(*m3u8_url)) throw ExtractorError("Unable to extract m3u8 URL");
        M3u8Opts o;
        o.ext = "mp4";
        Value formats = Value::array({});
        for (auto& fmt : ctx.m3u8_formats(*m3u8_url, video_id, o)) {
            // Deviation: live_from_start param is ignored (no get_param).
            auto furl = jstr(fmt, "url");
            if (furl) {
                for (auto& [k, v] : parse_resolution(*furl, false, true))
                    fmt.set(k, Value(static_cast<double>(v)));
            }
            formats.as_array().push_back(fmt);
        }
        Value info = Value::object({
            {"id", Value(video_id)},
            {"comment_count", ll_or_null(jint_opt(jget(live_info, "comment_count")))},
            {"formats", formats},
            {"live_status", str_or_null(live_status)},
            {"uploader_url", Value("https://whowatch.tv/profile/" + user_path)},
        });
        for (auto& [k, v] : playback_data.as_object()) info.set(k, v);
        auto title = clean_html(jstr(live, "title"));
        if (title) info.set("title", Value(*title));
        const Value* category = jget(live, "category");
        if (category) {
            auto name = clean_html(jstr(*category, "name"));
            if (name) info.set("categories", arr_from({*name}));
        }
        auto description = clean_html(jstr(live, "telop"));
        if (description) info.set("description", Value(*description));
        const Value* nice_info = jget(live, "nice_info");
        if (nice_info) info.set("like_count", ll_or_null(jint_opt(jget(*nice_info, "total_count"))));
        auto thumbnail = jstr(live, "latest_thumbnail_url");
        if (thumbnail && url_or_none(*thumbnail)) info.set("thumbnail", Value(*thumbnail));
        const Value* started_at = jget(live, "started_at");
        if (started_at) {
            auto ts = int_or_none(*started_at, 1000);
            info.set("timestamp", ll_or_null(ts));
        }
        const Value* user = jget(live, "user");
        if (user) {
            auto uploader = clean_html(jstr(*user, "name"));
            if (uploader) info.set("uploader", Value(*uploader));
            auto uploader_id = jstr(*user, "account_name");
            if (uploader_id) info.set("uploader_id", Value(*uploader_id));
        }
        return info;
    }
};

// ---- wikimedia.py: WikimediaIE ----

class WikimediaIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "Wikimedia"; }
    std::string valid_url() const override {
        return R"(https?://commons\.wikimedia\.org/wiki/File:(?P<id>[^/#?]+))";
    }
    Value http_headers() const {
        return Value::object({{"User-Agent",
            Value("yt-dlp/2026.12.06 (https://github.com/yt-dlp/yt-dlp)")}});
    }
    Value parse_ext_and_codecs(const std::optional<std::string>& s) {
        Value out = Value::object({});
        if (!s) return out;
        auto m = findall_regex(R"RX(([^;]+)(?:;\s*codecs="([^"]+)")?)RX", *s);
        if (m.empty() || m[0].size() < 2) return out;
        auto ext = mimetype2ext(m[0][1]);
        if (ext) out.set("ext", Value(*ext));
        if (m[0].size() > 2 && !m[0][2].empty()) {
            auto codecs = parse_codecs(m[0][2]);
            if (codecs.vcodec) out.set("vcodec", Value(*codecs.vcodec));
            if (codecs.acodec) out.set("acodec", Value(*codecs.acodec));
            if (codecs.scodec) out.set("scodec", Value(*codecs.scodec));
            if (codecs.dynamic_range) out.set("dynamic_range", Value(*codecs.dynamic_range));
        }
        return out;
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        std::string display_id = match_id(url).value_or("");
        auto response = ctx.json(
            "https://commons.wikimedia.org/w/api.php", display_id, true, std::nullopt,
            {{"action", "query"},
             {"format", "json"},
             {"titles", "File:" + url_unquote(display_id)},
             {"prop", "videoinfo"},
             {"viprop", "timestamp|user|url|size|derivatives|timedtext|extmetadata"}},
            {{"User-Agent", "yt-dlp/2026.12.06 (https://github.com/yt-dlp/yt-dlp)"}});
        if (!response) throw ExtractorError("Unable to download API response");
        Value api_response;
        const Value* query = jget(*response, "query");
        const Value* pages = query ? jget(*query, "pages") : nullptr;
        if (pages && pages->is_object()) {
            for (auto& [k, v] : pages->as_object()) {
                if (v.is_object()) { api_response = v; break; }
            }
        }
        if (!api_response.is_object()) throw ExtractorError("Unable to extract video info");
        const Value* videoinfo = jget(api_response, "videoinfo");
        if (!videoinfo || !videoinfo->is_array() || videoinfo->as_array().empty())
            throw ExtractorError("Unable to extract video info");
        const Value& video_info = videoinfo->as_array()[0];
        Value formats = Value::array({});
        auto src_url = jstr(video_info, "url");
        if (src_url && url_or_none(*src_url)) {
            Value fmt = Value::object({
                {"url", Value(*src_url)},
                {"format_id", Value("source")},
                {"quality", Value(10.0)},
                {"width", ll_or_null(jint_opt(jget(video_info, "width")))},
                {"height", ll_or_null(jint_opt(jget(video_info, "height")))},
                {"filesize", ll_or_null(jint_opt(jget(video_info, "size")))},
                {"http_headers", http_headers()},
            });
            formats.as_array().push_back(fmt);
        }
        const Value* derivatives = jget(video_info, "derivatives");
        if (derivatives && derivatives->is_array()) {
            for (const Value& d : derivatives->as_array()) {
                if (!d.is_object()) continue;
                auto dsrc = jstr(d, "src");
                if (!dsrc || !url_or_none(*dsrc)) continue;
                Value fmt = Value::object({
                    {"url", Value(*dsrc)},
                    {"width", ll_or_null(jint_opt(jget(d, "width")))},
                    {"height", ll_or_null(jint_opt(jget(d, "height")))},
                    {"tbr", [&] { auto b = jint_opt(jget(d, "bandwidth")); return b ? Value(static_cast<double>(*b / 1000)) : Value(); }()},
                    {"http_headers", http_headers()},
                });
                Value codecs = parse_ext_and_codecs(jstr(d, "type"));
                for (auto& [k, v] : codecs.as_object())
                    fmt.set(k, v);
                formats.as_array().push_back(fmt);
            }
        }
        Value subtitles = Value::object({});
        const Value* timedtext = jget(video_info, "timedtext");
        if (timedtext && timedtext->is_array()) {
            for (const Value& s : timedtext->as_array()) {
                if (!s.is_object()) continue;
                auto ssrc = jstr(s, "src");
                if (!ssrc || !url_or_none(*ssrc)) continue;
                std::string lang = jstr(s, "srclang").value_or("unk");
                Value* arr = subtitles.find(lang);
                if (!arr) {
                    subtitles.set(lang, Value::array({}));
                    arr = subtitles.find(lang);
                }
                auto ext = mimetype2ext(jstr(s, "type"));
                arr->as_array().push_back(Value::object({
                    {"url", Value(*ssrc)},
                    {"ext", ext ? Value(*ext) : Value()},
                    {"http_headers", http_headers()},
                }));
            }
        }
        auto extmeta = [&](const std::string& key) -> std::optional<std::string> {
            const Value* em = jget(video_info, "extmetadata");
            if (!em) return std::nullopt;
            const Value* field = jget(*em, key);
            if (!field) return std::nullopt;
            return jstr(*field, "value");
        };
        Value info = Value::object({
            {"id", str_or_null(jstr_or_num(api_response, "pageid"))},
            {"display_id", Value(display_id)},
            {"formats", formats},
            {"subtitles", subtitles},
        });
        auto title = extmeta("ObjectName");
        if (title) info.set("title", Value(*title));
        auto ts_s = jstr(video_info, "timestamp");
        if (ts_s) {
            auto ts = parse_iso8601(*ts_s);
            info.set("timestamp", ll_or_null(ts));
        }
        auto desc = extmeta("ImageDescription");
        if (desc) {
            auto cleaned = clean_html(desc);
            if (cleaned) info.set("description", Value(*cleaned));
        }
        auto uploader = jstr(video_info, "user");
        if (uploader) info.set("uploader", Value(*uploader));
        auto duration = fnum_opt(jget(video_info, "duration"));
        if (duration) info.set("duration", Value(*duration));
        auto license = extmeta("UsageTerms");
        if (license) info.set("license", Value(*license));
        auto cats = extmeta("Categories");
        if (cats) {
            Value arr = Value::array({});
            std::stringstream ss(*cats);
            std::string part;
            while (std::getline(ss, part, '|')) {
                std::string t = trim(part);
                if (!t.empty()) arr.as_array().push_back(Value(t));
            }
            info.set("categories", arr);
        }
        return info;
    }
};

// ---- wimtv.py: WimTVIE ----

class WimTVIE : public InfoExtractor {
public:
    std::string ie_key() const override { return "WimTV"; }
    std::string valid_url() const override {
        // Flattened (?x:...) pattern.
        return R"(https?://platform\.wim\.tv/(?:(?:embed/)?\?|#/webtv/.+?/)(?P<type>vod|live|cast)[=/](?P<id>[\da-f]{8}-[\da-f]{4}-[\da-f]{4}-[\da-f]{4}-[\da-f]{12}))";
    }
    Value real_extract(const std::string& url, ExtractContext& ctx) override {
        auto [named, groups] = match_valid_url(url);
        std::string video_id = named.count("id") ? named.at("id") : "";
        std::string type = named.count("type") ? named.at("type") : "";
        bool is_live = type == "live" || type == "cast";
        std::string stream_type = is_live ? type + "/channel" : "vod";
        // Player data (fetched per extraction; upstream caches it in _player).
        auto wim_rest = ctx.webpage("https://platform.wim.tv/common/libs/player/wimtv/wim-rest.js",
                                    "Player data");
        if (!wim_rest) throw ExtractorError("Unable to download player data");
        std::string app_auth = rx_fatal(ctx, {R"RX(appAuth = "(.+?)")RX"}, *wim_rest, "app_auth");
        auto endpoint_js = ctx.webpage("https://platform.wim.tv/common/config/endpointconfig.js",
                                       "Player data");
        if (!endpoint_js) throw ExtractorError("Unable to download endpoint config");
        std::string thumb_server = rx_fatal(ctx, {R"RX(PRODUCTION_HOSTNAME_THUMB = "(.+?)")RX"},
                                            *endpoint_js, "thumb_server");
        std::string thumb_server_path = rx_opt(ctx, {R"RX(PRODUCTION_HOSTNAME_THUMB\s*\+\s*"(.+?)")RX"},
                                               *endpoint_js, "thumb_server_path").value_or("");
        auto token_bytes = urlencode_postdata({{"grant_type", {"client_credentials"}}});
        std::string token_body(token_bytes.begin(), token_bytes.end());
        auto token_json = download_json(ctx.fetch,
            "https://platform.wim.tv/wimtv-server/oauth/token", "Token generation",
            std::nullopt, true, token_body,
            {{"Authorization", "Basic " + app_auth}});
        if (!token_json) throw ExtractorError("access token not generated");
        auto token = jstr(*token_json, "access_token");
        if (!token) throw ExtractorError("access token not generated");
        auto play_json = download_json(ctx.fetch,
            "https://platform.wim.tv/wimtv-server/api/public/" + stream_type + "/" + video_id + "/play",
            video_id, std::nullopt, true, std::string("{}"),
            {{"Authorization", "Bearer " + *token},
             {"Content-Type", "application/json"}});
        if (!play_json) throw ExtractorError("Unable to download play data");
        Value formats = Value::array({});
        const Value* srcs = jget(*play_json, "srcs");
        if (srcs && srcs->is_array()) {
            for (const Value& src : srcs->as_array()) {
                if (!src.is_object()) continue;
                auto mime = jstr(src, "mimeType");
                auto streamer = jstr(src, "uniqueStreamer");
                if (!streamer) continue;
                if (mime == "application/x-mpegurl") {
                    M3u8Opts o;
                    o.ext = "mp4";
                    for (auto& f : ctx.m3u8_formats(*streamer, video_id, o))
                        formats.as_array().push_back(f);
                } else if (mime == "video/flash") {
                    auto ext = determine_ext(*streamer, std::string("flv"));
                    formats.as_array().push_back(Value::object({
                        {"format_id", Value("rtmp")},
                        {"url", Value(*streamer)},
                        {"ext", ext ? Value(*ext) : Value()},
                        {"rtmp_live", Value(is_live)},
                    }));
                }
            }
        }
        const Value* resource = jget(*play_json, "resource");
        Value res = resource ? *resource : Value::object({});
        std::optional<std::string> thumb;
        auto thumb_id = jstr(res, "thumbnailId");
        if (thumb_id) thumb = thumb_server + thumb_server_path + "/asset/thumbnail/" + *thumb_id + "/720";
        auto title = jstr(res, "title");
        if (!title) title = jstr(res, "name");
        std::optional<double> duration;
        const Value* dur_v = jget(res, "duration");
        if (dur_v) duration = parse_duration(*dur_v);
        return Value::object({
            {"id", Value(video_id)},
            {"title", str_or_null(title)},
            {"duration", num_or_null(duration)},
            {"formats", formats},
            {"thumbnail", str_or_null(thumb)},
            {"is_live", Value(is_live)},
        });
    }
};

void register_group15_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out) {
    out.push_back(std::make_shared<VidLiiIE>());
    out.push_back(std::make_shared<ViqeoIE>());
    out.push_back(std::make_shared<VisirIE>());
    out.push_back(std::make_shared<VidyardIE>());
    // ViewLiftEmbed before ViewLift: the page URL pattern also matches
    // embed URLs, like VevoPlaylist before Vevo.
    out.push_back(std::make_shared<ViewLiftEmbedIE>());
    out.push_back(std::make_shared<ViewLiftIE>());
    out.push_back(std::make_shared<ViideaIE>());
    out.push_back(std::make_shared<VoicyIE>());
    out.push_back(std::make_shared<VoicyChannelIE>());
    out.push_back(std::make_shared<VolejTVIE>());
    out.push_back(std::make_shared<VolejTVClubPlaylistIE>());
    out.push_back(std::make_shared<VolejTVCategoryPlaylistIE>());
    out.push_back(std::make_shared<VoxMediaVolumeIE>());
    out.push_back(std::make_shared<VoxMediaIE>());
    out.push_back(std::make_shared<VrSquareIE>());
    out.push_back(std::make_shared<VrSquareChannelIE>());
    out.push_back(std::make_shared<VrSquareSearchIE>());
    out.push_back(std::make_shared<VrSquareSectionIE>());
    out.push_back(std::make_shared<VTVGoIE>());
    out.push_back(std::make_shared<VTVIE>());
    // WashingtonPost before WashingtonPostArticle: the article pattern
    // also matches video URLs (Python overrides suitable() the same way).
    out.push_back(std::make_shared<WashingtonPostIE>());
    out.push_back(std::make_shared<WashingtonPostArticleIE>());
    out.push_back(std::make_shared<WatIE>());
    out.push_back(std::make_shared<WDRIE>());
    out.push_back(std::make_shared<WDRPageIE>());
    out.push_back(std::make_shared<WDRElefantIE>());
    out.push_back(std::make_shared<WebcasterIE>());
    out.push_back(std::make_shared<WebcasterFeedIE>());
    out.push_back(std::make_shared<WebOfStoriesIE>());
    out.push_back(std::make_shared<WebOfStoriesPlaylistIE>());
    out.push_back(std::make_shared<WeVidiIE>());
    out.push_back(std::make_shared<WhoWatchIE>());
    out.push_back(std::make_shared<WikimediaIE>());
    out.push_back(std::make_shared<WimTVIE>());
}

}  // namespace ytdlp
