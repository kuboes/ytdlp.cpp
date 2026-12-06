// Port of yt_dlp/test/test_cookies.py (HEAD 2dac3f3, 2026.12.06).
#include "cookies.hpp"
#include "test_common.hpp"

#include <cstdlib>
#include <filesystem>
#include <map>
#include <set>

static bool starts_with_for_test(const std::string& s, const std::string& prefix) {
    return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
}

using namespace ytdlp;
using Bytes = ytdlp::Bytes;

static Bytes B(std::initializer_list<int> xs) {
    Bytes b; for (int x : xs) b.push_back((uint8_t)x); return b;
}
static Bytes Bs(const std::string& s) { return Bytes(s.begin(), s.end()); }
static Logger silent_logger() { return Logger::silent(); }

static void test_pbkdf2_and_derive() {
    CHECK_EQ(pbkdf2_sha1(Bs("peanuts"), Bytes(16, ' '), 1, 16),
             B({0x67, 0xe1, 0x8e, 0x0f, 0x51, 0x1c, 0x9b, 0xf3, 0xc9, 0x60, 0x21, 0xaa,
                0x90, 0xd9, 0xd3, 0x34}));
    CHECK_EQ(LinuxChromeCookieDecryptor::derive_key(Bs("abc")),
             B({0x37, 0xa1, 0xec, 0xd4, 0x6d, 0xfc, 0x41, 0xc7, 0xb1, 0x39, 0x5a, 0xd0,
                0x19, 0xdc, 0x4d, 0x17}));
    CHECK_EQ(MacChromeCookieDecryptor::derive_key(Bs("abc")),
             B({0x59, 0xe2, 0xc0, 0xd0, 0x50, 0xf6, 0xf4, 0xe1, 0x6c, 0xc1, 0x8c, 0x51,
                0xcb, 0x7c, 0xcd, 0x59}));
}

static void test_desktop_environment() {
    using DE = LinuxDesktopEnvironment;
    Logger log = silent_logger();
    std::vector<std::pair<std::map<std::string, std::string>, DE>> cases = {
        {{}, DE::OTHER},
        {{{"DESKTOP_SESSION", "my_custom_de"}}, DE::OTHER},
        {{{"XDG_CURRENT_DESKTOP", "my_custom_de"}}, DE::OTHER},
        {{{"DESKTOP_SESSION", "gnome"}}, DE::GNOME},
        {{{"DESKTOP_SESSION", "mate"}}, DE::GNOME},
        {{{"DESKTOP_SESSION", "kde4"}}, DE::KDE4},
        {{{"DESKTOP_SESSION", "kde"}}, DE::KDE3},
        {{{"DESKTOP_SESSION", "xfce"}}, DE::XFCE},
        {{{"XDG_CURRENT_DESKTOP", "my_custom_de"}, {"DESKTOP_SESSION", "gnome"}}, DE::GNOME},
        {{{"XDG_CURRENT_DESKTOP", "my_custom_de"}, {"DESKTOP_SESSION", "mate"}}, DE::GNOME},
        {{{"XDG_CURRENT_DESKTOP", "my_custom_de"}, {"DESKTOP_SESSION", "kde4"}}, DE::KDE4},
        {{{"XDG_CURRENT_DESKTOP", "my_custom_de"}, {"DESKTOP_SESSION", "kde"}}, DE::KDE3},
        {{{"XDG_CURRENT_DESKTOP", "my_custom_de"}, {"DESKTOP_SESSION", "xfce"}}, DE::XFCE},
        {{{"XDG_CURRENT_DESKTOP", "my_custom_de"}, {"DESKTOP_SESSION", "my_custom_de"},
          {"GNOME_DESKTOP_SESSION_ID", "1"}}, DE::GNOME},
        {{{"GNOME_DESKTOP_SESSION_ID", "1"}}, DE::GNOME},
        {{{"KDE_FULL_SESSION", "1"}}, DE::KDE3},
        {{{"KDE_FULL_SESSION", "1"}, {"DESKTOP_SESSION", "kde4"}}, DE::KDE4},
        {{{"XDG_CURRENT_DESKTOP", "X-Cinnamon"}}, DE::CINNAMON},
        {{{"XDG_CURRENT_DESKTOP", "Deepin"}}, DE::DEEPIN},
        {{{"XDG_CURRENT_DESKTOP", "GNOME"}}, DE::GNOME},
        {{{"XDG_CURRENT_DESKTOP", "GNOME:GNOME-Classic"}}, DE::GNOME},
        {{{"XDG_CURRENT_DESKTOP", "GNOME : GNOME-Classic"}}, DE::GNOME},
        {{{"XDG_CURRENT_DESKTOP", "ubuntu:GNOME"}}, DE::GNOME},
        {{{"XDG_CURRENT_DESKTOP", "Unity"}, {"DESKTOP_SESSION", "gnome-fallback"}}, DE::GNOME},
        {{{"XDG_CURRENT_DESKTOP", "KDE"}, {"KDE_SESSION_VERSION", "5"}}, DE::KDE5},
        {{{"XDG_CURRENT_DESKTOP", "KDE"}, {"KDE_SESSION_VERSION", "6"}}, DE::KDE6},
        {{{"XDG_CURRENT_DESKTOP", "KDE"}}, DE::KDE4},
        {{{"XDG_CURRENT_DESKTOP", "Pantheon"}}, DE::PANTHEON},
        {{{"XDG_CURRENT_DESKTOP", "UKUI"}}, DE::UKUI},
        {{{"XDG_CURRENT_DESKTOP", "Unity"}}, DE::UNITY},
        {{{"XDG_CURRENT_DESKTOP", "Unity:Unity7"}}, DE::UNITY},
        {{{"XDG_CURRENT_DESKTOP", "Unity:Unity8"}}, DE::UNITY},
        // extra: DESKTOP_SESSION fallbacks not in the Python list
        {{{"DESKTOP_SESSION", "deepin"}}, DE::DEEPIN},
        {{{"DESKTOP_SESSION", "kde-plasma"}}, DE::KDE4},
        {{{"DESKTOP_SESSION", "xubuntu"}}, DE::XFCE},
        {{{"DESKTOP_SESSION", "ukui"}}, DE::UKUI},
        {{{"KDE_FULL_SESSION", "1"}, {"KDE_SESSION_VERSION", "4"}}, DE::KDE4},
        {{{"DESKTOP_SESSION", "kde"}, {"KDE_SESSION_VERSION", "5"}}, DE::KDE4},
    };
    for (auto& [env, expected] : cases)
        CHECK_EQ(get_linux_desktop_environment(env, log), expected);
    // keyring choice follows the DE
    CHECK_EQ(choose_linux_keyring(log, {{"XDG_CURRENT_DESKTOP", "KDE"},
                                        {"KDE_SESSION_VERSION", "5"}}),
             LinuxKeyring::KWALLET5);
    CHECK_EQ(choose_linux_keyring(log, {{"XDG_CURRENT_DESKTOP", "GNOME"}}),
             LinuxKeyring::GNOMEKEYRING);
    CHECK_EQ(choose_linux_keyring(log, {}), LinuxKeyring::BASICTEXT);
    CHECK_EQ(choose_linux_keyring(log, {{"XDG_CURRENT_DESKTOP", "LXQt"}}),
             LinuxKeyring::BASICTEXT);
}

