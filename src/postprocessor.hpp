// Port of yt_dlp/postprocessor/common.py (215 lines).
// YoutubeDL itself is core and is NOT ported: everything the base class
// needs from the downloader arrives through the small PpYdl struct of
// callbacks below (same injection pattern as update.cpp's Downloader).
// Differences from Python (deliberate):
//  - PostProcessorMetaClass.run_wrapper (started/finished progress hooks)
//    is a plain call inside run_wrapped(); subclasses implement run_impl().
//  - _download_json() retries without sleeping (RetryManager's sleep is
//    skipped; the retry count and error reporting are kept).
//  - report_progress() only keeps the _default_template computation and
//    the postprocess / postprocess-title template evaluation through PpYdl
//    callbacks; there is no console-title handling without a downloader.
//  - _configuration_args() works on the params Value (postprocessor_args
//    is a JSON-shaped object); the list-form backward compat of
//    cli_configuration_args() returns the list as-is.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "infodict.hpp"
#include "update.hpp"
#include "utils_errors.hpp"

namespace ytdlp {

// (PostProcessingError, XAttrMetadataError, XAttrUnavailableError and
// SameFileError live in utils_errors.hpp; this header used to define
// its own copies, which clashed in any TU including both.)

// Minimal YoutubeDL surface used by postprocessors.
struct PpYdl {
    std::function<void(const std::string&)> to_screen = [](const std::string&) {};
    std::function<void(const std::string&)> report_warning = [](const std::string&) {};
    std::function<void(const std::string&)> write_debug = [](const std::string&) {};
    std::function<void(const std::string&)> deprecation_warning = [](const std::string&) {};
    // Params as a JSON-shaped object (simulate / overwrites /
    // postprocessor_args / compat_opts / extractor_retries / ...).
    Value params = Value::object({});
    // prepare_outtmpl(cmd, info, exec): returns (template, replacements).
    // An empty replacements map means "no replacements".
    std::function<std::pair<std::string, std::map<std::string, std::string>>(
        const std::string&, const Value&, bool)>
        prepare_outtmpl;
    std::function<std::string(const std::string&)> escape_outtmpl;
    // evaluate_outtmpl(template, info): outtmpl substitution.
    std::function<std::string(const std::string&, const Value&)> evaluate_outtmpl;
    // Raw HTTP GET used by _download_json (nullptr: no network).
    Downloader urlopen;
    // Delete downloaded files (nullptr: direct unlink).
    std::function<void(const std::vector<std::string>&)> delete_downloaded_files;
    // YoutubeDL.prepare_filename(info, dir_type) (ffmpeg PPs: 'chapter',
    // 'pl_video', 'infojson'). Default: "" (caller falls back).
    std::function<std::string(const Value&, const std::string&)> prepare_filename =
        [](const Value&, const std::string&) { return std::string(); };
    // YoutubeDL._ensure_dir_exists(path). Default: true.
    std::function<bool(const std::string&)> ensure_dir_exists =
        [](const std::string&) { return true; };
    // YoutubeDL.sanitize_info(info, clean). Default: identity.
    std::function<Value(const Value&, bool)> sanitize_info =
        [](const Value& info, bool) { return info; };
    // YoutubeDL._playlist_infodict(info). Default: empty object.
    std::function<Value(const Value&)> playlist_infodict =
        [](const Value&) { return Value::object({}); };

    Value get_param(const std::string& name, Value def = Value()) const;
    bool has_compat_opt(const std::string& name) const;
};

// Progress-hook status, mirroring the dicts PostProcessor._hook_progress
// builds ('status' / 'info_dict' / 'postprocessor' plus extras).
using ProgressHook = std::function<void(const Value&)>;

class PostProcessor {
public:
    explicit PostProcessor(PpYdl* ydl, std::string pp_name);
    virtual ~PostProcessor() = default;

    // Python pp_key(): class name minus trailing 'PP', minus a leading
    // 'FFmpeg'. Here the name is supplied by the subclass (see header
    // comment); pp_key() returns it.
    virtual std::string pp_key() const { return pp_name_; }

    void set_downloader(PpYdl* ydl);
    void add_progress_hook(ProgressHook ph) { progress_hooks_.push_back(std::move(ph)); }

    // run() with the started/finished hooks (PostProcessorMetaClass).
    // Returns (files_to_delete, updated_info).
    std::pair<std::vector<std::string>, Value> run_wrapped(Value info);
    virtual std::pair<std::vector<std::string>, Value> run_impl(Value info);

    void to_screen(const std::string& text, bool prefix = true);
    void report_warning(const std::string& text);
    void write_debug(const std::string& text);
    void deprecation_warning(const std::string& msg);
    void try_utime(const std::string& path, double atime, double mtime,
                   const std::string& errnote = "Cannot update utime of file");

    Value get_param(const std::string& name, Value def = Value()) const {
        return ydl_ ? ydl_->get_param(name, std::move(def)) : def;
    }

    // _configuration_args(pp_key, postprocessor_args, exe, keys, default).
    std::vector<std::string> configuration_args(const std::string& exe,
                                                const std::vector<std::string>& keys = {},
                                                std::vector<std::string> def = {});

    // _download_json(url, expected_http_errors=(404,)): nullopt on an
    // expected HTTP error, throws PostProcessingError otherwise.
    std::optional<Value> download_json(const std::string& url,
                                       const std::vector<int>& expected_http_errors = {404});

protected:
    PpYdl* ydl_ = nullptr;
    std::string pp_name_;
    std::vector<ProgressHook> progress_hooks_;

    void hook_progress(const std::string& status, const Value& info_dict);
    void delete_downloaded_files(const std::vector<std::string>& files);
};

// _restrict_to(video, audio, images, simulated): true when the PP may run.
bool restrict_to(const PpYdl* ydl, const Value& info, bool video = true, bool audio = true,
                 bool images = true, bool simulated = true);

// ---- small utils/_utils.py helpers used by the PPs (pure ports) ----

// 'YYYYMMDD' -> 'YYYY-MM-DD', anything else unchanged.
std::string hyphenate_date(const std::string& date_str);
// shlex.join on POSIX (shell_quote(args, shell=True) path).
std::string shell_quote(const std::vector<std::string>& args);
// 'file.ext' + '.temp' -> 'file.temp.ext' (prepend_extension).
std::string prepend_extension(const std::string& filename, const std::string& ext);
// orderedSet for strings (dedup, order kept).
std::vector<std::string> ordered_set(const std::vector<std::string>& items);
// cli_configuration_args(argdict, keys, default, use_compat): argdict is
// a JSON object (or a JSON array for the backward-compat list form).
std::vector<std::string> cli_configuration_args(
    const Value& argdict, const std::vector<std::vector<std::string>>& keys,
    std::vector<std::string> def = {}, bool use_compat = true);

// write_xattr(path, key, value): setxattr(2) on POSIX. Throws
// XAttrMetadataError / XAttrUnavailableError like Python.
void write_xattr(const std::string& path, const std::string& key,
                 const std::vector<uint8_t>& value);

// Lowercase hex SHA-256 of the input (sponsorblock.py).
std::string sha256_hex(const std::string& input);
// urllib.parse.urlencode for a list of (key, value) pairs.
std::string url_encode(const std::vector<std::pair<std::string, std::string>>& pairs);

}  // namespace ytdlp
