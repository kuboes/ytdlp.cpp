// ISM (Smooth Streaming) downloader: port of yt_dlp/downloader/ism.py
// (IsmFD) with write_piff_header / extract_box_data.
//
// Notes vs Python:
//  - HTTPError from a fragment download is caught in real_download and
//    fed to the RetryManager (like Python's `except HTTPError`), so a
//    404 fragment is retried then skipped when skip_unavailable_fragments
//    (default true); with skip_unavailable_fragments=false it returns
//    false.  (Python's `download_fragment` returning false instead of
//    raising is covered by the `if (!ok) return false` branch.)
//  - info_dict is copied locally because Python mutates
//    info_dict['_download_params']['track_id'].
#pragma once
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "downloader_fragment.hpp"
#include "downloader_http.hpp"  // OutputSink
#include "infodict.hpp"
#include "process_runner.hpp"

namespace ytdlp {

// PIFF header writer (write_piff_header in ism.py).  `params` is the
// info_dict['_download_params'] object: track_id, fourcc, duration,
// stream_type (required); timescale, language, height, width,
// channels, bits_per_sample, sampling_rate, nal_unit_length_field,
// codec_private_data (per stream type).  Throws DownloadError for
// unknown stream types / fourccs (Python: assert False).
void write_piff_header(OutputSink& stream, const Value& params);

// Walk nested boxes: extract_box_data(data, ['moof', 'traf', 'tfhd']).
// Throws DownloadError on truncation / a box smaller than its header.
std::vector<uint8_t> extract_box_data(const std::vector<uint8_t>& data,
                                      const std::vector<std::string>& box_sequence);

class IsmFD : public FragmentFD {
public:
    IsmFD(YdlHooks hooks = YdlHooks(), Value params = Value::object({}),
          UrlOpener urlopen = nullptr);
    std::string fd_name() const override { return "ism"; }
    bool real_download(const std::string& filename, const Value& info_dict) override;
};

}  // namespace ytdlp
