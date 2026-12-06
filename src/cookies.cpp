// Port of yt_dlp/cookies.py: crypto, Chrome decryptors, Linux DE/keyring,
// browser-spec parsing and small filesystem helpers.
#include "cookies.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <openssl/evp.h>
#include <sstream>
#include <sys/stat.h>

namespace fs = std::filesystem;
extern char** environ;
namespace ytdlp {

// ---- Logger -----------------------------------------------------------------
Logger Logger::silent() { return Logger{}; }
Logger Logger::throwing() {
    Logger l;
    l.error_fn = [](const std::string& m) { throw std::runtime_error(m); };
    return l;
}

// ---- UTF-8 ------------------------------------------------------------------
static bool utf8_valid(const uint8_t* s, size_t n) {
    size_t i = 0;
    while (i < n) {
        uint8_t c = s[i];
        if (c < 0x80) { ++i; continue; }
        uint32_t cp; size_t extra;
        if ((c & 0xE0) == 0xC0) { cp = c & 0x1F; extra = 1; if (cp < 2) return false; }
        else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; extra = 2; }
        else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; extra = 3; if (cp > 4) return false; }
        else return false;
        if (i + extra >= n) return false;
        for (size_t k = 1; k <= extra; ++k) {
            if ((s[i + k] & 0xC0) != 0x80) return false;
            cp = (cp << 6) | (s[i + k] & 0x3F);
        }
        if (extra == 2 && cp < 0x800) return false;
        if (extra == 3 && cp < 0x10000) return false;
        if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return false;
        i += extra + 1;
    }
    return true;
}
bool is_valid_utf8(const std::string& s) {
    return utf8_valid(reinterpret_cast<const uint8_t*>(s.data()), s.size());
}
bool is_valid_utf8(const Bytes& b) { return utf8_valid(b.data(), b.size()); }
std::string bytes_to_string(const Bytes& b) {
    return std::string(reinterpret_cast<const char*>(b.data()), b.size());
}
Bytes string_to_bytes(const std::string& s) { return Bytes(s.begin(), s.end()); }

// ---- base64 -----------------------------------------------------------------
static int b64_val(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}
Bytes base64_decode_bytes(const std::string& s) {
    Bytes out;
    int acc = 0, nbits = 0;
    for (char c : s) {
        if (c == '=') break;
        if (c == ' ' || c == '\n' || c == '\r' || c == '\t') continue;
        int v = b64_val(c);
        if (v < 0) throw std::invalid_argument("invalid base64");
        acc = (acc << 6) | v; nbits += 6;
        if (nbits >= 8) { nbits -= 8; out.push_back((uint8_t)((acc >> nbits) & 0xFF)); }
    }
    return out;
}
std::string base64_decode_str(const std::string& s) { return bytes_to_string(base64_decode_bytes(s)); }
std::string base64_encode_bytes(const Bytes& b) {
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (size_t i = 0; i < b.size(); i += 3) {
        int n = (int)std::min<size_t>(3, b.size() - i);
        uint32_t v = (uint32_t)b[i] << 16;
        if (n > 1) v |= (uint32_t)b[i + 1] << 8;
        if (n > 2) v |= b[i + 2];
        out += t[(v >> 18) & 63]; out += t[(v >> 12) & 63];
        out += n > 1 ? t[(v >> 6) & 63] : '=';
        out += n > 2 ? t[v & 63] : '=';
    }
    return out;
}

// ---- paths ------------------------------------------------------------------
std::string expand_path(const std::string& p) {
    std::string out = p;
    if (!out.empty() && out[0] == '~') {
        const char* home = std::getenv("HOME");
        if (home && (out.size() == 1 || out[1] == '/'))
            out = std::string(home) + out.substr(1);
    }
    // $VAR / ${VAR} expansion (yt-dlp expand_path does this too)
    std::string res;
    for (size_t i = 0; i < out.size();) {
        if (out[i] == '$' && i + 1 < out.size() &&
            (std::isalnum((unsigned char)out[i + 1]) || out[i + 1] == '_' || out[i + 1] == '{')) {
            size_t j = i + 1; bool braced = false;
            if (out[j] == '{') { braced = true; ++j; }
            size_t start = j;
            while (j < out.size() && (std::isalnum((unsigned char)out[j]) || out[j] == '_')) ++j;
            std::string name = out.substr(start, j - start);
            if (braced && j < out.size() && out[j] == '}') ++j;
            const char* v = std::getenv(name.c_str());
            if (v) res += v;
            i = j;
        } else res += out[i++];
    }
    return res;
}
std::string config_home() {
    const char* x = std::getenv("XDG_CONFIG_HOME");
    if (x && *x) return x;
    return expand_path("~/.config");
}

