// Port of the SQLite / browser-extraction part of yt_dlp/cookies.py
// (HEAD 2dac3f3, 2026.12.06): _open_database_copy, _get_column_names,
// _extract_firefox_cookies, _firefox_browser_dirs, _firefox_cookie_dbs,
// _get_chromium_based_browser_settings, _extract_chrome_cookies,
// _process_chrome_cookie, extract_cookies_from_browser.
// C++17. SQLite is used via dlopen("libsqlite3.so.0") + dlsym; no dev
// headers are needed. Only the declarations in cookies.hpp are defined here.
// DEVIATION: Python raises FileNotFoundError / ValueError; here those are
// std::runtime_error / std::invalid_argument. Progress-bar output is omitted
// (the C++ Logger has no progress bar); logging calls are kept.
#include "cookies.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unistd.h>

namespace ytdlp {
namespace {
namespace fs = std::filesystem;

// ---- sqlite3 C API via dlopen -------------------------------------------
constexpr int kSqliteOk = 0;
constexpr int kSqliteRow = 100;
constexpr int kSqliteDone = 101;
constexpr int kSqliteOpenReadWrite = 0x2;
constexpr int kSqliteInteger = 1;
constexpr int kSqliteFloat = 2;
constexpr int kSqliteText = 3;
constexpr int kSqliteBlob = 4;
constexpr int kSqliteNull = 5;
inline void* sqlite_transient() {
    return reinterpret_cast<void*>(-1);  // SQLITE_TRANSIENT
}

using OpenV2Fn = int (*)(const char*, void**, int, const char*);
using PrepareV2Fn = int (*)(void*, const char*, int, void**, const char**);
using StepFn = int (*)(void*);
using ColumnCountFn = int (*)(void*);
using ColumnTypeFn = int (*)(void*, int);
using ColumnInt64Fn = int64_t (*)(void*, int);
using ColumnDoubleFn = double (*)(void*, int);
using ColumnTextFn = const unsigned char* (*)(void*, int);
using ColumnBlobFn = const void* (*)(void*, int);
using ColumnBytesFn = int (*)(void*, int);
using BindTextFn = int (*)(void*, int, const char*, int, void*);
using FinalizeFn = int (*)(void*);
using CloseFn = int (*)(void*);
using ErrmsgFn = const char* (*)(void*);

struct SqliteApi {
    void* lib = nullptr;
    OpenV2Fn open_v2 = nullptr;
    PrepareV2Fn prepare_v2 = nullptr;
    StepFn step = nullptr;
    ColumnCountFn column_count = nullptr;
    ColumnTypeFn column_type = nullptr;
    ColumnInt64Fn column_int64 = nullptr;
    ColumnDoubleFn column_double = nullptr;
    ColumnTextFn column_text = nullptr;
    ColumnBlobFn column_blob = nullptr;
    ColumnBytesFn column_bytes = nullptr;
    BindTextFn bind_text = nullptr;
    FinalizeFn finalize = nullptr;
    CloseFn close = nullptr;
    ErrmsgFn errmsg = nullptr;

