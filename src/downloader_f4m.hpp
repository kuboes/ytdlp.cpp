// F4M (Adobe HDS) downloader: port of yt_dlp/downloader/f4m.py
// (F4mFD) with its FlvReader / bootstrap parsing / FLV writing.
//
// Notes vs Python:
//  - The manifest XML is parsed by a small namespace-aware parser in
//    this module (ElementTree equivalent for the f4m tags used here:
//    media / bootstrapInfo / baseURL / pv-2.0 / metadata /
//    drmAdditionalHeader*, namespaces f4m/1.0 and f4m/2.0).
//  - download_fragment() returns false on any failure (it does not
//    surface the HTTP status), so the live 404/410 "keep up with the
//    live window" continuation is not ported: a failed fragment
//    returns false, like Python's `if not success: return False`.
//  - report_error is the non-throwing hook (C++ FileDownloader
//    convention); empty media / DRM errors return false after
//    reporting, instead of Python's raise-via-trouble.
#pragma once
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "downloader_fragment.hpp"
#include "downloader_http.hpp"  // OutputSink
#include "infodict.hpp"

namespace ytdlp {

struct DataTruncatedError : std::runtime_error {
    explicit DataTruncatedError(const std::string& msg) : std::runtime_error(msg) {}
};

// Reader for FLV / bootstrap boxes (FlvReader in f4m.py).
class FlvReader {
public:
    explicit FlvReader(std::vector<uint8_t> data) : data_(std::move(data)) {}

    std::vector<uint8_t> read_bytes(size_t n);  // throws DataTruncatedError
    uint64_t read_unsigned_long_long();
    uint32_t read_unsigned_int();
    uint8_t read_unsigned_char();
    std::vector<uint8_t> read_string();  // NUL-terminated

    // (box_size, box_type, box_data)
    std::tuple<uint64_t, std::string, std::vector<uint8_t>> read_box_info();

    struct AsrtInfo {
        std::vector<std::pair<uint32_t, uint32_t>> segment_run;  // (first_segment, fragments_per_segment)
    };
    struct AfrtFragment {
        uint32_t first = 0;
        uint64_t ts = 0;
        uint32_t duration = 0;
        std::optional<uint8_t> discontinuity_indicator;
    };
    struct AfrtInfo {
        std::vector<AfrtFragment> fragments;
    };
    struct BootInfo {
        std::vector<AsrtInfo> segments;
        std::vector<AfrtInfo> fragments;
        bool live = false;
    };

    AsrtInfo read_asrt();
    AfrtInfo read_afrt();
    BootInfo read_abst();
    BootInfo read_bootstrap_info();

private:
    std::vector<uint8_t> data_;
    size_t pos_ = 0;
};

FlvReader::BootInfo read_bootstrap_info(const std::vector<uint8_t>& bootstrap_bytes);
// [(segment, fragment)] for each fragment; live streams keep the last 2.
std::vector<std::pair<long long, long long>> build_fragments_list(
    const FlvReader::BootInfo& boot_info);

void write_flv_header(OutputSink& stream);
void write_metadata_tag(OutputSink& stream,
                        const std::optional<std::vector<uint8_t>>& metadata);

class F4mFD : public FragmentFD {
public:
    F4mFD(YdlHooks hooks = YdlHooks(), Value params = Value::object({}),
          UrlOpener urlopen = nullptr);
    std::string fd_name() const override { return "f4m"; }
    bool real_download(const std::string& filename, const Value& info_dict) override;
};

}  // namespace ytdlp
