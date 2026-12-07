#include "extractor_manifests.hpp"

#include <algorithm>
#include <cmath>
#include <cctype>
#include <set>

#include "extractor_common.hpp"
#include "iso639_map.hpp"
#include "pp_metadataparser.hpp"  // PyRegex
#include "utils_date.hpp"
#include "utils_html.hpp"
#include "utils_misc.hpp"
#include "utils_parse.hpp"
#include "utils_url.hpp"

namespace ytdlp {
namespace {

// ---- small local helpers ----

std::string trim_str(const std::string& s) {
    size_t b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return "";
    size_t e = s.find_last_not_of(" \t\r\n");
    return s.substr(b, e - b + 1);
}

std::optional<long long> ion_str(const std::optional<std::string>& s, double scale = 1) {
    if (!s) return std::nullopt;
    return int_or_none(Value(*s), scale);
}
std::optional<double> fon_str(const std::optional<std::string>& s, double scale = 1,
                              double invscale = 1) {
    if (!s) return std::nullopt;
    return float_or_none(Value(*s), scale, invscale);
}
std::optional<std::string> obj_str(const Value& v, const char* key) {
    const Value* f = v.find(key);
    return (f && f->is_string()) ? std::optional<std::string>(f->as_string()) : std::nullopt;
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
bool starts_with(const std::string& s, const std::string& p) {
    return s.rfind(p, 0) == 0;
}
bool starts_with_http(const std::string& s) {
    return starts_with(s, "http://") || starts_with(s, "https://");
}
// urllib.parse.urljoin (never nullopt in Python; here fall back to rel).
std::string join_url(const std::string& base, const std::string& rel) {
    auto r = urljoin(base, rel);
    return r ? *r : rel;
}
std::string base_url_of(const std::string& url) {
    try {
        return base_url(url);
    } catch (...) {
        return "";
    }
}
std::optional<std::string> det_ext(const std::string& url) {
    return determine_ext(url, std::nullopt);
}
std::string strip_qmarks(const std::string& s) {
    // Python str.strip('?'): strip leading/trailing '?' characters.
    size_t b = s.find_first_not_of('?');
    if (b == std::string::npos) return "";
    size_t e = s.find_last_not_of('?');
    return s.substr(b, e - b + 1);
}
// re.sub with a PyRegex pattern; returns the replaced string.
std::string re_sub(const std::string& pattern, const std::string& repl,
                   const std::string& text) {
    try {
        PyRegex rx(pattern);
        return rx.subn(repl, text).first;
    } catch (...) {
        return text;
    }
}
bool re_search(const std::string& pattern, const std::string& text,
               std::map<std::string, std::string>* groups = nullptr) {
    try {
        PyRegex rx(pattern);
        if (groups) return rx.search(text, *groups);
        std::smatch m;
        return rx.search_match(text, m);
    } catch (...) {
        return false;
    }
}
// _xpath_ns: prefix each non-empty, non-'.' segment with {ns}.
std::string xpath_ns(const std::string& path, const std::optional<std::string>& ns) {
    if (!ns || ns->empty()) return path;
    std::string out;
    size_t start = 0;
    bool first = true;
    while (true) {
        size_t slash = path.find('/', start);
        std::string seg = path.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
        if (!first) out += '/';
        first = false;
        if (seg.empty() || seg == ".") out += seg;
        else out += "{" + *ns + "}" + seg;
        if (slash == std::string::npos) break;
        start = slash + 1;
    }
    return out;
}
// Python: _parse_smil_namespace / MPD namespace: ^\{([^}]+)?\}TAG$ (case-insensitive).
std::optional<std::string> root_namespace(const XmlNode& doc, const std::string& tag) {
    if (doc.local.size() != tag.size()) return std::nullopt;
    for (size_t i = 0; i < tag.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(doc.local[i])) !=
            std::tolower(static_cast<unsigned char>(tag[i])))
            return std::nullopt;
    if (doc.ns.empty()) return std::nullopt;
    return doc.ns;
}

// Apply the parse_codecs result to a format dict (Python: **codecs).
// Python's parse_codecs fills the missing side with 'none' and always
// includes dynamic_range (null when no HDR codec); the C++
// ParseCodecsResult leaves them empty, so fill them here.
void apply_codecs(Value& f, const ParseCodecsResult& c) {
    if (!c.present) return;
    f.set("vcodec", Value(c.vcodec.value_or("none")));
    f.set("acodec", Value(c.acodec.value_or("none")));
    if (c.scodec) f.set("scodec", Value(*c.scodec));
    f.set("dynamic_range", c.dynamic_range ? Value(*c.dynamic_range) : Value());
}

ManifestOpts sub_opts(const ManifestOpts& o) {
    ManifestOpts s = o;
    s.fatal = false;
    return s;
}

}  // namespace

// ---- shared download ----

std::optional<std::pair<XmlNode, std::string>> download_xml_doc(
    const WebpageFetcher& fetch, const std::string& url,
    const std::optional<std::string>& video_id, bool fatal, bool fix_ampersands) {
    // Fetch once (request_webpage carries the final URL after redirects,
    // like Python's urlh.url); parse the body as XML.
    auto handle = request_webpage(fetch, url, video_id, std::nullopt, fatal);
    if (!handle) return std::nullopt;
    std::string text = handle->content;
    if (fix_ampersands) text = trim_str(fix_xml_ampersands(text));
    auto doc = parse_xml(text);
    if (!doc) {
        if (fatal) throw ExtractorError("Failed to parse XML", false, "", video_id);
        return std::nullopt;
    }
    return std::make_pair(std::move(*doc), handle->final_url);
}

// ---- F4M ----

std::vector<Value> parse_f4m_formats(const XmlNode& manifest,
                                     const std::string& manifest_url,
                                     const std::optional<std::string>& video_id,
                                     const ManifestDeps& deps,
                                     const ManifestOpts& opts) {
    bool fatal = opts.fatal && !deps.ignore_no_formats_error;
    // Akamai playerVerificationChallenge: unsupported, bail out.
    const XmlNode* pv = manifest.find_child("{http://ns.adobe.com/f4m/1.0}pv-2.0");
    if (pv && pv->text.find(';') != std::string::npos) {
        std::string challenge = pv->text.substr(0, pv->text.find(';'));
        if (!trim_str(challenge).empty()) return {};
    }

    std::vector<Value> formats;
    std::string manifest_version = "1.0";
    auto media_nodes = manifest.find_children("{http://ns.adobe.com/f4m/1.0}media");
    if (media_nodes.empty()) {
        manifest_version = "2.0";
        media_nodes = manifest.find_children("{http://ns.adobe.com/f4m/2.0}media");
    }
    // remove_encrypted_media (downloader/f4m.py).
    std::vector<const XmlNode*> kept;
    for (const XmlNode* n : media_nodes) {
        if (n->attrib.count("drmAdditionalHeaderId") ||
            n->attrib.count("drmAdditionalHeaderSetId"))
            continue;
        kept.push_back(n);
    }
    media_nodes = kept;
    if (media_nodes.empty()) return formats;

    // get_base_url (downloader/f4m.py): xpath_text baseURL, stripped.
    std::optional<std::string> manifest_base_url =
        manifest.xpath_text({"{http://ns.adobe.com/f4m/1.0}baseURL",
                             "{http://ns.adobe.com/f4m/2.0}baseURL"});
    if (manifest_base_url) manifest_base_url = trim_str(*manifest_base_url);

    const XmlNode* bootstrap_info = manifest.find_child_any(
        {"{http://ns.adobe.com/f4m/1.0}bootstrapInfo",
         "{http://ns.adobe.com/f4m/2.0}bootstrapInfo"});

    std::optional<std::string> vcodec;
    auto mime_type = manifest.xpath_text({"{http://ns.adobe.com/f4m/1.0}mimeType",
                                          "{http://ns.adobe.com/f4m/2.0}mimeType"});
    if (mime_type && starts_with(*mime_type, "audio/")) vcodec = "none";

    for (size_t i = 0; i < media_nodes.size(); ++i) {
        const XmlNode& media_el = *media_nodes[i];
        auto tbr = ion_str(media_el.attr("bitrate"));
        auto width = ion_str(media_el.attr("width"));
        auto height = ion_str(media_el.attr("height"));
        std::string format_id = join_nonempty(
            {opts.f4m_id, tbr ? std::optional<std::string>(std::to_string(*tbr))
                              : std::optional<std::string>(std::to_string(i))},
            "-");
        std::string cur_manifest_url = manifest_url;
        if (!bootstrap_info) {
            std::optional<std::string> media_url;
            if (manifest_version == "2.0") media_url = media_el.attr("href");
            if (!media_url) media_url = media_el.attr("url");
            if (!media_url || media_url->empty()) continue;
            cur_manifest_url =
                starts_with_http(*media_url)
                    ? *media_url
                    : ((manifest_base_url && !manifest_base_url->empty()
                            ? *manifest_base_url
                            : [&] {
                                  size_t slash = manifest_url.rfind('/');
                                  return slash == std::string::npos
                                             ? manifest_url
                                             : manifest_url.substr(0, slash);
                              }()) +
                       "/" + *media_url);
            auto ext = det_ext(cur_manifest_url);
            if (ext && *ext == "f4m") {
                ManifestOpts sub = sub_opts(opts);
                auto f4m_formats = extract_f4m_formats(deps.fetch, cur_manifest_url,
                                                       video_id, deps, sub);
                if (f4m_formats.size() == 1) {
                    Value& f = f4m_formats[0];
                    // Python: f.update({'tbr': f.get('tbr') or tbr, ...})
                    // (falsy values fall back to the parent's).
                    auto or_parent = [](Value& f, const char* key,
                                        const std::optional<long long>& parent) {
                        const Value* v = f.find(key);
                        if (v && v->is_number() && v->as_number() != 0) return;
                        f.set(key, parent ? Value(static_cast<double>(*parent)) : Value());
                    };
                    or_parent(f, "tbr", tbr);
                    or_parent(f, "width", width);
                    or_parent(f, "height", height);
                    if (tbr) f.set("format_id", Value(format_id));
                    f.set("vcodec", str_or_null(vcodec));
                }
                formats.insert(formats.end(), f4m_formats.begin(), f4m_formats.end());
                continue;
            }
            if (ext && *ext == "m3u8") {
                M3u8Opts mo;
                mo.ext = "mp4";
                mo.preference = opts.preference;
                mo.quality = opts.quality;
                mo.m3u8_id = opts.m3u8_id;
                mo.fatal = fatal;
                auto sub = extract_m3u8_formats(deps.fetch, cur_manifest_url, video_id,
                                                mo, std::nullopt, std::nullopt, {}, {},
                                                deps.warn);
                formats.insert(formats.end(), sub.begin(), sub.end());
                continue;
            }
        }
        Value f = Value::object({
            {"format_id", Value(format_id)},
            {"url", Value(cur_manifest_url)},
            {"manifest_url", Value(cur_manifest_url)},
            {"ext", bootstrap_info ? Value("flv") : Value()},
            {"protocol", Value("f4m")},
            {"tbr", ll_or_null(tbr)},
            {"width", ll_or_null(width)},
            {"height", ll_or_null(height)},
            {"vcodec", str_or_null(vcodec)},
            {"preference", num_or_null(opts.preference)},
            {"quality", num_or_null(opts.quality)},
        });
        formats.push_back(std::move(f));
    }
    return formats;
}

std::vector<Value> extract_f4m_formats(const WebpageFetcher& fetch,
                                       const std::string& manifest_url,
                                       const std::optional<std::string>& video_id,
                                       const ManifestDeps& deps,
                                       const ManifestOpts& opts) {
    bool fatal = opts.fatal && !deps.ignore_no_formats_error;
    auto res = download_xml_doc(fetch, manifest_url, video_id, fatal, true);
    if (!res) return {};
    return parse_f4m_formats(res->first, res->second, video_id, deps, opts);
}

// ---- SMIL ----

namespace {

// Python: _merge_subtitles(subs, target=subtitles) — append each
// language's items into the target dict.
void merge_subs_into(Value& target, const Value& src) {
    if (!src.is_object()) return;
    if (!target.is_object()) target = Value::object({});
    for (const auto& [lang, items] : src.as_object()) {
        if (!items.is_array()) continue;
        Value* cur = target.find(lang);
        if (!cur) {
            target.set(lang, items);
        } else if (cur->is_array()) {
            for (const auto& it : items.as_array()) cur->as_array().push_back(it);
        }
    }
}

std::string smil_video_id(const std::string& smil_url) {
    std::string base = url_basename(smil_url);
    size_t dot = base.rfind('.');
    if (dot != std::string::npos) base = base.substr(0, dot);
    return base;
}

}  // namespace

Value parse_smil_subtitles(const XmlNode& smil,
                           const std::optional<std::string>& ns,
                           const std::string& subtitles_lang) {
    Value subtitles = Value::object({});
    std::set<std::string> urls;
    for (const XmlNode* ts : smil.findall_path(xpath_ns(".//textstream", ns))) {
        auto src = ts->attr("src");
        if (!src || src->empty() || urls.count(*src)) continue;
        urls.insert(*src);
        std::optional<std::string> ext = ts->attr("ext");
        if (!ext) ext = mimetype2ext(ts->attr("type"));
        if (!ext) ext = determine_ext(*src);
        std::string lang = ts->attr("systemLanguage").value_or(
            ts->attr("systemLanguageName").value_or(
                ts->attr("lang").value_or(subtitles_lang)));
        Value entry = Value::object({
            {"url", Value(*src)},
            {"ext", str_or_null(ext)},
        });
        Value* cur = subtitles.find(lang);
        if (!cur) subtitles.set(lang, Value::array({entry}));
        else cur->as_array().push_back(entry);
    }
    return subtitles;
}

std::pair<std::vector<Value>, Value> parse_smil_formats_and_subtitles(
    const XmlNode& smil, const std::string& smil_url,
    const std::optional<std::string>& video_id, const ManifestDeps& deps,
    const ManifestOpts& opts) {
    auto ns = root_namespace(smil, "smil");
    std::string base = smil_url;
    for (const XmlNode* meta : smil.findall_path(xpath_ns("./head/meta", ns))) {
        auto b = meta->attr("base");
        if (!b) b = meta->attr("httpBase");
        if (b && !b->empty()) { base = *b; break; }
    }

    std::vector<Value> formats;
    Value subtitles = Value::object({});
    long long rtmp_count = 0, http_count = 0, m3u8_count = 0, imgs_count = 0;
    std::set<std::string> srcs;

    std::vector<const XmlNode*> media;
    for (const char* p : {".//video", ".//audio", ".//media"}) {
        auto found = smil.findall_path(xpath_ns(p, ns));
        media.insert(media.end(), found.begin(), found.end());
    }
    for (const XmlNode* medium : media) {
        auto src = medium->attr("src");
        if (!src || src->empty() || srcs.count(*src)) continue;
        srcs.insert(*src);

        // Python: medium.get('system-bitrate') or medium.get('systemBitrate')
        // (empty values fall through, like `or`).
        auto attr_or = [](const XmlNode& n, const char* a, const char* b) {
            auto v = n.attr(a);
            if (v && !v->empty()) return v;
            auto w = n.attr(b);
            if (w && !w->empty()) return w;
            return std::optional<std::string>();
        };
        std::optional<double> bitrate;
        if (auto bs = attr_or(*medium, "system-bitrate", "systemBitrate"))
            bitrate = fon_str(bs, 1000);
        auto filesize = ion_str(attr_or(*medium, "size", "fileSize"));
        auto width = ion_str(medium->attr("width"));
        auto height = ion_str(medium->attr("height"));
        auto proto = medium->attr("proto");
        auto ext = medium->attr("ext");
        std::optional<std::string> src_ext = det_ext(*src);
        if (!src_ext) src_ext = ext;
        auto streamer = medium->attr("streamer").value_or(base);

        if ((proto && *proto == "rtmp") || starts_with(streamer, "rtmp")) {
            ++rtmp_count;
            long long fid_n = bitrate ? static_cast<long long>(*bitrate) : rtmp_count;
            formats.push_back(Value::object({
                {"url", Value(streamer)},
                {"play_path", Value(*src)},
                {"ext", Value("flv")},
                {"format_id", Value("rtmp-" + std::to_string(fid_n))},
                {"tbr", num_or_null(bitrate)},
                {"filesize", ll_or_null(filesize)},
                {"width", ll_or_null(width)},
                {"height", ll_or_null(height)},
            }));
            continue;
        }

        std::string src_url = starts_with(*src, "http") ? *src : join_url(base + "/", *src);
        src_url = trim_str(src_url);

        if ((proto && *proto == "m3u8") || (src_ext && *src_ext == "m3u8")) {
            M3u8Opts mo;
            mo.ext = ext.value_or("mp4");
            mo.m3u8_id = "hls";
            mo.fatal = false;
            auto [m3u8_formats, m3u8_subs] =
                extract_m3u8_formats_and_subtitles(deps.fetch, src_url, video_id, mo,
                                                   std::nullopt, std::nullopt, {}, {},
                                                   deps.warn);
            merge_subs_into(subtitles, m3u8_subs);
            if (m3u8_formats.size() == 1) {
                ++m3u8_count;
                long long fid_n = bitrate ? static_cast<long long>(*bitrate) : m3u8_count;
                m3u8_formats[0].set("format_id", Value("hls-" + std::to_string(fid_n)));
                m3u8_formats[0].set("tbr", num_or_null(bitrate));
                m3u8_formats[0].set("width", ll_or_null(width));
                m3u8_formats[0].set("height", ll_or_null(height));
            }
            formats.insert(formats.end(), m3u8_formats.begin(), m3u8_formats.end());
        } else if (src_ext && *src_ext == "f4m") {
            std::string f4m_url = src_url;
            std::map<std::string, std::string> params = opts.f4m_params;
            if (params.empty()) params = {{"hdcore", "3.2.0"}, {"plugin", "flowplayer-3.2.0.1"}};
            QueryParams qp;
            for (const auto& [k, v] : params) qp.set(k, {v});
            f4m_url += (f4m_url.find('?') != std::string::npos ? "&" : "?") + urlencode_query(qp);
            ManifestOpts sub = sub_opts(opts);
            sub.f4m_id = "hds";
            auto f4m_formats = extract_f4m_formats(deps.fetch, f4m_url, video_id, deps, sub);
            formats.insert(formats.end(), f4m_formats.begin(), f4m_formats.end());
        } else if (src_ext && *src_ext == "mpd") {
            ManifestOpts sub = sub_opts(opts);
            sub.mpd_id = "dash";
            auto [mpd_formats, mpd_subs] =
                extract_mpd_formats_and_subtitles(deps.fetch, src_url, video_id, deps, sub);
            formats.insert(formats.end(), mpd_formats.begin(), mpd_formats.end());
            merge_subs_into(subtitles, mpd_subs);
        } else if (re_search(R"(\.ism/[Mm]anifest)", src_url)) {
            ManifestOpts sub = sub_opts(opts);
            sub.ism_id = "mss";
            auto [ism_formats, ism_subs] =
                extract_ism_formats_and_subtitles(deps.fetch, src_url, video_id, deps, sub);
            formats.insert(formats.end(), ism_formats.begin(), ism_formats.end());
            merge_subs_into(subtitles, ism_subs);
        } else if (starts_with(src_url, "http") && is_valid_url(deps.fetch, *src, video_id)) {
            ++http_count;
            long long fid_n = (bitrate && *bitrate != 0)
                                  ? static_cast<long long>(*bitrate)
                                  : http_count;
            formats.push_back(Value::object({
                {"url", Value(src_url)},
                {"ext", Value(ext.value_or(src_ext.value_or("flv")))},
                {"format_id", Value("http-" + std::to_string(fid_n))},
                {"tbr", num_or_null(bitrate)},
                {"filesize", ll_or_null(filesize)},
                {"width", ll_or_null(width)},
                {"height", ll_or_null(height)},
            }));
        }
    }

    for (const XmlNode* medium : smil.findall_path(xpath_ns(".//imagestream", ns))) {
        auto src = medium->attr("src");
        if (!src || src->empty() || srcs.count(*src)) continue;
        srcs.insert(*src);
        ++imgs_count;
        formats.push_back(Value::object({
            {"format_id", Value("imagestream-" + std::to_string(imgs_count))},
            {"url", Value(*src)},
            {"ext", str_or_null(mimetype2ext(medium->attr("type")))},
            {"acodec", Value("none")},
            {"vcodec", Value("none")},
            {"width", ll_or_null(ion_str(medium->attr("width")))},
            {"height", ll_or_null(ion_str(medium->attr("height")))},
            {"format_note", Value("SMIL storyboards")},
        }));
    }

    merge_subs_into(subtitles, parse_smil_subtitles(smil, ns));
    return {formats, subtitles};
}

Value parse_smil(const XmlNode& smil, const std::string& smil_url,
                 const std::optional<std::string>& video_id,
                 const ManifestDeps& deps, const ManifestOpts& opts) {
    auto ns = root_namespace(smil, "smil");
    auto [formats, subtitles] =
        parse_smil_formats_and_subtitles(smil, smil_url, video_id, deps, opts);
    std::string vid = smil_video_id(smil_url);
    std::optional<std::string> title, description, upload_date;
    for (const XmlNode* meta : smil.findall_path(xpath_ns("./head/meta", ns))) {
        auto name = meta->attr("name");
        auto content = meta->attr("content");
        if (!name || !content || name->empty() || content->empty()) continue;
        if (!title && *name == "title") title = content;
        else if (!description && (*name == "description" || *name == "abstract")) description = content;
        else if (!upload_date && *name == "date") upload_date = unified_strdate(*content);
    }
    Value thumbnails = Value::array({});
    for (const XmlNode* image : smil.findall_path(xpath_ns(".//image", ns))) {
        auto src = image->attr("src");
        if (!src || src->empty()) continue;
        thumbnails.as_array().push_back(Value::object({
            {"id", str_or_null(image->attr("type"))},
            {"url", Value(*src)},
            {"width", ll_or_null(ion_str(image->attr("width")))},
            {"height", ll_or_null(ion_str(image->attr("height")))},
        }));
    }
    return Value::object({
        {"id", Value(vid)},
        {"title", Value(title.value_or(vid))},
        {"description", str_or_null(description)},
        {"upload_date", str_or_null(upload_date)},
        {"thumbnails", thumbnails},
        {"formats", Value(formats)},
        {"subtitles", subtitles},
    });
}

std::pair<std::vector<Value>, Value> extract_smil_formats_and_subtitles(
    const WebpageFetcher& fetch, const std::string& smil_url,
    const std::optional<std::string>& video_id, const ManifestDeps& deps,
    const ManifestOpts& opts) {
    bool fatal = opts.fatal && !deps.ignore_no_formats_error;
    auto res = download_xml_doc(fetch, smil_url, video_id, fatal, false);
    if (!res) return {{}, Value::object({})};
    return parse_smil_formats_and_subtitles(res->first, res->second, video_id, deps, opts);
}

std::vector<Value> extract_smil_formats(const WebpageFetcher& fetch,
                                        const std::string& smil_url,
                                        const std::optional<std::string>& video_id,
                                        const ManifestDeps& deps,
                                        const ManifestOpts& opts) {
    auto [fmts, subs] = extract_smil_formats_and_subtitles(fetch, smil_url, video_id, deps, opts);
    if (!subs.is_null() && subs.is_object() && !subs.as_object().empty() && deps.warn)
        deps.warn("Ignoring subtitle tracks found in the SMIL manifest");
    return fmts;
}

Value extract_smil_info(const WebpageFetcher& fetch, const std::string& smil_url,
                        const std::optional<std::string>& video_id,
                        const ManifestDeps& deps, const ManifestOpts& opts) {
    bool fatal = opts.fatal && !deps.ignore_no_formats_error;
    auto res = download_xml_doc(fetch, smil_url, video_id, fatal, false);
    if (!res) return Value::object({});
    return parse_smil(res->first, res->second, video_id, deps, opts);
}

// ---- MPD / DASH ----

namespace {

struct SegS {
    long long t = 0;
    long long d = 0;
    long long r = 0;
};

struct MsInfo {
    std::optional<long long> total_number;
    std::optional<std::vector<SegS>> s;
    long long start_number = 1;
    long long timescale = 1;
    std::optional<double> segment_duration;
    std::optional<std::string> initialization_url;
    std::vector<std::string> segment_urls;
    bool has_segment_urls = false;
    std::optional<std::string> media;
    std::optional<std::string> initialization;
    std::vector<Value> fragments;
    bool has_fragments = false;
};

// $...$ template -> %(...)d form, then apply with integer values.
// Supports %d with optional zero-pad/width (e.g. %(Number)05d); a '%%'
// left by the escaping step becomes a literal '%'.
std::string prepare_template(const std::string& tmpl,
                             const std::optional<std::string>& rep_id,
                             const std::vector<std::string>& identifiers) {
    std::string t = tmpl;
    if (rep_id) {
        size_t p = 0;
        while ((p = t.find("$RepresentationID$", p)) != std::string::npos) {
            t.replace(p, 17, *rep_id);
            p += rep_id->size();
        }
    }
    std::string out;
    bool in_template = false;
    for (char c : t) {
        out += c;
        if (c == '$') in_template = !in_template;
        else if (c == '%' && !in_template) out += c;
    }
    std::string alt;
    for (size_t i = 0; i < identifiers.size(); ++i) {
        if (i) alt += '|';
        alt += identifiers[i];
    }
    out = re_sub("\\$(" + alt + ")\\$", "%(\\1)d", out);
    out = re_sub("\\$(" + alt + ")%([^$]+)\\$", "%(\\1)\\2", out);
    size_t p = 0;
    while ((p = out.find("$$", p)) != std::string::npos) out.replace(p, 2, "$");
    return out;
}

std::string apply_template(const std::string& tmpl,
                           const std::map<std::string, long long>& vals) {
    std::string out;
    for (size_t i = 0; i < tmpl.size();) {
        if (tmpl[i] == '%' && i + 1 < tmpl.size() && tmpl[i + 1] == '%') {
            out += '%';
            i += 2;
            continue;
        }
        if (tmpl[i] == '%' && i + 1 < tmpl.size() && tmpl[i + 1] == '(') {
            size_t close = tmpl.find(')', i + 2);
            if (close == std::string::npos) { out += tmpl[i++]; continue; }
            std::string name = tmpl.substr(i + 2, close - (i + 2));
            size_t j = close + 1;
            std::string spec;
            while (j < tmpl.size() && std::string("diouxX").find(tmpl[j]) == std::string::npos)
                spec += tmpl[j++];
            if (j >= tmpl.size()) { out += tmpl.substr(i, close + 1 - i); i = close + 1; continue; }
            long long v = 0;
            auto it = vals.find(name);
            if (it != vals.end()) v = it->second;
            std::string num = std::to_string(v);
            // Width / zero-pad from the spec (e.g. "05", "8").
            bool zero_pad = !spec.empty() && spec[0] == '0';
            std::string digits;
            for (char c : spec)
                if (std::isdigit(static_cast<unsigned char>(c))) digits += c;
            long long width = digits.empty() ? 0 : std::stoll(digits);
            if (width > 0 && static_cast<long long>(num.size()) < width) {
                bool neg = !num.empty() && num[0] == '-';
                std::string body = neg ? num.substr(1) : num;
                std::string pad(static_cast<size_t>(width) - num.size(),
                                zero_pad ? '0' : ' ');
                num = neg ? "-" + pad + body : pad + body;
            }
            out += num;
            i = j + 1;
            continue;
        }
        out += tmpl[i++];
    }
    return out;
}

MsInfo extract_multisegment_info(const XmlNode& element, const MsInfo& parent,
                                 const std::function<std::string(const std::string&)>& add_ns) {
    MsInfo ms = parent;
    auto extract_common = [&](const XmlNode& source) {
        const XmlNode* timeline = source.find_child(add_ns("SegmentTimeline"));
        if (timeline) {
            auto s_els = timeline->find_children(add_ns("S"));
            if (!s_els.empty()) {
                ms.total_number = 0;
                ms.s = std::vector<SegS>();
                for (const XmlNode* s : s_els) {
                    auto d = s->attr("d");
                    if (!d) continue;  // Python raises KeyError; skip instead
                    long long r = 0;
                    if (auto rv = s->attr("r")) r = std::stoll(*rv);
                    *ms.total_number += 1 + r;
                    SegS seg;
                    seg.t = s->attr("t") ? std::stoll(*s->attr("t")) : 0;
                    seg.d = std::stoll(*d);
                    seg.r = r;
                    ms.s->push_back(seg);
                }
            }
        }
        if (auto v = source.attr("startNumber")) ms.start_number = std::stoll(*v);
        if (auto v = source.attr("timescale")) ms.timescale = std::stoll(*v);
        if (auto v = source.attr("duration")) ms.segment_duration = std::stod(*v);
    };
    auto extract_init = [&](const XmlNode& source) {
        const XmlNode* init = source.find_child(add_ns("Initialization"));
        if (init) {
            if (auto u = init->attr("sourceURL")) ms.initialization_url = *u;
        }
    };
    const XmlNode* seg_list = element.find_child(add_ns("SegmentList"));
    if (seg_list) {
        extract_common(*seg_list);
        extract_init(*seg_list);
        auto urls = seg_list->find_children(add_ns("SegmentURL"));
        if (!urls.empty()) {
            ms.segment_urls.clear();
            ms.has_segment_urls = true;
            for (const XmlNode* u : urls)
                if (auto m = u->attr("media")) ms.segment_urls.push_back(*m);
        }
    } else {
        const XmlNode* tmpl = element.find_child(add_ns("SegmentTemplate"));
        if (tmpl) {
            extract_common(*tmpl);
            if (auto m = tmpl->attr("media")) ms.media = *m;
            if (auto in = tmpl->attr("initialization")) ms.initialization = *in;
            else extract_init(*tmpl);
        }
    }
    return ms;
}

}  // namespace

std::vector<MpdPeriod> parse_mpd_periods(const XmlNode& mpd_doc,
                                         const std::optional<std::string>& mpd_id,
                                         const std::string& mpd_base_url_in,
                                         const std::optional<std::string>& mpd_url,
                                         const ManifestDeps& deps,
                                         const ManifestOpts& opts) {
    (void)opts;
    std::vector<MpdPeriod> out;
    if (!deps.dynamic_mpd && mpd_doc.attr("type").value_or("") == "dynamic")
        return out;
    auto ns = root_namespace(mpd_doc, "MPD");
    auto add_ns = [&](const std::string& p) { return xpath_ns(p, ns); };
    auto is_drm = [&](const XmlNode& el) {
        return el.find_child(add_ns("ContentProtection")) != nullptr;
    };

    std::optional<double> mpd_duration;
    if (auto d = mpd_doc.attr("mediaPresentationDuration")) mpd_duration = parse_duration(*d);
    std::string mpd_base_url = mpd_base_url_in;  // Python mutates this local
    std::map<std::string, long long> stream_numbers;

    auto periods = mpd_doc.find_children(add_ns("Period"));
    for (size_t period_idx = 0; period_idx < periods.size(); ++period_idx) {
        const XmlNode& period = *periods[period_idx];
        MpdPeriod entry;
        entry.id = period.attr("id").value_or("period-" + std::to_string(period_idx));
        std::optional<double> period_duration;
        if (auto d = period.attr("duration")) period_duration = parse_duration(*d);
        if (!period_duration) period_duration = mpd_duration;
        MsInfo period_ms = extract_multisegment_info(period, MsInfo{}, add_ns);

        for (const XmlNode* adaptation_set : period.find_children(add_ns("AdaptationSet"))) {
            MsInfo adapt_ms = extract_multisegment_info(*adaptation_set, period_ms, add_ns);
            for (const XmlNode* representation : adaptation_set->find_children(add_ns("Representation"))) {
                std::map<std::string, std::string> rattrib = adaptation_set->attrib;
                for (const auto& [k, v] : representation->attrib) rattrib[k] = v;
                auto geta = [&](const std::string& k) -> std::optional<std::string> {
                    auto it = rattrib.find(k);
                    return it == rattrib.end() ? std::nullopt : std::optional<std::string>(it->second);
                };
                auto mime_it = rattrib.find("mimeType");
                if (mime_it == rattrib.end()) continue;  // Python raises KeyError
                std::string mime_type = mime_it->second;
                std::string content_type = geta("contentType").value_or([&] {
                    size_t slash = mime_type.find('/');
                    return slash == std::string::npos ? mime_type : mime_type.substr(0, slash);
                }());
                std::string codec_str = geta("codecs").value_or("");
                auto supplemental = geta("{urn:scte:dash:scte214-extensions}supplementalCodecs");
                ParseCodecsResult codecs;
                bool rawcc = false;
                if (mime_type == "application/x-rawcc") {
                    rawcc = true;
                } else {
                    codecs = parse_codecs(codec_str);
                }
                if (content_type != "video" && content_type != "audio" && content_type != "text") {
                    if (mime_type == "image/avif" || mime_type == "image/jpeg") {
                        content_type = mime_type;
                    } else if (codecs.vcodec && *codecs.vcodec != "none") {
                        content_type = "video";
                    } else if (codecs.acodec && *codecs.acodec != "none") {
                        content_type = "audio";
                    } else if (codecs.scodec && *codecs.scodec != "none") {
                        content_type = "text";
                    } else {
                        auto ext = mimetype2ext(mime_type);
                        if (ext && (*ext == "tt" || *ext == "dfxp" || *ext == "ttml" ||
                                    *ext == "xml" || *ext == "json")) {
                            content_type = "text";
                        } else {
                            if (deps.warn)
                                deps.warn("Unknown MIME type " + mime_type + " in DASH manifest");
                            continue;
                        }
                    }
                }

                std::string base_url;
                for (const XmlNode* el : {representation, adaptation_set, &period, &mpd_doc}) {
                    const XmlNode* b = el->find_child(add_ns("BaseURL"));
                    if (b && !b->text.empty()) {
                        base_url = b->text + base_url;
                        if (starts_with_http(base_url)) break;
                    }
                }
                if (!mpd_base_url.empty() && !base_url.empty() && base_url[0] == '/') {
                    base_url = join_url(mpd_base_url, base_url);
                } else if (!mpd_base_url.empty() && !starts_with_http(base_url)) {
                    if (mpd_base_url.empty() || mpd_base_url.back() != '/') mpd_base_url += '/';
                    base_url = mpd_base_url + base_url;
                }
                std::optional<std::string> representation_id = geta("id");
                std::optional<std::string> lang = geta("lang");
                const XmlNode* url_el = representation->find_child(add_ns("BaseURL"));
                std::optional<long long> filesize;
                if (url_el) {
                    auto cl = url_el->attr("{http://youtube.com/yt/2012/10/10}contentLength");
                    if (cl) filesize = ion_str(cl);
                }
                auto bandwidth = ion_str(geta("bandwidth"));
                std::string format_id = representation_id.value_or(content_type);
                if (mpd_id) format_id = *mpd_id + "-" + format_id;

                Value f;
                if (content_type == "video" || content_type == "audio") {
                    auto mt_ext = mimetype2ext(mime_type);
                    std::optional<std::string> lang_out;
                    if (lang && *lang != "mul" && *lang != "und" && *lang != "zxx" &&
                        *lang != "mis")
                        lang_out = *lang;
                    f = Value::object({
                        {"format_id", Value(format_id)},
                        {"manifest_url", str_or_null(mpd_url)},
                        {"ext", str_or_null(mt_ext)},
                        {"width", ll_or_null(ion_str(geta("width")))},
                        {"height", ll_or_null(ion_str(geta("height")))},
                        {"tbr", bandwidth ? Value(static_cast<double>(*bandwidth) / 1000.0) : Value()},
                        {"asr", ll_or_null(ion_str(geta("audioSamplingRate")))},
                        {"fps", ll_or_null(ion_str(geta("frameRate")))},
                        {"language", str_or_null(lang_out)},
                        {"format_note", Value(join_nonempty(
                                               {std::optional<std::string>("DASH " + content_type),
                                                supplemental},
                                               ", "))},
                        {"filesize", ll_or_null(filesize)},
                        {"container", Value(mt_ext.value_or("") + "_dash")},
                    });
                    if (rawcc) f.set("scodec", Value(codec_str));
                    else apply_codecs(f, codecs);
                    if (content_type == "video") {
                        const Value* w = f.find("width");
                        const Value* h = f.find("height");
                        if (w && h && w->is_number() && h->is_number() && w->as_number() > 0 &&
                            h->as_number() > 0) {
                            double ar = std::round(w->as_number() / h->as_number() * 100.0) / 100.0;
                            if (auto sar = geta("sar")) {
                                PyRegex rx(R"(^([0-9]+):([0-9]+)$)");
                                std::smatch m;
                                if (rx.match(*sar, m)) {
                                    double sar_ar = w->as_number() * std::stod(m[1].str()) /
                                                    (h->as_number() * std::stod(m[2].str()));
                                    if (sar_ar > 0) ar = std::round(sar_ar * 100.0) / 100.0;
                                }
                            }
                            f.set("aspect_ratio", Value(ar));
                        }
                    }
                } else if (content_type == "text") {
                    f = Value::object({
                        {"ext", str_or_null(mimetype2ext(mime_type))},
                        {"manifest_url", str_or_null(mpd_url)},
                        {"filesize", ll_or_null(filesize)},
                    });
                } else {  // image/avif, image/jpeg
                    f = Value::object({
                        {"format_id", Value(format_id)},
                        {"ext", Value("mhtml")},
                        {"manifest_url", str_or_null(mpd_url)},
                        {"format_note", Value("DASH storyboards (" +
                                              mimetype2ext(mime_type).value_or("") + ")")},
                        {"acodec", Value("none")},
                        {"vcodec", Value("none")},
                    });
                }
                if (is_drm(*adaptation_set) || is_drm(*representation))
                    f.set("has_drm", Value(true));

                MsInfo rep_ms = extract_multisegment_info(*representation, adapt_ms, add_ns);
                if (rep_ms.initialization) {
                    if (bandwidth) {
                        std::string tmpl = prepare_template(*rep_ms.initialization,
                                                            representation_id, {"Bandwidth"});
                        rep_ms.initialization_url = apply_template(
                            tmpl, {{"Bandwidth", *bandwidth}});
                    }
                }
                auto location_key = [](const std::string& loc) {
                    return starts_with_http(loc) ? "url" : "path";
                };

                if (!rep_ms.has_segment_urls && rep_ms.media) {
                    std::string media_template =
                        prepare_template(*rep_ms.media, representation_id,
                                         {"Number", "Bandwidth", "Time"});
                    std::string media_key = location_key(media_template);
                    if (media_template.find("%(Number") != std::string::npos && !rep_ms.s) {
                        std::optional<double> segment_duration;
                        if (!rep_ms.total_number && rep_ms.segment_duration) {
                            double sd = *rep_ms.segment_duration / rep_ms.timescale;
                            segment_duration = sd;
                            double total = 0;
                            if (period_duration && sd != 0) total = *period_duration / sd;
                            rep_ms.total_number = static_cast<long long>(std::ceil(total));
                        }
                        rep_ms.fragments.clear();
                        rep_ms.has_fragments = true;
                        long long total = rep_ms.total_number.value_or(0);
                        for (long long n = rep_ms.start_number;
                             n < total + rep_ms.start_number; ++n) {
                            std::string u = apply_template(
                                media_template,
                                {{"Number", n}, {"Bandwidth", bandwidth.value_or(0)}});
                            Value frag = Value::object({
                                {media_key, Value(u)},
                                {"duration", num_or_null(segment_duration)},
                            });
                            rep_ms.fragments.push_back(frag);
                        }
                    } else {
                        rep_ms.fragments.clear();
                        rep_ms.has_fragments = true;
                        long long segment_time = 0;
                        std::optional<long long> segment_d;
                        long long segment_number = rep_ms.start_number;
                        auto add_segment = [&]() {
                            std::string u = apply_template(
                                media_template,
                                {{"Time", segment_time},
                                 {"Bandwidth", bandwidth.value_or(0)},
                                 {"Number", segment_number}});
                            Value frag = Value::object({
                                {media_key, Value(u)},
                                {"duration", segment_d
                                                 ? Value(static_cast<double>(*segment_d) /
                                                         rep_ms.timescale)
                                                 : Value()},
                            });
                            rep_ms.fragments.push_back(frag);
                        };
                        if (rep_ms.s) {
                            for (const SegS& s : *rep_ms.s) {
                                segment_time = s.t != 0 ? s.t : segment_time;
                                segment_d = s.d;
                                add_segment();
                                ++segment_number;
                                for (long long i = 0; i < s.r; ++i) {
                                    segment_time += segment_d.value_or(0);
                                    add_segment();
                                    ++segment_number;
                                }
                                segment_time += segment_d.value_or(0);
                            }
                        }
                    }
                } else if (rep_ms.has_segment_urls && rep_ms.s) {
                    rep_ms.fragments.clear();
                    rep_ms.has_fragments = true;
                    size_t segment_index = 0;
                    for (const SegS& s : *rep_ms.s) {
                        std::optional<double> duration =
                            static_cast<double>(s.d) / rep_ms.timescale;
                        for (long long i = 0; i < s.r + 1; ++i) {
                            if (segment_index >= rep_ms.segment_urls.size()) break;
                            std::string uri = rep_ms.segment_urls[segment_index++];
                            rep_ms.fragments.push_back(Value::object({
                                {location_key(uri), Value(uri)},
                                {"duration", num_or_null(duration)},
                            }));
                        }
                    }
                } else if (rep_ms.has_segment_urls) {
                    rep_ms.fragments.clear();
                    rep_ms.has_fragments = true;
                    std::optional<double> segment_duration;
                    if (rep_ms.segment_duration)
                        segment_duration = *rep_ms.segment_duration / rep_ms.timescale;
                    for (const std::string& u : rep_ms.segment_urls) {
                        Value frag = Value::object({{location_key(u), Value(u)}});
                        if (segment_duration) frag.set("duration", Value(*segment_duration));
                        rep_ms.fragments.push_back(frag);
                    }
                }

                if (rep_ms.has_fragments) {
                    f.set("url", Value(mpd_url.value_or(base_url)));
                    f.set("fragment_base_url", Value(base_url));
                    Value frags = Value::array({});
                    if (rep_ms.initialization_url) {
                        std::string init_url = *rep_ms.initialization_url;
                        // Python: if not f.get('url'): f['url'] = init url
                        if (f.get_string("url").empty())
                            f.set("url", Value(init_url));
                        frags.as_array().push_back(Value::object(
                            {{location_key(init_url), Value(init_url)}}));
                    }
                    for (const auto& fr : rep_ms.fragments) frags.as_array().push_back(fr);
                    f.set("fragments", frags);
                    f.set("protocol", Value((mime_type == "image/avif" || mime_type == "image/jpeg")
                                                ? "mhtml"
                                                : "http_dash_segments"));
                    if (!period_duration) {
                        double sum = 0;
                        bool all = true;
                        for (const auto& fr : rep_ms.fragments) {
                            const Value* d = fr.find("duration");
                            if (!d || !d->is_number()) { all = false; break; }
                            sum += d->as_number();
                        }
                        if (all && !rep_ms.fragments.empty()) period_duration = sum;
                    }
                } else {
                    f.set("url", Value(base_url));
                }

                if (content_type == "video" || content_type == "audio" ||
                    content_type == "image/avif" || content_type == "image/jpeg") {
                    std::string url_key = f.get_string("url");
                    f.set("manifest_stream_number", Value(static_cast<double>(stream_numbers[url_key])));
                    stream_numbers[url_key] += 1;
                    entry.formats.push_back(f);
                } else if (content_type == "text") {
                    std::string lang_key = (lang && !lang->empty()) ? *lang : "und";
                    Value* cur = entry.subtitles.find(lang_key);
                    if (!cur) entry.subtitles.set(lang_key, Value::array({f}));
                    else cur->as_array().push_back(f);
                }
            }
        }
        out.push_back(std::move(entry));
    }
    return out;
}

std::pair<std::vector<Value>, Value> merge_mpd_periods(
    const std::vector<MpdPeriod>& periods, WarnFn2 warn) {
    std::vector<Value> formats;
    std::map<std::string, size_t> by_key;
    Value subtitles = Value::object({});
    bool warned_multi_subs = false;
    for (const MpdPeriod& period : periods) {
        for (Value f : period.formats) {
            f.set("is_dash_periods", Value(true));
            // Key: all items except format_id/fragments/manifest_stream_number.
            Value key_obj = Value::object({});
            for (const auto& [k, v] : f.as_object()) {
                if (k == "format_id" || k == "fragments" || k == "manifest_stream_number")
                    continue;
                key_obj.set(k, v);
            }
            std::string key = key_obj.dump();
            auto it = by_key.find(key);
            if (it == by_key.end()) {
                by_key[key] = formats.size();
                formats.push_back(f);
            } else if (f.find("fragments")) {
                Value* existing = &formats[it->second];
                Value* ef = existing->find("fragments");
                const Value* nf = f.find("fragments");
                if (ef && nf && ef->is_array() && nf->is_array()) {
                    for (const auto& fr : nf->as_array()) ef->as_array().push_back(fr);
                } else if (!ef && nf) {
                    existing->set("fragments", *nf);
                }
            }
        }
        if (!subtitles.as_object().empty() && !period.subtitles.as_object().empty() &&
            !warned_multi_subs) {
            warned_multi_subs = true;
            if (warn) warn("Found subtitles in multiple periods in the DASH manifest");
        }
        merge_subs_into(subtitles, period.subtitles);
    }
    return {formats, subtitles};
}

std::pair<std::vector<Value>, Value> parse_mpd_formats_and_subtitles(
    const XmlNode& mpd_doc, const std::optional<std::string>& mpd_id,
    const std::string& mpd_base_url, const std::optional<std::string>& mpd_url,
    const ManifestDeps& deps, const ManifestOpts& opts) {
    auto periods = parse_mpd_periods(mpd_doc, mpd_id, mpd_base_url, mpd_url, deps, opts);
    return merge_mpd_periods(periods, deps.warn);
}

std::vector<Value> parse_mpd_formats(
    const XmlNode& mpd_doc, const std::optional<std::string>& mpd_id,
    const std::string& mpd_base_url, const std::optional<std::string>& mpd_url,
    const ManifestDeps& deps, const ManifestOpts& opts) {
    auto [fmts, subs] = parse_mpd_formats_and_subtitles(mpd_doc, mpd_id, mpd_base_url,
                                                       mpd_url, deps, opts);
    if (!subs.as_object().empty() && deps.warn)
        deps.warn("Ignoring subtitle tracks found in the DASH manifest");
    return fmts;
}

std::vector<MpdPeriod> extract_mpd_periods(const WebpageFetcher& fetch,
                                           const std::string& mpd_url,
                                           const std::optional<std::string>& video_id,
                                           const ManifestDeps& deps,
                                           const ManifestOpts& opts) {
    bool fatal = opts.fatal && !deps.ignore_no_formats_error;
    auto res = download_xml_doc(fetch, mpd_url, video_id, fatal, false);
    if (!res) return {};
    std::string final_url = res->second;
    std::string mpd_base;
    try {
        mpd_base = base_url(final_url);
    } catch (...) {
        mpd_base = "";
    }
    return parse_mpd_periods(res->first, opts.mpd_id, mpd_base, final_url, deps, opts);
}

std::pair<std::vector<Value>, Value> extract_mpd_formats_and_subtitles(
    const WebpageFetcher& fetch, const std::string& mpd_url,
    const std::optional<std::string>& video_id, const ManifestDeps& deps,
    const ManifestOpts& opts) {
    auto periods = extract_mpd_periods(fetch, mpd_url, video_id, deps, opts);
    return merge_mpd_periods(periods, deps.warn);
}

std::vector<Value> extract_mpd_formats(const WebpageFetcher& fetch,
                                       const std::string& mpd_url,
                                       const std::optional<std::string>& video_id,
                                       const ManifestDeps& deps,
                                       const ManifestOpts& opts) {
    auto [fmts, subs] = extract_mpd_formats_and_subtitles(fetch, mpd_url, video_id, deps, opts);
    if (!subs.as_object().empty() && deps.warn)
        deps.warn("Ignoring subtitle tracks found in the DASH manifest");
    return fmts;
}

std::optional<long long> extract_mpd_vod_duration(
    const WebpageFetcher& fetch, const std::string& mpd_url,
    const std::optional<std::string>& video_id, const ManifestDeps& deps) {
    auto res = download_xml_doc(fetch, mpd_url, video_id, false, false);
    if (!res) return std::nullopt;
    auto d = res->first.attr("mediaPresentationDuration");
    if (!d) return std::nullopt;
    auto dur = parse_duration(*d);
    if (!dur) return std::nullopt;
    return static_cast<long long>(*dur);
}

// ---- ISM / Smooth Streaming ----

std::pair<std::vector<Value>, Value> parse_ism_formats_and_subtitles(
    const XmlNode& ism_doc, const std::string& ism_url,
    const std::optional<std::string>& ism_id, WarnFn2 warn) {
    std::vector<Value> formats;
    Value subtitles = Value::object({});
    if (ism_doc.attr("IsLive").value_or("") == "TRUE") return {formats, subtitles};
    auto duration_v = ion_str(ism_doc.attr("Duration"));
    if (!duration_v) return {formats, subtitles};  // Python raises KeyError
    long long duration = *duration_v;
    long long timescale = ion_str(ism_doc.attr("TimeScale")).value_or(10000000);

    for (const XmlNode* stream : ism_doc.find_children("StreamIndex")) {
        std::string stream_type = stream->attr("Type").value_or("");
        if (stream_type != "video" && stream_type != "audio" && stream_type != "text")
            continue;
        auto url_pattern = stream->attr("Url");
        if (!url_pattern) continue;  // Python raises KeyError
        long long stream_timescale =
            ion_str(stream->attr("TimeScale")).value_or(timescale);
        long long stream_duration = duration * stream_timescale / timescale;
        std::optional<std::string> stream_name = stream->attr("Name");
        std::string stream_language = stream->attr("Language").value_or("und");
        if (stream_language.size() != 3) {
            std::string l = iso639_short2long(stream_language);
            stream_language = l.empty() ? "und" : l;
        }
        for (const XmlNode* track : stream->find_children("QualityLevel")) {
            std::optional<std::string> fourcc = track->attr("FourCC");
            if (!fourcc) {
                static const std::map<std::string, std::string> kKnown = {
                    {"255", "AACL"}, {"65534", "EC-3"}};
                auto at = track->attr("AudioTag");
                if (at) {
                    auto it = kKnown.find(*at);
                    if (it != kKnown.end()) fourcc = it->second;
                }
            }
            if (!fourcc || (*fourcc != "H264" && *fourcc != "AVC1" && *fourcc != "AACL" &&
                            *fourcc != "TTML" && *fourcc != "EC-3")) {
                if (warn) warn((fourcc ? *fourcc : std::string("null")) + " is not a supported codec");
                continue;
            }
            auto bitrate_v = ion_str(track->attr("Bitrate"));
            if (!bitrate_v) continue;  // Python raises KeyError
            long long tbr = *bitrate_v / 1000;
            auto width = ion_str([&]() -> std::optional<std::string> {
                auto v = track->attr("MaxWidth");
                if (v && !v->empty()) return v;
                return track->attr("Width");
            }());
            auto height = ion_str([&]() -> std::optional<std::string> {
                auto v = track->attr("MaxHeight");
                if (v && !v->empty()) return v;
                return track->attr("Height");
            }());
            auto sampling_rate = ion_str(track->attr("SamplingRate"));

            std::string track_url_pattern =
                re_sub(R"(\{[Bb]itrate\})", std::to_string(*bitrate_v), *url_pattern);
            track_url_pattern = join_url(ism_url, track_url_pattern);

            std::vector<Value> fragments;
            long long frag_time = 0;
            auto c_els = stream->find_children("c");
            for (size_t fi = 0; fi < c_els.size(); ++fi) {
                const XmlNode* frag_el = c_els[fi];
                if (auto t = ion_str(frag_el->attr("t"))) frag_time = *t;
                long long repeat = ion_str(frag_el->attr("r")).value_or(1);
                if (repeat == 0) repeat = 1;
                auto frag_duration = ion_str(frag_el->attr("d"));
                if (!frag_duration || *frag_duration == 0) {
                    long long next_time;
                    if (fi + 1 < c_els.size()) {
                        auto nt = ion_str(c_els[fi + 1]->attr("t"));
                        next_time = nt.value_or(stream_duration);
                    } else {
                        next_time = stream_duration;
                    }
                    frag_duration = (next_time - frag_time) / repeat;
                }
                for (long long i = 0; i < repeat; ++i) {
                    std::string u = re_sub(R"(\{start[ _]time\})", std::to_string(frag_time),
                                           track_url_pattern);
                    fragments.push_back(Value::object({
                        {"url", Value(u)},
                        {"duration", Value(static_cast<double>(*frag_duration) /
                                          stream_timescale)},
                    }));
                    frag_time += *frag_duration;
                }
            }

            Value download_params = Value::object({
                {"stream_type", Value(stream_type)},
                {"duration", Value(static_cast<double>(stream_duration))},
                {"timescale", Value(static_cast<double>(stream_timescale))},
                {"fourcc", Value(*fourcc)},
                {"language", Value(stream_language)},
                {"codec_private_data", str_or_null(track->attr("CodecPrivateData"))},
            });
            if (stream_type == "text") {
                Value sub = Value::object({
                    {"ext", Value("ismt")},
                    {"protocol", Value("ism")},
                    {"url", Value(ism_url)},
                    {"manifest_url", Value(ism_url)},
                    {"fragments", Value(fragments)},
                    {"_download_params", download_params},
                });
                Value* cur = subtitles.find(stream_language);
                if (!cur) subtitles.set(stream_language, Value::array({sub}));
                else cur->as_array().push_back(sub);
            } else {
                std::optional<std::string> tbr_s =
                    tbr != 0 ? std::optional<std::string>(std::to_string(tbr)) : std::nullopt;
                std::string format_id = join_nonempty({ism_id, stream_name, tbr_s}, "-");
                download_params.set("width", Value(static_cast<double>(width.value_or(0))));
                download_params.set("height", Value(static_cast<double>(height.value_or(0))));
                download_params.set("sampling_rate", ll_or_null(sampling_rate));
                download_params.set("channels",
                                    ll_or_null(ion_str(track->attr("Channels").value_or("2"))));
                download_params.set("bits_per_sample",
                                    ll_or_null(ion_str(track->attr("BitsPerSample").value_or("16"))));
                download_params.set("nal_unit_length_field",
                                    ll_or_null(ion_str(track->attr("NALUnitLengthField").value_or("4"))));
                formats.push_back(Value::object({
                    {"format_id", Value(format_id)},
                    {"url", Value(ism_url)},
                    {"manifest_url", Value(ism_url)},
                    {"ext", Value(stream_type == "video" ? "ismv" : "isma")},
                    {"width", ll_or_null(width)},
                    {"height", ll_or_null(height)},
                    {"tbr", Value(static_cast<double>(tbr))},
                    {"asr", ll_or_null(sampling_rate)},
                    {"vcodec", Value(stream_type == "audio" ? "none" : *fourcc)},
                    {"acodec", Value(stream_type == "video" ? "none" : *fourcc)},
                    {"protocol", Value("ism")},
                    {"fragments", Value(fragments)},
                    {"has_drm", Value(ism_doc.find_child("Protection") != nullptr)},
                    {"language", Value(stream_language)},
                    {"audio_channels", ll_or_null(ion_str(track->attr("Channels")))},
                    {"_download_params", download_params},
                }));
            }
        }
    }
    return {formats, subtitles};
}

std::pair<std::vector<Value>, Value> extract_ism_formats_and_subtitles(
    const WebpageFetcher& fetch, const std::string& ism_url,
    const std::optional<std::string>& video_id, const ManifestDeps& deps,
    const ManifestOpts& opts) {
    bool fatal = opts.fatal && !deps.ignore_no_formats_error;
    auto res = download_xml_doc(fetch, ism_url, video_id, fatal, false);
    if (!res) return {{}, Value::object({})};
    return parse_ism_formats_and_subtitles(res->first, res->second, opts.ism_id, deps.warn);
}

std::vector<Value> extract_ism_formats(const WebpageFetcher& fetch,
                                       const std::string& ism_url,
                                       const std::optional<std::string>& video_id,
                                       const ManifestDeps& deps,
                                       const ManifestOpts& opts) {
    auto [fmts, subs] = extract_ism_formats_and_subtitles(fetch, ism_url, video_id, deps, opts);
    if (!subs.as_object().empty() && deps.warn)
        deps.warn("Ignoring subtitle tracks found in the ISM manifest");
    return fmts;
}

// ---- Akamai ----

namespace {

std::string replace_all(std::string s, const std::string& from, const std::string& to) {
    if (from.empty()) return s;
    size_t p = 0;
    while ((p = s.find(from, p)) != std::string::npos) {
        s.replace(p, from.size(), to);
        p += to.size();
    }
    return s;
}

}  // namespace

std::pair<std::vector<Value>, Value> extract_akamai_formats_and_subtitles(
    const WebpageFetcher& fetch, const std::string& manifest_url_in,
    const std::optional<std::string>& video_id, const ManifestDeps& deps,
    const std::map<std::string, std::string>& hosts, const ManifestOpts& opts) {
    std::string manifest_url = manifest_url_in;
    bool signed_url = manifest_url.find("hdnea=") != std::string::npos;
    if (!signed_url) {
        manifest_url = strip_qmarks(re_sub(
            R"((?:b=[\d,-]+|(?:__a__|attributes)=off|__b__=\d+)&?)", "", manifest_url));
    }
    std::vector<Value> formats;
    Value subtitles = Value::object({});
    const std::string hdcore_sign = "hdcore=3.7.0";

    std::string f4m_url = re_sub(R"((https?://[^/]+)/i/)", R"(\1/z/)", manifest_url);
    f4m_url = replace_all(f4m_url, "/master.m3u8", "/manifest.f4m");
    auto hds_it = hosts.find("hds");
    if (hds_it != hosts.end())
        f4m_url = re_sub(R"((https?://)[^/]+)", "\\1" + hds_it->second, f4m_url);
    if (f4m_url.find("hdcore=") == std::string::npos)
        f4m_url += (f4m_url.find('?') != std::string::npos ? "&" : "?") + hdcore_sign;
    ManifestOpts sub = sub_opts(opts);
    sub.f4m_id = "hds";
    auto f4m_formats = extract_f4m_formats(fetch, f4m_url, video_id, deps, sub);
    for (auto& entry : f4m_formats) {
        entry.set("extra_param_to_segment_url", Value(hdcore_sign));
        formats.push_back(entry);
    }

    std::string m3u8_url = re_sub(R"((https?://[^/]+)/z/)", R"(\1/i/)", manifest_url);
    m3u8_url = replace_all(m3u8_url, "/manifest.f4m", "/master.m3u8");
    auto hls_it = hosts.find("hls");
    if (hls_it != hosts.end())
        m3u8_url = re_sub(R"((https?://)[^/]+)", "\\1" + hls_it->second, m3u8_url);
    M3u8Opts mo;
    mo.ext = "mp4";
    mo.entry_protocol = "m3u8_native";
    mo.m3u8_id = "hls";
    mo.fatal = false;
    auto [m3u8_formats, m3u8_subs] = extract_m3u8_formats_and_subtitles(
        fetch, m3u8_url, video_id, mo, std::nullopt, std::nullopt, {}, {}, deps.warn);
    formats.insert(formats.end(), m3u8_formats.begin(), m3u8_formats.end());
    merge_subs_into(subtitles, m3u8_subs);

    auto http_it = hosts.find("http");
    if (http_it != hosts.end() && !m3u8_formats.empty() && !signed_url) {
        const std::string repl_re = R"(https?://[^/]+/i/([^,]+),([^/]+),([^/]+)\.csmil/.+)";
        PyRegex rx("^" + repl_re);
        std::smatch m;
        if (rx.search_match(m3u8_url, m)) {
            std::string quals = m[2].str();
            std::vector<std::string> qualities;
            size_t start = 0;
            while (true) {
                size_t comma = quals.find(',', start);
                qualities.push_back(quals.substr(
                    start, comma == std::string::npos ? std::string::npos : comma - start));
                if (comma == std::string::npos) break;
                start = comma + 1;
            }
            size_t qlen = qualities.size();
            if (m3u8_formats.size() == qlen || m3u8_formats.size() == qlen + 1) {
                size_t i = 0;
                for (const Value& f : m3u8_formats) {
                    const Value* vc = f.find("vcodec");
                    if (vc && vc->is_string() && vc->as_string() == "none") continue;
                    if (i >= qualities.size()) break;
                    for (const char* protocol : {"http", "https"}) {
                        Value http_f = f.deep_copy();
                        http_f.erase("manifest_url");
                        std::string http_url = re_sub(
                            repl_re,
                            std::string(protocol) + "://" + http_it->second +
                                "/\\g<1>" + qualities[i] + "\\3",
                            f.get_string("url"));
                        http_f.set("format_id",
                                   Value(replace_all(f.get_string("format_id"), "hls-",
                                                     std::string(protocol) + "-")));
                        http_f.set("url", Value(http_url));
                        http_f.set("protocol", Value(protocol));
                        formats.push_back(http_f);
                    }
                    ++i;
                }
            }
        }
    }
    return {formats, subtitles};
}

std::vector<Value> extract_akamai_formats(
    const WebpageFetcher& fetch, const std::string& manifest_url,
    const std::optional<std::string>& video_id, const ManifestDeps& deps,
    const std::map<std::string, std::string>& hosts, const ManifestOpts& opts) {
    auto [fmts, subs] =
        extract_akamai_formats_and_subtitles(fetch, manifest_url, video_id, deps, hosts, opts);
    if (!subs.as_object().empty() && deps.warn)
        deps.warn("Ignoring subtitle tracks found in the akamai manifest");
    return fmts;
}

// ---- Wowza ----

std::vector<Value> extract_wowza_formats(
    const WebpageFetcher& fetch, const std::string& url_in,
    const std::optional<std::string>& video_id, const ManifestDeps& deps,
    const std::string& m3u8_entry_protocol,
    const std::vector<std::string>& skip_protocols) {
    auto has_skip = [&](const std::string& p) {
        return std::find(skip_protocols.begin(), skip_protocols.end(), p) !=
               skip_protocols.end();
    };
    std::string query;
    size_t qpos = url_in.find('?');
    if (qpos != std::string::npos) {
        size_t hpos = url_in.find('#', qpos);
        query = url_in.substr(qpos + 1, hpos == std::string::npos ? std::string::npos
                                                                  : hpos - qpos - 1);
    }
    std::string url = re_sub(R"(/(?:manifest|playlist|jwplayer)\.(?:m3u8|f4m|mpd|smil))", "",
                             url_in);
    std::map<std::string, std::string> g;
    if (!re_search(R"((?:(?:http|rtmp)(?P<s>s)?:)?(?P<url>//[^?]+))", url, &g))
        return {};
    std::string url_base = g.count("url") ? g["url"] : "";
    std::string http_base_url =
        "http" + (g.count("s") ? g["s"] : std::string("")) + ":" + url_base;
    auto manifest_url = [&](const std::string& manifest) {
        std::string m = http_base_url + "/" + manifest;
        if (!query.empty()) m += "?" + query;
        return m;
    };
    std::vector<Value> formats;
    ManifestOpts sub = sub_opts(ManifestOpts{});
    if (!has_skip("m3u8")) {
        M3u8Opts mo;
        mo.ext = "mp4";
        mo.entry_protocol = m3u8_entry_protocol;
        mo.m3u8_id = "hls";
        mo.fatal = false;
        auto f = extract_m3u8_formats(fetch, manifest_url("playlist.m3u8"), video_id, mo,
                                      std::nullopt, std::nullopt, {}, {}, deps.warn);
        formats.insert(formats.end(), f.begin(), f.end());
    }
    if (!has_skip("f4m")) {
        sub.f4m_id = "hds";
        auto f = extract_f4m_formats(fetch, manifest_url("manifest.f4m"), video_id, deps, sub);
        formats.insert(formats.end(), f.begin(), f.end());
    }
    if (!has_skip("dash")) {
        sub.mpd_id = "dash";
        auto f = extract_mpd_formats(fetch, manifest_url("manifest.mpd"), video_id, deps, sub);
        formats.insert(formats.end(), f.begin(), f.end());
    }
    if (re_search(R"((?:/smil:|\.smil))", url_base)) {
        if (!has_skip("smil")) {
            auto f = extract_smil_formats(fetch, manifest_url("jwplayer.smil"), video_id,
                                          deps, sub);
            formats.insert(formats.end(), f.begin(), f.end());
        }
    } else if (!has_skip("rtmp")) {
        formats.push_back(Value::object({
            {"url", Value("rtmp:" + url_base)},
            {"format_id", Value("rtmp")},
            {"protocol", Value("rtmp")},
        }));
    }
    return formats;
}

// ---- HTML5 media entries ----

namespace {

// First non-empty attribute among the keys (Python dict_get + strip_or_none).
std::optional<std::string> attr_first(const Value& attrs,
                                      const std::vector<std::string>& keys) {
    for (const auto& k : keys) {
        const Value* v = attrs.find(k);
        if (v && v->is_string() && !trim_str(v->as_string()).empty())
            return trim_str(v->as_string());
    }
    return std::nullopt;
}

// Scan the page for media tags. Two passes like Python's two findall
// calls: self-closing tags first (document order), then paired tags
// (document order). Returns (opening tag text, inner content, media type).
struct MediaTag {
    std::string tag_text;
    std::string content;
    std::string media_type;
};

std::vector<MediaTag> scan_media_tags(const std::string& webpage) {
    std::vector<MediaTag> self_closing, paired;
    auto is_media_tag = [](const std::string& name, std::string* type) {
        for (const char* p : {"amp-", "dl8-live-", "dl8-", ""}) {
            for (const char* t : {"video", "audio"}) {
                if (name == std::string(p) + t) {
                    *type = t;
                    return true;
                }
            }
        }
        return false;
    };
    size_t pos = 0;
    while (pos < webpage.size()) {
        size_t lt = webpage.find('<', pos);
        if (lt == std::string::npos) break;
        size_t gt = webpage.find('>', lt);
        if (gt == std::string::npos) break;
        // Skip comments / PIs / closing tags.
        if (lt + 1 < webpage.size() && (webpage[lt + 1] == '!' || webpage[lt + 1] == '?' ||
                                        webpage[lt + 1] == '/')) {
            pos = gt + 1;
            continue;
        }
        size_t name_end = lt + 1;
        while (name_end < gt && !std::isspace(static_cast<unsigned char>(webpage[name_end])) &&
               webpage[name_end] != '/')
            ++name_end;
        std::string name = webpage.substr(lt + 1, name_end - (lt + 1));
        std::string type;
        if (!is_media_tag(name, &type)) {
            pos = gt + 1;
            continue;
        }
        std::string tag_text = webpage.substr(lt, gt - lt + 1);
        bool self_close = gt > lt && webpage[gt - 1] == '/';
        if (self_close) {
            self_closing.push_back({tag_text, "", type});
            pos = gt + 1;
            continue;
        }
        std::string close = "</" + name + ">";
        size_t close_pos = webpage.find(close, gt + 1);
        if (close_pos == std::string::npos) {
            pos = gt + 1;
            continue;
        }
        paired.push_back({tag_text, webpage.substr(gt + 1, close_pos - (gt + 1)), type});
        pos = close_pos + close.size();
    }
    std::vector<MediaTag> out = self_closing;
    out.insert(out.end(), paired.begin(), paired.end());
    return out;
}

Value parse_content_type(const std::string& content_type) {
    Value f = Value::object({});
    if (content_type.empty()) return f;
    std::map<std::string, std::string> g;
    if (!re_search(R"((?P<mimetype>[^/]+/[^;]+)(?:;\s*codecs=\"?(?P<codecs>[^\"]+))?)",
                   content_type, &g))
        return f;
    auto it = g.find("codecs");
    ParseCodecsResult codecs = parse_codecs(it == g.end() ? "" : it->second);
    apply_codecs(f, codecs);
    auto mt = g.find("mimetype");
    if (mt != g.end()) f.set("ext", str_or_null(mimetype2ext(mt->second)));
    return f;
}

}  // namespace

std::vector<Value> parse_html5_media_entries(
    const std::string& base_url, const std::string& webpage,
    const std::optional<std::string>& video_id, const ManifestDeps& deps,
    const ManifestOpts& opts) {
    auto absolute_url = [&](const std::optional<std::string>& u) {
        if (!u) return std::optional<std::string>();
        return urljoin_opt(base_url, *u);
    };

    // (is_plain_url, formats) for one src.
    auto media_formats = [&](const std::string& src, const std::string& cur_media_type,
                             const Value& type_info) {
        std::string full_url = absolute_url(src).value_or(src);
        std::optional<std::string> ext = obj_str(type_info, "ext");
        if (!ext) ext = det_ext(full_url);
        if (ext && *ext == "m3u8") {
            M3u8Opts mo;
            mo.ext = "mp4";
            mo.entry_protocol = opts.m3u8_entry_protocol;
            mo.preference = opts.preference;
            mo.quality = opts.quality;
            mo.m3u8_id = opts.m3u8_id;
            mo.fatal = false;
            auto f = extract_m3u8_formats(deps.fetch, full_url, video_id, mo,
                                          std::nullopt, std::nullopt, opts.headers, {},
                                          deps.warn);
            return std::make_pair(false, f);
        }
        if (ext && *ext == "mpd") {
            ManifestOpts sub = sub_opts(opts);
            // NOTE: _headers are not forwarded to the MPD download (the
            // extract_mpd_* API has no headers parameter); the fetcher
            // sees the manifest URL only.
            auto f = extract_mpd_formats(deps.fetch, full_url, video_id, deps, sub);
            return std::make_pair(false, f);
        }
        Value one = Value::object({
            {"url", Value(full_url)},
            {"vcodec", cur_media_type == "audio" ? Value("none") : Value()},
            {"ext", str_or_null(ext)},
        });
        return std::make_pair(true, std::vector<Value>{one});
    };

    std::vector<Value> entries;
    for (const MediaTag& mt : scan_media_tags(webpage)) {
        Value media_info = Value::object({
            {"formats", Value::array({})},
            {"subtitles", Value::object({})},
        });
        Value attrs = extract_attributes(mt.tag_text);
        auto src = attr_first(attrs, {"src", "data-video-src", "data-src", "data-source"});
        if (src) {
            Value f = parse_content_type(obj_str(attrs, "type").value_or(""));
            auto [plain, formats] = media_formats(*src, mt.media_type, f);
            (void)plain;
            for (auto& fm : formats) media_info.find("formats")->as_array().push_back(fm);
        }
        auto poster = obj_str(attrs, "poster");
        media_info.set("thumbnail", str_or_null(absolute_url(poster)));
        if (!mt.content.empty()) {
            for (const auto& m : findall_regex(R"((<source[^>]+>))", mt.content)) {
                if (m.size() < 2) continue;
                Value s_attr = extract_attributes(m[1]);
                auto ssrc = attr_first(s_attr, {"src", "data-video-src", "data-src", "data-source"});
                if (!ssrc) continue;
                Value f = parse_content_type(obj_str(s_attr, "type").value_or(""));
                auto [is_plain, formats] = media_formats(*ssrc, mt.media_type, f);
                if (is_plain) {
                    std::vector<std::string> labels;
                    for (const char* lbl : {"label", "title"}) {
                        auto v = obj_str(s_attr, lbl);
                        if (v && !v->empty()) labels.push_back(*v);
                    }
                    auto width = ion_str(obj_str(s_attr, "width"));
                    auto height = ion_str(obj_str(s_attr, "height"));
                    if (!height) height = ion_str(obj_str(s_attr, "res"));
                    if (!width || !height) {
                        for (const auto& lbl : labels) {
                            auto res = parse_resolution(lbl);
                            if (res.empty()) continue;
                            if (!width && res.count("width")) width = res["width"];
                            if (!height && res.count("height")) height = res["height"];
                        }
                    }
                    std::optional<long long> tbr;
                    for (const auto& lbl : labels) {
                        tbr = parse_bitrate(lbl);
                        if (tbr) break;
                    }
                    f.set("width", ll_or_null(width));
                    f.set("height", ll_or_null(height));
                    f.set("tbr", ll_or_null(tbr));
                    f.set("format_id", str_or_null(obj_str(s_attr, "label")
                                                       ? obj_str(s_attr, "label")
                                                       : obj_str(s_attr, "title")));
                    const Value& first = formats[0];
                    f.set("url", Value(first.get_string("url")));
                    if (const Value* vc = first.find("vcodec"))
                        f.set("vcodec", *vc);
                    if (const Value* e = first.find("ext")) f.set("ext", *e);
                    media_info.find("formats")->as_array().push_back(f);
                } else {
                    for (auto& fm : formats) media_info.find("formats")->as_array().push_back(fm);
                }
            }
            for (const auto& m : findall_regex(R"((<track[^>]+>))", mt.content)) {
                if (m.size() < 2) continue;
                Value t_attr = extract_attributes(m[1]);
                auto kind = obj_str(t_attr, "kind");
                if (kind && *kind != "subtitles" && *kind != "captions") continue;
                auto tsrc = attr_first(t_attr, {"src"});
                if (!tsrc) continue;
                std::string lang = obj_str(t_attr, "srclang")
                                       .value_or(obj_str(t_attr, "lang")
                                                     .value_or(obj_str(t_attr, "label")
                                                                   .value_or("")));
                Value* subs = media_info.find("subtitles");
                Value entry = Value::object({
                    {"url", Value(absolute_url(tsrc).value_or(*tsrc))},
                });
                Value* cur = subs->find(lang);
                if (!cur) subs->set(lang, Value::array({entry}));
                else cur->as_array().push_back(entry);
            }
        }
        for (Value& f : media_info.find("formats")->as_array()) {
            Value* hh = f.find("http_headers");
            if (!hh || !hh->is_object()) {
                f.set("http_headers", Value::object({{"Referer", Value(base_url)}}));
                hh = f.find("http_headers");
            } else {
                hh->set("Referer", Value(base_url));
            }
            for (const auto& [k, v] : opts.headers) hh->set(k, Value(v));
        }
        const Value* fmts = media_info.find("formats");
        const Value* subs = media_info.find("subtitles");
        bool has_fmts = fmts && fmts->is_array() && !fmts->as_array().empty();
        bool has_subs = subs && subs->is_object() && !subs->as_object().empty();
        if (has_fmts || has_subs) entries.push_back(media_info);
    }
    return entries;
}

}  // namespace ytdlp
