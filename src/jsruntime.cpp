// Port of yt_dlp/utils/_jsruntime.py (153 lines). See the header for
// the deliberate differences from Python.
#include "jsruntime.hpp"

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <regex>
#include <stdexcept>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

namespace ytdlp {
namespace {

bool is_dir(const std::string& path) {
    struct stat st {};
    return ::stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

}  // namespace

// ---------- version helpers ----------

std::vector<long long> version_tuple_lenient(const std::string& v) {
    std::vector<long long> out;
    size_t start = 0;
    while (true) {
        size_t end = v.find_first_of("-.", start);
        std::string part = v.substr(start, end == std::string::npos ? std::string::npos : end - start);
        long long val = -1;
        if (!part.empty()) {
            try {
                size_t used = 0;
                long long parsed = std::stoll(part, &used);
                if (used == part.size()) val = parsed;
            } catch (...) {
                val = -1;
            }
        }
        out.push_back(val);
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return out;
}

int version_tuple_compare(const std::vector<long long>& a, const std::vector<long long>& b) {
    size_t n = std::min(a.size(), b.size());
    for (size_t i = 0; i < n; ++i) {
        if (a[i] != b[i]) return a[i] < b[i] ? -1 : 1;
    }
    if (a.size() == b.size()) return 0;
    return a.size() < b.size() ? -1 : 1;
}

std::string detect_exe_version(const std::string& output, const std::string& version_re,
                               const std::string& unrecognized) {
    // Python default when version_re is None/empty:
    // r'version\s+([-0-9._a-zA-Z]+)'.
    std::string pat = version_re.empty() ? R"(version\s+([-0-9._a-zA-Z]+))" : version_re;
    std::regex re(pat);
    std::smatch m;
    if (std::regex_search(output, m, re) && m.size() > 1) {
        return m[1].str();
    }
    return unrecognized;
}

// ---------- real provider ----------

std::optional<std::string> run_exe_version_output(
    const std::string& exe, const std::vector<std::string>& args, bool ignore_return_code) {
    int out_pipe[2];
    int err_pipe[2];
    if (::pipe(out_pipe) != 0) return std::nullopt;
    if (::pipe(err_pipe) != 0) {
        ::close(out_pipe[0]);
        ::close(out_pipe[1]);
        return std::nullopt;
    }
    // err_pipe is CLOEXEC: the child writes errno into it only when
    // execvp() fails; a clean exec closes it, so the parent reads EOF.
    ::fcntl(err_pipe[1], F_SETFD, FD_CLOEXEC);
    pid_t pid = ::fork();
    if (pid < 0) {
        ::close(out_pipe[0]);
        ::close(out_pipe[1]);
        ::close(err_pipe[0]);
        ::close(err_pipe[1]);
        return std::nullopt;
    }
    if (pid == 0) {
        ::close(out_pipe[0]);
        ::close(err_pipe[0]);
        int devnull = ::open("/dev/null", O_RDONLY);
        if (devnull >= 0) {
            ::dup2(devnull, STDIN_FILENO);
            ::close(devnull);
        }
        ::dup2(out_pipe[1], STDOUT_FILENO);
        ::dup2(out_pipe[1], STDERR_FILENO);
        ::close(out_pipe[1]);
        std::vector<char*> argv;
        argv.push_back(const_cast<char*>(exe.c_str()));
        for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
        argv.push_back(nullptr);
        ::execvp(exe.c_str(), argv.data());
        int e = errno;
        ssize_t written = ::write(err_pipe[1], &e, sizeof(e));
        (void)written;
        ::_exit(127);
    }
    ::close(out_pipe[1]);
    ::close(err_pipe[1]);
    std::string output;
    char buf[4096];
    ssize_t n;
    while ((n = ::read(out_pipe[0], buf, sizeof(buf))) > 0) {
        output.append(buf, static_cast<size_t>(n));
    }
    ::close(out_pipe[0]);
    int child_errno = 0;
    ssize_t er = ::read(err_pipe[0], &child_errno, sizeof(child_errno));
    ::close(err_pipe[0]);
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    if (er == static_cast<ssize_t>(sizeof(child_errno))) {
        return std::nullopt;  // OSError: executable not found / not runnable
    }
    if (!ignore_return_code) {
        if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) return std::nullopt;
    }
    return output;
}

// ---------- JsRuntime ----------

JsRuntime::JsRuntime(std::optional<std::string> path, ExeVersionProvider provider)
    : path_(std::move(path)), provider_(std::move(provider)) {}

std::optional<JsRuntimeInfo> JsRuntime::info() {
    if (!cached_.has_value()) cached_ = compute_info();
    return *cached_;
}

std::string JsRuntime::runtime_path(const std::string& basename) const {
    if (!path_.has_value() || path_->empty()) {
        return basename;  // _find_exe: POSIX returns the basename
    }
    if (is_dir(*path_)) {
        std::string dir = *path_;
        if (!dir.empty() && dir.back() != '/') dir += '/';
        return dir + basename;
    }
    return *path_;
}

std::optional<std::string> JsRuntime::exe_output(const std::string& path,
                                                 std::vector<std::string> args,
                                                 bool ignore_return_code) const {
    return provider_(path, std::move(args), ignore_return_code);
}

std::optional<JsRuntimeInfo> DenoJsRuntime::compute_info() {
    std::string path = runtime_path("deno");
    auto out = exe_output(path, {"--version"});
    if (!out.has_value() || out->empty()) return std::nullopt;
    std::string version = detect_exe_version(*out, R"(^deno (\S+))", "unknown");
    std::vector<long long> vt = version_tuple_lenient(version);
    return JsRuntimeInfo{"deno", path, version, vt,
                         version_tuple_compare(vt, {2, 3, 0}) >= 0};
}

std::optional<JsRuntimeInfo> BunJsRuntime::compute_info() {
    std::string path = runtime_path("bun");
    auto out = exe_output(path, {"--version"});
    if (!out.has_value() || out->empty()) return std::nullopt;
    std::string version = detect_exe_version(*out, R"(^(\S+))", "unknown");
    std::vector<long long> vt = version_tuple_lenient(version);
    return JsRuntimeInfo{"bun", path, version, vt,
                         version_tuple_compare(vt, {1, 2, 11}) >= 0};
}

std::optional<JsRuntimeInfo> NodeJsRuntime::compute_info() {
    std::string path = runtime_path("node");
    auto out = exe_output(path, {"--version"});
    if (!out.has_value() || out->empty()) return std::nullopt;
    std::string version = detect_exe_version(*out, R"(^v(\S+))", "unknown");
    std::vector<long long> vt = version_tuple_lenient(version);
    return JsRuntimeInfo{"node", path, version, vt,
                         version_tuple_compare(vt, {22, 0, 0}) >= 0};
}

std::optional<JsRuntimeInfo> QuickJsRuntime::compute_info() {
    std::string path = runtime_path("qjs");
    // quickjs has no --version; --help exits 1.
    auto out = exe_output(path, {"--help"}, true);
    if (!out.has_value() || out->empty()) return std::nullopt;
    bool is_ng = out->find("QuickJS-ng") != std::string::npos;
    std::string version =
        detect_exe_version(*out, R"(^QuickJS(?:-ng)?\s+version\s+(\S+))", "unknown");
    std::vector<long long> vt = version_tuple_lenient(version);
    if (is_ng) {
        return JsRuntimeInfo{"quickjs-ng", path, version, vt,
                             version_tuple_compare(vt, {0}) > 0};
    }
    return JsRuntimeInfo{"quickjs", path, version, vt,
                         version_tuple_compare(vt, {2023, 12, 9}) >= 0};
}

}  // namespace ytdlp
