// External downloaders: curl / axel / wget / aria2c / httpie / ffmpeg.
// Port of yt_dlp/downloader/external.py (593 lines).
//
// Execution is injected through ProcessRunner (tests use a fake; no
// test runs a real external binary).  Cookies come from an injected
// YoutubeDLCookieJar (nullptr = no cookies), mirroring ydl.cookiejar.
//
// Differences from Python (documented in README):
//  - ExternalFD.available() uses check_executable (real exec) like
//    Python; available_for(exe, opt, runner) is the injectable probe
//    used by tests and the registry.
//  - FFmpegFD piped input ('-' / 'pipe:' URLs, on_process_started):
//    ProcessRunner cannot stream stdin, so the process runs with
//    empty stdin.  Non-piped downloads are unaffected.

#pragma once

#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "cookies.hpp"
#include "downloader_fragment.hpp"
#include "infodict.hpp"
#include "pp_ffmpeg.hpp"
#include "process_runner.hpp"

namespace ytdlp {

enum class ExternalFeature {
    ToStdout,
    MultipleFormats,
};

// Features supported by a subclass (Python: SUPPORTED_FEATURES).
struct ExternalFeatures {
    bool to_stdout = false;
    bool multiple_formats = false;
};

class ExternalFD : public FragmentFD {
public:
    static constexpr const char* kAvailableOpt = "";

    ExternalFD(YdlHooks hooks = YdlHooks(), Value params = Value::object({}),
               UrlOpener urlopen = nullptr, ProcessRunner runner = default_process_runner(),
               std::shared_ptr<YoutubeDLCookieJar> cookiejar = nullptr,
               std::string exe_name = "");

    // Python: cls.__name__[:-2].lower() ('curl', 'axel', 'wget',
    // 'aria2c', 'http', 'ffmpeg', 'external').
    virtual std::string get_basename() const;
    // EXE_NAME (classproperty): usually == basename; HttpieFD uses 'http'.
    virtual std::string exe_name() const {
        return exe_name_.empty() ? get_basename() : exe_name_;
    }
    // Resolved executable path (set by available()); falls back to
    // exe_name().  make_cmd uses this as argv[0].
    virtual std::string exe() const {
        return exe_path_.empty() ? exe_name() : exe_path_;
    }

    // Supported protocols, e.g. ('http', 'https', 'ftp', 'ftps').
    virtual std::vector<std::string> supported_protocols() const;
    virtual ExternalFeatures supported_features() const { return {}; }

    // Python: available(path) classmethod (real exec via
    // check_executable).  available_for() is the injectable equivalent:
    // runs {exe, opt} through the runner; true when it starts (rc != -1).
    virtual bool available() const;
    static bool available_for(const std::string& exe, const std::string& opt,
                              const ProcessRunner& runner);
    // AVAILABLE_OPT per subclass ('-V', '--version', '-v', ...).
    virtual const char* available_opt() const { return kAvailableOpt; }

    // Python: supports(info_dict) classmethod.
    virtual bool supports(const Value& info_dict) const;
    virtual bool can_download(const Value& info_dict) const;

    bool real_download(const std::string& filename, const Value& info_dict) override;

    // Either override this or implement make_cmd (Python: _call_downloader).
    // Returns the process return code (0 = success).
    virtual int call_downloader(const std::string& tmpfilename, const Value& info_dict);

    // _make_cmd: build the command line for tmpfilename/info_dict.
    virtual std::vector<std::string> make_cmd(const std::string& tmpfilename,
                                              const Value& info_dict) = 0;

    // _call_process: run cmd; returns (stdout, stderr, returncode).
    // Base: runner with stderr captured when capture_stderr_ is set.
    virtual ProcessResult call_process(const std::vector<std::string>& cmd,
                                       const Value& info_dict);

    // _write_cookies: save the jar (to its filename, or to a fresh temp
    // file when the jar has no filename) and return the path.
    std::string write_cookies();

    // Option helpers (Python: _option / _bool_option / _valueless_option).
    std::vector<std::string> option(const std::string& command_option, const std::string& param,
                                    const std::optional<std::string>& separator = std::nullopt) const;
    std::vector<std::string> bool_option(const std::string& command_option,
                                         const std::string& param,
                                         const std::string& true_value = "true",
                                         const std::string& false_value = "false",
                                         const std::optional<std::string>& separator = std::nullopt) const;
    std::vector<std::string> valueless_option(const std::string& command_option,
                                              const std::string& param,
                                              const Value& expected_value = Value(true)) const;

    // _configuration_args(keys): external_downloader_args lookup for
    // this downloader (see utils._configuration_args).
    std::vector<std::string> configuration_args(
        const std::vector<std::string>& keys = {}) const;

    const std::shared_ptr<YoutubeDLCookieJar>& cookiejar() const { return cookiejar_; }
    const ProcessRunner& runner() const { return runner_; }

protected:
    void debug_cmd(const std::vector<std::string>& cmd) const;
    std::optional<std::string> cookie_header(const std::string& url) const;
    std::vector<Cookie> cookies_for_url(const std::string& url) const;

