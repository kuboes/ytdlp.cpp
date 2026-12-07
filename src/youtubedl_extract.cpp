// YoutubeDL core, part 2: port of yt_dlp/YoutubeDL.py's extraction
// pipeline -- extract_info / process_ie_result / format selection /
// process_video_result / process_info / download -- plus the archive,
// subtitle/format-table rendering and infojson/description writers.
//
// Notes vs Python (deliberate):
//  - Extractors are injected InfoExtractor objects; site extractors
//    are NOT ported yet, so add_default_info_extractors() is a no-op
//    and tests register fakes.
//  - Downloads go through an injectable factory (default: the real
//    make_downloader factory, with a UrlOpener adapted from the
//    injected urlopener).  The networking handlers are stubs, so a
//    real download needs a wired urlopener.
//  - _check_formats is eager (Python's is a generator): with
//    check_formats it tests every candidate instead of stopping at
//    the first picked one.
//  - LazyList/PagedList playlist entries are plain arrays here; the
//    lazy_playlist path keeps entries unresolved the same way, but
//    entries are materialised up front.
//  - Styles/colours are dropped: _format_screen/_format_out return
//    the text unchanged (part 1 has no colour support either).
//  - params hold no callables: match_filter may be a filter string
//    (evaluated with match_filter_func) or an injected MatchFilterFn;
//    download_ranges likewise (default: [{}]); postprocessors from
//    params need an injected PostProcessorFactory.
//  - sanitize_info writes compact JSON (Python's write_json_file
//    uses json.dump with no indent too), atomically via temp+rename.
//  - The interactive NO_DEFAULT prompt in _match_entry and the
//    interactive format selection read through the injected input_fn
//    (default: stdin).
//  - _wait_for_video sleeps through the injected sleep_fn (default:
//    real 1s sleeps); KeyboardInterrupt cannot be caught in C++.
//  - __post_extractor / __postprocessors cannot be carried in a
//    Value, so post_extract ignores __post_extractor and process_info
//    keeps extra postprocessors in a local list instead of the dict.
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <random>
#include <regex>
#include <sstream>
#include <thread>
#include <utility>

#include "cookies.hpp"
#include "downloader_registry.hpp"
#include "format_sorter.hpp"
#include "pp_ffmpeg.hpp"
#include "pp_movefiles.hpp"
#include "update.hpp"
#include "utils_date.hpp"
#include "utils_legacy.hpp"
#include "utils_parse.hpp"
#include "utils_url.hpp"
#include "youtubedl.hpp"

namespace fs = std::filesystem;

namespace ytdlp {
namespace {

// ---------- small Value helpers ----------

bool is_num(const Value& v) { return v.is_number(); }
bool is_str(const Value& v) { return v.is_string(); }

std::optional<std::string> get_str(const Value& obj, const std::string& key) {
    const Value* v = obj.find(key);
    if (v && v->is_string()) return v->as_string();
    return std::nullopt;
}
std::optional<double> get_num(const Value& obj, const std::string& key) {
    const Value* v = obj.find(key);
    if (v && v->is_number()) return v->as_number();
    return std::nullopt;
}
std::optional<long long> get_int(const Value& obj, const std::string& key) {
    auto n = get_num(obj, key);
    if (!n) return std::nullopt;
    return static_cast<long long>(*n);
}
bool get_bool_v(const Value& obj, const std::string& key, bool def = false) {
    const Value* v = obj.find(key);
    if (v && v->is_bool()) return v->as_bool();
    if (v && v->is_number()) return v->as_number() != 0;
    return def;
}

// params["key"] as a string array (params may also hold a single string).
std::vector<std::string> param_str_list(const Value& params, const std::string& key) {
    const Value* v = params.find(key);
    std::vector<std::string> out;
    if (!v) return out;
    if (v->is_string()) {
        out.push_back(v->as_string());
        return out;
    }
    if (v->is_array()) {
        for (const auto& e : v->as_array()) {
            if (e.is_string()) out.push_back(e.as_string());
        }
    }
    return out;
}

bool has_compat(const Value& params, const std::string& name) {
    for (const auto& s : param_str_list(params, "compat_opts")) {
        if (s == name) return true;
    }
    return false;
}

// ChainMap(primary, secondary): primary wins, secondary fills gaps.
Value chainmap_merge(const Value& primary, const Value& secondary) {
    Value out = secondary.is_object() ? secondary.shallow_copy() : Value::object({});
    if (primary.is_object()) {
        for (const auto& [k, v] : primary.as_object()) out.set(k, v);
    }
    return out;
}

// dict.update + setdefault helpers over Value objects.
void update_from(Value& dst, const Value& src) {
    if (!src.is_object()) return;
    for (const auto& [k, v] : src.as_object()) dst.set(k, v);
}
void setdefault_from(Value& dst, const Value& src) {
    if (!src.is_object()) return;
    for (const auto& [k, v] : src.as_object()) {
        if (!dst.contains(k)) dst.set(k, v);
    }
}

std::string lower_str(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string trim_str(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::vector<std::string> split_str(const std::string& s, char delim) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == delim) {
            out.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    out.push_back(cur);
    return out;
}

// filesize_from_tbr (utils/_utils.py).
std::optional<long long> filesize_from_tbr(std::optional<double> tbr,
                                           std::optional<double> duration) {
    if (!tbr || !duration) return std::nullopt;
    return static_cast<long long>(*duration * *tbr * (1000.0 / 8.0));
}

// make_archive_id (utils/_utils.py): '<ie_key.lower()> <video_id>'.
std::string make_archive_id_str(const std::string& ie_key, const std::string& video_id) {
    return lower_str(ie_key) + " " + video_id;
}

// 'YYYYMMDD' -> 'YYYY-MM-DD' (date_from_str(d).isoformat()).
std::string iso_date(const std::string& yyyymmdd) {
    if (yyyymmdd.size() == 8) {
        return yyyymmdd.substr(0, 4) + "-" + yyyymmdd.substr(4, 2) + "-" + yyyymmdd.substr(6, 2);
    }
    return yyyymmdd;
}

std::string regex_escape(const std::string& s) {
    static const std::string special = "\\^$.|?*+()[]{}";
    std::string out;
    for (char c : s) {
        if (special.find(c) != std::string::npos) out.push_back('\\');
        out.push_back(c);
    }
    return out;
}

// re.sub(r'[\s,/+\[\]()]', '_', s)
std::string sanitize_format_id(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (std::isspace(static_cast<unsigned char>(c)) || c == ',' || c == '/' || c == '+' ||
            c == '[' || c == ']' || c == '(' || c == ')') {
            out.push_back('_');
        } else {
            out.push_back(c);
        }
    }
    return out;
}

double now_seconds() {
    return std::chrono::duration<double>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

std::string read_file_text(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

bool write_file_text(const std::string& path, const std::string& content) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out << content;
    return static_cast<bool>(out);
}

// write_json_file (utils/_utils.py): atomic via temp file + rename.
bool write_json_file(const Value& obj, const std::string& fn) {
    std::string tmp = fn + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out << obj.dump();
    }
    std::error_code ec;
    fs::rename(tmp, fn, ec);
    if (ec) {
        std::error_code ec2;
        fs::remove(fn, ec2);
        fs::rename(tmp, fn, ec);
        if (ec) return false;
    }
    return true;
}

std::string temp_file_path(const std::string& dir, const std::string& suffix) {
    static std::random_device rd;
    static std::mt19937_64 rng(rd());
    for (int i = 0; i < 100; ++i) {
        std::ostringstream name;
        name << dir;
        if (!dir.empty() && dir.back() != '/') name << '/';
        name << "tmp" << std::hex << (rng() & 0xffffffffffffULL) << suffix;
        std::string p = name.str();
        if (!fs::exists(p)) return p;
    }
    return "";
}

// ISO3166 short2full for the GeoRestrictedError message. Only the
// handful of codes yt-dlp's ISO3166Utils knows about that fit here
// would be guesswork; fall back to the code itself when unknown.
std::string short2full_country(const std::string& code) {
    static const std::map<std::string, std::string> kKnown = {
        {"US", "United States"}, {"GB", "United Kingdom"}, {"DE", "Germany"},
        {"FR", "France"}, {"JP", "Japan"}, {"CA", "Canada"}, {"AU", "Australia"},
        {"KR", "South Korea"}, {"IN", "India"}, {"BR", "Brazil"}, {"RU", "Russia"},
        {"CN", "China"}, {"NL", "Netherlands"}, {"SE", "Sweden"}, {"NO", "Norway"},
        {"DK", "Denmark"}, {"FI", "Finland"}, {"IT", "Italy"}, {"ES", "Spain"},
        {"PL", "Poland"}, {"MX", "Mexico"}, {"TR", "Turkey"}, {"UA", "Ukraine"},
        {"CH", "Switzerland"}, {"AT", "Austria"}, {"BE", "Belgium"}, {"CZ", "Czech Republic"},
        {"IL", "Israel"}, {"NZ", "New Zealand"}, {"ZA", "South Africa"},
    };
    auto it = kKnown.find(code);
    return it == kKnown.end() ? code : it->second;
}

}  // namespace

// ---------- registry / plumbing ----------

void YoutubeDL::add_info_extractor(std::shared_ptr<InfoExtractor> ie) {
    if (!ie) return;
    ies_map_[ie->ie_key()] = ie;
    ies_list_.push_back(std::move(ie));
}

std::shared_ptr<InfoExtractor> YoutubeDL::get_info_extractor(const std::string& ie_key) const {
    auto it = ies_map_.find(ie_key);
    return it == ies_map_.end() ? nullptr : it->second;
}

void YoutubeDL::add_post_processor(std::shared_ptr<PostProcessor> pp, const std::string& when) {
    if (pp) pps_[when].push_back(std::move(pp));
}

const std::vector<std::shared_ptr<PostProcessor>>& YoutubeDL::post_processors(
    const std::string& when) const {
    static const std::vector<std::shared_ptr<PostProcessor>> kEmpty;
    auto it = pps_.find(when);
    return it == pps_.end() ? kEmpty : it->second;
}

PpYdl* YoutubeDL::pp_ydl() {
    if (!pp_ydl_) {
        auto pp = std::make_unique<PpYdl>();
        pp->to_screen = [this](const std::string& s) { to_screen(s); };
        pp->report_warning = [this](const std::string& s) { report_warning(s); };
        pp->write_debug = [this](const std::string& s) { write_debug(s); };
        pp->deprecation_warning = [this](const std::string& s) { deprecation_warning(s); };
        pp->params = params;
        pp->prepare_outtmpl = [this](const std::string& tmpl, const Value& info, bool exec) {
            auto [rewritten, dict] = prepare_outtmpl(tmpl, info, OuttmplOptions{false, exec});
            std::map<std::string, std::string> out;
            if (dict.is_object()) {
                for (const auto& [k, v] : dict.as_object()) {
                    if (v.is_string()) out[k] = v.as_string();
                }
            }
            return std::make_pair(rewritten, out);
        };
        pp->escape_outtmpl = [](const std::string& s) { return escape_outtmpl(s); };
        pp->evaluate_outtmpl = [this](const std::string& tmpl, const Value& info) {
            return evaluate_outtmpl(tmpl, info);
        };
        pp->urlopen = [this](const std::string& url,
                           const std::map<std::string, std::string>& headers) {
            HTTPHeaderDict hdrs;
            for (const auto& [k, v] : headers) hdrs.set(k, v);
            auto res = urlopen(url, "GET", hdrs);
            if (!res) throw DownloadError("urlopen failed for " + url);
            return std::vector<uint8_t>(res->body.begin(), res->body.end());
        };
        pp->delete_downloaded_files = [this](const std::vector<std::string>& files) {
            for (const auto& f : files) {
                std::error_code ec;
                fs::remove(f, ec);
            }
        };
        pp->prepare_filename = [this](const Value& info, const std::string& dir_type) {
            return prepare_filename(info, dir_type);
        };
        pp->ensure_dir_exists = [this](const std::string& p) { return ensure_dir_exists(p); };
        pp->sanitize_info = [](const Value& info, bool clean) {
            return sanitize_info(info, clean);
        };
        pp->playlist_infodict = [](const Value& info) { return playlist_infodict(info); };
        pp_ydl_ = std::move(pp);
    }
    pp_ydl_->params = params;
    return pp_ydl_.get();
}

bool YoutubeDL::has_compat_opt(const std::string& name) const {
    return has_compat(params, name);
}

void YoutubeDL::init_from_params() {
    format_selection_audio_exts_ = media_common_audio();
    format_selection_video_exts_ = media_common_video();
    format_selection_video_exts_.push_back("3gp");
    format_selection_storyboard_exts_ = {"mhtml"};
    load_archive();
    // postprocessors from params (needs an injected factory: params
    // hold no callables, so a plain YoutubeDL has no way to build them).
    const Value* pps = params.find("postprocessors");
    if (!pp_from_params_built_ && pps && pps->is_array() && pp_factory_) {
        pp_from_params_built_ = true;
        for (const auto& pp_def_raw : pps->as_array()) {
            if (!pp_def_raw.is_object()) continue;
            Value pp_def = pp_def_raw.shallow_copy();
            std::string when = get_str(pp_def, "when").value_or("post_process");
            pp_def.erase("when");
            std::string key = get_str(pp_def, "key").value_or("");
            pp_def.erase("key");
            try {
                auto pp = pp_factory_(key, pp_ydl(), pp_def);
                if (pp) add_post_processor(pp, when);
            } catch (const std::exception& e) {
                report_error(std::string("postprocessor: ") + e.what());
                throw;
            }
        }
    }
}

void YoutubeDL::load_archive() {
    if (archive_loaded_) return;
    archive_loaded_ = true;
    const Value* fn = params.find("download_archive");
    if (!fn || !fn->is_string()) return;
    std::ifstream in(fn->as_string());
    if (!in) return;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        archive_.insert(line);
    }
}

YoutubeDLCookieJar& YoutubeDL::cookiejar() {
    if (!cookiejar_) {
        cookiejar_ = std::make_shared<YoutubeDLCookieJar>();
        const Value* cookiefile = params.find("cookiefile");
        if (cookiefile && cookiefile->is_string() && !cookiefile->as_string().empty()) {
            try {
                cookiejar_->load(cookiefile->as_string());
            } catch (const std::exception& e) {
                report_error(std::string("cookie file: ") + e.what());
                throw CookieLoadError(e.what());
            }
        }
        if (params.find("cookiesfrombrowser")) {
            report_warning("cookiesfrombrowser is not supported in this port; "
                           "use --cookies (cookiefile) instead");
        }
    }
    return *cookiejar_;
}

std::optional<UrlOpenResult> YoutubeDL::urlopen(const std::string& url,
                                                const std::string& method,
                                                const HTTPHeaderDict& headers) {
    if (!urlopener_fn_) {
        throw DownloadError("urlopen: no HTTP opener wired (networking handlers are stubs)");
    }
    return urlopener_fn_(url, method, headers);
}

void YoutubeDL::load_cookies(const std::string& data, bool autoscope_flag,
                             const std::string& autoscope_url) {
    if (data.empty()) return;
    for (const auto& [key, morsel] : parse_lenient_simple_cookie(data)) {
        if (autoscope_flag && (!morsel.attrs.empty() || !morsel.flag_attrs.empty())) {
            throw std::invalid_argument("Invalid syntax in Cookie Header");
        }
        std::string domain = morsel.attr("domain").value_or("");
        std::optional<std::string> expiry_s = morsel.attr("expires");
        std::optional<int64_t> expiry;
        if (expiry_s && !expiry_s->empty()) {
            if (auto n = int_or_none(Value(*expiry_s))) expiry = *n;
        }
        Cookie c;
        c.name = key;
        c.value = morsel.value;
        c.domain = domain;
        c.domain_specified = !domain.empty();
        c.domain_initial_dot = !domain.empty() && domain.front() == '.';
        c.path = morsel.attr("path").value_or("");
        c.path_specified = morsel.attrs.count("path") != 0;
        c.secure = morsel.flag_attrs.count("secure") != 0 ||
                   morsel.attr("secure").has_value();
        c.expires = expiry;
        c.discard = false;
        c.httponly = morsel.flag_attrs.count("httponly") != 0;
        if (!domain.empty()) {
            cookiejar().set_cookie(c);
        } else if (autoscope_flag) {
            deprecation_warning(
                "Passing cookies as a header is a potential security risk; "
                "they will be scoped to the domain of the downloaded urls. "
                "Please consider loading cookies from a file or browser instead.");
            header_cookies_.push_back(c);
        } else if (!autoscope_url.empty()) {
            report_warning(
                "The extractor result contains an unscoped cookie as an HTTP header. "
                "If you are using yt-dlp with an input URL, please report this issue",
                true);
            apply_header_cookies(autoscope_url);
            // apply_header_cookies scopes the pending header cookies;
            // this one was not pending yet, so scope it directly.
            Cookie scoped = c;
            auto parsed = url_parse(autoscope_url);
            std::string host = parsed.netloc;
            auto at = host.find('@');
            if (at != std::string::npos) host = host.substr(at + 1);
            auto colon = host.find(':');
            if (colon != std::string::npos) host = host.substr(0, colon);
            if (!host.empty()) {
                scoped.domain = "." + host;
                cookiejar().set_cookie(scoped);
            }
        } else {
            report_error("Unscoped cookies are not allowed; please specify some sort of scoping",
                         false);
        }
    }
}

void YoutubeDL::apply_header_cookies(const std::string& url) {
    auto parsed = url_parse(url);
    std::string host = parsed.netloc;
    auto at = host.find('@');
    if (at != std::string::npos) host = host.substr(at + 1);
    auto colon = host.find(':');
    if (colon != std::string::npos) host = host.substr(0, colon);
    if (host.empty()) return;
    for (auto c : header_cookies_) {
        c.domain = "." + host;
        cookiejar().set_cookie(c);
    }
}

bool YoutubeDL::ensure_dir_exists(const std::string& path) {
    // make_dir(path): makedirs(dirname(path), exist_ok=True).
    if (!make_dir(path)) {
        report_error("Unable to create directory for " + path);
        return false;
    }
    return true;
}

std::map<std::string, std::optional<std::string>> YoutubeDL::proxies() {
    std::map<std::string, std::optional<std::string>> out;
    const Value* p = params.find("proxy");
    if (p && p->is_string()) {
        std::string v = p->as_string();
        if (v.empty()) v = "__noproxy__";
        out["all"] = v;
        return out;
    }
    // urllib.request.getproxies() reads the environment.
    const char* http = std::getenv("http_proxy");
    if (!http) http = std::getenv("HTTP_PROXY");
    const char* https = std::getenv("https_proxy");
    if (!https) https = std::getenv("HTTPS_PROXY");
    if (http) out["http"] = http;
    if (https) {
        out["https"] = https;
    } else if (http) {
        out["https"] = http;
    }
    return out;
}

void YoutubeDL::print_debug_header() {
    if (!param_bool("verbose", false)) return;
    VersionInfo vi = default_version_info();
    write_debug("[debug] yt-dlp version " + vi.version + " [" + vi.release_git_head.substr(0, 9) +
                "] (API)");
    write_debug("[debug] params: " + params.dump());
    if (has_compat_opt("")) {
        // unreachable; compat_opts printed below
    }
    auto compat = param_str_list(params, "compat_opts");
    if (!compat.empty()) {
        std::string joined;
        for (size_t i = 0; i < compat.size(); ++i) {
            if (i) joined += ", ";
            joined += compat[i];
        }
        write_debug("Compatibility options: " + joined);
    }
    std::string proxy_str;
    for (const auto& [k, v] : proxies()) {
        if (!proxy_str.empty()) proxy_str += ", ";
        proxy_str += k + "=" + (v ? *v : std::string("None"));
    }
    write_debug("Proxy map: {" + proxy_str + "}");
}

// ---------- extra info ----------

void YoutubeDL::add_extra_info(Value& info_dict, const Value& extra_info) {
    setdefault_from(info_dict, extra_info);
}

void YoutubeDL::add_default_extra_info(Value& ie_result, const InfoExtractor* ie,
                                       const std::optional<std::string>& url) {
    if (url) {
        add_extra_info(ie_result, Value::object({
                                           {"webpage_url", Value(*url)},
                                           {"original_url", Value(*url)},
                                       }));
    }
    auto webpage_url = get_str(ie_result, "webpage_url");
    if (webpage_url) {
        add_extra_info(ie_result, Value::object({
                                           {"webpage_url_basename", Value(url_basename(*webpage_url))},
                                           {"webpage_url_domain", Value(get_domain(*webpage_url).value_or(""))},
                                       }));
    }
    if (ie) {
        add_extra_info(ie_result, Value::object({
                                           {"extractor", Value(ie->ie_name())},
                                           {"extractor_key", Value(ie->ie_key())},
                                       }));
    }
}

void YoutubeDL::wait_for_video(const Value& ie_result) {
    const Value* formats_v = ie_result.find("formats");
    const Value* url_v = ie_result.find("url");
    if (!param_bool("wait_for_video", false) ||
        get_str(ie_result, "_type").value_or("video") != "video" ||
        (formats_v && formats_v->truthy()) || (url_v && url_v->truthy())) {
        return;
    }
    auto fmt_dur = [](double dur) {
        auto t = timetuple_from_msec(static_cast<long long>(dur * 1000));
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%02lld:%02lld:%02lld", t.hours, t.minutes, t.seconds);
        return std::string(buf);
    };
    const Value* wf = params.find("wait_for_video");
    double min_wait = 0, max_wait = 0;
    if (wf && wf->is_array() && wf->as_array().size() >= 2) {
        if (wf->as_array()[0].is_number()) min_wait = wf->as_array()[0].as_number();
        if (wf->as_array()[1].is_number()) max_wait = wf->as_array()[1].as_number();
    } else if (wf && wf->is_number()) {
        min_wait = max_wait = wf->as_number();
    }
    std::optional<double> diff;
    const Value* rel = ie_result.find("release_timestamp");
    if (rel && rel->is_number()) diff = rel->as_number() - now_seconds();
    if (!diff && get_str(ie_result, "live_status") == "is_upcoming") {
        static std::random_device rd;
        static std::mt19937 rng(rd());
        double picked = (max_wait > 0 && min_wait > 0)
                            ? std::uniform_real_distribution<double>(min_wait, max_wait)(rng)
                            : (max_wait > 0 ? max_wait : min_wait);
        diff = std::round(picked);
        report_warning("Release time of video is not known");
    } else if (ie_result.is_object() && (diff.value_or(0) <= 0)) {
        report_warning("Video should already be available according to extracted info");
    }
    double d = diff.value_or(0);
    d = std::min(std::max(d, min_wait), max_wait > 0 ? max_wait : std::numeric_limits<double>::infinity());
    to_screen("[wait] Waiting for " + fmt_dur(d) + " - Press Ctrl+C to try now");
    double wait_till = now_seconds() + d;
    auto sleep_for = sleep_fn_ ? sleep_fn_ : [](double s) {
        std::this_thread::sleep_for(std::chrono::duration<double>(s));
    };
    std::string last_msg;
    auto progress = [&](const std::string& msg) {
        std::string full = msg + "\n";
        if (!param_bool("noprogress", false)) {
            std::string pad;
            if (last_msg.size() > msg.size()) pad = std::string(last_msg.size() - msg.size(), ' ');
            full = msg + pad + "\r";
        } else if (!last_msg.empty()) {
            return;
        }
        to_screen(full, true);
        last_msg = msg;
    };
    while (true) {
        double remaining = wait_till - now_seconds();
        if (remaining <= 0) {
            progress("");
            throw ReExtractInfo("[wait] Wait period ended", true);
        }
        progress("[wait] Remaining time until next attempt: " + fmt_dur(remaining));
        sleep_for(1);
    }
}

}  // namespace ytdlp