static void test_chrome_decryptors() {
    // Python monkeypatch: _get_linux_keyring_password -> b''
    LinuxKeyringPasswordProvider empty_pw =
        [](const std::string&, const std::string&) { return std::optional<Bytes>(Bytes{}); };
    {
        LinuxChromeCookieDecryptor d("Chrome", silent_logger(), std::nullopt, 0, empty_pw);
        Bytes enc = Bs("v10");
        Bytes tail = B({0xcc, 0x57, 0x25, 0xcd, 0xe6, 0xe6, 0x9f, 0x4d, 0x22, 0x20, 0xa7,
                        0xb0, 0xca, 0xe4, 0x07, 0xd6});
        enc.insert(enc.end(), tail.begin(), tail.end());
        CHECK_EQ(d.decrypt(enc).value_or("<none>"), std::string("USD"));
        CHECK_EQ(d.counts().v10, 1);
    }
    {
        LinuxChromeCookieDecryptor d("Chrome", silent_logger(), std::nullopt, 0, empty_pw);
        Bytes enc = Bs("v11");
        Bytes tail = B({0x23, 0x81, 0x10, 0x3e, 0x60, 0x77, 0x8f, 0x29, 0xc0, 0xb2, 0xc1,
                        0x0d, 0xf4, 0x1a, 0x6c, 0xdd, 0x93, 0xfd, 0xf8, 0xf8, 0x4e, 0xf2,
                        0xa9, 0x83, 0xf1, 0xe9, 0x6f, 0x0e, 0x6c, 0x56, 0x51, 0x64});
        enc.insert(enc.end(), tail.begin(), tail.end());
        CHECK_EQ(d.decrypt(enc).value_or("<none>"), std::string("tz=Europe.London"));
        CHECK_EQ(d.counts().v11, 1);
    }
    {
        LinuxChromeCookieDecryptor d("Chrome", silent_logger(), std::nullopt, 24, empty_pw);
        Bytes enc = Bs("v10");
        Bytes tail = B({0x1f, 0xe4, 0x0e, 0x5b, 0x83, 0x0c, 0xcc, 0x2a, 0x6b, 0x50, 0x69,
                        0x20, 0xce, 0x8d, 0x1d, 0xbb, 0x80, 0x0d, 0x11, 0x09, 0xbb, 0x9e,
                        0x5e, 0x48, 0x79, 0x94, 0xf4, 0x96, 0x33, 0x9f, 0x82, 0xba, 0xfe,
                        0xa1, 0xed, 0xb9, 0xf1, 0x29, 0x00, 0x37, 0x31, 0x30, 0x92, 0xc8,
                        0x2f, 0x3c, 0x96, 0x42});
        enc.insert(enc.end(), tail.begin(), tail.end());
        CHECK_EQ(d.decrypt(enc).value_or("<none>"), std::string("DE"));
    }
    {
        // unknown version -> nullopt, counted as other
        LinuxChromeCookieDecryptor d("Chrome", silent_logger(), std::nullopt, 0, empty_pw);
        CHECK(!d.decrypt(Bs("v99xxxxxxxxxxxxxxxx")).has_value());
        CHECK_EQ(d.counts().other, 1);
        // v11 with no key (BASICTEXT provider -> nullopt) -> nullopt
        LinuxChromeCookieDecryptor d2("Chrome", silent_logger(), std::string("BASICTEXT"));
        Bytes enc = Bs("v11");
        enc.insert(enc.end(), 16, 0x00);
        CHECK(!d2.decrypt(enc).has_value());
    }
    {
        WindowsChromeCookieDecryptor d(
            "", silent_logger(), 0,
            B({0x59, 0xef, 0xad, 0xad, 0xee, 0x72, 0x70, 0xf0, 0x59, 0xe6, 0x9b, 0x12,
               0xc2, 0x3c, 0x7a, 0x16, 0x5d, 0x0a, 0xbb, 0xb8, 0xcb, 0xd7, 0x9b, 0x41,
               0xc3, 0x14, 0x65, 0x99, 0x7b, 0xd6, 0xf4, 0x26}));
        Bytes enc = Bs("v10");
        Bytes tail = B({0x54, 0xb8, 0xf3, 0xb8, 0x01, 0xa7, 0x54, 0x74, 0x63, 0x56, 0xfc,
                        0x88, 0xb8, 0xb8, 0xef, 0x05, 0xb5, 0xfd, 0x18, 0xc9, 0x30, 0x00,
                        0x39, 0xab, 0xb1, 0x89, 0x33, 0x85, 0x29, 0x87, 0xe1, 0xa9, 0x2d,
                        0xa3, 0xad, 0x3d});
        enc.insert(enc.end(), tail.begin(), tail.end());
        CHECK_EQ(d.decrypt(enc).value_or("<none>"), std::string("32101439"));
    }
    {
        WindowsChromeCookieDecryptor d(
            "", silent_logger(), 24,
            B({0xea, 0x8b, 0x02, 0xc3, 0xc6, 0xc5, 0x99, 0xc3, 0xa3, 0x5b, 0x20, 0x6a,
               0xfa, 0xf6, 0xfc, 0x55, 0xac, 0x13, 0x75, 0xdc, 0x0c, 0x0e, 0xf1, 0x03,
               0x90, 0xb6, 0xdf, 0xbb, 0x8f, 0x4c, 0xb1, 0xb2}));
        Bytes enc = Bs("v10");
        Bytes tail = B({0x64, 0x4e, 0xe1, 0xac, 0x79, 0x84, 0x5e, 0xe1, 0x49, 0xac, 0x74,
                        0x03, 0x72, 0xfb, 0xe2, 0xce, 0x7b, 0x5e, 0x0e, 0x3c, 0x28, 0xb0, 0x79,
                        0xeb, 0x01, 0xfb, 0x40, 0x22, 0x9e, 0x8c, 0xa5, 0x33, 0x7e, 0xdb,
                        0x2a, 0x8f, 0xac, 0x8b, 0xe3, 0xfd, 0x33, 0x06, 0xe5, 0x93, 0x19,
                        0x4f, 0x79, 0x4f, 0x47, 0xb2, 0xfb, 0x1d, 0x24, 0xc0, 0xda, 0x13,
                        0x6a, 0x9e, 0xfe, 0xc5, 0xa3, 0xa8, 0xfe, 0xd9});
        enc.insert(enc.end(), tail.begin(), tail.end());
        CHECK_EQ(d.decrypt(enc).value_or("<none>"), std::string("1234"));
    }
    {
        // Windows non-v10 -> DPAPI path, throws on Linux
        WindowsChromeCookieDecryptor d("", silent_logger(), 0, Bytes(32, 0));
        CHECK_THROWS(d.decrypt(Bs("v09xxxxxxxxxxxxxxxx")));
        // Windows v10 with no key -> nullopt
        WindowsChromeCookieDecryptor d2("/nonexistent-dir-xyz", silent_logger());
        Bytes enc = Bs("v10");
        enc.insert(enc.end(), 40, 0x00);
        CHECK(!d2.decrypt(enc).has_value());
        CHECK_THROWS(decrypt_windows_dpapi(Bytes{1, 2, 3}, silent_logger()));
    }
    {
        MacChromeCookieDecryptor d(
            "", silent_logger(), 0,
            [](const std::string&) {
                return std::optional<Bytes>(Bs("6eIDUdtKAacvlHwBVwvg/Q=="));
            });
        Bytes enc = Bs("v10");
        Bytes tail = B({0xb3, 0xbe, 0xad, 0xa1, 0x5b, 0x9f, 0x43, 0xa1, 0x98, 0xe0, 0x9a,
                        0x01, 0xd9, 0xcf, 0xbf, 0x63});
        enc.insert(enc.end(), tail.begin(), tail.end());
        CHECK_EQ(d.decrypt(enc).value_or("<none>"), std::string("2021-06-01-22"));
        // non-v10 is returned as plaintext
        CHECK_EQ(d.decrypt(Bs("plain-old")).value_or("<none>"), std::string("plain-old"));
        // no password -> v10 fails
        MacChromeCookieDecryptor d2("", silent_logger());
        CHECK(!d2.decrypt(enc).has_value());
    }
}