// ---- PBKDF2 -----------------------------------------------------------------
Bytes pbkdf2_sha1(const Bytes& password, const Bytes& salt, int iterations, int key_length) {
    Bytes out((size_t)key_length);
    if (PKCS5_PBKDF2_HMAC_SHA1(
            reinterpret_cast<const char*>(password.data()), (int)password.size(),
            salt.data(), (int)salt.size(), iterations, key_length, out.data()) != 1)
        throw std::runtime_error("PBKDF2-HMAC-SHA1 failed");
    return out;
}

// ---- AES cookie decryption ---------------------------------------------------
std::optional<std::string> decrypt_aes_cbc_multi(
    const Bytes& ciphertext, const std::vector<Bytes>& keys, const Logger& logger,
    const Bytes& iv, bool hash_prefix) {
    for (const auto& key : keys) {
        try {
            Bytes plain = unpad_pkcs7(aes_cbc_decrypt_bytes(ciphertext, key, iv));
            Bytes body = plain;
            if (hash_prefix) {
                body = plain.size() >= 32 ? Bytes(plain.begin() + 32, plain.end()) : Bytes{};
            }
            if (is_valid_utf8(body)) return bytes_to_string(body);
        } catch (...) {
            // try the next key, like Python's UnicodeDecodeError path
        }
    }
    logger.warning("failed to decrypt cookie (AES-CBC) because UTF-8 decoding failed. "
                   "Possibly the key is wrong?", true);
    return std::nullopt;
}

std::optional<std::string> decrypt_aes_gcm(
    const Bytes& ciphertext, const Bytes& key, const Bytes& nonce,
    const Bytes& authentication_tag, const Logger& logger, bool hash_prefix) {
    Bytes plain;
    try {
        plain = aes_gcm_decrypt_and_verify_bytes(ciphertext, key, authentication_tag, nonce);
    } catch (...) {
        logger.warning("failed to decrypt cookie (AES-GCM) because the MAC check failed. "
                       "Possibly the key is wrong?", true);
        return std::nullopt;
    }
    Bytes body = plain;
    if (hash_prefix) body = plain.size() >= 32 ? Bytes(plain.begin() + 32, plain.end()) : Bytes{};
    if (!is_valid_utf8(body)) {
        logger.warning("failed to decrypt cookie (AES-GCM) because UTF-8 decoding failed. "
                       "Possibly the key is wrong?", true);
        return std::nullopt;
    }
    return bytes_to_string(body);
}

Bytes decrypt_windows_dpapi(const Bytes&, const Logger& logger) {
    // DEVIATION: Python uses ctypes CryptUnprotectData (Windows only).
    // There is no DPAPI on Linux, so this always fails.
    logger.error("Failed to decrypt with DPAPI. See "
                 "https://github.com/yt-dlp/yt-dlp/issues/10927 for more info");
    throw std::runtime_error("DPAPI decryption is not available on this platform");
}

// ---- Windows v10 key ----------------------------------------------------------
// Minimal JSON string extraction: find "encrypted_key": "<base64>"
static std::optional<std::string> json_string_value(const std::string& text,
                                                    const std::string& key) {
    std::string needle = "\"" + key + "\"";
    size_t pos = text.find(needle);
    if (pos == std::string::npos) return std::nullopt;
    pos = text.find(':', pos + needle.size());
    if (pos == std::string::npos) return std::nullopt;
    ++pos;
    while (pos < text.size() && std::isspace((unsigned char)text[pos])) ++pos;
    if (pos >= text.size() || text[pos] != '"') return std::nullopt;
    ++pos;
    std::string out;
    while (pos < text.size() && text[pos] != '"') {
        if (text[pos] == '\\' && pos + 1 < text.size()) { out += text[pos + 1]; pos += 2; }
        else out += text[pos++];
    }
    return out;
}