namespace ytdlp {
namespace {

// ---------- PlaylistEntries (utils/_utils.py) ----------

// Parses 'playlist_items' specs: '1,3,5-9,10:20:2' etc. Yields either a
// single 1-based index or a slice {start, stop, step} (1-based, like
// Python's parse_playlist_items).
struct PlaylistItemSpec {
    bool is_slice = false;
    long long single = 0;
    std::optional<long long> start, stop, step;
};

std::vector<PlaylistItemSpec> parse_playlist_items(const std::string& spec) {
    static const std::regex kRe(
        R"(^([+-]?\d+)?([:-]([+-]?\d+|inf(?:inite)?)?(?::([+-]?\d+))?)?$)");
    std::vector<PlaylistItemSpec> out;
    for (const auto& segment : split_str(spec, ',')) {
        if (segment.empty()) {
            throw std::invalid_argument("There is two or more consecutive commas");
        }
        std::smatch m;
        if (!std::regex_match(segment, m, kRe)) {
            throw std::invalid_argument("'" + segment + "' is not a valid specification");
        }
        PlaylistItemSpec item;
        std::string start_s = m[1].str(), range_s = m[2].str(), end_s = m[3].str(),
                    step_s = m[4].str();
        auto to_ll = [](const std::string& s) -> std::optional<long long> {
            if (s.empty()) return std::nullopt;
            if (s.rfind("inf", 0) == 0) return std::nullopt;  // open end
            try {
                return std::stoll(s);
            } catch (...) {
                return std::nullopt;
            }
        };
        if (!range_s.empty()) {
            item.is_slice = true;
            item.start = to_ll(start_s);
            // 'inf' end means open-ended; to_ll returns nullopt for it,
            // which is the same as an omitted end here.
            item.stop = to_ll(end_s);
            item.step = to_ll(step_s);
            if (item.step && *item.step == 0) {
                throw std::invalid_argument("Step in '" + segment + "' cannot be zero");
            }
        } else {
            item.single = std::stoll(start_s);
        }
        out.push_back(item);
    }
    return out;
}

}  // namespace

// PlaylistEntries, specialised to Value arrays (entries are
// materialised; lazy/paged lists are plain arrays in this port).
class PlaylistEntries {
public:
    struct IndexError : std::out_of_range {
        IndexError() : std::out_of_range("playlist entry out of range") {}
    };

    PlaylistEntries(YoutubeDL& ydl, const Value& info_dict) : ydl_(ydl) {
        const Value* entries = info_dict.find("entries");
        if (!entries) {
            throw EntryNotInPlaylist("There are no entries");
        }
        if (entries->is_array()) {
            is_exhausted_ = true;
            entries_ = entries->as_array();
        } else {
            throw EntryNotInPlaylist("There are no entries");
        }
        const Value* requested = info_dict.find("requested_entries");
        is_incomplete_ = requested != nullptr;
        if (is_incomplete_) {
            long long max_idx = 0;
            if (requested->is_array()) {
                for (const auto& e : requested->as_array()) {
                    if (e.is_number()) max_idx = std::max(max_idx, static_cast<long long>(e.as_number()));
                }
            }
            entries_.assign(static_cast<size_t>(std::max<long long>(max_idx, 0)), Value());
            missing_.assign(entries_.size(), true);
            if (requested->is_array()) {
                for (size_t i = 0; i < requested->as_array().size() &&
                                  i < info_dict.find("entries")->as_array().size();
                     ++i) {
                    long long idx = static_cast<long long>(requested->as_array()[i].as_number());
                    if (idx >= 1 && idx <= static_cast<long long>(entries_.size())) {
                        entries_[static_cast<size_t>(idx - 1)] =
                            info_dict.find("entries")->as_array()[i];
                        missing_[static_cast<size_t>(idx - 1)] = false;
                    }
                }
            }
        }
    }

    // (1-based playlist_index, entry) pairs for the requested items.
    std::vector<std::pair<long long, Value>> get_requested_items() {
        std::string playlist_items;
        const Value* pi = ydl_.params.find("playlist_items");
        long long playlist_start = 1;
        std::optional<long long> playlist_end;
        if (const Value* ps = ydl_.params.find("playliststart")) {
            if (ps->is_number()) playlist_start = static_cast<long long>(ps->as_number());
        }
        if (const Value* pe = ydl_.params.find("playlistend")) {
            if (pe->is_number()) playlist_end = static_cast<long long>(pe->as_number());
        }
        if (pi && pi->is_string() && !pi->as_string().empty()) {
            playlist_items = pi->as_string();
            if (playlist_start != 1 || playlist_end) {
                ydl_.report_warning(
                    "Ignoring playliststart and playlistend because playlistitems was given", true);
            }
        } else {
            std::string end_s;
            if (playlist_end && *playlist_end != -1) end_s = std::to_string(*playlist_end);
            playlist_items = std::to_string(playlist_start) + ":" + end_s;
        }
        std::vector<std::pair<long long, Value>> out;
        for (const auto& spec : parse_playlist_items(playlist_items)) {
            std::vector<long long> indices;
            if (!spec.is_slice) {
                long long n = spec.single;
                if (n < 0) n = static_cast<long long>(entries_.size()) + n + 1;
                indices.push_back(n);
            } else {
                long long step = spec.step.value_or(1);
                long long total = static_cast<long long>(entries_.size());
                long long start, stop;
                if (step > 0) {
                    start = spec.start ? (*spec.start >= 0 ? *spec.start - 1 : total + *spec.start)
                                       : 0;
                    stop = spec.stop ? (*spec.stop >= 0 ? *spec.stop - 1 : total + *spec.stop)
                                     : total - 1;
                    stop += 1;  // Python: stop += 1 for step > 0
                } else {
                    start = spec.start ? (*spec.start >= 0 ? *spec.start - 1 : total + *spec.start)
                                       : total - 1;
                    stop = spec.stop ? (*spec.stop >= 0 ? *spec.stop - 1 : total + *spec.stop)
                                     : 0;
                    stop -= 1;
                }
                for (long long i = start; step > 0 ? i < stop : i > stop; i += step) {
                    if (i < 0) continue;
                    indices.push_back(i + 1);
                }
            }
            for (long long idx : indices) {
                Value entry;
                try {
                    entry = get_entry(idx - 1);
                } catch (const IndexError&) {
                    is_exhausted_ = true;
                    break;
                } catch (const EntryNotInPlaylist&) {
                    is_exhausted_ = true;
                    break;
                }
                out.emplace_back(idx, entry);
                if (entry.is_null()) continue;
                try {
                    if (!ydl_.param_bool("lazy_playlist", false)) {
                        ydl_.match_entry(entry, true, true);
                    }
                } catch (const ExistingVideoReached&) {
                    return out;
                } catch (const RejectedVideoReached&) {
                    return out;
                }
            }
        }
        return out;
    }

    std::optional<long long> get_full_count() const {
        if (is_exhausted_ && !is_incomplete_) {
            return static_cast<long long>(entries_.size());
        }
        return std::nullopt;
    }

    bool is_exhausted() const { return is_exhausted_; }
    bool is_incomplete() const { return is_incomplete_; }

private:
    Value get_entry(long long i) {
        if (i < 0 || i >= static_cast<long long>(entries_.size())) {
            if (!is_incomplete_) throw IndexError();
            throw EntryNotInPlaylist("Entry " + std::to_string(i + 1) + " cannot be found");
        }
        if (is_incomplete_ && missing_[static_cast<size_t>(i)]) {
            throw EntryNotInPlaylist("Entry " + std::to_string(i + 1) + " cannot be found");
        }
        return entries_[static_cast<size_t>(i)];
    }

    YoutubeDL& ydl_;
    std::vector<Value> entries_;
    std::vector<bool> missing_;
    bool is_exhausted_ = false;
    bool is_incomplete_ = false;
};


// ---------- _handle_extraction_exceptions ----------

std::optional<Value> YoutubeDL::with_extraction_exceptions(
    const std::function<std::optional<Value>()>& fn) {
    while (true) {
        try {
            return fn();
        } catch (const CookieLoadError&) {
            throw;
        } catch (const DownloadCancelled&) {
            throw;
        } catch (const PlaylistEntries::IndexError&) {
            throw;
        } catch (const ReExtractInfo& e) {
            if (e.expected) {
                to_screen(std::string(e.what()) + "; Re-extracting data");
            } else {
                to_stderr("\r");
                report_warning(std::string(e.what()) + "; Re-extracting data");
            }
            continue;
        } catch (const GeoRestrictedError& e) {
            std::string msg = e.what();
            if (!e.countries.empty()) {
                std::string list;
                for (size_t i = 0; i < e.countries.size(); ++i) {
                    if (i) list += ", ";
                    list += short2full_country(e.countries[i]);
                }
                msg += "\nThis video is available in " + list + ".";
            }
            msg += "\nYou might want to use a VPN or a proxy server (with --proxy) to workaround.";
            report_error(msg);
        } catch (const ExtractorError& e) {
            report_error(e.what());
        } catch (const std::exception& e) {
            if (param_bool("ignoreerrors", false)) {
                report_error(e.what());
            } else {
                throw;
            }
        }
        break;
    }
    return std::nullopt;
}

// ---------- extract_info ----------

std::optional<Value> YoutubeDL::extract_info(
    const std::string& url, bool download, const std::optional<std::string>& ie_key,
    const Value& extra_info, bool process, bool force_generic_extractor) {
    std::string key = ie_key.value_or("");
    if (key.empty() && force_generic_extractor) key = "Generic";

    std::vector<std::shared_ptr<InfoExtractor>> ies;
    if (!key.empty()) {
        auto ie = get_info_extractor(key);
        if (ie) ies.push_back(ie);
    } else {
        ies = ies_list_;
    }

    // Python uses for...else here: the "No suitable extractor" error is
    // only reported when the loop did NOT break (archive hit breaks out
    // and returns None silently).
    bool archived = false;
    for (const auto& ie : ies) {
        if (!ie->suitable(url)) continue;
        if (!ie->working()) {
            report_warning("The program functionality for this site has been marked as broken, "
                           "and will probably not work.");
        }
        auto temp_id = ie->get_temp_id(url);
        if (temp_id && in_download_archive(Value::object({
                           {"id", Value(*temp_id)},
                           {"ie_key", Value(ie->ie_key())},
                       }))) {
            to_screen("[download] " + *temp_id + ": has already been recorded in the archive");
            if (param_bool("break_on_existing", false)) {
                throw ExistingVideoReached();
            }
            archived = true;
            break;
        }
        return extract_info_impl(url, ie, download, extra_info, process);
    }
    if (archived) return std::nullopt;
    bool restricted = false;
    const Value* allowed = params.find("allowed_extractors");
    if (allowed && !(allowed->is_null() ||
                     (allowed->is_array() && allowed->as_array().size() == 1 &&
                      allowed->as_array()[0].is_string() &&
                      allowed->as_array()[0].as_string() == "default"))) {
        restricted = true;
    }
    std::string msg = "No suitable extractor";
    if (!key.empty()) msg += " (" + key + ")";
    msg += " found for URL " + url;
    report_error(msg);
    (void)restricted;
    return std::nullopt;
}

std::optional<Value> YoutubeDL::extract_info_impl(
    const std::string& url, const std::shared_ptr<InfoExtractor>& ie, bool download,
    const Value& extra_info, bool process) {
    return with_extraction_exceptions([&]() -> std::optional<Value> {
        apply_header_cookies(url);
        Value ie_result;
        try {
            ie_result = ie->extract(url);
        } catch (const UserNotLive& e) {
            if (process) {
                if (param_bool("wait_for_video", false)) {
                    report_warning(e.what());
                }
                wait_for_video();
            }
            throw;
        }
        if (ie_result.is_null()) {
            report_warning("Extractor " + ie->ie_name() + " returned nothing" +
                           bug_reports_message());
            return std::nullopt;
        }
        if (ie_result.is_array()) {
            ie_result = Value::object({
                {"_type", Value("compat_list")},
                {"entries", ie_result},
            });
        }
        auto orig_url = get_str(extra_info, "original_url");
        if (orig_url) {
            if (!ie_result.contains("original_url")) ie_result.set("original_url", Value(*orig_url));
        }
        add_default_extra_info(ie_result, ie.get(), url);
        if (process) {
            wait_for_video(ie_result);
            return process_ie_result(ie_result, download, extra_info);
        }
        return ie_result;
    });
}

// ---------- process_ie_result ----------

Value YoutubeDL::playlist_infodict(const Value& ie_result, bool strict, const Value& kwargs) {
    Value info = Value::object({
        {"playlist_count", ie_result.find("playlist_count") ? *ie_result.find("playlist_count") : Value()},
        {"playlist", Value(get_str(ie_result, "title").value_or(get_str(ie_result, "id").value_or("")))},
        {"playlist_id", ie_result.find("id") ? *ie_result.find("id") : Value()},
        {"playlist_title", ie_result.find("title") ? *ie_result.find("title") : Value()},
        {"playlist_uploader", ie_result.find("uploader") ? *ie_result.find("uploader") : Value()},
        {"playlist_uploader_id", ie_result.find("uploader_id") ? *ie_result.find("uploader_id") : Value()},
        {"playlist_channel", ie_result.find("channel") ? *ie_result.find("channel") : Value()},
        {"playlist_channel_id", ie_result.find("channel_id") ? *ie_result.find("channel_id") : Value()},
        {"playlist_webpage_url", ie_result.find("webpage_url") ? *ie_result.find("webpage_url") : Value()},
    });
    update_from(info, kwargs);
    if (strict) return info;
    auto webpage_url = get_str(ie_result, "webpage_url");
    if (webpage_url) {
        info.set("webpage_url", Value(*webpage_url));
        info.set("webpage_url_basename", Value(url_basename(*webpage_url)));
        info.set("webpage_url_domain", Value(get_domain(*webpage_url).value_or("")));
    }
    info.set("playlist_index", Value(0));
    long long last_idx = 0;
    if (const Value* re = ie_result.find("requested_entries")) {
        if (re->is_array()) {
            for (const auto& e : re->as_array()) {
                if (e.is_number()) last_idx = std::max(last_idx, static_cast<long long>(e.as_number()));
            }
        }
    }
    info.set("__last_playlist_index", Value(last_idx));
    info.set("extractor", ie_result.find("extractor") ? *ie_result.find("extractor") : Value());
    info.set("extractor_key", ie_result.find("extractor_key") ? *ie_result.find("extractor_key") : Value());
    return info;
}

std::optional<Value> YoutubeDL::process_ie_result(Value ie_result, bool download,
                                                  const Value& extra_info) {
    std::string result_type = get_str(ie_result, "_type").value_or("video");

    if (result_type == "url" || result_type == "url_transparent") {
        auto url = sanitize_url(get_str(ie_result, "url").value_or(""),
                                param_bool("prefer_insecure", false) ? "http" : "https");
        ie_result.set("url", Value(url.value_or(get_str(ie_result, "url").value_or(""))));
        Value extra = extra_info;
        auto orig = get_str(ie_result, "original_url");
        if (orig && !get_str(extra_info, "original_url")) {
            extra.set("original_url", Value(*orig));
        }
        // params['extract_flat'] is True, or 'in_playlist' inside a playlist.
        std::string extract_flat_s = get_str(params, "extract_flat").value_or("");
        bool flat = param_bool("extract_flat", false) ||
                    (extract_flat_s == "in_playlist" && extra.contains("playlist"));
        if (flat) {
            Value info_copy = ie_result.shallow_copy();
            std::shared_ptr<InfoExtractor> ie;
            auto ie_key = get_str(ie_result, "ie_key");
            if (ie_key) ie = get_info_extractor(*ie_key);
            if (ie && !ie_result.find("id")) {
                auto tid = ie->get_temp_id(get_str(ie_result, "url").value_or(""));
                if (tid) info_copy.set("id", Value(*tid));
            }
            add_default_extra_info(info_copy, ie.get(), get_str(ie_result, "url"));
            add_extra_info(info_copy, extra);
            auto [processed, files] = pre_process(info_copy);
            (void)files;
            info_copy = processed;
            fill_common_fields(info_copy, false);
            forced_printings(info_copy);
            raise_pending_errors(info_copy);
            if (param_bool("force_write_download_archive", false)) {
                record_download_archive(info_copy);
            }
            return ie_result;
        }
    }

    if (result_type == "video") {
        add_extra_info(ie_result, extra_info);
        ie_result = process_video_result(ie_result, download);
        raise_pending_errors(ie_result);
        const Value* additional = ie_result.find("additional_urls");
        if (additional && additional->truthy()) {
            std::vector<std::string> urls;
            if (additional->is_string()) {
                urls.push_back(additional->as_string());
            } else if (additional->is_array()) {
                for (const auto& u : additional->as_array()) {
                    if (u.is_string()) urls.push_back(u.as_string());
                }
            }
            if (!urls.empty()) {
                to_screen("[info] " + get_str(ie_result, "id").value_or("") + ": " +
                          std::to_string(urls.size()) + " additional URL(s) requested");
                std::string joined;
                for (size_t i = 0; i < urls.size(); ++i) {
                    if (i) joined += "\", \"";
                    joined += urls[i];
                }
                write_debug("Additional URLs: \"" + joined + "\"");
                Value entries = Value::array({});
                for (const auto& u : urls) {
                    auto r = extract_info(u, download, std::nullopt, extra_info, true,
                                          param_bool("force_generic_extractor", false));
                    entries.as_array().push_back(r ? *r : Value());
                }
                ie_result.set("additional_entries", entries);
            }
        }
        return ie_result;
    } else if (result_type == "url") {
        return extract_info(get_str(ie_result, "url").value_or(""), download,
                            get_str(ie_result, "ie_key"), extra_info);
    } else if (result_type == "url_transparent") {
        auto info = extract_info(get_str(ie_result, "url").value_or(""), false,
                                 get_str(ie_result, "ie_key"), extra_info, false);
        if (!info) return std::nullopt;
        std::set<std::string> exempted = {"_type", "url", "ie_key"};
        bool has_section_end = ie_result.find("section_end") && ie_result.find("section_end")->truthy();
        bool section_start_none = !ie_result.find("section_start") ||
                                  ie_result.find("section_start")->is_null();
        if (!has_section_end && section_start_none) {
            exempted.insert("id");
            exempted.insert("extractor");
            exempted.insert("extractor_key");
        }
        Value new_result = info->shallow_copy();
        if (ie_result.is_object()) {
            for (const auto& [k, v] : ie_result.as_object()) {
                if (!v.is_null() && !exempted.count(k)) new_result.set(k, v);
            }
        }
        if (get_str(new_result, "_type") == "url") {
            new_result.set("_type", Value("url_transparent"));
        }
        return process_ie_result(new_result, download, extra_info);
    } else if (result_type == "playlist" || result_type == "multi_video") {
        auto webpage_url = get_str(ie_result, "webpage_url");
        if (webpage_url && playlist_urls_.count(*webpage_url)) {
            to_screen("[download] Skipping already downloaded playlist: " +
                      (get_str(ie_result, "title").value_or(get_str(ie_result, "id").value_or(""))));
            return std::nullopt;
        }
        ++playlist_level_;
        if (webpage_url) playlist_urls_.insert(*webpage_url);
        fill_common_fields(ie_result, false);
        sanitize_thumbnails(ie_result);
        std::optional<Value> ret;
        try {
            ret = process_playlist(ie_result, download);
        } catch (...) {
            --playlist_level_;
            if (!playlist_level_) playlist_urls_.clear();
            throw;
        }
        --playlist_level_;
        if (!playlist_level_) playlist_urls_.clear();
        return ret;
    } else if (result_type == "compat_list") {
        report_warning("Extractor " + get_str(ie_result, "extractor").value_or("") +
                       " returned a compat_list result. It needs to be updated.");
        Value entries = Value::array({});
        const Value* src_entries = ie_result.find("entries");
        if (src_entries && src_entries->is_array()) {
            for (auto r : src_entries->as_array()) {
                if (r.is_object()) {
                    auto wu = get_str(ie_result, "webpage_url");
                    add_extra_info(r, Value::object({
                                           {"extractor", ie_result.find("extractor") ? *ie_result.find("extractor") : Value()},
                                           {"webpage_url", ie_result.find("webpage_url") ? *ie_result.find("webpage_url") : Value()},
                                           {"webpage_url_basename", Value(wu ? url_basename(*wu) : std::string(""))},
                                           {"webpage_url_domain", Value(wu ? get_domain(*wu).value_or("") : std::string(""))},
                                           {"extractor_key", ie_result.find("extractor_key") ? *ie_result.find("extractor_key") : Value()},
                                       }));
                }
                auto processed = process_ie_result(r, download, extra_info);
                entries.as_array().push_back(processed ? *processed : Value());
            }
        }
        ie_result.set("entries", entries);
        return ie_result;
    }
    throw std::runtime_error("Invalid result type: " + result_type);
}

std::optional<Value> YoutubeDL::process_iterable_entry(Value entry, bool download,
                                                       const Value& extra_info) {
    return with_extraction_exceptions(
        [&]() { return process_ie_result(entry, download, extra_info); });
}

std::optional<Value> YoutubeDL::process_playlist(Value ie_result, bool download) {
    std::string type = get_str(ie_result, "_type").value_or("playlist");
    Value common_info = playlist_infodict(ie_result, true);
    std::string title = get_str(common_info, "playlist").value_or("<Untitled>");
    if (title.empty()) title = "<Untitled>";
    if (match_entry(common_info, true) != std::nullopt) {
        return std::nullopt;
    }
    to_screen("[download] Downloading " + type + ": " + title);

    PlaylistEntries all_entries(*this, ie_result);
    auto requested = all_entries.get_requested_items();
    // orderedSet (dedup, order kept) on (index, entry) pairs.
    std::vector<std::pair<long long, Value>> entries;
    {
        std::set<std::string> seen;
        for (const auto& [idx, e] : requested) {
            std::string k = std::to_string(idx) + ":" + e.dump();
            if (seen.insert(k).second) entries.emplace_back(idx, e);
        }
    }

    bool lazy = param_bool("lazy_playlist", false);
    // resolved_entries: (index, entry-or-null, is_no_default)
    struct Resolved {
        long long index;
        Value entry;
        bool no_default = false;
    };
    std::vector<Resolved> resolved_entries;
    std::optional<long long> n_entries;
    if (lazy) {
        ie_result.set("requested_entries", Value());
        ie_result.set("entries", Value());
    } else {
        for (const auto& [idx, e] : entries) resolved_entries.push_back({idx, e, false});
        n_entries = static_cast<long long>(resolved_entries.size());
        Value req = Value::array({}), ents = Value::array({});
        for (const auto& r : resolved_entries) {
            req.as_array().push_back(Value(r.index));
            ents.as_array().push_back(r.entry);
        }
        ie_result.set("requested_entries", req);
        ie_result.set("entries", ents);
    }
    if (!get_num(ie_result, "playlist_count")) {
        if (auto full = all_entries.get_full_count()) {
            ie_result.set("playlist_count", Value(*full));
        }
    }

    Value extra_kwargs = Value::object({});
    if (n_entries) extra_kwargs.set("n_entries", Value(*n_entries));
    Value extra = playlist_infodict(ie_result, false, extra_kwargs);
    Value ie_copy = chainmap_merge(ie_result, extra);

    bool infojson_written = false;
    bool write_playlist_files = param_bool("allow_playlist_files", true);
    if (write_playlist_files && param_bool("list_thumbnails", false)) {
        list_thumbnails(ie_result);
    }
    if (write_playlist_files && !param_bool("simulate", false)) {
        auto w = write_info_json("playlist", ie_result, prepare_filename(ie_copy, "pl_infojson"));
        if (w.is_null()) return std::nullopt;
        if (w.is_bool() && w.as_bool()) infojson_written = true;
        if (!write_description("playlist", ie_result,
                               prepare_filename(ie_copy, "pl_description"))) {
            return std::nullopt;
        }
        if (!write_thumbnails("playlist", ie_result, prepare_filename(ie_copy, "pl_thumbnail"))) {
            return std::nullopt;
        }
    }

    if (lazy) {
        if (param_bool("playlistreverse", false) || param_bool("playlistrandom", false)) {
            report_warning("playlistreverse and playlistrandom are not supported with lazy_playlist",
                           true);
        }
    } else if (param_bool("playlistreverse", false)) {
        std::reverse(entries.begin(), entries.end());
        std::reverse(resolved_entries.begin(), resolved_entries.end());
    } else if (param_bool("playlistrandom", false)) {
        static std::random_device rd;
        static std::mt19937 rng(rd());
        std::shuffle(entries.begin(), entries.end(), rng);
        std::shuffle(resolved_entries.begin(), resolved_entries.end(), rng);
    }

    std::string n_str = n_entries ? std::to_string(*n_entries) : "N/A";
    to_screen("[" + get_str(ie_result, "extractor").value_or("") + "] Playlist " + title +
              ": Downloading " + n_str + " items" +
              format_field(ie_result, Value("playlist_count"), " of %s"));

    bool keep_resolved = get_str(params, "extract_flat").value_or("") != "discard";
    if (get_str(params, "extract_flat").value_or("") == "discard_in_playlist") {
        keep_resolved = type != "playlist";
    }
    if (keep_resolved) {
        write_debug("The information of all playlist entries will be held in memory");
    }

    long long failures = 0;
    double max_failures = std::numeric_limits<double>::infinity();
    if (const Value* sf = params.find("skip_playlist_after_errors")) {
        if (sf->is_number()) max_failures = sf->as_number();
    }
    for (size_t i = 0; i < entries.size(); ++i) {
        long long playlist_index = entries[i].first;
        Value entry = entries[i].second;
        if (lazy) {
            resolved_entries.push_back({playlist_index, entry, false});
        }
        if (entry.is_null()) continue;
        if (auto xff = ie_result.find("__x_forwarded_for_ip")) {
            entry.set("__x_forwarded_for_ip", *xff);
        }
        if (!lazy && has_compat_opt("playlist-index")) {
            if (const Value* re = ie_result.find("requested_entries")) {
                if (re->is_array() && i < re->as_array().size() &&
                    re->as_array()[i].is_number()) {
                    playlist_index = static_cast<long long>(re->as_array()[i].as_number());
                }
            }
        }
        Value entry_extra = Value::object({
            {"playlist_index", Value(playlist_index)},
            {"playlist_autonumber", Value(static_cast<long long>(i + 1))},
            {"n_entries", n_entries ? Value(*n_entries) : Value()},
        });
        update_from(entry_extra, common_info);
        Value entry_copy = chainmap_merge(entry, entry_extra);
        if (match_entry(entry_copy, true) != std::nullopt) {
            if (i < resolved_entries.size()) resolved_entries[i].no_default = true;
            continue;
        }
        to_screen("[download] Downloading item " + std::to_string(i + 1) + " of " + n_str);
        // Python passes ChainMap({'playlist_index', 'playlist_autonumber'},
        // extra): the per-entry keys win over extra's playlist_index: 0.
        Value iter_extra = extra.shallow_copy();
        iter_extra.set("playlist_index", Value(playlist_index));
        iter_extra.set("playlist_autonumber", Value(static_cast<long long>(i + 1)));
        auto entry_result = process_iterable_entry(entry, download, iter_extra);
        if (!entry_result) ++failures;
        if (failures >= max_failures) {
            report_error("Skipping the remaining entries in playlist \"" + title +
                         "\" since " + std::to_string(failures) + " items failed extraction");
            break;
        }
        if (keep_resolved && i < resolved_entries.size()) {
            resolved_entries[i].entry = entry_result ? *entry_result : Value();
            resolved_entries[i].no_default = false;
        }
    }

    Value final_entries = Value::array({});
    Value final_requested = Value::array({});
    for (const auto& r : resolved_entries) {
        if (r.no_default) continue;
        final_entries.as_array().push_back(r.entry);
        final_requested.as_array().push_back(Value(r.index));
    }
    ie_result.set("entries", final_entries);
    ie_result.set("requested_entries", final_requested);
    bool is_full = false;
    if (auto pc = get_num(ie_result, "playlist_count")) {
        if (final_requested.is_array() &&
            static_cast<long long>(final_requested.as_array().size()) == *pc) {
            is_full = true;
            for (size_t i = 0; i < final_requested.as_array().size(); ++i) {
                if (!final_requested.as_array()[i].is_number() ||
                    static_cast<long long>(final_requested.as_array()[i].as_number()) !=
                        static_cast<long long>(i + 1)) {
                    is_full = false;
                    break;
                }
            }
        }
    }
    if (is_full) ie_result.erase("requested_entries");

    if (infojson_written) {
        auto w = write_info_json("updated playlist", ie_result,
                                 prepare_filename(ie_copy, "pl_infojson"), true);
        if (w.is_null()) return std::nullopt;
    }
    ie_result = run_all_pps("playlist", ie_result);
    to_screen("[download] Finished downloading playlist: " + title);
    return ie_result;
}

}  // namespace ytdlp

