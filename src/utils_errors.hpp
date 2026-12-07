// Errors from yt_dlp/utils/_utils.py (YoutubeDLError hierarchy).
// C++: std::runtime_error subclasses carrying the Python fields the
// ports need (expected / cause / video_id). No Python traceback.
#pragma once
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace ytdlp {

struct YoutubeDLError : std::runtime_error {
    explicit YoutubeDLError(const std::string& msg = "") : std::runtime_error(msg) {}
    std::string msg() const { return what(); }
};

struct ExtractorError : YoutubeDLError {
    bool expected = false;
    std::string cause;
    std::optional<std::string> video_id;
    std::string ie;
    ExtractorError(const std::string& msg = "", bool expected_ = false,
                   const std::string& cause_ = "", std::optional<std::string> video_id_ = std::nullopt,
                   const std::string& ie_ = "")
        : YoutubeDLError(msg), expected(expected_), cause(cause_), video_id(std::move(video_id_)), ie(ie_) {}
};

struct UnsupportedError : ExtractorError {
    explicit UnsupportedError(const std::string& url)
        : ExtractorError("Unsupported URL: " + url) {}
};
struct RegexNotFoundError : ExtractorError {
    explicit RegexNotFoundError(const std::string& msg = "Regex not found")
        : ExtractorError(msg) {}
};
struct GeoRestrictedError : ExtractorError {
    std::vector<std::string> countries;
    GeoRestrictedError(const std::string& msg = "", std::vector<std::string> countries_ = {})
        : ExtractorError(msg), countries(std::move(countries_)) {}
};
struct UserNotLive : ExtractorError {
    explicit UserNotLive(const std::string& msg = "") : ExtractorError(msg) {}
};
struct DownloadError : YoutubeDLError {
    explicit DownloadError(const std::string& msg = "") : YoutubeDLError(msg) {}
};
struct EntryNotInPlaylist : YoutubeDLError {
    explicit EntryNotInPlaylist(const std::string& msg = "") : YoutubeDLError(msg) {}
};
struct SameFileError : YoutubeDLError {
    std::string filename;
    explicit SameFileError(const std::string& filename_ = "") : YoutubeDLError("Same file: " + filename_), filename(filename_) {}
};
struct PostProcessingError : YoutubeDLError {
    explicit PostProcessingError(const std::string& msg = "") : YoutubeDLError(msg) {}
};
struct DownloadCancelled : YoutubeDLError {
    explicit DownloadCancelled(const std::string& msg = "") : YoutubeDLError(msg) {}
};
struct ExistingVideoReached : DownloadCancelled {
    explicit ExistingVideoReached(const std::string& msg = "") : DownloadCancelled(msg) {}
};
struct RejectedVideoReached : DownloadCancelled {
    explicit RejectedVideoReached(const std::string& msg = "") : DownloadCancelled(msg) {}
};
struct MaxDownloadsReached : DownloadCancelled {
    explicit MaxDownloadsReached(const std::string& msg = "") : DownloadCancelled(msg) {}
};
struct ReExtractInfo : YoutubeDLError {
    bool expected = false;
    ReExtractInfo(const std::string& msg = "", bool expected_ = false) : YoutubeDLError(msg), expected(expected_) {}
};
struct ThrottledDownload : ReExtractInfo { ThrottledDownload() : ReExtractInfo("Throttled download") {} };
// OSError subclass (utils/_utils.py): raised by sanitize_open on
// platforms without file locking (win32); msg is a class attribute.
struct LockingUnsupportedError : std::runtime_error {
    static constexpr const char* msg = "File locking is not supported";
    LockingUnsupportedError() : std::runtime_error(msg) {}
};
struct UnavailableVideoError : YoutubeDLError {
    explicit UnavailableVideoError(const std::string& msg = "") : YoutubeDLError(msg) {}
};
struct ContentTooShortError : YoutubeDLError {
    long long downloaded = 0, expected = 0;
    ContentTooShortError(long long d, long long e)
        : YoutubeDLError("Content too short"), downloaded(d), expected(e) {}
};
struct XAttrMetadataError : YoutubeDLError {
    int code = 0;
    XAttrMetadataError(int code_ = 0, const std::string& msg = "Unknown error")
        : YoutubeDLError(msg), code(code_) {}
};
struct XAttrUnavailableError : YoutubeDLError {
    explicit XAttrUnavailableError(const std::string& msg = "") : YoutubeDLError(msg) {}
};
struct UnsafeExecExpansionError : YoutubeDLError {
    explicit UnsafeExecExpansionError(const std::string& msg = "") : YoutubeDLError(msg) {}
};

}  // namespace ytdlp
