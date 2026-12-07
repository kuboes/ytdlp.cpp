// See downloader_common.hpp for the porting notes.
#include "downloader_common.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <random>
#include <thread>
#include <type_traits>

#include <sys/stat.h>
#include <sys/types.h>
#include <fcntl.h>
#include <unistd.h>

#include "utils_date.hpp"
#include "utils_parse.hpp"
#include "utils_str.hpp"

namespace ytdlp {
namespace fs = std::filesystem;

// ---- minimal %(key)s substitution ----

namespace {
std::string value_to_string(const Value& v) {
    if (v.is_string()) return v.as_string();
    if (v.is_bool()) return v.as_bool() ? "True" : "False";
    if (v.is_number()) {
        double d = v.as_number();
        if (d == (long long)d) return std::to_string((long long)d);
        char buf[40];
        std::snprintf(buf, sizeof(buf), "%.17g", d);
        return buf;
    }
    if (v.is_null()) return "None";
    return v.dump();
}

std::string pad_left(const std::string& s, size_t width) {
    if (s.size() >= width) return s;
    return std::string(width - s.size(), ' ') + s;
}

std::string fmt_double(double d, const std::string& fmt) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), fmt.c_str(), d);
    return buf;
}
}  // namespace

std::string substitute_outtmpl(const std::string& tmpl, const Value& info) {
    std::string out;
    size_t pos = 0;
    while (pos < tmpl.size()) {
        size_t start = tmpl.find("%(", pos);
        if (start == std::string::npos) {
            out += tmpl.substr(pos);
            break;
        }
        out += tmpl.substr(pos, start - pos);
        size_t close = tmpl.find(')', start + 2);
        if (close == std::string::npos) {
            out += tmpl.substr(start);
            break;
        }
        std::string key = tmpl.substr(start + 2, close - start - 2);
        // Dotted lookup: progress._default_template etc.
        const Value* cur = &info;
        size_t dot = 0;
        while (cur) {
            size_t nd = key.find('.', dot);
            std::string part = key.substr(dot, nd == std::string::npos ? std::string::npos : nd - dot);
            cur = cur->find(part);
            if (nd == std::string::npos) break;
            dot = nd + 1;
        }
        size_t spec = close + 1;
        std::string conv;
        if (spec < tmpl.size() && tmpl[spec] == 's') {
            conv = cur ? value_to_string(*cur) : "%(" + key + ")s";
            out += conv;
            pos = spec + 1;
        } else {
            out += tmpl.substr(start, close + 1 - start);
            pos = close + 1;
        }
    }
    return out;
}

// ---- FileDownloader ----

FileDownloader::FileDownloader(YdlHooks hooks, Value params)
    : hooks_(std::move(hooks)), params_(std::move(params)) {
    if (!hooks_.evaluate_outtmpl)
        hooks_.evaluate_outtmpl = substitute_outtmpl;
    progress_hooks_.push_back(
        [this](Value& s) { this->report_progress(s); });
}

std::string FileDownloader::fd_name_from_class_name(const std::string& class_name) {
    std::string base = class_name.size() >= 2 ? class_name.substr(0, class_name.size() - 2)
                                              : class_name;
    std::string out;
    for (size_t i = 0; i < base.size(); ++i) {
        if (i > 0 && std::islower((unsigned char)base[i - 1]) &&
            std::isupper((unsigned char)base[i]))
            out += '_';
        out += static_cast<char>(std::tolower((unsigned char)base[i]));
    }
    return out;
}

bool FileDownloader::param_bool(const std::string& key, bool def) const {
    const Value* v = params_.find(key);
    if (!v || !v->is_bool()) return def;
    return v->as_bool();
}

double FileDownloader::param_number(const std::string& key, double def) const {
    const Value* v = params_.find(key);
    if (!v || !v->is_number()) return def;
    return v->as_number();
}

std::optional<double> FileDownloader::param_opt_number(const std::string& key) const {
    const Value* v = params_.find(key);
    if (!v || v->is_null()) return std::nullopt;
    if (v->is_number()) return v->as_number();
    return std::nullopt;
}

