// Port of yt_dlp/utils/networking.py (303 lines).
// Only the pure helpers are ported. The RequestHandler / networking
// backends live in yt_dlp/networking/ (core) and are NOT ported.
// Differences from Python (deliberate):
//  - HTTPHeaderDict keeps insertion order (Python dict order) via an
//    ordered vector; sensitive() returns the original-case pairs.
//    title() is ASCII-only (Python's str.title() is Unicode-aware).
//    Values are stored as raw bytes; Python decodes bytes values as
//    latin-1 and strips Unicode whitespace, here strip() is ASCII.
//  - std_headers is a function returning a fresh dict each call (Python
//    builds it once at import, so the random User-Agent is fixed per
//    process; here it is fresh per call).
//  - clean_proxies(): _parse_proxy() is reimplemented for the scheme
//    only (user/password/hostport are discarded). proxy_bypass() for
//    system settings (macOS/Windows) always returns False on Linux.
//  - select_proxy(): proxies['no'] == None raises AttributeError in
//    Python; here it throws std::invalid_argument. An invalid port in
//    the URL raises ValueError in Python (.port); here invalid_argument.
//  - normalize_url(): urlsplit/urlparse/urlunsplit are reimplemented.
//    IDNA encoding is punycode (RFC 3492) with ASCII-only case folding
//    and no NFKC normalization (Python uses IDNA 2003 nameprep, which
//    also does NFKC + full case folding). Pure-ASCII labels are kept
//    verbatim, exactly like Python's ToASCII fast path. urlsplit's
//    invalid-IPv6 check and _checknetloc (NFKC) are not implemented.
//  - random_user_agent() uses std::mt19937 seeded from random_device.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace ytdlp {

// ---- HTTPHeaderDict (case-insensitive, keeps original casing) ----
class HTTPHeaderDict {
public:
    HTTPHeaderDict() = default;
    explicit HTTPHeaderDict(const std::vector<std::pair<std::string, std::string>>& items);
    explicit HTTPHeaderDict(const std::map<std::string, std::string>& items);

    // Original-case mapping, in insertion order.
    std::vector<std::pair<std::string, std::string>> sensitive() const;
    // Canonical (title-cased) items, in insertion order.
    const std::vector<std::pair<std::string, std::string>>& items() const { return entries_; }

    bool contains(const std::string& key) const;
    std::optional<std::string> get(const std::string& key) const;
    std::string get(const std::string& key, const std::string& default_value) const;
    std::string operator[](const std::string& key) const;  // throws out_of_range
    void set(const std::string& key, const std::string& value);
    void erase(const std::string& key);  // throws out_of_range
    std::optional<std::string> pop(const std::string& key);  // nullopt if missing
    std::string pop(const std::string& key, const std::string& default_value);
    std::pair<std::string, std::string> popitem();  // throws out_of_range if empty
    std::string setdefault(const std::string& key, const std::string& default_value = "");
    void clear();
    HTTPHeaderDict copy() const;
    bool empty() const { return entries_.empty(); }
    size_t size() const { return entries_.size(); }

    void update(const HTTPHeaderDict& other);
    void update(const std::map<std::string, std::string>& other);
    void update(const std::vector<std::pair<std::string, std::string>>& items);

    HTTPHeaderDict operator|(const HTTPHeaderDict& other) const;
    HTTPHeaderDict operator|(const std::map<std::string, std::string>& other) const;
    HTTPHeaderDict& operator|=(const HTTPHeaderDict& other);
    HTTPHeaderDict& operator|=(const std::map<std::string, std::string>& other);

    static std::string title_case(const std::string& key);

private:
    // entries_: canonical key -> value, insertion order.
    // original_keys_: canonical key -> first-seen original spelling.
    std::vector<std::pair<std::string, std::string>> entries_;
    std::vector<std::pair<std::string, std::string>> original_keys_;

    int find(const std::string& canonical) const;
};

HTTPHeaderDict operator|(const std::map<std::string, std::string>& lhs,
                         const HTTPHeaderDict& rhs);

std::string random_user_agent();
HTTPHeaderDict std_headers();

// proxies: key -> url, nullopt means None ('__noproxy__' / no proxy).
void clean_proxies(std::map<std::string, std::optional<std::string>>& proxies,
                   HTTPHeaderDict& headers);
void clean_headers(HTTPHeaderDict& headers);

// urllib.parse.urlparse / urlunsplit equivalent (implemented in
// utils_networking.cpp; shared with utils_url).
struct ParsedUrl {
    std::string scheme, netloc, path, params, query, fragment;
};
ParsedUrl url_parse(const std::string& raw_url);
std::string url_unparse(const ParsedUrl& p);
// IDNA (ToASCII) encoding of a whole netloc, as in normalize_url.
std::string idna_encode_netloc(const std::string& netloc);

std::string remove_dot_segments(const std::string& path);
std::string escape_rfc3986(const std::string& s);
std::string normalize_url(const std::string& url);

// Unified proxy selector. Returns nullopt when no proxy applies.
std::optional<std::string> select_proxy(
    const std::string& url,
    const std::map<std::string, std::optional<std::string>>& proxies);

// Cross-origin redirect check (legacy UrllibRH only).
bool should_strip_sensitive_headers(const std::string& old_url, const std::string& new_url);

// Exposed for tests: urllib.request.proxy_bypass_environment equivalent.
// hostport is "hostname[:port]"; no_proxy is the comma-separated list.
bool proxy_bypass_environment(const std::string& hostport, const std::string& no_proxy);
// Exposed for tests: scheme part of urllib.request._parse_proxy.
// Returns nullopt when the proxy has no scheme; throws std::invalid_argument
// for a "proxy URL with no authority" (e.g. "http:/x").
std::optional<std::string> parse_proxy_scheme(const std::string& proxy);

}  // namespace ytdlp