std::optional<Bytes> get_windows_v10_key_encrypted(const std::string& browser_root,
                                                   const Logger& logger) {
    auto newest = newest_file(find_files(browser_root, "Local State", logger));
    if (!newest) { logger.error("could not find local state file"); return std::nullopt; }
    logger.debug("Found local state file at \"" + *newest + "\"");
    std::ifstream f(*newest);
    if (!f) { logger.error("could not find local state file"); return std::nullopt; }
    std::string data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    auto b64 = json_string_value(data, "encrypted_key");
    if (!b64) { logger.error("no encrypted key in Local State"); return std::nullopt; }
    Bytes encrypted;
    try { encrypted = base64_decode_bytes(*b64); }
    catch (...) { logger.error("invalid key"); return std::nullopt; }
    static const Bytes kPrefix = {'D', 'P', 'A', 'P', 'I'};
    if (encrypted.size() < kPrefix.size() ||
        !std::equal(kPrefix.begin(), kPrefix.end(), encrypted.begin())) {
        logger.error("invalid key");
        return std::nullopt;
    }
    return Bytes(encrypted.begin() + (long)kPrefix.size(), encrypted.end());
}

std::optional<Bytes> get_windows_v10_key(const std::string& browser_root,
                                         const Logger& logger) {
    auto payload = get_windows_v10_key_encrypted(browser_root, logger);
    if (!payload) return std::nullopt;
    return decrypt_windows_dpapi(*payload, logger);  // throws on Linux
}

// ---- Chrome decryptors ---------------------------------------------------------
Bytes LinuxChromeCookieDecryptor::derive_key(const Bytes& password) {
    return pbkdf2_sha1(password, string_to_bytes("saltysalt"), 1, 16);
}
Bytes MacChromeCookieDecryptor::derive_key(const Bytes& password) {
    return pbkdf2_sha1(password, string_to_bytes("saltysalt"), 1003, 16);
}

LinuxChromeCookieDecryptor::LinuxChromeCookieDecryptor(
    std::string browser_keyring_name, Logger logger, std::optional<std::string> keyring,
    int meta_version, LinuxKeyringPasswordProvider password_provider)
    : browser_keyring_name_(std::move(browser_keyring_name)), logger_(std::move(logger)),
      keyring_(std::move(keyring)), meta_version_(meta_version),
      password_provider_(std::move(password_provider)),
      v10_key_(derive_key(string_to_bytes("peanuts"))),
      empty_key_(derive_key(Bytes{})) {}

std::optional<Bytes> LinuxChromeCookieDecryptor::v11_key() {
    if (v11_key_cache_) return *v11_key_cache_;
    std::optional<Bytes> pw;
    if (password_provider_) pw = password_provider_(browser_keyring_name_,
                                                    keyring_.value_or(""));
    else pw = get_linux_keyring_password(browser_keyring_name_, keyring_, logger_);
    std::optional<Bytes> key;
    if (pw) key = derive_key(*pw);
    v11_key_cache_ = key;
    return key;
}

std::optional<std::string> LinuxChromeCookieDecryptor::decrypt(const Bytes& encrypted_value) {
    if (encrypted_value.size() < 3) {
        logger_.warning("unknown cookie version: \"\"", true);
        counts_.other++;
        return std::nullopt;
    }
    std::string version(encrypted_value.begin(), encrypted_value.begin() + 3);
    Bytes ciphertext(encrypted_value.begin() + 3, encrypted_value.end());
    bool hash_prefix = meta_version_ >= 24;
    if (version == "v10") {
        counts_.v10++;
        return decrypt_aes_cbc_multi(ciphertext, {v10_key_, empty_key_}, logger_, Bytes(16, ' '), hash_prefix);
    }
    if (version == "v11") {
        counts_.v11++;
        auto key = v11_key();
        if (!key) {
            logger_.warning("cannot decrypt v11 cookies: no key found", true);
            return std::nullopt;
        }
        return decrypt_aes_cbc_multi(ciphertext, {*key, empty_key_}, logger_, Bytes(16, ' '), hash_prefix);
    }
    logger_.warning("unknown cookie version: \"" + version + "\"", true);
    counts_.other++;
    return std::nullopt;
}