std::optional<std::string> FileDownloader::param_opt_string(const std::string& key) const {
    const Value* v = params_.find(key);
    if (!v || !v->is_string()) return std::nullopt;
    return v->as_string();
}

// ---- pure static helpers ----

std::string FileDownloader::format_seconds(std::optional<double> seconds) {
    if (!seconds) return " Unknown";
    DurationTuple t = timetuple_from_msec((long long)(*seconds * 1000));
    if (t.hours > 99) return "--:--:--";
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%02lld:%02lld:%02lld", t.hours, t.minutes, t.seconds);
    return buf;
}

std::string FileDownloader::format_eta(std::optional<double> seconds) {
    return pad_left(remove_start(format_seconds(seconds), "00:"), 8);
}

std::optional<double> FileDownloader::calc_percent(double byte_counter,
                                                   std::optional<double> data_len) {
    if (!data_len) return std::nullopt;
    return byte_counter / *data_len * 100.0;
}

std::string FileDownloader::format_percent(std::optional<double> percent) {
    if (!percent) return "  N/A%";
    return fmt_double(*percent, "%5.1f") + "%";
}

std::optional<long long> FileDownloader::calc_eta(double rate, double remaining) {
    if (rate == 0) throw std::runtime_error("calc_eta: division by zero");
    return (long long)(remaining / rate);
}

std::optional<long long> FileDownloader::calc_eta(double start, std::optional<double> now,
                                                  std::optional<double> total, double current) {
    if (!total) return std::nullopt;
    double now_v = now.value_or((double)std::time(nullptr));
    std::optional<double> rate = calc_speed(start, now_v, current);
    if (!rate) return std::nullopt;
    if (*rate == 0) return 0;
    return (long long)((*total - current) / *rate);
}

std::optional<double> FileDownloader::calc_speed(double start, double now, double bytes) {
    double dif = now - start;
    if (bytes == 0 || dif < 0.001) return std::nullopt;
    return bytes / dif;
}

std::string FileDownloader::format_speed(std::optional<double> speed) {
    if (!speed) return " Unknown B/s";
    return pad_left(format_bytes(*speed), 10) + "/s";
}

std::string FileDownloader::format_retries(double retries) {
    if (std::isinf(retries)) return "inf";
    return std::to_string((long long)retries);
}

long long FileDownloader::filesize_or_none(const std::string& filename) {
    std::error_code ec;
    if (fs::is_regular_file(filename, ec)) {
        auto sz = fs::file_size(filename, ec);
        if (!ec) return (long long)sz;
    }
    return 0;
}

int FileDownloader::best_block_size(double elapsed_time, double bytes) {
    double new_min = std::max(bytes / 2.0, 1.0);
    double new_max = std::min(std::max(bytes * 2.0, 1.0), 4194304.0);
    if (elapsed_time < 0.001) return (int)new_max;
    double rate = bytes / elapsed_time;
    if (rate > new_max) return (int)new_max;
    if (rate < new_min) return (int)new_min;
    return (int)rate;
}

std::optional<long long> FileDownloader::parse_bytes(const std::string& bytestr) {
    return ytdlp::parse_bytes(bytestr);
}

// ---- instance helpers ----

double FileDownloader::slow_down_seconds(std::optional<double> rate_limit, double start_time,
                                         std::optional<double> now, double byte_counter) {
    if (!rate_limit || byte_counter == 0) return 0;
    double now_v = now.value_or((double)std::time(nullptr));
    double elapsed = now_v - start_time;
    if (elapsed <= 0.0) return 0;
    double speed = byte_counter / elapsed;
    if (speed > *rate_limit) {
        double sleep_time = byte_counter / *rate_limit - elapsed;
        if (sleep_time > 0) return sleep_time;
    }
    return 0;
}

void FileDownloader::slow_down(double start_time, std::optional<double> now, double byte_counter) {
    double sleep_time = slow_down_seconds(param_opt_number("ratelimit"), start_time, now, byte_counter);
    if (sleep_time > 0)
        std::this_thread::sleep_for(std::chrono::duration<double>(sleep_time));
}

