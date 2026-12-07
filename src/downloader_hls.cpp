// Port of yt_dlp/downloader/hls.py (HlsFD).
#include "downloader_hls.hpp"

#include <algorithm>
#include <cctype>
#include <regex>
#include <stdexcept>

#include "downloader_external.hpp"
#include "downloader_registry.hpp"
#include "utils_str.hpp"
#include "utils_url.hpp"
#include "webvtt.hpp"

namespace ytdlp {
namespace {

std::string trim_local(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace((unsigned char)s[a])) ++a;
    size_t b = s.size();
    while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
    return s.substr(a, b - a);
}

bool starts_with_local(const std::string& s, const std::string& p) {
    return s.rfind(p, 0) == 0;
}

bool ends_with_local(const std::string& s, const std::string& p) {
    return s.size() >= p.size() && s.compare(s.size() - p.size(), p.size(), p) == 0;
}

std::vector<std::string> split_lines_local(const std::string& s) {
    std::vector<std::string> out;
    size_t start = 0;
    while (start <= s.size()) {
        size_t pos = s.find('\n', start);
        if (pos == std::string::npos) {
            out.push_back(s.substr(start));
            break;
        }
        out.push_back(s.substr(start, pos - start));
        start = pos + 1;
    }
    return out;
}

std::vector<std::string> split_char_local2(const std::string& s, char c) {
    std::vector<std::string> out;
    size_t start = 0;
    while (true) {
        size_t pos = s.find(c, start);
        if (pos == std::string::npos) {
            out.push_back(s.substr(start));
            break;
        }
        out.push_back(s.substr(start, pos - start));
        start = pos + 1;
    }
    return out;
}

// binascii.unhexlify (Python raises binascii.Error on bad input).
std::vector<uint8_t> unhexlify_local(const std::string& hex) {
    if (hex.size() % 2 != 0) throw std::invalid_argument("unhexlify: odd-length string");
    std::vector<uint8_t> out;
    auto nibble = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        throw std::invalid_argument("unhexlify: non-hex character");
    };
    for (size_t i = 0; i < hex.size(); i += 2) {
        out.push_back((uint8_t)(nibble(hex[i]) * 16 + nibble(hex[i + 1])));
    }
    return out;
}

std::string bytes_to_string_local(const std::vector<uint8_t>& b) {
    return std::string(b.begin(), b.end());
}

std::string remove_start_local(const std::string& s, const std::string& prefix) {
    return starts_with_local(s, prefix) ? s.substr(prefix.size()) : s;
}

// urllib.parse.parse_qs on a bare query string.
std::map<std::string, std::vector<std::string>> parse_query_string_local(const std::string& qs) {
    std::map<std::string, std::vector<std::string>> out;
    for (const auto& field : split_char_local2(qs, '&')) {
        if (field.empty()) continue;
        size_t eq = field.find('=');
        std::string name = url_unquote_plus(eq == std::string::npos ? field : field.substr(0, eq));
        std::string value = eq == std::string::npos ? "" : url_unquote_plus(field.substr(eq + 1));
        out[name].push_back(value);
    }
    return out;
}

std::string urljoin_or(const std::string& base, const std::string& path) {
    auto u = urljoin(base, path);
    return u ? *u : path;
}

bool is_ad_fragment_start(const std::string& s) {
    return (starts_with_local(s, "#ANVATO-SEGMENT-INFO") && s.find("type=ad") != std::string::npos) ||
           (starts_with_local(s, "#UPLYNK-SEGMENT") && ends_with_local(s, ",ad"));
}

bool is_ad_fragment_end(const std::string& s) {
    return (starts_with_local(s, "#ANVATO-SEGMENT-INFO") && s.find("type=master") != std::string::npos) ||
           (starts_with_local(s, "#UPLYNK-SEGMENT") && ends_with_local(s, ",segment"));
}

// re.search(r'(?m)#EXT-X-MEDIA-SEQUENCE:(?!0$)', s): a media-sequence
// line whose value is not exactly "0".
bool has_live_media_sequence(const std::string& s) {
    for (const auto& raw : split_lines_local(s)) {
        std::string line = trim_local(raw);
        if (starts_with_local(line, "#EXT-X-MEDIA-SEQUENCE:")) {
            if (trim_local(line.substr(22)) != "0") return true;
        }
    }
    return false;
}

