// Tests for utils_misc (yt_dlp/utils/_utils.py misc helpers), translated
// from test/test_utils.py.
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include "test_common.hpp"
#include "utils_errors.hpp"
#include "utils_misc.hpp"

namespace fs = std::filesystem;

using namespace ytdlp;

static Value obj(std::initializer_list<std::pair<std::string, Value>> items) {
    return Value::object(items);
}
static std::vector<Value> nums(std::initializer_list<long long> xs) {
    std::vector<Value> out;
    for (auto x : xs) out.push_back(Value(x));
    return out;
}
static std::vector<long long> to_ll(const std::vector<Value>& vs) {
    std::vector<long long> out;
    for (auto& v : vs) out.push_back((long long)v.as_number());
    return out;
}

static void test_sanitize_filename() {
    CHECK_EQ(sanitize_filename(""), "");
    CHECK_EQ(sanitize_filename("abc"), "abc");
    CHECK_EQ(sanitize_filename("abc_d-e"), "abc_d-e");
    CHECK_EQ(sanitize_filename("123"), "123");
    CHECK_EQ(sanitize_filename("abc/de"), "abc\xe2\xa7\xb8" "de"); // U+29F8
    CHECK(sanitize_filename("abc/de///").find('/') == std::string::npos);
    CHECK_EQ(sanitize_filename("abc/<>\\*|de", false, false), "abc_de");
    CHECK_EQ(sanitize_filename("xxx/<>\\*|", false, false), "xxx");
    CHECK_EQ(sanitize_filename("yes? no", false, false), "yes no");
    CHECK_EQ(sanitize_filename("this: that", false, false), "this - that");
    CHECK_EQ(sanitize_filename("AT&T"), "AT&T");
    CHECK_EQ(sanitize_filename("\xc3\xa4"), "\xc3\xa4"); // ä
    CHECK_EQ(sanitize_filename("\xd0\xba\xd0\xb8\xd1\x80\xd0\xb8\xd0\xbb\xd0\xbb\xd0\xb8\xd1\x86\xd0\xb0"),
             "\xd0\xba\xd0\xb8\xd1\x80\xd0\xb8\xd0\xbb\xd0\xbb\xd0\xb8\xd1\x86\xd0\xb0");
    CHECK_EQ(sanitize_filename("New World record at 0:12:34"), "New World record at 0_12_34");
    CHECK_EQ(sanitize_filename("--gasdgf"), "--gasdgf");
    CHECK_EQ(sanitize_filename("--gasdgf", false, true), "--gasdgf");
    CHECK_EQ(sanitize_filename("--gasdgf", false, false), "_-gasdgf");
    CHECK_EQ(sanitize_filename(".gasdgf"), ".gasdgf");
    CHECK_EQ(sanitize_filename(".gasdgf", false, true), ".gasdgf");
    CHECK_EQ(sanitize_filename(".gasdgf", false, false), "gasdgf");
    std::string forbidden = "\"";
    forbidden += '\0';
    forbidden += "\\/";
    for (char fc : forbidden) {
        std::string r = sanitize_filename(std::string(1, fc));
        for (char fbc : forbidden) CHECK(r.find(fbc) == std::string::npos);
    }
}

static void test_sanitize_filename_restricted() {
    CHECK_EQ(sanitize_filename("abc", true), "abc");
    CHECK_EQ(sanitize_filename("abc_d-e", true), "abc_d-e");
    CHECK_EQ(sanitize_filename("123", true), "123");
    CHECK_EQ(sanitize_filename("abc/de", true), "abc_de");
    CHECK(sanitize_filename("abc/de///", true).find('/') == std::string::npos);
    CHECK_EQ(sanitize_filename("abc/<>\\*|de", true), "abc_de");
    CHECK_EQ(sanitize_filename("xxx/<>\\*|", true), "xxx");
    CHECK_EQ(sanitize_filename("yes? no", true), "yes_no");
    CHECK_EQ(sanitize_filename("this: that", true), "this_-_that");
    CHECK_EQ(sanitize_filename("a\xc3\xa4" "b\xe4\xb8\xad\xe5\x9b\xbd\xe7\x9a\x84" "c", true), "aab_c");
    CHECK(!sanitize_filename("\xc3\xb6", true).empty());
    std::string forbidden = "\"";
    forbidden += '\0';
    forbidden += "\\/&!: '\t\n()[]{}$;`^,#";
    for (char fc : forbidden) {
        std::string r = sanitize_filename(std::string(1, fc), true);
        for (char fbc : forbidden) CHECK(r.find(fbc) == std::string::npos);
    }
    CHECK_EQ(sanitize_filename("\xe5\xa4\xa7\xe5\xa3\xb0\xe5\xb9\xb3 - Song", true), "Song");
    CHECK_EQ(sanitize_filename("\xe6\x80\xbb\xe7\xbb\x9f: Speech", true), "Speech");
    CHECK(!sanitize_filename("-", true).empty());
    CHECK(!sanitize_filename(":", true).empty());
    CHECK_EQ(sanitize_filename("\xc3\x82\xc3\x83\xc3\x84\xc3\x80\xc3\x81\xc3\x85\xc3\x86\xc3\x87"
                               "\xc3\x88\xc3\x89\xc3\x8a\xc3\x8b\xc3\x8c\xc3\x8d\xc3\x8e\xc3\x8f\xc3\x90\xc3\x91"
                               "\xc3\x92\xc3\x93\xc3\x94\xc3\x95\xc3\x96\xc5\x90\xc3\x98\xc5\x92\xc3\x99\xc3\x9a"
                               "\xc3\x9b\xc3\x9c\xc5\xb0\xc3\x9d\xc3\x9e\xc3\x9f\xc3\xa0\xc3\xa1\xc3\xa2\xc3\xa3"
                               "\xc3\xa4\xc3\xa5\xc3\xa6\xc3\xa7\xc3\xa8\xc3\xa9\xc3\xaa\xc3\xab\xc3\xac\xc3\xad"
                               "\xc3\xae\xc3\xaf\xc3\xb0\xc3\xb1\xc3\xb2\xc3\xb3\xc3\xb4\xc3\xb5\xc3\xb6\xc5\x91"
                               "\xc3\xb8\xc5\x93\xc3\xb9\xc3\xba\xc3\xbb\xc3\xbc\xc5\xb1\xc3\xbd\xc3\xbe\xc3\xbf",
                               true),
             "AAAAAAAECEEEEIIIIDNOOOOOOOOEUUUUUYTHssaaaaaaaeceeeeiiiionooooooooeuuuuuythy");
}

