// String helpers from yt_dlp/utils/_utils.py: js_to_json, strip_jsonp,
// truncate_string, remove_quotes/start/end, uppercase/lowercase_escape,
// limit_length, version_tuple, is_outdated_version, args_to_str,
// error_to_str, encode_compat_str, qualities, parse_m3u8_attributes,
// encode/decode_base_n, caesar, rot47, urshift, decode_packed_codes.
#pragma once
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace ytdlp {

std::string js_to_json(const std::string& code, const std::map<std::string, std::string>& vars = {},
                       bool strict = false);
std::string strip_jsonp(const std::string& code);
std::string truncate_string(const std::string& s, size_t left, size_t right = 0);
std::string remove_quotes(const std::string& s);
std::string remove_start(const std::string& s, const std::string& start);
std::string remove_end(const std::string& s, const std::string& end);
std::string uppercase_escape(const std::string& s);
std::string lowercase_escape(const std::string& s);
std::string limit_length(const std::string& s, size_t length);
std::vector<int> version_tuple(const std::string& v, bool lenient = false);
bool is_outdated_version(const std::string& version, const std::string& limit, bool assume_new = true);
std::string args_to_str(const std::vector<std::string>& args);
// error message of a std::exception (Python error_to_str).
std::string error_to_str(const std::exception& err);
std::string encode_compat_str(const std::string& s);
int qualities_quality(const std::vector<std::string>& quality_ids, const std::string& qid);
std::map<std::string, std::string> parse_m3u8_attributes(const std::string& attrib);
std::string encode_base_n(long long num, int n = 0, const std::string& table = "");
long long decode_base_n(const std::string& s, int n = 0, const std::string& table = "");
std::string caesar(const std::string& s, const std::string& alphabet, int shift);
std::string rot47(const std::string& s);
long long urshift(long long val, int n);
std::optional<std::string> decode_packed_codes(const std::string& code);

}  // namespace ytdlp