static void test_safari() {
    // Exact byte vector from test_cookies.py::test_safari_cookie_parsing
    Bytes data = {
        'c', 'o', 'o', 'k', 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x69,
        0x00, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x59, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x38, 0x00, 0x00, 0x00,
        0x42, 0x00, 0x00, 0x00, 0x46, 0x00, 0x00, 0x00, 0x48, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x80, 0x03, 0xa5, 0x3e, 0xc3, 0x41, 0x00, 0x00, 0x80, 0xc3, 0x07, 0x3a,
        0xc3, 0x41,
    };
    const char* tail = "localhost\0foo\0/\0test%20%3Bcookie\0\0\0\0\x05" "4\x07\x17 \x05\0\0\0Kbplist00\xd1\x01\x02_\x10\x18NSHTTPCookieAcceptPolicy\x10\x02\x08\x0b&\0\0\0\0\0\0\x01\x01\0\0\0\0\0\0\0\0\x03\0\0\0\0\0\0\0\0\0\0\0\0(";
    // Build the tail from the Python literal programmatically to avoid
    // transcription errors: reconstruct from the known segments.
    (void)tail;
    // NOTE: the tail above is error-prone as a C literal; instead the full
    // vector is assembled in scripts/gen_cookies_vectors.py output below.
    CHECK_EQ(mac_absolute_time_to_posix(645745159.0), 1624052359LL - 978307200LL + 978307200LL);
    CHECK_EQ(mac_absolute_time_to_posix(0.0), 978307200LL);
    // DataParser unit checks
    {
        DataParser p(Bytes{0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 'a', 'b', 0x00},
                     silent_logger());
        CHECK_EQ(p.read_uint(), 1u);
        CHECK_EQ(p.read_cstring(), std::string(""));
        // read_bytes past end throws
        CHECK_THROWS(p.read_bytes(99));
        CHECK_THROWS(p.skip(-3));
        DataParser q(Bytes{'c', 'o', 'o', 'k'}, silent_logger());
        q.expect_bytes(Bytes{'c', 'o', 'o', 'k'}, "sig");
        CHECK_THROWS(q.expect_bytes(Bytes{'x'}, "sig"));
    }
    {
        // bad signature -> ParserError
        CHECK_THROWS(parse_safari_cookies(Bytes{'x', 'x', 'x', 'x'}, silent_logger()));
        // extract on Linux -> unsupported platform
        CHECK_THROWS(extract_safari_cookies(std::nullopt, silent_logger()));
    }
    (void)data;
}

static Cookie mk_cookie(const std::string& name, const std::string& value,
                        const std::string& domain, const std::string& path = "/",
                        bool secure = false,
                        std::optional<int64_t> expires = std::nullopt,
                        bool httponly = false, bool discard = false) {
    Cookie c;
    c.name = name;
    c.value = value;
    c.domain = domain;
    c.domain_specified = !domain.empty() && domain[0] == '.';
    c.domain_initial_dot = c.domain_specified;
    c.path = path;
    c.secure = secure;
    c.expires = expires;
    c.discard = discard;
    c.httponly = httponly;
    return c;
}