static void test_sanitize_ids() {
    CHECK_EQ(sanitize_filename("_n_cd26wFpw", false, true), "_n_cd26wFpw");
    CHECK_EQ(sanitize_filename("_BD_eEpuzXw", false, true), "_BD_eEpuzXw");
    CHECK_EQ(sanitize_filename("N0Y__7-UOdI", false, true), "N0Y__7-UOdI");
}

static void test_sanitize_path() {
    auto sp = [](const std::string& s) { return sanitize_path(s, false, true); };
    CHECK_EQ(sp("abc"), "abc");
    CHECK_EQ(sp("abc/def"), "abc\\def");
    CHECK_EQ(sp("abc\\def"), "abc\\def");
    CHECK_EQ(sp("abc|def"), "abc#def");
    CHECK_EQ(sp("<>:\"|?*"), "#######");
    CHECK_EQ(sp("C:/abc/def"), "C:\\abc\\def");
    CHECK_EQ(sp("C?:/abc/def"), "C##\\abc\\def");
    CHECK_EQ(sp("\\\\?\\UNC\\ComputerName\\abc"), "\\\\?\\UNC\\ComputerName\\abc");
    CHECK_EQ(sp("\\\\?\\UNC/ComputerName/abc"), "\\\\?\\UNC\\ComputerName\\abc");
    CHECK_EQ(sp("\\\\?\\C:\\abc"), "\\\\?\\C:\\abc");
    CHECK_EQ(sp("\\\\?\\C:/abc"), "\\\\?\\C:\\abc");
    CHECK_EQ(sp("\\\\?\\C:\\ab?c\\de:f"), "\\\\?\\C:\\ab#c\\de#f");
    CHECK_EQ(sp("youtube/%(uploader)s/%(autonumber)s-%(title)s-%(upload_date)s.%(ext)s"),
             "youtube\\%(uploader)s\\%(autonumber)s-%(title)s-%(upload_date)s.%(ext)s");
    CHECK_EQ(sp("youtube/TheWreckingYard ./00001-Not bad, Especially for Free! (1987 Yamaha 700)-20141116.mp4.part"),
             "youtube\\TheWreckingYard #\\00001-Not bad, Especially for Free! (1987 Yamaha 700)-20141116.mp4.part");
    CHECK_EQ(sp("abc/def..."), "abc\\def..#");
    CHECK_EQ(sp("abc.../def"), "abc..#\\def");
    CHECK_EQ(sp("abc.../def..."), "abc..#\\def..#");
    CHECK_EQ(sp("C:\\abc:%(title)s.%(ext)s"), "C:\\abc#%(title)s.%(ext)s");
    const std::vector<std::pair<std::string, std::string>> cases = {
        {"C:\\", "C:\\"}, {"../abc", "..\\abc"}, {"../../abc", "..\\..\\abc"},
        {"./abc", "abc"}, {"./../abc", "..\\abc"}, {"\\abc", "\\abc"},
        {"C:abc", "C:abc"}, {"C:abc\\..\\", "C:"}, {"C:abc\\..\\def\\..\\..\\", "C:.."},
        {"C:\\abc\\xyz///..\\def\\", "C:\\abc\\def"}, {"abc/../", "."}, {"./abc/../", "."},
    };
    for (auto& [input, expected] : cases) {
        std::string r = sp(input);
        CHECK_EQ(r, expected);
        CHECK_EQ(sp(r), expected); // idempotent
    }
    // Non-windows: force=false returns the input unchanged.
    CHECK_EQ(sanitize_path("abc/def"), "abc/def");
    CHECK_EQ(sanitize_path("abc/def", false, true), "abc\\def");
}

static void test_expand_path() {
    setenv("yt_dlp_EXPATH_PATH", "expanded", 1);
    CHECK_EQ(expand_path("$yt_dlp_EXPATH_PATH"), "expanded");
    const char* home = "C:\\Documents and Settings\\\xd1\x82\xd0\xb5\xd1\x81\xd1\x82\\Application Data";
    setenv("HOME", home, 1);
    CHECK_EQ(expand_path("$HOME"), home);
    CHECK_EQ(expand_path("~"), home);
    unsetenv("yt_dlp_EXPATH_PATH");
}

