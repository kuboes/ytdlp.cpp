// URL / MIME / codec helpers from yt_dlp/utils/_utils.py and
// yt_dlp/utils/networking.py (pure parts; remove_dot_segments,
// escape_rfc3986 and normalize_url already live in utils_networking).
#pragma once
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#include "infodict.hpp"
#include "utils_networking.hpp"

namespace ytdlp {

// ---- percent-encoding (urllib.parse) ----
std::string url_quote(const std::string& s, const std::string& safe = "/");
std::string url_quote_plus(const std::string& s, const std::string& safe = "");
std::string url_unquote(const std::string& s);
std::string url_unquote_plus(const std::string& s);
// urlencode with doseq=True; pairs are (key, values...).
std::string url_encode(const std::vector<std::pair<std::string, std::vector<std::string>>>& params);

// Ordered query params (parse_qs result).
struct QueryParams {
    std::vector<std::pair<std::string, std::vector<std::string>>> items;
    const std::vector<std::string>* get(const std::string& key) const;
    void set(const std::string& key, std::vector<std::string> values);  // replace or append
    void erase(const std::string& key);
};
QueryParams parse_qs(const std::string& url, bool keep_blank_values = false);
std::string urlencode_query(const QueryParams& q);

std::optional<std::string> sanitize_url(const std::string& url, const std::string& scheme = "http");
// Returns {url-without-credentials, "Basic <b64>"} or {url, nullopt}.
std::pair<std::string, std::optional<std::string>> extract_basic_auth(const std::string& url);
std::optional<std::string> get_domain(const std::string& url);
std::string url_basename(const std::string& url);
std::string base_url(const std::string& url);  // throws if no match
std::optional<std::string> urljoin(const std::string& base, const std::string& path);
std::optional<std::string> urljoin_opt(const std::optional<std::string>& base,
                                       const std::optional<std::string>& path);

std::optional<std::string> determine_ext(const std::string& url,
                                         std::optional<std::string> default_ext = std::string("unknown_video"));
// utils/_utils.py determine_protocol: explicit 'protocol' wins; rtmp
// prefix, m3u8 (live -> 'm3u8', else 'm3u8_native'), f4m, else URL scheme.
std::string determine_protocol(const Value& info_dict);
// smuggle/unsmuggle: data is a JSON Value (object).
std::string smuggle_url(const std::string& url, const Value& data);
std::pair<std::string, std::optional<Value>> unsmuggle_url(const std::string& smug_url,
                                                           std::optional<Value> def = std::nullopt);

std::vector<uint8_t> urlencode_postdata(const std::vector<std::pair<std::string, std::vector<std::string>>>& params);
// query_update: key -> list of values (empty list removes the key).
std::string update_url_query(const std::string& url,
                             const std::map<std::string, std::vector<std::string>>& query_update);
// Returns {body, content_type}; throws std::invalid_argument on boundary overlap.
std::pair<std::vector<uint8_t>, std::string> multipart_encode(
    const std::vector<std::pair<std::string, std::vector<uint8_t>>>& data,
    const std::string& boundary = "");
std::vector<std::string> read_batch_urls(const std::vector<std::string>& lines);

std::optional<std::string> mimetype2ext(const std::optional<std::string>& mt,
                                        std::optional<std::string> def = std::nullopt);
std::optional<std::string> ext2mimetype(const std::string& ext_or_url);

struct ParseCodecsResult {
    bool present = false;  // any of vcodec/acodec/scodec found
    std::optional<std::string> vcodec, acodec, scodec, dynamic_range;
    // Fallback for exactly two unknown codecs: {vcodec, acodec} without
    // 'none' defaults or dynamic_range.
    bool two_unknown = false;
};
ParseCodecsResult parse_codecs(const std::string& codecs_str);
std::string get_compatible_ext(const std::vector<std::optional<std::string>>& vcodecs,
                               const std::vector<std::optional<std::string>>& acodecs,
                               const std::vector<std::string>& vexts,
                               const std::vector<std::string>& aexts,
                               const std::vector<std::string>& preferences = {});

// Content-Disposition header value -> filename (nullopt if none).
std::optional<std::string> disposition_filename(const std::optional<std::string>& header_value);
std::optional<std::string> urlhandle_detect_ext(const HTTPHeaderDict& headers,
                                                std::optional<std::string> def = std::nullopt);
std::string encode_data_uri(const std::vector<uint8_t>& data, const std::string& mime_type);
bool is_html(const std::vector<uint8_t>& first_bytes);
bool age_restricted(std::optional<int> content_limit, std::optional<int> age_limit);
std::string iri_to_uri(const std::string& iri,
                       const std::vector<std::string>& allowed_schemes = {"http", "https"});
std::string clean_podcast_url(const std::string& url);

}  // namespace ytdlp
