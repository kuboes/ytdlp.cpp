// Port of yt_dlp/downloader/ism.py (IsmFD).
#include "downloader_ism.hpp"

#include <chrono>
#include <cstring>
#include <ctime>

#include "utils_errors.hpp"
#include "utils_misc.hpp"  // RetryManager

namespace ytdlp {
namespace {

// ---- big-endian writers (struct.Struct equivalents) ----
void put_u8(std::vector<uint8_t>& out, uint8_t v) { out.push_back(v); }
void put_u16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back((uint8_t)(v >> 8));
    out.push_back((uint8_t)v);
}
void put_u32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back((uint8_t)(v >> 24));
    out.push_back((uint8_t)(v >> 16));
    out.push_back((uint8_t)(v >> 8));
    out.push_back((uint8_t)v);
}
void put_u64(std::vector<uint8_t>& out, uint64_t v) {
    for (int i = 7; i >= 0; --i) out.push_back((uint8_t)(v >> (i * 8)));
}
void put_s16(std::vector<uint8_t>& out, int16_t v) { put_u16(out, (uint16_t)v); }
void put_s32(std::vector<uint8_t>& out, int32_t v) { put_u32(out, (uint32_t)v); }
// '>Hxx': u16 followed by two zero bytes.
void put_u1616(std::vector<uint8_t>& out, uint16_t v) {
    put_u16(out, v);
    out.push_back(0);
    out.push_back(0);
}
// '>bx' / '>Bx': one (signed/unsigned) byte followed by a pad byte.
void put_s88(std::vector<uint8_t>& out, int8_t v) {
    out.push_back((uint8_t)v);
    out.push_back(0);
}
void put_u88(std::vector<uint8_t>& out, uint8_t v) {
    out.push_back(v);
    out.push_back(0);
}

std::vector<uint8_t> make_box(const std::string& type, const std::vector<uint8_t>& payload) {
    std::vector<uint8_t> out;
    put_u32(out, (uint32_t)(8 + payload.size()));
    out.insert(out.end(), type.begin(), type.end());
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}

std::vector<uint8_t> make_full_box(const std::string& type, uint8_t version, uint32_t flags,
                                   const std::vector<uint8_t>& payload) {
    std::vector<uint8_t> inner;
    inner.push_back(version);
    inner.push_back((uint8_t)(flags >> 16));
    inner.push_back((uint8_t)(flags >> 8));
    inner.push_back((uint8_t)flags);
    inner.insert(inner.end(), payload.begin(), payload.end());
    return make_box(type, inner);
}

uint32_t be32(const uint8_t* p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

std::vector<uint8_t> unhexlify_local(const std::string& hex) {
    if (hex.size() % 2 != 0) throw DownloadError("ISM: odd-length codec_private_data");
    auto nibble = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        throw DownloadError("ISM: non-hex character in codec_private_data");
    };
    std::vector<uint8_t> out;
    for (size_t i = 0; i < hex.size(); i += 2) {
        out.push_back((uint8_t)(nibble(hex[i]) * 16 + nibble(hex[i + 1])));
    }
    return out;
}

// Split bytes on a 4-byte marker (bytes.split(marker)).
std::vector<std::vector<uint8_t>> split_bytes(const std::vector<uint8_t>& data,
                                              const std::vector<uint8_t>& marker) {
    std::vector<std::vector<uint8_t>> parts;
    size_t start = 0;
    while (true) {
        size_t pos = std::string::npos;
        for (size_t i = start; i + marker.size() <= data.size(); ++i) {
            if (std::memcmp(data.data() + i, marker.data(), marker.size()) == 0) {
                pos = i;
                break;
            }
        }
        if (pos == std::string::npos) {
            parts.emplace_back(data.begin() + (long)start, data.end());
            break;
        }
        parts.emplace_back(data.begin() + (long)start, data.begin() + (long)pos);
        start = pos + marker.size();
    }
    return parts;
}

}  // namespace