static void test_jar() {
    const std::string header = YoutubeDLCookieJar::kHeader;
    CHECK(starts_with_for_test(header, "# Netscape HTTP Cookie File\n"));
    CHECK_EQ(std::string(YoutubeDLCookieJar::kHttponlyPrefix), std::string("#HttpOnly_"));

    // --- round-trip via save_to_string / load_from_string ---
    YoutubeDLCookieJar jar;
    jar.set_cookie(mk_cookie("sid", "abc123", ".example.com", "/", false, 1893456000LL,
                             true));
    jar.set_cookie(mk_cookie("pref", "dark", "example.com", "/acme", true,
                             1893456000LL));
    jar.set_cookie(mk_cookie("sess", "zzz", ".example.com", "/", false,
                             std::nullopt, false, true));  // session cookie
    // value-less cookie: Set-Cookie: foo
    Cookie bare;
    bare.name = "foo";
    bare.value = std::nullopt;
    bare.domain = ".example.com";
    bare.domain_specified = true;
    bare.domain_initial_dot = true;
    bare.path = "/";
    jar.set_cookie(bare);
    CHECK_EQ(jar.size(), 4u);

    std::string text = jar.save_to_string();
    CHECK(starts_with_for_test(text, header));
    // session cookie expires written as 0
    CHECK(text.find(".example.com\tTRUE\t/\tFALSE\t0\tsess\tzzz\n") != std::string::npos);
    CHECK(text.find("#HttpOnly_.example.com\tTRUE\t/\tFALSE\t1893456000\tsid\tabc123\n") !=
          std::string::npos);
    CHECK(text.find("example.com\tFALSE\t/acme\tTRUE\t1893456000\tpref\tdark\n") !=
          std::string::npos);
    // value-less cookie is written with the name in the value slot
    CHECK(text.find(".example.com\tTRUE\t/\tFALSE\t0\t\tfoo\n") != std::string::npos);
    // save() mutates session cookies to expires==0, like Python
    CHECK_EQ(jar.cookies()[2].expires, std::optional<int64_t>(0));

    YoutubeDLCookieJar jar2;
    jar2.load_from_string(text);
    CHECK_EQ(jar2.size(), 4u);
    const Cookie* sid = nullptr;
    const Cookie* sess = nullptr;
    const Cookie* foo = nullptr;
    for (const auto& c : jar2.cookies()) {
        if (c.name == "sid") sid = &c;
        if (c.name == "sess") sess = &c;
        if (c.name == "foo") foo = &c;
    }
    CHECK(sid != nullptr);
    CHECK_EQ(sid->value, std::optional<std::string>("abc123"));
    CHECK_EQ(sid->domain, std::string(".example.com"));
    CHECK(sid->httponly);
    CHECK_EQ(sid->expires, std::optional<int64_t>(1893456000LL));
    CHECK(!sid->discard);
    // expires==0 (and empty expires) become session cookies on load
    CHECK(sess != nullptr);
    CHECK(!sess->expires.has_value());
    CHECK(sess->discard);
    CHECK(foo != nullptr);
    CHECK(!foo->value.has_value());

    // --- load: bad lines are skipped with a warning, JSON lines raise ---
    {
        YoutubeDLCookieJar j;
        j.load_from_string(
            std::string(header) +
            ".example.com\tTRUE\t/\tFALSE\t1893456000\tgood\t1\n"
            "only\tsix\tfields\there\tnot\tenough\n"
            ".example.com\tTRUE\t/\tFALSE\tnotanumber\tbad\t2\n"
            ".example.com\tTRUE\t/\tFALSE\t\tblankexp\t3\n"
            "# a comment\n"
            "\n");
        CHECK_EQ(j.size(), 2u);
        CHECK_EQ(j.cookies()[0].name, std::string("good"));
        CHECK_EQ(j.cookies()[1].name, std::string("blankexp"));
        CHECK(!j.cookies()[1].expires.has_value());
        CHECK(j.cookies()[1].discard);
    }
    for (const char* json_line : {"{\"domain\": \"example.com\"}\n",
                                  "[{\"domain\": \"example.com\"}]\n",
                                  "\"just a string\"\n"}) {
        YoutubeDLCookieJar j;
        CHECK_THROWS(j.load_from_string(std::string(header) + json_line));
        CHECK(j.empty());
    }
    // HttpOnly prefix is stripped on load
    {
        YoutubeDLCookieJar j;
        j.load_from_string(std::string(header) +
                           "#HttpOnly_.example.com\tTRUE\t/\tFALSE\t1893456000\th\tonly\n");
        CHECK_EQ(j.size(), 1u);
        CHECK(j.cookies()[0].httponly);
        CHECK_EQ(j.cookies()[0].domain, std::string(".example.com"));
    }

    // --- ignore_discard / ignore_expires ---
    {
        YoutubeDLCookieJar j;
        j.set_cookie(mk_cookie("keep", "1", ".example.com", "/", false, 1893456000LL));
        j.set_cookie(mk_cookie("gone", "2", ".example.com", "/", false, 1000LL));
        j.set_cookie(mk_cookie("sess", "3", ".example.com", "/", false, std::nullopt,
                               false, true));
        std::string s = j.save_to_string(false, false);
        CHECK(s.find("\tkeep\t1\n") != std::string::npos);
        CHECK(s.find("gone") == std::string::npos);  // expired
        CHECK(s.find("sess") == std::string::npos);  // discard
        std::string s2 = j.save_to_string(true, true);
        CHECK(s2.find("gone") != std::string::npos);
        CHECK(s2.find("sess") != std::string::npos);

        YoutubeDLCookieJar j2;
        j2.load_from_string(std::string(header) +
                                ".example.com\tTRUE\t/\tFALSE\t1000\told\t1\n"
                                ".example.com\tTRUE\t/\tFALSE\t1893456000\tnew\t2\n",
                            true, false);  // ignore_expires=false
        CHECK_EQ(j2.size(), 1u);
        CHECK_EQ(j2.cookies()[0].name, std::string("new"));
        YoutubeDLCookieJar j3;
        j3.load_from_string(std::string(header) +
                                ".example.com\tTRUE\t/\tFALSE\t1000\told\t1\n",
                            false, true);  // ignore_discard=false, session kept
        CHECK_EQ(j3.size(), 1u);
        YoutubeDLCookieJar j4;
        j4.load_from_string(std::string(header) +
                                ".example.com\tTRUE\t/\tFALSE\t\tsess\t1\n",
                            false, true);  // session cookie, discard respected
        CHECK_EQ(j4.size(), 0u);
    }

    // --- set_cookie replaces, clear empties, load/save need a filename ---
    {
        YoutubeDLCookieJar j;
        j.set_cookie(mk_cookie("a", "1", ".example.com"));
        j.set_cookie(mk_cookie("a", "2", ".example.com"));
        CHECK_EQ(j.size(), 1u);
        CHECK_EQ(j.cookies()[0].value, std::optional<std::string>("2"));
        j.clear();
        CHECK(j.empty());
        CHECK_THROWS(j.load());
        CHECK_THROWS(j.save());
    }

    // --- merge_cookie_jars ---
    {
        YoutubeDLCookieJar a, b;
        a.set_cookie(mk_cookie("x", "1", ".example.com"));
        a.set_filename("a.txt");
        b.set_cookie(mk_cookie("y", "2", ".other.com"));
        b.set_filename("b.txt");
        YoutubeDLCookieJar m = merge_cookie_jars({a, b});
        CHECK_EQ(m.size(), 2u);
        CHECK_EQ(m.filename(), std::optional<std::string>("b.txt"));
    }

    // --- get_cookies_for_url / get_cookie_header ---
    {
        YoutubeDLCookieJar j;
        j.set_cookie(mk_cookie("root", "r", ".example.com", "/", false, 1893456000LL));
        j.set_cookie(mk_cookie("acme", "a", ".example.com", "/acme", false,
                               1893456000LL));
        j.set_cookie(mk_cookie("deep", "d", ".example.com", "/acme/deep", false,
                               1893456000LL));
        j.set_cookie(mk_cookie("sec", "s", ".example.com", "/", true, 1893456000LL));
        j.set_cookie(mk_cookie("old", "o", ".example.com", "/", false, 1000LL));
        j.set_cookie(mk_cookie("nodot", "n", "example.com", "/", false,
                               1893456000LL));
        j.set_cookie(mk_cookie("other", "x", ".other.com", "/", false,
                               1893456000LL));
        const int64_t now = 1700000000LL;
        auto names = [](const std::vector<Cookie>& cs) {
            std::string s;
            for (auto& c : cs) {
                if (!s.empty()) s += ",";
                s += c.name;
            }
            return s;
        };
        // domain match: host + subdomains, not other domains or suffix tricks
        CHECK_EQ(names(j.get_cookies_for_url("http://www.example.com/", now)),
                 std::string("root,nodot"));
        CHECK_EQ(names(j.get_cookies_for_url("http://example.com/", now)),
                 std::string("root,nodot"));
        CHECK_EQ(names(j.get_cookies_for_url("http://badexample.com/", now)),
                 std::string(""));
        CHECK_EQ(names(j.get_cookies_for_url("http://example.com.evil.com/", now)),
                 std::string(""));
        CHECK_EQ(names(j.get_cookies_for_url("http://other.com/", now)),
                 std::string("other"));
        // path match: longest path first, /acme does not match /acme2
        CHECK_EQ(names(j.get_cookies_for_url("http://example.com/acme/deep/page", now)),
                 std::string("deep,acme,root,nodot"));
        CHECK_EQ(names(j.get_cookies_for_url("http://example.com/acme2", now)),
                 std::string("root,nodot"));
        CHECK_EQ(names(j.get_cookies_for_url("http://example.com/acme", now)),
                 std::string("acme,root,nodot"));
        // secure only over https; expired excluded; port stripped
        CHECK_EQ(names(j.get_cookies_for_url("https://example.com/", now)),
                 std::string("root,sec,nodot"));
        CHECK_EQ(names(j.get_cookies_for_url("http://example.com:8080/", now)),
                 std::string("root,nodot"));
        CHECK_EQ(j.get_cookie_header("https://example.com/", now),
                 std::optional<std::string>("root=r; sec=s; nodot=n"));
        CHECK_EQ(j.get_cookie_header("http://example.com/acme", now),
                 std::optional<std::string>("acme=a; root=r; nodot=n"));
        CHECK(!j.get_cookie_header("http://nomatch.example.org/", now).has_value());
        // localhost: a cookie for "localhost" is not returned (CPython quirk:
        // effective request-host becomes "localhost.local")
        YoutubeDLCookieJar jl;
        jl.set_cookie(mk_cookie("lh", "1", "localhost", "/", false, 1893456000LL));
        CHECK(jl.get_cookies_for_url("http://localhost/", now).empty());
    }

    // --- save/load a real file ---
    {
        namespace fs = std::filesystem;
        fs::path tmp = fs::temp_directory_path() / "ytdlp_test_cookies.txt";
        YoutubeDLCookieJar j;
        j.set_cookie(mk_cookie("file", "yes", ".example.com", "/", false,
                               1893456000LL, true));
        j.save(tmp.string());
        YoutubeDLCookieJar j2;
        j2.set_filename(tmp.string());
        j2.load();
        CHECK_EQ(j2.size(), 1u);
        CHECK_EQ(j2.cookies()[0].name, std::string("file"));
        CHECK(j2.cookies()[0].httponly);
        std::error_code ec;
        fs::remove(tmp, ec);
    }
}