namespace ytdlp {

// ---------- _match_entry / common fields / thumbnails ----------

std::optional<std::string> YoutubeDL::match_entry(const Value& info_dict, bool incomplete,
                                                  bool silent) {
    std::string type;
    if (has_compat_opt("playlist-match-filter")) {
        type = "video";
    } else {
        type = get_str(info_dict, "_type").value_or("video");
    }
    if (!incomplete && type != "video") {
        throw std::logic_error("Only video result can be considered complete");
    }
    std::string video_title = get_str(info_dict, "title")
                                  .value_or(get_str(info_dict, "id").value_or("entry"));

    std::optional<std::string> reason;
    std::string break_opt;
    std::optional<std::string> break_err;  // "ExistingVideoReached" / "RejectedVideoReached" / "DownloadCancelled"

    if (in_download_archive(info_dict)) {
        reason = format_field(info_dict, Value("id"), "%s: ") +
                 format_field(info_dict, Value("title"), "%s ") +
                 "has already been recorded in the archive";
        break_opt = "break_on_existing";
        break_err = "ExistingVideoReached";
    } else {
        try {
            // check_filter()
            std::optional<std::string> r;
            if (type == "playlist" || type == "multi_video") {
                r = std::nullopt;
            } else if ((type == "url" || type == "url_transparent")) {
                bool single = false;
                if (auto ie_key = get_str(info_dict, "ie_key")) {
                    if (auto ie = get_info_extractor(*ie_key)) {
                        single = ie->is_single_video(get_str(info_dict, "url").value_or(""));
                    }
                }
                if (single) {
                    r = check_filter_body(info_dict, video_title, incomplete);
                } else {
                    r = std::nullopt;
                }
            } else {
                r = check_filter_body(info_dict, video_title, incomplete);
            }
            reason = r;
            break_opt = "break_on_reject";
            break_err = "RejectedVideoReached";
        } catch (const DownloadCancelled& e) {
            reason = e.what();
            break_opt = "match_filter";
            if (dynamic_cast<const RejectedVideoReached*>(&e)) {
                break_err = "RejectedVideoReached";
            } else if (dynamic_cast<const ExistingVideoReached*>(&e)) {
                break_err = "ExistingVideoReached";
            } else {
                break_err = "DownloadCancelled";
            }
        }
    }
    if (reason) {
        if (!silent) to_screen("[download] " + *reason);
        if (!break_opt.empty() && param_bool(break_opt, false) && break_err) {
            if (*break_err == "ExistingVideoReached") throw ExistingVideoReached();
            if (*break_err == "RejectedVideoReached") throw RejectedVideoReached();
            throw DownloadCancelled();
        }
    }
    return reason;
}

std::optional<std::string> YoutubeDL::check_filter_body(const Value& info_dict,
                                                        const std::string& video_title,
                                                        bool incomplete) {
    if (info_dict.contains("title")) {
        std::string title = get_str(info_dict, "title").value_or("");
        if (auto mt = get_str(params, "matchtitle")) {
            try {
                if (!std::regex_search(title, std::regex(*mt, std::regex::icase))) {
                    return "\"" + title + "\" title did not match pattern \"" + *mt + "\"";
                }
            } catch (const std::regex_error&) {
                // Invalid regex: Python would raise re.error at call time;
                // treat as no match (same message shape).
                return "\"" + title + "\" title did not match pattern \"" + *mt + "\"";
            }
        }
        if (auto rt = get_str(params, "rejecttitle")) {
            try {
                if (std::regex_search(title, std::regex(*rt, std::regex::icase))) {
                    return "\"" + title + "\" title matched reject pattern \"" + *rt + "\"";
                }
            } catch (const std::regex_error&) {
            }
        }
    }
    if (auto date = get_str(info_dict, "upload_date")) {
        const Value* dr = params.find("daterange");
        DateRange range;
        if (dr && dr->is_string()) {
            std::string s = dr->as_string();
            auto dash = s.find('-');
            if (dash != std::string::npos) {
                range = DateRange(s.substr(0, dash), s.substr(dash + 1));
            } else {
                range = DateRange(s, s);
            }
        }
        if (!range.contains(*date)) {
            return iso_date(*date) + " upload date is not in range " + range.str();
        }
    }
    if (auto views = get_num(info_dict, "view_count")) {
        if (auto min_v = get_num(params, "min_views")) {
            if (*views < *min_v) {
                return "Skipping " + video_title + ", because it has not reached minimum view count (" +
                       std::to_string(static_cast<long long>(*views)) + "/" +
                       std::to_string(static_cast<long long>(*min_v)) + ")";
            }
        }
        if (auto max_v = get_num(params, "max_views")) {
            if (*views > *max_v) {
                return "Skipping " + video_title + ", because it has exceeded the maximum view count (" +
                       std::to_string(static_cast<long long>(*views)) + "/" +
                       std::to_string(static_cast<long long>(*max_v)) + ")";
            }
        }
    }
    std::optional<int> age_limit, content_limit;
    if (auto v = get_num(info_dict, "age_limit")) content_limit = static_cast<int>(*v);
    if (auto v = get_num(params, "age_limit")) age_limit = static_cast<int>(*v);
    if (age_restricted(content_limit, age_limit)) {
        return "Skipping \"" + video_title + "\" because it is age restricted";
    }

    // match_filter: injected fn wins; else a filter string in params.
    if (match_filter_fn_) {
        return match_filter_fn_(info_dict, incomplete);
    }
    const Value* mf = params.find("match_filter");
    if (mf && mf->is_string() && !mf->as_string().empty()) {
        auto func = match_filter_func({mf->as_string()});
        if (func) {
            auto res = (*func)(info_dict, incomplete);
            if (res.outcome == MatchFilterOutcome::Reject) return res.reason;
            if (res.outcome == MatchFilterOutcome::Prompt) {
                // Python returns NO_DEFAULT -> interactive prompt.
                while (true) {
                    std::string filename = prepare_filename(info_dict);
                    to_screen("Download \"" + filename + "\"? (Y/n): ", true);
                    std::string reply = input_fn_ ? input_fn_() : [] {
                        std::string line;
                        std::getline(std::cin, line);
                        return line;
                    }();
                    reply = lower_str(trim_str(reply));
                    if (reply == "y" || reply.empty()) return std::nullopt;
                    if (reply == "n") return "Skipping " + video_title;
                }
            }
        }
    }
    return std::nullopt;
}

void YoutubeDL::fill_common_fields(Value& info_dict, bool final) {
    if (final) {
        std::string title = get_str(info_dict, "title").value_or("");
        info_dict.set("fulltitle", Value(title));
        if (title.empty()) {
            const Value* t = info_dict.find("title");
            if (t && t->is_string() && t->as_string().empty()) {
                write_debug("Extractor gave empty title. Creating a generic title");
            } else {
                report_warning("Extractor failed to obtain \"title\". Creating a generic title instead");
            }
            std::string extractor = get_str(info_dict, "extractor").value_or("");
            for (auto& c : extractor) {
                if (c == ':') c = '-';
            }
            info_dict.set("title", Value(extractor + " video #" + get_str(info_dict, "id").value_or("")));
        }
    }
    if (auto d = get_num(info_dict, "duration")) {
        info_dict.set("duration_string", Value(format_seconds(*d)));
    }
    static const std::pair<const char*, const char*> kTsDates[] = {
        {"timestamp", "upload_date"},
        {"release_timestamp", "release_date"},
        {"modified_timestamp", "modified_date"},
    };
    for (const auto& [ts_key, date_key] : kTsDates) {
        if (!info_dict.find(date_key) || info_dict.find(date_key)->is_null()) {
            if (auto ts = get_num(info_dict, ts_key)) {
                if (auto s = strftime_or_none(static_cast<long long>(*ts))) {
                    info_dict.set(date_key, Value(*s));
                }
            }
        }
    }
    if (!get_str(info_dict, "release_year")) {
        if (auto rd = get_str(info_dict, "release_date")) {
            if (rd->size() >= 4) {
                try {
                    info_dict.set("release_year", Value(std::stoll(rd->substr(0, 4))));
                } catch (...) {
                }
            }
        }
    }
    std::string live_status = get_str(info_dict, "live_status").value_or("");
    if (live_status.empty()) {
        for (const char* key : {"is_live", "was_live"}) {
            const Value* v = info_dict.find(key);
            if (v && v->is_bool() && !v->as_bool()) continue;
            if (v && v->truthy()) {
                live_status = key;
                break;
            }
        }
        bool all_false = true;
        for (const char* key : {"is_live", "was_live"}) {
            const Value* v = info_dict.find(key);
            if (!(v && v->is_bool() && !v->as_bool())) {
                all_false = false;
                break;
            }
        }
        if (all_false) live_status = "not_live";
    }
    if (!live_status.empty()) {
        info_dict.set("live_status", Value(live_status));
        for (const char* key : {"is_live", "was_live"}) {
            if (!info_dict.find(key) || info_dict.find(key)->is_null()) {
                info_dict.set(key, Value(live_status == key));
            }
        }
    }
    if (live_status == "post_live") {
        info_dict.set("was_live", Value(true));
    }
    for (const char* field : {"chapter", "season", "episode"}) {
        std::string num_key = std::string(field) + "_number";
        if (final && info_dict.find(num_key) && !get_str(info_dict, field)) {
            std::string cap = field;
            cap[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(cap[0])));
            info_dict.set(field, Value(cap + " " +
                                       std::to_string(static_cast<long long>(get_num(info_dict, num_key).value_or(0)))));
        }
    }
    static const std::pair<const char*, const char*> kDeprecatedMulti[] = {
        {"album_artist", "album_artists"},
        {"artist", "artists"},
        {"composer", "composers"},
        {"creator", "creators"},
        {"genre", "genres"},
    };
    for (const auto& [old_key, new_key] : kDeprecatedMulti) {
        const Value* nv = info_dict.find(new_key);
        const Value* ov = info_dict.find(old_key);
        if (nv && ov) {
            if (!info_dict.contains("_version")) {
                deprecation_warning(std::string("Do not return '") + old_key + "' when '" + new_key +
                                    "' is present");
            }
        } else if (ov && ov->is_string() && !ov->as_string().empty()) {
            std::vector<std::string> parts;
            std::string cur;
            for (size_t i = 0; i < ov->as_string().size(); ++i) {
                if (ov->as_string().compare(i, 2, ", ") == 0) {
                    parts.push_back(cur);
                    cur.clear();
                    ++i;
                } else {
                    cur.push_back(ov->as_string()[i]);
                }
            }
            parts.push_back(cur);
            Value arr = Value::array({});
            for (const auto& p : parts) arr.as_array().push_back(Value(p));
            info_dict.set(new_key, arr);
        } else if (nv && nv->is_array()) {
            std::string joined;
            for (size_t i = 0; i < nv->as_array().size(); ++i) {
                if (i) joined += ", ";
                std::string v = nv->as_array()[i].is_string() ? nv->as_array()[i].as_string() : "";
                std::string replaced;
                for (char c : v) {
                    if (c == ',') replaced += "\xEF\xBC\x8C";  // FULLWIDTH COMMA
                    else replaced.push_back(c);
                }
                joined += replaced;
            }
            info_dict.set(old_key, Value(joined));
        }
    }
}

void YoutubeDL::raise_pending_errors(Value& info) {
    Value* err = info.find("__pending_error");
    if (err && !err->is_null()) {
        std::string msg = err->is_string() ? err->as_string() : err->dump();
        info.erase("__pending_error");
        report_error(msg);
    }
}

void YoutubeDL::sort_thumbnails(Value& thumbnails) {
    if (!thumbnails.is_array()) return;
    auto& arr = thumbnails.as_array();
    std::sort(arr.begin(), arr.end(), [](const Value& a, const Value& b) {
        auto key = [](const Value& t) {
            long long pref = -1, w = -1, h = -1;
            std::string id;
            if (auto v = get_num(t, "preference")) pref = static_cast<long long>(*v);
            if (auto v = get_num(t, "width")) w = static_cast<long long>(*v);
            if (auto v = get_num(t, "height")) h = static_cast<long long>(*v);
            if (auto v = get_str(t, "id")) id = *v;
            std::string url = get_str(t, "url").value_or("");
            return std::make_tuple(pref, w, h, id, url);
        };
        return key(a) < key(b);
    });
}

void YoutubeDL::sanitize_thumbnails(Value& info_dict) {
    Value* thumbnails = info_dict.find("thumbnails");
    if (!thumbnails || thumbnails->is_null()) {
        if (auto thumb = get_str(info_dict, "thumbnail")) {
            info_dict.set("thumbnails", Value::array({Value::object({{"url", Value(*thumb)}})}));
            thumbnails = info_dict.find("thumbnails");
        }
    }
    if (!thumbnails || !thumbnails->is_array() || thumbnails->as_array().empty()) return;
    sort_thumbnails(*thumbnails);
    auto& arr = thumbnails->as_array();
    for (size_t i = 0; i < arr.size(); ++i) {
        Value& t = arr[i];
        if (!t.find("id") || t.find("id")->is_null()) {
            t.set("id", Value(std::to_string(i)));
        }
        if (get_num(t, "width") && get_num(t, "height")) {
            t.set("resolution", Value(std::to_string(static_cast<long long>(*get_num(t, "width"))) + "x" +
                                      std::to_string(static_cast<long long>(*get_num(t, "height")))));
        }
        if (auto u = get_str(t, "url")) {
            auto s = sanitize_url(*u);
            t.set("url", Value(s.value_or(*u)));
        }
    }
    if (param_bool("check_formats", false)) {
        // Python wraps in a reversed LazyList; here the check is eager.
        std::vector<Value> kept;
        for (auto it = arr.rbegin(); it != arr.rend(); ++it) {
            Value t = *it;
            to_screen("[info] Testing thumbnail " + get_str(t, "id").value_or(""));
            bool ok = false;
            try {
                auto res = urlopen(get_str(t, "url").value_or(""), "HEAD");
                ok = res.has_value();
            } catch (const RequestError& e) {
                to_screen("[info] Unable to connect to thumbnail " + get_str(t, "id").value_or("") +
                          " URL '" + get_str(t, "url").value_or("") + "' - " + e.what() +
                          ". Skipping...");
            } catch (const DownloadError& e) {
                to_screen("[info] Unable to connect to thumbnail " + get_str(t, "id").value_or("") +
                          " URL '" + get_str(t, "url").value_or("") + "' - " + e.what() +
                          ". Skipping...");
            }
            if (ok) kept.push_back(t);
        }
        std::reverse(kept.begin(), kept.end());
        info_dict.set("thumbnails", Value(kept));
    }
}

// ---------- headers / cookies ----------

HTTPHeaderDict YoutubeDL::calc_headers(Value& info_dict, bool load_cookies_flag) {
    HTTPHeaderDict res = std_headers();
    auto apply_value = [&res](const Value& hdrs) {
        if (!hdrs.is_object()) return;
        for (const auto& [k, v] : hdrs.as_object()) {
            if (v.is_string()) res.set(k, v.as_string());
            else if (v.is_number()) res.set(k, std::to_string(static_cast<long long>(v.as_number())));
        }
    };
    apply_value(params.find("http_headers") ? *params.find("http_headers") : Value());
    if (const Value* h = info_dict.find("http_headers")) apply_value(*h);
    clean_headers(res);
    if (load_cookies_flag) {
        if (auto c = res.get("Cookie")) load_cookies(*c, false, get_str(info_dict, "url").value_or(""));
        if (const Value* cookies = info_dict.find("cookies")) {
            if (cookies->is_string()) load_cookies(cookies->as_string(), false, "");
        }
    }
    res.pop("Cookie");
    std::string url = get_str(info_dict, "url").value_or("");
    if (!url.empty()) {
        auto cookies = cookiejar().get_cookies_for_url(url);
        if (!cookies.empty()) {
            std::vector<std::string> values;
            for (const auto& cookie : cookies) {
                std::string part = cookie.name + "=" + (cookie.value ? *cookie.value : "");
                if (!cookie.domain.empty()) part += "; Domain=" + cookie.domain;
                if (!cookie.path.empty()) part += "; Path=" + cookie.path;
                if (cookie.secure) part += "; Secure";
                if (cookie.expires) part += "; Expires=" + std::to_string(*cookie.expires);
                values.push_back(part);
            }
            std::string joined;
            for (size_t i = 0; i < values.size(); ++i) {
                if (i) joined += "; ";
                joined += values[i];
            }
            info_dict.set("cookies", Value(joined));
        }
    }
    if (!res.contains("X-Forwarded-For")) {
        if (auto xff = get_str(info_dict, "__x_forwarded_for_ip")) {
            res.set("X-Forwarded-For", *xff);
        }
    }
    return res;
}

std::string YoutubeDL::calc_cookies(const std::string& url) {
    deprecation_warning("\"YoutubeDL._calc_cookies\" is deprecated and may be removed in a future version");
    return cookiejar().get_cookie_header(url).value_or("");
}

// ---------- formats / tables ----------

Value YoutubeDL::get_formats(const Value& info_dict) {
    const Value* formats = info_dict.find("formats");
    if (!formats || formats->is_null()) {
        if (info_dict.find("url") && get_str(info_dict, "_type").value_or("video") == "video") {
            return Value::array({info_dict});
        }
        return Value::array({});
    }
    return *formats;
}

std::string YoutubeDL::format_note(const Value& fdict) {
    std::string res;
    auto add = [&res](const std::string& s) {
        if (!s.empty()) {
            if (!res.empty()) res += " ";
            res += s;
        }
    };
    auto add_comma = [&res](const std::string& s) {
        if (!s.empty()) {
            if (!res.empty()) res += ", ";
            res += s;
        }
    };
    if (get_str(fdict, "ext") == "f4f" || get_str(fdict, "ext") == "f4m") res += "(unsupported)";
    if (auto lang = get_str(fdict, "language")) add("[" + *lang + "]");
    if (auto n = get_str(fdict, "format_note")) add(*n);
    if (auto tbr = get_num(fdict, "tbr")) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%4dk", static_cast<int>(*tbr));
        add_comma(buf);
    }
    if (auto c = get_str(fdict, "container")) add_comma(*c + " container");
    auto vcodec = get_str(fdict, "vcodec");
    if (vcodec && *vcodec != "none") {
        std::string s = *vcodec;
        if (auto vbr = get_num(fdict, "vbr")) {
            s += "@";
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%4dk", static_cast<int>(*vbr));
            s += buf;
            add_comma(s);
        } else {
            add_comma(s);
        }
    } else if (get_num(fdict, "vbr") && get_num(fdict, "abr")) {
        res += "video@";
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%4dk", static_cast<int>(*get_num(fdict, "vbr")));
        res += buf;
    } else if (auto vbr = get_num(fdict, "vbr")) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%4dk", static_cast<int>(*vbr));
        res += buf;
    }
    if (auto fps = get_num(fdict, "fps")) {
        add_comma(std::to_string(static_cast<long long>(*fps)) + "fps");
    }
    if (auto acodec = get_str(fdict, "acodec")) {
        std::string s;
        if (*acodec == "none") {
            s = "video only";
        } else {
            char buf[16];
            std::snprintf(buf, sizeof(buf), "%-5s", acodec->c_str());
            s = buf;
            // Python %-5s pads; strip the padding for table rendering.
            while (!s.empty() && s.back() == ' ') s.pop_back();
        }
        add_comma(s);
    } else if (get_num(fdict, "abr")) {
        add_comma("audio");
    }
    if (auto abr = get_num(fdict, "abr")) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "@%3dk", static_cast<int>(*abr));
        res += buf;
    }
    if (auto asr = get_num(fdict, "asr")) {
        char buf[40];
        std::snprintf(buf, sizeof(buf), " (%5dHz)", static_cast<int>(*asr));
        res += buf;
    }
    if (auto fs = get_num(fdict, "filesize")) {
        add_comma(format_bytes(*fs));
    } else if (auto fsa = get_num(fdict, "filesize_approx")) {
        add_comma("~" + format_bytes(*fsa));
    }
    return res;
}

