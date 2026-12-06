// Port of yt_dlp/cache.py (91 lines).
// The YoutubeDL dependency is removed: the constructor takes the cache
// dir / enabled flag and a small struct of YDL callbacks instead.
// Differences from Python (deliberate):
//  - store()/load() move JSON text, not arbitrary Python objects. The
//    caller serializes the data value to JSON; load() returns the raw
//    JSON text of the stored 'data' value. The on-disk wrapper is
//    byte-identical in shape: {"yt-dlp_version": "<ver>", "data": <data>}.
//  - traverse_obj(data, 'yt-dlp_version') is replaced by a minimal
//    top-level string-field extractor (the only use in cache.py).
//    A non-string 'yt-dlp_version' raises TypeError in Python; here it
//    throws std::runtime_error out of load().
//  - expand_path(): os.path.expanduser + expandvars, POSIX only
//    (~user via getpwnam). Python's expandvars also accepts Unicode
//    \w names; here names are [A-Za-z0-9_].
//  - version_tuple(): Python int() accepts underscores/whitespace;
//    here parts must be optional sign + digits (strict, non-lenient).
//  - The section regex ^[\w.-]+$ is ASCII \w plus bytes >= 0x80
//    (Python \w is Unicode-aware).
//  - store() failure warning carries the C++ error message, not a
//    Python traceback.
//  - remove() calls to_screen() with the same three strings Python
//    emits ('Removing cache dir ... .', '.', '.'); skip_eol has no
//    C++ equivalent, so each call is a separate string.
#pragma once

#include <functional>
#include <optional>
#include <string>

namespace ytdlp {

inline constexpr const char* kYtDlpVersion = "2026.12.06";  // yt_dlp/version.py

// os.path.expanduser + os.path.expandvars (POSIX).
std::string expand_path(const std::string& s);

struct CacheCallbacks {
    std::function<void(const std::string&)> write_debug = [](const std::string&) {};
    std::function<void(const std::string&)> report_warning = [](const std::string&) {};
    std::function<void(const std::string&)> to_screen = [](const std::string&) {};
};

struct CacheConfig {
    // nullopt: default root (XDG_CACHE_HOME or ~/.cache) + '/yt-dlp'.
    std::optional<std::string> cache_dir;
    // False corresponds to cachedir=False (--no-cache-dir).
    bool enabled = true;
};

class Cache {
public:
    Cache(CacheConfig config, CacheCallbacks callbacks = {});

    bool enabled() const { return config_.enabled; }
    std::string root_dir() const;

    // Throws std::invalid_argument on a bad section or dtype.
    std::string cache_filename(const std::string& section, const std::string& key,
                               const std::string& dtype = "json") const;

    // data_json must be a single valid JSON value (throws invalid_argument
    // otherwise). No-op when disabled.
    void store(const std::string& section, const std::string& key,
               const std::string& data_json, const std::string& dtype = "json");

    // Returns the raw JSON text of the stored data, or nullopt when
    // disabled / missing / discarded (min_ver) / corrupt.
    std::optional<std::string> load(const std::string& section, const std::string& key,
                                    const std::string& dtype = "json",
                                    std::optional<std::string> min_ver = std::nullopt);

    // Throws std::runtime_error when the dir does not look like a cache dir.
    void remove();

private:
    CacheConfig config_;
    CacheCallbacks cb_;
};

}  // namespace ytdlp
