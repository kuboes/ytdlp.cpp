// HLS (m3u8) native downloader: port of yt_dlp/downloader/hls.py
// (HlsFD, FD_NAME 'hlsnative').
//
// Notes vs Python:
//  - AES-128 is always available here (OpenSSL), so the
//    "pycryptodomex is not available" warning branch in real_download
//    is dead and omitted; the Generic live-stream branch is kept.
//  - supports_manifest() is the FileDownloader default (None in
//    Python) for every downloader, so fragment downloads are never
//    delegated to an external downloader in practice; the selection
//    code is kept for structure, the delegation path stays reachable
//    if a downloader ever reports manifest support.
//  - 'write_pages' manifest dumping is not implemented (no
//    _request_dump_filename port); the manifest is still fetched.
//  - The manifest is decoded as UTF-8 with errors ignored in Python;
//    here invalid bytes are kept (std::string is a byte string).
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "downloader_fragment.hpp"
#include "infodict.hpp"
#include "process_runner.hpp"

namespace ytdlp {

class HlsFD : public FragmentFD {
public:
    HlsFD(YdlHooks hooks = YdlHooks(), Value params = Value::object({}),
          UrlOpener urlopen = nullptr, ProcessRunner runner = default_process_runner(),
          std::shared_ptr<YoutubeDLCookieJar> cookiejar = nullptr);
    std::string fd_name() const override { return "hlsnative"; }
    bool real_download(const std::string& filename, const Value& info_dict) override;

    // Pure parts, exposed for tests.
    static bool has_drm(const std::string& manifest);
    static bool can_download(const std::string& manifest, const Value& info_dict,
                             bool allow_unplayable_formats = false);
    // Build the fragment list from a manifest (the second pass of
    // real_download).  man_url is the manifest URL (after redirects).
    // Fragments with frag_index <= resume_index are skipped (the .ytdl
    // resume point).  Returns false on the '#EXT-X-MAP after media
    // fragments' error (and calls report_error).
    bool build_fragments(const std::string& manifest, const std::string& man_url,
                         const Value& info_dict, long long resume_index,
                         std::vector<Fragment>& out);
    // First pass of real_download: count media/ad fragments.
    static std::pair<long long, long long> count_fragments(const std::string& manifest);

private:
    ProcessRunner runner_;
    std::shared_ptr<YoutubeDLCookieJar> cookiejar_;
};

// FileDownloader.supports_manifest default: no downloader supports a
// manifest (Python returns None).  Kept as a function so the
// delegation check in real_download reads like the original.
bool downloader_supports_manifest(const std::string& name, const std::string& manifest);

}  // namespace ytdlp
