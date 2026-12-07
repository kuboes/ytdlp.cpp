// Numeric / parsing helpers from yt_dlp/utils/_utils.py:
// int_or_none / float_or_none / str_or_none / bool_or_none / strip_or_none /
// url_or_none / str_to_int / parse_duration / parse_bytes / parse_filesize /
// parse_count / parse_resolution / parse_bitrate / parse_age_limit /
// format_decimal_suffix / format_bytes / lookup_unit_table /
// parse_dfxp_time_expr / srt+ass timecodes / dfxp2srt / frange /
// ohdave_rsa_encrypt / pkcs1pad / jwt_encode / jwt_decode_hs256.
#pragma once
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>
#include "infodict.hpp"

namespace ytdlp {

std::optional<long long> int_or_none(const Value& v, double scale = 1, std::optional<long long> def = std::nullopt,
                                     int base = 0);
std::optional<double> float_or_none(const Value& v, double scale = 1, double invscale = 1,
                                    std::optional<double> def = std::nullopt);
std::optional<std::string> str_or_none(const Value& v, const std::optional<std::string>& def = std::nullopt);
std::optional<bool> bool_or_none(const Value& v);
std::optional<std::string> strip_or_none(const Value& v);
std::optional<std::string> url_or_none(const std::string& url);
std::optional<long long> str_to_int(const std::string& s);
std::optional<long long> str_to_int(const Value& v);
std::optional<double> parse_duration(const std::string& s);
std::optional<double> parse_duration(const Value& v);
std::optional<long long> lookup_unit_table(const std::map<std::string, double>& unit_table,
                                           const std::string& s, bool strict = false);
std::optional<long long> parse_bytes(const std::string& s);
std::optional<long long> parse_filesize(const std::string& s);
std::optional<long long> parse_count(const std::string& s);
std::map<std::string, long long> parse_resolution(const std::string& s, bool lenient = false, bool parse_fps = false);
std::optional<long long> parse_bitrate(const std::string& s);
std::optional<int> parse_age_limit(const Value& v);
std::optional<std::string> format_decimal_suffix(double num, const std::string& fmt = "%d%s", double factor = 1000);
std::string format_bytes(double bytes);
std::optional<double> parse_dfxp_time_expr(const std::string& time_expr);
std::string srt_subtitles_timecode(double seconds);
std::string ass_subtitles_timecode(double seconds);
std::string dfxp2srt(const std::string& dfxp_data);
std::vector<double> frange(double start = 0, std::optional<double> stop = std::nullopt, double step = 1);
std::string ohdave_rsa_encrypt(const std::vector<uint8_t>& data, const std::string& exponent_dec,
                               const std::string& modulus_dec);
std::vector<int> pkcs1pad(const std::vector<int>& data, int length);
std::string jwt_encode(const Value& payload, const std::string& key, const std::string& alg = "HS256",
                       const Value& headers = Value());
Value jwt_decode_hs256(const std::string& jwt);

}  // namespace ytdlp
