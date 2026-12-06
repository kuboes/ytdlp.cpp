// Port of yt_dlp/update.py (628 lines).
// The networking part is NOT ported: yt_dlp/networking/ is core and must
// not be touched. All HTTP goes through an injected Downloader callable
// (std::function), so tests feed canned GitHub API JSON / assets.
// Differences from Python (deliberate):
//  - Ydl is a small struct of callbacks (report_warning / report_error /
//    to_screen / write_debug) plus a shared int* download_retcode. There
//    is no _format_err: the "unofficial build" warning is plain text,
//    without the ANSI colour codes Python adds.
//  - Python's UpdateInfo.binary_name default is evaluated once at class
//    definition time (None when running from source); here it is computed
//    live from the Updater's variant at query_update() time.
//  - _get_system_deprecation() is Python-version specific: always nullopt.
//  - _get_variant_and_executable_path(): there is no sys.frozen /
//    zipimporter in C++, so auto-detection returns "unknown" (with the
//    real executable path from /proc/self/exe). native_exe_variant()
//    implements the platform.machine()/libc mapping from the frozen
//    branch, for callers that need it.
//  - system_identifier() mirrors the Python shape but reports the C++
//    runtime ("C++17 (native ...)") instead of a Python version.
//  - update(): the Windows atexit deletion of the .old file (ping +
//    del) is not implemented; on win_* variants the .old file is left
//    in place. restart() uses std::system() with a shell-quoted argv
//    (Python uses Popen with an argv list).
//  - Python's update()/query_update() return None on failure paths;
//    here they return false / std::nullopt.
//  - _process_update_spec(): a malformed lock line (too few fields)
//    raises ValueError in Python; here it is skipped.
//  - query_update() with requested_tag == 'latest' and no
//    requested_version: Python's resolved_tag is None; here it falls
//    back to the requested tag ('latest').
//  - JSON parsing in _call_api() is a small hand-rolled extractor for
//    the top-level string fields tag_name/target_commitish/name/body
//    (no nlohmann/json or other external library).
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace ytdlp {

// ---- errors thrown by a Downloader (cf. networking/exceptions.py) ----
class HttpError : public std::runtime_error {
public:
    explicit HttpError(int status, const std::string& what = "");
    int status() const { return status_; }

private:
    int status_;
};

class NetworkError : public std::runtime_error {
public:
    explicit NetworkError(const std::string& what) : std::runtime_error(what) {}
};

// _GitHubError: GitHub answered with an error webpage (HTTP 200).
class GitHubError : public std::runtime_error {
public:
    explicit GitHubError(const std::string& what) : std::runtime_error(what) {}
};

// Downloader: fetch url with headers, return the raw body bytes.
// Throws HttpError{status} / NetworkError on failure.
using Downloader = std::function<std::vector<uint8_t>(
    const std::string& url, const std::map<std::string, std::string>& headers)>;

// Minimal YoutubeDL interface used by update.py: only the methods the
// updater calls. download_retcode is shared by pointer (Python keeps it
// as ydl._download_retcode; _report_error() sets it to 100).
struct Ydl {
    std::function<void(const std::string&)> report_warning = [](const std::string&) {};
    // report_error(msg, expected): expected=true maps to Python's tb=False.
    std::function<void(const std::string&, bool)> report_error = [](const std::string&, bool) {};
    std::function<void(const std::string&)> to_screen = [](const std::string&) {};
    std::function<void(const std::string&)> write_debug = [](const std::string&) {};
    int* download_retcode = nullptr;
};

// Version constants, ported verbatim from yt_dlp/version.py.
// VARIANT / UPDATE_HINT are None there, hence std::nullopt defaults.
struct VersionInfo {
    std::string version = "2026.12.06";  // __version__
    std::string release_git_head = "7912b5ffb83f2ec6781f7945c295edd493522224";  // RELEASE_GIT_HEAD
    std::optional<std::string> variant;  // VARIANT
    std::optional<std::string> update_hint;  // UPDATE_HINT
    std::string channel = "stable";  // CHANNEL
    std::string origin = "yt-dlp/yt-dlp";  // ORIGIN
};

inline VersionInfo default_version_info() { return VersionInfo{}; }

inline const std::map<std::string, std::string>& update_sources() {
    static const std::map<std::string, std::string> sources = {
        {"stable", "yt-dlp/yt-dlp"},
        {"nightly", "yt-dlp/yt-dlp-nightly-builds"},
        {"master", "yt-dlp/yt-dlp-master-builds"},
    };
    return sources;
}

inline const std::string& repository() {
    static const std::string repo = "yt-dlp/yt-dlp";
    return repo;
}

// ---- pure helpers (mirroring update.py module-level functions) ----

// _VERSION_RE.fullmatch: (\d+\.)*\d+
bool is_version_string(const std::string& s);
// version_tuple(): split on [-.] and parse each part as int.
// Throws std::invalid_argument on a non-numeric part (Python: ValueError).
std::vector<long long> version_tuple(const std::string& v);
// _make_label(origin, tag, version=None)
std::string make_label(const std::string& origin, const std::string& tag,
                       const std::optional<std::string>& version = std::nullopt);
// _sha256_file(path): hex SHA-256 of the file. Throws on open/read error.
std::string sha256_file(const std::string& path);
// SHA-256 hex of in-memory bytes (used for the downloaded asset check).
std::string sha256_hex(const std::vector<uint8_t>& data);
// system_identifier(): 'C++17 (native <machine> <bits>) - <platform>
// (OpenSSL <ver>[, glibc <ver>])' -- same shape as Python's, but for the
// C++ runtime instead of a Python interpreter.
std::string system_identifier();
// _get_system_deprecation(): Python-version specific; always nullopt here.
inline std::optional<std::string> get_system_deprecation() { return std::nullopt; }
// What the variant of a PyInstaller-style exe on THIS machine would be
// (e.g. 'linux_exe' on glibc x86_64 Linux). Implements the
// platform.machine()/libc mapping from _get_variant_and_executable_path().
std::string native_exe_variant();
// _FILE_SUFFIXES lookup: 'yt-dlp' + suffix, or nullopt if not updateable
// by name (e.g. 'source' / 'unknown').
std::optional<std::string> binary_name_for_variant(const std::string& variant);
// is_non_updateable() for an explicit variant. variant_explicit is true
// when VARIANT was set (Python's `VARIANT`); it selects the 'unknown'
// vs 'other' fallback for variants missing from _NON_UPDATEABLE_REASONS.
std::optional<std::string> non_updateable_reason(
    const std::string& variant,
    const std::optional<std::string>& update_hint = std::nullopt,
    bool variant_explicit = false);
// _get_outdated_warning(): 90-day rule on __version__. Needs the
// non-updateable reason for the third line; pass it in (nullopt means
// updateable, so the 'Run "yt-dlp --update"...' text is used).
std::optional<std::string> outdated_warning(
    const VersionInfo& version, const std::optional<std::string>& non_updateable);
// Extract a top-level string field from a flat JSON object, honouring
// escapes (\" \\ \/ \b \f \n \r \t \uXXXX). Nullopt if absent/not a string.
std::optional<std::string> extract_json_string_field(const std::string& json,
                                                     const std::string& key);
// POSIX shell quoting of an argv list (Python shlex.join equivalent).
std::string shell_quote_argv(const std::vector<std::string>& argv);

struct UpdateInfo {
    std::string tag;
    std::optional<std::string> version;
    std::optional<std::string> requested_version;
    std::optional<std::string> commit;
    std::optional<std::string> binary_name;
    std::optional<std::string> checksum;
};

struct UpdaterConfig {
    VersionInfo version;  // CHANNEL/ORIGIN/__version__/etc; replaceable for tests
    std::map<std::string, std::string> sources = update_sources();
    // detect_variant() seam: if set, this variant is used directly
    // (tests pass 'source' / 'linux_exe' / ...). Otherwise VARIANT from
    // VersionInfo wins, else auto-detection ("unknown", see header).
    std::optional<std::string> variant_override;
    // Executable path for filename()/update(). Empty = auto-detect
    // (/proc/self/exe, else argv[0]).
    std::string executable_path;
    // Command line for restart(). Empty = unknown (restart() throws).
    std::vector<std::string> argv;
};

class Updater {
public:
    // target: as passed to `yt-dlp --update <target>`; nullopt = no
    // target (use the default channel). Mirrors Updater.__init__.
    Updater(Ydl& ydl, Downloader downloader,
            std::optional<std::string> target = std::nullopt,
            UpdaterConfig config = {});

    // Parsed target (cf. __init__ attributes).
    const std::string& requested_channel() const { return requested_channel_; }
    const std::string& requested_tag() const { return requested_tag_; }
    const std::optional<std::string>& requested_repo() const { return requested_repo_; }
    bool exact() const { return exact_; }
    const std::string& identifier() const { return identifier_; }
    bool restart_blocked() const { return restart_blocked_; }

    std::string current_version() const { return config_.version.version; }
    std::string current_commit() const { return config_.version.release_git_head; }

    // detect_variant() / _get_variant_and_executable_path()
    std::string detect_variant() const;
    std::pair<std::string, std::string> variant_and_executable_path() const;
    // current_git_head(): popen 'git rev-parse --short HEAD' in the
    // executable's directory, only when variant == 'source'.
    std::optional<std::string> current_git_head() const;

    std::optional<std::string> is_non_updateable() const;
    std::optional<std::string> binary_name() const;
    std::optional<std::string> outdated_warning() const;
    std::string filename() const;  // realpath of the executable path
    const std::vector<std::string>& cmd() const { return config_.argv; }

    // _download_asset(name, tag=None): latest/download or download/{tag}.
    // Throws GitHubError if the first 512 bytes contain '<!DOCTYPE html>'.
    std::vector<uint8_t> download_asset(const std::string& name,
                                        std::optional<std::string> tag = std::nullopt);
    // _get_version_info(tag) -> (requested_version, target_commitish).
    // A version-like tag returns (tag, nullopt) without any API call.
    std::pair<std::optional<std::string>, std::optional<std::string>> get_version_info(
        const std::string& tag);
    // _download_update_spec(source_tags): 404 skips to the next tag.
    std::optional<std::string> download_update_spec(
        const std::vector<std::optional<std::string>>& source_tags);
    // _process_update_spec(lockfile, resolved_tag): lockV2/lock, both
    // supported; nullopt when the build is blocked for this identifier.
    std::optional<std::string> process_update_spec(const std::string& lockfile,
                                                   const std::string& resolved_tag);
    // _version_compare(a, b): version-tuple >= if 'a.b' is version-like,
    // else a == b. (Must not be called when exact() is true, per Python.)
    bool version_compare(const std::string& a, const std::string& b) const;

    std::optional<UpdateInfo> query_update(bool output = false);
    // update(): no argument queries first (Python's NO_DEFAULT).
    // update(info): nullopt means "no update" -> false.
    bool update();
    bool update(const std::optional<UpdateInfo>& update_info);
    // restart(): runs cmd() via std::system(), returns the returncode.
    // Throws std::runtime_error when the command is unknown. When
    // blocked (unofficial repo / unverified build), reports the error
    // and returns ydl._download_retcode instead.
    int restart();
    void block_restart(const std::string& msg);

    // Error helpers (mirroring the _report_* methods; _report_error
    // sets *ydl.download_retcode = 100).
    void report_error(const std::string& msg, bool expected = false);
    bool report_permission_error(const std::string& file);
    bool report_network_error(const std::string& action, const std::string& delim = ";",
                              const std::optional<std::string>& tag = std::nullopt);

private:
    struct ApiInfo {
        std::optional<std::string> tag_name;
        std::optional<std::string> target_commitish;
        std::optional<std::string> name;
        std::optional<std::string> body;
    };
    ApiInfo call_api(const std::string& tag);

    Ydl& ydl_;
    Downloader downloader_;
    UpdaterConfig config_;
    std::string requested_channel_;
    std::string requested_tag_ = "latest";
    std::optional<std::string> requested_repo_;
    bool exact_ = false;
    std::string identifier_;
    bool restart_blocked_ = false;
    std::string restart_block_msg_;
};

// run_update(ydl): deprecated in Python; kept as a thin wrapper.
bool run_update(Ydl& ydl, Downloader downloader, UpdaterConfig config = {});

}  // namespace ytdlp
