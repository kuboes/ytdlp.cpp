#include "extractor_base.hpp"

#include "pp_metadataparser.hpp"  // PyRegex

namespace ytdlp {

std::optional<std::string> ExtractContext::webpage(
    const std::string& url, const std::optional<std::string>& video_id,
    bool fatal, const std::optional<std::string>& errnote) const {
    return download_webpage(fetch, url, video_id, errnote, fatal);
}

std::optional<Value> ExtractContext::json(
    const std::string& url, const std::optional<std::string>& video_id,
    bool fatal, const std::optional<std::string>& errnote,
    const std::map<std::string, std::string>& query,
    const std::map<std::string, std::string>& headers) const {
    return download_json(fetch, url, video_id, errnote, fatal, std::nullopt,
                         headers, query, nullptr, warn);
}

std::optional<std::string> ExtractContext::xml(
    const std::string& url, const std::optional<std::string>& video_id,
    bool fatal, const std::optional<std::string>& errnote) const {
    return download_xml(fetch, url, video_id, errnote, fatal);
}

std::vector<Value> ExtractContext::m3u8_formats(
    const std::string& url, const std::optional<std::string>& video_id,
    const M3u8Opts& opts) const {
    return extract_m3u8_formats(fetch, url, video_id, opts, std::nullopt,
                                std::nullopt, {}, {}, warn);
}

std::pair<std::vector<Value>, Value> ExtractContext::m3u8_formats_and_subtitles(
    const std::string& url, const std::optional<std::string>& video_id,
    const M3u8Opts& opts) const {
    return extract_m3u8_formats_and_subtitles(fetch, url, video_id, opts, std::nullopt,
                                              std::nullopt, {}, {}, warn);
}

std::optional<Value> ExtractContext::search(
    const std::vector<std::string>& patterns,
    const std::optional<std::string>& text, const std::string& name,
    const SearchOpts& opts) const {
    SearchOpts o = opts;
    if (!o.warn) o.warn = warn;
    return search_regex(patterns, text, name, o);
}

std::optional<std::string> ExtractContext::search_group(
    const std::vector<std::string>& patterns,
    const std::optional<std::string>& text, const std::string& name,
    const std::string& group, const SearchOpts& opts) const {
    SearchOpts o = opts;
    if (!o.warn) o.warn = warn;
    auto v = search_regex_group(patterns, text, name, group, o);
    if (!v || !v->is_string()) return std::nullopt;
    return v->as_string();
}

ExtractContext make_context(const WebpageFetcher& fetch, const Value& params,
                            WarnFn2 warn, ScreenFn screen) {
    ExtractContext ctx;
    ctx.fetch = fetch;
    ctx.params = params;
    ctx.warn = warn;
    ctx.screen = screen;
    ctx.manifests.m3u8 = [fetch, warn](const std::string& url,
                                       const std::optional<std::string>& video_id,
                                       const std::optional<std::string>& m3u8_id) {
        M3u8Opts opts;
        opts.fatal = false;
        opts.m3u8_id = m3u8_id;
        return extract_m3u8_formats_and_subtitles(fetch, url, video_id, opts,
                                                  std::nullopt, std::nullopt, {}, {}, warn);
    };
    return ctx;
}

bool InfoExtractor::suitable(const std::string& url) const {
    std::string pat = valid_url();
    if (pat.empty()) return false;
    try {
        PyRegex rx(pat);
        std::smatch m;
        if (!rx.search_match(url, m)) return false;
        return m.position() == 0;  // re.match: anchored at the start
    } catch (const std::exception&) {
        return false;
    }
}

std::optional<std::string> InfoExtractor::match_id(const std::string& url) const {
    // Unlike Python (which raises), a non-matching URL yields nullopt here.
    if (!suitable(url)) return std::nullopt;
    auto [named, groups] = match_valid_url(url);
    auto it = named.find("id");
    if (it != named.end()) return it->second;
    return std::nullopt;
}

std::pair<std::map<std::string, std::string>, std::vector<std::string>>
InfoExtractor::match_valid_url(const std::string& url) const {
    std::string pat = valid_url();
    if (pat.empty()) throw UnsupportedError(url);
    PyRegex rx(pat);
    std::smatch m;
    if (!rx.search_match(url, m) || m.position() != 0) throw UnsupportedError(url);
    std::map<std::string, std::string> named;
    for (const auto& name : rx.group_names()) {
        auto idx = rx.group_index(name);
        if (idx && *idx < m.size() && m[*idx].matched) named[name] = m[*idx].str();
    }
    std::vector<std::string> groups;
    for (size_t i = 0; i < m.size(); ++i) {
        groups.push_back(m[i].matched ? m[i].str() : std::string());
    }
    return {named, groups};
}

// Group registration (defined in extractors_group*.cpp).
void register_group1_extractors(std::vector<std::shared_ptr<InfoExtractor>>& out);

std::vector<std::shared_ptr<InfoExtractor>> all_extractors() {
    static std::vector<std::shared_ptr<InfoExtractor>> kExtractors = [] {
        std::vector<std::shared_ptr<InfoExtractor>> out;
        register_group1_extractors(out);
        return out;
    }();
    return kExtractors;
}

InfoExtractor* find_extractor(const std::string& url) {
    for (const auto& ie : all_extractors()) {
        if (ie->suitable(url)) return ie.get();
    }
    return nullptr;
}

Value extract_url(const std::string& url, ExtractContext& ctx) {
    InfoExtractor* ie = find_extractor(url);
    if (!ie) throw UnsupportedError(url);
    return ie->real_extract(url, ctx);
}

}  // namespace ytdlp