std::string FileDownloader::temp_name(const std::string& filename) const {
    std::error_code ec;
    bool exists_not_file = fs::exists(filename, ec) && !fs::is_regular_file(filename, ec);
    if (param_bool("nopart", false) || filename == "-" || exists_not_file)
        return filename;
    return filename + ".part";
}

std::string FileDownloader::undo_temp_name(const std::string& filename) const {
    const std::string suffix = ".part";
    if (filename.size() >= suffix.size() &&
        filename.compare(filename.size() - suffix.size(), suffix.size(), suffix) == 0)
        return filename.substr(0, filename.size() - suffix.size());
    return filename;
}

std::string FileDownloader::ytdl_filename(const std::string& filename) {
    return filename + ".ytdl";
}

template <typename F>
void FileDownloader::with_file_access_retry(const std::string& action, bool fatal, F&& func) {
    using Ret = std::invoke_result_t<F>;
    int retries = (int)param_number("file_access_retries", 3);
    // retry_sleep_functions.file_access may be a number of seconds.
    std::optional<double> sleep_seconds;
    if (const Value* rsf = params_.find("retry_sleep_functions")) {
        if (const Value* fa = rsf->find("file_access")) {
            if (fa->is_number()) sleep_seconds = fa->as_number();
        }
    }
    auto error_callback = [&](const std::string& err, int count, int retries_) {
        // RetryManager.report_retry with fd's info/warn/error.
        if (count > retries_) {
            std::string msg = count > 1
                ? err + ". Giving up after " + std::to_string(count - 1) + " retries"
                : err;
            if (fatal) throw std::runtime_error(err);
            report_error("Unable to " + action + " file: " + msg);
            return;
        }
        if (count == 0) {
            to_screen("[download] Unable to " + action + " file: " + err);
            return;
        }
        to_screen("[download] Unable to " + action + " file: " + err + ". Retrying (" +
                  std::to_string(count) + "/" + std::to_string(retries_) + ")...");
        if (sleep_seconds && *sleep_seconds > 0) {
            to_screen("Sleeping " + fmt_double(*sleep_seconds, "%.2f") + " seconds ...");
            std::this_thread::sleep_for(std::chrono::duration<double>(*sleep_seconds));
        }
    };
    RetryManager rm(retries, error_callback);
    while (rm.next()) {
        try {
            if constexpr (std::is_void_v<Ret>) {
                func();
                return;
            } else {
                return func();
            }
        } catch (const std::system_error& e) {
            int en = e.code().value();
            if (en == EACCES || en == EINVAL) {
                rm.set_error(e.what());
                continue;
            }
            error_callback(e.what(), 1, 0);
            return;
        }
    }
}

OpenedFile FileDownloader::sanitize_open(const std::string& filename, const std::string& open_mode) {
    OpenedFile opened;
    with_file_access_retry("open", true, [&]() {
        opened = ytdlp::sanitize_open(filename, open_mode);
    });
    if (opened.file && opened.file->fd() >= 0 && opened.unlocked)
        write_debug(std::string(LockingUnsupportedError::msg) + ". Proceeding without locking", true);
    return opened;
}

void FileDownloader::try_remove(const std::string& filename) {
    with_file_access_retry("remove", false, [&]() {
        std::error_code ec;
        if (fs::is_regular_file(filename, ec)) fs::remove(filename, ec);
        if (ec) throw std::system_error(ec, "try_remove " + filename);
    });
}

void FileDownloader::try_rename(const std::string& old_filename, const std::string& new_filename) {
    with_file_access_retry("rename", false, [&]() {
        if (old_filename == new_filename) return;
        std::error_code ec;
        fs::rename(old_filename, new_filename, ec);
        if (ec) throw std::system_error(ec, "try_rename " + old_filename);
    });
}

std::optional<long long> FileDownloader::try_utime(
    const std::string& filename, std::optional<std::string> last_modified_hdr) {
    if (!last_modified_hdr) return std::nullopt;
    std::error_code ec;
    if (!fs::is_regular_file(filename, ec)) return std::nullopt;
    std::optional<long long> filetime = timeconvert(*last_modified_hdr);
    if (!filetime) return std::nullopt;
    if (*filetime == 0) return std::nullopt;  // obviously invalid date
    struct timespec ts[2];
    ts[0].tv_sec = std::time(nullptr);
    ts[0].tv_nsec = 0;
    ts[1].tv_sec = (time_t)*filetime;
    ts[1].tv_nsec = 0;
    ::utimensat(AT_FDCWD, filename.c_str(), ts, 0);  // best effort, like suppress(Exception)
    return filetime;
}

