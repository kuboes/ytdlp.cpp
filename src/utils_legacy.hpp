// Port of yt_dlp/utils/_legacy.py (269 lines) and
// yt_dlp/utils/_deprecated.py (89 lines): the parts that are portable
// without urllib / Popen / zlib.
//
// NOT ported (urllib- or subprocess-specific, or marked UNUSED):
//  - decode_png (marked UNUSED; needs zlib inflate, not linked)
//  - YoutubeDLHandler / YoutubeDLCookieProcessor / make_HTTPS_handler /
//    YoutubeDLHTTPSHandler (urllib opener machinery)
//  - process_communicate_or_kill (Popen.communicate_or_kill; Popen is
//    not ported), make_socks_conn_class (urllib socket class)
//  - The re-exports (escape_url/normalize_url/std_headers/
//    random_user_agent/HEADRequest/PUTRequest/SUPPORTED_ENCODINGS/
//    HTTPError/network_exceptions/YoutubeDLCookieJar) already live in
//    utils_networking / networking / cookies; load_plugins' namespace
//    argument is a std::map here.
// Differences from Python (deliberate):
//  - bytes_to_long / long_to_bytes use unsigned long long and throw
//    std::overflow_error past 8 bytes (Python ints are unbounded).
//  - jwt_encode_hs256 is NOT jwt_encode: the deprecated one uses
//    standard base64 with padding and json.dumps default separators
//    ('{...}' with spaces), while _utils.jwt_encode uses base64url
//    without padding. Both are kept, with tests pinning each.
//  - platform_name() returns "sysname-release-machine" from uname
//    (Python: platform.platform(), e.g. with glibc version on Linux).
//  - get_subprocess_encoding() returns "UTF-8" (Python returns the
//    filesystem encoding, UTF-8 on this platform).
//  - has_certifi / has_websockets are false: neither library is linked.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "infodict.hpp"
#include "plugins.hpp"
#include "traversal.hpp"

namespace ytdlp {

inline constexpr bool kHasCertifi = false;
inline constexpr bool kHasWebsockets = false;

// ---- _deprecated.py ----
std::vector<int> bytes_to_intlist(const std::vector<uint8_t>& bs);
std::vector<uint8_t> intlist_to_bytes(const std::vector<int>& xs);
// Deprecated JWT: standard base64 (+ padding), json.dumps defaults.
std::string jwt_encode_hs256(const Value& payload, const std::string& key,
                             const Value& headers = Value());
// make_parent_dirs(path) + bool: creates the parent dir of `path`.
bool make_dir(const std::string& path,
              const std::function<void(const std::string&)>& to_screen = nullptr);
int number_of_digits(long long number);
std::string random_uuidv4();
std::string encode_argument(const std::string& s);
unsigned long long bytes_to_long(const std::vector<uint8_t>& s);
std::vector<uint8_t> long_to_bytes(unsigned long long n, int blocksize = 0);

// ---- _legacy.py ----
long long decode_base(const std::string& value, const std::string& digits);
std::string platform_name();
std::string get_subprocess_encoding();
// traverse_obj(dictn, keys, casesense, is_user_input=True,
// traverse_string=True). keys is a single path here.
Value traverse_dict(const Value& dictn, const TravPath& keys, bool casesense = true);
// load_plugins(name, suffix, namespace): loads via PluginSystem (the
// suffix comes from the registered spec) and merges into `ns`.
std::map<std::string, PluginClass> load_plugins(PluginSystem& system, const std::string& name,
                                                const std::string& suffix,
                                                std::map<std::string, PluginClass>& ns);
// No-op: C++ url parsing needs no scheme registration.
void register_socks_protocols();
std::map<std::string, std::string> handle_youtubedl_headers(
    const std::map<std::string, std::string>& headers);
std::string request_to_url(const std::string& url);
std::string encode_filename(const std::string& s, bool for_subprocess = false);
std::string decode_filename(const std::string& b, bool for_subprocess = false);
std::string decode_argument(const std::string& b);
std::optional<std::string> decode_option(const std::optional<std::string>& optval);
std::string error_to_compat_str(const std::exception& err);

}  // namespace ytdlp
