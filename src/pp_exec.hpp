// Port of yt_dlp/postprocessor/exec.py (49 lines).
// YoutubeDL.prepare_outtmpl / escape_outtmpl are core, so they arrive
// through PpYdl (see postprocessor.hpp). The command runner is injected:
// the default runs the shell command via std::system(); tests inject a
// fake that records the command. ExecAfterDownloadPP is deprecated in
// Python; it is kept here as a thin alias class for the same reason.
// Differences from Python (deliberate):
//  - The unsafe-expansion validation in set_downloader() lives in
//    YoutubeDL.prepare_outtmpl(cmd, {}, _exec=True), i.e. in core, so
//    it is NOT re-implemented here. A PpYdl whose prepare_outtmpl throws
//    UnsafeExecExpansionError on unsafe templates gives the same
//    behaviour; a permissive PpYdl accepts everything.
#pragma once

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "infodict.hpp"
#include "postprocessor.hpp"

namespace ytdlp {

// Runs a shell command, returns its exit code (0 = success).
using CommandRunner = std::function<int(const std::string& cmd)>;

int run_shell_command(const std::string& cmd);

class ExecPP : public PostProcessor {
public:
    ExecPP(PpYdl* ydl, std::vector<std::string> exec_cmd,
           CommandRunner runner = run_shell_command);

    // parse_cmd(cmd, info): outtmpl replacements when present, else the
    // '{}' filepath substitution (with ' {}' appended when absent).
    std::string parse_cmd(const std::string& cmd, const Value& info);

    std::pair<std::vector<std::string>, Value> run_impl(Value info) override;

    const std::vector<std::string>& exec_cmd() const { return exec_cmd_; }

private:
    std::vector<std::string> exec_cmd_;
    CommandRunner runner_;
};

// Deprecated alias (Python: ExecAfterDownloadPP).
class ExecAfterDownloadPP : public ExecPP {
public:
    ExecAfterDownloadPP(PpYdl* ydl, std::vector<std::string> exec_cmd,
                        CommandRunner runner = run_shell_command);
};

}  // namespace ytdlp