Value fragments_to_value(const std::vector<Fragment>& fragments) {
    Value::Array arr;
    for (const auto& f : fragments) {
        Value::Object obj;
        obj.emplace_back("frag_index", Value((double)f.frag_index));
        obj.emplace_back("url", Value(f.url));
        obj.emplace_back("decrypt_info", f.decrypt_info);
        if (f.byte_range) {
            Value::Object br;
            br.emplace_back("start", Value((double)f.byte_range->first));
            br.emplace_back("end", Value((double)f.byte_range->second));
            obj.emplace_back("byte_range", Value(br));
        } else {
            obj.emplace_back("byte_range", Value(Value::Object{}));
        }
        obj.emplace_back("media_sequence", Value((double)f.media_sequence));
        arr.push_back(Value(obj));
    }
    return Value(arr);
}

}  // namespace

HlsFD::HlsFD(YdlHooks hooks, Value params, UrlOpener urlopen, ProcessRunner runner,
             std::shared_ptr<YoutubeDLCookieJar> cookiejar)
    : FragmentFD(std::move(hooks), std::move(params), std::move(urlopen)),
      runner_(runner ? std::move(runner) : default_process_runner()),
      cookiejar_(std::move(cookiejar)) {}

bool HlsFD::has_drm(const std::string& manifest) {
    static const std::regex kDrm(
        R"(#EXT-X-(?:SESSION-)?KEY:.*?URI="skd://)"
        R"(|#EXT-X-(?:SESSION-)?KEY:.*?KEYFORMAT="com\.apple\.streamingkeydelivery")"
        R"(|#EXT-X-(?:SESSION-)?KEY:.*?KEYFORMAT="com\.microsoft\.playready")"
        R"(|#EXT-X-FAXS-CM:)");
    return std::regex_search(manifest, kDrm);
}

bool HlsFD::can_download(const std::string& manifest, const Value& info_dict,
                         bool allow_unplayable_formats) {
    if (info_dict.get_bool("is_live", false)) return false;
    if (!allow_unplayable_formats) {
        // #EXT-X-KEY:METHOD=(?!NONE|AES-128): std::regex has no
        // lookahead, so extract the method token and compare prefixes.
        static const std::regex kKeyMethod(R"(#EXT-X-KEY:METHOD=([A-Za-z0-9_-]+))");
        auto begin = std::sregex_iterator(manifest.begin(), manifest.end(), kKeyMethod);
        for (auto it = begin; it != std::sregex_iterator(); ++it) {
            std::string method = (*it)[1].str();
            if (method.rfind("NONE", 0) != 0 && method.rfind("AES-128", 0) != 0) return false;
        }
        if (has_drm(manifest)) return false;
    }
    return true;
}

std::pair<long long, long long> HlsFD::count_fragments(const std::string& manifest) {
    long long media_frags = 0, ad_frags = 0;
    bool ad_frag_next = false;
    for (const auto& raw : split_lines_local(manifest)) {
        std::string line = trim_local(raw);
        if (line.empty()) continue;
        if (line[0] == '#') {
            if (is_ad_fragment_start(line)) ad_frag_next = true;
            else if (is_ad_fragment_end(line)) ad_frag_next = false;
            continue;
        }
        if (ad_frag_next) ++ad_frags;
        else ++media_frags;
    }
    return {media_frags, ad_frags};
}

