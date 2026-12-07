// Manifest parsers from yt_dlp/extractor/common.py (InfoExtractor):
// F4M (_parse_f4m_formats), SMIL (_parse_smil*), MPD/DASH
// (_parse_mpd_periods / _merge_mpd_periods), ISM/Smooth Streaming
// (_parse_ism_formats_and_subtitles), Akamai (_extract_akamai_formats*),
// Wowza (_extract_wowza_formats), and the HTML5 media entries helper
// (_parse_html5_media_entries, which dispatches to m3u8/mpd).
//
// All network access goes through the injected WebpageFetcher in
// ManifestDeps (the same one ExtractContext uses); tests serve canned
// manifests, no real site is contacted. Sub-manifests (an f4m media
// entry pointing at another f4m/m3u8, SMIL entries pointing at
// m3u8/f4m/mpd/ism, ...) are fetched through the same fetcher, with
// fatal=False, like Python.
//
// Deliberate differences from Python:
//  - XML is parsed by src/xml_mini.hpp (no ElementTree port). A
//    malformed manifest behaves like _download_xml_handle with
//    fatal=False (empty result) or fatal=True (ExtractorError).
//  - SMIL: urlhandle_detect_ext (HEAD content-type sniffing) is not
//    done; an entry whose extension cannot be determined from its URL
//    or `ext` attribute is treated as a plain HTTP entry only when it
//    is a valid URL, like Python's http branch, with ext 'flv'.
//    transform_rtmp_url is not supported (no caller in the ported
//    extractors passes one).
//  - MPD: a Representation without @mimeType is skipped (Python raises
//    KeyError). A SegmentTimeline <S> without @d is skipped (Python
//    raises KeyError). $...$ template substitution supports the
//    %d-style formats yt-dlp actually generates (width/zero-pad);
//    exotic %-formats fall back to the raw template text.
//  - ISM: a manifest without a Duration attribute returns empty
//    (Python raises KeyError).
//  - Akamai/Wowza: the manifest-URL rewriting is verbatim; the http
//    fallback in Akamai is skipped when the m3u8 URL does not match
//    the expected REPL_REGEX (Python would raise AttributeError).
#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "extractor_net.hpp"
#include "infodict.hpp"
#include "xml_mini.hpp"

