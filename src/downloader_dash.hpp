// DASH segments downloader: port of yt_dlp/downloader/dash.py
// (DashSegmentsFD, FD_NAME 'dashsegments').
//
// Notes vs Python:
//  - 'fragments' is a Value array here (no callables/generators); a
//    string value raises ReExtractInfo exactly like Python (the
//    --load-info-json re-extract case).
//  - Live DASH: Python calls report_error but keeps going (it raises
//    only via trouble/ignoreerrors); here report_error is the
//    non-throwing hook and execution continues, matching the C++
//    FileDownloader convention.
//  - The fragment-delegation call uses default=None (""), like Python.
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "downloader_fragment.hpp"
#include "infodict.hpp"
#include "process_runner.hpp"

namespace ytdlp {

class DashSegmentsFD : public FragmentFD {
public:
    DashSegmentsFD(YdlHooks hooks = YdlHooks(), Value params = Value::object({}),
                   UrlOpener urlopen = nullptr, ProcessRunner runner = default_process_runner(),
                   std::shared_ptr<YoutubeDLCookieJar> cookiejar = nullptr);
    std::string fd_name() const override { return "dashsegments"; }
    bool real_download(const std::string& filename, const Value& info_dict) override;

    // Pure part, exposed for tests: resolve one format's fragments
    // (test mode -> first fragment only), skipping frag_index <=
    // ctx.fragment_index, joining fragment_base_url + path when the
    // fragment has no url, and appending extra_query.
    std::vector<Fragment> get_fragments(const Value& fmt, const FragCtx& ctx,
                                        const std::map<std::string, std::vector<std::string>>* extra_query);

private:
    ProcessRunner runner_;
    std::shared_ptr<YoutubeDLCookieJar> cookiejar_;
};

}  // namespace ytdlp