MacChromeCookieDecryptor::MacChromeCookieDecryptor(
    std::string browser_keyring_name, Logger logger, int meta_version,
    MacKeyringPasswordProvider password_provider)
    : browser_keyring_name_(std::move(browser_keyring_name)), logger_(std::move(logger)),
      meta_version_(meta_version) {
    std::optional<Bytes> pw;
    if (password_provider) pw = password_provider(browser_keyring_name_);
    else pw = get_mac_keyring_password(browser_keyring_name_, logger_);
    if (pw) v10_key_ = derive_key(*pw);
}

std::optional<std::string> MacChromeCookieDecryptor::decrypt(const Bytes& encrypted_value) {
    if (encrypted_value.size() < 3) {  // not v10 -> plaintext "old data"
        counts_.other++;
        return bytes_to_string(encrypted_value);
    }
    std::string version(encrypted_value.begin(), encrypted_value.begin() + 3);
    Bytes ciphertext(encrypted_value.begin() + 3, encrypted_value.end());
    if (version == "v10") {
        counts_.v10++;
        if (!v10_key_) {
            logger_.warning("cannot decrypt v10 cookies: no key found", true);
            return std::nullopt;
        }
        return decrypt_aes_cbc_multi(ciphertext, {*v10_key_}, logger_, Bytes(16, ' '),
                                     meta_version_ >= 24);
    }
    counts_.other++;
    return bytes_to_string(encrypted_value);  // old data stored as plaintext
}

WindowsChromeCookieDecryptor::WindowsChromeCookieDecryptor(
    std::string browser_root, Logger logger, int meta_version, std::optional<Bytes> v10_key)
    : browser_root_(std::move(browser_root)), logger_(std::move(logger)),
      meta_version_(meta_version), v10_key_(std::move(v10_key)) {
    if (!v10_key_) {
        // DEVIATION: on Linux the DPAPI step inside _get_windows_v10_key
        // cannot run, so the key stays nullopt instead of raising.
        try { v10_key_ = get_windows_v10_key(browser_root_, logger_); }
        catch (...) { v10_key_ = std::nullopt; }
    }
}

std::optional<std::string> WindowsChromeCookieDecryptor::decrypt(const Bytes& encrypted_value) {
    if (encrypted_value.size() < 3) {
        counts_.other++;
        // Python: any other prefix means DPAPI-encrypted -> raises DownloadError
        return bytes_to_string(decrypt_windows_dpapi(encrypted_value, logger_));
    }
    std::string version(encrypted_value.begin(), encrypted_value.begin() + 3);
    Bytes ciphertext(encrypted_value.begin() + 3, encrypted_value.end());
    if (version == "v10") {
        counts_.v10++;
        if (!v10_key_) {
            logger_.warning("cannot decrypt v10 cookies: no key found", true);
            return std::nullopt;
        }
        constexpr size_t kNonceLen = 12, kTagLen = 16;
        if (ciphertext.size() < kNonceLen + kTagLen) return std::nullopt;
        Bytes nonce(ciphertext.begin(), ciphertext.begin() + (long)kNonceLen);
        Bytes tag(ciphertext.end() - (long)kTagLen, ciphertext.end());
        Bytes raw(ciphertext.begin() + (long)kNonceLen, ciphertext.end() - (long)kTagLen);
        auto plain = decrypt_aes_gcm(raw, *v10_key_, nonce, tag, logger_, meta_version_ >= 24);
        return plain;
    }
    counts_.other++;
    Bytes plain = decrypt_windows_dpapi(encrypted_value, logger_);  // throws on Linux
    if (!is_valid_utf8(plain)) throw std::runtime_error("DPAPI plaintext is not valid UTF-8");
    return bytes_to_string(plain);
}

// ---- Linux desktop environment / keyring -----------------------------------------
std::string to_string(LinuxDesktopEnvironment e) {
    switch (e) {
        case LinuxDesktopEnvironment::OTHER: return "OTHER";
        case LinuxDesktopEnvironment::CINNAMON: return "CINNAMON";
        case LinuxDesktopEnvironment::DEEPIN: return "DEEPIN";
        case LinuxDesktopEnvironment::GNOME: return "GNOME";
        case LinuxDesktopEnvironment::KDE3: return "KDE3";
        case LinuxDesktopEnvironment::KDE4: return "KDE4";
        case LinuxDesktopEnvironment::KDE5: return "KDE5";
        case LinuxDesktopEnvironment::KDE6: return "KDE6";
        case LinuxDesktopEnvironment::PANTHEON: return "PANTHEON";
        case LinuxDesktopEnvironment::UKUI: return "UKUI";
        case LinuxDesktopEnvironment::UNITY: return "UNITY";
        case LinuxDesktopEnvironment::XFCE: return "XFCE";
        case LinuxDesktopEnvironment::LXQT: return "LXQT";
    }
    return "OTHER";
}
std::string to_string(LinuxKeyring k) {
    switch (k) {
        case LinuxKeyring::KWALLET: return "KWALLET";
        case LinuxKeyring::KWALLET5: return "KWALLET5";
        case LinuxKeyring::KWALLET6: return "KWALLET6";
        case LinuxKeyring::GNOMEKEYRING: return "GNOMEKEYRING";
        case LinuxKeyring::BASICTEXT: return "BASICTEXT";
    }
    return "BASICTEXT";
}