namespace {
std::vector<std::string> list_format_headers(YoutubeDL& ydl,
                                             const std::vector<std::string>& headers) {
    if (ydl.param_bool("listformats_table", true)) return headers;
    return headers;
}
}  // namespace

std::optional<std::string> YoutubeDL::render_formats_table(const Value& info_dict) {
    Value formats_v = get_formats(info_dict);
    if (!formats_v.is_array() || formats_v.as_array().empty()) return std::nullopt;
    const auto& formats = formats_v.as_array();
    bool table = param_bool("listformats_table", true);
    if (!table) {
        std::vector<std::vector<std::string>> rows;
        for (const auto& f : formats) {
            if ((get_num(f, "preference").value_or(0)) < -1000) continue;
            rows.push_back({format_field(f, Value("format_id")),
                            format_field(f, Value("ext")),
                            format_resolution(f).value_or("unknown"),
                            format_note(f)});
        }
        return render_table({"format code", "extension", "resolution", "note"}, rows, "", 1, false);
    }
    auto simplified_codec = [this](const Value& f, const std::string& field) {
        auto codec = get_str(f, field);
        if (!codec) return std::string("unknown");
        if (*codec != "none") {
            auto parts = split_str(*codec, '.');
            std::string out;
            for (size_t i = 0; i < parts.size() && i < 4; ++i) {
                if (i) out += ".";
                out += parts[i];
            }
            return out;
        }
        if (field == "vcodec" && get_str(f, "acodec") == "none") return std::string("images");
        if (field == "acodec" && get_str(f, "vcodec") == "none") return std::string("");
        return std::string(field == "vcodec" ? "audio only" : "video only");
    };
    std::string delim = "\u2502";
    std::vector<std::vector<std::string>> rows;
    for (const auto& f : formats) {
        auto pref = get_num(f, "preference");
        if (pref && *pref < -1000) continue;
        std::vector<std::string> row;
        row.push_back(format_field(f, Value("format_id")));
        row.push_back(format_field(f, Value("ext")));
        // format_field(f, func=format_resolution, ignore=('audio only', 'images'))
        {
            std::string res = format_resolution(f).value_or("");
            if (res == "audio only" || res == "images") res = "";
            row.push_back(res);
        }
        // format_field has no func= hook in this port (%s only), so the
        // rounded / byte-formatted cells are built by hand.
        auto num_cell = [](const Value& fmt, const std::string& key, const std::string& suffix) {
            auto v = get_num(fmt, key);
            if (!v) return std::string("");
            return "\t" + std::to_string(static_cast<long long>(std::llround(*v))) + suffix;
        };
        row.push_back(num_cell(f, "fps", ""));
        std::string dr = format_field(f, Value("dynamic_range"), "%s");
        if (dr == "SDR") dr = "";
        if (dr.rfind("HDR", 0) == 0) dr = dr.substr(3);
        row.push_back(dr);
        row.push_back(format_field(f, Value("audio_channels"), "\t%s"));
        row.push_back(delim);
        std::string fsize;
        if (auto v = get_num(f, "filesize")) {
            fsize = " \t" + format_bytes(*v);
        } else if (auto v = get_num(f, "filesize_approx")) {
            fsize = "\u2248\t" + format_bytes(*v);
        } else {
            auto tbr = get_num(f, "tbr");
            auto dur = get_num(info_dict, "duration");
            if (auto fs = filesize_from_tbr(tbr, dur)) {
                fsize = "~\t" + format_bytes(static_cast<double>(*fs));
            }
        }
        row.push_back(fsize);
        row.push_back(num_cell(f, "tbr", "k"));
        row.push_back(shorten_protocol_name(get_str(f, "protocol").value_or("")));
        row.push_back(delim);
        row.push_back(simplified_codec(f, "vcodec"));
        row.push_back(num_cell(f, "vbr", "k"));
        row.push_back(simplified_codec(f, "acodec"));
        row.push_back(num_cell(f, "abr", "k"));
        std::string asr;
        if (auto v = get_num(f, "asr")) {
            auto s = format_decimal_suffix(*v);
            asr = s ? "\t" + *s : "";
        }
        row.push_back(asr);
        std::string more;
        auto add_more = [&more](const std::string& s) {
            if (s.empty()) return;
            if (!more.empty()) more += " ";
            more += s;
        };
        if (auto lang = get_str(f, "language")) add_more("[" + *lang + "]");
        if (get_str(f, "ext") == "f4f" || get_str(f, "ext") == "f4m") add_more("UNSUPPORTED");
        if (get_str(f, "has_drm") == "maybe") add_more("Maybe DRM");
        else if (f.find("has_drm") && f.find("has_drm")->truthy()) add_more("DRM");
        if (f.find("__needs_testing") && f.find("__needs_testing")->truthy()) add_more("Untested");
        if (auto n = get_str(f, "format_note")) add_more(*n);
        if (auto c = get_str(f, "container")) {
            if (!get_str(f, "ext") || *c != *get_str(f, "ext")) add_more(*c);
        }
        row.push_back(more);
        rows.push_back(row);
    }
    std::vector<std::string> header = list_format_headers(
        *this, {"ID", "EXT", "RESOLUTION", "\tFPS", "HDR", "CH", delim, "\tFILESIZE", "\tTBR",
                "PROTO", delim, "VCODEC", "\tVBR", "ACODEC", "\tABR", "\tASR", "MORE INFO"});
    return render_table(header, rows, "\u2500", 0, true);
}

std::optional<std::string> YoutubeDL::render_thumbnails_table(const Value& info_dict) {
    const Value* thumbs = info_dict.find("thumbnails");
    if (!thumbs || !thumbs->is_array() || thumbs->as_array().empty()) return std::nullopt;
    std::vector<std::vector<std::string>> rows;
    for (const auto& t : thumbs->as_array()) {
        rows.push_back({get_str(t, "id").value_or(""),
                        get_num(t, "width") ? std::to_string(static_cast<long long>(*get_num(t, "width"))) : "unknown",
                        get_num(t, "height") ? std::to_string(static_cast<long long>(*get_num(t, "height"))) : "unknown",
                        get_str(t, "url").value_or("")});
    }
    return render_table(list_format_headers(*this, {"ID", "Width", "Height", "URL"}), rows);
}

std::optional<std::string> YoutubeDL::render_subtitles_table(const std::string& video_id,
                                                             const Value& subtitles) {
    (void)video_id;
    if (!subtitles.is_object() || subtitles.as_object().empty()) return std::nullopt;
    std::vector<std::vector<std::string>> rows;
    for (const auto& [lang, formats_v] : subtitles.as_object()) {
        if (!formats_v.is_array()) continue;
        std::vector<std::string> exts, names;
        for (auto it = formats_v.as_array().rbegin(); it != formats_v.as_array().rend(); ++it) {
            exts.push_back(get_str(*it, "ext").value_or(""));
            names.push_back(get_str(*it, "name").value_or("unknown"));
        }
        std::set<std::string> unique_names(names.begin(), names.end());
        if (unique_names.size() == 1) {
            names = (names[0] == "unknown") ? std::vector<std::string>{} : std::vector<std::string>{names[0]};
        }
        std::string name_join, ext_join;
        for (size_t i = 0; i < names.size(); ++i) {
            if (i) name_join += ", ";
            name_join += names[i];
        }
        for (size_t i = 0; i < exts.size(); ++i) {
            if (i) ext_join += ", ";
            ext_join += exts[i];
        }
        rows.push_back({lang, name_join, ext_join});
    }
    return render_table(list_format_headers(*this, {"Language", "Name", "Formats"}), rows, "", 0, true);
}

void YoutubeDL::list_formats(const Value& info_dict) {
    auto table = render_formats_table(info_dict);
    if (!table) {
        to_screen(get_str(info_dict, "id").value_or("") + " has no formats");
        return;
    }
    to_screen("[info] Available formats for " + get_str(info_dict, "id").value_or("") + ":");
    to_stdout(*table);
}

void YoutubeDL::list_thumbnails(const Value& info_dict) {
    auto table = render_thumbnails_table(info_dict);
    if (!table) {
        to_screen(get_str(info_dict, "id").value_or("") + " has no thumbnails");
        return;
    }
    to_screen("[info] Available thumbnails for " + get_str(info_dict, "id").value_or("") + ":");
    to_stdout(*table);
}

void YoutubeDL::list_subtitles(const std::string& video_id, const Value& subtitles,
                               const std::string& name) {
    auto table = render_subtitles_table(video_id, subtitles);
    if (!table) {
        to_screen(video_id + " has no " + name);
        return;
    }
    to_screen("[info] Available " + name + " for " + video_id + ":");
    to_stdout(*table);
}

}  // namespace ytdlp

