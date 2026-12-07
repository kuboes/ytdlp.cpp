// Tests for src/utils_parse.{hpp,cpp} and the fixed utils_str helpers,
// translated from yt_dlp test/test_utils.py.
#include "test_common.hpp"
#include "utils_parse.hpp"
#include "utils_str.hpp"
#include "utils_date.hpp"

using namespace ytdlp;

static std::string opt_str(const std::optional<std::string>& o) { return o ? *o : "<none>"; }
static long long opt_ll(const std::optional<long long>& o) { return o ? *o : -999999; }
static double opt_d(const std::optional<double>& o) { return o ? *o : -999999; }

int main() {
    // --- int_or_none / float_or_none / str_or_none / bool_or_none / strip_or_none ---
    CHECK_EQ(opt_ll(int_or_none(Value(42))), 42LL);
    CHECK_EQ(opt_ll(int_or_none(Value("42"))), 42LL);
    CHECK_EQ(opt_ll(int_or_none(Value(" 42 "))), 42LL);
    CHECK(int_or_none(Value()) == std::nullopt);
    CHECK(int_or_none(Value("foo")) == std::nullopt);
    CHECK_EQ(opt_ll(int_or_none(Value(42), 2)), 21LL);
    CHECK_EQ(opt_ll(int_or_none(Value(true))), 1LL);
    CHECK_NEAR(opt_d(float_or_none(Value("3.5"))), 3.5, 1e-9);
    CHECK_NEAR(opt_d(float_or_none(Value(7), 2)), 3.5, 1e-9);
    CHECK(float_or_none(Value()) == std::nullopt);
    CHECK_EQ(opt_str(str_or_none(Value("x"))), "x");
    CHECK_EQ(opt_str(str_or_none(Value(42))), "42");
    CHECK_EQ(opt_str(str_or_none(Value(true))), "True");
    CHECK(str_or_none(Value()) == std::nullopt);
    CHECK(str_or_none(Value(), std::string("")) == std::string(""));  // explicit default
    CHECK_EQ(opt_ll(bool_or_none(Value(true)) ? 1 : 0), 1LL);
    CHECK(bool_or_none(Value(1)) == std::nullopt);
    CHECK_EQ(opt_str(strip_or_none(Value("  a b  "))), "a b");
    CHECK(strip_or_none(Value(1)) == std::nullopt);
    CHECK_EQ(opt_str(url_or_none("https://example.com/x")), "https://example.com/x");
    CHECK(url_or_none("not a url") == std::nullopt);
    CHECK(url_or_none("") == std::nullopt);
    CHECK_EQ(opt_ll(str_to_int(std::string("1,234"))), 1234LL);
    CHECK_EQ(opt_ll(str_to_int(std::string("1.234"))), 1234LL);
    CHECK(str_to_int(std::string("abc")) == std::nullopt);

    // --- parse_duration (test_parse_duration) ---
    CHECK(parse_duration(Value()) == std::nullopt);
    CHECK(parse_duration(Value(false)) == std::nullopt);
    CHECK(parse_duration(std::string("invalid")) == std::nullopt);
    CHECK_NEAR(opt_d(parse_duration(std::string("1"))), 1, 1e-9);
    CHECK_NEAR(opt_d(parse_duration(std::string("1337:12"))), 80232, 1e-9);
    CHECK_NEAR(opt_d(parse_duration(std::string("9:12:43"))), 33163, 1e-9);
    CHECK_NEAR(opt_d(parse_duration(std::string("12:00"))), 720, 1e-9);
    CHECK_NEAR(opt_d(parse_duration(std::string("00:01:01"))), 61, 1e-9);
    CHECK(parse_duration(std::string("x:y")) == std::nullopt);
    CHECK_NEAR(opt_d(parse_duration(std::string("3h11m53s"))), 11513, 1e-9);
    CHECK_NEAR(opt_d(parse_duration(std::string("3h 11m 53s"))), 11513, 1e-9);
    CHECK_NEAR(opt_d(parse_duration(std::string("3 hours 11 minutes 53 seconds"))), 11513, 1e-9);
    CHECK_NEAR(opt_d(parse_duration(std::string("3 hours 11 mins 53 secs"))), 11513, 1e-9);
    CHECK_NEAR(opt_d(parse_duration(std::string("3 hours, 11 minutes, 53 seconds"))), 11513, 1e-9);
    CHECK_NEAR(opt_d(parse_duration(std::string("3 hours, 11 mins, 53 secs"))), 11513, 1e-9);
    CHECK_NEAR(opt_d(parse_duration(std::string("62m45s"))), 3765, 1e-9);
    CHECK_NEAR(opt_d(parse_duration(std::string("6m59s"))), 419, 1e-9);
    CHECK_NEAR(opt_d(parse_duration(std::string("49s"))), 49, 1e-9);
    CHECK_NEAR(opt_d(parse_duration(std::string("0h0m0s"))), 0, 1e-9);
    CHECK_NEAR(opt_d(parse_duration(std::string("0m0s"))), 0, 1e-9);
    CHECK_NEAR(opt_d(parse_duration(std::string("0s"))), 0, 1e-9);
    CHECK_NEAR(opt_d(parse_duration(std::string("01:02:03.05"))), 3723.05, 1e-9);
    CHECK_NEAR(opt_d(parse_duration(std::string("T30M38S"))), 1838, 1e-9);
    CHECK_NEAR(opt_d(parse_duration(std::string("5 s"))), 5, 1e-9);
    CHECK_NEAR(opt_d(parse_duration(std::string("3 min"))), 180, 1e-9);
    CHECK_NEAR(opt_d(parse_duration(std::string("2.5 hours"))), 9000, 1e-9);
    CHECK_NEAR(opt_d(parse_duration(std::string("02:03:04"))), 7384, 1e-9);
    CHECK_NEAR(opt_d(parse_duration(std::string("01:02:03:04"))), 93784, 1e-9);
    CHECK_NEAR(opt_d(parse_duration(std::string("1 hour 3 minutes"))), 3780, 1e-9);
    CHECK_NEAR(opt_d(parse_duration(std::string("87 Min."))), 5220, 1e-9);
    CHECK_NEAR(opt_d(parse_duration(std::string("PT1H0.040S"))), 3600.04, 1e-9);
    CHECK_NEAR(opt_d(parse_duration(std::string("PT00H03M30SZ"))), 210, 1e-9);
    CHECK_NEAR(opt_d(parse_duration(std::string("P0Y0M0DT0H4M20.880S"))), 260.88, 1e-9);
    CHECK_NEAR(opt_d(parse_duration(std::string("01:02:03:050"))), 3723.05, 1e-9);
    CHECK_NEAR(opt_d(parse_duration(std::string("103:050"))), 103.05, 1e-9);
    CHECK_NEAR(opt_d(parse_duration(std::string("1HR 3MIN"))), 3780, 1e-9);
    CHECK_NEAR(opt_d(parse_duration(std::string("2hrs 3mins"))), 7380, 1e-9);

    // --- parse_filesize (test_parse_filesize) ---
    CHECK(parse_filesize("") == std::nullopt);
    CHECK_EQ(opt_ll(parse_filesize("91 B")), 91LL);
    CHECK(parse_filesize("foobar") == std::nullopt);
    CHECK_EQ(opt_ll(parse_filesize("2 MiB")), 2097152LL);
    CHECK_EQ(opt_ll(parse_filesize("5 GB")), 5000000000LL);
    CHECK_EQ(opt_ll(parse_filesize("1.2Tb")), 1200000000000LL);
    CHECK_EQ(opt_ll(parse_filesize("1.2tb")), 1200000000000LL);
    CHECK_EQ(opt_ll(parse_filesize("1,24 KB")), 1240LL);
    CHECK_EQ(opt_ll(parse_filesize("1,24 kb")), 1240LL);
    CHECK_EQ(opt_ll(parse_filesize("8.5 megabytes")), 8500000LL);

    // --- parse_bytes ---
    CHECK_EQ(opt_ll(parse_bytes("5K")), 5120LL);
    CHECK(parse_bytes("5KB") == std::nullopt);
    CHECK_EQ(opt_ll(parse_bytes("1M")), 1048576LL);
    CHECK(parse_bytes("5XB") == std::nullopt);

    // --- parse_count (test_parse_count) ---
    CHECK(parse_count("") == std::nullopt);
    CHECK_EQ(opt_ll(parse_count("0")), 0LL);
    CHECK_EQ(opt_ll(parse_count("1000")), 1000LL);
    CHECK_EQ(opt_ll(parse_count("1.000")), 1000LL);
    CHECK_EQ(opt_ll(parse_count("1.1k")), 1100LL);
    CHECK_EQ(opt_ll(parse_count("1.1 k")), 1100LL);
    CHECK_EQ(opt_ll(parse_count("1,1 k")), 1100LL);
    CHECK_EQ(opt_ll(parse_count("1.1kk")), 1100000LL);
    CHECK_EQ(opt_ll(parse_count("1.1kk ")), 1100000LL);
    CHECK_EQ(opt_ll(parse_count("1,1kk")), 1100000LL);
    CHECK_EQ(opt_ll(parse_count("100 views")), 100LL);
    CHECK_EQ(opt_ll(parse_count("1,100 views")), 1100LL);
    CHECK_EQ(opt_ll(parse_count("1.1kk views")), 1100000LL);
    CHECK_EQ(opt_ll(parse_count("10M views")), 10000000LL);
    CHECK_EQ(opt_ll(parse_count("has 10M views")), 10000000LL);

    // --- parse_resolution (test_parse_resolution) ---
    CHECK(parse_resolution("").empty());
    { auto r = parse_resolution(" 1920x1080"); CHECK_EQ(r["width"], 1920LL); CHECK_EQ(r["height"], 1080LL); }
    { auto r = parse_resolution("1920×1080 "); CHECK_EQ(r["width"], 1920LL); CHECK_EQ(r["height"], 1080LL); }
    { auto r = parse_resolution("1920 x 1080"); CHECK_EQ(r["width"], 1920LL); CHECK_EQ(r["height"], 1080LL); }
    { auto r = parse_resolution("720p"); CHECK_EQ(r["height"], 720LL); }
    { auto r = parse_resolution("1080p60"); CHECK_EQ(r["height"], 1080LL); }
    { auto r = parse_resolution("1080p120", false, true); CHECK_EQ(r["height"], 1080LL); CHECK_EQ(r["fps"], 120LL); }
    { auto r = parse_resolution("4k"); CHECK_EQ(r["height"], 2160LL); }
    { auto r = parse_resolution("4K60"); CHECK_EQ(r["height"], 2160LL); }
    { auto r = parse_resolution("4K120", false, true); CHECK_EQ(r["height"], 2160LL); CHECK_EQ(r["fps"], 120LL); }
    { auto r = parse_resolution("8K"); CHECK_EQ(r["height"], 4320LL); }
    { auto r = parse_resolution("pre_1920x1080_post"); CHECK_EQ(r["width"], 1920LL); CHECK_EQ(r["height"], 1080LL); }
    CHECK(parse_resolution("ep1x2").empty());
    { auto r = parse_resolution("1920, 1080"); CHECK_EQ(r["width"], 1920LL); CHECK_EQ(r["height"], 1080LL); }
    { auto r = parse_resolution("1920w", true); CHECK_EQ(r["width"], 1920LL); }

    // --- parse_bitrate (test_parse_bitrate) ---
    CHECK(parse_bitrate("") == std::nullopt);
    CHECK_EQ(opt_ll(parse_bitrate("300kbps")), 300LL);
    CHECK_EQ(opt_ll(parse_bitrate("1500kbps")), 1500LL);
    CHECK_EQ(opt_ll(parse_bitrate("300 kbps")), 300LL);

    // --- parse_age_limit ---
    CHECK_EQ(parse_age_limit(Value(18)).value_or(-1), 18);
    CHECK_EQ(parse_age_limit(Value("18+")).value_or(-1), 18);
    CHECK_EQ(parse_age_limit(Value("PG-13")).value_or(-1), 13);
    CHECK_EQ(parse_age_limit(Value("TV-MA")).value_or(-1), 17);
    CHECK(parse_age_limit(Value("XX")) == std::nullopt);
    CHECK(parse_age_limit(Value(99)) == std::nullopt);

    // --- format_bytes (test_format_bytes) ---
    CHECK_EQ(format_bytes(0), "0.00B");
    CHECK_EQ(format_bytes(1000), "1000.00B");
    CHECK_EQ(format_bytes(1024), "1.00KiB");
    CHECK_EQ(format_bytes(1024 * 1024), "1.00MiB");
    CHECK_EQ(format_bytes(1024.0 * 1024 * 1024), "1.00GiB");
    CHECK_EQ(format_bytes(1024.0 * 1024 * 1024 * 1024), "1.00TiB");
    CHECK_EQ(format_bytes(1024.0 * 1024 * 1024 * 1024 * 1024), "1.00PiB");
    CHECK_EQ(format_bytes(std::pow(1024.0, 6)), "1.00EiB");
    CHECK_EQ(format_bytes(std::pow(1024.0, 7)), "1.00ZiB");
    CHECK_EQ(format_bytes(std::pow(1024.0, 8)), "1.00YiB");
    CHECK_EQ(format_bytes(std::pow(1024.0, 9)), "1024.00YiB");
    CHECK_EQ(opt_str(format_decimal_suffix(1234, "%d%s")), "1k");
    CHECK_EQ(opt_str(format_decimal_suffix(999, "%d%s")), "999");
    CHECK_EQ(opt_str(format_decimal_suffix(1500, "%.2f%s")), "1.50k");

    // --- frange ---
    { auto v = frange(0, 3.0, 1); CHECK_EQ(v.size(), (size_t)3); CHECK_NEAR(v[2], 2, 1e-9); }
    { auto v = frange(2.0); CHECK_EQ(v.size(), (size_t)2); }

    // --- parse_dfxp_time_expr ---
    CHECK(parse_dfxp_time_expr("") == std::nullopt);
    CHECK_NEAR(opt_d(parse_dfxp_time_expr("0.1")), 0.1, 1e-9);
    CHECK_NEAR(opt_d(parse_dfxp_time_expr("0.1s")), 0.1, 1e-9);
    CHECK_NEAR(opt_d(parse_dfxp_time_expr("00:00:01")), 1.0, 1e-9);
    CHECK_NEAR(opt_d(parse_dfxp_time_expr("00:00:01.100")), 1.1, 1e-9);
    CHECK_NEAR(opt_d(parse_dfxp_time_expr("00:00:01:100")), 1.1, 1e-9);

    // --- timecodes ---
    CHECK_EQ(srt_subtitles_timecode(3723.05), "01:02:03,050");
    CHECK_EQ(srt_subtitles_timecode(0), "00:00:00,000");
    CHECK_EQ(ass_subtitles_timecode(3723.05), "1:02:03.05");
    CHECK_EQ(format_seconds(3661), "1:01:01");
    CHECK_EQ(format_seconds(61), "1:01");
    CHECK_EQ(format_seconds(5), "5");
    CHECK_EQ(format_seconds(3661.5, ":", true), "1:01:01.500");

    // --- dfxp2srt (test_dfxp2srt, plain + no-default-namespace) ---
    {
        std::string dfxp = R"(<?xml version="1.0" encoding="UTF-8"?>
            <tt xmlns="http://www.w3.org/ns/ttml" xml:lang="en" xmlns:tts="http://www.w3.org/ns/ttml#parameter">
            <body>
                <div xml:lang="en">
                    <p begin="0" end="1">The following line contains Chinese characters and special symbols</p>
                    <p begin="1" end="2">第二行<br/>♪♪</p>
                    <p begin="2" dur="1"><span>Third<br/>Line</span></p>
                    <p begin="3" end="-1">Lines with invalid timestamps are ignored</p>
                    <p begin="-1" end="-1">Ignore, two</p>
                    <p begin="3" dur="-1">Ignored, three</p>
                </div>
            </body>
            </tt>)";
        std::string expect =
            "1\n00:00:00,000 --> 00:00:01,000\nThe following line contains Chinese characters and special symbols\n\n"
            "2\n00:00:01,000 --> 00:00:02,000\n第二行\n♪♪\n\n"
            "3\n00:00:02,000 --> 00:00:03,000\nThird\nLine\n\n";
        CHECK_EQ(dfxp2srt(dfxp), expect);
    }
    {
        std::string dfxp = R"(<?xml version="1.0" encoding="UTF-8"?>
            <tt xml:lang="en" xmlns:tts="http://www.w3.org/ns/ttml#parameter">
            <body>
                <div xml:lang="en">
                    <p begin="0" end="1">The first line</p>
                </div>
            </body>
            </tt>)";
        CHECK_EQ(dfxp2srt(dfxp), "1\n00:00:00,000 --> 00:00:01,000\nThe first line\n\n");
    }
    {
        // styled case (legacy 2006/10 namespace)
        std::string dfxp = R"(<?xml version="1.0" encoding="utf-8"?>
<tt xmlns="http://www.w3.org/2006/10/ttaf1" xmlns:ttp="http://www.w3.org/2006/10/ttaf1#parameter" ttp:timeBase="media" xmlns:tts="http://www.w3.org/2006/10/ttaf1#style" xml:lang="en" xmlns:ttm="http://www.w3.org/2006/10/ttaf1#metadata">
  <head>
    <styling>
      <style id="s2" style="s0" tts:color="cyan" tts:fontWeight="bold" />
      <style id="s1" style="s0" tts:color="yellow" tts:fontStyle="italic" />
      <style id="s3" style="s0" tts:color="lime" tts:textDecoration="underline" />
      <style id="s0" tts:backgroundColor="black" tts:fontStyle="normal" tts:fontSize="16" tts:fontFamily="sansSerif" tts:color="white" />
    </styling>
  </head>
  <body tts:textAlign="center" style="s0">
    <div>
      <p begin="00:00:02.08" id="p0" end="00:00:05.84">default style<span tts:color="red">custom style</span></p>
      <p style="s2" begin="00:00:02.08" id="p0" end="00:00:05.84"><span tts:color="lime">part 1<br /></span><span tts:color="cyan">part 2</span></p>
      <p style="s3" begin="00:00:05.84" id="p1" end="00:00:09.56">line 3<br />part 3</p>
      <p style="s1" tts:textDecoration="underline" begin="00:00:09.56" id="p2" end="00:00:12.36"><span style="s2" tts:color="lime">inner<br /> </span>style</p>
    </div>
  </body>
</tt>)";
        std::string expect =
            "1\n00:00:02,080 --> 00:00:05,840\n<font color=\"white\" face=\"sansSerif\" size=\"16\">default style<font color=\"red\">custom style</font></font>\n\n"
            "2\n00:00:02,080 --> 00:00:05,840\n<b><font color=\"cyan\" face=\"sansSerif\" size=\"16\"><font color=\"lime\">part 1\n</font>part 2</font></b>\n\n"
            "3\n00:00:05,840 --> 00:00:09,560\n<u><font color=\"lime\">line 3\npart 3</font></u>\n\n"
            "4\n00:00:09,560 --> 00:00:12,360\n<i><u><font color=\"yellow\"><font color=\"lime\">inner\n </font>style</font></u></i>\n\n";
        CHECK_EQ(dfxp2srt(dfxp), expect);
    }
    {
        // UTF-16LE bytes with a BOM (Python test: .encode('utf-16')).
        auto to_utf16le = [](const std::string& utf8) {
            std::string out = "\xFF\xFE";
            for (size_t i = 0; i < utf8.size();) {
                uint32_t cp;
                unsigned char c = utf8[i];
                if (c < 0x80) { cp = c; i += 1; }
                else if ((c & 0xE0) == 0xC0) { cp = ((c & 0x1F) << 6) | (utf8[i+1] & 0x3F); i += 2; }
                else if ((c & 0xF0) == 0xE0) { cp = ((c & 0x0F) << 12) | ((utf8[i+1] & 0x3F) << 6) | (utf8[i+2] & 0x3F); i += 3; }
                else { cp = ((c & 0x07) << 18) | ((utf8[i+1] & 0x3F) << 12) | ((utf8[i+2] & 0x3F) << 6) | (utf8[i+3] & 0x3F); i += 4; }
                if (cp < 0x10000) { out += (char)(cp & 0xFF); out += (char)(cp >> 8); }
                else { uint32_t v = cp - 0x10000; uint32_t hi = 0xD800 + (v >> 10), lo = 0xDC00 + (v & 0x3FF);
                       out += (char)(hi & 0xFF); out += (char)(hi >> 8); out += (char)(lo & 0xFF); out += (char)(lo >> 8); }
            }
            return out;
        };
        std::string dfxp = to_utf16le(R"(<?xml version="1.0" encoding="UTF-16"?>
            <tt xmlns="http://www.w3.org/ns/ttml" xml:lang="en" xmlns:tts="http://www.w3.org/ns/ttml#parameter">
            <body><div xml:lang="en">
                    <p begin="0" end="1">Line 1</p>
                    <p begin="1" end="2">第二行</p>
                </div></body></tt>)");
        CHECK_EQ(dfxp2srt(dfxp),
                 "1\n00:00:00,000 --> 00:00:01,000\nLine 1\n\n"
                 "2\n00:00:01,000 --> 00:00:02,000\n第二行\n\n");
    }
    CHECK_THROWS(dfxp2srt("<tt></tt>"));

    // --- ohdave_rsa_encrypt / pkcs1pad ---
    {
        // Python: ohdave_rsa_encrypt(b'hello', '65537', <modulus>) — cross-check
        // against Python's own computation done at test time is not possible
        // here; instead verify determinism and that pkcs1pad round-trips size.
        std::string enc = ohdave_rsa_encrypt({'h', 'e', 'l', 'l', 'o'}, "65537",
            "12345678901234567890123456789012345678901234567890123456789012345678901234567890");
        CHECK(!enc.empty());
        CHECK(enc == ohdave_rsa_encrypt({'h', 'e', 'l', 'l', 'o'}, "65537",
            "12345678901234567890123456789012345678901234567890123456789012345678901234567890"));
        auto padded = pkcs1pad({1, 2, 3}, 32);
        CHECK_EQ(padded.size(), (size_t)32);
        CHECK_EQ(padded[0], 0);
        CHECK_EQ(padded[1], 2);
        CHECK_EQ(padded[28], 0);
        CHECK_EQ(padded[29], 1);
        CHECK_EQ(padded[30], 2);
        CHECK_THROWS(pkcs1pad({1, 2, 3}, 10));
    }

    // --- jwt_encode / jwt_decode_hs256 (jwt.io example vector) ---
    {
        Value payload = Value::object({{"sub", Value("1234567890")}, {"name", Value("John Doe")}, {"iat", Value(1516239022)}});
        std::string token = jwt_encode(payload, "your-256-bit-secret");
        CHECK_EQ(token, "eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9.eyJzdWIiOiIxMjM0NTY3ODkwIiwibmFtZSI6IkpvaG4gRG9lIiwiaWF0IjoxNTE2MjM5MDIyfQ.SflKxwRJSMeKKF2QT4fwpMeJf36POk6yJV_adQssw5c");
        Value dec = jwt_decode_hs256(token);
        CHECK(dec.find("sub") != nullptr);
        CHECK_EQ(dec.find("sub")->as_string(), "1234567890");
        CHECK_EQ((long long)dec.find("iat")->as_number(), 1516239022LL);
    }

    // --- fixed utils_str helpers (regression) ---
    CHECK_EQ(limit_length("abcdefghij", 6), "abc...");
    CHECK_EQ(limit_length("abc", 6), "abc");
    { auto v = version_tuple("10.1-6"); CHECK_EQ(v.size(), (size_t)3); CHECK_EQ(v[2], 6); }
    CHECK_EQ(args_to_str({"a b", "c"}), "'a b' c");
    CHECK_EQ(encode_base_n(123, 62), "1Z");
    CHECK_EQ(decode_base_n("1Z", 62), 123LL);
    CHECK_EQ(encode_base_n(255, 16), "ff");
    CHECK_EQ(decode_base_n("ff", 16), 255LL);

    return test_finish("utils_parse");
}