static std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
static bool contains(const std::string& s, const std::string& sub) {
    return s.find(sub) != std::string::npos;
}

LinuxDesktopEnvironment get_linux_desktop_environment(
    const std::map<std::string, std::string>& env, const Logger& logger) {
    using DE = LinuxDesktopEnvironment;
    auto get = [&](const std::string& k) -> std::optional<std::string> {
        auto it = env.find(k);
        return it == env.end() ? std::nullopt : std::optional<std::string>(it->second);
    };
    auto xdg = get("XDG_CURRENT_DESKTOP");
    std::string desktop_session = get("DESKTOP_SESSION").value_or("");
    if (xdg) {
        size_t start = 0;
        while (true) {
            size_t colon = xdg->find(':', start);
            std::string part = trim(xdg->substr(start, colon == std::string::npos
                                                           ? std::string::npos : colon - start));
            if (part == "Unity") {
                return contains(desktop_session, "gnome-fallback") ? DE::GNOME : DE::UNITY;
            } else if (part == "Deepin") return DE::DEEPIN;
            else if (part == "GNOME") return DE::GNOME;
            else if (part == "X-Cinnamon") return DE::CINNAMON;
            else if (part == "KDE") {
                auto kv = get("KDE_SESSION_VERSION");
                if (kv == "5") return DE::KDE5;
                if (kv == "6") return DE::KDE6;
                if (kv == "4") return DE::KDE4;
                logger.info("unknown KDE version: \"" + kv.value_or("None") + "\". Assuming KDE4");
                return DE::KDE4;
            } else if (part == "Pantheon") return DE::PANTHEON;
            else if (part == "XFCE") return DE::XFCE;
            else if (part == "UKUI") return DE::UKUI;
            else if (part == "LXQt") return DE::LXQT;
            if (colon == std::string::npos) break;
            start = colon + 1;
        }
        logger.debug("XDG_CURRENT_DESKTOP is set to an unknown value: \"" + *xdg + "\"");
    }
    if (desktop_session == "deepin") return DE::DEEPIN;
    if (desktop_session == "mate" || desktop_session == "gnome") return DE::GNOME;
    if (desktop_session == "kde4" || desktop_session == "kde-plasma") return DE::KDE4;
    if (desktop_session == "kde") {
        return env.count("KDE_SESSION_VERSION") ? DE::KDE4 : DE::KDE3;
    }
    if (contains(desktop_session, "xfce") || desktop_session == "xubuntu") return DE::XFCE;
    if (desktop_session == "ukui") return DE::UKUI;
    logger.debug("DESKTOP_SESSION is set to an unknown value: \"" + desktop_session + "\"");
    if (env.count("GNOME_DESKTOP_SESSION_ID")) return DE::GNOME;
    if (env.count("KDE_FULL_SESSION")) {
        return env.count("KDE_SESSION_VERSION") ? DE::KDE4 : DE::KDE3;
    }
    return DE::OTHER;
}

LinuxKeyring choose_linux_keyring(const Logger& logger,
                                  const std::map<std::string, std::string>& env) {
    auto de = get_linux_desktop_environment(env, logger);
    logger.debug("detected desktop environment: " + to_string(de));
    using DE = LinuxDesktopEnvironment;
    using KR = LinuxKeyring;
    if (de == DE::KDE4) return KR::KWALLET;
    if (de == DE::KDE5) return KR::KWALLET5;
    if (de == DE::KDE6) return KR::KWALLET6;
    if (de == DE::KDE3 || de == DE::LXQT || de == DE::OTHER) return KR::BASICTEXT;
    return KR::GNOMEKEYRING;
}
LinuxKeyring choose_linux_keyring(const Logger& logger) {
    std::map<std::string, std::string> env;
    for (char** e = ::environ; *e; ++e) {
        std::string s(*e);
        size_t eq = s.find('=');
        if (eq != std::string::npos) env[s.substr(0, eq)] = s.substr(eq + 1);
    }
    return choose_linux_keyring(logger, env);
}