namespace ytdlp {

// ---------- format selection ----------

namespace {

// Tokenizer for format specs (mirrors tokenize.tokenize + the
// '7_a' prefix hack: a digit-run followed by letters is a NAME).
struct FsToken {
    enum class Kind { Name, Number, Op, Str, End };
    Kind kind;
    std::string text;
    int col = 0;
};

std::vector<FsToken> tokenize_format_spec(const std::string& spec) {
    std::vector<FsToken> out;
    size_t i = 0;
    auto is_name_start = [](char c) {
        return std::isalpha(static_cast<unsigned char>(c)) || c == '_';
    };
    auto is_name_char = [](char c) {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
    };
    while (i < spec.size()) {
        char c = spec[i];
        if (std::isspace(static_cast<unsigned char>(c))) {
            ++i;
            continue;
        }
        int col = static_cast<int>(i);
        if (is_name_start(c)) {
            size_t j = i;
            while (j < spec.size() && is_name_char(spec[j])) ++j;
            out.push_back({FsToken::Kind::Name, spec.substr(i, j - i), col});
            i = j;
        } else if (std::isdigit(static_cast<unsigned char>(c))) {
            size_t j = i;
            while (j < spec.size() &&
                   (std::isdigit(static_cast<unsigned char>(spec[j])) || spec[j] == '_')) {
                ++j;
            }
            if (j < spec.size() && is_name_start(spec[j])) {
                while (j < spec.size() && is_name_char(spec[j])) ++j;
                out.push_back({FsToken::Kind::Name, spec.substr(i, j - i), col});
            } else {
                out.push_back({FsToken::Kind::Number, spec.substr(i, j - i), col});
            }
            i = j;
        } else if (c == '"' || c == '\'') {
            size_t j = i + 1;
            while (j < spec.size() && spec[j] != c) {
                if (spec[j] == '\\' && j + 1 < spec.size()) ++j;
                ++j;
            }
            if (j < spec.size()) ++j;  // closing quote
            out.push_back({FsToken::Kind::Str, spec.substr(i, j - i), col});
            i = j;
        } else {
            static const char* kTwo[] = {"<=", ">=", "==", "!=", "^=", "$=", "*=", "~="};
            std::string two = spec.substr(i, 2);
            bool done = false;
            for (const char* op : kTwo) {
                if (two == op) {
                    out.push_back({FsToken::Kind::Op, two, col});
                    i += 2;
                    done = true;
                    break;
                }
            }
            if (!done) {
                out.push_back({FsToken::Kind::Op, std::string(1, c), col});
                ++i;
            }
        }
    }
    out.push_back({FsToken::Kind::End, "", static_cast<int>(spec.size())});
    return out;
}

// _remove_unused_ops: operators we don't use are joined with the
// surrounding strings (e.g. 'mp4-baseline-16x9').
std::vector<FsToken> remove_unused_ops(const std::vector<FsToken>& tokens) {
    std::vector<FsToken> out;
    std::optional<FsToken> last_string;
    auto flush = [&]() {
        if (last_string) {
            out.push_back(*last_string);
            last_string.reset();
        }
    };
    static const std::set<std::string> kAllowed = {"/", "+", ",", "(", ")"};
    for (size_t i = 0; i < tokens.size(); ++i) {
        const FsToken& t = tokens[i];
        if (t.kind == FsToken::Kind::Op && t.text == "[") {
            flush();
            out.push_back(t);
            ++i;
            for (; i < tokens.size(); ++i) {
                out.push_back(tokens[i]);
                if (tokens[i].kind == FsToken::Kind::Op && tokens[i].text == "]") break;
            }
        } else if (t.kind == FsToken::Kind::Op && kAllowed.count(t.text)) {
            flush();
            out.push_back(t);
        } else if (t.kind == FsToken::Kind::Name || t.kind == FsToken::Kind::Number ||
                   t.kind == FsToken::Kind::Op) {
            if (!last_string) {
                last_string = FsToken{FsToken::Kind::Name, t.text, t.col};
            } else {
                last_string->text += t.text;
            }
        } else if (t.kind == FsToken::Kind::End) {
            flush();
            out.push_back(t);
        }
        // Str tokens outside brackets are dropped, like Python's
        // _remove_unused_ops (which only handles NAME/NUMBER/OP).
    }
    flush();
    return out;
}

struct FormatSelector {
    enum class Kind { Single, PickFirst, Merge, Group, List };
    Kind kind = Kind::Single;
    std::string selector;  // Single
    std::vector<FormatSelector> children;  // List / Group(1) / PickFirst+Merge(2)
    std::vector<std::string> filters;
};

class TokenIterator {
public:
    explicit TokenIterator(std::vector<FsToken> tokens) : tokens_(std::move(tokens)) {}
    bool has_next() const { return pos_ < tokens_.size(); }
    FsToken next() {
        if (pos_ >= tokens_.size()) return {FsToken::Kind::End, "", 0};
        return tokens_[pos_++];
    }
    void restore_last_token() {
        if (pos_ > 0) --pos_;
    }

private:
    std::vector<FsToken> tokens_;
    size_t pos_ = 0;
};

}  // namespace

std::function<bool(const Value&)> YoutubeDL::build_format_filter(const std::string& filter_spec) {
    static const std::regex kNumeric(
        R"(^\s*([\w.-]+)\s*(<=|>=|!=|=|<|>)\s*(\?)?\s*([0-9.]+(?:[kKmMgGtTpPeEzZyY]i?[Bb]?)?)\s*$)");
    std::smatch m;
    std::string key, op_str;
    bool none_inclusive = false;
    std::function<bool(double, double)> num_op;
    std::function<bool(const std::string&, const std::string&)> str_op;
    std::optional<std::regex> str_regex;
    std::string comparison_str;
    double comparison_num = 0;
    bool is_numeric = false;

    if (std::regex_match(filter_spec, m, kNumeric)) {
        key = m[1].str();
        op_str = m[2].str();
        none_inclusive = m[3].matched;
        std::string value_s = m[4].str();
        std::optional<double> parsed;
        try {
            size_t used = 0;
            parsed = std::stod(value_s, &used);
            if (used != value_s.size()) parsed = std::nullopt;
        } catch (...) {
            parsed = std::nullopt;
        }
        if (!parsed) {
            if (auto fs = parse_filesize(value_s)) {
                parsed = static_cast<double>(*fs);
            } else if (auto fs = parse_filesize(value_s + "B")) {
                parsed = static_cast<double>(*fs);
            }
        }
        if (!parsed) {
            throw std::invalid_argument("Invalid value '" + value_s + "' in format specification '" +
                                        filter_spec + "'");
        }
        comparison_num = *parsed;
        is_numeric = true;
        if (op_str == "<") num_op = [](double a, double b) { return a < b; };
        else if (op_str == "<=") num_op = [](double a, double b) { return a <= b; };
        else if (op_str == ">") num_op = [](double a, double b) { return a > b; };
        else if (op_str == ">=") num_op = [](double a, double b) { return a >= b; };
        else if (op_str == "=") num_op = [](double a, double b) { return a == b; };
        else num_op = [](double a, double b) { return a != b; };
    } else {
        // String operators: key [!]op[?] value, value quoted or [\w.-]+.
        // std::regex has no conditionals, so try the quoted form first.
        static const std::regex kStrQuoted(
            R"(^\s*([a-zA-Z0-9._-]+)\s*(!\s*)?(=|\^=|\$=|\*=|~=)\s*(\?\s*)?(["'])(.*)\5\s*$)");
        static const std::regex kStrBare(
            R"(^\s*([a-zA-Z0-9._-]+)\s*(!\s*)?(=|\^=|\$=|\*=|~=)\s*(\?\s*)?([\w.-]+)\s*$)");
        std::string value_s;
        bool negated = false;
        if (std::regex_match(filter_spec, m, kStrQuoted)) {
            key = m[1].str();
            negated = m[2].matched;
            op_str = m[3].str();
            none_inclusive = m[4].matched;
            value_s = m[6].str();
            // Unescape \\([\\\"\']).
            std::string unesc;
            for (size_t i = 0; i < value_s.size(); ++i) {
                if (value_s[i] == '\\' && i + 1 < value_s.size() &&
                    (value_s[i + 1] == '\\' || value_s[i + 1] == '"' || value_s[i + 1] == '\'')) {
                    unesc.push_back(value_s[i + 1]);
                    ++i;
                } else {
                    unesc.push_back(value_s[i]);
                }
            }
            value_s = unesc;
        } else if (std::regex_match(filter_spec, m, kStrBare)) {
            key = m[1].str();
            negated = m[2].matched;
            op_str = m[3].str();
            none_inclusive = m[4].matched;
            value_s = m[5].str();
        } else {
            throw std::invalid_argument("Invalid filter specification '" + filter_spec + "'");
        }
        if (op_str == "~=") {
            str_regex = std::regex(value_s);
        } else {
            comparison_str = value_s;
        }
        std::function<bool(const std::string&, const std::string&)> base;
        if (op_str == "=") base = [](const std::string& a, const std::string& b) { return a == b; };
        else if (op_str == "^=") base = [](const std::string& a, const std::string& b) {
            return a.rfind(b, 0) == 0;
        };
        else if (op_str == "$=") base = [](const std::string& a, const std::string& b) {
            return a.size() >= b.size() && a.compare(a.size() - b.size(), b.size(), b) == 0;
        };
        else if (op_str == "*=") base = [](const std::string& a, const std::string& b) {
            return a.find(b) != std::string::npos;
        };
        else base = [this](const std::string& a, const std::string& b) {
            (void)b;
            return false;  // replaced below for ~=
        };
        if (op_str == "~=") {
            std::regex re = *str_regex;
            base = [re](const std::string& a, const std::string&) {
                return std::regex_search(a, re);
            };
        }
        if (negated) {
            str_op = [base](const std::string& a, const std::string& b) { return !base(a, b); };
        } else {
            str_op = base;
        }
    }

    return [key, none_inclusive, is_numeric, num_op, str_op, comparison_num,
            comparison_str](const Value& f) {
        const Value* actual = f.find(key);
        if (!actual || actual->is_null()) return none_inclusive;
        if (is_numeric) {
            if (!actual->is_number()) {
                throw std::invalid_argument("Invalid numeric comparison for '" + key + "'");
            }
            return num_op(actual->as_number(), comparison_num);
        }
        std::string attr = actual->is_string() ? actual->as_string() : actual->dump();
        return str_op(attr, comparison_str);
    };
}

std::vector<Value> YoutubeDL::check_formats(std::vector<Value> formats, bool warning) {
    std::vector<Value> out;
    for (auto& f : formats) {
        const Value* working = f.find("__working");
        if (working && !working->is_null()) {
            if (working->truthy()) out.push_back(f);
            continue;
        }
        to_screen("[info] Testing format " + get_str(f, "format_id").value_or(""));
        std::string path = get_output_path("temp");
        if (!ensure_dir_exists(path + "/")) continue;
        std::string temp_name = temp_file_path(path, ".tmp");
        if (temp_name.empty()) continue;
        {
            std::ofstream tmp(temp_name, std::ios::binary);
        }
        int original_retcode = download_retcode_;
        bool success = false;
        try {
            auto [ok, real] = dl(temp_name, f, false, true);
            (void)real;
            success = ok;
        } catch (const DownloadError&) {
            success = false;
        } catch (const std::system_error&) {
            success = false;
        } catch (const std::invalid_argument&) {
            success = false;
        } catch (const RequestError&) {
            success = false;
        }
        std::error_code ec;
        if (fs::exists(temp_name)) {
            fs::remove(temp_name, ec);
            if (ec) report_warning("Unable to delete temporary file \"" + temp_name + "\"");
        }
        download_retcode_ = original_retcode;
        f.set("__working", Value(success));
        if (success) {
            f.erase("__needs_testing");
            out.push_back(f);
        } else {
            std::string msg = "Unable to download format " + get_str(f, "format_id").value_or("") +
                              ". Skipping...";
            if (warning) report_warning(msg);
            else to_screen("[info] " + msg);
        }
    }
    return out;
}

std::vector<Value> YoutubeDL::check_formats_for_selection(const std::vector<Value>& formats) {
    const Value* cf = params.find("check_formats");
    if (cf && cf->is_string() && cf->as_string() == "selected") {
        return check_formats(formats);
    }
    if ((cf && !cf->is_null()) || param_bool("allow_unplayable_formats", false)) {
        return formats;
    }
    std::vector<Value> out;
    for (const auto& f : formats) {
        bool needs = (f.find("has_drm") && f.find("has_drm")->truthy()) ||
                     (f.find("__needs_testing") && f.find("__needs_testing")->truthy());
        if (needs) {
            auto checked = check_formats({f});
            out.insert(out.end(), checked.begin(), checked.end());
        } else {
            out.push_back(f);
        }
    }
    return out;
}

std::vector<Value> YoutubeDL::select_formats(const std::vector<Value>& formats,
                                             const FormatSelectorFn& selector) {
    bool has_merged = false;
    for (const auto& f : formats) {
        // Python: 'none' not in (acodec, vcodec) -- a missing codec counts.
        if (get_str(f, "acodec").value_or("") != "none" &&
            get_str(f, "vcodec").value_or("") != "none") {
            has_merged = true;
            break;
        }
    }
    // Python: vcodec/acodec of None count as 'none' here.
    bool all_video_none = true, all_audio_none = true;
    for (const auto& f : formats) {
        if (get_str(f, "vcodec").value_or("none") != "none") all_video_none = false;
        if (get_str(f, "acodec").value_or("none") != "none") all_audio_none = false;
    }
    // NB: all() of an empty list is True, so empty formats are incomplete.
    SelectorCtx ctx{formats, has_merged, all_video_none || all_audio_none};
    return selector(ctx);
}

std::string YoutubeDL::default_format_spec(const Value& info_dict) {
    bool prefer_best =
        get_str(get_param("outtmpl", Value::object({})), "default").value_or("") == "-" ||
        (get_bool_v(info_dict, "is_live", false) && !param_bool("live_from_start", false));
    auto can_merge = [&]() {
        FFmpegMergerPP merger(pp_ydl());
        return merger.available() && merger.can_merge();
    };
    if (!prefer_best && !can_merge()) {
        prefer_best = true;
        auto formats = get_formats(info_dict);
        std::vector<Value> arr;
        if (formats.is_array()) arr = formats.as_array();
        auto eval = [&](const std::string& spec) {
            return select_formats(arr, build_format_selector(spec));
        };
        if (eval("b/bv+ba") != eval("bv*+ba/b")) {
            report_warning("ffmpeg not found. The downloaded format may not be the best available. "
                           "Installing ffmpeg is strongly recommended: "
                           "https://github.com/yt-dlp/yt-dlp#dependencies");
        }
    }
    bool compat = param_bool("allow_multiple_audio_streams", false) ||
                  has_compat_opt("format-spec");
    if (prefer_best) return "best/bestvideo+bestaudio";
    if (compat) return "bestvideo+bestaudio/best";
    return "bestvideo*+bestaudio/best";
}

namespace {

[[noreturn]] void format_syntax_error(const std::string& spec, const std::string& note, int col);

std::vector<std::string> parse_filter_tokens(TokenIterator& tokens, const std::string& spec) {
    // _parse_filter: consume until ']', joining the token strings.
    std::vector<std::string> parts;
    while (tokens.has_next()) {
        FsToken t = tokens.next();
        if (t.kind == FsToken::Kind::Op && t.text == "]") {
            std::string out;
            for (const auto& p : parts) out += p;
            return {out};
        }
        if (t.kind == FsToken::Kind::End) break;
        parts.push_back(t.text);
    }
    format_syntax_error(spec, "Missing closing/opening brackets or parenthesis",
                        static_cast<int>(spec.size()));
}

[[noreturn]] void format_syntax_error(const std::string& spec, const std::string& note, int col) {
    throw std::invalid_argument("Invalid format specification: " + note + "\n\t" + spec + "\n\t" +
                                std::string(static_cast<size_t>(std::max(col, 0)), ' ') + "^");
}

FormatSelector parse_format_selection(TokenIterator& tokens, const std::string& spec,
                                      bool inside_merge, bool inside_choice, bool inside_group) {
    std::vector<FormatSelector> selectors;
    std::optional<FormatSelector> current;
    bool closed_group = false;
    while (tokens.has_next()) {
        FsToken t = tokens.next();
        if (t.kind == FsToken::Kind::Name || t.kind == FsToken::Kind::Number) {
            current = FormatSelector{FormatSelector::Kind::Single, t.text, {}, {}};
        } else if (t.kind == FsToken::Kind::Op) {
            if (t.text == ")") {
                if (!inside_group) tokens.restore_last_token();
                else closed_group = true;
                break;
            } else if (inside_merge && (t.text == "/" || t.text == ",")) {
                tokens.restore_last_token();
                break;
            } else if (inside_choice && t.text == ",") {
                tokens.restore_last_token();
                break;
            } else if (t.text == ",") {
                if (!current) format_syntax_error(spec, "\",\" must follow a format selector", t.col);
                selectors.push_back(*current);
                current.reset();
            } else if (t.text == "/") {
                if (!current) format_syntax_error(spec, "\"/\" must follow a format selector", t.col);
                FormatSelector first = *current;
                FormatSelector second = parse_format_selection(tokens, spec, false, true, false);
                current = FormatSelector{FormatSelector::Kind::PickFirst, "", {first, second}, {}};
            } else if (t.text == "[") {
                if (!current) current = FormatSelector{FormatSelector::Kind::Single, "best", {}, {}};
                auto filter_parts = parse_filter_tokens(tokens, spec);
                current->filters.push_back(filter_parts[0]);
            } else if (t.text == "(") {
                if (current) format_syntax_error(spec, "Unexpected \"(\"", t.col);
                FormatSelector group = parse_format_selection(tokens, spec, false, false, true);
                current = FormatSelector{FormatSelector::Kind::Group, "", {group}, {}};
            } else if (t.text == "+") {
                if (!current) format_syntax_error(spec, "Unexpected \"+\"", t.col);
                FormatSelector first = *current;
                FormatSelector second = parse_format_selection(tokens, spec, true, false, false);
                if (second.kind == FormatSelector::Kind::List && second.children.empty()) {
                    format_syntax_error(spec, "Expected a selector", t.col);
                }
                current = FormatSelector{FormatSelector::Kind::Merge, "", {first, second}, {}};
            } else {
                format_syntax_error(spec, "Operator not recognized: \"" + t.text + "\"", t.col);
            }
        } else if (t.kind == FsToken::Kind::End) {
            break;
        }
    }
    if (current) selectors.push_back(*current);
    if (inside_group && !closed_group) {
        format_syntax_error(spec, "Missing closing/opening brackets or parenthesis",
                            static_cast<int>(spec.size()));
    }
    return FormatSelector{FormatSelector::Kind::List, "", selectors, {}};
}

// _merge (build_format_selector's inner function).
Value merge_formats(YoutubeDL& ydl, const Value& format_1, const Value& format_2,
                    const std::vector<std::string>& audio_exts,
                    const std::vector<std::string>& video_exts,
                    bool allow_multi_audio, bool allow_multi_video) {
    std::vector<Value> formats_info;
    auto add_requested = [&formats_info](const Value& f) {
        const Value* rf = f.find("requested_formats");
        if (rf && rf->is_array()) {
            for (const auto& e : rf->as_array()) formats_info.push_back(e);
        } else {
            formats_info.push_back(f);
        }
    };
    add_requested(format_1);
    add_requested(format_2);

    if (!allow_multi_video || !allow_multi_audio) {
        std::map<std::string, bool> get_no_more{{"video", false}, {"audio", false}};
        // Python pops while enumerating (skipping the element after a
        // pop); mirror it with an index loop that advances past pops.
        for (size_t i = 0; i < formats_info.size(); ++i) {
            Value& fmt = formats_info[i];
            if (get_str(fmt, "acodec") == "none" && get_str(fmt, "vcodec") == "none") {
                formats_info.erase(formats_info.begin() + static_cast<long>(i));
                continue;
            }
            bool popped = false;
            for (const char* aud_vid : {"audio", "video"}) {
                bool allow = std::string(aud_vid) == "audio" ? allow_multi_audio : allow_multi_video;
                std::string codec_key = std::string(1, aud_vid[0]) + "codec";
                if (!allow && get_str(fmt, codec_key) != "none") {
                    if (get_no_more[aud_vid]) {
                        formats_info.erase(formats_info.begin() + static_cast<long>(i));
                        popped = true;
                        break;
                    }
                    get_no_more[aud_vid] = true;
                }
            }
            (void)popped;
        }
    }
    if (formats_info.size() == 1) return formats_info[0];

    std::vector<Value> video_fmts, audio_fmts;
    for (const auto& f : formats_info) {
        if (get_str(f, "vcodec") != "none") video_fmts.push_back(f);
        if (get_str(f, "acodec") != "none") audio_fmts.push_back(f);
    }
    std::optional<Value> only_video = video_fmts.size() == 1 ? std::optional<Value>(video_fmts[0]) : std::nullopt;
    std::optional<Value> only_audio = audio_fmts.size() == 1 ? std::optional<Value>(audio_fmts[0]) : std::nullopt;

    std::vector<std::optional<std::string>> vcodecs, acodecs;
    std::vector<std::string> vexts, aexts;
    for (const auto& f : video_fmts) {
        vcodecs.push_back(get_str(f, "vcodec"));
        vexts.push_back(get_str(f, "ext").value_or(""));
    }
    for (const auto& f : audio_fmts) {
        acodecs.push_back(get_str(f, "acodec"));
        aexts.push_back(get_str(f, "ext").value_or(""));
    }
    std::vector<std::string> preferences;
    if (auto mof = get_str(ydl.params, "merge_output_format")) {
        preferences = split_str(*mof, '/');
    } else if (ydl.param_bool("prefer_free_formats", false)) {
        preferences = {"webm", "mkv"};
    }
    std::string output_ext = get_compatible_ext(vcodecs, acodecs, vexts, aexts, preferences);

    auto filtered = [&formats_info](std::initializer_list<const char*> keys) {
        std::vector<std::string> out;
        for (const auto& fmt : formats_info) {
            for (const char* k : keys) {
                const Value* v = fmt.find(k);
                if (v && !v->is_null()) {
                    out.push_back(v->is_string() ? v->as_string() : v->dump());
                    break;
                }
            }
        }
        return out;
    };
    auto join_nonempty_str = [](const std::vector<std::string>& parts, const std::string& delim) {
        std::string out;
        for (const auto& p : parts) {
            if (p.empty()) continue;
            if (!out.empty()) out += delim;
            out += p;
        }
        return out;
    };
    auto sum_keys = [&formats_info](std::initializer_list<const char*> keys) {
        double total = 0;
        bool any = false;
        for (const auto& fmt : formats_info) {
            for (const char* k : keys) {
                const Value* v = fmt.find(k);
                if (v && v->is_number()) {
                    total += v->as_number();
                    any = true;
                    break;
                }
            }
        }
        return std::make_pair(total, any);
    };
    std::string format_s = join_nonempty_str(filtered({"format"}), "+");
    std::string format_id_s = join_nonempty_str(filtered({"format_id"}), "+");
    std::string protocol_s;
    {
        std::vector<std::string> protos;
        for (const auto& f : formats_info) protos.push_back(determine_protocol(f));
        protocol_s = join_nonempty_str(protos, "+");
    }
    std::vector<std::string> langs = filtered({"language"});
    std::vector<std::string> notes = filtered({"format_note"});
    auto dedup = [](std::vector<std::string> v) {
        std::vector<std::string> out;
        std::set<std::string> seen;
        for (const auto& s : v) {
            if (seen.insert(s).second) out.push_back(s);
        }
        return out;
    };
    auto [fs_sum, fs_any] = sum_keys({"filesize", "filesize_approx"});
    auto [tbr_sum, tbr_any] = sum_keys({"tbr", "vbr", "abr"});
    (void)tbr_any;

    Value new_dict = Value::object({
        {"requested_formats", Value(formats_info)},
        {"format", Value(format_s)},
        {"format_id", Value(format_id_s)},
        {"ext", Value(output_ext)},
        {"protocol", Value(protocol_s)},
        {"language", Value(join_nonempty_str(dedup(langs), "+").empty() ? Value()
                                                                        : Value(join_nonempty_str(dedup(langs), "+")))},
        {"format_note", Value(join_nonempty_str(dedup(notes), "+").empty() ? Value()
                                                                           : Value(join_nonempty_str(dedup(notes), "+")))},
        {"filesize_approx", fs_any ? Value(fs_sum) : Value()},
        {"tbr", Value(tbr_sum)},
    });
    (void)audio_exts;
    (void)video_exts;
    if (only_video) {
        const Value& v = *only_video;
        new_dict.set("width", v.find("width") ? *v.find("width") : Value());
        new_dict.set("height", v.find("height") ? *v.find("height") : Value());
        std::string res = get_str(v, "resolution").value_or("");
        if (res.empty()) res = YoutubeDL::format_resolution(v).value_or("");
        new_dict.set("resolution", Value(res));
        new_dict.set("fps", v.find("fps") ? *v.find("fps") : Value());
        new_dict.set("dynamic_range", v.find("dynamic_range") ? *v.find("dynamic_range") : Value());
        new_dict.set("vcodec", v.find("vcodec") ? *v.find("vcodec") : Value());
        new_dict.set("vbr", v.find("vbr") ? *v.find("vbr") : Value());
        new_dict.set("stretched_ratio", v.find("stretched_ratio") ? *v.find("stretched_ratio") : Value());
        new_dict.set("aspect_ratio", v.find("aspect_ratio") ? *v.find("aspect_ratio") : Value());
    }
    if (only_audio) {
        const Value& a = *only_audio;
        new_dict.set("acodec", a.find("acodec") ? *a.find("acodec") : Value());
        new_dict.set("abr", a.find("abr") ? *a.find("abr") : Value());
        new_dict.set("asr", a.find("asr") ? *a.find("asr") : Value());
        new_dict.set("audio_channels", a.find("audio_channels") ? *a.find("audio_channels") : Value());
    }
    return new_dict;
}

}  // namespace

FormatSelectorFn YoutubeDL::build_format_selector(const std::string& format_spec) {
    // Tokenize (with the '7_a' prefix hack folded into the tokenizer).
    std::vector<FsToken> tokens;
    try {
        tokens = remove_unused_ops(tokenize_format_spec(format_spec));
    } catch (const std::exception&) {
        throw std::invalid_argument("Invalid format specification: Missing closing/opening "
                                    "brackets or parenthesis\n\t" +
                                    format_spec + "\n\t" + std::string(format_spec.size(), ' ') + "^");
    }
    TokenIterator iter(tokens);
    FormatSelector parsed = parse_format_selection(iter, format_spec, false, false, false);

    bool allow_multi_audio = param_bool("allow_multiple_audio_streams", false);
    bool allow_multi_video = param_bool("allow_multiple_video_streams", false);
    auto audio_exts = format_selection_audio_exts_;
    auto video_exts = format_selection_video_exts_;
    auto storyboard_exts = format_selection_storyboard_exts_;

    std::function<FormatSelectorFn(const FormatSelector&)> build_fn =
        [&](const FormatSelector& selector) -> FormatSelectorFn {
        if (selector.kind == FormatSelector::Kind::List) {
            std::vector<FormatSelectorFn> fns;
            for (const auto& s : selector.children) fns.push_back(build_fn(s));
            return [fns](const SelectorCtx& ctx) {
                std::vector<Value> out;
                for (const auto& f : fns) {
                    auto r = f(ctx);
                    out.insert(out.end(), r.begin(), r.end());
                }
                return out;
            };
        }
        if (selector.kind == FormatSelector::Kind::Group) {
            return build_fn(selector.children[0]);
        }
        if (selector.kind == FormatSelector::Kind::PickFirst) {
            std::vector<FormatSelectorFn> fns;
            for (const auto& s : selector.children) fns.push_back(build_fn(s));
            return [fns](const SelectorCtx& ctx) {
                for (const auto& f : fns) {
                    auto picked = f(ctx);
                    if (!picked.empty()) return picked;
                }
                return std::vector<Value>{};
            };
        }
        if (selector.kind == FormatSelector::Kind::Merge) {
            auto f1 = build_fn(selector.children[0]);
            auto f2 = build_fn(selector.children[1]);
            return [this, f1, f2, allow_multi_audio, allow_multi_video, audio_exts, video_exts](
                       const SelectorCtx& ctx) {
                std::vector<Value> out;
                for (const auto& a : f1(ctx)) {
                    for (const auto& b : f2(ctx)) {
                        out.push_back(merge_formats(*this, a, b, audio_exts, video_exts,
                                                    allow_multi_audio, allow_multi_video));
                    }
                }
                return out;
            };
        }
        // SINGLE
        std::string spec = selector.selector.empty() ? "best" : selector.selector;
        if (spec == "all") {
            return [this](const SelectorCtx& ctx) {
                std::vector<Value> rev = ctx.formats;
                std::reverse(rev.begin(), rev.end());
                return check_formats_for_selection(rev);
            };
        }
        if (spec == "mergeall") {
            return [this, allow_multi_audio, allow_multi_video, audio_exts, video_exts](
                       const SelectorCtx& ctx) {
                std::vector<Value> fmts;
                for (const auto& f : ctx.formats) {
                    if (get_str(f, "vcodec") != "none" || get_str(f, "acodec") != "none") {
                        fmts.push_back(f);
                    }
                }
                fmts = check_formats_for_selection(fmts);
                if (fmts.empty()) return std::vector<Value>{};
                Value merged = fmts.back();
                for (auto it = fmts.rbegin() + 1; it != fmts.rend(); ++it) {
                    merged = merge_formats(*this, merged, *it, audio_exts, video_exts,
                                           allow_multi_audio, allow_multi_video);
                }
                return std::vector<Value>{merged};
            };
        }
        bool format_fallback = false;
        std::optional<std::function<bool(const Value&)>> seperate_fallback;
        bool format_reverse = true;
        long long format_idx = 1;
        std::function<bool(const Value&)> filter_f;
        static const std::regex kBwRe(
            R"(^(best|worst|b|w)(video|audio|v|a)?(\*)?(?:\.([1-9]\d*))?$)");
        std::smatch m;
        if (std::regex_match(spec, m, kBwRe)) {
            if (m[4].matched) format_idx = std::stoll(m[4].str());
            format_reverse = m[1].str()[0] == 'b';
            std::string type_s = m[2].matched ? m[2].str() : "";
            char format_type = type_s.empty() ? '\0' : type_s[0];
            char not_format_type = format_type == 'v' ? 'a' : format_type == 'a' ? 'v' : '\0';
            bool format_modified = m[3].matched;
            format_fallback = format_type == '\0' && !format_modified;
            if (format_type && format_modified) {
                std::string key = std::string(1, format_type) + "codec";
                filter_f = [key](const Value& f) { return get_str(f, key) != "none"; };
            } else if (format_type) {
                std::string key = std::string(1, not_format_type) + "codec";
                filter_f = [key](const Value& f) { return get_str(f, key) == "none"; };
            } else if (!format_modified) {
                filter_f = [](const Value& f) {
                    return get_str(f, "vcodec") != "none" && get_str(f, "acodec") != "none";
                };
            } else {
                filter_f = [](const Value&) { return true; };
            }
            auto inner = filter_f;
            filter_f = [inner](const Value& f) {
                return inner(f) &&
                       (get_str(f, "vcodec") != "none" || get_str(f, "acodec") != "none");
            };
        } else {
            auto has_ext = [&](const std::vector<std::string>& exts) {
                return std::find(exts.begin(), exts.end(), spec) != exts.end();
            };
            if (has_ext(audio_exts)) {
                filter_f = [spec](const Value& f) {
                    return get_str(f, "ext") == spec && get_str(f, "acodec") != "none";
                };
            } else if (has_ext(video_exts)) {
                filter_f = [spec](const Value& f) {
                    return get_str(f, "ext") == spec && get_str(f, "acodec") != "none" &&
                           get_str(f, "vcodec") != "none";
                };
                seperate_fallback = [spec](const Value& f) {
                    return get_str(f, "ext") == spec && get_str(f, "vcodec") != "none";
                };
            } else if (has_ext(storyboard_exts)) {
                filter_f = [spec](const Value& f) {
                    return get_str(f, "ext") == spec && get_str(f, "acodec") == "none" &&
                           get_str(f, "vcodec") == "none";
                };
            } else {
                filter_f = [spec](const Value& f) { return get_str(f, "format_id") == spec; };
            }
        }
        auto selector_fn = [this, filter_f, format_fallback, seperate_fallback, format_reverse,
                            format_idx](const SelectorCtx& ctx) {
            std::vector<Value> matches;
            for (const auto& f : ctx.formats) {
                if (filter_f(f)) matches.push_back(f);
            }
            if (matches.empty()) {
                if (format_fallback && ctx.incomplete_formats) {
                    for (const auto& f : ctx.formats) {
                        if (get_str(f, "vcodec") != "none" || get_str(f, "acodec") != "none") {
                            matches.push_back(f);
                        }
                    }
                } else if (seperate_fallback && !ctx.has_merged_format) {
                    for (const auto& f : ctx.formats) {
                        if ((*seperate_fallback)(f)) matches.push_back(f);
                    }
                }
            }
            std::vector<Value> ordered = matches;
            if (format_reverse) std::reverse(ordered.begin(), ordered.end());
            ordered = check_formats_for_selection(ordered);
            if (format_idx >= 1 && format_idx <= static_cast<long long>(ordered.size())) {
                return std::vector<Value>{ordered[static_cast<size_t>(format_idx - 1)]};
            }
            return std::vector<Value>{};
        };
        std::vector<std::function<bool(const Value&)>> filters;
        for (const auto& fs : selector.filters) filters.push_back(build_format_filter(fs));
        return [selector_fn, filters](const SelectorCtx& ctx) {
            SelectorCtx copy = ctx;
            for (const auto& flt : filters) {
                std::vector<Value> kept;
                for (const auto& f : copy.formats) {
                    if (flt(f)) kept.push_back(f);
                }
                copy.formats = kept;
            }
            return selector_fn(copy);
        };
    };

    FormatSelectorFn fn = build_fn(parsed);
    return fn;
}

BuiltFormatSelector YoutubeDL::get_format_selector() {
    if (format_selector_built_) {
        return {format_selector_, format_selector_interactive_};
    }
    format_selector_built_ = true;
    const Value* fmt = params.find("format");
    if (!fmt || fmt->is_null()) {
        format_selector_ = std::nullopt;
        format_selector_interactive_ = false;
        return {std::nullopt, false};
    }
    if (fmt->is_string() && fmt->as_string() == "-") {
        format_selector_ = std::nullopt;
        format_selector_interactive_ = true;
        return {std::nullopt, true};
    }
    if (fmt->is_string()) {
        format_selector_ = build_format_selector(fmt->as_string());
        return {format_selector_, false};
    }
    return {std::nullopt, false};
}

}  // namespace ytdlp

namespace ytdlp {

// ---------- subtitles / forceprint ----------

namespace {
std::vector<std::string> ordered_set_from_options(const std::vector<std::string>& options,
                                                  const std::vector<std::string>& all) {
    // orderedSet_from_options(options, {'all': all}, use_regex=True):
    // 'all' expands, '-x' discards, anything else is a case-insensitive
    // fullmatch regex over the language list.
    std::vector<std::string> requested;
    auto add_unique = [&](const std::string& item) {
        if (std::find(requested.begin(), requested.end(), item) == requested.end()) {
            requested.push_back(item);
        }
    };
    auto discard_all = [&](const std::vector<std::string>& items) {
        for (const auto& item : items) {
            requested.erase(std::remove(requested.begin(), requested.end(), item),
                            requested.end());
        }
    };
    for (auto val : options) {
        bool discard = !val.empty() && val.front() == '-';
        if (discard) val = val.substr(1);
        if (val == "all") {
            if (discard) discard_all(all);
            else for (const auto& item : all) add_unique(item);
            continue;
        }
        std::vector<std::string> current;
        try {
            std::regex re(val, std::regex::icase);
            for (const auto& lang : all) {
                if (std::regex_match(lang, re)) current.push_back(lang);
            }
        } catch (const std::regex_error&) {
            throw std::invalid_argument("Wrong regex for subtitlelangs: " + val);
        }
        if (discard) discard_all(current);
        else for (const auto& item : current) add_unique(item);
    }
    return requested;
}

std::string desktop_entry_localestring(const std::string& s) {
    std::string out;
    for (char c : s) {
        switch (c) {
            case ' ': out += "\\s"; break;
            case '\n': out += "\\n"; break;
            case '\t': out += "\\t"; break;
            case '\r': out += "\\r"; break;
            case '\\': out += "\\\\"; break;
            default: out.push_back(c);
        }
    }
    return out;
}
}  // namespace

Value YoutubeDL::process_subtitles(const std::string& video_id, const Value& normal_subtitles,
                                   const Value& automatic_captions) {
    Value available = Value::object({});
    std::vector<std::string> normal_langs;
    if (normal_subtitles.is_object() && param_bool("writesubtitles", false)) {
        update_from(available, normal_subtitles);
        for (const auto& [k, v] : normal_subtitles.as_object()) {
            (void)v;
            normal_langs.push_back(k);
        }
    }
    if (automatic_captions.is_object() && param_bool("writeautomaticsub", false)) {
        for (const auto& [lang, cap] : automatic_captions.as_object()) {
            if (!available.contains(lang)) available.set(lang, cap);
        }
    }
    if (!available.is_object() || available.as_object().empty() ||
        (!param_bool("writesubtitles", false) && !param_bool("writeautomaticsub", false))) {
        return Value();
    }
    std::vector<std::string> all_langs;
    for (const auto& [k, v] : available.as_object()) {
        (void)v;
        all_langs.push_back(k);
    }
    std::vector<std::string> requested_langs;
    if (param_bool("allsubtitles", false)) {
        requested_langs = all_langs;
    } else if (params.find("subtitleslangs") && params.find("subtitleslangs")->truthy()) {
        std::vector<std::string> opts = param_str_list(params, "subtitleslangs");
        requested_langs = ordered_set_from_options(opts, all_langs);
    } else {
        // Default: first of en / en-* in normal subs, then in all subs.
        std::vector<std::string> chain;
        auto add_if = [&chain](const std::vector<std::string>& langs, const std::string& prefix,
                               bool exact) {
            for (const auto& l : langs) {
                if (exact ? l == prefix : l.rfind(prefix, 0) == 0) chain.push_back(l);
            }
        };
        if (std::find(normal_langs.begin(), normal_langs.end(), "en") != normal_langs.end()) {
            chain.push_back("en");
        }
        add_if(normal_langs, "en", false);
        if (std::find(all_langs.begin(), all_langs.end(), "en") != all_langs.end()) {
            chain.push_back("en");
        }
        add_if(all_langs, "en", false);
        chain.insert(chain.end(), normal_langs.begin(), normal_langs.end());
        chain.insert(chain.end(), all_langs.begin(), all_langs.end());
        std::set<std::string> seen;
        for (const auto& l : chain) {
            if (seen.insert(l).second) {
                requested_langs.push_back(l);
                break;
            }
        }
    }
    if (!requested_langs.empty()) {
        std::string joined;
        for (size_t i = 0; i < requested_langs.size(); ++i) {
            if (i) joined += ", ";
            joined += requested_langs[i];
        }
        to_screen("[info] " + video_id + ": Downloading subtitles: " + joined);
    }
    std::string formats_query = get_str(params, "subtitlesformat").value_or("best");
    std::vector<std::string> preference;
    if (!formats_query.empty()) preference = split_str(formats_query, '/');
    Value subs = Value::object({});
    for (const auto& lang : requested_langs) {
        const Value* formats = available.find(lang);
        if (!formats || !formats->is_array()) {
            report_warning(lang + " subtitles not available for " + video_id);
            continue;
        }
        const auto& arr = formats->as_array();
        if (arr.empty()) continue;
        const Value* picked = nullptr;
        for (const auto& ext : preference) {
            if (ext == "best") {
                picked = &arr.back();
                break;
            }
            for (auto it = arr.rbegin(); it != arr.rend(); ++it) {
                if (get_str(*it, "ext") == ext) {
                    picked = &*it;
                    break;
                }
            }
            if (picked) break;
        }
        if (!picked) {
            picked = &arr.back();
            report_warning("No subtitle format found matching \"" + formats_query +
                           "\" for language " + lang + ", using " +
                           get_str(*picked, "ext").value_or("") +
                           ". Use --list-subs for a list of available subtitles");
        }
        subs.set(lang, *picked);
    }
    return subs;
}

Value YoutubeDL::forceprint(const std::string& key, Value& info_dict) {
    if (info_dict.is_null()) return Value();
    Value info_copy = info_dict.shallow_copy();
    info_copy.set("filename", Value(prepare_filename(info_dict)));
    if (info_dict.find("requested_formats")) {
        std::string urls;
        const Value* rf = info_dict.find("requested_formats");
        if (rf && rf->is_array()) {
            for (size_t i = 0; i < rf->as_array().size(); ++i) {
                if (i) urls += "\n";
                urls += get_str(rf->as_array()[i], "url").value_or("") +
                        get_str(rf->as_array()[i], "play_path").value_or("");
            }
        }
        info_copy.set("urls", Value(urls));
    } else if (info_dict.find("url")) {
        info_copy.set("urls", Value(get_str(info_dict, "url").value_or("") +
                                    get_str(info_dict, "play_path").value_or("")));
    }
    if (auto t = render_formats_table(info_dict)) info_copy.set("formats_table", Value(*t));
    if (auto t = render_thumbnails_table(info_dict)) info_copy.set("thumbnails_table", Value(*t));
    if (auto t = render_subtitles_table(get_str(info_dict, "id").value_or(""),
                                        info_dict.find("subtitles") ? *info_dict.find("subtitles")
                                                                    : Value())) {
        info_copy.set("subtitles_table", Value(*t));
    }
    if (auto t = render_subtitles_table(get_str(info_dict, "id").value_or(""),
                                        info_dict.find("automatic_captions")
                                            ? *info_dict.find("automatic_captions")
                                            : Value())) {
        info_copy.set("automatic_captions_table", Value(*t));
    }
    auto format_tmpl = [](const std::string& tmpl) {
        static const std::regex kRe(R"(^([\w.:,]|-\d|(\{([\w.:,]|-\d)+\}))+=?$)");
        if (!std::regex_match(tmpl, kRe)) return tmpl;
        std::string fmt = "%({})s";
        std::string t = tmpl;
        bool is_dict = !t.empty() && t.front() == '{';
        if (is_dict) {
            t = "." + t;
            fmt = "%({})j";
        }
        if (!t.empty() && t.back() == '=') {
            t = t.substr(0, t.size() - 1);
            fmt = "{0} = %({0})#j";
        }
        std::vector<std::string> fields;
        if (is_dict) {
            fields.push_back(t);
        } else {
            fields = split_str(t, ',');
        }
        std::string out;
        for (size_t i = 0; i < fields.size(); ++i) {
            if (i) out += "\n";
            std::string f = fmt;
            size_t p = f.find("{}");
            if (p != std::string::npos) f.replace(p, 2, fields[i]);
            p = f.find("{0}");
            while (p != std::string::npos) {
                f.replace(p, 3, fields[i]);
                p = f.find("{0}");
            }
            out += f;
        }
        return out;
    };
    const Value* forceprint_params = params.find("forceprint");
    if (forceprint_params && forceprint_params->is_object()) {
        const Value* list = forceprint_params->find(key);
        if (list && list->is_array()) {
            for (const auto& tmpl : list->as_array()) {
                if (tmpl.is_string()) {
                    to_stdout(evaluate_outtmpl(format_tmpl(tmpl.as_string()), info_copy));
                }
            }
        }
    }
    const Value* print_to_file = params.find("print_to_file");
    if (print_to_file && print_to_file->is_object()) {
        const Value* list = print_to_file->find(key);
        if (list && list->is_array()) {
            for (const auto& pair : list->as_array()) {
                if (!pair.is_array() || pair.as_array().size() < 2) continue;
                std::string tmpl = pair.as_array()[0].is_string() ? pair.as_array()[0].as_string() : "";
                std::string file_tmpl = pair.as_array()[1].is_string() ? pair.as_array()[1].as_string() : "";
                std::string filename = prepare_filename(info_dict, "", file_tmpl);
                std::string formatted = format_tmpl(tmpl);
                to_screen("[info] Writing '" + formatted + "' to: " + filename);
                if (ensure_dir_exists(filename)) {
                    std::ofstream out(filename, std::ios::app);
                    if (out) out << evaluate_outtmpl(formatted, info_copy) << "\n";
                }
            }
        }
    }
    return info_copy;
}

void YoutubeDL::forced_printings(Value& info_dict, const std::optional<std::string>& filename,
                                 bool incomplete) {
    bool forcejson = param_bool("forcejson", false);
    bool has_forceprint = false, has_print_to_file = false;
    if (const Value* fp = params.find("forceprint")) {
        if (fp->is_object()) {
            const Value* v = fp->find("video");
            has_forceprint = v && v->truthy();
        }
    }
    if (const Value* pf = params.find("print_to_file")) {
        if (pf->is_object()) {
            const Value* v = pf->find("video");
            has_print_to_file = v && v->truthy();
        }
    }
    if (forcejson || has_forceprint || has_print_to_file) {
        post_extract(info_dict);
    }
    if (filename) info_dict.set("filename", Value(*filename));
    Value info_copy = forceprint("video", info_dict);
    auto print_field = [&](const std::string& field, const std::string& actual_field,
                           bool optional) {
        if (!param_bool("force" + field, false)) return;
        const Value* v = info_copy.find(actual_field);
        if (v && !v->is_null() && (!optional || true)) {
            if (v->is_null()) return;
            to_stdout(v->is_string() ? v->as_string() : v->dump());
        } else if (!optional && !incomplete) {
            // Python prints info_copy[field] (KeyError if missing); here skip.
        }
    };
    print_field("title", "title", false);
    print_field("id", "id", false);
    print_field("url", "urls", false);
    print_field("thumbnail", "thumbnail", true);
    print_field("description", "description", true);
    print_field("filename", "filename", false);
    if (param_bool("forceduration", false)) {
        if (auto d = get_num(info_copy, "duration")) {
            to_stdout(format_seconds(*d));
        }
    }
    print_field("format", "format", false);
    if (forcejson) {
        to_stdout(sanitize_info(info_dict).dump());
    }
}

// ---------- dl / existing_file / process_info ----------

std::pair<bool, bool> YoutubeDL::dl(const std::string& name, Value info, bool subtitle, bool test) {
    if (!info.find("url") || info.find("url")->is_null() ||
        (info.find("url")->is_string() && info.find("url")->as_string().empty())) {
        raise_no_formats(info, true);
    }
    Value dl_params;
    if (test) {
        bool verbose = param_bool("verbose", false);
        bool quiet = param_bool("quiet", false) || !verbose;
        dl_params = Value::object({
            {"test", Value(true)},
            {"quiet", Value(quiet)},
            {"verbose", Value(verbose)},
            {"noprogress", Value(quiet)},
            {"nopart", Value(true)},
            {"skip_unavailable_fragments", Value(false)},
            {"keep_fragments", Value(false)},
            {"overwrites", Value(true)},
            {"_no_ytdl_file", Value(true)},
        });
    } else {
        dl_params = params;
    }
    YdlHooks hooks;
    hooks.to_screen = [this](const std::string& s) { to_screen(s); };
    hooks.report_error = [this](const std::string& s) { report_error(s); };
    hooks.report_warning = [this](const std::string& s) { report_warning(s); };
    hooks.write_debug = [this](const std::string& s, bool o) { write_debug(s, o); };
    hooks.to_console_title = [](const std::string&) {};
    hooks.to_stderr = [this](const std::string& s) { to_stderr(s); };
    hooks.trouble = [this](const std::string& s) { trouble(s); };
    hooks.deprecation_warning = [this](const std::string& s) { deprecation_warning(s); };
    hooks.deprecated_feature = [this](const std::string& s) { deprecated_feature(s); };
    hooks.report_file_already_downloaded = [this](const std::string& s) {
        report_file_already_downloaded(s);
    };
    hooks.evaluate_outtmpl = [this](const std::string& tmpl, const Value& info) {
        return evaluate_outtmpl(tmpl, info);
    };
    std::string fd_name = get_suitable_downloader_name(info, dl_params, "", name == "-");
    std::unique_ptr<FileDownloader> fd;
    if (downloader_factory_) {
        fd = downloader_factory_(fd_name, dl_params, hooks);
    } else {
        UrlOpener urlopen_adapter = [this](const Request& req) -> std::shared_ptr<Response> {
            auto res = urlopen(req.url(), req.method(), req.headers());
            if (!res) throw DownloadError("urlopen failed for " + req.url());
            if (res->status >= 400) {
                auto resp = std::make_shared<Response>(
                    std::vector<uint8_t>(res->body.begin(), res->body.end()), req.url(),
                    res->headers, res->status);
                throw HTTPError(resp);
            }
            return std::make_shared<Response>(
                std::vector<uint8_t>(res->body.begin(), res->body.end()), req.url(),
                res->headers, res->status);
        };
        fd = make_downloader(fd_name, hooks, dl_params, urlopen_adapter,
                             default_process_runner(),
                             cookiejar_ ? cookiejar_ : std::make_shared<YoutubeDLCookieJar>());
    }
    if (!fd) {
        throw DownloadError("No downloader available for protocol of " +
                            get_str(info, "url").value_or(""));
    }
    if (!test) {
        for (const auto& ph : progress_hooks_) {
            fd->add_progress_hook([ph](Value& status) { ph(status); });
        }
        std::string urls;
        const Value* rf = info.find("requested_formats");
        std::vector<Value> fmts;
        if (rf && rf->is_array()) fmts = rf->as_array();
        else fmts = {info};
        for (size_t i = 0; i < fmts.size(); ++i) {
            if (i) urls += "\", \"";
            std::string u = get_str(fmts[i], "url").value_or("");
            if (u.rfind("data:", 0) == 0) {
                auto comma = u.find(',');
                u = u.substr(0, comma == std::string::npos ? u.size() : comma) + ",<data>";
            }
            urls += u;
        }
        write_debug("Invoking " + fd->fd_name() + " downloader on \"" + urls + "\"");
    }
    Value new_info = copy_infodict(info);
    if (!new_info.find("http_headers") || new_info.find("http_headers")->is_null()) {
        auto hdrs = calc_headers(new_info);
        Value hdr_obj = Value::object({});
        for (const auto& [k, v] : hdrs.items()) hdr_obj.set(k, Value(v));
        new_info.set("http_headers", hdr_obj);
    }
    return fd->download(name, new_info, subtitle);
}

std::optional<std::string> YoutubeDL::existing_file(const std::vector<std::string>& filepaths,
                                                    bool default_overwrite) {
    std::vector<std::string> existing;
    std::set<std::string> seen;
    for (const auto& f : filepaths) {
        if (!seen.insert(f).second) continue;
        if (fs::exists(f)) existing.push_back(f);
    }
    if (!existing.empty() && !param_bool("overwrites", default_overwrite)) {
        return existing[0];
    }
    for (const auto& f : existing) {
        report_file_delete(f);
        std::error_code ec;
        fs::remove(f, ec);
    }
    return std::nullopt;
}

void YoutubeDL::process_info(Value& info_dict) {
    // @catch_unsafe_extension_error is applied by the caller path in
    // Python (the decorator); replicate it here.
    try {
        process_info_inner(info_dict);
    } catch (const UnsafeExtensionError& error) {
        report_error("The extracted extension ('" + error.extension +
                     "') is unusual and will be skipped for safety reasons. "
                     "If you believe this is an error" +
                     bug_reports_message(","));
    }
}

void YoutubeDL::process_info_inner(Value& info_dict) {
    if (!info_dict.contains("format") && info_dict.contains("ext")) {
        info_dict.set("format", *info_dict.find("ext"));
    }
    if (match_entry(info_dict) != std::nullopt) {
        info_dict.set("__write_download_archive", Value("ignore"));
        return;
    }
    post_extract(info_dict);

    Value info_holder = info_dict;  // replace_info_dict works on this alias
    auto replace_info_dict = [&](const Value& new_info) {
        if (new_info == info_holder) return;
        info_holder = new_info;
        info_dict = info_holder;
    };

    auto [new_info, files] = pre_process(info_dict, "video");
    (void)files;
    replace_info_dict(new_info);
    ++num_downloads_;

    info_dict.set("_filename", Value());
    std::string full_filename = prepare_filename(info_dict, "", std::nullopt, true);
    info_dict.set("_filename", Value(full_filename));
    std::string temp_filename = prepare_filename(info_dict, "temp");
    Value files_to_move = Value::object({});

    forced_printings(info_dict, full_filename, !info_dict.contains("format"));

    auto check_max_downloads = [&]() {
        double max_d = std::numeric_limits<double>::infinity();
        if (const Value* m = params.find("max_downloads")) {
            if (m->is_number()) max_d = m->as_number();
        }
        if (num_downloads_ >= max_d) throw MaxDownloadsReached();
    };

    if (param_bool("simulate", false)) {
        info_dict.set("__write_download_archive",
                      param_bool("force_write_download_archive", false) ? Value(true) : Value(false));
        check_max_downloads();
        return;
    }
    if (full_filename.empty()) return;
    if (!ensure_dir_exists(full_filename)) return;
    if (!ensure_dir_exists(temp_filename)) return;

    if (!write_description("video", info_dict, prepare_filename(info_dict, "description"))) {
        return;
    }
    auto sub_files = write_subtitles(info_dict, temp_filename);
    if (!sub_files) return;
    for (const auto& [a, b] : *sub_files) files_to_move.set(a, Value(b));
    auto thumb_files = write_thumbnails("video", info_dict, temp_filename,
                                        prepare_filename(info_dict, "thumbnail"));
    if (!thumb_files) return;
    for (const auto& [a, b] : *thumb_files) files_to_move.set(a, Value(b));

    std::string infofn = prepare_filename(info_dict, "infojson");
    auto infojson_written = write_info_json("video", info_dict, infofn);
    if (infojson_written.is_bool() && infojson_written.as_bool()) {
        info_dict.set("infojson_filename", Value(infofn));
        info_dict.set("__infojson_filename", Value(infofn));
    } else if (infojson_written.is_null()) {
        return;
    }

    // Internet shortcut files.
    auto write_link_file = [&](const std::string& link_type) {
        std::string url;
        if (auto wu = get_str(info_dict, "webpage_url")) {
            url = iri_to_uri(*wu);
        }
        if (url.empty()) {
            report_warning("Cannot write internet shortcut file because the actual URL of \"" +
                           get_str(info_dict, "webpage_url").value_or("") +
                           "\" is unknown or disallowed");
            return true;
        }
        std::string linkfn = replace_extension(prepare_filename(info_dict, "link"), link_type,
                                               get_str(info_dict, "ext"));
        if (!ensure_dir_exists(linkfn)) return false;
        if (param_bool("overwrites", true) && fs::exists(linkfn)) {
            to_screen("[info] Internet shortcut (." + link_type + ") is already present");
            return true;
        }
        try {
            to_screen("[info] Writing internet shortcut (." + link_type + ") to: " + linkfn);
            std::string content;
            if (link_type == "url") {
                content = "[InternetShortcut]\nURL=" + url + "\n";
            } else if (link_type == "webloc") {
                content = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                          "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
                          "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
                          "<plist version=\"1.0\">\n<dict>\n\t<key>URL</key>\n\t<string>" +
                          url + "</string>\n</dict>\n</plist>\n";
            } else {
                std::string base = linkfn.substr(0, linkfn.size() - (link_type.size() + 1));
                content = "[Desktop Entry]\nEncoding=UTF-8\nName=" +
                          desktop_entry_localestring(base) +
                          "\nType=Link\nURL=" + url + "\nIcon=text-html\n";
            }
            std::ofstream out(linkfn, std::ios::binary);
            if (!out) throw std::runtime_error("open failed");
            out << content;
            if (!out) throw std::runtime_error("write failed");
        } catch (const std::exception&) {
            report_error("Cannot write internet shortcut " + linkfn);
            return false;
        }
        return true;
    };
    std::map<std::string, bool> write_links = {
        {"url", param_bool("writeurllink", false)},
        {"webloc", param_bool("writewebloclink", false)},
        {"desktop", param_bool("writedesktoplink", false)},
    };
    if (param_bool("writelink", false)) {
        write_links["webloc"] = true;  // Linux default (this VM is Linux)
    }
    for (const auto& [link_type, should_write] : write_links) {
        if (should_write && !write_link_file(link_type)) return;
    }

    auto [pre_dl_info, pre_dl_files] = pre_process(info_dict, "before_dl", files_to_move);
    files_to_move = pre_dl_files.is_null() ? Value::object({}) : pre_dl_files;
    replace_info_dict(pre_dl_info);

    if (param_bool("skip_download", false)) {
        info_dict.set("filepath", Value(temp_filename));
        info_dict.set("__finaldir", Value(fs::path(fs::absolute(full_filename)).parent_path().string()));
        info_dict.set("__files_to_move", files_to_move);
        auto moved = run_pp(std::make_shared<MoveFilesAfterDownloadPP>(pp_ydl(), false), info_dict);
        replace_info_dict(moved);
        info_dict.set("__write_download_archive",
                      param_bool("force_write_download_archive", false) ? Value(true) : Value(false));
    } else {
        info_dict.set("__postprocessors", Value::array({}));
        std::vector<std::shared_ptr<PostProcessor>> extra_pps;
        bool success = true;
        std::string dl_filename;
        try {
            auto existing_video_file = [&](const std::vector<std::string>& filepaths) {
                std::string ext = get_str(info_dict, "ext").value_or("");
                std::string final_ext = get_str(params, "final_ext").value_or(ext);
                std::vector<std::string> candidates;
                for (const auto& f : filepaths) {
                    candidates.push_back(replace_extension(f, final_ext, ext));
                    candidates.push_back(f);
                }
                auto found = existing_file(candidates, false);
                if (found) {
                    std::string fext = fs::path(*found).extension().string();
                    if (!fext.empty() && fext[0] == '.') fext = fext.substr(1);
                    info_dict.set("ext", Value(fext));
                }
                return found;
            };
            std::optional<std::string> fd_name;
            bool has_protocol_or_url = info_dict.contains("protocol") || info_dict.contains("url");
            if (has_protocol_or_url) {
                // get_suitable_downloader_name returns "" for Python's None;
                // map it to nullopt so the merged-format branches below see
                // "no single downloader" (per-format download) like Python.
                std::string fd_name_s =
                    get_suitable_downloader_name(info_dict, params, "", temp_filename == "-");
                fd_name = fd_name_s.empty() ? std::nullopt
                                            : std::optional<std::string>(fd_name_s);
                if (fd_name && *fd_name != "ffmpeg" &&
                    !has_compat_opt("no-direct-merge") &&
                    (info_dict.find("section_start") || info_dict.find("section_end"))) {
                    FFmpegPostProcessor probe(pp_ydl());
                    std::string msg = probe.available()
                                          ? "This format cannot be partially downloaded"
                                          : "You have requested downloading the video partially, but ffmpeg is not installed";
                    report_error(msg + ". Aborting");
                    return;
                }
            }
            bool is_merged = info_dict.find("requested_formats") != nullptr;
            if (is_merged) {
                std::string old_ext = get_str(info_dict, "ext").value_or("");
                if (!params.find("merge_output_format")) {
                    if (old_ext == "webm" && info_dict.find("thumbnails")) {
                        bool has_embed = false;
                        for (const auto& pp : post_processors("post_process")) {
                            if (pp->pp_key() == "EmbedThumbnail") has_embed = true;
                        }
                        if (has_embed) {
                            info_dict.set("ext", Value("mkv"));
                            report_warning("webm doesn't support embedding a thumbnail, mkv will be used");
                        }
                    }
                }
                std::string new_ext = get_str(info_dict, "ext").value_or("");
                auto correct_ext = [&](const std::string& filename, const std::string& ext = "") {
                    std::string e = ext.empty() ? new_ext : ext;
                    if (filename == "-") return filename;
                    std::string real_ext = fs::path(filename).extension().string();
                    if (!real_ext.empty() && real_ext[0] == '.') real_ext = real_ext.substr(1);
                    std::string wo = (real_ext == old_ext || real_ext == new_ext)
                                         ? fs::path(filename).stem().string()
                                         : filename;
                    // stem() drops the directory; rebuild with parent path.
                    std::string parent = fs::path(filename).parent_path().string();
                    std::string base = (real_ext == old_ext || real_ext == new_ext)
                                           ? fs::path(filename).stem().string()
                                           : fs::path(filename).filename().string();
                    std::string out_name = base + "." + e;
                    if (!parent.empty()) out_name = parent + "/" + out_name;
                    (void)wo;
                    return out_name;
                };
                full_filename = correct_ext(full_filename);
                temp_filename = correct_ext(temp_filename);
                auto dl_fn = existing_video_file({full_filename, temp_filename});
                info_dict.set("__real_download", Value(false));
                const Value* rf = info_dict.find("requested_formats");
                std::vector<Value> rf_copy;
                if (rf && rf->is_array()) {
                    for (const auto& f : rf->as_array()) rf_copy.push_back(f.shallow_copy());
                }
                info_dict.set("requested_formats", Value(rf_copy));
                FFmpegMergerPP merger(pp_ydl());
                std::vector<std::string> downloaded;
                if (dl_fn) {
                    report_file_already_downloaded(*dl_fn);
                } else if (fd_name) {
                    if (*fd_name != "ffmpeg" && temp_filename != "-") {
                        for (auto& f : rf_copy) {
                            std::string fname = prepend_extension(
                                correct_ext(temp_filename, get_str(info_dict, "ext").value_or("")),
                                "f" + get_str(f, "format_id").value_or(""),
                                get_str(info_dict, "ext"));
                            f.set("filepath", Value(fname));
                            downloaded.push_back(fname);
                        }
                        info_dict.set("requested_formats", Value(rf_copy));
                    }
                    std::string joined_urls;
                    for (size_t i = 0; i < rf_copy.size(); ++i) {
                        if (i) joined_urls += "\n";
                        joined_urls += get_str(rf_copy[i], "url").value_or("");
                    }
                    info_dict.set("url", Value(joined_urls));
                    auto [ok, real] = dl(temp_filename, info_dict);
                    info_dict.set("__real_download", Value(real));
                    success = ok;
                } else {
                    if (param_bool("allow_unplayable_formats", false)) {
                        report_warning("You have requested merging of multiple formats while also "
                                       "allowing unplayable formats to be downloaded. The formats "
                                       "won't be merged to prevent data corruption.");
                    } else if (!merger.available()) {
                        std::string msg = "You have requested merging of multiple formats but ffmpeg is not installed";
                        if (!param_bool("ignoreerrors", false)) {
                            report_error(msg + ". Aborting due to --abort-on-error");
                            return;
                        }
                        report_warning(msg + ". The formats won't be merged");
                    }
                    if (temp_filename == "-") {
                        report_warning("You have requested downloading multiple formats to stdout. "
                                       "The formats will be streamed one after the other");
                    }
                    for (auto& f : rf_copy) {
                        Value new_info_f = info_dict.shallow_copy();
                        new_info_f.erase("requested_formats");
                        update_from(new_info_f, f);
                        std::string fname = temp_filename;
                        if (temp_filename != "-") {
                            fname = prepend_extension(
                                correct_ext(temp_filename, get_str(new_info_f, "ext").value_or("")),
                                "f" + get_str(f, "format_id").value_or(""),
                                get_str(new_info_f, "ext"));
                            if (!ensure_dir_exists(fname)) return;
                            f.set("filepath", Value(fname));
                        }
                        auto [ok, real] = dl(fname, new_info_f);
                        info_dict.set("__real_download",
                                      Value(get_bool_v(info_dict, "__real_download", false) || real));
                        success = success && ok;
                        downloaded.push_back(fname);
                    }
                }
                if (!downloaded.empty() && merger.available() &&
                    !param_bool("allow_unplayable_formats", false)) {
                    extra_pps.push_back(std::make_shared<FFmpegMergerPP>(pp_ydl()));
                    Value merge_list = Value::array({});
                    for (const auto& d : downloaded) merge_list.as_array().push_back(Value(d));
                    info_dict.set("__files_to_merge", merge_list);
                    info_dict.set("__real_download", Value(true));
                } else {
                    for (const auto& file : downloaded) files_to_move.set(file, Value());
                }
            } else {
                auto dl_fn = existing_video_file({full_filename, temp_filename});
                if (!dl_fn || *dl_fn == temp_filename) {
                    auto [ok, real] = dl(temp_filename, info_dict);
                    info_dict.set("__real_download", Value(real));
                    success = ok;
                } else {
                    report_file_already_downloaded(*dl_fn);
                }
                dl_filename = dl_fn.value_or(temp_filename);
            }
            if (dl_filename.empty()) dl_filename = temp_filename;
            info_dict.set("__finaldir",
                          Value(fs::path(fs::absolute(full_filename)).parent_path().string()));
        } catch (const RequestError& err) {
            report_error(std::string("unable to download video data: ") + err.what());
            return;
        } catch (const std::system_error& err) {
            throw DownloadError(err.what());
        }
        raise_pending_errors(info_dict);
        if (success && full_filename != "-") {
            // fixup()
            std::string fixup_policy = get_str(params, "fixup").value_or("");
            bool do_fixup = true;
            std::string fixup_mode;
            if (fixup_policy == "ignore" || fixup_policy == "never") {
                do_fixup = false;
            } else if (fixup_policy == "warn") {
                fixup_mode = "warn";
            } else if (fixup_policy != "force") {
                if (!get_bool_v(info_dict, "__real_download", false)) do_fixup = false;
            }
            auto ffmpeg_fixup = [&](bool cndn, const std::string& msg,
                                    const std::string& pp_key) {
                if (!do_fixup || !cndn) return;
                if (fixup_mode == "warn") {
                    report_warning(get_str(info_dict, "id").value_or("") + ": " + msg);
                    return;
                }
                std::shared_ptr<PostProcessor> pp;
                if (pp_key == "FixupStretched") pp = std::make_shared<FFmpegFixupStretchedPP>(pp_ydl());
                else if (pp_key == "FixupM4a") pp = std::make_shared<FFmpegFixupM4aPP>(pp_ydl());
                else if (pp_key == "FixupM3u8") pp = std::make_shared<FFmpegFixupM3u8PP>(pp_ydl());
                else if (pp_key == "FixupDuplicateMoov") pp = std::make_shared<FFmpegFixupDuplicateMoovPP>(pp_ydl());
                else if (pp_key == "FixupTimestamp") pp = std::make_shared<FFmpegFixupTimestampPP>(pp_ydl());
                else if (pp_key == "FixupDuration") pp = std::make_shared<FFmpegFixupDurationPP>(pp_ydl());
                if (pp) {
                    auto* ffpp = dynamic_cast<FFmpegPostProcessor*>(pp.get());
                    if (ffpp && ffpp->available()) {
                        extra_pps.push_back(pp);
                    } else {
                        report_warning(get_str(info_dict, "id").value_or("") + ": " + msg +
                                       ". Install ffmpeg to fix this automatically");
                    }
                }
            };
            auto stretched = get_num(info_dict, "stretched_ratio");
            ffmpeg_fixup(!stretched || *stretched != 1,
                         "Non-uniform pixel ratio " +
                             (stretched ? std::to_string(*stretched) : std::string("None")),
                         "FixupStretched");
            std::string downloader_name;
            if (info_dict.contains("protocol")) {
                downloader_name = get_suitable_downloader_name(info_dict, params);
            }
            std::string ext = get_str(info_dict, "ext").value_or("");
            bool postprocessed_by_ffmpeg = false;
            if (info_dict.find("requested_formats")) postprocessed_by_ffmpeg = true;
            for (const auto& pp : post_processors("post_process")) {
                if (dynamic_cast<FFmpegVideoConvertorPP*>(pp.get())) {
                    postprocessed_by_ffmpeg = true;
                }
            }
            if (!postprocessed_by_ffmpeg) {
                ffmpeg_fixup(downloader_name != "ffmpeg" && ext == "m4a" &&
                                 get_str(info_dict, "container") == "m4a_dash",
                             "writing DASH m4a. Only some players support this container", "FixupM4a");
                ffmpeg_fixup((downloader_name == "hlsnative" && !param_bool("hls_use_mpegts", false)) ||
                                 (get_bool_v(info_dict, "is_live", false) &&
                                  !params.find("hls_use_mpegts")),
                             "Possible MPEG-TS in MP4 container or malformed AAC timestamps", "FixupM3u8");
                ffmpeg_fixup(downloader_name == "dashsegments" &&
                                 (get_bool_v(info_dict, "is_live", false) ||
                                  get_bool_v(info_dict, "is_dash_periods", false)),
                             "Possible duplicate MOOV atoms", "FixupDuplicateMoov");
            }
            ffmpeg_fixup(downloader_name == "web_socket_fragment", "Malformed timestamps detected",
                         "FixupTimestamp");
            ffmpeg_fixup(downloader_name == "web_socket_fragment", "Malformed duration detected",
                         "FixupDuration");
            try {
                auto processed = post_process(dl_filename, info_dict, files_to_move, extra_pps);
                replace_info_dict(processed);
            } catch (const PostProcessingError& err) {
                report_error(std::string("Postprocessing: ") + err.what());
                return;
            }
            try {
                for (const auto& ph : post_hooks_) {
                    // Python passes the filepath; VoidHook is void() here.
                    ph();
                }
            } catch (const std::exception& err) {
                report_error(std::string("post hooks: ") + err.what());
                return;
            }
            info_dict.set("__write_download_archive", Value(true));
        }
    }
    if (param_bool("force_write_download_archive", false)) {
        info_dict.set("__write_download_archive", Value(true));
    }
    check_max_downloads();
}

// ---------- download / download_with_info_file ----------

int YoutubeDL::download(const std::vector<std::string>& url_list) {
    std::string outtmpl = get_str(get_param("outtmpl", Value::object({})), "default").value_or("");
    if (url_list.size() > 1 && outtmpl != "-" && outtmpl.find('%') == std::string::npos &&
        !(params.find("max_downloads") && params.find("max_downloads")->is_number() &&
          params.find("max_downloads")->as_number() == 1)) {
        throw SameFileError(outtmpl);
    }
    for (const auto& url : url_list) {
        download_wrapper([&]() {
            return extract_info(url, true, std::nullopt, Value::object({}), true,
                                param_bool("force_generic_extractor", false));
        });
    }
    return download_retcode_;
}

int YoutubeDL::download_with_info_file(const std::string& info_filename) {
    std::string content = read_file_text(info_filename);
    Value parsed = parse_json(content);
    std::vector<Value> infos;
    if (parsed.is_array()) {
        infos = parsed.as_array();
    } else {
        infos = {parsed};
    }
    bool clean = param_bool("clean_infojson", true);
    for (auto& info : infos) {
        info = sanitize_info(info, clean);
    }
    for (auto& info : infos) {
        try {
            download_wrapper([&]() { return process_ie_result(info, true); });
        } catch (const DownloadError& e) {
            handle_info_file_failure(info, e);
        } catch (const EntryNotInPlaylist& e) {
            handle_info_file_failure(info, e);
        } catch (const ReExtractInfo& e) {
            handle_info_file_failure(info, e);
        } catch (const ExtractorError& e) {
            report_error(e.what());
        }
    }
    return download_retcode_;
}

void YoutubeDL::handle_info_file_failure(const Value& info, const std::exception& e) {
    to_stderr("\r");
    auto webpage_url = get_str(info, "webpage_url");
    if (!webpage_url) throw;
    report_warning("The info failed to download: " + std::string(e.what()) + "; trying with URL " +
                   *webpage_url);
    download({*webpage_url});
}

void YoutubeDL::download_wrapper(const std::function<std::optional<Value>()>& fn) {
    try {
        auto res = fn();
        if (param_bool("dump_single_json", false)) {
            Value r = res ? *res : Value();
            post_extract(r);
            to_stdout(sanitize_info(r).dump());
        }
    } catch (const CookieLoadError&) {
        throw;
    } catch (const DownloadCancelled& e) {
        to_screen("[info] " + std::string(e.what()));
        if (!param_bool("break_per_url", false)) throw;
        num_downloads_ = 0;
    }
    // NB: Python's __download_wrapper catches only UnavailableVideoError
    // (not ported yet) and DownloadCancelled.  A plain DownloadError
    // propagates out of download() -- the CLI turns it into retcode 1.
    // Catching it here and calling report_error() re-threw with a doubled
    // "ERROR: " prefix (trouble() throws unless ignoreerrors).
}

// ---------- sanitize_info / post_extract / run_pp ----------

Value YoutubeDL::sanitize_info(const Value& info_dict, bool remove_private_keys) {
    if (info_dict.is_null()) return info_dict;
    Value info = info_dict.shallow_copy();
    if (!info.contains("epoch")) {
        info.set("epoch", Value(static_cast<long long>(now_seconds())));
    }
    if (!info.contains("_type")) info.set("_type", Value("video"));
    if (!info.contains("_version")) {
        VersionInfo vi = default_version_info();
        // current_git_head(): Updater runs git in the executable's
        // directory and only when variant == 'source'; nullopt here.
        info.set("_version", Value::object({
                               {"version", Value(vi.version)},
                               {"current_git_head", Value()},
                               {"release_git_head", Value(vi.release_git_head)},
                               {"repository", Value(vi.origin)},
                           }));
    }
    std::set<std::string> reject_keys;
    if (remove_private_keys) {
        reject_keys = {"requested_downloads", "requested_formats", "requested_subtitles",
                       "requested_entries", "entries", "filepath", "_filename", "filename",
                       "infojson_filename", "original_url", "playlist_autonumber"};
    }
    std::function<Value(const Value&)> filter_fn = [&](const Value& obj) -> Value {
        if (obj.is_object()) {
            Value out = Value::object({});
            for (const auto& [k, v] : obj.as_object()) {
                bool reject = v.is_null() ||
                              (remove_private_keys &&
                               (k.rfind("__", 0) == 0 || reject_keys.count(k)));
                if (!reject) out.set(k, filter_fn(v));
            }
            return out;
        }
        if (obj.is_array()) {
            Value out = Value::array({});
            for (const auto& v : obj.as_array()) out.as_array().push_back(filter_fn(v));
            return out;
        }
        return obj;
    };
    return filter_fn(info);
}

Value YoutubeDL::filter_requested_info(const Value& info_dict, bool actually_filter) {
    return sanitize_info(info_dict, actually_filter);
}

void YoutubeDL::post_extract(Value& info_dict) {
    std::function<void(Value&)> actual = [&](Value& info) {
        if (!info.is_object()) return;
        std::string type = get_str(info, "_type").value_or("video");
        if (type == "playlist" || type == "multi_video") {
            Value* entries = info.find("entries");
            if (entries && entries->is_array()) {
                for (auto& video : entries->as_array()) {
                    if (video.is_object()) actual(video);
                }
            }
            return;
        }
        // __post_extractor is a Python callable; it cannot be carried
        // in a Value, so it is dropped (see the file header).
        info.erase("__post_extractor");
    };
    actual(info_dict);
}

Value YoutubeDL::run_pp(std::shared_ptr<PostProcessor> pp, Value infodict) {
    if (!infodict.contains("__files_to_move")) {
        infodict.set("__files_to_move", Value::object({}));
    }
    std::vector<std::string> files_to_delete;
    try {
        auto [deleted, updated] = pp->run_wrapped(infodict);
        files_to_delete = deleted;
        infodict = updated;
    } catch (const PostProcessingError& e) {
        if (param_bool("ignoreerrors", false) && get_param("ignoreerrors", Value()).is_bool() &&
            get_param("ignoreerrors", Value()).as_bool()) {
            report_error(e.what());
            return infodict;
        }
        throw;
    }
    if (files_to_delete.empty()) return infodict;
    if (param_bool("keepvideo", false)) {
        Value* ftm = infodict.find("__files_to_move");
        if (ftm && ftm->is_object()) {
            for (const auto& f : files_to_delete) {
                if (!ftm->contains(f)) ftm->set(f, Value(""));
            }
        }
        return infodict;
    }
    for (const auto& filename : files_to_delete) {
        if (filename.empty()) continue;
        to_screen("Deleting original file " + filename + " (pass -k to keep)");
        std::error_code ec;
        fs::remove(filename, ec);
        if (ec) report_warning("Unable to delete file " + filename);
        Value* ftm = infodict.find("__files_to_move");
        if (ftm && ftm->is_object() && ftm->contains(filename)) {
            ftm->erase(filename);
        }
    }
    return infodict;
}

Value YoutubeDL::run_all_pps(const std::string& key, Value info,
                             const std::vector<std::shared_ptr<PostProcessor>>& additional_pps) {
    if (key != "video") {
        forceprint(key, info);
    }
    std::vector<std::shared_ptr<PostProcessor>> all = additional_pps;
    for (const auto& pp : post_processors(key)) all.push_back(pp);
    for (const auto& pp : all) {
        info = run_pp(pp, info);
    }
    return info;
}

std::pair<Value, Value> YoutubeDL::pre_process(Value ie_info, const std::string& key,
                                              Value files_to_move) {
    Value info = ie_info.shallow_copy();
    info.set("__files_to_move", files_to_move.is_null() ? Value::object({}) : files_to_move);
    try {
        info = run_all_pps(key, info);
    } catch (const PostProcessingError& err) {
        std::string msg = "Preprocessing: " + std::string(err.what());
        info.set("__pending_error", Value(msg));
        report_error(msg, false);
    }
    Value ftm = info.find("__files_to_move") ? *info.find("__files_to_move") : Value();
    info.erase("__files_to_move");
    return {info, ftm};
}

Value YoutubeDL::post_process(const std::string& filename, Value info, Value files_to_move,
                              const std::vector<std::shared_ptr<PostProcessor>>& additional_pps) {
    info.set("filepath", Value(filename));
    info.set("__files_to_move", files_to_move.is_null() ? Value::object({}) : files_to_move);
    info = run_all_pps("post_process", info, additional_pps);
    info = run_pp(std::make_shared<MoveFilesAfterDownloadPP>(pp_ydl()), info);
    info.erase("__files_to_move");
    return run_all_pps("after_move", info);
}

// ---------- archive ----------

std::optional<std::string> YoutubeDL::make_archive_id(const Value& info_dict) {
    auto video_id = get_str(info_dict, "id");
    if (!video_id || video_id->empty()) return std::nullopt;
    std::string extractor = get_str(info_dict, "extractor_key")
                                .value_or(get_str(info_dict, "ie_key").value_or(""));
    if (extractor.empty()) {
        auto url = get_str(info_dict, "url");
        if (!url) return std::nullopt;
        for (const auto& ie : ies_list_) {
            if (ie->suitable(*url)) {
                extractor = ie->ie_key();
                break;
            }
        }
        if (extractor.empty()) return std::nullopt;
    }
    return make_archive_id_str(extractor, *video_id);
}

bool YoutubeDL::in_download_archive(const Value& info_dict) {
    load_archive();
    if (archive_.empty() && !params.find("download_archive")) return false;
    std::vector<std::optional<std::string>> ids;
    ids.push_back(make_archive_id(info_dict));
    if (const Value* old = info_dict.find("_old_archive_ids")) {
        if (old->is_array()) {
            for (const auto& e : old->as_array()) {
                if (e.is_string()) ids.push_back(e.as_string());
            }
        }
    }
    for (const auto& id : ids) {
        if (id && archive_.count(*id)) return true;
    }
    return false;
}

void YoutubeDL::record_download_archive(const Value& info_dict) {
    const Value* fn = params.find("download_archive");
    if (!fn || fn->is_null()) return;
    auto vid_id = make_archive_id(info_dict);
    if (!vid_id) throw std::runtime_error("record_download_archive: no archive id");
    write_debug("Adding to archive: " + *vid_id);
    if (fn->is_string()) {
        LockedFile f(fn->as_string(), "a");
        f.write(*vid_id + "\n");
    }
    archive_.insert(*vid_id);
}

// ---------- writers ----------

Value YoutubeDL::write_info_json(const std::string& label, const Value& ie_result,
                                 const std::string& infofn, std::optional<bool> overwrite) {
    bool ow = overwrite.value_or(param_bool("overwrites", true));
    if (!param_bool("writeinfojson", false)) return Value(false);
    if (infofn.empty()) {
        write_debug("Skipping writing " + label + " infojson");
        return Value(false);
    }
    if (!ensure_dir_exists(infofn)) return Value();
    if (!ow && fs::exists(infofn)) {
        std::string titled = label;
        if (!titled.empty()) titled[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(titled[0])));
        to_screen("[info] " + titled + " metadata is already present");
        return Value("exists");
    }
    to_screen("[info] Writing " + label + " metadata as JSON to: " + infofn);
    try {
        if (!write_json_file(sanitize_info(ie_result, param_bool("clean_infojson", true)), infofn)) {
            throw std::runtime_error("write failed");
        }
        return Value(true);
    } catch (const std::exception&) {
        report_error("Cannot write " + label + " metadata to JSON file " + infofn);
        return Value();
    }
}

std::optional<bool> YoutubeDL::write_description(const std::string& label, const Value& ie_result,
                                                 const std::string& descfn) {
    if (!param_bool("writedescription", false)) return false;
    if (descfn.empty()) {
        write_debug("Skipping writing " + label + " description");
        return false;
    }
    if (!ensure_dir_exists(descfn)) return std::nullopt;
    if (!param_bool("overwrites", true) && fs::exists(descfn)) {
        std::string titled = label;
        if (!titled.empty()) titled[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(titled[0])));
        to_screen("[info] " + titled + " description is already present");
    } else if (!ie_result.find("description") || ie_result.find("description")->is_null()) {
        to_screen("[info] There's no " + label + " description to write");
        return false;
    } else {
        try {
            to_screen("[info] Writing " + label + " description to: " + descfn);
            if (!write_file_text(descfn, get_str(ie_result, "description").value_or(""))) {
                throw std::runtime_error("write failed");
            }
        } catch (const std::exception&) {
            report_error("Cannot write " + label + " description file " + descfn);
            return std::nullopt;
        }
    }
    return true;
}