bool HlsFD::build_fragments(const std::string& manifest, const std::string& man_url,
                            const Value& info_dict, long long resume_index,
                            std::vector<Fragment>& out) {
    std::map<std::string, std::vector<std::string>> extra_segment_query, extra_key_query;
    std::string eps = info_dict.get_string("extra_param_to_segment_url");
    if (!eps.empty()) extra_segment_query = parse_query_string_local(eps);
    std::string epk = info_dict.get_string("extra_param_to_key_url");
    if (!epk.empty()) extra_key_query = parse_query_string_local(epk);

    std::optional<long long> format_index;
    if (const Value* fi = info_dict.find("format_index")) {
        if (fi->is_number()) format_index = (long long)fi->as_number();
    }

    Value decrypt_info = Value::object({{"METHOD", Value("NONE")}});
    std::optional<std::vector<uint8_t>> external_aes_key, external_aes_iv;
    if (const Value* hls_aes = info_dict.find("hls_aes")) {
        if (const Value* k = hls_aes->find("key")) {
            if (k->is_string() && !k->as_string().empty()) {
                external_aes_key = unhexlify_local(remove_start_local(k->as_string(), "0x"));
                if (external_aes_key->size() != 16 && external_aes_key->size() != 24 &&
                    external_aes_key->size() != 32) {
                    throw DownloadError("Invalid length for HLS AES-128 key");
                }
            }
        }
        if (const Value* iv = hls_aes->find("iv")) {
            if (iv->is_string() && !iv->as_string().empty()) {
                std::string hex = remove_start_local(iv->as_string(), "0x");
                if (hex.size() < 32) hex = std::string(32 - hex.size(), '0') + hex;
                external_aes_iv = unhexlify_local(hex);
            }
        }
    }

    long long media_sequence = 0;
    std::optional<std::pair<long long, long long>> byte_range;
    long long byte_range_offset = 0;
    long long discontinuity_count = 0;
    long long frag_index = 0;
    bool ad_frag_next = false;

    for (const auto& raw : split_lines_local(manifest)) {
        std::string line = trim_local(raw);
        if (line.empty()) continue;
        if (line[0] != '#') {
            if (format_index && discontinuity_count != *format_index) continue;
            if (ad_frag_next) continue;
            ++frag_index;
            if (frag_index <= resume_index) continue;
            std::string frag_url = urljoin_or(man_url, line);
            if (!extra_segment_query.empty()) frag_url = update_url_query(frag_url, extra_segment_query);
            Fragment f;
            f.frag_index = frag_index;
            f.url = frag_url;
            f.decrypt_info = decrypt_info;
            f.byte_range = byte_range;
            f.media_sequence = media_sequence;
            out.push_back(f);
            ++media_sequence;
            if (byte_range) {
                byte_range_offset = byte_range->second;
                byte_range = std::nullopt;
            }
        } else if (starts_with_local(line, "#EXT-X-MAP")) {
            if (format_index && discontinuity_count != *format_index) continue;
            if (frag_index > 0) {
                report_error("Initialization fragment found after media fragments, unable to download");
                return false;
            }
            ++frag_index;
            auto map_info = parse_m3u8_attributes(line.substr(11));
            std::string frag_url;
            auto uri_it = map_info.find("URI");
            if (uri_it != map_info.end()) frag_url = urljoin_or(man_url, uri_it->second);
            if (!extra_segment_query.empty()) frag_url = update_url_query(frag_url, extra_segment_query);
            std::optional<std::pair<long long, long long>> map_byte_range;
            auto br_it = map_info.find("BYTERANGE");
            if (br_it != map_info.end()) {
                auto parts = split_char_local2(br_it->second, '@');
                long long start = parts.size() == 2 ? std::stoll(parts[1]) : 0;
                map_byte_range = {start, start + std::stoll(parts[0])};
            }
            Fragment f;
            f.frag_index = frag_index;
            f.url = frag_url;
            f.decrypt_info = decrypt_info;
            f.byte_range = map_byte_range;
            f.media_sequence = media_sequence;
            out.push_back(f);
            ++media_sequence;
        } else if (starts_with_local(line, "#EXT-X-KEY")) {
            std::string decrypt_url = decrypt_info.get_string("URI");
            auto attrs = parse_m3u8_attributes(line.substr(11));
            Value::Object obj;
            for (const auto& kv : attrs) obj.emplace_back(kv.first, Value(kv.second));
            decrypt_info = Value(obj);
            if (decrypt_info.get_string("METHOD") == "AES-128") {
                if (external_aes_iv) {
                    decrypt_info.set("IV", Value(bytes_to_string_local(*external_aes_iv)));
                } else if (decrypt_info.contains("IV")) {
                    std::string iv_hex = decrypt_info.get_string("IV");
                    if (iv_hex.size() >= 2) iv_hex = iv_hex.substr(2);
                    else iv_hex = "";
                    if (iv_hex.size() < 32) iv_hex = std::string(32 - iv_hex.size(), '0') + iv_hex;
                    decrypt_info.set("IV", Value(bytes_to_string_local(unhexlify_local(iv_hex))));
                }
                if (external_aes_key) {
                    decrypt_info.set("KEY", Value(bytes_to_string_local(*external_aes_key)));
                } else {
                    std::string uri = urljoin_or(man_url, decrypt_info.get_string("URI"));
                    if (!extra_key_query.empty() || !extra_segment_query.empty()) {
                        uri = update_url_query(
                            uri, !extra_key_query.empty() ? extra_key_query : extra_segment_query);
                    }
                    decrypt_info.set("URI", Value(uri));
                    if (decrypt_url != uri) decrypt_info.set("KEY", Value());
                }
            }
        } else if (starts_with_local(line, "#EXT-X-MEDIA-SEQUENCE")) {
            media_sequence = std::stoll(line.substr(22));
        } else if (starts_with_local(line, "#EXT-X-BYTERANGE")) {
            auto parts = split_char_local2(line.substr(17), '@');
            long long start = parts.size() == 2 ? std::stoll(parts[1]) : byte_range_offset;
            byte_range = {start, start + std::stoll(parts[0])};
        } else if (is_ad_fragment_start(line)) {
            ad_frag_next = true;
        } else if (is_ad_fragment_end(line)) {
            ad_frag_next = false;
        } else if (starts_with_local(line, "#EXT-X-DISCONTINUITY")) {
            ++discontinuity_count;
        }
    }
    return true;
}