std::optional<Bytes> get_linux_keyring_password(
    const std::string& browser_keyring_name, std::optional<std::string> keyring,
    const Logger& logger, LinuxKeyringPasswordProvider password_provider) {
    LinuxKeyring kr;
    if (keyring) {
        bool ok = false;
        for (auto* name : SUPPORTED_KEYRINGS)
            if (*keyring == name) { ok = true; break; }
        if (!ok) throw std::invalid_argument("unsupported keyring: \"" + *keyring + "\"");
        if (*keyring == "KWALLET") kr = LinuxKeyring::KWALLET;
        else if (*keyring == "KWALLET5") kr = LinuxKeyring::KWALLET5;
        else if (*keyring == "KWALLET6") kr = LinuxKeyring::KWALLET6;
        else if (*keyring == "GNOMEKEYRING") kr = LinuxKeyring::GNOMEKEYRING;
        else kr = LinuxKeyring::BASICTEXT;
    } else {
        kr = choose_linux_keyring(logger);
    }
    logger.debug("Chosen keyring: " + to_string(kr));
    if (kr == LinuxKeyring::BASICTEXT) return std::nullopt;  // v10 only, no password
    // DEVIATION: kwallet-query / secretstorage subprocess+DBus backends are
    // stubs on this VM (not verified). Default returns b'' like Python does
    // when kwallet-query is missing / the lookup fails.
    if (password_provider) return password_provider(browser_keyring_name, to_string(kr));
    (void)browser_keyring_name;
    return Bytes{};
}

std::optional<Bytes> get_mac_keyring_password(
    const std::string& browser_keyring_name, const Logger& logger,
    MacKeyringPasswordProvider password_provider) {
    logger.debug("using find-generic-password to obtain password from OSX keychain");
    if (password_provider) return password_provider(browser_keyring_name);
    // DEVIATION: `security find-generic-password` is macOS-only; stub returns nullopt.
    return std::nullopt;
}

// ---- browser spec / filesystem helpers -------------------------------------------
bool is_path_like_str(const std::string& value) {
    return value.find('/') != std::string::npos || value.find('\\') != std::string::npos;
}

BrowserSpec parse_browser_specification(const std::string& browser_name,
                                        std::optional<std::string> profile,
                                        std::optional<std::string> keyring,
                                        std::optional<std::string> container) {
    static const std::set<std::string> kSupported = {
        "brave", "chrome", "chromium", "edge", "opera", "vivaldi", "whale", "firefox", "safari"};
    if (!kSupported.count(browser_name))
        throw std::invalid_argument("unsupported browser: \"" + browser_name + "\"");
    if (keyring) {
        bool ok = false;
        for (auto* name : SUPPORTED_KEYRINGS)
            if (*keyring == name) { ok = true; break; }
        if (!ok) throw std::invalid_argument("unsupported keyring: \"" + *keyring + "\"");
    }
    if (profile && is_path_like_str(expand_path(*profile))) profile = expand_path(*profile);
    return BrowserSpec{browser_name, profile, keyring, container};
}

std::optional<std::string> newest_file(const std::vector<std::string>& files) {
    std::optional<std::string> best;
    std::error_code ec;
    fs::file_time_type best_time;
    for (const auto& f : files) {
        auto t = fs::last_write_time(f, ec);
        if (ec) continue;
        if (!best || t > best_time) { best = f; best_time = t; }
    }
    return best;
}

std::vector<std::string> find_files(const std::string& root, const std::string& filename,
                                    const Logger&) {
    std::vector<std::string> out;
    std::error_code ec;
    if (!fs::exists(root, ec)) return out;
    for (auto it = fs::recursive_directory_iterator(root, ec);
         it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) break;
        if (!it->is_regular_file(ec)) continue;
        if (it->path().filename() == filename) out.push_back(it->path().string());
    }
    return out;
}

}  // namespace ytdlp