static void test_extensions() {
    CHECK_EQ(prepend_extension("abc.ext", "temp"), "abc.temp.ext");
    CHECK_EQ(prepend_extension("abc.ext", "temp", "ext"), "abc.temp.ext");
    CHECK_EQ(prepend_extension("abc.unexpected_ext", "temp", "ext"), "abc.unexpected_ext.temp");
    CHECK_EQ(prepend_extension("abc", "temp"), "abc.temp");
    CHECK_EQ(prepend_extension(".abc", "temp"), ".abc.temp");
    CHECK_EQ(prepend_extension(".abc.ext", "temp"), ".abc.temp.ext");
    CHECK_EQ(prepend_extension("abc.ext", "bin"), "abc.bin.ext");
    const std::vector<std::pair<std::string, std::string>> uncommon = {
        {"exe", "abc.exe.ext"}, {"de", "abc.de.ext"}, {"../.mp4", ""}, {"..\\.mp4", ""},
    };
    for (auto& [ext, result] : uncommon) {
        CHECK_THROWS(prepend_extension("abc", ext));
        if (!result.empty()) CHECK_EQ(prepend_extension("abc.ext", ext, "ext"), result);
        else CHECK_THROWS(prepend_extension("abc.ext", ext, "ext"));
        CHECK_THROWS(prepend_extension("abc.unexpected_ext", ext, "ext"));
    }
    UnsafeExtensionError::enabled = false;
    CHECK_EQ(prepend_extension("abc.ext", "un/safe"), "abc.un/safe.ext");
    UnsafeExtensionError::enabled = true;

    CHECK_EQ(replace_extension("abc.ext", "temp"), "abc.temp");
    CHECK_EQ(replace_extension("abc.ext", "temp", "ext"), "abc.temp");
    CHECK_EQ(replace_extension("abc.unexpected_ext", "temp", "ext"), "abc.unexpected_ext.temp");
    CHECK_EQ(replace_extension("abc", "temp"), "abc.temp");
    CHECK_EQ(replace_extension(".abc", "temp"), ".abc.temp");
    CHECK_EQ(replace_extension(".abc.ext", "temp"), ".abc.temp");
    CHECK_EQ(replace_extension("abc.ext", "bin"), "abc.unknown_video");
    for (auto& [ext, result] : uncommon) {
        (void)result;
        CHECK_THROWS(replace_extension("abc", ext));
        CHECK_THROWS(replace_extension("abc.ext", ext, "ext"));
        CHECK_THROWS(replace_extension("abc.unexpected_ext", ext, "ext"));
    }
    UnsafeExtensionError::enabled = false;
    CHECK_EQ(replace_extension("abc.ext", "bin"), "abc.bin");
    UnsafeExtensionError::enabled = true;

    CHECK_EQ(subtitles_filename("abc.ext", "en", "vtt"), "abc.en.vtt");
    CHECK_EQ(subtitles_filename("abc.ext", "en", "vtt", "ext"), "abc.en.vtt");
    CHECK_EQ(subtitles_filename("abc.unexpected_ext", "en", "vtt", "ext"), "abc.unexpected_ext.en.vtt");
}

static void test_ordered_merge() {
    CHECK_EQ(ordered_set_values(nums({1, 1, 2, 3, 4, 4, 5, 6, 7, 3, 5})), nums({1, 2, 3, 4, 5, 6, 7}));
    CHECK_EQ(ordered_set_values(nums({})), nums({}));
    CHECK_EQ(ordered_set_values(nums({135, 1, 1, 1})), nums({135, 1}));
    CHECK_EQ(merge_dicts({obj({{"a", Value(1)}}), obj({{"b", Value(2)}})}), obj({{"a", Value(1)}, {"b", Value(2)}}));
    CHECK_EQ(merge_dicts({obj({{"a", Value(1)}}), obj({{"a", Value(2)}})}), obj({{"a", Value(1)}}));
    CHECK_EQ(merge_dicts({obj({{"a", Value(1)}}), obj({{"a", Value()}})}), obj({{"a", Value(1)}}));
    CHECK_EQ(merge_dicts({obj({{"a", Value(1)}}), obj({{"a", Value("")}})}), obj({{"a", Value(1)}}));
    CHECK_EQ(merge_dicts({obj({{"a", Value()}}), obj({{"a", Value(1)}})}), obj({{"a", Value(1)}}));
    CHECK_EQ(merge_dicts({obj({{"a", Value("")}}), obj({{"a", Value(1)}})}), obj({{"a", Value("")}}));
    CHECK_EQ(merge_dicts({obj({{"a", Value("")}}), obj({{"a", Value("abc")}})}), obj({{"a", Value("abc")}}));
    CHECK_EQ(merge_dicts({obj({{"a", Value()}}), obj({{"a", Value("")}}), obj({{"a", Value("abc")}})}),
             obj({{"a", Value("abc")}}));
}

static void test_render_table() {
    CHECK_EQ(render_table({"a", "empty", "bcd"}, {{"123", "", "4"}, {"9999", "", "51"}}),
             "a    empty bcd\n123        4\n9999       51");
    CHECK_EQ(render_table({"a", "empty", "bcd"}, {{"123", "", "4"}, {"9999", "", "51"}}, "", 0, true),
             "a    bcd\n123  4\n9999 51");
    CHECK_EQ(render_table({"\ta", "bcd"}, {{"1\t23", "4"}, {"\t9999", "51"}}),
             "   a bcd\n1 23 4\n9999 51");
    CHECK_EQ(render_table({"a", "bcd"}, {{"123", "4"}, {"9999", "51"}}, "-"),
             "a    bcd\n--------\n123  4\n9999 51");
    CHECK_EQ(render_table({"a", "bcd"}, {{"123", "4"}, {"9999", "51"}}, "-", 2),
             "a      bcd\n----------\n123    4\n9999   51");
}