    ProcessRunner runner_;
    std::shared_ptr<YoutubeDLCookieJar> cookiejar_;
    std::string exe_name_;
    mutable std::string exe_path_;  // set by available()
    bool capture_stderr_ = true;
    std::string cookies_tempfile_;
};

class CurlFD : public ExternalFD {
public:
    static constexpr const char* kAvailableOpt = "-V";
    static const std::tuple<int, int> kMinVersionForStdinCookies;

    CurlFD(YdlHooks hooks = YdlHooks(), Value params = Value::object({}),
           UrlOpener urlopen = nullptr, ProcessRunner runner = default_process_runner(),
           std::shared_ptr<YoutubeDLCookieJar> cookiejar = nullptr);

    std::string get_basename() const override { return "curl"; }
    const char* available_opt() const override { return kAvailableOpt; }
    bool available() const override;
    // Parses `curl -V` output; sets curl_version_.  Returns the path
    // ("" when unavailable).  Injectable version of available().
    std::string available_with_runner(const ProcessRunner& runner) const;

    std::vector<std::string> make_cmd(const std::string& tmpfilename,
                                      const Value& info_dict) override;
    ProcessResult call_process(const std::vector<std::string>& cmd,
                               const Value& info_dict) override;

    const std::tuple<int, int>& curl_version() const { return curl_version_; }

private:
    mutable std::tuple<int, int> curl_version_ = {0, 0};
};

class AxelFD : public ExternalFD {
public:
    static constexpr const char* kAvailableOpt = "-V";
    using ExternalFD::ExternalFD;
    std::string get_basename() const override { return "axel"; }
    const char* available_opt() const override { return kAvailableOpt; }
    std::vector<std::string> make_cmd(const std::string& tmpfilename,
                                      const Value& info_dict) override;
};

class WgetFD : public ExternalFD {
public:
    static constexpr const char* kAvailableOpt = "--version";
    using ExternalFD::ExternalFD;
    std::string get_basename() const override { return "wget"; }
    const char* available_opt() const override { return kAvailableOpt; }
    std::vector<std::string> make_cmd(const std::string& tmpfilename,
                                      const Value& info_dict) override;
};

class Aria2cFD : public ExternalFD {
public:
    static constexpr const char* kAvailableOpt = "-v";
    using ExternalFD::ExternalFD;
    std::string get_basename() const override { return "aria2c"; }
    const char* available_opt() const override { return kAvailableOpt; }
    static std::string aria2c_filename(const std::string& fn);
    std::vector<std::string> make_cmd(const std::string& tmpfilename,
                                      const Value& info_dict) override;
};

class HttpieFD : public ExternalFD {
public:
    static constexpr const char* kAvailableOpt = "--version";
    using ExternalFD::ExternalFD;
    std::string get_basename() const override { return "httpie"; }
    const char* available_opt() const override { return kAvailableOpt; }
    std::string exe_name() const override { return "http"; }
    std::vector<std::string> make_cmd(const std::string& tmpfilename,
                                      const Value& info_dict) override;
};

class FFmpegFD : public ExternalFD {
public:
    using ExternalFD::ExternalFD;
    std::string get_basename() const override { return "ffmpeg"; }
    std::vector<std::string> supported_protocols() const override;
    ExternalFeatures supported_features() const override { return {true, true}; }
    bool available() const override;
    bool can_download(const Value& info_dict) const override;

    // Python: can_merge_formats(info_dict, params) classmethod.
    // The static form builds a throwaway FFmpegFD (with the given
    // runner) for the availability probe; the instance form reuses this.
    bool can_merge_formats(const Value& info_dict) const;
    static bool can_merge_formats(const Value& info_dict, const Value& params,
                                  const ProcessRunner& runner);

    int call_downloader(const std::string& tmpfilename, const Value& info_dict) override;
    // _make_cmd is unused for FFmpegFD (call_downloader builds the
    // ffmpeg command itself); throws if called.
    std::vector<std::string> make_cmd(const std::string& tmpfilename,
                                      const Value& info_dict) override;

    // Build the ffmpeg argument list (without the executable); exposed
    // for tests.  Needs an FFmpegPostProcessor for executable/version.
    std::vector<std::string> ffmpeg_args(const std::string& tmpfilename, const Value& info_dict,
                                         FFmpegPostProcessor& ffpp) const;
};

// _BY_NAME / list_external_downloaders / get_external_downloader.
std::vector<std::string> list_external_downloaders();
// Name -> basename ('curl', 'axel', 'wget', 'aria2c', 'httpie',
// 'ffmpeg'), or nullopt when unsupported.  Matches Python's
// get_external_downloader (by basename, then by EXE_NAME substring).
std::optional<std::string> get_external_downloader_name(const std::string& external_downloader);

}  // namespace ytdlp