std::vector<uint8_t> extract_box_data(const std::vector<uint8_t>& data,
                                      const std::vector<std::string>& box_sequence) {
    size_t pos = 0;
    while (true) {
        if (pos + 8 > data.size()) throw DownloadError("ISM: truncated box header");
        uint32_t box_size = be32(data.data() + pos);
        std::string box_type(data.begin() + (long)pos + 4, data.begin() + (long)pos + 8);
        if (box_size < 8) throw DownloadError("ISM: box smaller than its header");
        if (box_type == box_sequence[0]) {
            if (pos + box_size > data.size()) throw DownloadError("ISM: truncated box data");
            std::vector<uint8_t> box_data(data.begin() + (long)pos + 8,
                                          data.begin() + (long)pos + box_size);
            if (box_sequence.size() == 1) return box_data;
            std::vector<std::string> rest(box_sequence.begin() + 1, box_sequence.end());
            return extract_box_data(box_data, rest);
        }
        pos += box_size;
    }
}

void write_piff_header(OutputSink& stream, const Value& params) {
    uint32_t track_id = (uint32_t)params.get_number("track_id", 0);
    std::string fourcc = params.get_string("fourcc");
    uint64_t duration = (uint64_t)params.get_number("duration", 0);
    uint32_t timescale = (uint32_t)params.get_number("timescale", 10000000);
    std::string language = params.get_string("language", "und");
    uint32_t height = (uint32_t)params.get_number("height", 0);
    uint32_t width = (uint32_t)params.get_number("width", 0);
    std::string stream_type = params.get_string("stream_type");
    uint64_t creation_time = (uint64_t)std::time(nullptr);
    uint64_t modification_time = creation_time;

    // ftyp
    std::vector<uint8_t> ftyp_payload = {'i', 's', 'm', 'l'};
    put_u32(ftyp_payload, 1);
    ftyp_payload.insert(ftyp_payload.end(), {'p', 'i', 'f', 'f', 'i', 's', 'o', '2'});
    stream.write(make_box("ftyp", ftyp_payload));

    // unity_matrix: (s32(0x10000) + s32(0)*3) * 2 + s32(0x40000000)
    std::vector<uint8_t> unity_matrix;
    for (int i = 0; i < 2; ++i) {
        put_s32(unity_matrix, 0x10000);
        put_s32(unity_matrix, 0);
        put_s32(unity_matrix, 0);
        put_s32(unity_matrix, 0);
    }
    put_s32(unity_matrix, 0x40000000);

    // mvhd (version 1)
    std::vector<uint8_t> mvhd_payload;
    put_u64(mvhd_payload, creation_time);
    put_u64(mvhd_payload, modification_time);
    put_u32(mvhd_payload, timescale);
    put_u64(mvhd_payload, duration);
    put_u1616(mvhd_payload, 1);   // rate
    put_s88(mvhd_payload, 1);     // volume
    put_u16(mvhd_payload, 0);     // reserved
    put_u32(mvhd_payload, 0);
    put_u32(mvhd_payload, 0);     // reserved
    mvhd_payload.insert(mvhd_payload.end(), unity_matrix.begin(), unity_matrix.end());
    for (int i = 0; i < 6; ++i) put_u32(mvhd_payload, 0);  // pre defined
    put_u32(mvhd_payload, 0xffffffff);                     // next track id
    std::vector<uint8_t> moov_payload = make_full_box("mvhd", 1, 0, mvhd_payload);

    // tkhd (version 1, flags 7)
    std::vector<uint8_t> tkhd_payload;
    put_u64(tkhd_payload, creation_time);
    put_u64(tkhd_payload, modification_time);
    put_u32(tkhd_payload, track_id);
    put_u32(tkhd_payload, 0);  // reserved
    put_u64(tkhd_payload, duration);
    put_u32(tkhd_payload, 0);
    put_u32(tkhd_payload, 0);  // reserved
    put_s16(tkhd_payload, 0);  // layer
    put_s16(tkhd_payload, 0);  // alternate group
    put_s88(tkhd_payload, stream_type == "audio" ? 1 : 0);  // volume
    put_u16(tkhd_payload, 0);                              // reserved
    tkhd_payload.insert(tkhd_payload.end(), unity_matrix.begin(), unity_matrix.end());
    put_u1616(tkhd_payload, (uint16_t)width);
    put_u1616(tkhd_payload, (uint16_t)height);
    std::vector<uint8_t> trak_payload =
        make_full_box("tkhd", 1, 0x1 | 0x2 | 0x4, tkhd_payload);

    // mdhd (version 1)
    std::vector<uint8_t> mdhd_payload;
    put_u64(mdhd_payload, creation_time);
    put_u64(mdhd_payload, modification_time);
    put_u32(mdhd_payload, timescale);
    put_u64(mdhd_payload, duration);
    uint16_t lang = 0;
    if (language.size() >= 3) {
        lang = (uint16_t)(((language[0] - 0x60) << 10) | ((language[1] - 0x60) << 5) |
                          (language[2] - 0x60));
    }
    put_u16(mdhd_payload, lang);
    put_u16(mdhd_payload, 0);  // pre defined
    std::vector<uint8_t> mdia_payload = make_full_box("mdhd", 1, 0, mdhd_payload);

    // hdlr (version 0)
    std::vector<uint8_t> hdlr_payload;
    put_u32(hdlr_payload, 0);  // pre defined
    if (stream_type == "audio") {
        hdlr_payload.insert(hdlr_payload.end(), {'s', 'o', 'u', 'n'});
        for (int i = 0; i < 3; ++i) put_u32(hdlr_payload, 0);
        const char* name = "SoundHandler";
        hdlr_payload.insert(hdlr_payload.end(), name, name + std::strlen(name) + 1);
    } else if (stream_type == "video") {
        hdlr_payload.insert(hdlr_payload.end(), {'v', 'i', 'd', 'e'});
        for (int i = 0; i < 3; ++i) put_u32(hdlr_payload, 0);
        const char* name = "VideoHandler";
        hdlr_payload.insert(hdlr_payload.end(), name, name + std::strlen(name) + 1);
    } else if (stream_type == "text") {
        hdlr_payload.insert(hdlr_payload.end(), {'s', 'u', 'b', 't'});
        for (int i = 0; i < 3; ++i) put_u32(hdlr_payload, 0);
        const char* name = "SubtitleHandler";
        hdlr_payload.insert(hdlr_payload.end(), name, name + std::strlen(name) + 1);
    } else {
        throw DownloadError("ISM: unknown stream_type '" + stream_type + "'");
    }
    auto hdlr_box = make_full_box("hdlr", 0, 0, hdlr_payload);
    mdia_payload.insert(mdia_payload.end(), hdlr_box.begin(), hdlr_box.end());

    // media header box per stream type
    std::vector<uint8_t> media_header_box;
    if (stream_type == "audio") {
        std::vector<uint8_t> smhd_payload;
        put_s88(smhd_payload, 0);  // balance
        put_u16(smhd_payload, 0);  // reserved
        media_header_box = make_full_box("smhd", 0, 0, smhd_payload);
    } else if (stream_type == "video") {
        std::vector<uint8_t> vmhd_payload;
        put_u16(vmhd_payload, 0);  // graphics mode
        for (int i = 0; i < 3; ++i) put_u16(vmhd_payload, 0);  // opcolor
        media_header_box = make_full_box("vmhd", 0, 1, vmhd_payload);
    } else if (stream_type == "text") {
        media_header_box = make_full_box("sthd", 0, 0, {});
    }
    std::vector<uint8_t> minf_payload = media_header_box;

    // dinf: dref with one url box (SELF_CONTAINED)
    std::vector<uint8_t> dref_payload;
    put_u32(dref_payload, 1);  // entry count
    auto url_box = make_full_box("url ", 0, 0x1, {});
    dref_payload.insert(dref_payload.end(), url_box.begin(), url_box.end());
    auto dinf_box = make_box("dinf", make_full_box("dref", 0, 0, dref_payload));
    minf_payload.insert(minf_payload.end(), dinf_box.begin(), dinf_box.end());

    // stsd
    std::vector<uint8_t> stsd_payload;
    put_u32(stsd_payload, 1);  // entry count
    std::vector<uint8_t> sample_entry_payload;
    for (int i = 0; i < 6; ++i) sample_entry_payload.push_back(0);  // reserved
    put_u16(sample_entry_payload, 1);  // data reference index
    std::vector<uint8_t> sample_entry_box;
    if (stream_type == "audio") {
        put_u32(sample_entry_payload, 0);
        put_u32(sample_entry_payload, 0);  // reserved
        put_u16(sample_entry_payload, (uint16_t)params.get_number("channels", 2));
        put_u16(sample_entry_payload, (uint16_t)params.get_number("bits_per_sample", 16));
        put_u16(sample_entry_payload, 0);  // pre defined
        put_u16(sample_entry_payload, 0);  // reserved
        put_u1616(sample_entry_payload, (uint16_t)params.get_number("sampling_rate", 0));
        if (fourcc == "AACL") {
            sample_entry_box = make_box("mp4a", sample_entry_payload);
        } else if (fourcc == "EC-3") {
            sample_entry_box = make_box("ec-3", sample_entry_payload);
        } else {
            throw DownloadError("ISM: unknown audio fourcc '" + fourcc + "'");
        }
    } else if (stream_type == "video") {
        put_u16(sample_entry_payload, 0);  // pre defined
        put_u16(sample_entry_payload, 0);  // reserved
        for (int i = 0; i < 3; ++i) put_u32(sample_entry_payload, 0);  // pre defined
        put_u16(sample_entry_payload, (uint16_t)width);
        put_u16(sample_entry_payload, (uint16_t)height);
        put_u1616(sample_entry_payload, 0x48);  // horiz resolution 72 dpi
        put_u1616(sample_entry_payload, 0x48);  // vert resolution 72 dpi
        put_u32(sample_entry_payload, 0);       // reserved
        put_u16(sample_entry_payload, 1);       // frame count
        for (int i = 0; i < 32; ++i) sample_entry_payload.push_back(0);  // compressor name
        put_u16(sample_entry_payload, 0x18);                            // depth
        put_s16(sample_entry_payload, -1);                              // pre defined
        if (fourcc == "H264" || fourcc == "AVC1") {
            std::vector<uint8_t> cpd = unhexlify_local(params.get_string("codec_private_data"));
            std::vector<uint8_t> marker = {0, 0, 0, 1};
            auto parts = split_bytes(cpd, marker);
            if (parts.size() < 3) throw DownloadError("ISM: bad codec_private_data");
            const auto& sps = parts[1];
            const auto& pps = parts[2];
            std::vector<uint8_t> avcc_payload;
            avcc_payload.push_back(1);  // configuration version
            avcc_payload.insert(avcc_payload.end(), sps.begin() + 1, sps.begin() + 4);
            uint8_t nal_len = (uint8_t)params.get_number("nal_unit_length_field", 4);
            avcc_payload.push_back((uint8_t)(0xfc | (nal_len - 1)));
            avcc_payload.push_back(1);  // number of sps
            put_u16(avcc_payload, (uint16_t)sps.size());
            avcc_payload.insert(avcc_payload.end(), sps.begin(), sps.end());
            avcc_payload.push_back(1);  // number of pps
            put_u16(avcc_payload, (uint16_t)pps.size());
            avcc_payload.insert(avcc_payload.end(), pps.begin(), pps.end());
            auto avcc_box = make_box("avcC", avcc_payload);
            sample_entry_payload.insert(sample_entry_payload.end(), avcc_box.begin(),
                                        avcc_box.end());
            sample_entry_box = make_box("avc1", sample_entry_payload);
        } else {
            throw DownloadError("ISM: unknown video fourcc '" + fourcc + "'");
        }
    } else if (stream_type == "text") {
        if (fourcc == "TTML") {
            const char* ns = "http://www.w3.org/ns/ttml";
            sample_entry_payload.insert(sample_entry_payload.end(), ns, ns + std::strlen(ns) + 1);
            sample_entry_payload.push_back(0);  // schema location
            sample_entry_payload.push_back(0);  // auxilary mime types
            sample_entry_box = make_box("stpp", sample_entry_payload);
        } else {
            throw DownloadError("ISM: unknown text fourcc '" + fourcc + "'");
        }
    }
    stsd_payload.insert(stsd_payload.end(), sample_entry_box.begin(), sample_entry_box.end());

    std::vector<uint8_t> stbl_payload = make_full_box("stsd", 0, 0, stsd_payload);
    std::vector<uint8_t> empty_entries;
    put_u32(empty_entries, 0);
    auto stts_box = make_full_box("stts", 0, 0, empty_entries);
    stbl_payload.insert(stbl_payload.end(), stts_box.begin(), stts_box.end());
    auto stsc_box = make_full_box("stsc", 0, 0, empty_entries);
    stbl_payload.insert(stbl_payload.end(), stsc_box.begin(), stsc_box.end());
    auto stco_box = make_full_box("stco", 0, 0, empty_entries);
    stbl_payload.insert(stbl_payload.end(), stco_box.begin(), stco_box.end());
    auto stbl_box = make_box("stbl", stbl_payload);
    minf_payload.insert(minf_payload.end(), stbl_box.begin(), stbl_box.end());
    auto minf_box = make_box("minf", minf_payload);
    mdia_payload.insert(mdia_payload.end(), minf_box.begin(), minf_box.end());
    auto mdia_box = make_box("mdia", mdia_payload);
    trak_payload.insert(trak_payload.end(), mdia_box.begin(), mdia_box.end());
    auto trak_box = make_box("trak", trak_payload);
    moov_payload.insert(moov_payload.end(), trak_box.begin(), trak_box.end());

    // mvex: mehd + trex
    std::vector<uint8_t> mehd_payload;
    put_u64(mehd_payload, duration);
    std::vector<uint8_t> mvex_payload = make_full_box("mehd", 1, 0, mehd_payload);
    std::vector<uint8_t> trex_payload;
    put_u32(trex_payload, track_id);
    put_u32(trex_payload, 1);  // default sample description index
    put_u32(trex_payload, 0);  // default sample duration
    put_u32(trex_payload, 0);  // default sample size
    put_u32(trex_payload, 0);  // default sample flags
    auto trex_box = make_full_box("trex", 0, 0, trex_payload);
    mvex_payload.insert(mvex_payload.end(), trex_box.begin(), trex_box.end());
    auto mvex_box = make_box("mvex", mvex_payload);
    moov_payload.insert(moov_payload.end(), mvex_box.begin(), mvex_box.end());

    stream.write(make_box("moov", moov_payload));
}

