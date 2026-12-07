// Port of yt_dlp/downloader/common.py (520 lines): FileDownloader.
//
// The YoutubeDL object is NOT ported, so every ydl-facing call goes
// through the injected YdlHooks (to_screen / report_error / ... /
// evaluate_outtmpl / parse_impersonate_targets). Tests inject fakes;
// the default hooks are no-ops (except evaluate_outtmpl, which does a
// minimal %(key)s substitution).
//
// Differences from Python (deliberate):
//  - params is an infodict Value (object) instead of a dict; getters
//    below read typed fields with defaults.
//  - download() only takes string filenames (Python also accepts a
//    file-like object with .write).
//  - real_download() is pure virtual (Python raises NotImplementedError
//    in the base); a test FakeFD implements it.
//  - _prepare_multiline_status / _finish_multiline_status are no-ops:
//    the multiline printers live in minicurses, but wiring them needs
//    YoutubeDL's _out_files / _allow_colors, which are not ported.
//    _report_progress_status therefore renders the default template
//    with minimal %(key)s substitution and sends it to to_screen,
//    instead of printing at a line with colours.
//  - report_progress() keeps the pure status enrichment + template
//    selection from Python; the ProgressStyles colour formatting
//    (ydl._format_text) is skipped.
//  - format_retries() returns a string ("inf" or the int); Python
//    returns 'inf' or an int.
//  - calc_eta() has two overloads for the two call shapes (rate /
//    remaining vs start / now / total / current); NO_DEFAULT is
//    std::nullopt.
//  - filesize_or_none() returns 0 for a missing file, like Python
//    (despite the name).
//  - sanitize_open() warns via write_debug when the file ends up
//    unlocked (LockingUnsupportedError.msg), like Python.
#pragma once

#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "infodict.hpp"
#include "networking.hpp"
#include "utils_misc.hpp"

namespace ytdlp {

// All YoutubeDL-facing calls, injected. Defaults are no-ops.
struct YdlHooks {
    std::function<void(const std::string&)> to_screen = [](const std::string&) {};
    std::function<void(const std::string&)> report_error = [](const std::string&) {};
    std::function<void(const std::string&)> report_warning = [](const std::string&) {};
    std::function<void(const std::string&, bool only_once)> write_debug =
        [](const std::string&, bool) {};
    std::function<void(const std::string&)> to_console_title = [](const std::string&) {};
    std::function<void(const std::string&)> to_stderr = [](const std::string&) {};
    std::function<void(const std::string&)> trouble = [](const std::string&) {};
    std::function<void(const std::string&)> deprecation_warning = [](const std::string&) {};
    std::function<void(const std::string&)> deprecated_feature = [](const std::string&) {};
    std::function<void(const std::string&)> report_file_already_downloaded =
        [](const std::string&) {};
    // ydl._parse_impersonate_targets: (available, requested).
    std::function<std::pair<std::optional<ImpersonateTarget>, std::vector<ImpersonateTarget>>(
        const Value&)>
        parse_impersonate_targets = [](const Value&) {
            return std::pair<std::optional<ImpersonateTarget>, std::vector<ImpersonateTarget>>{};
        };
    std::function<std::string(const std::vector<ImpersonateTarget>&)> unavailable_targets_message =
        [](const std::vector<ImpersonateTarget>&) { return std::string(); };
    // ydl.evaluate_outtmpl, minimal: %(key)s substitution over string /
    // number fields of the info dict; unknown keys stay verbatim.
    std::function<std::string(const std::string&, const Value&)> evaluate_outtmpl;
};

class FileDownloader {
public:
    static constexpr long long kTestFileSize = 10241;

    FileDownloader(YdlHooks hooks = YdlHooks(), Value params = Value::object({}));
    virtual ~FileDownloader() = default;

    // FD_NAME: class name minus trailing "FD", snake_cased.
    virtual std::string fd_name() const { return fd_name_from_class_name("FileDownloader"); }
    static std::string fd_name_from_class_name(const std::string& class_name);

    const Value& params() const { return params_; }
    const YdlHooks& hooks() const { return hooks_; }