static void test_match_str() {
    auto d = [](std::initializer_list<std::pair<std::string, Value>> items) { return obj(items); };
    // Unary
    CHECK(!match_str("xy", d({{"x", Value(1200)}})));
    CHECK(match_str("!xy", d({{"x", Value(1200)}})));
    CHECK(match_str("x", d({{"x", Value(1200)}})));
    CHECK(!match_str("!x", d({{"x", Value(1200)}})));
    CHECK(match_str("x", d({{"x", Value(0)}})));
    CHECK(match_str("is_live", d({{"is_live", Value(true)}})));
    CHECK(!match_str("is_live", d({{"is_live", Value(false)}})));
    CHECK(!match_str("is_live", d({{"is_live", Value()}})));
    CHECK(!match_str("is_live", d({})));
    CHECK(!match_str("!is_live", d({{"is_live", Value(true)}})));
    CHECK(match_str("!is_live", d({{"is_live", Value(false)}})));
    CHECK(match_str("!is_live", d({{"is_live", Value()}})));
    CHECK(match_str("!is_live", d({})));
    CHECK(match_str("title", d({{"title", Value("abc")}})));
    CHECK(match_str("title", d({{"title", Value("")}})));
    CHECK(!match_str("!title", d({{"title", Value("abc")}})));
    CHECK(!match_str("!title", d({{"title", Value("")}})));
    // Numeric
    CHECK(!match_str("x>0", d({{"x", Value(0)}})));
    CHECK(!match_str("x>0", d({})));
    CHECK(match_str("x>?0", d({})));
    CHECK(match_str("x>1K", d({{"x", Value(1200)}})));
    CHECK(!match_str("x>2K", d({{"x", Value(1200)}})));
    CHECK(match_str("x>=1200 & x < 1300", d({{"x", Value(1200)}})));
    CHECK(!match_str("x>=1100 & x < 1200", d({{"x", Value(1200)}})));
    CHECK(match_str("x > 1:0:0", d({{"x", Value(3700)}})));
    // String
    CHECK(!match_str("y=a212", d({{"y", Value("foobar42")}})));
    CHECK(match_str("y=foobar42", d({{"y", Value("foobar42")}})));
    CHECK(!match_str("y!=foobar42", d({{"y", Value("foobar42")}})));
    CHECK(match_str("y!=foobar2", d({{"y", Value("foobar42")}})));
    CHECK(match_str("y^=foo", d({{"y", Value("foobar42")}})));
    CHECK(!match_str("y!^=foo", d({{"y", Value("foobar42")}})));
    CHECK(!match_str("y^=bar", d({{"y", Value("foobar42")}})));
    CHECK(match_str("y!^=bar", d({{"y", Value("foobar42")}})));
    CHECK_THROWS(match_str("x^=42", d({{"x", Value(42)}})));
    CHECK(match_str("y*=bar", d({{"y", Value("foobar42")}})));
    CHECK(!match_str("y!*=bar", d({{"y", Value("foobar42")}})));
    CHECK(!match_str("y*=baz", d({{"y", Value("foobar42")}})));
    CHECK(match_str("y!*=baz", d({{"y", Value("foobar42")}})));
    CHECK(match_str("y$=42", d({{"y", Value("foobar42")}})));
    CHECK(!match_str("y$=43", d({{"y", Value("foobar42")}})));
    // And
    CHECK(!match_str("like_count > 100 & dislike_count <? 50 & description",
                    d({{"like_count", Value(90)}, {"description", Value("foo")}})));
    CHECK(match_str("like_count > 100 & dislike_count <? 50 & description",
                    d({{"like_count", Value(190)}, {"description", Value("foo")}})));
    CHECK(!match_str("like_count > 100 & dislike_count <? 50 & description",
                    d({{"like_count", Value(190)}, {"dislike_count", Value(60)}, {"description", Value("foo")}})));
    CHECK(!match_str("like_count > 100 & dislike_count <? 50 & description",
                    d({{"like_count", Value(190)}, {"dislike_count", Value(10)}})));
    // Regex
    CHECK(match_str(R"(x~=\bbar)", d({{"x", Value("foo bar")}})));
    CHECK(!match_str(R"(x~=\bbar.+)", d({{"x", Value("foo bar")}})));
    CHECK(!match_str(R"(x~=^FOO)", d({{"x", Value("foo bar")}})));
    CHECK(match_str(R"(x~=(?i)^FOO)", d({{"x", Value("foo bar")}})));
    // Quotes
    CHECK(match_str(R"(x^="foo")", d({{"x", Value("foo \"bar\"")}})));
    CHECK(!match_str(R"(x^="foo  ")", d({{"x", Value("foo \"bar\"")}})));
    CHECK(!match_str(R"(x$="bar")", d({{"x", Value("foo \"bar\"")}})));
    CHECK(match_str(R"(x$=" \"bar\"")", d({{"x", Value("foo \"bar\"")}})));
    // Escaping &
    CHECK(!match_str(R"(x=foo & bar)", d({{"x", Value("foo & bar")}})));
    CHECK(match_str(R"(x=foo \& bar)", d({{"x", Value("foo & bar")}})));
    CHECK(match_str(R"(x=foo \& bar & x^=foo)", d({{"x", Value("foo & bar")}})));
    CHECK(match_str(R"(x="foo \& bar" & x^=foo)", d({{"x", Value("foo & bar")}})));
    // Example from docs
    CHECK(match_str(R"(!is_live & like_count>?100 & description~='(?i)\bcats \& dogs\b')",
                    d({{"description", Value("Raining Cats & Dogs")}})));
    // Incomplete
    CHECK(!match_str("id!=foo", d({{"id", Value("foo")}}), true));
    CHECK(match_str("x", d({{"id", Value("foo")}}), true));
    CHECK(match_str("!x", d({{"id", Value("foo")}}), true));
    CHECK(!match_str("x", d({{"id", Value("foo")}}), false));
}

