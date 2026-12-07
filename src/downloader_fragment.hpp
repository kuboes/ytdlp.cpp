// Port of yt_dlp/downloader/fragment.py (526 lines): FragmentFD.
//
// The YoutubeDL object is NOT ported: ydl.urlopen is the injected
// UrlOpener (shared with HttpFD), ydl calls go through YdlHooks.
// Fragment downloads use an inner HttpFD with silenced screen output
// (HttpQuietDownloader in Python).
//
// Differences from Python (deliberate):
//  - The ctx dict is a plain struct (FragCtx). `live` is tri-state
//    (No / Yes / FromStart: dash's 'is_from_start'); `__do_ytdl_file`
//    uses "live is not True", so FromStart still writes a .ytdl file.
//  - decrypt_info KEY/IV are std::string byte blobs in the Value
//    (Value has no bytes type). Fragments are passed by value; the
//    decrypt_info Value is shared between copies (like Python's
//    shared dict), so a fetched KEY is cached for later fragments.
//  - The concurrent path uses std::thread with an atomic index and
//    ordered results instead of ThreadPoolExecutor.map; an external
//    `tpe` cannot be injected. KeyboardInterrupt handling is omitted
//    (interrupt_trigger is still honoured).
//  - fragment filetime comes from HttpFD::last_filetime() (Python
//    mutates the fragment info dict in place).
#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "downloader_common.hpp"
#include "downloader_http.hpp"
#include "infodict.hpp"
#include "networking.hpp"

namespace ytdlp {

// One fragment (Python dict): frag_index / url / decrypt_info /
// byte_range {start, end} / media_sequence / fragment_count / index.
struct Fragment {
    long long frag_index = 0;
    std::string url;
    Value decrypt_info;  // object or null
    std::optional<std::pair<long long, long long>> byte_range;
    long long media_sequence = 0;
    std::optional<long long> fragment_count;
    std::optional<long long> index;
};

enum class LiveMode { No, Yes, FromStart };

// Mutable fragment-download state (Python's ctx dict).
struct FragCtx {
    std::string filename;
    std::string tmpfilename;
    LiveMode live = LiveMode::No;
    long long total_frags = 0;
    long long ad_frags = 0;
    long long fragment_index = 0;
    std::optional<long long> fragment_count;
    std::optional<std::string> last_error;
    std::string fragment_filename_sanitized;
    std::optional<long long> fragment_filetime;
    long long frag_resume_len = 0;
    std::shared_ptr<HttpFD> dl;
    std::shared_ptr<OutputSink> dest_stream;
    long long complete_frags_downloaded_bytes = 0;
    double started = 0;
    double speed = 0;
    std::optional<long long> max_progress;
    std::optional<long long> progress_idx;
    Value extra_state = Value::object({});
    std::optional<std::string> ctx_id;
    bool ytdl_corrupt = false;

    bool is_live() const { return live != LiveMode::No; }
    // Python: ctx['live'] is not True (FromStart counts as not-True).
    bool do_ytdl_file() const { return live != LiveMode::Yes; }
};

struct FragDownloadOptions {
    std::function<bool(long long idx)> is_fatal = [](long long) { return false; };
    // pack_func(content, frag_index): transform a fragment before append.
    std::function<std::vector<uint8_t>(const std::vector<uint8_t>&, long long)> pack_func;
    std::function<std::vector<uint8_t>()> finish_func;
    std::shared_ptr<std::atomic<bool>> interrupt_trigger;
};

class FragmentFD : public FileDownloader {
public:
    FragmentFD(YdlHooks hooks = YdlHooks(), Value params = Value::object({}),
               UrlOpener urlopen = nullptr);
    std::string fd_name() const override { return "fragment"; }
    // Base class: Python raises NotImplementedError.
    bool real_download(const std::string&, const Value&) override {
        throw DownloadError("FragmentFD: real_download not implemented");
    }

    // urlopen is shared with the inner HttpFD.
    const UrlOpener& urlopen() const { return urlopen_; }

    void report_retry_fragment(const std::string& err, long long frag_index, int count, int retries);
    void report_skip_fragment(long long frag_index, const std::string& err = "");

    Request prepare_url(const Value& info_dict, const std::string& url);
    void prepare_and_start_frag_download(FragCtx& ctx, const Value& info_dict);

    void read_ytdl_file(FragCtx& ctx);
    void write_ytdl_file(FragCtx& ctx);
    bool do_ytdl_file(const FragCtx& ctx) const;

    // Returns false when the fragment download itself failed.
    bool download_fragment(FragCtx& ctx, const std::string& frag_url, const Value& info_dict,
                           const std::optional<HTTPHeaderDict>& headers = std::nullopt,
                           const std::optional<std::string>& request_data = std::nullopt);
    // nullopt when there is no fragment file to read.
    std::optional<std::vector<uint8_t>> read_fragment(FragCtx& ctx);
    void append_fragment(FragCtx& ctx, const std::vector<uint8_t>& frag_content);

    void prepare_frag_download(FragCtx& ctx);
    double start_frag_download(FragCtx& ctx, const Value& info_dict);
    bool finish_frag_download(FragCtx& ctx, const Value& info_dict);
    void prepare_external_frag_download(FragCtx& ctx);

    // decrypt_fragment(fragment, content): nullopt content passes
    // through as nullopt (Python returns None).
    using Decrypter =
        std::function<std::optional<std::vector<uint8_t>>(Fragment&, const std::optional<std::vector<uint8_t>>&)>;
    Decrypter decrypter(const Value& info_dict);

    bool download_and_append_fragments(FragCtx& ctx, std::vector<Fragment> fragments,
                                       const Value& info_dict,
                                       const FragDownloadOptions& opts = {});
    // args: (ctx, fragments, info_dict) triples.
    bool download_and_append_fragments_multiple(
        std::vector<std::tuple<FragCtx*, std::vector<Fragment>, Value>> args,
        const FragDownloadOptions& opts = {});

protected:
    UrlOpener urlopen_;
    std::shared_ptr<Response> urlopen_request(const Request& req) const;

private:
    // append_fragment closure (true to continue, false to stop).
    bool append_one_fragment(FragCtx& ctx,
                             const std::optional<std::vector<uint8_t>>& frag_content,
                             long long frag_index,
                             const std::function<bool(long long)>& is_fatal_fn,
                             const FragDownloadOptions& opts);
    // One fragment's download with the retry policy (Python's
    // download_fragment closure inside download_and_append_fragments).
    void download_single_fragment(FragCtx& ctx, const Fragment& fragment,
                                  const Value& info_dict,
                                  const std::function<bool(long long)>& is_fatal_fn);
};

}  // namespace ytdlp
