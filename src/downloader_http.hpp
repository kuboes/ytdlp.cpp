// Port of yt_dlp/downloader/http.py (376 lines): HttpFD.
//
// The YoutubeDL object is NOT ported: ydl.urlopen is the injected
// UrlOpener (tests use a fake in-memory transport; no test touches a
// real network). Everything else (report_*, hooks, sanitize_open,
// RetryManager) comes from FileDownloader.
//
// Differences from Python (deliberate):
//  - The DownloadContext dict is a plain struct (HttpCtx).
//  - request_data is a string in the info dict (bytes in Python);
//    it is sent as the Request body.
//  - The outer retry loop uses the ported RetryManager plus
//    clear_error()/decrement_attempt() for NextFragment (Python:
//    retry.error = None; retry.attempt -= 1).
//  - Random chunk sizes use std::mt19937_64 (Python: random.randint).
//  - The 416 fallback re-opens without a Range header; a missing
//    Content-Length there raises std::runtime_error (Python: KeyError).
//  - Writing to stdout ('-') goes through OutputSink (::write on fd 1).
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "downloader_common.hpp"
#include "networking.hpp"
#include "utils_misc.hpp"

namespace ytdlp {

// ydl.urlopen: injected transport. Throws HTTPError / TransportError
// like Python's urlopen.
using UrlOpener = std::function<std::shared_ptr<Response>(const Request&)>;

// Writable sink: a locked file, or stdout when the filename is '-'.
struct OutputSink {
    std::optional<LockedFile> file;
    bool is_stdout = false;
    bool open() const { return file.has_value() || is_stdout; }
    void write(const std::vector<uint8_t>& data);
    void write(const std::string& s);
    void close();
};

class HttpFD : public FileDownloader {
public:
    HttpFD(YdlHooks hooks = YdlHooks(), Value params = Value::object({}),
           UrlOpener urlopen = nullptr);
    std::string fd_name() const override { return "http"; }

    bool real_download(const std::string& filename, const Value& info_dict) override;

    const UrlOpener& urlopen() const { return urlopen_; }
    void set_urlopen(UrlOpener u) { urlopen_ = std::move(u); }
    // Filetime of the last finished download (updatetime path), for
    // FragmentFD::_download_fragment (Python mutates info_dict).
    std::optional<long long> last_filetime() const { return last_filetime_; }

protected:
    // Throws DownloadError when no opener is injected.
    std::shared_ptr<Response> urlopen_request(const Request& req) const;

    // Mutable download state (Python's DownloadContext dict).
    struct Ctx {
        std::string filename;
        std::string tmpfilename;
        std::shared_ptr<Response> data;
        OutputSink stream;
        std::string open_mode = "wb";
        long long resume_len = 0;
        bool is_resume = false;
        long long chunk_size = 0;
        long long block_size = 1024;
        double start_time = 0;
        std::optional<long long> content_len;
        std::optional<long long> data_len;
        std::optional<double> throttle_start;
    };
    void establish_connection(Ctx& ctx, const std::string& url,
                              const std::optional<std::vector<uint8_t>>& request_data,
                              const HTTPHeaderDict& headers, RequestExtensions extensions,
                              bool is_test, long long chunk_size_param,
                              const Value& info_dict);
    bool download_inner(Ctx& ctx, const Value& info_dict, bool is_test);
    void close_stream(Ctx& ctx);

    UrlOpener urlopen_;
    std::optional<long long> last_filetime_;
};

}  // namespace ytdlp