static void test_parse_http_range() {
    auto r = parse_http_range("bytes=0-100");
    CHECK_EQ(std::get<0>(r).value_or(-1), 0);
    CHECK_EQ(std::get<1>(r).value_or(-1), 100);
    CHECK(!std::get<2>(r).has_value());
    r = parse_http_range("bytes 0-100/1000");
    CHECK_EQ(std::get<0>(r).value_or(-1), 0);
    CHECK_EQ(std::get<1>(r).value_or(-1), 100);
    CHECK_EQ(std::get<2>(r).value_or(-1), 1000);
    r = parse_http_range("bytes=0-");
    CHECK_EQ(std::get<0>(r).value_or(-1), 0);
    CHECK(!std::get<1>(r).has_value());
    r = parse_http_range("");
    CHECK(!std::get<0>(r).has_value());
    r = parse_http_range("invalid");
    CHECK(!std::get<0>(r).has_value());
}

static void test_determine_file_encoding() {
    auto enc = [](const std::string& s) {
        return determine_file_encoding(std::vector<uint8_t>(s.begin(), s.end()));
    };
    auto r = enc("");
    CHECK(!r.first.has_value());
    CHECK_EQ(r.second, (size_t)0);
    r = enc("--verbose -x --audio-format mkv\n");
    CHECK(!r.first.has_value());
    r = enc("\xef\xbb\xbf");
    CHECK_EQ(r.first.value_or(""), "utf-8");
    CHECK_EQ(r.second, (size_t)3);
    r = enc(std::string("\x00\x00\xfe\xff", 4));
    CHECK_EQ(r.first.value_or(""), "utf-32-be");
    CHECK_EQ(r.second, (size_t)4);
    r = enc("\xff\xfe");
    CHECK_EQ(r.first.value_or(""), "utf-16-le");
    CHECK_EQ(r.second, (size_t)2);
    r = enc("\xff\xfe# coding: utf-8\n--verbose");
    CHECK_EQ(r.first.value_or(""), "utf-16-le");
    r = enc("# coding: utf-8\n--verbose");
    CHECK_EQ(r.first.value_or(""), "utf-8");
    CHECK_EQ(r.second, (size_t)0);
    r = enc("# coding: someencodinghere-12345\n--verbose");
    CHECK_EQ(r.first.value_or(""), "someencodinghere-12345");
    r = enc("#coding:utf-8\n--verbose");
    CHECK_EQ(r.first.value_or(""), "utf-8");
    r = enc("#  coding:   utf-8   \r\n--verbose");
    CHECK_EQ(r.first.value_or(""), "utf-8");
}

static void test_cli() {
    CHECK_EQ(cli_option(obj({{"proxy", Value("127.0.0.1:3128")}}), "--proxy", "proxy"),
             (std::vector<std::string>{"--proxy", "127.0.0.1:3128"}));
    CHECK(cli_option(obj({{"proxy", Value()}}), "--proxy", "proxy").empty());
    CHECK(cli_option(obj({}), "--proxy", "proxy").empty());
    CHECK_EQ(cli_option(obj({{"retries", Value(10)}}), "--retries", "retries"),
             (std::vector<std::string>{"--retries", "10"}));
    CHECK_EQ(cli_valueless_option(obj({{"downloader", Value("external")}}), "--external-downloader",
                                  "downloader", Value("external")),
             (std::vector<std::string>{"--external-downloader"}));
    CHECK(cli_valueless_option(obj({{"downloader", Value("internal")}}), "--external-downloader",
                               "downloader", Value("external"))
        .empty());
    CHECK_EQ(cli_valueless_option(obj({{"nocheckcertificate", Value(true)}}), "--no-check-certificate",
                                  "nocheckcertificate"),
             (std::vector<std::string>{"--no-check-certificate"}));
    CHECK(cli_valueless_option(obj({{"nocheckcertificate", Value(false)}}), "--no-check-certificate",
                               "nocheckcertificate")
        .empty());
    CHECK(cli_valueless_option(obj({{"checkcertificate", Value(true)}}), "--no-check-certificate",
                               "checkcertificate", Value(false))
        .empty());
    CHECK_EQ(cli_valueless_option(obj({{"checkcertificate", Value(false)}}), "--no-check-certificate",
                                  "checkcertificate", Value(false)),
             (std::vector<std::string>{"--no-check-certificate"}));
    CHECK_EQ(cli_bool_option(obj({{"nocheckcertificate", Value(true)}}), "--no-check-certificate",
                             "nocheckcertificate"),
             (std::vector<std::string>{"--no-check-certificate", "true"}));
    CHECK_EQ(cli_bool_option(obj({{"nocheckcertificate", Value(true)}}), "--no-check-certificate",
                             "nocheckcertificate", "true", "false", "="),
             (std::vector<std::string>{"--no-check-certificate=true"}));
    CHECK_EQ(cli_bool_option(obj({{"nocheckcertificate", Value(true)}}), "--check-certificate",
                             "nocheckcertificate", "false", "true"),
             (std::vector<std::string>{"--check-certificate", "false"}));
    CHECK_EQ(cli_bool_option(obj({{"nocheckcertificate", Value(true)}}), "--check-certificate",
                             "nocheckcertificate", "false", "true", "="),
             (std::vector<std::string>{"--check-certificate=false"}));
    CHECK_EQ(cli_bool_option(obj({{"nocheckcertificate", Value(false)}}), "--check-certificate",
                             "nocheckcertificate", "false", "true"),
             (std::vector<std::string>{"--check-certificate", "true"}));
    // cli_configuration_args
    CHECK_EQ(cli_configuration_args(Value::array({Value("a"), Value("b")}), {}, {}),
             (std::vector<std::string>{"a", "b"}));
    CHECK_EQ(cli_configuration_args(Value(), {}, {"dflt"}), (std::vector<std::string>{"dflt"}));
    CHECK_EQ(cli_configuration_args(obj({{"ffmpeg", Value::array({Value("-x")})}}),
                                  {Value::array({Value("ffmpeg")})}, {}),
             (std::vector<std::string>{"-x"}));
}