bool downloader_supports_manifest(const std::string&, const std::string&) {
    return false;  // FileDownloader.supports_manifest default (None).
}

bool HlsFD::real_download(const std::string& filename, const Value& info_dict) {
    std::string man_url = info_dict.get_string("url");
    std::string s;
    const Value* mpd = info_dict.find("hls_media_playlist_data");
    if (mpd && mpd->is_string() && !mpd->as_string().empty()) {
        to_screen("[hlsnative] Using m3u8 manifest from extracted info");
        s = mpd->as_string();
    } else {
        to_screen("[hlsnative] Downloading m3u8 manifest");
        auto urlh = urlopen_request(prepare_url(info_dict, man_url));
        man_url = urlh->url();
        std::vector<uint8_t> bytes = urlh->read();
        s.assign(bytes.begin(), bytes.end());
    }

    bool allow_unplayable = param_bool("allow_unplayable_formats", false);
    bool can_dl = can_download(s, info_dict, allow_unplayable);
    std::optional<std::string> message;
    if (can_dl) {
        FFmpegFD ff_probe(hooks_, params_, urlopen_, runner_, cookiejar_);
        bool has_ffmpeg = ff_probe.available();
        if (info_dict.get_string("extractor_key") == "Generic" && has_live_media_sequence(s)) {
            message = "Live HLS streams are not supported by the native downloader. If this is a "
                      "livestream, please " +
                      std::string(has_ffmpeg ? "" : "install ffmpeg and ") +
                      "add \"--downloader ffmpeg --hls-use-mpegts\" to your command";
        }
    }
    if (!can_dl) {
        if (has_drm(s) && !allow_unplayable) {
            const Value* has_drm_v = info_dict.find("has_drm");
            if (has_drm_v && has_drm_v->truthy() && param_bool("test", false)) {
                to_screen("[hlsnative] This format is DRM protected");
            } else {
                report_error("This format is DRM protected; Try selecting another format with "
                             "--format or add --check-formats to automatically fallback to the "
                             "next best format");
            }
            return false;
        }
        std::string msg = message.value_or("Unsupported features have been detected");
        FFmpegFD fd(hooks_, params_, urlopen_, runner_, cookiejar_);
        report_warning(msg + "; extraction will be delegated to " + fd.get_basename());
        return fd.real_download(filename, info_dict);
    }
    if (message) report_warning(*message);

    bool is_webvtt = info_dict.get_string("ext") == "vtt";
    std::string real_name;
    if (!is_webvtt) {
        // Python: get_suitable_downloader(..., None, protocol='m3u8_frag_urls')
        // -- default=None, so unknown protocols yield None ("").
        real_name = get_suitable_downloader_name(info_dict, params_, "m3u8_frag_urls",
                                                 filename == "-", runner_, "");
        if (!real_name.empty() && !downloader_supports_manifest(real_name, s)) real_name.clear();
    }
    if (!real_name.empty()) {
        to_screen("[hlsnative] Fragment downloads will be delegated to " + real_name);
    }

    auto [media_frags, ad_frags] = count_fragments(s);
    FragCtx ctx;
    ctx.filename = filename;
    ctx.total_frags = media_frags;
    ctx.ad_frags = ad_frags;

    if (!real_name.empty()) {
        prepare_external_frag_download(ctx);
    } else {
        prepare_and_start_frag_download(ctx, info_dict);
    }

    std::vector<Fragment> fragments;
    if (!build_fragments(s, man_url, info_dict, ctx.fragment_index, fragments)) return false;

    // We only download the first fragment during the test
    if (param_bool("test", false) && !fragments.empty()) fragments.resize(1);

    if (!real_name.empty()) {
        Value info_copy = info_dict.deep_copy();
        info_copy.set("fragments", fragments_to_value(fragments));
        auto fd = make_downloader(real_name, hooks_, params_, urlopen_, runner_, cookiejar_);
        if (!fd) return false;
        return fd->real_download(filename, info_copy);
    }

    if (is_webvtt) {
        // pack_fragment / fin_fragments (hls.py): re-time cues across
        // fragments, drop duplicates via a sliding window in
        // ctx.extra_state ('webvtt_*' keys).
        auto pack_fragment = [this, &ctx](const std::vector<uint8_t>& frag_content,
                                          long long frag_index) -> std::vector<uint8_t> {
            std::string output;
            long long adjust = 0;
            bool overflow = false;
            std::optional<int64_t> mpegts_last;
            Value& extra = ctx.extra_state;
            for (auto block : parse_fragment_bytes(frag_content)) {
                if (block.kind == BlockKind::Cue) {
                    if (mpegts_last) extra.set("webvtt_mpegts_last", Value((long long)*mpegts_last));
                    else extra.set("webvtt_mpegts_last", Value());
                    if (overflow) {
                        long long adj = (long long)extra.get_number("webvtt_mpegts_adjust", 0);
                        extra.set("webvtt_mpegts_adjust", Value(adj + 1));
                        overflow = false;
                    }
                    block.start += adjust;
                    block.end += adjust;

                    Value::Array window;
                    if (const Value* w = extra.find("webvtt_dedup_window")) {
                        if (w->is_array()) window = w->as_array();
                    }
                    std::vector<Block> ready;
                    bool is_new = true;
                    size_t i = 0;
                    while (i < window.size()) {
                        Block wblock = Block::from_json(window[i].as_string());
                        ++i;
                        if (wblock.hinges(block)) {
                            wblock.end = block.end;
                            window[i - 1] = Value(wblock.as_json());
                            is_new = false;
                            continue;
                        }
                        if (wblock == block) {
                            is_new = false;
                            continue;
                        }
                        if (wblock.end > block.start) continue;
                        ready.push_back(wblock);
                        --i;
                        window.erase(window.begin() + (long)i);
                    }
                    if (is_new) window.push_back(Value(block.as_json()));
                    extra.set("webvtt_dedup_window", Value(window));
                    for (const auto& b : ready) b.write_into(output);
                    continue;
                }
                if (block.kind == BlockKind::Magic) {
                    int64_t mpegts = block.mpegts.value_or(0);
                    long long adj0 = (long long)extra.get_number("webvtt_mpegts_adjust", 0);
                    mpegts += adj0 << 33;
                    long long last = (long long)extra.get_number("webvtt_mpegts_last", 0);
                    if (mpegts < last) {
                        overflow = true;
                        mpegts += (1LL << 33);
                    }
                    mpegts_last = mpegts;
                    if (frag_index == 1) {
                        extra.set("webvtt_mpegts", Value((long long)mpegts));
                        extra.set("webvtt_local", Value((long long)block.local.value_or(0)));
                    } else {
                        adjust = (mpegts - (long long)extra.get_number("webvtt_mpegts", 0)) -
                                 (block.local.value_or(0) -
                                  (long long)extra.get_number("webvtt_local", 0));
                        continue;
                    }
                } else if (block.kind == BlockKind::Style || block.kind == BlockKind::Region) {
                    // Python HeaderBlock (non-Magic): warn and discard
                    // when found in the middle of the stream.
                    if (frag_index != 1) {
                        report_warning("Discarding a header block found in the middle of the "
                                       "stream; if the subtitles display incorrectly, please "
                                       "report this");
                        continue;
                    }
                }
                block.write_into(output);
            }
            return std::vector<uint8_t>(output.begin(), output.end());
        };
        auto fin_fragments = [&ctx]() -> std::vector<uint8_t> {
            const Value* w = ctx.extra_state.find("webvtt_dedup_window");
            if (!w || !w->is_array() || w->as_array().empty()) return {};
            std::string output;
            for (const auto& cue : w->as_array()) {
                Block::from_json(cue.as_string()).write_into(output);
            }
            return std::vector<uint8_t>(output.begin(), output.end());
        };

        if (fragments.size() == 1) {
            return download_and_append_fragments(ctx, fragments, info_dict);
        }
        FragDownloadOptions opts;
        opts.pack_func = pack_fragment;
        opts.finish_func = fin_fragments;
        return download_and_append_fragments(ctx, fragments, info_dict, opts);
    }

    return download_and_append_fragments(ctx, fragments, info_dict);
}

}  // namespace ytdlp