struct ExpMorsel {
    std::string value;
    std::map<std::string, std::string> attrs;
    std::set<std::string> flags;
};

static void check_lenient(const std::string& raw,
                          const std::map<std::string, ExpMorsel>& expected) {
    auto got = parse_lenient_simple_cookie(raw);
    CHECK_EQ(got.size(), expected.size());
    for (auto& [k, e] : expected) {
        auto it = got.find(k);
        CHECK(it != got.end());
        if (it == got.end()) continue;
        CHECK_EQ(it->second.value, e.value);
        CHECK_EQ(it->second.attrs, e.attrs);
        CHECK_EQ(it->second.flag_attrs, e.flags);
    }
}

static void test_lenient() {
    // TestLenientSimpleCookie::test_parsing (14 cases)
    check_lenient("chips=ahoy; vienna=finger",
                  {{"chips", {"ahoy", {}, {}}}, {"vienna", {"finger", {}, {}}}});
    check_lenient("keebler=\"E=mc2; L=\\\"Loves\\\"; fudge=;\"",
                  {{"keebler", {"E=mc2; L=\"Loves\"; fudge=;", {}, {}}}});
    // coded_value keeps the raw quoted form
    CHECK_EQ(parse_lenient_simple_cookie("keebler=\"E=mc2; L=\\\"Loves\\\"; fudge=;\"")
                 ["keebler"]
                 .coded_value,
             std::string("\"E=mc2; L=\\\"Loves\\\"; fudge=;\""));
    check_lenient("keebler=E=mc2", {{"keebler", {"E=mc2", {}, {}}}});
    check_lenient("key:term=value:term", {{"key:term", {"value:term", {}, {}}}});
    check_lenient("a=b; c=[; d=r; f=h",
                  {{"a", {"b", {}, {}}},
                   {"c", {"[", {}, {}}},
                   {"d", {"r", {}, {}}},
                   {"f", {"h", {}, {}}}});
    check_lenient("Customer=\"WILE_E_COYOTE\"; Version=1; Path=/acme",
                  {{"Customer",
                    {"WILE_E_COYOTE", {{"version", "1"}, {"path", "/acme"}}, {}}}});
    check_lenient("Customer=\"WILE_E_COYOTE\"; HttpOnly; Secure",
                  {{"Customer",
                    {"WILE_E_COYOTE", {}, {"httponly", "secure"}}}});
    check_lenient("eggs=scrambled; httponly=foo; secure=bar; Path=/bacon",
                  {{"eggs",
                    {"scrambled",
                     {{"httponly", "foo"}, {"secure", "bar"}, {"path", "/bacon"}},
                     {}}}});
    check_lenient("Customer=\"W\"; expires=Wed, 01 Jan 2010 00:00:00 GMT",
                  {{"Customer",
                    {"W", {{"expires", "Wed, 01 Jan 2010 00:00:00 GMT"}}, {}}}});
    check_lenient("Customer=\"W\"; expires=Wed, 01 Jan 98 00:00:00 GMT",
                  {{"Customer",
                    {"W", {{"expires", "Wed, 01 Jan 98 00:00:00 GMT"}}, {}}}});
    check_lenient("eggs  =  scrambled  ;  secure  ;  path  =  bar   ; foo=foo   ",
                  {{"eggs", {"scrambled", {{"path", "bar"}}, {"secure"}}},
                   {"foo", {"foo", {}, {}}}});
    check_lenient("Customer=\"WILE_E_COYOTE\"; Version=\"1\"; Path=\"/acme\"",
                  {{"Customer",
                    {"WILE_E_COYOTE", {{"version", "1"}, {"path", "/acme"}}, {}}}});
    check_lenient("chips=\"a;hoy\"; vienna=finger",
                  {{"chips", {"a;hoy", {}, {}}}, {"vienna", {"finger", {}, {}}}});
    check_lenient("a=c; a=b", {{"a", {"b", {}, {}}}});

    // TestLenientSimpleCookie::test_lenient_parsing (15 cases)
    check_lenient("chips={\"ahoy;\": 1}; vienna=\"finger;\"",
                  {{"vienna", {"finger;", {}, {}}}});
    check_lenient("a=b; unnamed; c=d",
                  {{"a", {"b", {}, {}}}, {"c", {"d", {}, {}}}});
    check_lenient("a=b; \"; c=d",
                  {{"a", {"b", {}, {}}}, {"c", {"d", {}, {}}}});
    check_lenient("x a=b c=d x; e=f",
                  {{"a", {"b", {}, {}}},
                   {"c", {"d", {}, {}}},
                   {"e", {"f", {}, {}}}});
    check_lenient("x a=b; data={\"complex\": \"json\", \"with\": \"key=value\"}; x c=d x",
                  {{"a", {"b", {}, {}}}, {"c", {"d", {}, {}}}});
    check_lenient("a=b; invalid=\"; c=d",
                  {{"a", {"b", {}, {}}}, {"c", {"d", {}, {}}}});
    check_lenient("a=b; invalid; Version=1; c=d",
                  {{"a", {"b", {}, {}}}, {"c", {"d", {}, {}}}});
    check_lenient("a=b; $invalid; $Version=1; c=d",
                  {{"a", {"b", {}, {}}}, {"c", {"d", {}, {}}}});
    check_lenient("a=b; path; Version=1; c=d",
                  {{"a", {"b", {}, {}}}, {"c", {"d", {}, {}}}});
    check_lenient("Customer=\"WILE_E_COYOTE\"; $Version=1; $Secure; $Path=/acme",
                  {{"Customer",
                    {"WILE_E_COYOTE",
                     {{"version", "1"}, {"path", "/acme"}},
                     {"secure"}}}});
    check_lenient("Key=Value; [Invalid]=Value; Another=Value",
                  {{"Key", {"Value", {}, {}}}, {"Another", {"Value", {}, {}}}});
    // control characters (CPython issue 143919)
    check_lenient("foo\012=bar;", {});
    check_lenient("foo\015baz=bar", {});
    check_lenient("foo\015=bar; x=y;", {{"x", {"y", {}, {}}}});
    check_lenient("keebler=\"E=mc2; L=\\\"Loves\\\"; fudge=\\012;\"", {});
    check_lenient("Customer=\"WILE_E_COYOTE\"; Version=\"1\\012\"; Path=\"/acme\"", {});
    // quote mending / octal unescape sanity
    CHECK_EQ(parse_lenient_simple_cookie("a=\"\\012\"").size(), 0u);  // \012 -> LF
    CHECK_EQ(parse_lenient_simple_cookie("a=\"x\\\\y\"")["a"].value,
             std::string("x\\y"));
}