std::optional<std::vector<std::pair<std::string, std::string>>> YoutubeDL::write_subtitles(
    Value& info_dict, const std::string& filename) {
    std::vector<std::pair<std::string, std::string>> ret;
    const Value* subtitles = info_dict.find("requested_subtitles");
    if (!param_bool("writesubtitles", false) && !param_bool("writeautomaticsub", false)) {
        return ret;
    }
    if (!subtitles || !subtitles->is_object() || subtitles->as_object().empty()) {
        to_screen("[info] There are no subtitles for the requested languages");
        return ret;
    }
    std::string sub_filename_base = prepare_filename(info_dict, "subtitle");
    if (sub_filename_base.empty()) {
        to_screen("[info] Skipping writing video subtitles");
        return ret;
    }
    for (const auto& [sub_lang, sub_info_v] : subtitles->as_object()) {
        Value sub_info = sub_info_v;
        std::string sub_format = get_str(sub_info, "ext").value_or("");
        std::string sub_filename = subtitles_filename(filename, sub_lang, sub_format,
                                                      get_str(info_dict, "ext"));
        std::string sub_filename_final = subtitles_filename(sub_filename_base, sub_lang, sub_format,
                                                            get_str(info_dict, "ext"));
        auto existing_sub = existing_file({sub_filename_final, sub_filename});
        if (existing_sub) {
            to_screen("[info] Video subtitle " + sub_lang + "." + sub_format + " is already present");
            sub_info.set("filepath", Value(*existing_sub));
            ret.emplace_back(*existing_sub, sub_filename_final);
            continue;
        }
        to_screen("[info] Writing video subtitles to: " + sub_filename);
        if (const Value* data = sub_info.find("data")) {
            if (data->is_string()) {
                try {
                    if (!write_file_text(sub_filename, data->as_string())) {
                        throw std::runtime_error("write failed");
                    }
                    sub_info.set("filepath", Value(sub_filename));
                    ret.emplace_back(sub_filename, sub_filename_final);
                    continue;
                } catch (const std::exception&) {
                    report_error("Cannot write video subtitles file " + sub_filename);
                    return std::nullopt;
                }
            }
        }
        try {
            Value sub_copy = sub_info.shallow_copy();
            if (!sub_copy.contains("http_headers")) {
                if (const Value* h = info_dict.find("http_headers")) sub_copy.set("http_headers", *h);
            }
            dl(sub_filename, sub_copy, true);
            sub_info.set("filepath", Value(sub_filename));
            ret.emplace_back(sub_filename, sub_filename_final);
        } catch (const std::exception& err) {
            std::string msg = "Unable to download video subtitles for '" + sub_lang + "': " + err.what();
            bool ignoreerrors = param_bool("ignoreerrors", false);
            const Value* ie_param = params.find("ignoreerrors");
            bool ignore_true = ie_param && ie_param->is_bool() && ie_param->as_bool();
            if (!ignore_true) {
                if (!ignoreerrors) report_error(msg);
                throw DownloadError(msg);
            }
            report_warning(msg);
        }
    }
    return ret;
}