static void test_detect_exe_version() {
    CHECK_EQ(detect_exe_version("ffmpeg version 1.2.1\nbuilt on May 27 2013 08:37:26 with gcc 4.7 (Debian 4.7.3-4)\nconfiguration: --prefix=/usr --extra-"), "1.2.1");
    CHECK_EQ(detect_exe_version("ffmpeg version N-63176-g1fb4685\nbuilt on May 15 2014 22:09:06 with gcc 4.8.2 (GCC)"), "N-63176-g1fb4685");
    CHECK_EQ(detect_exe_version("X server found. dri2 connection failed!\nTrying to open render node...\nSuccess at /dev/dri/renderD128.\nffmpeg version 2.4.4 Copyright (c) 2000-2014 the FFmpeg ..."), "2.4.4");
    // Python quirk (verified): the default regex matches "version here".
    CHECK_EQ(detect_exe_version("no version here"), "here");
    CHECK_EQ(detect_exe_version("nothing to see"), "present");
    // check_executable: /bin/true runs, a missing binary does not.
    CHECK_EQ(check_executable("/bin/true"), "/bin/true");
    CHECK_EQ(check_executable("/nonexistent-binary-xyz"), "");
    // /bin/true with no args prints nothing: Python returns '' (empty out).
    // (Do not use --version: GNU true prints "version 3" in its license line.)
    auto v = get_exe_version("/bin/true", {});
    CHECK(v.has_value() && v->empty());
}

static void test_lazy_paged() {
    std::vector<Value> it = nums({0, 1, 2, 3, 4, 5, 6, 7, 8, 9});
    CHECK_EQ(LazyList(it).exhaust(), it);
    CHECK_EQ(LazyList(it).at(5), Value(5));
    CHECK_EQ(to_ll(LazyList(it).slice(5, std::nullopt)), std::vector<long long>({5, 6, 7, 8, 9}));
    CHECK_EQ(to_ll(LazyList(it).slice(std::nullopt, 5)), std::vector<long long>({0, 1, 2, 3, 4}));
    CHECK_EQ(to_ll(LazyList(it).slice(std::nullopt, std::nullopt, 2)),
             std::vector<long long>({0, 2, 4, 6, 8}));
    CHECK_EQ(to_ll(LazyList(it).slice(1, std::nullopt, 2)), std::vector<long long>({1, 3, 5, 7, 9}));
    CHECK_EQ(to_ll(LazyList(it).slice(5, std::nullopt, -1)), std::vector<long long>({5, 4, 3, 2, 1, 0}));
    CHECK_EQ(to_ll(LazyList(it).slice(6, 2, -2)), std::vector<long long>({6, 4}));
    CHECK_EQ(to_ll(LazyList(it).slice(std::nullopt, std::nullopt, -1)),
             std::vector<long long>({9, 8, 7, 6, 5, 4, 3, 2, 1, 0}));
    CHECK(!LazyList(it).empty());
    CHECK(LazyList(std::vector<Value>{}).empty());
    CHECK_EQ(LazyList(it).size(), (size_t)10);
    CHECK_EQ(to_ll(LazyList(it, true).exhaust()), std::vector<long long>({9, 8, 7, 6, 5, 4, 3, 2, 1, 0}));
    CHECK_EQ(to_ll(LazyList(it).reversed().slice(std::nullopt, std::nullopt, -1)),
             std::vector<long long>({0, 1, 2, 3, 4, 5, 6, 7, 8, 9}));
    CHECK_EQ(to_ll(LazyList(it).reversed().slice(1, 3, 7)), std::vector<long long>({8}));

    // Laziness: only the needed prefix is pulled into the cache.
    auto check_cache = [](LazyList& ll, long long idx, long long val, std::vector<long long> cache) {
        CHECK_EQ(ll.at(idx), Value(val));
        CHECK_EQ(to_ll(ll.cache()), cache);
    };
    LazyList ll(nums({0, 1, 2, 3, 4, 5, 6, 7, 8, 9}));
    check_cache(ll, 0, 0, {0});
    check_cache(ll, 5, 5, {0, 1, 2, 3, 4, 5});
    check_cache(ll, -3, 7, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9});
    LazyList llr(nums({0, 1, 2, 3, 4, 5, 6, 7, 8, 9}), true);
    check_cache(llr, -1, 0, {0});
    check_cache(llr, 3, 6, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9});
    long long counter = 0;
    LazyList llc([&counter]() -> std::optional<Value> { return Value(counter++); });
    check_cache(llc, 10, 10, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10});
    LazyList llcr = llc.reversed();
    check_cache(llcr, -15, 14, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14});

    // PagedList
    auto test_pl = [](long long size, long long pagesize, std::optional<long long> start,
                      std::optional<long long> end, std::vector<long long> expected) {
        auto get_page = [size, pagesize](long long pagenum) {
            std::vector<Value> page;
            long long first = pagenum * pagesize;
            long long upto = std::min(size, pagenum * pagesize + pagesize);
            for (long long i = first; i < upto; ++i) page.push_back(Value(i));
            return page;
        };
        OnDemandPagedList pl(get_page, pagesize);
        CHECK_EQ(to_ll(pl.getslice(start.value_or(0), end)), expected);
        InAdvancePagedList iapl(get_page, size / pagesize + 1, pagesize);
        CHECK_EQ(to_ll(iapl.getslice(start.value_or(0), end)), expected);
    };
    test_pl(5, 2, std::nullopt, std::nullopt, {0, 1, 2, 3, 4});
    test_pl(5, 2, 1, std::nullopt, {1, 2, 3, 4});
    test_pl(5, 2, 2, std::nullopt, {2, 3, 4});
    test_pl(5, 2, 4, std::nullopt, {4});
    test_pl(5, 2, 0, 3, {0, 1, 2});
    test_pl(5, 2, 1, 4, {1, 2, 3});
    test_pl(5, 2, 2, 99, {2, 3, 4});
    test_pl(5, 2, 0, 0, {});
    test_pl(5, 2, 2, 1, {});
    test_pl(5, 2, 20, 99, {});
}