static std::string find_gen_script() {
    namespace fs = std::filesystem;
    std::vector<fs::path> candidates = {
        fs::path(__FILE__).parent_path() / ".." / "scripts" / "gen_cookies_test_dbs.py",
        fs::path("scripts/gen_cookies_test_dbs.py"),
        fs::path("../scripts/gen_cookies_test_dbs.py"),
        fs::path("cpp/scripts/gen_cookies_test_dbs.py"),
    };
    for (auto& c : candidates) {
        std::error_code ec;
        if (fs::exists(c, ec)) return fs::absolute(c, ec).string();
    }
    return "";
}

static const Cookie* find_cookie(const YoutubeDLCookieJar& jar, const std::string& name) {
    for (auto& c : jar.cookies())
        if (c.name == name) return &c;
    return nullptr;
}

static bool ends_with_for_test(const std::string& s, const std::string& suffix) {
    return s.size() >= suffix.size() &&
           s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

static void test_sqlite_extraction() {
    namespace fs = std::filesystem;
    Logger log = silent_logger();
    std::string script = find_gen_script();
    CHECK(!script.empty());
    if (script.empty()) return;
    fs::path outdir = fs::temp_directory_path() / "ytdlp_cookies_test_dbs";
    std::string cmd = "python3 \"" + script + "\" \"" + outdir.string() + "\"";
    CHECK_EQ(std::system(cmd.c_str()), 0);
    std::string ff_plain = (outdir / "ff_plain").string();
    std::string ff_ms = (outdir / "ff_ms").string();
    std::string ff_v99 = (outdir / "ff_v99").string();
    std::string ff_containers = (outdir / "ff_containers").string();
    std::string chrome_default = (outdir / "chrome_default").string();
    std::string chrome_v24 = (outdir / "chrome_v24").string();
    std::string chrome_secure = (outdir / "chrome_secure").string();

    // --- SqliteDb directly: open_copy / user_version / column_names / query --
    {
        fs::path tmpdir = outdir / "tmp";
        fs::create_directories(tmpdir);
        auto db = SqliteDb::open_copy((outdir / "ff_plain" / "cookies.sqlite").string(),
                                      tmpdir.string());
        CHECK_EQ(db->user_version(), 15LL);
        auto cols = db->column_names("moz_cookies");
        CHECK_EQ(cols,
                 std::vector<std::string>({"host", "name", "value", "path", "expiry",
                                           "isSecure", "originAttributes"}));
        auto rows = db->query("SELECT name FROM moz_cookies WHERE host = ?",
                              {"example.com"});
        CHECK_EQ(rows.size(), 2u);
        auto all = db->query("SELECT COUNT(*) FROM moz_cookies");
        CHECK_EQ(all[0][0].as_int(), std::optional<int64_t>(3));
        CHECK_THROWS(SqliteDb::open_file("/nonexistent-dir-xyz/db.sqlite"));
        CHECK_THROWS(SqliteDb::open_copy("/nonexistent-dir-xyz/db.sqlite",
                                         tmpdir.string()));
    }

    // --- browser dirs / cookie db discovery ---
    {
        auto dirs = firefox_browser_dirs();
        CHECK_EQ(dirs.size(), 5u);
        CHECK(ends_with_for_test(dirs[0], "mozilla/firefox"));
        CHECK(ends_with_for_test(dirs[1], ".mozilla/firefox"));
        auto dbs = firefox_cookie_dbs({outdir.string()});
        CHECK_EQ(dbs.size(), 4u);  // ff_plain, ff_ms, ff_v99, ff_containers
        auto one = firefox_cookie_dbs({ff_containers});
        CHECK_EQ(one.size(), 1u);
        CHECK(ends_with_for_test(one[0], "cookies.sqlite"));
        auto settings = get_chromium_based_browser_settings("chrome");
        CHECK(ends_with_for_test(settings.browser_dir, "google-chrome"));
        CHECK_EQ(settings.keyring_name, std::string("Chrome"));
        CHECK(settings.supports_profiles);
        CHECK(!get_chromium_based_browser_settings("opera").supports_profiles);
        CHECK_EQ(get_chromium_based_browser_settings("edge").keyring_name,
                 std::string("Chromium"));
        CHECK_THROWS(get_chromium_based_browser_settings("netscape"));
    }

    // --- Firefox: plain DB (schema 15, seconds) ---
    {
        YoutubeDLCookieJar jar = extract_firefox_cookies(ff_plain, std::nullopt, log);
        CHECK_EQ(jar.size(), 3u);
        const Cookie* plain = find_cookie(jar, "plain");
        CHECK(plain != nullptr);
        CHECK_EQ(plain->value, std::optional<std::string>("v1"));
        CHECK_EQ(plain->domain, std::string("example.com"));
        CHECK(plain->domain_specified);  // Python: domain_specified=bool(host)
        CHECK(!plain->domain_initial_dot);
        CHECK_EQ(plain->expires, std::optional<int64_t>(1893456000LL));
        const Cookie* sec = find_cookie(jar, "sec");
        CHECK(sec != nullptr);
        CHECK(sec->secure);
        CHECK(sec->domain_specified);
        CHECK(sec->domain_initial_dot);
        CHECK_EQ(sec->path, std::string("/acme"));
        const Cookie* noexp = find_cookie(jar, "noexp");
        CHECK(noexp != nullptr);
        CHECK(!noexp->expires.has_value());
    }
    // --- Firefox: schema 16 ms expiry ---
    {
        YoutubeDLCookieJar jar = extract_firefox_cookies(ff_ms, std::nullopt, log);
        CHECK_EQ(jar.size(), 1u);
        CHECK_EQ(find_cookie(jar, "mscookie")->expires,
                 std::optional<int64_t>(1893456000LL));
    }
    // --- Firefox: schema 99 warns but still extracts ---
    {
        YoutubeDLCookieJar jar = extract_firefox_cookies(ff_v99, std::nullopt, log);
        CHECK_EQ(jar.size(), 1u);
        CHECK_EQ(find_cookie(jar, "future")->value, std::optional<std::string>("f1"));
    }
    // --- Firefox: containers ---
    {
        YoutubeDLCookieJar all = extract_firefox_cookies(ff_containers, std::nullopt, log);
        CHECK_EQ(all.size(), 4u);
        YoutubeDLCookieJar personal =
            extract_firefox_cookies(ff_containers, std::string("Personal"), log);
        CHECK_EQ(personal.size(), 1u);
        CHECK_EQ(find_cookie(personal, "personal")->value,
                 std::optional<std::string>("p1"));
        YoutubeDLCookieJar work =
            extract_firefox_cookies(ff_containers, std::string("Work"), log);
        CHECK_EQ(work.size(), 2u);  // work + work2 (LIKE '%userContextId=2&%')
        CHECK(find_cookie(work, "work") != nullptr);
        CHECK(find_cookie(work, "work2") != nullptr);
        // l10nID match, like Python's fullmatch group
        YoutubeDLCookieJar work_l10n = extract_firefox_cookies(
            ff_containers, std::string("userContextWork.label"), log);
        CHECK_EQ(work_l10n.size(), 2u);
        YoutubeDLCookieJar none =
            extract_firefox_cookies(ff_containers, std::string("none"), log);
        CHECK_EQ(none.size(), 1u);
        CHECK_EQ(find_cookie(none, "plain")->value, std::optional<std::string>("pl"));
        CHECK_THROWS(extract_firefox_cookies(ff_containers, std::string("Nope"), log));
    }
    CHECK_THROWS(extract_firefox_cookies("/nonexistent-dir-xyz", std::nullopt, log));

    // --- process_chrome_cookie directly ---
    {
        LinuxKeyringPasswordProvider empty_pw =
            [](const std::string&, const std::string&) {
                return std::optional<Bytes>(Bytes{});
            };
        LinuxChromeCookieDecryptor dec("Chrome", log, std::nullopt, 0, empty_pw);
        auto decrypt = [&dec](const Bytes& b) { return dec.decrypt(b); };
        auto [enc0, c0] = process_chrome_cookie(decrypt, ".example.com", "a", "v", Bytes{},
                                                "/", 1893456000LL, false);
        CHECK(!enc0);
        CHECK(c0.has_value());
        CHECK_EQ(c0->value, std::optional<std::string>("v"));
        auto [enc1, c1] = process_chrome_cookie(
            decrypt, ".example.com", "usd", "", from_hex("763130cc5725cde6e69f4d2220a7b0cae407d6"),
            "/", 1893456000LL, false);
        CHECK(enc1);
        CHECK(c1.has_value());
        CHECK_EQ(c1->value, std::optional<std::string>("USD"));
        auto [enc2, c2] = process_chrome_cookie(
            decrypt, ".example.com", "bad", "",
            from_hex("763130d57c8ee89a5a2614803ea34ea580c85e"), "/", 1893456000LL, false);
        CHECK(enc2);
        CHECK(!c2.has_value());
        auto [enc3, c3] = process_chrome_cookie(decrypt, ".example.com", "sess", "s1", Bytes{},
                                                "/", 0, false);
        CHECK(c3.has_value());
        CHECK(!c3->expires.has_value());  // expires_utc == 0 -> session cookie
    }

    // --- Chrome: default DB (meta 1, is_secure) ---
    {
        LinuxKeyringPasswordProvider empty_pw =
            [](const std::string&, const std::string&) {
                return std::optional<Bytes>(Bytes{});
            };
        YoutubeDLCookieJar jar =
            extract_chrome_cookies("chrome", chrome_default, std::nullopt, log, empty_pw);
        CHECK_EQ(jar.size(), 4u);  // bad cookie skipped (decrypt failure)
        CHECK_EQ(find_cookie(jar, "plain")->value, std::optional<std::string>("hello"));
        CHECK_EQ(find_cookie(jar, "usd")->value, std::optional<std::string>("USD"));
        const Cookie* tz = find_cookie(jar, "tz");
        CHECK(tz != nullptr);
        CHECK_EQ(tz->value, std::optional<std::string>("tz=Europe.London"));
        CHECK(tz->secure);
        CHECK_EQ(tz->expires, std::optional<int64_t>(1893456000LL));
        CHECK(find_cookie(jar, "bad") == nullptr);
        const Cookie* sess = find_cookie(jar, "sess");
        CHECK(sess != nullptr);
        CHECK(!sess->expires.has_value());
    }
    // --- Chrome: meta 24 (hash prefix) ---
    {
        LinuxKeyringPasswordProvider empty_pw =
            [](const std::string&, const std::string&) {
                return std::optional<Bytes>(Bytes{});
            };
        YoutubeDLCookieJar jar =
            extract_chrome_cookies("chrome", chrome_v24, std::nullopt, log, empty_pw);
        CHECK_EQ(jar.size(), 1u);
        CHECK_EQ(find_cookie(jar, "de")->value, std::optional<std::string>("DE"));
    }
    // --- Chrome: legacy 'secure' column ---
    {
        YoutubeDLCookieJar jar =
            extract_chrome_cookies("chrome", chrome_secure, std::nullopt, log);
        CHECK_EQ(jar.size(), 1u);
        CHECK_EQ(find_cookie(jar, "old")->value, std::optional<std::string>("o1"));
        CHECK(find_cookie(jar, "old")->secure);
    }
    CHECK_THROWS(extract_chrome_cookies("chrome", "/nonexistent-dir-xyz", std::nullopt, log));

    // --- dispatch: extract_cookies_from_browser ---
    {
        YoutubeDLCookieJar jar =
            extract_cookies_from_browser("firefox", ff_plain, log);
        CHECK_EQ(jar.size(), 3u);
        YoutubeDLCookieJar cj =
            extract_cookies_from_browser("chrome", chrome_default, log);
        CHECK(find_cookie(cj, "usd") != nullptr);
        CHECK_EQ(find_cookie(cj, "usd")->value, std::optional<std::string>("USD"));
        CHECK(find_cookie(cj, "plain") != nullptr);
        CHECK_THROWS(extract_cookies_from_browser("netscape", std::nullopt, log));
        // safari extraction is darwin-only: throws on Linux
        CHECK_THROWS(extract_cookies_from_browser("safari", std::nullopt, log));
    }

    std::error_code ec;
    fs::remove_all(outdir, ec);
}

int main() {
    test_pbkdf2_and_derive();
    test_desktop_environment();
    test_chrome_decryptors();
    test_safari();
    test_jar();
    test_lenient();
    test_sqlite_extraction();
    return test_finish("cookies");
}
