// Port of yt_dlp/cookies.py (HEAD 2dac3f3, 2026.12.06).
// C++17. Only OpenSSL (PBKDF2) and dlopen'd libsqlite3 are used beyond libc++.
// Notes / deliberate deviations are marked "DEVIATION" in the .cpp files.
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "aes.hpp"

namespace ytdlp {

// ---- logging -------------------------------------------------------------
// Minimal logger: Python uses YDLLogger (debug/info/warning/error).
// warning(msg, only_once=true) dedupes by message, like YDLLogger.
struct Logger {
    std::function<void(const std::string&)> debug_fn;
    std::function<void(const std::string&)> info_fn;
    std::function<void(const std::string&)> warning_fn;
    std::function<void(const std::string&)> error_fn;
    std::shared_ptr<std::set<std::string>> seen_warnings =
        std::make_shared<std::set<std::string>>();
    void debug(const std::string& m) const { if (debug_fn) debug_fn(m); }
    void info(const std::string& m) const { if (info_fn) info_fn(m); }
    void warning(const std::string& m, bool only_once = false) const {
        if (only_once) {
            if (!seen_warnings->insert(m).second) return;
        }
        if (warning_fn) warning_fn(m);
    }
    void error(const std::string& m) const { if (error_fn) error_fn(m); }
    static Logger silent();
    // error() throws std::runtime_error (mirrors the test Logger in test_cookies.py)
    static Logger throwing();
};

bool is_valid_utf8(const std::string& s);
bool is_valid_utf8(const Bytes& b);
std::string bytes_to_string(const Bytes& b);
Bytes string_to_bytes(const std::string& s);
std::string base64_decode_str(const std::string& s);  // throws on bad input
Bytes base64_decode_bytes(const std::string& s);
std::string base64_encode_bytes(const Bytes& b);
std::string expand_path(const std::string& p);  // ~ and $VAR expansion
std::string config_home();                       // XDG_CONFIG_HOME or ~/.config

// ---- PBKDF2 --------------------------------------------------------------
// hashlib.pbkdf2_hmac('sha1', ...) via OpenSSL PKCS5_PBKDF2_HMAC_SHA1.
Bytes pbkdf2_sha1(const Bytes& password, const Bytes& salt, int iterations, int key_length);

// ---- AES cookie decryption ------------------------------------------------
std::optional<std::string> decrypt_aes_cbc_multi(
    const Bytes& ciphertext, const std::vector<Bytes>& keys, const Logger& logger,
    const Bytes& initialization_vector = Bytes(16, ' '), bool hash_prefix = false);
std::optional<std::string> decrypt_aes_gcm(
    const Bytes& ciphertext, const Bytes& key, const Bytes& nonce,
    const Bytes& authentication_tag, const Logger& logger, bool hash_prefix = false);

// DPAPI: Windows-only. On Linux this always throws std::runtime_error
// (Python raises DownloadError via ctypes CryptUnprotectData).
Bytes decrypt_windows_dpapi(const Bytes& ciphertext, const Logger& logger);

// Local State -> DPAPI-encrypted v10 key payload (prefix "DPAPI" stripped).
// Returns nullopt if no Local State / no key / bad prefix. Does NOT call DPAPI.
std::optional<Bytes> get_windows_v10_key_encrypted(const std::string& browser_root,
                                                   const Logger& logger);
// Full _get_windows_v10_key: throws (DPAPI unavailable on Linux) when a
// payload exists, nullopt when there is no key at all.
std::optional<Bytes> get_windows_v10_key(const std::string& browser_root,
                                         const Logger& logger);

struct CookieCounts { int v10 = 0, v11 = 0, other = 0; };

// Password providers (injection points; Python monkeypatches module globals).
// Linux: returns nullopt for BASICTEXT (no password), otherwise the password
// bytes (possibly empty). Default stub: BASICTEXT -> nullopt, else empty bytes
// (kwallet-query / secretstorage are not available/verified on this VM).
using LinuxKeyringPasswordProvider =
    std::function<std::optional<Bytes>(const std::string& browser_keyring_name,
                                       const std::string& keyring)>;
// Mac: nullopt when the keychain lookup fails. Default stub: nullopt.
using MacKeyringPasswordProvider =
    std::function<std::optional<Bytes>(const std::string& browser_keyring_name)>;

class LinuxChromeCookieDecryptor {
public:
    LinuxChromeCookieDecryptor(std::string browser_keyring_name, Logger logger,
                               std::optional<std::string> keyring = std::nullopt,
                               int meta_version = 0,
                               LinuxKeyringPasswordProvider password_provider = nullptr);
    static Bytes derive_key(const Bytes& password);  // PBKDF2-SHA1, saltysalt, 1 iter, 16B
    std::optional<std::string> decrypt(const Bytes& encrypted_value);
    const CookieCounts& counts() const { return counts_; }
    Bytes v10_key() const { return v10_key_; }
    Bytes empty_key() const { return empty_key_; }

private:
    std::string browser_keyring_name_;
    Logger logger_;
    std::optional<std::string> keyring_;
    int meta_version_;
    LinuxKeyringPasswordProvider password_provider_;
    Bytes v10_key_, empty_key_;
    mutable std::optional<std::optional<Bytes>> v11_key_cache_;
    CookieCounts counts_;
    std::optional<Bytes> v11_key();
};

class MacChromeCookieDecryptor {
public:
    MacChromeCookieDecryptor(std::string browser_keyring_name, Logger logger,
                             int meta_version = 0,
                             MacKeyringPasswordProvider password_provider = nullptr);
    static Bytes derive_key(const Bytes& password);  // PBKDF2-SHA1, saltysalt, 1003 iter, 16B
    // Non-v10 values are returned as-is (plaintext "old data"), like Python.
    std::optional<std::string> decrypt(const Bytes& encrypted_value);
    const CookieCounts& counts() const { return counts_; }
    std::optional<Bytes> v10_key() const { return v10_key_; }

private:
    std::string browser_keyring_name_;
    Logger logger_;
    int meta_version_;
    std::optional<Bytes> v10_key_;
    CookieCounts counts_;
};

class WindowsChromeCookieDecryptor {
public:
    // v10_key: injected key (Python tests monkeypatch _get_windows_v10_key).
    // If nullopt, derived from browser_root's Local State (DPAPI -> unavailable
    // on Linux, so the key stays nullopt).
    WindowsChromeCookieDecryptor(std::string browser_root, Logger logger,
                                 int meta_version = 0,
                                 std::optional<Bytes> v10_key = std::nullopt);
    std::optional<std::string> decrypt(const Bytes& encrypted_value);
    const CookieCounts& counts() const { return counts_; }
    std::optional<Bytes> v10_key() const { return v10_key_; }

private:
    std::string browser_root_;
    Logger logger_;
    int meta_version_;
    std::optional<Bytes> v10_key_;
    CookieCounts counts_;
};

// ---- Linux desktop environment / keyring ----------------------------------
enum class LinuxDesktopEnvironment {
    OTHER, CINNAMON, DEEPIN, GNOME, KDE3, KDE4, KDE5, KDE6, PANTHEON, UKUI, UNITY, XFCE, LXQT
};
enum class LinuxKeyring { KWALLET, KWALLET5, KWALLET6, GNOMEKEYRING, BASICTEXT };
std::string to_string(LinuxDesktopEnvironment e);
std::string to_string(LinuxKeyring k);
inline const char* const SUPPORTED_KEYRINGS[] = {
    "KWALLET", "KWALLET5", "KWALLET6", "GNOMEKEYRING", "BASICTEXT"};

LinuxDesktopEnvironment get_linux_desktop_environment(
    const std::map<std::string, std::string>& env, const Logger& logger);
LinuxKeyring choose_linux_keyring(const Logger& logger,
                                  const std::map<std::string, std::string>& env);
LinuxKeyring choose_linux_keyring(const Logger& logger);  // reads real environ
// _get_linux_keyring_password: keyring name string or nullopt (auto-choose).
// password_provider is the kwallet/gnome backend; default stub returns b''.
std::optional<Bytes> get_linux_keyring_password(
    const std::string& browser_keyring_name, std::optional<std::string> keyring,
    const Logger& logger,
    LinuxKeyringPasswordProvider password_provider = nullptr);
std::optional<Bytes> get_mac_keyring_password(
    const std::string& browser_keyring_name, const Logger& logger,
    MacKeyringPasswordProvider password_provider = nullptr);

// ---- browser specification / misc helpers ---------------------------------
struct BrowserSpec {
    std::string browser_name;
    std::optional<std::string> profile;
    std::optional<std::string> keyring;
    std::optional<std::string> container;
};
BrowserSpec parse_browser_specification(
    const std::string& browser_name,
    std::optional<std::string> profile = std::nullopt,
    std::optional<std::string> keyring = std::nullopt,
    std::optional<std::string> container = std::nullopt);
bool is_path_like_str(const std::string& value);  // contains a path separator
std::optional<std::string> newest_file(const std::vector<std::string>& files);
std::vector<std::string> find_files(const std::string& root, const std::string& filename,
                                    const Logger& logger);

// ---- cookies (jar) --------------------------------------------------------
// See cookies_jar.cpp. Cookie mirrors http.cookiejar.Cookie fields used here.
struct Cookie {
    std::string name;
    std::optional<std::string> value;  // nullopt = no value (Set-Cookie: foo)
    std::string domain;
    bool domain_specified = false;
    bool domain_initial_dot = false;
    std::string path = "/";
    bool path_specified = false;
    bool secure = false;
    std::optional<int64_t> expires;  // nullopt = session cookie
    bool discard = false;
    bool httponly = false;  // from rest / #HttpOnly_ prefix
    bool is_expired(int64_t now) const {
        return expires.has_value() && *expires <= now;
    }
};

class YoutubeDLCookieJar {
public:
    static const char* kHeader;
    static const char* kHttponlyPrefix;
    explicit YoutubeDLCookieJar(std::optional<std::string> filename = std::nullopt)
        : filename_(std::move(filename)) {}
    void set_cookie(const Cookie& c);
    void clear();
    size_t size() const { return cookies_.size(); }
    bool empty() const { return cookies_.empty(); }
    const std::vector<Cookie>& cookies() const { return cookies_; }
    const std::optional<std::string>& filename() const { return filename_; }
    void set_filename(std::optional<std::string> f) { filename_ = std::move(f); }
    // Load/save Netscape format. load() throws LoadError (std::runtime_error
    // subclass) on a bad file; per-entry errors warn-and-skip like Python,
    // except a line starting with '[', '{' or '"' raises the JSON hint error.
    void load(std::optional<std::string> filename = std::nullopt,
              bool ignore_discard = true, bool ignore_expires = true);
    void save(std::optional<std::string> filename = std::nullopt,
              bool ignore_discard = true, bool ignore_expires = true);
    std::string save_to_string(bool ignore_discard = true, bool ignore_expires = true);
    void load_from_string(const std::string& content, bool ignore_discard = true,
                          bool ignore_expires = true);
    // URL matching (CPython DefaultCookiePolicy, Netscape version 0).
    // now_seconds: pass -1 to use current time.
    std::vector<Cookie> get_cookies_for_url(const std::string& url,
                                            int64_t now_seconds = -1) const;
    std::optional<std::string> get_cookie_header(const std::string& url,
                                                 int64_t now_seconds = -1) const;

private:
    std::vector<Cookie> cookies_;
    std::optional<std::string> filename_;
};
class CookieLoadError : public std::runtime_error {
public:
    explicit CookieLoadError(const std::string& m) : std::runtime_error(m) {}
};
YoutubeDLCookieJar merge_cookie_jars(const std::vector<YoutubeDLCookieJar>& jars);

// ---- LenientSimpleCookie ---------------------------------------------------
// Morsel: key/value + attributes. Attribute values are either a string or a
// flag (bool true). Only non-empty attributes are stored (Python's Morsel
// defaults to '' for every reserved key; tests filter those out).
struct Morsel {
    std::string key;
    std::string value;
    std::string coded_value;  // raw value as it appeared (quoted incl. quotes)
    std::map<std::string, std::string> attrs;       // string attributes, lower-cased keys
    std::set<std::string> flag_attrs;               // secure / httponly without value
    std::optional<std::string> attr(const std::string& k) const {
        auto it = attrs.find(k);
        return it == attrs.end() ? std::nullopt : std::optional<std::string>(it->second);
    }
    bool has_flag(const std::string& k) const { return flag_attrs.count(k) != 0; }
};
// Parses a Cookie/Set-Cookie header string the way LenientSimpleCookie does.
std::map<std::string, Morsel> parse_lenient_simple_cookie(const std::string& data);

// ---- Safari binarycookies ---------------------------------------------------
class ParserError : public std::runtime_error {
public:
    explicit ParserError(const std::string& m) : std::runtime_error(m) {}
};
class DataParser {
public:
    DataParser(const Bytes& data, Logger logger) : data_(data), logger_(std::move(logger)) {}
    Bytes read_bytes(size_t n);  // throws ParserError
    void expect_bytes(const Bytes& expected, const std::string& message);
    uint32_t read_uint(bool big_endian = false);
    double read_double(bool big_endian = false);
    std::string read_cstring();  // throws ParserError on invalid UTF-8
    void skip(int64_t n, const std::string& description = "unknown");
    void skip_to(size_t offset, const std::string& description = "unknown");
    void skip_to_end(const std::string& description = "unknown");
    size_t cursor() const { return cursor_; }
    size_t size() const { return data_.size(); }

private:
    Bytes data_;
    size_t cursor_ = 0;
    Logger logger_;
};
int64_t mac_absolute_time_to_posix(double timestamp);
YoutubeDLCookieJar parse_safari_cookies(const Bytes& data, const Logger& logger = Logger::silent());
// _extract_safari_cookies: darwin-only in Python; on Linux throws
// std::runtime_error("unsupported platform ...") like Python's ValueError.
YoutubeDLCookieJar extract_safari_cookies(std::optional<std::string> profile,
                                          const Logger& logger = Logger::silent());

// ---- SQLite (dlopen) + browser extraction -----------------------------------
// Minimal sqlite3 wrapper via dlopen("libsqlite3.so.0"); no dev headers needed.
struct SqliteDb {
    // Throws std::runtime_error on any sqlite failure.
    static std::shared_ptr<SqliteDb> open_copy(const std::string& database_path,
                                               const std::string& tmpdir);
    static std::shared_ptr<SqliteDb> open_file(const std::string& path);
    int64_t user_version();
    std::vector<std::string> column_names(const std::string& table);
    // Rows: each column is nullopt (NULL), int64, double, text or blob.
    struct Value {
        enum class Type { Null, Int, Real, Text, Blob } type = Type::Null;
        int64_t i = 0;
        double d = 0;
        std::string s;   // Text (UTF-8) or Blob bytes
        bool is_null() const { return type == Type::Null; }
        std::optional<int64_t> as_int() const {
            return type == Type::Int ? std::optional<int64_t>(i) : std::nullopt;
        }
        std::optional<std::string> as_text() const {
            return (type == Type::Text || type == Type::Blob)
                       ? std::optional<std::string>(s) : std::nullopt;
        }
    };
    std::vector<std::vector<Value>> query(const std::string& sql,
                                          const std::vector<std::string>& params = {});
    ~SqliteDb();

private:
    SqliteDb() = default;
    void* handle_ = nullptr;
    void* db_ = nullptr;
};

std::vector<std::string> firefox_browser_dirs(const std::string& platform = "linux");
std::vector<std::string> firefox_cookie_dbs(const std::vector<std::string>& roots);
struct ChromiumSettings {
    std::string browser_dir;
    std::string keyring_name;
    bool supports_profiles = true;
};
ChromiumSettings get_chromium_based_browser_settings(const std::string& browser_name,
                                                     const std::string& platform = "linux");

// One Chrome cookie row -> Cookie. Returns {is_encrypted, cookie-or-nullopt}.
// decryptor is any callable Bytes->optional<string> (the decryptors above).
std::pair<bool, std::optional<Cookie>> process_chrome_cookie(
    const std::function<std::optional<std::string>(const Bytes&)>& decrypt,
    const std::string& host_key, const std::string& name, const std::string& value,
    const Bytes& encrypted_value, const std::string& path, int64_t expires_utc,
    bool is_secure);

YoutubeDLCookieJar extract_firefox_cookies(
    std::optional<std::string> profile, std::optional<std::string> container,
    const Logger& logger = Logger::silent());
YoutubeDLCookieJar extract_chrome_cookies(
    const std::string& browser_name, std::optional<std::string> profile,
    std::optional<std::string> keyring, const Logger& logger = Logger::silent(),
    LinuxKeyringPasswordProvider linux_password_provider = nullptr,
    MacKeyringPasswordProvider mac_password_provider = nullptr,
    std::optional<Bytes> windows_v10_key = std::nullopt);
YoutubeDLCookieJar extract_cookies_from_browser(
    const std::string& browser_name, std::optional<std::string> profile = std::nullopt,
    const Logger& logger = Logger::silent(),
    std::optional<std::string> keyring = std::nullopt,
    std::optional<std::string> container = std::nullopt);

}  // namespace ytdlp
