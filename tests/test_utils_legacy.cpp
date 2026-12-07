// Tests for utils_legacy (port of yt_dlp/utils/_legacy.py and
// _deprecated.py). JWT / base / long vectors were captured from the
// Python originals first (see oracle run 2026-12-07).
#include "test_common.hpp"
#include "../src/utils_legacy.hpp"

#include <filesystem>
#include <map>
#include <optional>
#include <regex>
#include <string>
#include <vector>

using namespace ytdlp;
namespace fs = std::filesystem;

static Value obj(std::initializer_list<std::pair<std::string, Value>> items) {
    return Value::object(items);
}

int main() {
    // ---- _deprecated.py ----
    CHECK_EQ(bytes_to_intlist({}), std::vector<int>{});
    CHECK_EQ(bytes_to_intlist({0, 1, 255}), (std::vector<int>{0, 1, 255}));
    CHECK_EQ(intlist_to_bytes({}), std::vector<uint8_t>{});
    CHECK_EQ(intlist_to_bytes({0, 1, 255}), (std::vector<uint8_t>{0, 1, 255}));
    CHECK_EQ(intlist_to_bytes(bytes_to_intlist({3, 2, 1})), (std::vector<uint8_t>{3, 2, 1}));

    // jwt_encode_hs256: standard base64 WITH padding, json.dumps spaces.
    // Differs from jwt_encode (base64url, no padding) on purpose.
    CHECK_EQ(jwt_encode_hs256(obj({{"a", Value(1)}}), "key"),
             "eyJhbGciOiAiSFMyNTYiLCAidHlwIjogIkpXVCJ9.eyJhIjogMX0=.isSBye5QyZTy1UjWWD4mp0szoRD6HZJnaudnkMsMUI0=");
    CHECK_EQ(jwt_encode_hs256(obj({{"sub", Value("123")}, {"name", Value("x")}}), "secret",
                            obj({{"kid", Value("1")}})),
             "eyJhbGciOiAiSFMyNTYiLCAidHlwIjogIkpXVCIsICJraWQiOiAiMSJ9.eyJzdWIiOiAiMTIzIiwgIm5hbWUiOiAieCJ9.2Q4aeblrLNYwfs1u8T/Z15pPZIHotuERc7LaZayQNh8=");
    CHECK_EQ(jwt_encode_hs256(obj({}), "k"),
             "eyJhbGciOiAiSFMyNTYiLCAidHlwIjogIkpXVCJ9.e30=.9EJlIMEqGpLsa/Xr7GFbwO5R4GWpO98b1xKaL96p7Qo=");
    // Non-ASCII payload is \u-escaped (json.dumps ensure_ascii=True),
    // incl. surrogate pairs above the BMP.
    CHECK_EQ(jwt_encode_hs256(obj({{"t", Value("é")}}), "k"),
             "eyJhbGciOiAiSFMyNTYiLCAidHlwIjogIkpXVCJ9.eyJ0IjogIlx1MDBlOSJ9.bD3W1iPpwd2AELKJmA8gwuQrE0uFeIP2E2GkN7baIW4=");
    CHECK_EQ(jwt_encode_hs256(obj({{"t", Value("aé\U0001F600")}}), "k"),
             "eyJhbGciOiAiSFMyNTYiLCAidHlwIjogIkpXVCJ9.eyJ0IjogImFcdTAwZTlcdWQ4M2RcdWRlMDAifQ==.sBhDwGzkkP8cAjbO8T09L3pnTCOx0DMIpkHS2S3bSe8=");

    CHECK_EQ(number_of_digits(12345), 5);
    CHECK_EQ(number_of_digits(0), 1);
    CHECK_EQ(number_of_digits(-9), 2);  // '%d' % -9 == '-9'
    {
        std::string u = random_uuidv4();
        CHECK(std::regex_match(u, std::regex(
            "[0-9a-f]{8}-[0-9a-f]{4}-4[0-9a-f]{3}-[89ab][0-9a-f]{3}-[0-9a-f]{12}")));
        CHECK(random_uuidv4() != u);
    }
    CHECK_EQ(encode_argument("abc"), "abc");
    CHECK_EQ(bytes_to_long({0x01, 0x00}), 256ULL);
    CHECK_EQ(bytes_to_long({}), 0ULL);
    CHECK_THROWS(bytes_to_long(std::vector<uint8_t>(9, 1)));
    CHECK_EQ(long_to_bytes(256), (std::vector<uint8_t>{0x01, 0x00}));
    CHECK_EQ(long_to_bytes(0), (std::vector<uint8_t>{0x00}));
    CHECK_EQ(long_to_bytes(0, 4), (std::vector<uint8_t>{0, 0, 0, 0}));
    CHECK_EQ(long_to_bytes(258, 4), (std::vector<uint8_t>{0, 0, 0x01, 0x02}));
    CHECK_EQ(bytes_to_long(long_to_bytes(0xDEADBEEFULL)), 0xDEADBEEFULL);
    {
        // make_dir creates the parent dir of `path`.
        fs::path base = fs::temp_directory_path() / "ytdlp_legacy_test";
        fs::remove_all(base);
        std::string target = (base / "a" / "b" / "file.txt").string();
        CHECK(make_dir(target));
        CHECK(fs::is_directory(base / "a" / "b"));
        CHECK(make_dir(target));  // idempotent
        fs::remove_all(base);
    }

    // ---- _legacy.py ----
    CHECK_EQ(decode_base("10", "0123456789"), 10LL);
    CHECK_EQ(decode_base("ff", "0123456789abcdef"), 255LL);
    CHECK_EQ(decode_base("z", "0123456789abcdefghijklmnopqrstuvwxyz"), 35LL);
    {
        std::string p = platform_name();
        CHECK(p.rfind("Linux-", 0) == 0);
        CHECK(p.find("x86_64") != std::string::npos);
    }
    CHECK_EQ(get_subprocess_encoding(), "UTF-8");
    {
        Value d = obj({{"a", obj({{"b", Value(42)}})}});
        Value v = traverse_dict(d, {TravKey::str_key("a"), TravKey::str_key("b")});
        CHECK_EQ(v.as_number(), 42.0);
        Value missing = traverse_dict(d, {TravKey::str_key("zz")});
        CHECK(missing.is_null());
        // casesense=false: key lookup is case-insensitive.
        Value ci = traverse_dict(d, {TravKey::str_key("A")}, false);
        CHECK(!ci.is_null());
    }
    {
        std::map<std::string, std::string> h = {{"Accept-Encoding", "gzip"},
                                                 {"Youtubedl-no-compression", "1"},
                                                 {"X-Keep", "yes"}};
        auto out = handle_youtubedl_headers(h);
        CHECK(out.find("Accept-Encoding") == out.end());
        CHECK(out.find("Youtubedl-no-compression") == out.end());
        CHECK_EQ(out["X-Keep"], "yes");
        // No marker: headers pass through untouched.
        std::map<std::string, std::string> h2 = {{"Accept-Encoding", "gzip"}};
        CHECK_EQ(handle_youtubedl_headers(h2), h2);
    }
    CHECK_EQ(request_to_url("http://example.com/"), "http://example.com/");
    CHECK_EQ(encode_filename("a/b"), "a/b");
    CHECK_EQ(decode_filename("a/b"), "a/b");
    CHECK_EQ(decode_argument("x"), "x");
    CHECK(!decode_option(std::nullopt).has_value());
    CHECK_EQ(decode_option(std::string("y")).value_or(""), "y");
    CHECK_EQ(error_to_compat_str(std::runtime_error("oops")), "oops");
    register_socks_protocols();  // no-op, must not throw
    CHECK(!kHasCertifi);
    CHECK(!kHasWebsockets);

    return test_finish("utils_legacy");
}
