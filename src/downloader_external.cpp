// External downloaders implementation (part 1: base + curl/axel/wget).
// Port of yt_dlp/downloader/external.py (593 lines).

#include "downloader_external.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>

#include "utils_misc.hpp"
#include "utils_str.hpp"
#include "utils_url.hpp"

namespace ytdlp {
namespace fs = std::filesystem;

namespace {

std::vector<std::string>& operator+=(std::vector<std::string>& v,
                                     std::initializer_list<std::string> items) {
    v.insert(v.end(), items);
    return v;
}

// Header values are strings in practice; stringify anything else.
std::string header_value_str(const Value& v) {
    if (v.is_string()) return v.as_string();
    if (v.is_number()) {
        double d = v.as_number();
        if (d == (long long)d) return std::to_string((long long)d);
        return std::to_string(d);
    }
    return v.dump();
}

std::vector<std::string> split_char_local(const std::string& s, char c) {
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

bool in_list(const std::string& s, const std::vector<std::string>& list) {
    return std::find(list.begin(), list.end(), s) != list.end();
}

std::string lower_str_local(std::string s) {
    for (auto& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

std::string trim_local(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

// tempfile.NamedTemporaryFile(suffix='.cookies', delete=False).
std::string make_temp_cookies_file() {
    fs::path dir = fs::temp_directory_path();
    for (int i = 0; i < 100; ++i) {
        auto now = std::chrono::steady_clock::now().time_since_epoch().count();
        fs::path p = dir / ("ytdlp_cookies_" + std::to_string(now) + "_" + std::to_string(i) +
                            ".cookies");
        std::error_code ec;
        if (!fs::exists(p, ec)) {
            std::ofstream out(p, std::ios::binary);
            if (out) return p.string();
        }
    }
    throw std::runtime_error("cannot create temporary cookies file");
}

Fragment fragment_from_value(const Value& v, long long frag_index) {
    Fragment f;
    f.frag_index = frag_index;
    f.url = v.get_string("url");
    if (const Value* di = v.find("decrypt_info")) f.decrypt_info = *di;
    if (const Value* ms = v.find("media_sequence")) {
        f.media_sequence = (long long)ms->as_number();
    }
    if (const Value* idx = v.find("index")) f.index = (long long)idx->as_number();
    return f;
}

}  // namespace

ExternalFD::ExternalFD(YdlHooks hooks, Value params, UrlOpener urlopen, ProcessRunner runner,
                       std::shared_ptr<YoutubeDLCookieJar> cookiejar, std::string exe_name)
    : FragmentFD(std::move(hooks), std::move(params), std::move(urlopen)),
      runner_(runner ? std::move(runner) : default_process_runner()),
      cookiejar_(std::move(cookiejar)),
      exe_name_(std::move(exe_name)) {}

std::string ExternalFD::get_basename() const { return "external"; }

std::vector<std::string> ExternalFD::supported_protocols() const {
    return {"http", "https", "ftp", "ftps"};
}

bool ExternalFD::available_for(const std::string& exe, const std::string& opt,
                               const ProcessRunner& runner) {
    if (!runner) return false;
    ProcessResult r = runner({exe, opt}, ProcessOptions{});
    return r.returncode != -1;
}

bool ExternalFD::available() const {
    std::string path = check_executable(exe_name(), {available_opt()});
    if (path.empty()) return false;
    exe_path_ = path;
    return true;
}

bool ExternalFD::supports(const Value& info_dict) const {
    if (info_dict.get_bool("to_stdout") && !supported_features().to_stdout) return false;
    std::string protocol = info_dict.get_string("protocol");
    if (protocol.find('+') != std::string::npos && !supported_features().multiple_formats) {
        return false;
    }
    // traverse_obj(info_dict, ('hls_aes', ...), 'extra_param_to_segment_url',
    // 'extra_param_to_key_url'): any of these present.
    const Value* hls_aes = info_dict.find("hls_aes");
    if (hls_aes && hls_aes->truthy()) return false;
    const Value* eps = info_dict.find("extra_param_to_segment_url");
    if (eps && eps->truthy()) return false;
    const Value* epk = info_dict.find("extra_param_to_key_url");
    if (epk && epk->truthy()) return false;
    std::vector<std::string> protos = split_char_local(protocol, '+');
    std::vector<std::string> supported = supported_protocols();
    for (const auto& p : protos) {
        if (!in_list(p, supported)) return false;
    }
    return true;
}

bool ExternalFD::can_download(const Value& info_dict) const {
    return available() && supports(info_dict);
}

bool ExternalFD::real_download(const std::string& filename, const Value& info_dict) {
    report_destination(filename);
    std::string tmpfilename = temp_name(filename);
    cookies_tempfile_.clear();

    auto start = std::chrono::steady_clock::now();
    int retval = call_downloader(tmpfilename, info_dict);
    if (!cookies_tempfile_.empty()) {
        try_remove(cookies_tempfile_);
        cookies_tempfile_.clear();
    }

    if (retval == 0) {
        double elapsed =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        Value status = Value::object({
            {"filename", Value(filename)},
            {"status", Value("finished")},
            {"elapsed", Value(elapsed)},
        });
        if (filename != "-") {
            std::error_code ec;
            auto fsize = fs::file_size(tmpfilename, ec);
            if (!ec) {
                try_rename(tmpfilename, filename);
                status.set("downloaded_bytes", Value((double)fsize));
                status.set("total_bytes", Value((double)fsize));
            }
        }
        hook_progress(status, info_dict);
        return true;
    }
    hooks_.to_stderr("\n");
    report_error(get_basename() + " exited with code " + std::to_string(retval));
    return false;
}

int ExternalFD::call_downloader(const std::string& tmpfilename, const Value& info_dict) {
    std::vector<std::string> cmd = make_cmd(tmpfilename, info_dict);
    debug_cmd(cmd);

    const Value* fragments = info_dict.find("fragments");
    if (!fragments || !fragments->is_array()) {
        ProcessResult r = call_process(cmd, info_dict);
        if (r.returncode && !r.stderr_text.empty()) hooks_.to_stderr(r.stderr_text);
        return r.returncode;
    }

    bool skip_unavailable = param_bool("skip_unavailable_fragments", true);
    int fragment_retries = (int)param_number("fragment_retries", 10);
    RetryManager retry_manager(fragment_retries,
                               [&](const std::string& err, int attempt, int retries) {
                                   report_retry(err, attempt, retries, std::nullopt,
                                                !skip_unavailable);
                               });
    bool had_error = false;
    while (retry_manager.next()) {
        ProcessResult r = call_process(cmd, info_dict);
        if (!r.returncode) break;
        if (!r.stderr_text.empty()) hooks_.to_stderr(r.stderr_text);
        retry_manager.set_error("external downloader exited with code " +
                                std::to_string(r.returncode));
        had_error = true;
    }
    if (!skip_unavailable && had_error) return -1;

    Decrypter decrypt_fragment = decrypter(info_dict);
    OpenedFile dest_opened = sanitize_open(tmpfilename, "wb");
    if (!dest_opened.file) {
        report_error("Unable to open " + tmpfilename);
        return -1;
    }
    const auto& frag_list = fragments->as_array();
    for (size_t frag_index = 0; frag_index < frag_list.size(); ++frag_index) {
        std::string fragment_filename = tmpfilename + "-Frag" + std::to_string(frag_index);
        OpenedFile src_opened = sanitize_open(fragment_filename, "rb");
        if (!src_opened.file) {
            if (skip_unavailable && frag_index > 1) {
                report_skip_fragment((long long)frag_index, "fragment file missing");
                continue;
            }
            report_error("Unable to open fragment " + std::to_string(frag_index));
            return -1;
        }
        std::vector<uint8_t> data = src_opened.file->read_all();
        src_opened.file->close();
        Fragment frag = fragment_from_value(frag_list[frag_index], (long long)frag_index);
        std::optional<std::vector<uint8_t>> out = decrypt_fragment(frag, data);
        if (out) {
            dest_opened.file->write(*out);
        }
        if (!param_bool("keep_fragments", false)) {
            try_remove(fragment_filename);
        }
    }
    dest_opened.file->close();
    try_remove(tmpfilename + ".frag.urls");
    return 0;
}

ProcessResult ExternalFD::call_process(const std::vector<std::string>& cmd,
                                       const Value& info_dict) {
    (void)info_dict;
    ProcessOptions opts;
    opts.capture_stderr = capture_stderr_;
    return runner_(cmd, opts);
}

std::string ExternalFD::write_cookies() {
    if (!cookiejar_) return "";
    if (!cookiejar_->filename()) {
        cookies_tempfile_ = make_temp_cookies_file();
        to_screen("[download] Writing temporary cookies file to \"" + cookies_tempfile_ + "\"");
    }
    // save(None) writes to the jar filename; save(temp) to the temp file.
    std::optional<std::string> target =
        cookies_tempfile_.empty() ? std::nullopt : std::optional<std::string>(cookies_tempfile_);
    cookiejar_->save(target, true, true);
    if (cookiejar_->filename()) return *cookiejar_->filename();
    return cookies_tempfile_;
}

std::vector<std::string> ExternalFD::option(const std::string& command_option,
                                            const std::string& param,
                                            const std::optional<std::string>& separator) const {
    return cli_option(params_, command_option, param, separator);
}

std::vector<std::string> ExternalFD::bool_option(
    const std::string& command_option, const std::string& param, const std::string& true_value,
    const std::string& false_value, const std::optional<std::string>& separator) const {
    return cli_bool_option(params_, command_option, param, true_value, false_value, separator);
}

std::vector<std::string> ExternalFD::valueless_option(const std::string& command_option,
                                                      const std::string& param,
                                                      const Value& expected_value) const {
    return cli_valueless_option(params_, command_option, param, expected_value);
}

std::vector<std::string> ExternalFD::configuration_args(
    const std::vector<std::string>& keys) const {
    // utils._configuration_args(basename, params['external_downloader_args'],
    // EXE_NAME, keys).
    std::string main_key = lower_str_local(get_basename());
    std::string exe = lower_str_local(exe_name());
    std::string root_key = main_key == exe ? exe : main_key + "+" + exe;
    std::vector<std::string> suffixes = keys.empty() ? std::vector<std::string>{""} : keys;
    std::vector<Value> ck;
    for (const auto& k : suffixes) ck.push_back(Value(root_key + k));
    bool use_compat = true;
    bool root_in = std::find(suffixes.begin(), suffixes.end(), "") != suffixes.end();
    if (root_in) {
        if (main_key != exe) {
            ck.push_back(Value::array({Value(main_key), Value(exe)}));
        }
        ck.push_back(Value("default"));
    } else {
        use_compat = false;
    }
    const Value* argdict = params_.find("external_downloader_args");
    Value ad = argdict ? *argdict : Value();
    return cli_configuration_args(ad, ck, {}, use_compat);
}

void ExternalFD::debug_cmd(const std::vector<std::string>& cmd) const {
    write_debug("External downloader command line: " + args_to_str(cmd));
}

std::optional<std::string> ExternalFD::cookie_header(const std::string& url) const {
    if (!cookiejar_) return std::nullopt;
    return cookiejar_->get_cookie_header(url);
}

std::vector<Cookie> ExternalFD::cookies_for_url(const std::string& url) const {
    if (!cookiejar_) return {};
    return cookiejar_->get_cookies_for_url(url);
}

// ---- CurlFD ----

const std::tuple<int, int> CurlFD::kMinVersionForStdinCookies = {7, 59};

CurlFD::CurlFD(YdlHooks hooks, Value params, UrlOpener urlopen, ProcessRunner runner,
               std::shared_ptr<YoutubeDLCookieJar> cookiejar)
    : ExternalFD(std::move(hooks), std::move(params), std::move(urlopen), std::move(runner),
                 std::move(cookiejar), "curl") {
    capture_stderr_ = false;  // curl writes the progress to stderr
}

bool CurlFD::available() const {
    std::string path = available_with_runner(runner_);
    if (path.empty()) return false;
    exe_path_ = path;
    return true;
}

std::string CurlFD::available_with_runner(const ProcessRunner& runner) const {
    std::string path = "curl";
    ProcessResult r = runner({path, "-V"}, ProcessOptions{});
    if (r.returncode == -1) return "";
    // `curl 7.81.0 (x86_64-...) ...` -- version is the 2nd word.
    std::string out = r.stdout_text + r.stderr_text;
    std::vector<std::string> words;
    for (const auto& w : split_char_local(out, ' ')) {
        if (!w.empty()) words.push_back(w);
    }
    if (words.size() < 2) return "";
    auto vt = version_tuple(words[1], true);
    int major = vt.size() > 0 ? vt[0] : 0;
    int minor = vt.size() > 1 ? vt[1] : 0;
    curl_version_ = {major, minor};
    return path;
}

std::vector<std::string> CurlFD::make_cmd(const std::string& tmpfilename,
                                          const Value& info_dict) {
    std::vector<std::string> cmd = {exe(), "--location", "-o", tmpfilename, "--compressed"};

    if (curl_version_ >= kMinVersionForStdinCookies) {
        cmd += {"--cookie", "-"};
    } else if (fs::is_symlink("/dev/fd/0")) {
        cmd += {"--cookie", "/dev/fd/0"};
    } else {
        std::string cookies_file = write_cookies();
        if (cookies_file.find('=') != std::string::npos) {
            throw DownloadError(
                "curl version too old or temp directory contains `=`; please use another "
                "downloader or update curl");
        }
        cmd += {"--cookie", cookies_file};
    }

    const Value* headers = info_dict.find("http_headers");
    if (headers && headers->is_object()) {
        for (const auto& kv : headers->as_object()) {
            cmd += {"--header", kv.first + ": " + header_value_str(kv.second)};
        }
    }

    auto cont = bool_option("--continue-at", "continuedl", "-", "0");
    cmd.insert(cmd.end(), cont.begin(), cont.end());
    auto silent = valueless_option("--silent", "noprogress");
    cmd.insert(cmd.end(), silent.begin(), silent.end());
    auto verbose = valueless_option("--verbose", "verbose");
    cmd.insert(cmd.end(), verbose.begin(), verbose.end());
    auto limit = option("--limit-rate", "ratelimit");
    cmd.insert(cmd.end(), limit.begin(), limit.end());
    std::vector<std::string> retry = option("--retry", "retries");
    if (retry.size() == 2) {
        if (retry[1] == "inf" || retry[1] == "infinite") retry[1] = "2147483647";
        cmd.insert(cmd.end(), retry.begin(), retry.end());
    }
    auto maxfs = option("--max-filesize", "max_filesize");
    cmd.insert(cmd.end(), maxfs.begin(), maxfs.end());
    auto iface = option("--interface", "source_address");
    cmd.insert(cmd.end(), iface.begin(), iface.end());
    auto proxy = option("--proxy", "proxy");
    cmd.insert(cmd.end(), proxy.begin(), proxy.end());
    auto insecure = valueless_option("--insecure", "nocheckcertificate");
    cmd.insert(cmd.end(), insecure.begin(), insecure.end());
    auto conf = configuration_args();
    cmd.insert(cmd.end(), conf.begin(), conf.end());
    cmd += {"--", info_dict.get_string("url")};
    return cmd;
}

ProcessResult CurlFD::call_process(const std::vector<std::string>& cmd, const Value& info_dict) {
    (void)info_dict;
    ProcessOptions opts;
    opts.capture_stderr = capture_stderr_;
    if (curl_version_ >= kMinVersionForStdinCookies || fs::is_symlink("/dev/fd/0")) {
        if (cookiejar_) {
            opts.stdin_data = cookiejar_->save_to_string(true, true);
        } else {
            opts.stdin_data = "";
        }
    }
    return runner_(cmd, opts);
}

// ---- AxelFD ----

std::vector<std::string> AxelFD::make_cmd(const std::string& tmpfilename,
                                          const Value& info_dict) {
    std::vector<std::string> cmd = {exe(), "-o", tmpfilename};
    const Value* headers = info_dict.find("http_headers");
    if (headers && headers->is_object()) {
        for (const auto& kv : headers->as_object()) {
            cmd += {"-H", kv.first + ": " + header_value_str(kv.second)};
        }
    }
    std::optional<std::string> ch = cookie_header(info_dict.get_string("url"));
    if (ch) {
        cmd += {"-H", "Cookie: " + *ch, "--max-redirect=0"};
    }
    auto conf = configuration_args();
    cmd.insert(cmd.end(), conf.begin(), conf.end());
    cmd += {"--", info_dict.get_string("url")};
    return cmd;
}

// ---- WgetFD ----

std::vector<std::string> WgetFD::make_cmd(const std::string& tmpfilename,
                                          const Value& info_dict) {
    std::vector<std::string> cmd = {exe(), "-O", tmpfilename, "-nv", "--compression=auto"};
    cmd += {"--load-cookies", write_cookies()};
    const Value* headers = info_dict.find("http_headers");
    if (headers && headers->is_object()) {
        for (const auto& kv : headers->as_object()) {
            cmd += {"--header", kv.first + ": " + header_value_str(kv.second)};
        }
    }
    auto limit = option("--limit-rate", "ratelimit");
    cmd.insert(cmd.end(), limit.begin(), limit.end());
    std::vector<std::string> retry = option("--tries", "retries");
    if (retry.size() == 2) {
        if (retry[1] == "inf" || retry[1] == "infinite") retry[1] = "0";
        cmd.insert(cmd.end(), retry.begin(), retry.end());
    }
    auto bind = option("--bind-address", "source_address");
    cmd.insert(cmd.end(), bind.begin(), bind.end());
    std::string proxy = params_.get_string("proxy");
    if (!proxy.empty()) {
        cmd += {"--execute", "http_proxy=" + proxy};
        cmd += {"--execute", "https_proxy=" + proxy};
    }
    auto insecure = valueless_option("--no-check-certificate", "nocheckcertificate");
    cmd.insert(cmd.end(), insecure.begin(), insecure.end());
    auto conf = configuration_args();
    cmd.insert(cmd.end(), conf.begin(), conf.end());
    cmd += {"--", info_dict.get_string("url")};
    return cmd;
}

// ---- Aria2cFD ----

std::string Aria2cFD::aria2c_filename(const std::string& fn) {
    if (fs::path(fn).is_absolute()) return fn;
    return "." + std::string(1, fs::path::preferred_separator) + fn;
}

std::vector<std::string> Aria2cFD::make_cmd(const std::string& tmpfilename,
                                            const Value& info_dict) {
    std::vector<std::string> cmd = {exe(), "--no-conf", "--auto-save-interval=10",
                                    "--console-log-level=warn", "--summary-interval=0",
                                    "--download-result=hide", "--http-accept-gzip=true",
                                    "--file-allocation=none", "-x16", "-j16", "-s16",
                                    "--min-split-size", "1M"};
    cmd += {"--load-cookies=" + write_cookies()};
    const Value* headers = info_dict.find("http_headers");
    if (headers && headers->is_object()) {
        for (const auto& kv : headers->as_object()) {
            cmd += {"--header", kv.first + ": " + header_value_str(kv.second)};
        }
    }
    auto limit = option("--max-overall-download-limit", "ratelimit");
    cmd.insert(cmd.end(), limit.begin(), limit.end());
    auto iface = option("--interface", "source_address");
    cmd.insert(cmd.end(), iface.begin(), iface.end());
    auto proxy = option("--all-proxy", "proxy");
    cmd.insert(cmd.end(), proxy.begin(), proxy.end());
    auto cert = bool_option("--check-certificate", "nocheckcertificate", "false", "true", "=");
    cmd.insert(cmd.end(), cert.begin(), cert.end());
    auto rtime = bool_option("--remote-time", "updatetime", "true", "false", "=");
    cmd.insert(cmd.end(), rtime.begin(), rtime.end());
    auto noprogress = bool_option("--show-console-readout", "noprogress", "false", "true", "=");
    cmd.insert(cmd.end(), noprogress.begin(), noprogress.end());
    auto cont = bool_option("--remove-control-file", "continuedl", "false", "true", "=");
    cmd.insert(cmd.end(), cont.begin(), cont.end());
    auto conf = configuration_args();
    cmd.insert(cmd.end(), conf.begin(), conf.end());
    cmd += {"--allow-overwrite=true"};
    cmd += {"--always-resume=false"};
    cmd += {"--auto-file-renaming=false"};
    cmd += {"--force-save=false"};

    std::string dn = fs::path(tmpfilename).parent_path().string();
    if (!dn.empty()) {
        cmd += {"--dir", aria2c_filename(dn) + fs::path::preferred_separator};
    }
    cmd += {"--out", aria2c_filename(fs::path(tmpfilename).filename().string()), "--",
            info_dict.get_string("url")};
    return cmd;
}

// ---- HttpieFD ----

std::vector<std::string> HttpieFD::make_cmd(const std::string& tmpfilename,
                                            const Value& info_dict) {
    std::vector<std::string> cmd = {"http", "--download", "--output", tmpfilename,
                                    info_dict.get_string("url")};
    const Value* headers = info_dict.find("http_headers");
    if (headers && headers->is_object()) {
        for (const auto& kv : headers->as_object()) {
            cmd.push_back(kv.first + ":" + header_value_str(kv.second));
        }
    }
    std::optional<std::string> ch = cookie_header(info_dict.get_string("url"));
    if (ch) {
        cmd.push_back("Cookie:" + *ch);
    }
    return cmd;
}

// ---- FFmpegFD ----

namespace {

// PpYdl view over an ExternalFD's hooks/params (for FFmpegPostProcessor).
PpYdl make_pp_ydl(const YdlHooks& hooks, const Value& params) {
    PpYdl ydl;
    ydl.to_screen = hooks.to_screen;
    ydl.report_warning = hooks.report_warning;
    ydl.write_debug = [hooks](const std::string& s) { hooks.write_debug(s, false); };
    ydl.params = params;
    return ydl;
}

std::string num_str(double d) {
    if (d == (long long)d) return std::to_string((long long)d);
    char buf[32];
    std::snprintf(buf, sizeof buf, "%g", d);
    return buf;
}

bool starts_with_http(const std::string& url) {
    return url.rfind("http://", 0) == 0 || url.rfind("https://", 0) == 0;
}

// traverse_obj(info, ('downloader_options', 'ffmpeg_args', ...)):
// the list of ffmpeg_args strings, or empty.
std::vector<std::string> ffmpeg_args_from(const Value& info) {
    std::vector<std::string> out;
    const Value* opts = info.find("downloader_options");
    if (!opts || !opts->is_object()) return out;
    const Value* args = opts->find("ffmpeg_args");
    if (!args || !args->is_array()) return out;
    for (const auto& a : args->as_array()) {
        if (a.is_string()) out.push_back(a.as_string());
    }
    return out;
}

}  // namespace

std::vector<std::string> FFmpegFD::supported_protocols() const {
    return {"http", "https", "ftp", "ftps", "m3u8", "m3u8_native", "rtmp", "rtmp_ffmpeg",
            "http_dash_segments"};
}

bool FFmpegFD::available() const {
    PpYdl ydl = make_pp_ydl(hooks_, params_);
    FFmpegPostProcessor ffpp(&ydl, runner_);
    return ffpp.available();
}

bool FFmpegFD::can_download(const Value& info_dict) const {
    return available() && supports(info_dict);
}

bool FFmpegFD::can_merge_formats(const Value& info_dict) const {
    const Value* rf = info_dict.find("requested_formats");
    if (!rf || !rf->is_array() || rf->as_array().empty()) return false;
    if (info_dict.get_string("protocol").empty()) return false;
    if (param_bool("allow_unplayable_formats", false)) return false;
    const Value* compat = params_.find("compat_opts");
    if (compat && compat->is_array()) {
        for (const auto& c : compat->as_array()) {
            if (c.is_string() && c.as_string() == "no-direct-merge") return false;
        }
    }
    return can_download(info_dict);
}

bool FFmpegFD::can_merge_formats(const Value& info_dict, const Value& params,
                                 const ProcessRunner& runner) {
    FFmpegFD fd(YdlHooks(), params, nullptr, runner);
    return fd.can_merge_formats(info_dict);
}

std::vector<std::string> FFmpegFD::make_cmd(const std::string&, const Value&) {
    throw DownloadError("FFmpegFD uses call_downloader directly (no _make_cmd)");
}

std::vector<std::string> FFmpegFD::ffmpeg_args(const std::string& tmpfilename,
                                               const Value& info_dict,
                                               FFmpegPostProcessor& ffpp) const {
    std::vector<std::string> args = {ffpp.executable(), "-y"};
    for (const char* level : {"quiet", "verbose"}) {
        if (param_bool(level, false)) {
            args += {"-loglevel", level};
            break;
        }
    }
    if (!param_bool("verbose", false)) args += {"-hide_banner"};

    std::string proxy = params_.get_string("proxy");
    std::map<std::string, std::string> env_extra;
    if (!proxy.empty()) {
        if (proxy.find("://") == std::string::npos) proxy = "http://" + proxy;
        if (proxy.rfind("socks", 0) == 0) {
            report_warning(
                "ffmpeg does not support SOCKS proxies. Downloading is likely to fail. "
                "Consider adding --hls-prefer-native to your command.");
        }
        env_extra["HTTP_PROXY"] = proxy;
        env_extra["http_proxy"] = proxy;
    }
    (void)env_extra;  // applied by call_downloader via ProcessOptions

    double start_time = info_dict.get_number("section_start", 0);
    const Value* end_v = info_dict.find("section_end");
    std::optional<double> end_time;
    if (end_v && end_v->is_number()) end_time = end_v->as_number();

    std::vector<std::string> fallback_input_args = ffmpeg_args_from(info_dict);

    std::vector<Value> selected_formats;
    const Value* rf = info_dict.find("requested_formats");
    if (rf && rf->is_array() && !rf->as_array().empty()) {
        selected_formats = rf->as_array();
    } else {
        selected_formats = {info_dict};
    }

    for (size_t i = 0; i < selected_formats.size(); ++i) {
        const Value& fmt = selected_formats[i];
        std::string url = fmt.get_string("url");
        bool is_http = starts_with_http(url);
        if (is_http) {
            std::vector<Cookie> cookies = cookies_for_url(url);
            if (!cookies.empty()) {
                std::string cookie_str;
                for (const auto& c : cookies) {
                    cookie_str += c.name + "=" + c.value.value_or("") + "; path=" + c.path +
                                  "; domain=" + c.domain + ";\r\n";
                }
                args += {"-cookies", cookie_str};
            }
        }
        const Value* http_headers = fmt.find("http_headers");
        if (!http_headers) http_headers = info_dict.find("http_headers");
        if (http_headers && http_headers->is_object() && is_http) {
            std::string headers_str;
            for (const auto& kv : http_headers->as_object()) {
                headers_str += kv.first + ": " + header_value_str(kv.second) + "\r\n";
            }
            args += {"-headers", headers_str};
        }
        if (start_time) args += {"-ss", num_str(start_time)};
        if (end_time) args += {"-t", num_str(*end_time - start_time)};

        std::string protocol = fmt.get_string("protocol");
        if (protocol == "rtmp") {
            auto add_opt = [&](const std::string& flag, const std::string& key) {
                std::string v = fmt.get_string(key);
                if (!v.empty()) args += {flag, v};
            };
            add_opt("-rtmp_swfverify", "player_url");
            add_opt("-rtmp_pageurl", "page_url");
            add_opt("-rtmp_app", "app");
            add_opt("-rtmp_playpath", "play_path");
            add_opt("-rtmp_tcurl", "tc_url");
            add_opt("-rtmp_flashver", "flash_version");
            if (fmt.get_bool("rtmp_live")) args += {"-rtmp_live", "live"};
            const Value* conn = fmt.find("rtmp_conn");
            if (conn) {
                if (conn->is_array()) {
                    for (const auto& e : conn->as_array()) {
                        if (e.is_string()) args += {"-rtmp_conn", e.as_string()};
                    }
                } else if (conn->is_string()) {
                    args += {"-rtmp_conn", conn->as_string()};
                }
            }
        } else if (protocol == "http_dash_segments" && info_dict.get_bool("is_live")) {
            args += {"-re"};
        }

        if (param_bool("enable_file_urls", false) && url.rfind("file:", 0) == 0) {
            args += {"-protocol_whitelist", "file,crypto,data,http,https,tcp,tls"};
            // file:/// or file://localhost/ -> file:/ (POSIX).
            if (url.rfind("file:///", 0) == 0) {
                url = "file:/" + url.substr(8);
            } else if (url.rfind("file://localhost/", 0) == 0) {
                url = "file:/" + url.substr(17);
            }
        }

        std::vector<std::string> fmt_args = ffmpeg_args_from(fmt);
        if (fmt_args.empty()) fmt_args = fallback_input_args;
        args.insert(args.end(), fmt_args.begin(), fmt_args.end());
        std::vector<std::string> conf =
            configuration_args({"_i" + std::to_string(i + 1), "_i"});
        args.insert(args.end(), conf.begin(), conf.end());
        args += {"-i", url};
    }

    if (!(start_time || end_time) || !param_bool("force_keyframes_at_cuts", false)) {
        args += {"-c", "copy"};
    }

    std::string protocol = info_dict.get_string("protocol");
    if (!selected_formats.empty() &&
        (info_dict.find("requested_formats") || protocol == "http_dash_segments")) {
        for (size_t i = 0; i < selected_formats.size(); ++i) {
            long long stream_number =
                (long long)selected_formats[i].get_number("manifest_stream_number", 0);
            args += {"-map", std::to_string(i) + ":" + std::to_string(stream_number)};
        }
    }

    if (param_bool("test", false)) {
        args += {"-fs", std::to_string(kTestFileSize)};
    }

    std::string ext = info_dict.get_string("ext");
    if (protocol == "m3u8" || protocol == "m3u8_native") {
        std::optional<bool> use_mpegts;
        if (tmpfilename == "-") {
            use_mpegts = true;
        } else if (params_.find("hls_use_mpegts")) {
            use_mpegts = param_bool("hls_use_mpegts", false);
        }
        if (!use_mpegts) use_mpegts = info_dict.get_bool("is_live");
        if (*use_mpegts) {
            args += {"-f", "mpegts"};
        } else {
            args += {"-f", "mp4"};
            std::string acodec = info_dict.get_string("acodec");
            std::string acodec_base = acodec.substr(0, acodec.find('.'));
            if (ffpp.basename() == "ffmpeg" && ffpp.features().needs_adtstoasc &&
                (acodec.empty() || acodec_base == "aac" || acodec_base == "mp4a")) {
                args += {"-bsf:a", "aac_adtstoasc"};
            }
        }
    } else if (protocol == "rtmp") {
        args += {"-f", "flv"};
    } else if (ext == "mp4" && tmpfilename == "-") {
        args += {"-f", "mpegts"};
    } else if (ext == "unknown_video") {
        std::string det = determine_ext(remove_end(tmpfilename, ".part")).value_or("unknown_video");
        if (det == "unknown_video") {
            report_warning(
                "The video format is unknown and cannot be downloaded by ffmpeg. Explicitly set "
                "the extension in the filename to attempt download in that format");
        } else {
            report_warning("The video format is unknown. Trying to download as " + det +
                           " according to the filename");
            auto it = ext_to_out_formats().find(det);
            args += {"-f", it == ext_to_out_formats().end() ? det : it->second};
        }
    } else {
        auto it = ext_to_out_formats().find(ext);
        args += {"-f", it == ext_to_out_formats().end() ? ext : it->second};
    }

    std::vector<std::string> out_args = ffmpeg_args_from(info_dict);
    // ffmpeg_args_out lives under downloader_options too, with its own key.
    const Value* opts = info_dict.find("downloader_options");
    if (opts && opts->is_object()) {
        const Value* out = opts->find("ffmpeg_args_out");
        if (out && out->is_array()) {
            out_args.clear();
            for (const auto& a : out->as_array()) {
                if (a.is_string()) out_args.push_back(a.as_string());
            }
        }
    }
    args.insert(args.end(), out_args.begin(), out_args.end());

    std::vector<std::string> conf = configuration_args({"_o1", "_o", ""});
    args.insert(args.end(), conf.begin(), conf.end());
    args.push_back(FFmpegPostProcessor::ffmpeg_filename_argument(tmpfilename));
    return args;
}

int FFmpegFD::call_downloader(const std::string& tmpfilename, const Value& info_dict) {
    PpYdl ydl = make_pp_ydl(hooks_, params_);
    FFmpegPostProcessor ffpp(&ydl, runner_);
    if (!ffpp.available()) {
        report_error("m3u8 download detected but ffmpeg could not be found. Please install");
        return -1;
    }
    ffpp.check_version();

    std::vector<std::string> args = ffmpeg_args(tmpfilename, info_dict, ffpp);
    debug_cmd(args);

    std::string proxy = params_.get_string("proxy");
    ProcessOptions opts;
    if (!proxy.empty()) {
        if (proxy.find("://") == std::string::npos) proxy = "http://" + proxy;
        opts.env_extra["HTTP_PROXY"] = proxy;
        opts.env_extra["http_proxy"] = proxy;
    }
    bool piped = false;
    const Value* rf = info_dict.find("requested_formats");
    std::vector<Value> fmts;
    if (rf && rf->is_array()) fmts = rf->as_array();
    if (fmts.empty()) fmts = {info_dict};
    for (const auto& f : fmts) {
        std::string u = f.get_string("url");
        if (u == "-" || u == "pipe:") piped = true;
    }
    if (piped) {
        // ProcessRunner cannot stream stdin (on_process_started):
        // run with empty stdin.  Documented in README.
        opts.stdin_data = "";
    }
    ProcessResult r = runner_(args, opts);
    return r.returncode;
}

// ---- free functions ----

std::vector<std::string> list_external_downloaders() {
    return {"aria2c", "axel", "curl", "ffmpeg", "httpie"};
}

std::optional<std::string> get_external_downloader_name(const std::string& external_downloader) {
    fs::path p(external_downloader);
    std::string bn = p.stem().string();
    static const std::vector<std::pair<std::string, std::string>> kByName = {
        {"curl", "curl"}, {"axel", "axel"}, {"wget", "wget"},
        {"aria2c", "aria2c"}, {"httpie", "http"}, {"ffmpeg", "ffmpeg"},
    };
    for (const auto& kv : kByName) {
        if (kv.first == bn) return kv.first;
    }
    for (const auto& kv : kByName) {
        if (bn.find(kv.second) != std::string::npos) return kv.first;
    }
    return std::nullopt;
}

}  // namespace ytdlp