std::optional<std::vector<std::pair<std::string, std::string>>> YoutubeDL::write_thumbnails(
    const std::string& label, Value& info_dict, const std::string& filename,
    const std::optional<std::string>& thumb_filename_base) {
    std::vector<std::pair<std::string, std::string>> ret;
    bool write_all = param_bool("write_all_thumbnails", false);
    const Value* thumbnails_v = info_dict.find("thumbnails");
    std::vector<Value> thumbnails;
    if ((write_all || param_bool("writethumbnail", false)) && thumbnails_v && thumbnails_v->is_array()) {
        thumbnails = thumbnails_v->as_array();
    }
    if (thumbnails.empty() && (write_all || param_bool("writethumbnail", false))) {
        to_screen("[info] There are no " + label + " thumbnails to download");
        return ret;
    }
    bool multiple = write_all && thumbnails.size() > 1;
    std::string base = thumb_filename_base.value_or(filename);
    if (!thumbnails.empty() && base.empty()) {
        write_debug("Skipping writing " + label + " thumbnail");
        return ret;
    }
    if (!thumbnails.empty() && !ensure_dir_exists(filename)) return std::nullopt;

    // Operate on a copy of the thumbnails list (Python pops failures).
    Value thumbs_value = info_dict.find("thumbnails") ? *info_dict.find("thumbnails") : Value::array({});
    for (size_t ridx = thumbnails.size(); ridx-- > 0;) {
        Value t = thumbnails[ridx];
        std::string thumb_ext = get_str(t, "ext").value_or(determine_ext(get_str(t, "url").value_or(""), "jpg").value_or("jpg"));
        if (multiple) thumb_ext = get_str(t, "id").value_or("") + "." + thumb_ext;
        std::string thumb_display_id = label + " thumbnail " + get_str(t, "id").value_or("");
        std::string thumb_filename = replace_extension(filename, thumb_ext, get_str(info_dict, "ext"));
        std::string thumb_filename_final = replace_extension(base, thumb_ext, get_str(info_dict, "ext"));
        auto existing_thumb = existing_file({thumb_filename_final, thumb_filename});
        if (existing_thumb) {
            std::string label_cap = multiple ? thumb_display_id : label + " thumbnail";
            if (!label_cap.empty()) label_cap[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(label_cap[0])));
            to_screen("[info] " + label_cap + " is already present");
            t.set("filepath", Value(*existing_thumb));
            ret.emplace_back(*existing_thumb, thumb_filename_final);
        } else {
            to_screen("[info] Downloading " + thumb_display_id + " ...");
            try {
                HTTPHeaderDict hdrs;
                if (const Value* h = t.find("http_headers")) {
                    if (h->is_object()) {
                        for (const auto& [k, v] : h->as_object()) {
                            if (v.is_string()) hdrs.set(k, v.as_string());
                        }
                    }
                }
                auto res = urlopen(get_str(t, "url").value_or(""), "GET", hdrs);
                if (!res) throw DownloadError("thumbnail download failed");
                if (res->status == 404) {
                    std::string titled = thumb_display_id;
                    if (!titled.empty()) titled[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(titled[0])));
                    to_screen("[info] " + titled + " does not exist");
                    if (thumbs_value.is_array() && ridx < thumbs_value.as_array().size()) {
                        thumbs_value.as_array().erase(thumbs_value.as_array().begin() + static_cast<long>(ridx));
                    }
                } else {
                    to_screen("[info] Writing " + thumb_display_id + " to: " + thumb_filename);
                    if (!write_file_text(thumb_filename, res->body)) {
                        throw std::runtime_error("write failed");
                    }
                    ret.emplace_back(thumb_filename, thumb_filename_final);
                    t.set("filepath", Value(thumb_filename));
                }
            } catch (const RequestError& err) {
                report_warning("Unable to download " + thumb_display_id + ": " + err.what());
                if (thumbs_value.is_array() && ridx < thumbs_value.as_array().size()) {
                    thumbs_value.as_array().erase(thumbs_value.as_array().begin() + static_cast<long>(ridx));
                }
            } catch (const DownloadError& err) {
                report_warning("Unable to download " + thumb_display_id + ": " + err.what());
                if (thumbs_value.is_array() && ridx < thumbs_value.as_array().size()) {
                    thumbs_value.as_array().erase(thumbs_value.as_array().begin() + static_cast<long>(ridx));
                }
            }
        }
        if (!ret.empty() && !write_all) break;
    }
    if (thumbs_value.is_array()) info_dict.set("thumbnails", thumbs_value);
    return ret;
}