namespace ytdlp {

// Everything the manifest parsers need from the outside world.
struct ManifestDeps {
    WebpageFetcher fetch;
    WarnFn2 warn = nullptr;
    // Python: get_param('dynamic_mpd', True) / 'ignore_no_formats_error'.
    bool dynamic_mpd = true;
    bool ignore_no_formats_error = false;
};

struct ManifestOpts {
    std::optional<double> preference;
    std::optional<double> quality;
    std::optional<std::string> f4m_id;
    std::optional<std::string> m3u8_id;
    std::optional<std::string> mpd_id;
    std::optional<std::string> ism_id;
    bool fatal = true;
    // SMIL only: extra query params for nested f4m URLs (Python:
    // f4m_params, default {'hdcore': '3.2.0', 'plugin':
    // 'flowplayer-3.2.0.1'} when empty).
    std::map<std::string, std::string> f4m_params;
    // HTML5 only.
    std::string m3u8_entry_protocol = "m3u8_native";
    std::map<std::string, std::string> headers;
};

// ---- shared download ----

// Python: _download_xml_handle (fetch + XML parse). Returns the parsed
// document and the final URL, or nullopt when the fetch/parse fails and
// fatal is false. Throws ExtractorError when fatal. When fix_ampersands
// is true, fix_xml_ampersands + strip is applied first (Python: the f4m
// default transform_source).
std::optional<std::pair<XmlNode, std::string>> download_xml_doc(
    const WebpageFetcher& fetch, const std::string& url,
    const std::optional<std::string>& video_id = std::nullopt,
    bool fatal = true, bool fix_ampersands = false);

// ---- F4M ----

std::vector<Value> parse_f4m_formats(const XmlNode& manifest,
                                     const std::string& manifest_url,
                                     const std::optional<std::string>& video_id,
                                     const ManifestDeps& deps,
                                     const ManifestOpts& opts = {});
std::vector<Value> extract_f4m_formats(const WebpageFetcher& fetch,
                                       const std::string& manifest_url,
                                       const std::optional<std::string>& video_id,
                                       const ManifestDeps& deps,
                                       const ManifestOpts& opts = {});

// ---- SMIL ----

std::pair<std::vector<Value>, Value> parse_smil_formats_and_subtitles(
    const XmlNode& smil, const std::string& smil_url,
    const std::optional<std::string>& video_id, const ManifestDeps& deps,
    const ManifestOpts& opts = {});
// Python: _parse_smil (info dict with id/title/description/thumbnails).
Value parse_smil(const XmlNode& smil, const std::string& smil_url,
                 const std::optional<std::string>& video_id,
                 const ManifestDeps& deps, const ManifestOpts& opts = {});
Value parse_smil_subtitles(const XmlNode& smil,
                           const std::optional<std::string>& ns = std::nullopt,
                           const std::string& subtitles_lang = "en");
std::pair<std::vector<Value>, Value> extract_smil_formats_and_subtitles(
    const WebpageFetcher& fetch, const std::string& smil_url,
    const std::optional<std::string>& video_id, const ManifestDeps& deps,
    const ManifestOpts& opts = {});
std::vector<Value> extract_smil_formats(const WebpageFetcher& fetch,
                                        const std::string& smil_url,
                                        const std::optional<std::string>& video_id,
                                        const ManifestDeps& deps,
                                        const ManifestOpts& opts = {});
Value extract_smil_info(const WebpageFetcher& fetch, const std::string& smil_url,
                        const std::optional<std::string>& video_id,
                        const ManifestDeps& deps, const ManifestOpts& opts = {});

// ---- MPD / DASH ----

struct MpdPeriod {
    std::string id;
    std::vector<Value> formats;
    Value subtitles = Value::object({});
};

std::vector<MpdPeriod> parse_mpd_periods(const XmlNode& mpd_doc,
                                         const std::optional<std::string>& mpd_id,
                                         const std::string& mpd_base_url,
                                         const std::optional<std::string>& mpd_url,
                                         const ManifestDeps& deps,
                                         const ManifestOpts& opts = {});
std::pair<std::vector<Value>, Value> merge_mpd_periods(
    const std::vector<MpdPeriod>& periods, WarnFn2 warn = nullptr);
std::pair<std::vector<Value>, Value> parse_mpd_formats_and_subtitles(
    const XmlNode& mpd_doc, const std::optional<std::string>& mpd_id = std::nullopt,
    const std::string& mpd_base_url = "",
    const std::optional<std::string>& mpd_url = std::nullopt,
    const ManifestDeps& deps = {}, const ManifestOpts& opts = {});
std::vector<Value> parse_mpd_formats(
    const XmlNode& mpd_doc, const std::optional<std::string>& mpd_id = std::nullopt,
    const std::string& mpd_base_url = "",
    const std::optional<std::string>& mpd_url = std::nullopt,
    const ManifestDeps& deps = {}, const ManifestOpts& opts = {});
std::vector<MpdPeriod> extract_mpd_periods(const WebpageFetcher& fetch,
                                           const std::string& mpd_url,
                                           const std::optional<std::string>& video_id,
                                           const ManifestDeps& deps,
                                           const ManifestOpts& opts = {});
std::pair<std::vector<Value>, Value> extract_mpd_formats_and_subtitles(
    const WebpageFetcher& fetch, const std::string& mpd_url,
    const std::optional<std::string>& video_id, const ManifestDeps& deps,
    const ManifestOpts& opts = {});
std::vector<Value> extract_mpd_formats(const WebpageFetcher& fetch,
                                       const std::string& mpd_url,
                                       const std::optional<std::string>& video_id,
                                       const ManifestDeps& deps,
                                       const ManifestOpts& opts = {});
// Python: _extract_mpd_vod_duration (fatal=False, None on failure).
std::optional<long long> extract_mpd_vod_duration(
    const WebpageFetcher& fetch, const std::string& mpd_url,
    const std::optional<std::string>& video_id, const ManifestDeps& deps = {});

// ---- ISM / Smooth Streaming ----

std::pair<std::vector<Value>, Value> parse_ism_formats_and_subtitles(
    const XmlNode& ism_doc, const std::string& ism_url,
    const std::optional<std::string>& ism_id = std::nullopt,
    WarnFn2 warn = nullptr);
std::pair<std::vector<Value>, Value> extract_ism_formats_and_subtitles(
    const WebpageFetcher& fetch, const std::string& ism_url,
    const std::optional<std::string>& video_id, const ManifestDeps& deps,
    const ManifestOpts& opts = {});
std::vector<Value> extract_ism_formats(const WebpageFetcher& fetch,
                                       const std::string& ism_url,
                                       const std::optional<std::string>& video_id,
                                       const ManifestDeps& deps,
                                       const ManifestOpts& opts = {});

// ---- Akamai / Wowza ----

std::pair<std::vector<Value>, Value> extract_akamai_formats_and_subtitles(
    const WebpageFetcher& fetch, const std::string& manifest_url,
    const std::optional<std::string>& video_id, const ManifestDeps& deps,
    const std::map<std::string, std::string>& hosts = {},
    const ManifestOpts& opts = {});
std::vector<Value> extract_akamai_formats(
    const WebpageFetcher& fetch, const std::string& manifest_url,
    const std::optional<std::string>& video_id, const ManifestDeps& deps,
    const std::map<std::string, std::string>& hosts = {},
    const ManifestOpts& opts = {});
std::vector<Value> extract_wowza_formats(
    const WebpageFetcher& fetch, const std::string& url,
    const std::optional<std::string>& video_id, const ManifestDeps& deps,
    const std::string& m3u8_entry_protocol = "m3u8_native",
    const std::vector<std::string>& skip_protocols = {});

// ---- HTML5 media entries ----

// Python: _parse_html5_media_entries. Returns one entry per
// <video>/<audio> (incl. amp-/dl8- variants) with formats/subtitles.
// The m3u8/mpd sub-manifests are fetched through deps (fatal=False).
std::vector<Value> parse_html5_media_entries(
    const std::string& base_url, const std::string& webpage,
    const std::optional<std::string>& video_id, const ManifestDeps& deps,
    const ManifestOpts& opts = {});

}  // namespace ytdlp
