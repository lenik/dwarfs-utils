/*
 * Copyright (C) 2026 Lenik <dwarfs-utils@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "process.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

namespace dwarfs_gui {

std::string strip_ansi(const std::string &s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c == '\r') {
            continue;
        }
        if (c == 0x1b) {
            if (i + 1 < s.size() && s[i + 1] == '[') {
                i += 2;
                while (i < s.size() && !std::isalpha(static_cast<unsigned char>(s[i]))) {
                    ++i;
                }
            }
            continue;
        }
        out.push_back(static_cast<char>(c));
    }
    return out;
}

std::string pretty_json(const std::string &raw) {
    std::string out;
    out.reserve(raw.size() * 2);
    int indent = 0;
    bool in_str = false;
    bool escaped = false;

    auto push_indent = [&]() {
        out.push_back('\n');
        out.append(static_cast<size_t>(indent) * 2, ' ');
    };

    for (size_t i = 0; i < raw.size(); ++i) {
        char c = raw[i];
        if (in_str) {
            out.push_back(c);
            if (escaped) {
                escaped = false;
            } else if (c == '\\') {
                escaped = true;
            } else if (c == '"') {
                in_str = false;
            }
            continue;
        }

        if (std::isspace(static_cast<unsigned char>(c))) {
            continue;
        }

        switch (c) {
        case '"':
            in_str = true;
            out.push_back(c);
            break;
        case '{':
        case '[': {
            out.push_back(c);
            size_t j = i + 1;
            while (j < raw.size() && std::isspace(static_cast<unsigned char>(raw[j]))) {
                ++j;
            }
            if (j < raw.size() && ((c == '{' && raw[j] == '}') || (c == '[' && raw[j] == ']'))) {
                out.push_back(raw[j]);
                i = j;
            } else {
                ++indent;
                push_indent();
            }
            break;
        }
        case '}':
        case ']':
            if (indent > 0) {
                --indent;
            }
            push_indent();
            out.push_back(c);
            break;
        case ',':
            out.push_back(c);
            push_indent();
            break;
        case ':':
            out.append(": ");
            break;
        default:
            out.push_back(c);
            break;
        }
    }
    return out.empty() ? raw : out;
}

static std::vector<char *> make_c_argv(const std::vector<std::string> &argv) {
    std::vector<char *> res;
    res.reserve(argv.size() + 1);
    for (const auto &a : argv) {
        res.push_back(const_cast<char *>(a.c_str()));
    }
    res.push_back(nullptr);
    return res;
}

int run_capture(const std::vector<std::string> &argv, std::string &out_stdout,
                std::string &out_stderr) {
    out_stdout.clear();
    out_stderr.clear();
    if (argv.empty()) {
        return -1;
    }

    int out_pipe[2] = {-1, -1};
    int err_pipe[2] = {-1, -1};
    if (pipe(out_pipe) != 0) {
        out_stderr = std::strerror(errno);
        return -1;
    }
    if (pipe(err_pipe) != 0) {
        out_stderr = std::strerror(errno);
        close(out_pipe[0]);
        close(out_pipe[1]);
        return -1;
    }

    pid_t pid = fork();
    if (pid < 0) {
        out_stderr = std::strerror(errno);
        close(out_pipe[0]);
        close(out_pipe[1]);
        close(err_pipe[0]);
        close(err_pipe[1]);
        return -1;
    }

    if (pid == 0) {
        dup2(out_pipe[1], STDOUT_FILENO);
        dup2(err_pipe[1], STDERR_FILENO);
        close(out_pipe[0]);
        close(out_pipe[1]);
        close(err_pipe[0]);
        close(err_pipe[1]);

        auto c_argv = make_c_argv(argv);
        execvp(c_argv[0], c_argv.data());
        _exit(127);
    }

    close(out_pipe[1]);
    close(err_pipe[1]);

    struct pollfd pfds[2];
    pfds[0].fd = out_pipe[0];
    pfds[0].events = POLLIN;
    pfds[1].fd = err_pipe[0];
    pfds[1].events = POLLIN;

    char buf[4096];
    int open_fds = 2;
    while (open_fds > 0) {
        int pr = poll(pfds, 2, -1);
        if (pr < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
        for (int i = 0; i < 2; ++i) {
            if (pfds[i].fd < 0) {
                continue;
            }
            if (pfds[i].revents & (POLLIN | POLLHUP | POLLERR)) {
                ssize_t n = read(pfds[i].fd, buf, sizeof(buf));
                if (n > 0) {
                    if (i == 0) {
                        out_stdout.append(buf, static_cast<size_t>(n));
                    } else {
                        out_stderr.append(buf, static_cast<size_t>(n));
                    }
                } else {
                    close(pfds[i].fd);
                    pfds[i].fd = -1;
                    --open_fds;
                }
            }
        }
    }

    if (pfds[0].fd >= 0) {
        close(pfds[0].fd);
    }
    if (pfds[1].fd >= 0) {
        close(pfds[1].fd);
    }

    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    return -1;
}

int run_streaming(const std::vector<std::string> &argv,
                  const std::function<void(const std::string &)> &on_line,
                  std::atomic<pid_t> *child_pid) {
    if (argv.empty()) {
        return -1;
    }

    int pipefd[2] = {-1, -1};
    if (pipe(pipefd) != 0) {
        if (on_line) {
            on_line(std::string("pipe failed: ") + std::strerror(errno));
        }
        return -1;
    }

    pid_t pid = fork();
    if (pid < 0) {
        if (on_line) {
            on_line(std::string("fork failed: ") + std::strerror(errno));
        }
        close(pipefd[0]);
        close(pipefd[1]);
        return -1;
    }

    if (pid == 0) {
        dup2(pipefd[1], STDOUT_FILENO);
        dup2(pipefd[1], STDERR_FILENO);
        close(pipefd[0]);
        close(pipefd[1]);

        auto c_argv = make_c_argv(argv);
        execvp(c_argv[0], c_argv.data());
        std::fprintf(stderr, "failed to exec %s: %s\n", c_argv[0], std::strerror(errno));
        _exit(127);
    }

    close(pipefd[1]);
    if (child_pid) {
        child_pid->store(pid);
    }

    std::string pending;
    char buf[4096];
    for (;;) {
        ssize_t n = read(pipefd[0], buf, sizeof(buf));
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
        if (n == 0) {
            break;
        }
        for (ssize_t i = 0; i < n; ++i) {
            char c = buf[i];
            if (c == '\n' || c == '\r') {
                std::string clean = strip_ansi(pending);
                pending.clear();
                if (!clean.empty() && on_line) {
                    on_line(clean);
                }
            } else {
                pending.push_back(c);
            }
        }
    }
    if (!pending.empty()) {
        std::string clean = strip_ansi(pending);
        if (!clean.empty() && on_line) {
            on_line(clean);
        }
    }
    close(pipefd[0]);

    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    if (child_pid) {
        child_pid->store(0);
    }
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    if (WIFSIGNALED(status)) {
        return 128 + WTERMSIG(status);
    }
    return -1;
}

bool spawn_detached(const std::vector<std::string> &argv) {
    if (argv.empty()) {
        return false;
    }
    pid_t pid = fork();
    if (pid < 0) {
        return false;
    }
    if (pid == 0) {
        (void)setsid();
        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
            if (devnull > 2) {
                close(devnull);
            }
        }
        auto c_argv = make_c_argv(argv);
        execvp(c_argv[0], c_argv.data());
        _exit(127);
    }
    return true;
}

std::string format_bytes(unsigned long long bytes) {
    static const char *units[] = {"B", "KiB", "MiB", "GiB", "TiB"};
    double val = static_cast<double>(bytes);
    int u = 0;
    while (val >= 1024.0 && u < 4) {
        val /= 1024.0;
        ++u;
    }
    char buf[64];
    if (u == 0) {
        std::snprintf(buf, sizeof(buf), "%llu B", bytes);
    } else {
        std::snprintf(buf, sizeof(buf), "%.1f %s", val, units[u]);
    }
    return buf;
}

std::string strip_archive_ext(const std::string &path) {
    std::string low = path;
    std::transform(low.begin(), low.end(), low.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    static const char *const compound[] = {
        ".tar.gz",  ".tar.bz2", ".tar.xz", ".tar.zst",
        ".tar.lz4", ".tar.lzma", ".tar.lz", ".tar.z",
    };
    for (const char *ext : compound) {
        size_t len = std::strlen(ext);
        if (low.size() > len && low.compare(low.size() - len, len, ext) == 0) {
            return path.substr(0, path.size() - len);
        }
    }
    size_t slash = path.find_last_of('/');
    size_t dot = path.find_last_of('.');
    if (dot != std::string::npos && (slash == std::string::npos || dot > slash)) {
        return path.substr(0, dot);
    }
    return path;
}

} // namespace dwarfs_gui