IsmFD::IsmFD(YdlHooks hooks, Value params, UrlOpener urlopen)
    : FragmentFD(std::move(hooks), std::move(params), std::move(urlopen)) {}

bool IsmFD::real_download(const std::string& filename, const Value& info_dict) {
    // Python mutates info_dict['_download_params']['track_id']; work on
    // a local copy.
    Value info = info_dict.deep_copy();
    const Value* fragments_v = info.find("fragments");
    if (!fragments_v || !fragments_v->is_array()) {
        throw DownloadError("IsmFD: no fragments in info dict");
    }
    std::vector<Value> segments;
    bool test = param_bool("test", false);
    for (size_t i = 0; i < fragments_v->as_array().size(); ++i) {
        if (test && i > 0) break;
        segments.push_back(fragments_v->as_array()[i]);
    }

    FragCtx ctx;
    ctx.filename = filename;
    ctx.total_frags = (long long)segments.size();

    prepare_and_start_frag_download(ctx, info);

    ctx.extra_state.set("ism_track_written", Value(false));
    bool skip_unavailable = param_bool("skip_unavailable_fragments", true);

    long long frag_index = 0;
    for (const auto& segment : segments) {
        ++frag_index;
        if (frag_index <= ctx.fragment_index) continue;

        bool fatal = !skip_unavailable;
        RetryManager retry_manager(
            (int)param_number("fragment_retries", 10),
            [this, frag_index, fatal](const std::string& err, int attempt, int retries) {
                report_retry(err, attempt, retries, frag_index, fatal);
            });
        bool succeeded = false;
        while (retry_manager.next()) {
            try {
                bool ok = download_fragment(ctx, segment.get_string("url"), info);
                if (!ok) return false;
                auto frag_content = read_fragment(ctx);
                if (!frag_content) return false;

                const Value* track_written = ctx.extra_state.find("ism_track_written");
                if (!track_written || !track_written->truthy()) {
                    std::vector<uint8_t> tfhd_data =
                        extract_box_data(*frag_content, {"moof", "traf", "tfhd"});
                    if (tfhd_data.size() < 8) throw DownloadError("ISM: tfhd box too short");
                    uint32_t track_id = be32(tfhd_data.data() + 4);
                    Value* dl_params = info.find("_download_params");
                    if (!dl_params || !dl_params->is_object()) {
                        throw DownloadError("ISM: no _download_params in info dict");
                    }
                    dl_params->set("track_id", Value((double)track_id));
                    if (!ctx.dest_stream) throw DownloadError("ISM: no destination stream");
                    write_piff_header(*ctx.dest_stream, *dl_params);
                    ctx.extra_state.set("ism_track_written", Value(true));
                }
                append_fragment(ctx, *frag_content);
            } catch (const HTTPError& err) {
                retry_manager.set_error(err.what());
                continue;
            }
            succeeded = true;
            break;  // success: leave the retry loop
        }
        if (!succeeded) {
            if (!skip_unavailable) return false;
            report_skip_fragment(frag_index);
        }
    }

    return finish_frag_download(ctx, info);
}

}  // namespace ytdlp
