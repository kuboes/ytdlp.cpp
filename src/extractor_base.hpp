// Minimal InfoExtractor base for the ported site extractors
// (yt_dlp/extractor/common.py InfoExtractor, network-dependent part).
//
// A site extractor is a small class: ie_key(), _VALID_URL, real_extract().
// All network access goes through ExtractContext::fetch (injected, see
// extractor_net.hpp), so tests serve canned pages and no real site is
// contacted. Helpers that exist as free functions in extractor_common /
// extractor_net are used directly; this base only adds URL matching and
// the download wrappers every extractor needs.
//
// Only extractors whose Python _real_extract is expressible with the
// ported helpers are here. Extractors that need unported machinery
// (login/auth flows, JS evaluation beyond jsinterp, _search_nextjs_*
// beyond the ported parts) are left out; see README.
#pragma once

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "extractor_common.hpp"
#include "extractor_manifests.hpp"
#include "extractor_net.hpp"
#include "infodict.hpp"

namespace ytdlp {

// Everything a real_extract needs, injected by the caller.
struct ExtractContext {
    WebpageFetcher fetch;
    Value params = Value::object({});  // downloader params (noplaylist, ...)
    WarnFn2 warn;
    ScreenFn screen;
    // Manifest callbacks for _parse_jwplayer_formats etc. Defaults to the
    // m3u8 extractor (fatal=False, like Python's jwplayer path); mpd/smil
    // are wired the same way by make_context (see extractor_manifests).
    ManifestExtractors manifests;

    // Download helpers (Python: _download_webpage / _download_json /
    // _download_xml). Throw ExtractorError when fatal and the fetch fails.
    std::optional<std::string> webpage(
        const std::string& url, const std::optional<std::string>& video_id,
        bool fatal = true,
        const std::optional<std::string>& errnote = std::nullopt,
        const std::map<std::string, std::string>& query = {},
        const std::map<std::string, std::string>& headers = {}) const;
    std::optional<Value> json(
        const std::string& url, const std::optional<std::string>& video_id,
        bool fatal = true, const std::optional<std::string>& errnote = std::nullopt,
        const std::map<std::string, std::string>& query = {},
        const std::map<std::string, std::string>& headers = {}) const;
    std::optional<std::string> xml(
        const std::string& url, const std::optional<std::string>& video_id,
        bool fatal = true,
        const std::optional<std::string>& errnote = std::nullopt) const;
    // Python: _extract_m3u8_formats / _extract_m3u8_formats_and_subtitles.
    std::vector<Value> m3u8_formats(
        const std::string& url, const std::optional<std::string>& video_id,
        const M3u8Opts& opts = {}) const;
    std::pair<std::vector<Value>, Value> m3u8_formats_and_subtitles(
        const std::string& url, const std::optional<std::string>& video_id,
        const M3u8Opts& opts = {}) const;
    // Python: _extract_mpd_formats / _extract_mpd_formats_and_subtitles
    // (opts carries mpd_id / fatal), _extract_smil_formats / _extract_smil_info,
    // _extract_f4m_formats, _extract_ism_formats, _extract_akamai_formats,
    // _extract_wowza_formats, _parse_html5_media_entries.
    std::vector<Value> mpd_formats(
        const std::string& url, const std::optional<std::string>& video_id,
        const ManifestOpts& opts = {}) const;
    std::pair<std::vector<Value>, Value> mpd_formats_and_subtitles(
        const std::string& url, const std::optional<std::string>& video_id,
        const ManifestOpts& opts = {}) const;
    std::vector<Value> smil_formats(
        const std::string& url, const std::optional<std::string>& video_id,
        const ManifestOpts& opts = {}) const;
    Value smil_info(const std::string& url,
                    const std::optional<std::string>& video_id,
                    const ManifestOpts& opts = {}) const;
    std::vector<Value> f4m_formats(
        const std::string& url, const std::optional<std::string>& video_id,
        const ManifestOpts& opts = {}) const;
    std::vector<Value> ism_formats(
        const std::string& url, const std::optional<std::string>& video_id,
        const ManifestOpts& opts = {}) const;
    std::vector<Value> akamai_formats(
        const std::string& url, const std::optional<std::string>& video_id,
        const std::map<std::string, std::string>& hosts = {},
        const ManifestOpts& opts = {}) const;
    std::vector<Value> wowza_formats(
        const std::string& url, const std::optional<std::string>& video_id,
        const std::string& m3u8_entry_protocol = "m3u8_native",
        const std::vector<std::string>& skip_protocols = {}) const;
    std::vector<Value> html5_entries(
        const std::string& base_url, const std::string& webpage,
        const std::optional<std::string>& video_id,
        const ManifestOpts& opts = {}) const;
    // Python: _search_regex / _html_search_regex / _search_json wrappers
    // that pass this context's warn sink.
    std::optional<Value> search(const std::vector<std::string>& patterns,
                                const std::optional<std::string>& text,
                                const std::string& name,
                                const SearchOpts& opts = {}) const;
    std::optional<std::string> search_group(
        const std::vector<std::string>& patterns,
        const std::optional<std::string>& text, const std::string& name,
        const std::string& group, const SearchOpts& opts = {}) const;
};

// Build a context whose manifests.m3u8 is wired to the given fetcher
// (fatal=False, like the jwplayer path in Python).
ExtractContext make_context(const WebpageFetcher& fetch,
                            const Value& params = Value::object({}),
                            WarnFn2 warn = nullptr, ScreenFn screen = nullptr);

class InfoExtractor {
public:
    virtual ~InfoExtractor() = default;
    // Python: ie_key() — the class name without the trailing 'IE'.
    virtual std::string ie_key() const = 0;
    // Python: _VALID_URL (a regex; empty means "never matches").
    virtual std::string valid_url() const = 0;
    // Python: _WORKING.
    virtual bool working() const { return true; }

    // Python: suitable(url) — re.match semantics (anchored at the start).
    bool suitable(const std::string& url) const;
    // Python: _match_id(url) — the 'id' named group of _VALID_URL.
    std::optional<std::string> match_id(const std::string& url) const;
    // Python: _match_valid_url(url) — named groups and positional groups
    // (groups[0] is the whole match; groups[1..] are Python's .groups()).
    // Throws UnsupportedError when the URL does not match.
    std::pair<std::map<std::string, std::string>, std::vector<std::string>>
    match_valid_url(const std::string& url) const;

    // Python: _real_extract(url). Returns the info dict (or a url_result /
    // playlist_result dict).
    virtual Value real_extract(const std::string& url, ExtractContext& ctx) = 0;
};

// All ported site extractors (group registration lives in the
// extractors_group*.cpp files).
std::vector<std::shared_ptr<InfoExtractor>> all_extractors();
// First extractor whose _VALID_URL matches, or nullptr.
InfoExtractor* find_extractor(const std::string& url);
// Python: YoutubeDL.extract_info for a single URL at the extractor level:
// find the extractor and run it. Throws UnsupportedError when no
// extractor matches.
Value extract_url(const std::string& url, ExtractContext& ctx);

}  // namespace ytdlp