    bool load() {
        lib = dlopen("libsqlite3.so.0", RTLD_NOW | RTLD_LOCAL);
        if (!lib) return false;
        auto sym = [this](const char* name) { return dlsym(lib, name); };
        open_v2 = reinterpret_cast<OpenV2Fn>(sym("sqlite3_open_v2"));
        prepare_v2 = reinterpret_cast<PrepareV2Fn>(sym("sqlite3_prepare_v2"));
        step = reinterpret_cast<StepFn>(sym("sqlite3_step"));
        column_count = reinterpret_cast<ColumnCountFn>(sym("sqlite3_column_count"));
        column_type = reinterpret_cast<ColumnTypeFn>(sym("sqlite3_column_type"));
        column_int64 = reinterpret_cast<ColumnInt64Fn>(sym("sqlite3_column_int64"));
        column_double = reinterpret_cast<ColumnDoubleFn>(sym("sqlite3_column_double"));
        column_text = reinterpret_cast<ColumnTextFn>(sym("sqlite3_column_text"));
        column_blob = reinterpret_cast<ColumnBlobFn>(sym("sqlite3_column_blob"));
        column_bytes = reinterpret_cast<ColumnBytesFn>(sym("sqlite3_column_bytes"));
        bind_text = reinterpret_cast<BindTextFn>(sym("sqlite3_bind_text"));
        finalize = reinterpret_cast<FinalizeFn>(sym("sqlite3_finalize"));
        close = reinterpret_cast<CloseFn>(sym("sqlite3_close"));
        errmsg = reinterpret_cast<ErrmsgFn>(sym("sqlite3_errmsg"));
        return open_v2 && prepare_v2 && step && column_count && column_type &&
               column_int64 && column_double && column_text && column_blob &&
               column_bytes && bind_text && finalize && close && errmsg;
    }
};

const SqliteApi& sqlite_api() {
    static SqliteApi api;
    static bool loaded = api.load();
    if (!loaded) throw std::runtime_error("could not load libsqlite3.so.0");
    return api;
}

// Temporary directory (mkdtemp), removed on scope exit.
struct TmpDir {
    std::string path;
    explicit TmpDir(const std::string& prefix = "yt_dlp") {
        std::string pattern = (fs::temp_directory_path() / (prefix + "XXXXXX")).string();
        std::vector<char> buf(pattern.begin(), pattern.end());
        buf.push_back('\0');
        if (!mkdtemp(buf.data()))
            throw std::runtime_error("could not create temporary directory");
        path = buf.data();
    }
    ~TmpDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
    TmpDir(const TmpDir&) = delete;
    TmpDir& operator=(const TmpDir&) = delete;
};

std::string platform_name() {
#if defined(__APPLE__)
    return "darwin";
#elif defined(_WIN32) || defined(__CYGWIN__)
    return "win32";
#else
    return "linux";
#endif
}

const char* getenv_or(const char* name, const char* fallback) {
    const char* v = std::getenv(name);
    return (v && *v) ? v : fallback;
}

// Minimal JSON field extraction for containers.json identities entries.
// Only "name" / "l10nID" (string) and "userContextId" (int) are needed.
std::optional<std::string> json_string_field(const std::string& obj, const std::string& key) {
    std::string pat = "\"" + key + "\"";
    size_t k = obj.find(pat);
    if (k == std::string::npos) return std::nullopt;
    size_t colon = obj.find(':', k + pat.size());
    if (colon == std::string::npos) return std::nullopt;
    size_t q1 = obj.find('"', colon);
    if (q1 == std::string::npos) return std::nullopt;
    std::string out;
    for (size_t i = q1 + 1; i < obj.size(); ++i) {
        char c = obj[i];
        if (c == '\\' && i + 1 < obj.size()) { out += obj[++i]; continue; }
        if (c == '"') return out;
        out += c;
    }
    return std::nullopt;
}

std::optional<int64_t> json_int_field(const std::string& obj, const std::string& key) {
    std::string pat = "\"" + key + "\"";
    size_t k = obj.find(pat);
    if (k == std::string::npos) return std::nullopt;
    size_t colon = obj.find(':', k + pat.size());
    if (colon == std::string::npos) return std::nullopt;
    size_t i = colon + 1;
    while (i < obj.size() && (obj[i] == ' ' || obj[i] == '\t')) ++i;
    size_t j = i;
    if (j < obj.size() && (obj[j] == '-' || obj[j] == '+')) ++j;
    while (j < obj.size() && obj[j] >= '0' && obj[j] <= '9') ++j;
    if (j == i) return std::nullopt;
    try {
        return std::stoll(obj.substr(i, j - i));
    } catch (...) {
        return std::nullopt;
    }
}

// Python: re.fullmatch(r'userContext([^\.]+)\.label', l10nID)
bool is_container_l10n_id(const std::string& s) {
    const std::string prefix = "userContext";
    const std::string suffix = ".label";
    if (s.size() <= prefix.size() + suffix.size()) return false;
    if (s.compare(0, prefix.size(), prefix) != 0) return false;
    if (s.compare(s.size() - suffix.size(), suffix.size(), suffix) != 0) return false;
    std::string middle = s.substr(prefix.size(), s.size() - prefix.size() - suffix.size());
    return middle.find('.') == std::string::npos;
}

Cookie make_cookie(const std::string& domain, const std::string& name,
                   const std::string& value, const std::string& path, bool secure,
                   std::optional<int64_t> expires) {
    Cookie c;
    c.name = name;
    c.value = value;
    c.domain = domain;
    c.domain_specified = !domain.empty();
    c.domain_initial_dot = !domain.empty() && domain[0] == '.';
    c.path = path;
    c.path_specified = !path.empty();
    c.secure = secure;
    c.expires = expires;
    c.discard = false;
    return c;
}

std::optional<int64_t> value_as_int(const SqliteDb::Value& v) {
    if (v.type == SqliteDb::Value::Type::Int) return v.i;
    if (v.type == SqliteDb::Value::Type::Real) return static_cast<int64_t>(v.d);
    if (v.type == SqliteDb::Value::Type::Text || v.type == SqliteDb::Value::Type::Blob) {
        try {
            return std::stoll(v.s);
        } catch (...) {
            return std::nullopt;
        }
    }
    return std::nullopt;
}

std::string value_as_text(const SqliteDb::Value& v) {
    if (v.type == SqliteDb::Value::Type::Text || v.type == SqliteDb::Value::Type::Blob)
        return v.s;
    if (v.type == SqliteDb::Value::Type::Int) return std::to_string(v.i);
    if (v.type == SqliteDb::Value::Type::Real) return std::to_string(v.d);
    return std::string();
}

}  // namespace

// ---- SqliteDb -------------------------------------------------------------
std::shared_ptr<SqliteDb> SqliteDb::open_copy(const std::string& database_path,
                                              const std::string& tmpdir) {
    // Python _open_database_copy: shutil.copy to tmpdir/temporary.sqlite.
    fs::path dest = fs::path(tmpdir) / "temporary.sqlite";
    std::error_code ec;
    fs::copy_file(database_path, dest, fs::copy_options::overwrite_existing, ec);
    if (ec)
        throw std::runtime_error("could not copy database '" + database_path +
                                 "': " + ec.message());
    return open_file(dest.string());
}

std::shared_ptr<SqliteDb> SqliteDb::open_file(const std::string& path) {
    const SqliteApi& api = sqlite_api();
    void* db = nullptr;
    int rc = api.open_v2(path.c_str(), &db, kSqliteOpenReadWrite, nullptr);
    if (rc != kSqliteOk) {
        std::string msg = db ? (api.errmsg(db) ? api.errmsg(db) : "unknown error")
                             : "out of memory";
        if (db) api.close(db);
        throw std::runtime_error("could not open sqlite database '" + path + "': " + msg);
    }
    auto out = std::shared_ptr<SqliteDb>(new SqliteDb());
    out->handle_ = api.lib;
    out->db_ = db;
    return out;
}

SqliteDb::~SqliteDb() {
    if (db_) {
        const SqliteApi& api = sqlite_api();
        api.close(db_);
        db_ = nullptr;
    }
}

int64_t SqliteDb::user_version() {
    auto rows = query("PRAGMA user_version;");
    if (rows.empty() || rows[0].empty())
        throw std::runtime_error("could not read PRAGMA user_version");
    auto v = value_as_int(rows[0][0]);
    if (!v) throw std::runtime_error("could not read PRAGMA user_version");
    return *v;
}

std::vector<std::string> SqliteDb::column_names(const std::string& table) {
    // Python _get_column_names: PRAGMA table_info(table), row[1] is the name.
    auto rows = query("PRAGMA table_info(" + table + ")");
    std::vector<std::string> names;
    for (const auto& row : rows) {
        if (row.size() > 1) names.push_back(value_as_text(row[1]));
    }
    return names;
}

std::vector<std::vector<SqliteDb::Value>> SqliteDb::query(
    const std::string& sql, const std::vector<std::string>& params) {
    const SqliteApi& api = sqlite_api();
    if (!db_) throw std::runtime_error("sqlite database is not open");
    void* stmt = nullptr;
    int rc = api.prepare_v2(db_, sql.c_str(), -1, &stmt, nullptr);
    if (rc != kSqliteOk) {
        std::string msg = api.errmsg(db_) ? api.errmsg(db_) : "unknown error";
        throw std::runtime_error("sqlite prepare failed for '" + sql + "': " + msg);
    }
    struct StmtGuard {
        const SqliteApi& api;
        void* stmt;
        ~StmtGuard() { api.finalize(stmt); }
    } guard{api, stmt};
    for (size_t i = 0; i < params.size(); ++i) {
        rc = api.bind_text(stmt, static_cast<int>(i + 1), params[i].data(),
                           static_cast<int>(params[i].size()), sqlite_transient());
        if (rc != kSqliteOk) {
            std::string msg = api.errmsg(db_) ? api.errmsg(db_) : "unknown error";
            throw std::runtime_error("sqlite bind failed: " + msg);
        }
    }
    std::vector<std::vector<Value>> out;
    while ((rc = api.step(stmt)) == kSqliteRow) {
        int n = api.column_count(stmt);
        std::vector<Value> row;
        row.reserve(static_cast<size_t>(n));
        for (int c = 0; c < n; ++c) {
            Value v;
            int t = api.column_type(stmt, c);
            int nbytes = api.column_bytes(stmt, c);
            if (t == kSqliteInteger) {
                v.type = Value::Type::Int;
                v.i = api.column_int64(stmt, c);
            } else if (t == kSqliteFloat) {
                v.type = Value::Type::Real;
                v.d = api.column_double(stmt, c);
            } else if (t == kSqliteText) {
                v.type = Value::Type::Text;
                const unsigned char* p = api.column_text(stmt, c);
                v.s.assign(p ? reinterpret_cast<const char*>(p) : "", static_cast<size_t>(nbytes));
            } else if (t == kSqliteBlob) {
                v.type = Value::Type::Blob;
                const void* p = api.column_blob(stmt, c);
                v.s.assign(p ? static_cast<const char*>(p) : "", static_cast<size_t>(nbytes));
            } else {
                v.type = Value::Type::Null;
            }
            row.push_back(std::move(v));
        }
        out.push_back(std::move(row));
    }
    if (rc != kSqliteDone) {
        std::string msg = api.errmsg(db_) ? api.errmsg(db_) : "unknown error";
        throw std::runtime_error("sqlite step failed for '" + sql + "': " + msg);
    }
    return out;
}

// ---- Firefox ---------------------------------------------------------------
std::vector<std::string> firefox_browser_dirs(const std::string& platform) {
    if (platform == "win32" || platform == "cygwin") {
        std::string appdata = getenv_or("APPDATA", "");
        std::string local = getenv_or("LOCALAPPDATA", "");
        return {
            appdata + "\\Mozilla\\Firefox\\Profiles",
            local + "\\Packages\\Mozilla.Firefox_n80bbvh6b1yt2\\LocalCache\\Roaming\\Mozilla\\Firefox\\Profiles",
        };
    }
    if (platform == "darwin") {
        return {expand_path("~/Library/Application Support/Firefox/Profiles")};
    }
    // Linux: XDG config home, legacy ~/.mozilla, Flatpak (x2), Snap.
    return {
        config_home() + "/mozilla/firefox",
        expand_path("~/.mozilla/firefox"),
        expand_path("~/.var/app/org.mozilla.firefox/config/mozilla/firefox"),
        expand_path("~/.var/app/org.mozilla.firefox/.mozilla/firefox"),
        expand_path("~/snap/firefox/common/.mozilla/firefox"),
    };
}

std::vector<std::string> firefox_cookie_dbs(const std::vector<std::string>& roots) {
    // Python: glob <root>/<pattern>/cookies.sqlite for '', '*/', 'Profiles/*/'.
    std::vector<std::string> out;
    for (const auto& root : roots) {
        std::error_code ec;
        fs::path abs_root = fs::absolute(root, ec);
        if (ec) abs_root = root;
        auto try_file = [&out](const fs::path& p) {
            std::error_code ec2;
            if (fs::is_regular_file(p, ec2)) out.push_back(p.string());
        };
        try_file(abs_root / "cookies.sqlite");
        // '*/': each immediate subdirectory
        if (fs::is_directory(abs_root, ec)) {
            for (const auto& entry : fs::directory_iterator(abs_root, ec)) {
                if (ec) break;
                if (entry.is_directory(ec)) try_file(entry.path() / "cookies.sqlite");
            }
        }
        // 'Profiles/*/': subdirectories of <root>/Profiles
        fs::path profiles = abs_root / "Profiles";
        if (fs::is_directory(profiles, ec)) {
            for (const auto& entry : fs::directory_iterator(profiles, ec)) {
                if (ec) break;
                if (entry.is_directory(ec)) try_file(entry.path() / "cookies.sqlite");
            }
        }
    }
    return out;
}

YoutubeDLCookieJar extract_firefox_cookies(std::optional<std::string> profile,
                                           std::optional<std::string> container,
                                           const Logger& logger) {
    constexpr int64_t kMaxSupportedDbSchemaVersion = 17;
    logger.info("Extracting cookies from firefox");

    std::vector<std::string> search_roots;
    if (!profile) {
        search_roots = firefox_browser_dirs();
    } else if (is_path_like_str(*profile)) {
        search_roots = {*profile};
    } else {
        for (const auto& dir : firefox_browser_dirs())
            search_roots.push_back((fs::path(dir) / *profile).string());
    }
    std::string search_root;
    for (size_t i = 0; i < search_roots.size(); ++i) {
        if (i) search_root += ", ";
        search_root += "'" + search_roots[i] + "'";
    }

    auto db_path = newest_file(firefox_cookie_dbs(search_roots));
    if (!db_path)
        throw std::runtime_error("could not find firefox cookies database in " + search_root);
    logger.debug("Extracting cookies from: \"" + *db_path + "\"");

    std::optional<int64_t> container_id;
    if (container && *container != "none") {
        fs::path containers_path = fs::path(*db_path).parent_path() / "containers.json";
        std::ifstream in(containers_path);
        if (!in)
            throw std::runtime_error("could not read containers.json in " + search_root);
        std::stringstream ss;
        ss << in.rdbuf();
        std::string text = ss.str();
        // Scan the "identities" array for objects matching by name or l10nID.
        size_t identities = text.find("\"identities\"");
        std::string haystack =
            identities == std::string::npos ? text : text.substr(identities);
        size_t pos = 0;
        while (true) {
            size_t open = haystack.find('{', pos);
            if (open == std::string::npos) break;
            // Find the matching close brace (identities entries are flat).
            size_t close = haystack.find('}', open);
            if (close == std::string::npos) break;
            std::string obj = haystack.substr(open, close - open + 1);
            auto name = json_string_field(obj, "name");
            auto l10n = json_string_field(obj, "l10nID");
            auto id = json_int_field(obj, "userContextId");
            if (id && ((*container == name) ||
                       (l10n && is_container_l10n_id(*l10n) && *container == *l10n))) {
                container_id = *id;
                break;
            }
            pos = close + 1;
        }
        if (!container_id)
            throw std::runtime_error("could not find firefox container \"" + *container +
                                     "\" in containers.json");
    }

    TmpDir tmpdir;
    auto db = SqliteDb::open_copy(*db_path, tmpdir.path);
    int64_t db_schema_version = db->user_version();
    if (db_schema_version > kMaxSupportedDbSchemaVersion) {
        logger.warning("Possibly unsupported firefox cookies database version: " +
                       std::to_string(db_schema_version));
    } else {
        logger.debug("Firefox cookies database version: " + std::to_string(db_schema_version));
    }

    std::vector<std::vector<SqliteDb::Value>> table;
    if (container_id) {
        logger.debug("Only loading cookies from firefox container \"" + *container +
                     "\", ID " + std::to_string(*container_id));
        std::string id_str = std::to_string(*container_id);
        table = db->query(
            "SELECT host, name, value, path, expiry, isSecure FROM moz_cookies "
            "WHERE originAttributes LIKE ? OR originAttributes LIKE ?",
            {"%userContextId=" + id_str, "%userContextId=" + id_str + "&%"});
    } else if (container && *container == "none") {
        logger.debug("Only loading cookies not belonging to any container");
        table = db->query(
            "SELECT host, name, value, path, expiry, isSecure FROM moz_cookies "
            "WHERE NOT INSTR(originAttributes,'userContextId=')");
    } else {
        table = db->query("SELECT host, name, value, path, expiry, isSecure FROM moz_cookies");
    }

    YoutubeDLCookieJar jar;
    for (const auto& row : table) {
        if (row.size() < 6) continue;
        std::string host = value_as_text(row[0]);
        std::string name = value_as_text(row[1]);
        std::string value = value_as_text(row[2]);
        std::string path = value_as_text(row[3]);
        std::optional<int64_t> expiry;
        if (!row[4].is_null()) {
            expiry = value_as_int(row[4]);
            // FF142, schema >= 16: expiry is in milliseconds.
            if (expiry && db_schema_version >= 16) *expiry /= 1000;
        }
        bool is_secure = value_as_int(row[5]).value_or(0) != 0;
        jar.set_cookie(make_cookie(host, name, value, path, is_secure, expiry));
    }
    logger.info("Extracted " + std::to_string(jar.size()) + " cookies from firefox");
    return jar;
}

// ---- Chromium ---------------------------------------------------------------
ChromiumSettings get_chromium_based_browser_settings(const std::string& browser_name,
                                                     const std::string& platform) {
    std::string browser_dir;
    if (platform == "win32" || platform == "cygwin") {
        std::string local = getenv_or("LOCALAPPDATA", "");
        std::string roaming = getenv_or("APPDATA", "");
        if (browser_name == "brave") browser_dir = local + "\\BraveSoftware\\Brave-Browser\\User Data";
        else if (browser_name == "chrome") browser_dir = local + "\\Google\\Chrome\\User Data";
        else if (browser_name == "chromium") browser_dir = local + "\\Chromium\\User Data";
        else if (browser_name == "edge") browser_dir = local + "\\Microsoft\\Edge\\User Data";
        else if (browser_name == "opera") browser_dir = roaming + "\\Opera Software\\Opera Stable";
        else if (browser_name == "vivaldi") browser_dir = local + "\\Vivaldi\\User Data";
        else if (browser_name == "whale") browser_dir = local + "\\Naver\\Naver Whale\\User Data";
        else throw std::invalid_argument("unknown browser: \"" + browser_name + "\"");
    } else if (platform == "darwin") {
        std::string appdata = expand_path("~/Library/Application Support");
        if (browser_name == "brave") browser_dir = appdata + "/BraveSoftware/Brave-Browser";
        else if (browser_name == "chrome") browser_dir = appdata + "/Google/Chrome";
        else if (browser_name == "chromium") browser_dir = appdata + "/Chromium";
        else if (browser_name == "edge") browser_dir = appdata + "/Microsoft Edge";
        else if (browser_name == "opera") browser_dir = appdata + "/com.operasoftware.Opera";
        else if (browser_name == "vivaldi") browser_dir = appdata + "/Vivaldi";
        else if (browser_name == "whale") browser_dir = appdata + "/Naver/Whale";
        else throw std::invalid_argument("unknown browser: \"" + browser_name + "\"");
    } else {
        std::string config = config_home();
        if (browser_name == "brave") browser_dir = config + "/BraveSoftware/Brave-Browser";
        else if (browser_name == "chrome") browser_dir = config + "/google-chrome";
        else if (browser_name == "chromium") browser_dir = config + "/chromium";
        else if (browser_name == "edge") browser_dir = config + "/microsoft-edge";
        else if (browser_name == "opera") browser_dir = config + "/opera";
        else if (browser_name == "vivaldi") browser_dir = config + "/vivaldi";
        else if (browser_name == "whale") browser_dir = config + "/naver-whale";
        else throw std::invalid_argument("unknown browser: \"" + browser_name + "\"");
    }

    std::string keyring_name;
    if (browser_name == "brave") keyring_name = "Brave";
    else if (browser_name == "chrome") keyring_name = "Chrome";
    else if (browser_name == "chromium") keyring_name = "Chromium";
    else if (browser_name == "edge") keyring_name = platform == "darwin" ? "Microsoft Edge" : "Chromium";
    else if (browser_name == "opera") keyring_name = platform == "darwin" ? "Opera" : "Chromium";
    else if (browser_name == "vivaldi") keyring_name = platform == "darwin" ? "Vivaldi" : "Chrome";
    else if (browser_name == "whale") keyring_name = "Whale";

    ChromiumSettings out;
    out.browser_dir = browser_dir;
    out.keyring_name = keyring_name;
    out.supports_profiles = browser_name != "opera";
    return out;
}

std::pair<bool, std::optional<Cookie>> process_chrome_cookie(
    const std::function<std::optional<std::string>(const Bytes&)>& decrypt,
    const std::string& host_key, const std::string& name, const std::string& value,
    const Bytes& encrypted_value, const std::string& path, int64_t expires_utc,
    bool is_secure) {
    bool is_encrypted = value.empty() && !encrypted_value.empty();
    std::string plain = value;
    if (is_encrypted) {
        auto decrypted = decrypt(encrypted_value);
        if (!decrypted) return {is_encrypted, std::nullopt};
        plain = *decrypted;
    }
    // Chrome session cookies have expires_utc == 0; ours use nullopt.
    std::optional<int64_t> expires;
    if (expires_utc != 0) expires = expires_utc;
    return {is_encrypted, make_cookie(host_key, name, plain, path, is_secure, expires)};
}

YoutubeDLCookieJar extract_chrome_cookies(
    const std::string& browser_name, std::optional<std::string> profile,
    std::optional<std::string> keyring, const Logger& logger,
    LinuxKeyringPasswordProvider linux_password_provider,
    MacKeyringPasswordProvider mac_password_provider,
    std::optional<Bytes> windows_v10_key) {
    logger.info("Extracting cookies from " + browser_name);
    const std::string platform = platform_name();
    ChromiumSettings config = get_chromium_based_browser_settings(browser_name, platform);

    std::string search_root;
    if (!profile) {
        search_root = config.browser_dir;
    } else if (is_path_like_str(*profile)) {
        search_root = *profile;
        config.browser_dir = config.supports_profiles
                                 ? fs::path(*profile).parent_path().string()
                                 : *profile;
    } else {
        if (config.supports_profiles) {
            search_root = (fs::path(config.browser_dir) / *profile).string();
        } else {
            logger.error(browser_name + " does not support profiles");
            search_root = config.browser_dir;
        }
    }

    auto db_path = newest_file(find_files(search_root, "Cookies", logger));
    if (!db_path)
        throw std::runtime_error("could not find " + browser_name +
                                 " cookies database in \"" + search_root + "\"");
    logger.debug("Extracting cookies from: \"" + *db_path + "\"");

    TmpDir tmpdir;
    auto db = SqliteDb::open_copy(*db_path, tmpdir.path);

    // meta version decides whether the decryptor trims the hash prefix.
    auto meta_rows = db->query("SELECT value FROM meta WHERE key = 'version'");
    if (meta_rows.empty() || meta_rows[0].empty())
        throw std::runtime_error("could not read version from meta table");
    auto meta_version_opt = value_as_int(meta_rows[0][0]);
    if (!meta_version_opt)
        throw std::runtime_error("could not read version from meta table");
    int meta_version = static_cast<int>(*meta_version_opt);

    // get_cookie_decryptor: platform-specific decryptor, providers injected.
    std::optional<LinuxChromeCookieDecryptor> linux_dec;
    std::optional<MacChromeCookieDecryptor> mac_dec;
    std::optional<WindowsChromeCookieDecryptor> win_dec;
    std::function<std::optional<std::string>(const Bytes&)> decrypt_fn;
    if (platform == "darwin") {
        mac_dec.emplace(config.keyring_name, logger, meta_version, mac_password_provider);
        decrypt_fn = [&mac_dec](const Bytes& b) { return mac_dec->decrypt(b); };
    } else if (platform == "win32") {
        win_dec.emplace(config.browser_dir, logger, meta_version, windows_v10_key);
        decrypt_fn = [&win_dec](const Bytes& b) { return win_dec->decrypt(b); };
    } else {
        linux_dec.emplace(config.keyring_name, logger, keyring, meta_version,
                          linux_password_provider);
        decrypt_fn = [&linux_dec](const Bytes& b) { return linux_dec->decrypt(b); };
    }

    auto columns = db->column_names("cookies");
    bool has_is_secure = std::find(columns.begin(), columns.end(), "is_secure") != columns.end();
    std::string secure_column = has_is_secure ? "is_secure" : "secure";
    auto table = db->query("SELECT host_key, name, value, encrypted_value, path, "
                           "expires_utc, " +
                           secure_column + " FROM cookies");

    YoutubeDLCookieJar jar;
    int failed_cookies = 0;
    int unencrypted_cookies = 0;
    for (const auto& row : table) {
        if (row.size() < 7) {
            ++failed_cookies;
            continue;
        }
        std::string host_key = value_as_text(row[0]);
        std::string name = value_as_text(row[1]);
        std::string value = value_as_text(row[2]);
        Bytes encrypted_value(row[3].s.begin(), row[3].s.end());
        std::string path = value_as_text(row[4]);
        int64_t expires_utc = value_as_int(row[5]).value_or(0);
        bool is_secure = value_as_int(row[6]).value_or(0) != 0;
        auto [is_encrypted, cookie] = process_chrome_cookie(
            decrypt_fn, host_key, name, value, encrypted_value, path, expires_utc, is_secure);
        if (!cookie) {
            ++failed_cookies;
            continue;
        }
        if (!is_encrypted) ++unencrypted_cookies;
        jar.set_cookie(*cookie);
    }
    std::string failed_message =
        failed_cookies > 0 ? " (" + std::to_string(failed_cookies) + " could not be decrypted)"
                           : "";
    logger.info("Extracted " + std::to_string(jar.size()) + " cookies from " + browser_name +
                failed_message);
    logger.debug("unencrypted cookies: " + std::to_string(unencrypted_cookies));
    return jar;
}

// ---- dispatch ---------------------------------------------------------------
YoutubeDLCookieJar extract_cookies_from_browser(
    const std::string& browser_name, std::optional<std::string> profile,
    const Logger& logger, std::optional<std::string> keyring,
    std::optional<std::string> container) {
    static const std::set<std::string> kChromium = {
        "brave", "chrome", "chromium", "edge", "opera", "vivaldi", "whale"};
    if (browser_name == "firefox") {
        return extract_firefox_cookies(profile, container, logger);
    }
    if (browser_name == "safari") {
        return extract_safari_cookies(profile, logger);
    }
    if (kChromium.count(browser_name)) {
        return extract_chrome_cookies(browser_name, profile, keyring, logger);
    }
    throw std::runtime_error("unknown browser: " + browser_name);
}

}  // namespace ytdlp
