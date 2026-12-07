// Port of yt_dlp/downloader/__init__.py (get_suitable_downloader).
#include "downloader_registry.hpp"

#include <algorithm>
#include <cctype>

#include "downloader_dash.hpp"
#include "downloader_external.hpp"
#include "downloader_f4m.hpp"
#include "downloader_hls.hpp"
#include "downloader_ism.hpp"
#include "downloader_http.hpp"
#include "utils_url.hpp"

namespace ytdlp {

// Forward declaration (used by the m3u8_native recursion below).
std::string get_suitable_downloader_name_impl(const Value& info, const Value& params,
                                              const std::string& protocol, bool to_stdout,
                                              const std::string& default_name,
                                              ProcessRunner runner);

namespace {

std::vector<std::string> split_plus(const std::string& s) {
    std::vector<std::string> out;
    size_t start = 0;
    while (true) {
        size_t pos = s.find('+', start);
        if (pos == std::string::npos) {
            out.push_back(s.substr(start));
            break;
        }
        out.push_back(s.substr(start, pos - start));
        start = pos + 1;
    }
    return out;
}

std::string lower_copy(const std::string& s) {
    std::string out = s;
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    return out;
}

// The 'external_downloader' param: str, null, or a map
// {short_protocol_name: name, 'default': name}.
std::optional<std::string> resolve_external_downloader(const Value& params,
                                                       const std::string& protocol) {
    const Value* ext = params.find("external_downloader");
    if (!ext || ext->is_null()) return std::nullopt;
    if (ext->is_string()) return ext->as_string();
    if (!ext->is_object()) return std::nullopt;
    const Value* by_proto = ext->find(shorten_protocol_name(protocol, true));
    if (by_proto && by_proto->is_string()) return by_proto->as_string();
    if (by_proto) return std::nullopt;  // present but null: Python .get returns None
    const Value* def = ext->find("default");
    if (def && def->is_string()) return def->as_string();
    return std::nullopt;
}

// can_download for an external downloader name with an injected
// runner (mirrors ExternalFD.can_download(info, path), with
// CurlFD.available / FFmpegFD.can_download special cases).
bool external_can_download(const std::string& name, const Value& info,
                           const std::string& exe, const ProcessRunner& runner) {
    if (name == "curl") {
        CurlFD fd(YdlHooks(), Value::object({}), nullptr, runner);
        return !fd.available_with_runner(runner).empty() && fd.supports(info);
    }
    if (name == "ffmpeg") {
        FFmpegFD fd(YdlHooks(), Value::object({}), nullptr, runner);
        return fd.can_download(info);
    }
    std::unique_ptr<ExternalFD> fd;
    if (name == "axel") fd = std::make_unique<AxelFD>(YdlHooks(), Value::object({}), nullptr, runner);
    else if (name == "wget") fd = std::make_unique<WgetFD>(YdlHooks(), Value::object({}), nullptr, runner);
    else if (name == "aria2c") fd = std::make_unique<Aria2cFD>(YdlHooks(), Value::object({}), nullptr, runner);
    else if (name == "httpie") fd = std::make_unique<HttpieFD>(YdlHooks(), Value::object({}), nullptr, runner);
    else return false;
    return ExternalFD::available_for(exe, fd->available_opt(), runner) && fd->supports(info);
}

std::string get_suitable_one(Value& info, const std::string& protocol, const Value& params,
                             const std::string& default_name, const ProcessRunner& runner) {
    bool to_stdout = info.get_bool("to_stdout", false);
    const Value* ss = info.find("section_start");
    const Value* se = info.find("section_end");
    if (((ss && ss->truthy()) || (se && se->truthy()))) {
        FFmpegFD probe(YdlHooks(), Value::object({}), nullptr, runner);
        if (probe.can_download(info)) return "ffmpeg";
    }

    info.set("protocol", Value(protocol));
    auto external_downloader = resolve_external_downloader(params, protocol);

    if (!external_downloader) {
        if (to_stdout && FFmpegFD::can_merge_formats(info, params, runner)) return "ffmpeg";
    } else if (lower_copy(*external_downloader) != "native") {
        const Value* imp = info.find("impersonate");
        if ((!imp || imp->is_null())) {
            auto ed = get_external_downloader_name(*external_downloader);
            if (ed && external_can_download(*ed, info, *external_downloader, runner)) return *ed;
        }
    }

    if (protocol == "http_dash_segments") {
        if (info.get_bool("is_live", false) &&
            lower_copy(external_downloader.value_or("")) != "native") {
            return "ffmpeg";
        }
    }

    if (protocol == "m3u8" || protocol == "m3u8_native") {
        if (info.get_bool("is_live", false)) return "ffmpeg";
        if (lower_copy(external_downloader.value_or("")) == "native") return "hls";
        if (protocol == "m3u8_native") {
            // Recurse with protocol='m3u8_frag_urls' and default=None:
            // non-empty only when the external/section/to_stdout
            // branches fire (unknown protocols fall through to the
            // None default).  Python passes default=None positionally.
            std::string r = get_suitable_downloader_name_impl(info, params, "m3u8_frag_urls",
                                                              to_stdout, "", runner);
            if (!r.empty()) return "hls";
        }
        const Value* hpn = params.find("hls_prefer_native");
        if (hpn && hpn->is_bool() && hpn->as_bool()) return "hls";
        if (hpn && hpn->is_bool() && !hpn->as_bool()) return "ffmpeg";
    }

    auto it = protocol_map().find(protocol);
    return it != protocol_map().end() ? it->second : default_name;
}

}  // namespace

const std::map<std::string, std::string>& protocol_map() {
    static const std::map<std::string, std::string> kMap = {
        {"rtmp", "rtmp"},
        {"rtmpe", "rtmp"},
        {"rtmp_ffmpeg", "ffmpeg"},
        {"m3u8_native", "hls"},
        {"m3u8", "ffmpeg"},
        {"f4m", "f4m"},
        {"http_dash_segments", "dash"},
        {"http_dash_segments_generator", "dash"},
        {"ism", "ism"},
        {"mhtml", "mhtml"},
        {"niconico_live", "niconico_live"},
        {"fc2_live", "fc2_live"},
        {"websocket_frag", "websocket_frag"},
        {"youtube_live_chat", "youtube_live_chat"},
        {"youtube_live_chat_replay", "youtube_live_chat"},
        {"bunnycdn", "bunnycdn"},
        {"soopvod", "soopvod"},
    };
    return kMap;
}

std::string shorten_protocol_name(const std::string& proto, bool simplify) {
    static const std::map<std::string, std::string> kShort = {
        {"m3u8_native", "m3u8"},
        {"m3u8", "m3u8F"},
        {"rtmp_ffmpeg", "rtmpF"},
        {"http_dash_segments", "dash"},
        {"http_dash_segments_generator", "dashG"},
        {"websocket_frag", "WSfrag"},
    };
    std::map<std::string, std::string> names = kShort;
    if (simplify) {
        names["https"] = "http";
        names["ftps"] = "ftp";
        names["m3u8"] = "m3u8";
        names["m3u8_native"] = "m3u8";
        names["http_dash_segments_generator"] = "dash";
        names["rtmp_ffmpeg"] = "rtmp";
        names["m3u8_frag_urls"] = "m3u8";
        names["dash_frag_urls"] = "dash";
    }
    auto it = names.find(proto);
    return it != names.end() ? it->second : proto;
}

std::string get_suitable_downloader_name_impl(const Value& info, const Value& params,
                                              const std::string& protocol, bool to_stdout,
                                              const std::string& default_name,
                                              ProcessRunner runner) {
    Value info_copy = info.deep_copy();
    info_copy.set("protocol", Value(determine_protocol(info_copy)));
    info_copy.set("to_stdout", Value(to_stdout));
    std::string protos = protocol.empty() ? info_copy.get_string("protocol") : protocol;
    std::vector<std::string> protocols = split_plus(protos);
    std::vector<std::string> downloaders;
    for (const auto& proto : protocols) {
        downloaders.push_back(get_suitable_one(info_copy, proto, params, default_name, runner));
    }
    bool all_ffmpeg = !downloaders.empty() &&
                      std::all_of(downloaders.begin(), downloaders.end(),
                                  [](const std::string& d) { return d == "ffmpeg"; });
    if (all_ffmpeg && FFmpegFD::can_merge_formats(info_copy, params, runner)) return "ffmpeg";
    bool all_dash = !downloaders.empty() &&
                    std::all_of(downloaders.begin(), downloaders.end(),
                                [](const std::string& d) { return d == "dash"; });
    if (all_dash && !(to_stdout && protocols.size() > 1) && protocols.size() == 1 &&
        protocols[0] == "http_dash_segments_generator") {
        return "dash";
    }
    if (downloaders.size() == 1) return downloaders[0];
    return "";
}

std::string get_suitable_downloader_name(const Value& info, const Value& params,
                                         const std::string& protocol, bool to_stdout,
                                         ProcessRunner runner, const std::string& default_name) {
    return get_suitable_downloader_name_impl(info, params, protocol, to_stdout, default_name,
                                             std::move(runner));
}

std::unique_ptr<FileDownloader> make_downloader(const std::string& name, YdlHooks hooks,
                                                const Value& params, UrlOpener urlopen,
                                                ProcessRunner runner,
                                                std::shared_ptr<YoutubeDLCookieJar> jar) {
    if (name == "http") {
        return std::make_unique<HttpFD>(std::move(hooks), params, std::move(urlopen));
    }
    if (name == "curl") return std::make_unique<CurlFD>(hooks, params, std::move(urlopen), runner, jar);
    if (name == "axel") return std::make_unique<AxelFD>(hooks, params, std::move(urlopen), runner, jar);
    if (name == "wget") return std::make_unique<WgetFD>(hooks, params, std::move(urlopen), runner, jar);
    if (name == "aria2c") return std::make_unique<Aria2cFD>(hooks, params, std::move(urlopen), runner, jar);
    if (name == "httpie") return std::make_unique<HttpieFD>(hooks, params, std::move(urlopen), runner, jar);
    if (name == "ffmpeg") return std::make_unique<FFmpegFD>(hooks, params, std::move(urlopen), runner, jar);
    if (name == "hls") return std::make_unique<HlsFD>(hooks, params, std::move(urlopen), runner, jar);
    if (name == "dash") return std::make_unique<DashSegmentsFD>(hooks, params, std::move(urlopen), runner, jar);
    if (name == "f4m") return std::make_unique<F4mFD>(hooks, params, std::move(urlopen));
    if (name == "ism") return std::make_unique<IsmFD>(hooks, params, std::move(urlopen));
    // rtmp / mhtml / niconico_live / fc2_live / websocket_frag /
    // youtube_live_chat / bunnycdn / soopvod: not ported.
    return nullptr;
}

}  // namespace ytdlp