void FileDownloader::report_destination(const std::string& filename) {
    to_screen("[download] Destination: " + filename);
}

void FileDownloader::report_resuming_byte(long long resume_len) {
    to_screen("[download] Resuming download at byte " + std::to_string(resume_len));
}

void FileDownloader::report_unable_to_resume() {
    to_screen("[download] Unable to resume");
}

void FileDownloader::report_retry(const std::string& err, int count, int retries,
                                  std::optional<long long> frag_index, bool fatal) {
    bool is_frag = frag_index.has_value();
    std::optional<double> sleep_seconds;
    if (const Value* rsf = params_.find("retry_sleep_functions")) {
        const Value* fn = rsf->find(is_frag ? "fragment" : "http");
        if (fn && fn->is_number()) sleep_seconds = fn->as_number();
    }
    auto warn = [this](const std::string& msg) {
        to_screen("[download] Got error: " + msg);
    };
    if (count > retries) {
        std::string msg = count > 1
            ? err + ". Giving up after " + std::to_string(count - 1) + " retries"
            : err;
        if (fatal) {
            report_error("\r[download] Got error: " + msg);
        }
        // not fatal: IDENTITY -- the message is returned and ignored.
        return;
    }
    if (count == 0) {
        warn(err);
        return;
    }
    std::string suffix;
    if (is_frag) {
        suffix = " fragment";
        if (frag_index) suffix += " " + std::to_string(*frag_index);
    }
    warn(err + ". Retrying" + suffix + " (" + std::to_string(count) + "/" +
         std::to_string(retries) + ")...");
    if (sleep_seconds && *sleep_seconds > 0) {
        to_screen("Sleeping " + fmt_double(*sleep_seconds, "%.2f") + " seconds ...");
        std::this_thread::sleep_for(std::chrono::duration<double>(*sleep_seconds));
    }
}

}  // namespace ytdlp