namespace {
std::string now_ymd_hm() {
    std::time_t t = static_cast<std::time_t>(now_seconds());
    std::tm tmv{};
    localtime_r(&t, &tmv);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M", &tmv);
    return buf;
}
}  // namespace

Value YoutubeDL::process_video_result(Value info_dict, bool download) {
    ++num_videos_;
    if (!info_dict.contains("id")) {
        throw ExtractorError("Missing \"id\" field in extractor result",
                             false, "", std::nullopt, get_str(info_dict, "extractor").value_or(""));
    }
    if (!get_str(info_dict, "id") || get_str(info_dict, "id")->empty()) {
        throw ExtractorError("Extractor failed to obtain \"id\"",
                             false, "", std::nullopt, get_str(info_dict, "extractor").value_or(""));
    }
    auto report_force_conversion = [this](const std::string& field, const std::string& field_not,
                                          const std::string& conversion) {
        report_warning("\"" + field + "\" field is not " + field_not + " - forcing " + conversion +
                       " conversion, there is an error in extractor");
    };
    auto sanitize_string_field = [&](Value& info, const std::string& field) {
        const Value* v = info.find(field);
        if (!v || v->is_null() || v->is_string()) return;
        report_force_conversion(field, "a string", "string");
        info.set(field, Value(v->dump()));
    };
    static const std::set<std::string> kNumericFields = {
        "width", "height", "asr", "audio_channels", "fps", "tbr", "abr", "vbr",
        "filesize", "filesize_approx", "timestamp", "release_timestamp", "available_at",
        "duration", "view_count", "like_count", "dislike_count", "repost_count", "save_count",
        "average_rating", "comment_count", "age_limit", "start_time", "end_time",
        "chapter_number", "season_number", "episode_number", "track_number", "disc_number",
        "release_year",
    };
    auto sanitize_numeric_fields = [&](Value& info) {
        for (const auto& field : kNumericFields) {
            const Value* v = info.find(field);
            if (!v || v->is_null() || v->is_number()) continue;
            report_force_conversion(field, "numeric", "int");
            auto n = int_or_none(*v);
            info.set(field, n ? Value(*n) : Value());
        }
    };

    sanitize_string_field(info_dict, "id");
    sanitize_numeric_fields(info_dict);
    auto section_end = get_num(info_dict, "section_end");
    auto section_start = get_num(info_dict, "section_start");
    if (section_end && section_start) {
        info_dict.set("duration", Value(std::round((*section_end - *section_start) * 1000.0) / 1000.0));
    }
    auto duration = get_num(info_dict, "duration");
    if (duration && *duration <= 0) {
        info_dict.erase("duration");
        report_warning("\"duration\" field is negative, there is an error in extractor");
    }

    Value chapters_v = info_dict.find("chapters") ? *info_dict.find("chapters") : Value::array({});
    if (chapters_v.is_array() && !chapters_v.as_array().empty()) {
        auto& chapters = chapters_v.as_array();
        if (get_num(chapters[0], "start_time")) {
            chapters.insert(chapters.begin(), Value::object({{"start_time", Value(0)}}));
        }
        Value dummy = Value::object({{"end_time", Value(0)},
                                     {"start_time", info_dict.find("duration") ? *info_dict.find("duration") : Value()}});
        // zip((dummy, *chapters), chapters, (*chapters[1:], dummy))
        for (size_t i = 0; i < chapters.size(); ++i) {
            Value& current = chapters[i];
            Value prev = (i == 0) ? dummy : chapters[i - 1];
            Value next = (i + 1 < chapters.size()) ? chapters[i + 1] : dummy;
            if (!current.find("start_time") || current.find("start_time")->is_null()) {
                if (prev.find("end_time")) current.set("start_time", *prev.find("end_time"));
            }
            bool no_end = !current.find("end_time") || current.find("end_time")->is_null() ||
                          (current.find("end_time")->is_number() && current.find("end_time")->as_number() == 0);
            if (no_end && next.find("start_time")) {
                current.set("end_time", *next.find("start_time"));
            }
            if (!get_str(current, "title")) {
                current.set("title", Value("<Untitled Chapter " + std::to_string(i + 1) + ">"));
            }
        }
        info_dict.set("chapters", chapters_v);
    }

    if (!info_dict.contains("playlist")) {
        info_dict.set("playlist", Value());
        info_dict.set("playlist_index", Value());
    }
    sanitize_thumbnails(info_dict);
    if (auto thumb = get_str(info_dict, "thumbnail")) {
        auto s = sanitize_url(*thumb);
        info_dict.set("thumbnail", Value(s.value_or(*thumb)));
    } else if (const Value* thumbs = info_dict.find("thumbnails")) {
        if (thumbs->is_array() && !thumbs->as_array().empty()) {
            info_dict.set("thumbnail", Value(get_str(thumbs->as_array().back(), "url").value_or("")));
        }
    }
    if (!info_dict.contains("display_id") && info_dict.contains("id")) {
        info_dict.set("display_id", *info_dict.find("id"));
    }
    fill_common_fields(info_dict);

    for (const char* cc_kind : {"subtitles", "automatic_captions"}) {
        Value* cc = info_dict.find(cc_kind);
        if (cc && cc->is_object()) {
            for (auto& [lang, formats] : cc->as_object()) {
                (void)lang;
                if (!formats.is_array()) continue;
                for (auto& sf : formats.as_array()) {
                    if (auto u = get_str(sf, "url")) {
                        auto s = sanitize_url(*u);
                        sf.set("url", Value(s.value_or(*u)));
                    }
                    if (!sf.find("ext") || sf.find("ext")->is_null()) {
                        auto ext = determine_ext(get_str(sf, "url").value_or(""));
                        std::string e = ext.value_or("unknown_video");
                        for (auto& c : e) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                        sf.set("ext", Value(e));
                    }
                }
            }
        }
    }
    Value automatic_captions = info_dict.find("automatic_captions") ? *info_dict.find("automatic_captions") : Value();
    Value subtitles = info_dict.find("subtitles") ? *info_dict.find("subtitles") : Value();
    info_dict.set("requested_subtitles",
                  process_subtitles(get_str(info_dict, "id").value_or(""), subtitles, automatic_captions));

    Value formats_v = get_formats(info_dict);
    bool formats_is_self = !info_dict.find("formats") || info_dict.find("formats")->is_null();
    std::vector<Value>& formats = formats_v.as_array();
    std::optional<std::vector<std::string>> field_preference;
    if (!formats.empty()) {
        Value* first = &formats[0];
        if (const Value* sf = first->find("__sort_fields")) {
            if (sf->is_array()) {
                std::vector<std::string> fields;
                for (const auto& e : sf->as_array()) {
                    if (e.is_string()) fields.push_back(e.as_string());
                }
                field_preference = fields;
            }
            first->erase("__sort_fields");
        }
    }
    if (field_preference) {
        Value arr = Value::array({});
        for (const auto& f : *field_preference) arr.as_array().push_back(Value(f));
        info_dict.set("_format_sort_fields", arr);
    }

    bool has_drm = false;
    for (const auto& f : formats) {
        auto hd = get_str(f, "has_drm");
        if (hd && *hd != "maybe") {
            const Value* v = f.find("has_drm");
            if (v && v->truthy()) has_drm = true;
        }
    }
    info_dict.set("_has_drm", has_drm ? Value(true) : Value());
    if (!param_bool("allow_unplayable_formats", false)) {
        std::vector<Value> kept;
        for (const auto& f : formats) {
            auto hd = get_str(f, "has_drm");
            if (!hd || *hd == "maybe") kept.push_back(f);
            else {
                const Value* v = f.find("has_drm");
                if (!v || !v->truthy()) kept.push_back(f);
            }
        }
        formats = kept;
    }
    if (!formats.empty()) {
        bool all_images = true;
        for (const auto& f : formats) {
            if (!(get_str(f, "acodec") == "none" && get_str(f, "vcodec") == "none")) {
                all_images = false;
                break;
            }
        }
        if (all_images) {
            std::string msg = (has_drm ? "This video is DRM protected and " : std::string("")) +
                              "only images are available for download. Use --list-formats to see them";
            if (!msg.empty()) msg[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(msg[0])));
            report_warning(msg);
        }
    }

    bool is_live = get_bool_v(info_dict, "is_live", false);
    bool get_from_start = !is_live || param_bool("live_from_start", false);
    if (!get_from_start) {
        std::string title = get_str(info_dict, "title").value_or("");
        info_dict.set("title", Value(title + " " + now_ymd_hm()));
    }
    if (is_live && !formats.empty()) {
        std::vector<Value> kept;
        for (const auto& f : formats) {
            if (get_bool_v(f, "is_from_start", false) == get_from_start) kept.push_back(f);
        }
        formats = kept;
        if (get_from_start && formats.empty()) {
            raise_no_formats(info_dict, false,
                             std::string("--live-from-start is passed, but there are no formats that can be downloaded from the start. "
                                         "If you want to download from the current time, use --no-live-from-start"));
        }
    }

    {
        std::vector<Value> wellformed;
        for (auto& f : formats) {
            const Value* url = f.find("url");
            if (!url || url->is_null() || (url->is_string() && url->as_string().empty())) {
                report_warning("\"url\" field is missing or empty - skipping format, "
                               "there is an error in extractor");
                continue;
            }
            wellformed.push_back(f);
        }
        formats = wellformed;
    }
    if (formats.empty()) {
        raise_no_formats(info_dict);
    }

    for (auto& fmt : formats) {
        sanitize_string_field(fmt, "format_id");
        sanitize_numeric_fields(fmt);
        if (auto u = get_str(fmt, "url")) {
            auto s = sanitize_url(*u);
            fmt.set("url", Value(s.value_or(*u)));
        }
        FormatSorter::fill_sorting_fields(fmt);
        std::string ext = get_str(fmt, "ext").value_or("");
        if (ext == "aac" || ext == "opus" || ext == "mp3" || ext == "flac" || ext == "vorbis") {
            if (!fmt.find("acodec") || fmt.find("acodec")->is_null()) {
                fmt.set("acodec", Value(ext));
            }
        }
        if (!fmt.find("resolution") || fmt.find("resolution")->is_null()) {
            auto r = format_resolution(fmt, std::nullopt);
            fmt.set("resolution", r ? Value(*r) : Value());
        }
        if ((!fmt.find("dynamic_range") || fmt.find("dynamic_range")->is_null()) &&
            get_str(fmt, "vcodec") != "none") {
            fmt.set("dynamic_range", Value("SDR"));
        }
        if (!fmt.find("aspect_ratio") || fmt.find("aspect_ratio")->is_null()) {
            auto w = get_num(fmt, "width"), h = get_num(fmt, "height");
            if (w && h && *h != 0) {
                fmt.set("aspect_ratio", Value(std::round((*w / *h) * 100.0) / 100.0));
            }
        }
        bool manifest_approx = has_compat_opt("manifest-filesize-approx") || !fmt.find("manifest_url");
        if (manifest_approx && !get_num(fmt, "filesize") && !get_num(fmt, "filesize_approx")) {
            auto fsa = filesize_from_tbr(get_num(fmt, "tbr"), get_num(info_dict, "duration"));
            if (fsa) fmt.set("filesize_approx", Value(*fsa));
        }
        Value merged = info_dict.shallow_copy();
        update_from(merged, fmt);
        auto hdrs = calc_headers(merged, true);
        if (merged.find("cookies")) fmt.set("cookies", *merged.find("cookies"));
        Value hdr_obj = Value::object({});
        for (const auto& [k, v] : hdrs.items()) hdr_obj.set(k, Value(v));
        fmt.set("http_headers", hdr_obj);
    }
    if (Value* hh = info_dict.find("http_headers")) {
        if (hh->is_object()) {
            std::vector<std::string> to_erase;
            for (const auto& [k, v] : hh->as_object()) {
                (void)v;
                if (lower_str(k) == "cookie") to_erase.push_back(k);
            }
            for (const auto& k : to_erase) hh->erase(k);
        }
    }
    info_dict.erase("__x_forwarded_for_ip");

    {
        Value tmp = Value::object({
            {"formats", formats_v},
            {"_format_sort_fields", info_dict.find("_format_sort_fields")
                                     ? *info_dict.find("_format_sort_fields")
                                     : Value()},
        });
        sort_formats(tmp);
    }

    {
        std::map<std::string, std::vector<size_t>> by_id;
        for (size_t i = 0; i < formats.size(); ++i) {
            Value& fmt = formats[i];
            if (!fmt.find("format_id") || fmt.find("format_id")->is_null() ||
                (fmt.find("format_id")->is_string() && fmt.find("format_id")->as_string().empty())) {
                fmt.set("format_id", Value(std::to_string(i)));
            } else {
                fmt.set("format_id", Value(sanitize_format_id(get_str(fmt, "format_id").value_or(""))));
            }
            by_id[get_str(fmt, "format_id").value_or("")].push_back(i);
        }
        std::set<std::string> common_exts;
        for (const auto& e : format_selection_audio_exts_) common_exts.insert(e);
        for (const auto& e : format_selection_video_exts_) common_exts.insert(e);
        for (const auto& e : format_selection_storyboard_exts_) common_exts.insert(e);
        for (const auto& [format_id, indices] : by_id) {
            bool ambiguous = indices.size() > 1;
            for (size_t j = 0; j < indices.size(); ++j) {
                Value& fmt = formats[indices[j]];
                if (ambiguous) {
                    fmt.set("format_id", Value(format_id + "-" + std::to_string(j)));
                }
                std::string fid = get_str(fmt, "format_id").value_or("");
                std::string fext = get_str(fmt, "ext").value_or("");
                if (fid != fext && common_exts.count(fid)) {
                    fmt.set("format_id", Value("f" + fid));
                    fid = "f" + fid;
                }
                if (!fmt.find("format") || fmt.find("format")->is_null()) {
                    std::string res = format_resolution(fmt).value_or("unknown");
                    std::string note = format_field(fmt, Value("format_note"), " (%s)");
                    fmt.set("format", Value(fid + " - " + res + note));
                }
            }
        }
    }

    if (param_bool("check_formats", false)) {
        std::vector<Value> rev = formats;
        std::reverse(rev.begin(), rev.end());
        auto checked = check_formats(rev, false);
        std::reverse(checked.begin(), checked.end());
        formats = checked;
    }

    if (formats.empty() || !formats_is_self) {
        info_dict.set("formats", formats_v);
    }

    auto [pre_info, pre_files] = pre_process(info_dict);
    (void)pre_files;
    info_dict = pre_info;
    if (match_entry(info_dict, true) != std::nullopt) {
        return info_dict;
    }
    post_extract(info_dict);
    auto [after_info, after_files] = pre_process(info_dict, "after_filter");
    (void)after_files;
    info_dict = after_info;

    formats_v = get_formats(info_dict);
    std::vector<Value>& formats2 = formats_v.as_array();

    bool list_only = get_str(params, "simulate") == "list_only";
    BuiltFormatSelector bfs = get_format_selector();
    bool interactive = !list_only && bfs.interactive;
    if (param_bool("list_thumbnails", false)) list_thumbnails(info_dict);
    if (param_bool("listsubtitles", false)) {
        if (info_dict.contains("automatic_captions")) {
            list_subtitles(get_str(info_dict, "id").value_or(""), automatic_captions,
                           "automatic captions");
        }
        list_subtitles(get_str(info_dict, "id").value_or(""), subtitles, "subtitles");
    }
    if (param_bool("listformats", false) || interactive) list_formats(info_dict);
    if (list_only) {
        forced_printings(info_dict);
        return info_dict;
    }

    std::optional<FormatSelectorFn> format_selector = bfs.fn;
    std::vector<Value> formats_to_download;
    while (true) {
        if (interactive) {
            if (formats2.empty()) {
                formats_to_download.clear();
                break;
            }
            to_screen("\nEnter format selector (Press ENTER for default, or Ctrl+C to quit): ", true);
            std::string req = input_fn_ ? input_fn_() : [] {
                std::string line;
                std::getline(std::cin, line);
                return line;
            }();
            try {
                format_selector = req.empty() ? std::nullopt
                                              : std::optional<FormatSelectorFn>(build_format_selector(req));
            } catch (const std::invalid_argument& err) {
                report_error(err.what(), false);
                continue;
            }
        }
        if (!format_selector) {
            std::string req_format = default_format_spec(info_dict);
            write_debug("Default format spec: " + req_format);
            format_selector = build_format_selector(req_format);
        }
        formats_to_download = select_formats(formats2, *format_selector);
        if (interactive && formats_to_download.empty()) {
            report_error("Requested format is not available", false);
            continue;
        }
        break;
    }

    if (formats_to_download.empty()) {
        if (!param_bool("ignore_no_formats_error", false)) {
            throw ExtractorError("Requested format is not available. Use --list-formats for a list of available formats",
                                 true, "", get_str(info_dict, "id"), get_str(info_dict, "extractor").value_or(""));
        }
        report_warning("Requested format is not available");
        formats_to_download = {Value::object({})};
    }

    std::vector<Value> requested_ranges = {Value::object({})};
    if (download_ranges_fn_) requested_ranges = download_ranges_fn_(info_dict);
    Value best_format = formats_to_download.back();
    std::vector<Value> downloaded_formats;
    if (download) {
        if (!best_format.is_null() && !requested_ranges.empty()) {
            std::string ids;
            for (size_t i = 0; i < formats_to_download.size(); ++i) {
                if (i) ids += ", ";
                ids += get_str(formats_to_download[i], "format_id").value_or("");
            }
            to_screen("[info] " + get_str(info_dict, "id").value_or("") + ": Downloading " +
                      std::to_string(formats_to_download.size()) + " format(s): " + ids);
            bool default_range = requested_ranges.size() == 1 && requested_ranges[0].is_object() &&
                                 requested_ranges[0].as_object().empty();
            if (!default_range) {
                std::string ranges;
                for (size_t i = 0; i < requested_ranges.size(); ++i) {
                    if (i) ranges += ", ";
                    char buf[64];
                    std::snprintf(buf, sizeof(buf), "%.1f-%.1f",
                                  get_num(requested_ranges[i], "start_time").value_or(0),
                                  get_num(requested_ranges[i], "end_time").value_or(0));
                    ranges += buf;
                }
                to_screen("[info] " + get_str(info_dict, "id").value_or("") + ": Downloading " +
                          std::to_string(requested_ranges.size()) + " time ranges: " + ranges);
            }
        }
        bool max_downloads_reached = false;
        for (const auto& fmt : formats_to_download) {
            for (const auto& chapter : requested_ranges) {
                Value new_info = copy_infodict(info_dict);
                update_from(new_info, fmt);
                double offset = get_num(info_dict, "section_start").value_or(0);
                double duration_v = get_num(info_dict, "duration").value_or(std::numeric_limits<double>::infinity());
                double chapter_end = get_num(chapter, "end_time").value_or(duration_v);
                double end_time = offset + std::min(chapter_end, duration_v);
                std::optional<double> end_opt = end_time;
                if (end_time == std::numeric_limits<double>::infinity() ||
                    end_time > offset + duration_v + 1) {
                    end_opt = std::nullopt;
                }
                bool has_chapter = chapter.is_object() && !chapter.as_object().empty();
                if (has_chapter || offset != 0) {
                    new_info.set("section_start", Value(offset + get_num(chapter, "start_time").value_or(0)));
                    new_info.set("section_end", end_opt ? Value(*end_opt) : Value());
                    if (chapter.find("title")) new_info.set("section_title", *chapter.find("title"));
                    if (chapter.find("index")) new_info.set("section_number", *chapter.find("index"));
                }
                downloaded_formats.push_back(new_info);
                try {
                    process_info(new_info);
                } catch (const MaxDownloadsReached&) {
                    max_downloads_reached = true;
                }
                raise_pending_errors(new_info);
                std::vector<std::string> to_remove;
                if (new_info.is_object()) {
                    for (const auto& [k, v] : new_info.as_object()) {
                        const Value* orig = info_dict.find(k);
                        if (orig && *orig == v) to_remove.push_back(k);
                    }
                }
                for (const auto& k : to_remove) new_info.erase(k);
                // Keep the stored copy in sync (process_info may have replaced it).
                downloaded_formats.back() = new_info;
                if (max_downloads_reached) break;
            }
            if (max_downloads_reached) break;
        }
        std::set<std::string> write_archive;
        for (const auto& f : downloaded_formats) {
            const Value* v = f.find("__write_download_archive");
            if (!v || v->is_null()) write_archive.insert("false");
            else if (v->is_bool()) write_archive.insert(v->as_bool() ? "true" : "false");
            else if (v->is_string()) write_archive.insert(v->as_string());
        }
        if (write_archive.count("true") && !write_archive.count("false")) {
            record_download_archive(info_dict);
        }
        Value req_dl = Value::array({});
        for (const auto& f : downloaded_formats) req_dl.as_array().push_back(f);
        info_dict.set("requested_downloads", req_dl);
        info_dict = run_all_pps("after_video", info_dict);
        if (max_downloads_reached) throw MaxDownloadsReached();
    }

    update_from(info_dict, best_format);
    return info_dict;
}

}  // namespace ytdlp
