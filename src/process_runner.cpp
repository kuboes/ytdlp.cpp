// Default fork/exec process runner (POSIX).
#include "process_runner.hpp"

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

namespace ytdlp {

ProcessResult run_process(const std::vector<std::string>& cmd, const ProcessOptions& opts) {
    ProcessResult result;
    if (cmd.empty()) {
        result.returncode = -1;
        return result;
    }
    int out_pipe[2] = {-1, -1};
    int err_pipe[2] = {-1, -1};
    int in_pipe[2] = {-1, -1};
    int exec_pipe[2] = {-1, -1};  // child reports exec errno; EOF == exec ok
    if (opts.capture_stdout && pipe(out_pipe) != 0) {
        result.returncode = -1;
        return result;
    }
    if (opts.capture_stderr && pipe(err_pipe) != 0) {
        result.returncode = -1;
        return result;
    }
    if (opts.stdin_data && pipe(in_pipe) != 0) {
        result.returncode = -1;
        return result;
    }
    if (pipe(exec_pipe) != 0) {
        result.returncode = -1;
        return result;
    }
    fcntl(exec_pipe[1], F_SETFD, FD_CLOEXEC);
    pid_t pid = fork();
    if (pid < 0) {
        result.returncode = -1;
        return result;
    }
    if (pid == 0) {
        // Child.
        if (opts.capture_stdout) {
            dup2(out_pipe[1], STDOUT_FILENO);
        }
        if (opts.capture_stderr) {
            dup2(err_pipe[1], STDERR_FILENO);
        }
        if (opts.stdin_data) {
            dup2(in_pipe[0], STDIN_FILENO);
        } else {
            int devnull = open("/dev/null", O_RDONLY);
            if (devnull >= 0) dup2(devnull, STDIN_FILENO);
        }
        if (out_pipe[0] >= 0) close(out_pipe[0]);
        if (out_pipe[1] >= 0) close(out_pipe[1]);
        if (err_pipe[0] >= 0) close(err_pipe[0]);
        if (err_pipe[1] >= 0) close(err_pipe[1]);
        if (in_pipe[0] >= 0) close(in_pipe[0]);
        if (in_pipe[1] >= 0) close(in_pipe[1]);
        close(exec_pipe[0]);
        if (!opts.env_extra.empty()) {
            for (const auto& kv : opts.env_extra) setenv(kv.first.c_str(), kv.second.c_str(), 1);
        }
        std::vector<const char*> argv;
        for (const auto& a : cmd) argv.push_back(a.c_str());
        argv.push_back(nullptr);
        execvp(cmd[0].c_str(), const_cast<char* const*>(argv.data()));
        // exec failed: report errno to the parent, then exit.
        int e = errno;
        (void)::write(exec_pipe[1], &e, sizeof(e));
        _exit(127);
    }
    // Parent.
    close(exec_pipe[1]);
    {
        // exec error (or EOF when exec succeeded).
        int exec_errno = 0;
        ssize_t n = ::read(exec_pipe[0], &exec_errno, sizeof(exec_errno));
        close(exec_pipe[0]);
        if (n > 0) {
            // Child failed to exec; reap it and report "not started".
            int status = 0;
            waitpid(pid, &status, 0);
            if (out_pipe[1] >= 0) close(out_pipe[1]);
            if (err_pipe[1] >= 0) close(err_pipe[1]);
            if (in_pipe[0] >= 0) close(in_pipe[0]);
            if (out_pipe[0] >= 0) close(out_pipe[0]);
            if (err_pipe[0] >= 0) close(err_pipe[0]);
            if (in_pipe[1] >= 0) close(in_pipe[1]);
            result.returncode = -1;
            return result;
        }
    }
    if (out_pipe[1] >= 0) close(out_pipe[1]);
    if (err_pipe[1] >= 0) close(err_pipe[1]);
    if (in_pipe[0] >= 0) close(in_pipe[0]);

    std::string stdin_left = opts.stdin_data.value_or("");
    size_t stdin_off = 0;
    int out_fd = opts.capture_stdout ? out_pipe[0] : -1;
    int err_fd = opts.capture_stderr ? err_pipe[0] : -1;
    int in_fd = opts.stdin_data ? in_pipe[1] : -1;
    bool child_done = false;
    int status = 0;
    while (out_fd >= 0 || err_fd >= 0 || in_fd >= 0 || !child_done) {
        struct pollfd pfds[3];
        int n = 0;
        if (out_fd >= 0) {
            pfds[n].fd = out_fd;
            pfds[n].events = POLLIN;
            pfds[n].revents = 0;
            ++n;
        }
        if (err_fd >= 0) {
            pfds[n].fd = err_fd;
            pfds[n].events = POLLIN;
            pfds[n].revents = 0;
            ++n;
        }
        if (in_fd >= 0) {
            pfds[n].fd = in_fd;
            pfds[n].events = POLLOUT;
            pfds[n].revents = 0;
            ++n;
        }
        int r = poll(pfds, n, 100);
        if (r < 0) {
            if (errno == EINTR) continue;
            break;
        }
        int idx = 0;
        auto drain = [&](int fd, std::string& sink) {
            char buf[8192];
            ssize_t k = ::read(fd, buf, sizeof(buf));
            if (k > 0) {
                sink.append(buf, (size_t)k);
            } else {
                ::close(fd);
            }
        };
        if (out_fd >= 0) {
            if (pfds[idx].revents & (POLLIN | POLLHUP | POLLERR)) {
                size_t before = result.stdout_text.size();
                drain(out_fd, result.stdout_text);
                if (result.stdout_text.size() == before) out_fd = -1;
            }
            ++idx;
        }
        if (err_fd >= 0) {
            if (pfds[idx].revents & (POLLIN | POLLHUP | POLLERR)) {
                size_t before = result.stderr_text.size();
                drain(err_fd, result.stderr_text);
                if (result.stderr_text.size() == before) err_fd = -1;
            }
            ++idx;
        }
        if (in_fd >= 0) {
            if (pfds[idx].revents & (POLLOUT | POLLHUP | POLLERR)) {
                if (stdin_off < stdin_left.size()) {
                    ssize_t k = ::write(in_fd, stdin_left.data() + stdin_off,
                                        stdin_left.size() - stdin_off);
                    if (k > 0) {
                        stdin_off += (size_t)k;
                    } else if (k < 0 && errno != EINTR) {
                        ::close(in_fd);
                        in_fd = -1;
                    }
                } else {
                    ::close(in_fd);
                    in_fd = -1;
                }
            } else if (pfds[idx].revents & POLLERR) {
                ::close(in_fd);
                in_fd = -1;
            }
            ++idx;
        }
        if (!child_done) {
            pid_t w = waitpid(pid, &status, WNOHANG);
            if (w == pid) child_done = true;
        }
        if (r == 0 && child_done && out_fd < 0 && err_fd < 0 && in_fd < 0) break;
    }
    if (!child_done) {
        waitpid(pid, &status, 0);
    }
    if (WIFEXITED(status)) {
        result.returncode = WEXITSTATUS(status);
    } else if (WIFSIGNALED(status)) {
        result.returncode = 128 + WTERMSIG(status);
    } else {
        result.returncode = -1;
    }
    return result;
}

}  // namespace ytdlp
