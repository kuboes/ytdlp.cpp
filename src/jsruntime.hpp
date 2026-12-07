// Port of yt_dlp/utils/_jsruntime.py (153 lines).
// The version probe is injected: ExeVersionProvider maps
// (exe, args, ignore_return_code) to the merged stdout+stderr output,
// or nullopt when the executable is missing or exits non-zero (and the
// return code is not ignored). The default provider runs the real
// executable via fork/exec (POSIX only).
// Differences from Python (deliberate):
//  - _find_exe(): the Windows branch (PATHEXT search, frozen exe dir)
//    is not ported. On POSIX the scripts-dir check is skipped and the
//    basename is returned; the provider resolves it through PATH.
//  - _determine_runtime_path() / _find_exe() are member helpers of
//    JsRuntime (they only depend on the configured path).
//  - detect_exe_version() uses std::regex (ECMAScript); the four
//    patterns from _jsruntime.py are used verbatim.
//  - version_tuple(lenient=True): a part that does not parse as an int
//    becomes -1 (Python int_or_none(default=-1)); underscores and
//    surrounding whitespace are not accepted here.
//  - The real provider redirects stdin from /dev/null (Python uses a
//    PIPE that is never written to); stdout and stderr are merged,
//    like Python's stderr=STDOUT.
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace ytdlp {

// nullopt: exe missing, or non-zero exit when !ignore_return_code.
using ExeVersionProvider = std::function<std::optional<std::string>(
    const std::string& exe, const std::vector<std::string>& args, bool ignore_return_code)>;

// Default provider: fork/exec, merged stdout+stderr, stdin from /dev/null.
std::optional<std::string> run_exe_version_output(
    const std::string& exe, const std::vector<std::string>& args, bool ignore_return_code);

// First capturing group of the regex, or `unrecognized` when no match.
// The pattern is anchored the way Python's re.search() anchors ^
// (start of string only, no MULTILINE). An empty `version_re` means
// Python's default r'version\s+([-0-9._a-zA-Z]+)'.
std::string detect_exe_version(const std::string& output, const std::string& version_re = "",
                               const std::string& unrecognized = "present");

// version_tuple(v, lenient=True): split on '-' and '.', unparsable -> -1.
std::vector<long long> version_tuple_lenient(const std::string& v);
// Lexicographic compare; shorter is smaller when it is a prefix.
int version_tuple_compare(const std::vector<long long>& a, const std::vector<long long>& b);

struct JsRuntimeInfo {
    std::string name;
    std::string path;
    std::string version;
    std::vector<long long> version_tuple;
    bool supported = true;
};

class JsRuntime {
public:
    explicit JsRuntime(std::optional<std::string> path = std::nullopt,
                       ExeVersionProvider provider = run_exe_version_output);
    virtual ~JsRuntime() = default;

    // Cached like Python's functools.cached_property.
    std::optional<JsRuntimeInfo> info();

protected:
    virtual std::optional<JsRuntimeInfo> compute_info() = 0;

    // _determine_runtime_path(path, basename) / _find_exe(basename).
    std::string runtime_path(const std::string& basename) const;
    std::optional<std::string> exe_output(const std::string& path,
                                          std::vector<std::string> args,
                                          bool ignore_return_code = false) const;

    std::optional<std::string> path_;
    ExeVersionProvider provider_;

private:
    std::optional<std::optional<JsRuntimeInfo>> cached_;
};

class DenoJsRuntime : public JsRuntime {
public:
    using JsRuntime::JsRuntime;
protected:
    std::optional<JsRuntimeInfo> compute_info() override;
};

class BunJsRuntime : public JsRuntime {
public:
    using JsRuntime::JsRuntime;
protected:
    std::optional<JsRuntimeInfo> compute_info() override;
};

class NodeJsRuntime : public JsRuntime {
public:
    using JsRuntime::JsRuntime;
protected:
    std::optional<JsRuntimeInfo> compute_info() override;
};

class QuickJsRuntime : public JsRuntime {
public:
    using JsRuntime::JsRuntime;
protected:
    std::optional<JsRuntimeInfo> compute_info() override;
};

}  // namespace ytdlp