namespace ytdlp {

// ---- progress reporting ----

namespace {
std::string fmt_bytes_field(const Value& s, const std::string& key) {
    const Value* v = s.find(key);
    if (!v || v->is_null()) return pad_left("N/A", 10);
    return pad_left(format_bytes(v->as_number()), 10);
}

bool all_present(const Value& s, const std::vector<std::string>& fields) {
    for (const auto& f : fields) {
        const Value* v = s.find(f);
        if (!v || v->is_null()) return false;
    }
    return true;
}

// with_fields((fields, tmpl), ..., default=''): first tmpl whose fields
// are all present, else default.
std::string with_fields(
    const Value& s,
    const std::vector<std::pair<std::vector<std::string>, std::string>>& tups,
    const std::string& def = "") {
    for (const auto& [fields, tmpl] : tups) {
        if (all_present(s, fields)) return tmpl;
    }
    return def;
}

std::optional<double> num_field(const Value& s, const std::string& key) {
    const Value* v = s.find(key);
    if (!v || !v->is_number()) return std::nullopt;
    return v->as_number();
}

std::string strip_ws(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}
}  // namespace

void FileDownloader::report_progress_status(const Value& status,
                                            const std::string& default_template) {
    // Python: s['_default_template'] = default_template % s, then the
    // progress_template ('download' / 'download-title') is evaluated
    // over {'info': info_dict, 'progress': progress}.
    std::string default_rendered = substitute_outtmpl(default_template, status);
    Value progress = status.shallow_copy();
    progress.erase("info_dict");
    progress.set("_default_template", Value(default_rendered));
    const Value* info_dict = status.find("info_dict");
    Value progress_dict = Value::object({
        {"info", info_dict ? *info_dict : Value()},
        {"progress", progress},
    });
    std::string tmpl = "[download] %(progress._default_template)s";
    std::string title_tmpl = "yt-dlp %(progress._default_template)s";
    if (const Value* pt = params_.find("progress_template")) {
        if (const Value* d = pt->find("download")) {
            if (d->is_string() && !d->as_string().empty()) tmpl = d->as_string();
        }
        if (const Value* t = pt->find("download-title")) {
            if (t->is_string() && !t->as_string().empty()) title_tmpl = t->as_string();
        }
    }
    to_screen(hooks_.evaluate_outtmpl(tmpl, progress_dict));
    hooks_.to_console_title(hooks_.evaluate_outtmpl(title_tmpl, progress_dict));
}

void FileDownloader::report_progress(Value status) {
    std::string st = status.get_string("status");
    if (st == "finished") {
        if (param_bool("noprogress", false))
            to_screen("[download] Download completed");
        std::optional<double> speed;
        auto total = num_field(status, "total_bytes");
        auto elapsed = num_field(status, "elapsed");
        if (total && elapsed && *elapsed != 0) speed = *total / *elapsed;
        status.set("speed", speed ? Value(*speed) : Value());
        status.set("_speed_str", Value(strip_ws(format_speed(speed))));
        status.set("_total_bytes_str", Value(fmt_bytes_field(status, "total_bytes")));
        status.set("_elapsed_str", Value(format_seconds(num_field(status, "elapsed"))));
        status.set("_percent", Value(100.0));
        status.set("_percent_str", Value(format_percent(100.0)));
        std::vector<std::optional<std::string>> parts = {
            std::optional<std::string>("100%"),
            std::optional<std::string>(with_fields(status, {{{"total_bytes"}, "of %(_total_bytes_str)s"}})),
            std::optional<std::string>(with_fields(status, {{{"elapsed"}, "in %(_elapsed_str)s"}})),
            std::optional<std::string>(with_fields(status, {{{"speed"}, "at %(_speed_str)s"}})),
        };
        report_progress_status(status, join_nonempty(parts, " "));
        return;
    }
    if (st != "downloading") return;

    if (auto delta = param_opt_number("progress_delta")) {
        std::lock_guard<std::mutex> lock(progress_delta_mutex_);
        auto now = std::chrono::steady_clock::now();
        if (now < progress_delta_time_) return;
        progress_delta_time_ += std::chrono::duration_cast<std::chrono::steady_clock::duration>(
            std::chrono::duration<double>(*delta));
    }

    std::optional<double> progress;
    auto dl = num_field(status, "downloaded_bytes");
    auto total = num_field(status, "total_bytes");
    auto total_est = num_field(status, "total_bytes_estimate");
    if (dl && total && *total != 0) progress = 100 * *dl / *total;
    else if (dl && total_est && *total_est != 0) progress = 100 * *dl / *total_est;
    else if (dl && *dl == 0) progress = 0.0;
    status.set("_eta_str", Value(strip_ws(format_eta(num_field(status, "eta")))));
    status.set("_speed_str", Value(format_speed(num_field(status, "speed"))));
    status.set("_percent", progress ? Value(*progress) : Value());
    status.set("_percent_str", Value(format_percent(progress)));
    status.set("_total_bytes_str", Value(fmt_bytes_field(status, "total_bytes")));
    status.set("_total_bytes_estimate_str", Value(fmt_bytes_field(status, "total_bytes_estimate")));
    status.set("_downloaded_bytes_str", Value(fmt_bytes_field(status, "downloaded_bytes")));
    status.set("_elapsed_str", Value(format_seconds(num_field(status, "elapsed"))));

    std::string msg_template = with_fields(status, {
        {{"total_bytes"}, "%(_percent_str)s of %(_total_bytes_str)s at %(_speed_str)s ETA %(_eta_str)s"},
        {{"total_bytes_estimate"}, "%(_percent_str)s of ~%(_total_bytes_estimate_str)s at %(_speed_str)s ETA %(_eta_str)s"},
        {{"downloaded_bytes", "elapsed"}, "%(_downloaded_bytes_str)s at %(_speed_str)s (%(_elapsed_str)s)"},
        {{"downloaded_bytes"}, "%(_downloaded_bytes_str)s at %(_speed_str)s"},
    }, "%(_percent_str)s at %(_speed_str)s ETA %(_eta_str)s");
    msg_template += with_fields(status, {
        {{"fragment_index", "fragment_count"}, " (frag %(fragment_index)s/%(fragment_count)s)"},
        {{"fragment_index"}, " (frag %(fragment_index)s)"},
    });
    report_progress_status(status, msg_template);
}

bool FileDownloader::supports_manifest(const Value&) { return false; }

// ---- download ----

std::pair<bool, bool> FileDownloader::download(const std::string& filename,
                                               const Value& info_dict, bool subtitle) {
    bool nooverwrites_and_exists =
        !param_bool("overwrites", true) && fs::exists(filename);
    bool continuedl_and_exists =
        param_bool("continuedl", true) && fs::is_regular_file(filename) &&
        !param_bool("nopart", false);
    if (filename != "-" && (nooverwrites_and_exists || continuedl_and_exists)) {
        hooks_.report_file_already_downloaded(filename);
        Value status = Value::object({
            {"filename", Value(filename)},
            {"status", Value("finished")},
            {"total_bytes", Value((double)filesize_or_none(filename))},
        });
        hook_progress(status, info_dict);
        finish_multiline_status();
        return {true, false};
    }

    std::string sleep_note;
    double sleep_interval = 0;
    if (subtitle) {
        sleep_interval = param_number("sleep_interval_subtitles", 0);
    } else {
        double min_sleep = param_number("sleep_interval", 0);
        double max_sleep = param_number("max_sleep_interval", 0);
        std::vector<const Value*> formats;
        if (const Value* rf = info_dict.find("requested_formats")) {
            if (rf->is_array()) {
                for (const auto& f : rf->as_array()) formats.push_back(&f);
            }
        }
        if (formats.empty()) formats.push_back(&info_dict);
        double available_at = 0;
        for (const Value* f : formats) {
            if (const Value* a = f->find("available_at")) {
                if (a->is_number()) available_at = std::max(available_at, a->as_number());
            }
        }
        if (available_at > 0) {
            double forced = available_at - (double)std::time(nullptr);
            if (forced > min_sleep) {
                sleep_note = "as required by the site";
                min_sleep = forced;
            }
            if (forced > max_sleep) max_sleep = forced;
        }
        std::random_device rd;
        std::mt19937_64 gen(rd());
        std::uniform_real_distribution<double> dist(min_sleep,
                                                    max_sleep > 0 ? max_sleep : min_sleep);
        sleep_interval = dist(gen);
    }
    if (sleep_interval > 0) {
        std::string note = sleep_note.empty() ? "" : " " + sleep_note;
        to_screen("[download] Sleeping " + fmt_double(sleep_interval, "%.2f") + " seconds" + note + "...");
        std::this_thread::sleep_for(std::chrono::duration<double>(sleep_interval));
    }

    bool ret = real_download(filename, info_dict);
    finish_multiline_status();
    return {ret, true};
}

void FileDownloader::add_progress_hook(ProgressHook ph) {
    progress_hooks_.push_back(std::move(ph));
}

void FileDownloader::hook_progress(Value& status, const Value& info_dict) {
    status.set("info_dict", info_dict);
    for (auto& ph : progress_hooks_) ph(status);
}

void FileDownloader::debug_cmd(const std::vector<std::string>& args,
                               std::optional<std::string> exe) {
    if (!param_bool("verbose", false)) return;
    std::string exe_name = exe.value_or("");
    if (exe_name.empty() && !args.empty()) {
        exe_name = fs::path(args[0]).filename().string();
    }
    write_debug(exe_name + " command line: " + shell_quote_args(args));
}

std::optional<ImpersonateTarget> FileDownloader::get_impersonate_target(
    const Value& info_dict) const {
    const Value* impersonate = info_dict.find("impersonate");
    if (!impersonate || impersonate->is_null()) return std::nullopt;
    auto [available, requested] = hooks_.parse_impersonate_targets(*impersonate);
    if (available) return available;
    if (!requested.empty())
        report_warning(hooks_.unavailable_targets_message(requested));
    return std::nullopt;
}

}  // namespace ytdlp