static void test_try_variadic() {
    CHECK(!try_call(nullptr).has_value());
    CHECK_EQ(try_call([]() -> std::optional<Value> { return Value(1); }).value_or(Value(-1)), Value(1));
    CHECK_EQ(try_call([]() -> std::optional<Value> { return Value(1); }, "int").value_or(Value(-1)), Value(1));
    CHECK(!try_call([]() -> std::optional<Value> { return Value(1); }, "dict").has_value());
    CHECK(!try_call([]() -> std::optional<Value> { throw std::runtime_error("x"); }).has_value());
    auto total = [](int a, int b) {
        return [a, b]() -> std::optional<Value> { return Value(a + b); };
    };
    CHECK_EQ(try_call(total(0, 1), "int").value_or(Value(-1)), Value(1));
    // variadic
    CHECK_EQ(variadic(Value()), Value::array({Value()}));
    CHECK_EQ(variadic(Value("spam")), Value::array({Value("spam")}));
    CHECK_EQ(variadic(Value("spam"), "dict"), Value("spam"));
    CHECK_EQ(variadic(Value::array({Value(1)})), Value::array({Value(1)}));
    CHECK_EQ(variadic(obj({{"a", Value(1)}}), "dict"), Value::array({obj({{"a", Value(1)}})}));
}

static void test_retry_join_format() {
    int calls = 0;
    RetryManager rm(3, [&](const std::string&, int, int) { ++calls; });
    int attempts = 0;
    while (rm.next()) {
        ++attempts;
        if (attempts < 4) rm.set_error("boom");
    }
    CHECK_EQ(attempts, 4);
    CHECK_EQ(calls, 3);
    // Success on the second attempt.
    RetryManager rm2(3, [&](const std::string&, int, int) { ++calls; });
    int attempts2 = 0;
    while (rm2.next()) {
        ++attempts2;
        if (attempts2 == 1) rm2.set_error("boom");
    }
    CHECK_EQ(attempts2, 2);
    bool warned = false;
    report_retry("oops", 0, 3, std::nullopt, [&](const std::string&) { warned = true; }, nullptr);
    CHECK(warned);
    CHECK_THROWS(report_retry("oops", 4, 3, std::nullopt, nullptr, nullptr));
    CHECK_EQ(join_nonempty({std::string("a"), std::nullopt, std::string("b")}), "a-b");
    CHECK_EQ(join_nonempty({std::nullopt, std::nullopt}), "");
    CHECK_EQ(format_field(obj({{"title", Value("x")}}), Value("title")), "x");
    CHECK_EQ(format_field(obj({}), Value("title")), "");
    CHECK_EQ(format_field(obj({{"title", Value("x")}}), Value("title"), "%s!"), "x!");
    CHECK_EQ(format_field(obj({{"n", Value(5)}}), Value("n"), "%s", Value(5)), "");
}