    // ---- pure static helpers ----
    static std::string format_seconds(std::optional<double> seconds);
    static std::string format_eta(std::optional<double> seconds);
    static std::optional<double> calc_percent(double byte_counter,
                                              std::optional<double> data_len);
    static std::string format_percent(std::optional<double> percent);
    // calc_eta(rate, remaining): total is NO_DEFAULT.
    static std::optional<long long> calc_eta(double rate, double remaining);
    // calc_eta(start, now, total, current); now nullopt == time.time().
    static std::optional<long long> calc_eta(double start, std::optional<double> now,
                                             std::optional<double> total, double current);
    static std::optional<double> calc_speed(double start, double now, double bytes);
    static std::string format_speed(std::optional<double> speed);
    static std::string format_retries(double retries);
    static long long filesize_or_none(const std::string& filename);
    static int best_block_size(double elapsed_time, double bytes);
    // Deprecated in Python (emits a deprecation warning there); here it
    // just forwards to utils::parse_bytes.
    static std::optional<long long> parse_bytes(const std::string& bytestr);

    // ---- instance helpers ----
    // Sleep seconds slow_down() would sleep (0 when no limit); the
    // sleeping itself is in slow_down().
    static double slow_down_seconds(std::optional<double> rate_limit, double start_time,
                                    std::optional<double> now, double byte_counter);
    void slow_down(double start_time, std::optional<double> now, double byte_counter);

    std::string temp_name(const std::string& filename) const;
    std::string undo_temp_name(const std::string& filename) const;
    static std::string ytdl_filename(const std::string& filename);

    // File access with EACCES/EINVAL retries (file_access_retries=3).
    // Returns the opened file; warns when it ends up unlocked.
    OpenedFile sanitize_open(const std::string& filename, const std::string& open_mode);
    void try_remove(const std::string& filename);
    void try_rename(const std::string& old_filename, const std::string& new_filename);
    // Returns the parsed filetime, or nullopt when skipped / unparseable.
    std::optional<long long> try_utime(const std::string& filename,
                                       std::optional<std::string> last_modified_hdr);

    void report_destination(const std::string& filename);
    void report_resuming_byte(long long resume_len);
    void report_unable_to_resume();
    // frag_index nullopt == NO_DEFAULT (not a fragment download).
    void report_retry(const std::string& err, int count, int retries,
                      std::optional<long long> frag_index = std::nullopt, bool fatal = true);
    // Renders the default template and sends it to to_screen.
    virtual void report_progress_status(const Value& status, const std::string& default_template);
    // Enriches the status dict (like Python) then calls
    // report_progress_status with the selected template.
    void report_progress(Value status);
    virtual bool supports_manifest(const Value& manifest);

    // Returns {ret, downloaded}. real_download() is pure virtual.
    virtual std::pair<bool, bool> download(const std::string& filename, const Value& info_dict,
                                           bool subtitle = false);
    virtual bool real_download(const std::string& filename, const Value& info_dict) = 0;

    using ProgressHook = std::function<void(Value&)>;
    void add_progress_hook(ProgressHook ph);
    void hook_progress(Value& status, const Value& info_dict);

    void debug_cmd(const std::vector<std::string>& args,
                   std::optional<std::string> exe = std::nullopt);
    std::optional<ImpersonateTarget> get_impersonate_target(const Value& info_dict) const;

    // Typed param readers (params is an infodict Value).
    bool param_bool(const std::string& key, bool def = false) const;
    double param_number(const std::string& key, double def = 0) const;
    std::optional<double> param_opt_number(const std::string& key) const;
    std::optional<std::string> param_opt_string(const std::string& key) const;

protected:
    void to_screen(const std::string& msg) const { hooks_.to_screen(msg); }
    void report_error(const std::string& msg) const { hooks_.report_error(msg); }
    void report_warning(const std::string& msg) const { hooks_.report_warning(msg); }
    void write_debug(const std::string& msg, bool only_once = false) const {
        hooks_.write_debug(msg, only_once);
    }
    // One file-access attempt with retries; throws std::system_error
    // when the operation ultimately fails (fatal) or reports it (not fatal).
    template <typename F>
    void with_file_access_retry(const std::string& action, bool fatal, F&& func);

    YdlHooks hooks_;
    Value params_;
    std::vector<ProgressHook> progress_hooks_;

private:
    void finish_multiline_status() {}  // no-op: needs YoutubeDL printers
    std::mutex progress_delta_mutex_;
    std::chrono::steady_clock::time_point progress_delta_time_ =
        std::chrono::steady_clock::now();
};

// Minimal %(key)s substitution used by the default evaluate_outtmpl.
std::string substitute_outtmpl(const std::string& tmpl, const Value& info);

}  // namespace ytdlp
