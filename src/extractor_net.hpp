// Network-dependent parts of yt_dlp/extractor/common.py (InfoExtractor):
// webpage download, Next.js v13 / Nuxt data search, manifest parsers
// (m3u8 pure part + fetch wrapper), JWPlayer data, _yes_playlist and
// _configuration_arg.
//
// All network access goes through the injected WebpageFetcher: the caller
// supplies how a URL is fetched (real HTTP, a test fixture, ...). Nothing
// here opens a socket. Fatal failures throw ExtractorError; non-fatal ones
// return nullopt / empty results, like Python returning False.
#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "infodict.hpp"

namespace ytdlp {

using WarnFn2 = std::function<void(const std::string&)>;
using ScreenFn = std::function<void(const std::string&)>;

// ---- Injected fetching ----

struct FetchRequest {
    std::string url;
    std::optional<std::string> video_id;
    std::optional<std::string> data;  // POST body (Python: data)
    std::map<std::string, std::string> headers;
    std::map<std::string, std::string> query;
};

struct FetchResult {
    std::string content;   // response body as text (UTF-8 assumed)
    std::string final_url; // URL after redirects (Python: response.url)
};

// Returns nullopt on failure (HTTP error, network error, ...).
// Python raises DownloadError/ExtractorError inside _request_webpage; here
// the fetcher reports failure and download_* decides fatal vs non-fatal.
using WebpageFetcher = std::function<std::optional<FetchResult>(const FetchRequest&)>;

// Python: _request_webpage / _download_webpage. Throws ExtractorError when
// fatal and the fetch fails; returns nullopt when not fatal.
std::optional<FetchResult> request_webpage(
    const WebpageFetcher& fetch, const std::string& url,
    const std::optional<std::string>& video_id = std::nullopt,
    const std::optional<std::string>& errnote = std::nullopt,
    bool fatal = true, const std::optional<std::string>& data = std::nullopt,
    const std::map<std::string, std::string>& headers = {},
    const std::map<std::string, std::string>& query = {});
std::optional<std::string> download_webpage(
    const WebpageFetcher& fetch, const std::string& url,
    const std::optional<std::string>& video_id = std::nullopt,
    const std::optional<std::string>& errnote = std::nullopt,
    bool fatal = true, const std::optional<std::string>& data = std::nullopt,
    const std::map<std::string, std::string>& headers = {},
    const std::map<std::string, std::string>& query = {});
// Python: _download_json (content parsed as JSON; transform via js_to_json
// by passing a JsonTransform that calls js_to_json).
std::optional<Value> download_json(
    const WebpageFetcher& fetch, const std::string& url,
    const std::optional<std::string>& video_id = std::nullopt,
    const std::optional<std::string>& errnote = std::nullopt,
    bool fatal = true, const std::optional<std::string>& data = std::nullopt,
    const std::map<std::string, std::string>& headers = {},
    const std::map<std::string, std::string>& query = {},
    const std::function<std::string(const std::string&)>& transform = nullptr,
    WarnFn2 warn = nullptr);
// Python: _download_xml (returns the raw XML text; element lookup is
// xml_find_text below — there is no ElementTree port).
std::optional<std::string> download_xml(
    const WebpageFetcher& fetch, const std::string& url,
    const std::optional<std::string>& video_id = std::nullopt,
    const std::optional<std::string>& errnote = std::nullopt,
    bool fatal = true, const std::optional<std::string>& data = std::nullopt,
    const std::map<std::string, std::string>& headers = {},
    const std::map<std::string, std::string>& query = {});

// Minimal XML helper for the flat config files _download_xml callers read
// (e.g. ebaumsworld's <file>/<title>/...). Returns the text of the first
// <tag>...</tag> element, entity-unescaped, or nullopt. NOT a general XML
// parser: no attributes, namespaces, nesting of the same tag, or CDATA.
std::optional<std::string> xml_find_text(const std::string& xml, const std::string& tag);

// Python: _is_valid_url (HEAD/GET via the fetcher; non-HTTP(S) always valid).
bool is_valid_url(const WebpageFetcher& fetch, const std::string& url,
                  const std::optional<std::string>& video_id = std::nullopt,
                  const std::string& item = "video",
                  const std::map<std::string, std::string>& headers = {},
                  ScreenFn screen = nullptr);

// Python re.findall: all non-overlapping matches of the pattern; each
// inner vector holds group 0..n as strings (unmatched groups are "").
std::vector<std::vector<std::string>> findall_regex(const std::string& pattern,
                                                    const std::string& text);

// ---- Next.js / Nuxt ----

// Python: _search_nextjs_v13_data. Returns the flight-data dict (possibly
// empty). Throws ExtractorError when fatal and nothing usable is found;
// Python raises only via _parse_json with fatal=True on malformed segments.
Value search_nextjs_v13_data(const std::string& webpage,
                             const std::optional<std::string>& video_id = std::nullopt,
                             bool fatal = true, WarnFn2 warn = nullptr);
// Python: _search_nuxt_data (traverse defaults to ('data', 0)).
Value search_nuxt_data(const std::string& webpage,
                       const std::optional<std::string>& video_id = std::nullopt,
                       const std::string& context_name = "__NUXT__",
                       bool fatal = true, WarnFn2 warn = nullptr);
// Python: _resolve_nuxt_array.
Value resolve_nuxt_array(const Value& array,
                         const std::optional<std::string>& video_id = std::nullopt,
                         bool fatal = true,
                         const std::optional<Value>& def = std::nullopt,
                         WarnFn2 warn = nullptr);
// Python: _search_nuxt_json.
Value search_nuxt_json(const std::string& webpage,
                       const std::optional<std::string>& video_id = std::nullopt,
                       bool fatal = true,
                       const std::optional<Value>& def = std::nullopt,
                       WarnFn2 warn = nullptr);

// ---- Playlist / extractor args ----

// Python: _yes_playlist. params is the downloader params dict
// (get_param('noplaylist')). smuggled_data is the smuggled-data dict
// (may hold 'force_noplaylist').
bool yes_playlist(const Value& params,
                  const std::optional<std::string>& playlist_id,
                  const std::optional<std::string>& video_id,
                  const Value& smuggled_data = Value(),
                  const std::string& playlist_label = "playlist",
                  const std::string& video_label = "video",
                  ScreenFn screen = nullptr);
// Python: _configuration_arg. Returns [] when absent and no default given.
// `def` is returned as-is when absent and provided.
std::vector<std::string> configuration_arg(
    const Value& params, const std::string& key, const std::string& ie_key,
    const std::optional<std::vector<std::string>>& def = std::nullopt,
    bool casesense = false);

// ---- JWPlayer ----

// Manifest extraction callbacks used by _parse_jwplayer_formats: each takes
// (url, video_id, id) and returns (formats, subtitles). When a callback is
// empty the corresponding sources are skipped (Python would call the
// extractor with fatal=False and get []).
struct ManifestExtractors {
    std::function<std::pair<std::vector<Value>, Value>(
        const std::string&, const std::optional<std::string>&, const std::optional<std::string>&)> m3u8;
    std::function<std::pair<std::vector<Value>, Value>(
        const std::string&, const std::optional<std::string>&, const std::optional<std::string>&)> mpd;
    std::function<std::pair<std::vector<Value>, Value>(
        const std::string&, const std::optional<std::string>&, const std::optional<std::string>&)> smil;
};

// Python: _find_jwplayer_data / _extract_jwplayer_data /
// _parse_jwplayer_data / _parse_jwplayer_formats. parse_jwplayer_data
// returns a single entry dict, or a playlist_result when the playlist has
// more than one item (an empty array when the data is not a dict).
Value find_jwplayer_data(const std::string& webpage,
                         const std::optional<std::string>& video_id = std::nullopt,
                         WarnFn2 warn = nullptr);
Value extract_jwplayer_data(const std::string& webpage,
                            const std::optional<std::string>& video_id = std::nullopt,
                            bool require_title = true,
                            const std::optional<std::string>& m3u8_id = std::nullopt,
                            const std::optional<std::string>& mpd_id = std::nullopt,
                            const std::optional<std::string>& base_url = std::nullopt,
                            const ManifestExtractors& manifests = {},
                            WarnFn2 warn = nullptr);
Value parse_jwplayer_data(const Value& jwplayer_data,
                          const std::optional<std::string>& video_id = std::nullopt,
                          bool require_title = true,
                          const std::optional<std::string>& m3u8_id = std::nullopt,
                          const std::optional<std::string>& mpd_id = std::nullopt,
                          const std::optional<std::string>& base_url = std::nullopt,
                          const ManifestExtractors& manifests = {},
                          WarnFn2 warn = nullptr);

// ---- m3u8 (HLS) ----

struct M3u8Opts {
    std::optional<std::string> ext;
    std::string entry_protocol = "m3u8_native";
    std::optional<double> preference;
    std::optional<double> quality;
    std::optional<std::string> m3u8_id;
    bool live = false;
    bool fatal = true;
    // Python: get_param('hls_split_discontinuity'). When true, playlist
    // indices come from counting #EXT-X-DISCONTINUITY lines in the
    // (sub-)manifest; that needs a fetcher, so indices are computed by
    // parse_m3u8_formats_and_subtitles only when split_discontinuity is
    // false, and extract_m3u8_formats_and_subtitles passes the fetcher in.
    bool hls_split_discontinuity = false;
};

// Python: _parse_m3u8_formats_and_subtitles (pure part, no fetching).
// Returns {formats, subtitles}. `split_indices` overrides the
// _extract_m3u8_playlist_indices computation for a sub-manifest URL:
// when non-null it is called with the manifest URL and must return the
// index list (used by the fetcher wrapper for hls_split_discontinuity).
std::pair<std::vector<Value>, Value> parse_m3u8_formats_and_subtitles(
    const std::string& m3u8_doc,
    const std::optional<std::string>& m3u8_url = std::nullopt,
    const M3u8Opts& opts = {},
    const std::function<std::vector<std::optional<long long>>(const std::string&)>& split_indices = nullptr,
    WarnFn2 warn = nullptr);
// Python: _extract_m3u8_formats_and_subtitles (fetches the manifest).
std::pair<std::vector<Value>, Value> extract_m3u8_formats_and_subtitles(
    const WebpageFetcher& fetch, const std::string& m3u8_url,
    const std::optional<std::string>& video_id = std::nullopt,
    const M3u8Opts& opts = {}, const std::optional<std::string>& errnote = std::nullopt,
    const std::optional<std::string>& data = std::nullopt,
    const std::map<std::string, std::string>& headers = {},
    const std::map<std::string, std::string>& query = {},
    WarnFn2 warn = nullptr);
// Python: _extract_m3u8_formats (subtitles are dropped with a warning).
std::vector<Value> extract_m3u8_formats(
    const WebpageFetcher& fetch, const std::string& m3u8_url,
    const std::optional<std::string>& video_id = std::nullopt,
    const M3u8Opts& opts = {}, const std::optional<std::string>& errnote = std::nullopt,
    const std::optional<std::string>& data = std::nullopt,
    const std::map<std::string, std::string>& headers = {},
    const std::map<std::string, std::string>& query = {},
    WarnFn2 warn = nullptr);
// Python: _parse_m3u8_vod_duration (pure part).
std::optional<double> parse_m3u8_vod_duration(
    const std::string& m3u8_doc, const std::optional<std::string>& video_id = std::nullopt,
    WarnFn2 warn = nullptr);

}  // namespace ytdlp