static void test_match_filter_func() {
    // No filters at all -> nullopt (Python returns None).
    CHECK(!match_filter_func({}).has_value());
    CHECK(!match_filter_func({}, std::vector<std::string>{}).has_value());
    auto f = match_filter_func({"like_count > 100"});
    CHECK(f.has_value());
    Value low = obj({{"id", Value("v1")}, {"title", Value("t")}, {"like_count", Value(50)}});
    Value high = obj({{"id", Value("v1")}, {"title", Value("t")}, {"like_count", Value(150)}});
    Value missing = obj({{"id", Value("v1")}, {"title", Value("t")}});
    CHECK((*f)(low).outcome == MatchFilterOutcome::Reject);
    CHECK_EQ((*f)(low).reason, "t does not pass filter (like_count > 100), skipping ..");
    CHECK((*f)(high).outcome == MatchFilterOutcome::Pass);
    // Missing field does not pass a numeric comparison (Python oracle).
    CHECK((*f)(missing).outcome == MatchFilterOutcome::Reject);
    // Title falls back to id, then 'entry'.
    auto fid = match_filter_func({"like_count > 100"});
    CHECK_EQ((*fid)(obj({{"id", Value("v9")}, {"like_count", Value(1)}})).reason,
             "v9 does not pass filter (like_count > 100), skipping ..");
    CHECK_EQ((*fid)(obj({{"like_count", Value(1)}})).reason,
             "entry does not pass filter (like_count > 100), skipping ..");
    // Any of several filters passing is enough.
    auto f2 = match_filter_func({"like_count > 100", "title = \"t\""});
    CHECK((*f2)(low).outcome == MatchFilterOutcome::Pass);
    // Interactive '-' -> Prompt unless incomplete.
    auto fi = match_filter_func({"-"});
    CHECK(fi.has_value());
    CHECK((*fi)(low).outcome == MatchFilterOutcome::Prompt);
    CHECK((*fi)(low, true).outcome == MatchFilterOutcome::Pass);
    auto fi2 = match_filter_func({"-", "like_count > 100"});
    CHECK((*fi2)(high).outcome == MatchFilterOutcome::Prompt);
    CHECK(fi2->interactive());
    // Breaking filter that rejects raises RejectedVideoReached.
    auto fb = match_filter_func({"title = \"x\""}, std::vector<std::string>{"like_count < 10"});
    Value breaking = obj({{"id", Value("v1")}, {"title", Value("y")}, {"like_count", Value(50)}});
    bool raised = false;
    try {
        (*fb)(breaking);
    } catch (const RejectedVideoReached& e) {
        raised = std::string(e.what()).find("like_count < 10") != std::string::npos;
    }
    CHECK(raised);
    // Breaking filter that passes does not raise; the main filter decides.
    Value ok_break = obj({{"id", Value("v1")}, {"title", Value("y")}, {"like_count", Value(5)}});
    CHECK((*fb)(ok_break).outcome == MatchFilterOutcome::Reject);
}

static void test_setproctitle_locked_file() {
    setproctitle("ytdlp-test");  // must not throw; kernel truncates to 15
    setproctitle("");
    // locked_file: bad mode.
    CHECK_THROWS(LockedFile("/tmp/ytdlp_lf_x", "x"));
    CHECK_THROWS(LockedFile("/tmp/ytdlp_lf_x", "r+"));
    fs::path base = fs::temp_directory_path() / "ytdlp_lf_test";
    fs::remove_all(base);
    fs::create_directories(base);
    std::string path = (base / "f.txt").string();
    {
        LockedFile lf(path, "w");
        CHECK(lf.locked());
        lf.write("hello");
        CHECK_EQ(lf.fd() >= 0, true);
    }
    {
        // Second open in 'w' truncates only after locking; content gone.
        LockedFile lf(path, "r");
        CHECK(lf.locked());
        auto data = lf.read_all();
        CHECK_EQ(std::string(data.begin(), data.end()), "hello");
    }
    {
        LockedFile lf(path, "w");  // truncates after locking
        lf.write(std::vector<uint8_t>{'a', 'b'});
    }
    {
        LockedFile lf(path, "r");
        auto data = lf.read_all();
        CHECK_EQ(std::string(data.begin(), data.end()), "ab");
    }
    {
        LockedFile lf(path, "a");
        lf.write("c");
    }
    {
        LockedFile lf(path, "r");
        auto data = lf.read_all();
        CHECK_EQ(std::string(data.begin(), data.end()), "abc");
        auto head = lf.read(2);  // already at EOF after read_all
        CHECK(head.empty());
    }
    {
        // Non-blocking lock contention: a second exclusive lock fails.
        LockedFile lf1(path, "w");
        bool threw = false;
        try {
            LockedFile lf2(path, "w", false);
        } catch (const std::system_error&) {
            threw = true;
        }
        CHECK(threw);
        // A shared (read) lock also blocks while the exclusive lock holds.
        bool threw2 = false;
        try {
            LockedFile lf3(path, "r", false);
        } catch (const std::system_error&) {
            threw2 = true;
        }
        CHECK(threw2);
    }
    {
        // Two shared locks can coexist.
        LockedFile lf1(path, "r");
        LockedFile lf2(path, "r");
        CHECK(lf1.locked());
        CHECK(lf2.locked());
    }
    fs::remove_all(base);
}

int main() {
    test_sanitize_filename();
    test_sanitize_filename_restricted();
    test_sanitize_ids();
    test_sanitize_path();
    test_expand_path();
    test_extensions();
    test_ordered_merge();
    test_render_table();
    test_match_str();
    test_parse_http_range();
    test_determine_file_encoding();
    test_cli();
    test_detect_exe_version();
    test_lazy_paged();
    test_try_variadic();
    test_retry_join_format();
    test_match_filter_func();
    test_setproctitle_locked_file();
    return test_finish("utils_misc");
}
