// Port of yt_dlp/postprocessor/exec.py. See the header.
#include "pp_exec.hpp"

#include <cstdlib>
#include <sys/wait.h>

namespace ytdlp {

int run_shell_command(const std::string& cmd) {
    int rc = std::system(cmd.c_str());
    if (rc == -1) return 1;
    if (WIFEXITED(rc)) return WEXITSTATUS(rc);
    return 1;
}

ExecPP::ExecPP(PpYdl* ydl, std::vector<std::string> exec_cmd, CommandRunner runner)
    : PostProcessor(ydl, "Exec"), exec_cmd_(std::move(exec_cmd)), runner_(std::move(runner)) {
    // Python validates the commands in set_downloader() via
    // prepare_outtmpl(cmd, {}, _exec=True); that check lives in core
    // (see the header). Nothing to do here.
}

std::string ExecPP::parse_cmd(const std::string& cmd, const Value& info) {
    if (ydl_ && ydl_->prepare_outtmpl) {
        auto [tmpl, tmpl_dict] = ydl_->prepare_outtmpl(cmd, info, true);
        if (!tmpl_dict.empty()) {
            std::string escaped = ydl_->escape_outtmpl ? ydl_->escape_outtmpl(tmpl) : tmpl;
            // Python: escape_outtmpl(tmpl) % tmpl_dict ( %-formatting ).
            std::string out;
            for (size_t i = 0; i < escaped.size();) {
                if (escaped[i] == '%' && i + 1 < escaped.size() && escaped[i + 1] == '(') {
                    size_t close = escaped.find(')', i + 2);
                    if (close != std::string::npos) {
                        std::string key = escaped.substr(i + 2, close - (i + 2));
                        auto it = tmpl_dict.find(key);
                        if (it != tmpl_dict.end()) {
                            out += it->second;
                            // Skip flags/width/precision up to the single
                            // conversion letter (q/s/d/f/B/S/j/...).
                            size_t j = close + 1;
                            while (j < escaped.size() && escaped[j] != '%' &&
                                   !((escaped[j] >= 'a' && escaped[j] <= 'z') ||
                                     (escaped[j] >= 'A' && escaped[j] <= 'Z'))) {
                                ++j;
                            }
                            if (j < escaped.size() && escaped[j] != '%') ++j;
                            i = j;
                            continue;
                        }
                    }
                }
                if (escaped[i] == '%' && i + 1 < escaped.size() && escaped[i + 1] == '%') {
                    out += '%';
                    i += 2;
                    continue;
                }
                out += escaped[i++];
            }
            return out;
        }
    }
    std::string filepath = info.get_string("filepath", info.get_string("_filename"));
    if (!filepath.empty()) {
        std::string c = cmd;
        if (c.find("{}") == std::string::npos) c += " {}";
        std::string quoted = shell_quote({filepath});
        size_t pos = 0;
        while ((pos = c.find("{}", pos)) != std::string::npos) {
            c.replace(pos, 2, quoted);
            pos += quoted.size();
        }
        return c;
    }
    return cmd;
}

std::pair<std::vector<std::string>, Value> ExecPP::run_impl(Value info) {
    for (const auto& tmpl : exec_cmd_) {
        std::string cmd = parse_cmd(tmpl, info);
        to_screen("Executing command: " + cmd);
        int return_code = runner_(cmd);
        if (return_code != 0) {
            throw PostProcessingError("Command returned error code " +
                                      std::to_string(return_code));
        }
    }
    return {{}, std::move(info)};
}

ExecAfterDownloadPP::ExecAfterDownloadPP(PpYdl* ydl, std::vector<std::string> exec_cmd,
                                         CommandRunner runner)
    : ExecPP(ydl, std::move(exec_cmd), std::move(runner)) {
    pp_name_ = "ExecAfterDownload";
    deprecation_warning("yt_dlp.postprocessor.ExecAfterDownloadPP is deprecated "
                        "and may be removed in a future version. Use "
                        "yt_dlp.postprocessor.ExecPP instead");
}

}  // namespace ytdlp
