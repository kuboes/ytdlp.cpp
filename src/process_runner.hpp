// Shared child-process runner (Python's Popen.run), used by the
// external downloaders and FFmpegPostProcessor. The runner is
// injected (tests use a fake); the default is fork/exec on POSIX.
//
// Differences from Python (deliberate):
//  - run_process returns returncode -1 (instead of raising OSError)
//    when the binary cannot be started, so callers can treat it as
//    "not found" (like check_executable's probe).
//  - `text` mode: stdout/stderr are returned as std::string (bytes
//    in Python when text=False); callers that need bytes use the
//    string as a byte container.
#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace ytdlp {

struct ProcessResult {
    std::string stdout_text;
    std::string stderr_text;
    int returncode = 0;  // -1 when the process could not be started
};

struct ProcessOptions {
    std::optional<std::string> stdin_data;  // written to stdin, then closed
    bool capture_stdout = true;
    bool capture_stderr = true;
    std::map<std::string, std::string> env_extra;  // added to the environment
};

using ProcessRunner = std::function<ProcessResult(const std::vector<std::string>& cmd,
                                                  const ProcessOptions& opts)>;

// Default runner: fork/exec with pipes (POSIX).
ProcessResult run_process(const std::vector<std::string>& cmd, const ProcessOptions& opts = {});

inline ProcessRunner default_process_runner() {
    return [](const std::vector<std::string>& cmd, const ProcessOptions& opts) {
        return run_process(cmd, opts);
    };
}

}  // namespace ytdlp
