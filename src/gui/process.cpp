/*
 * Copyright (C) 2026 Lenik <dwarfs-utils@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "process.hpp"

extern "C" {
#include <fdmux/fdmux.h>
}

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

namespace fs = std::filesystem;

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

static bool has_executable(const char *cmd) {
    const char *path_env = std::getenv("PATH");
    if (!path_env) {
        return false;
    }
    std::string paths(path_env);
    size_t start = 0;
    while (start <= paths.size()) {
        size_t colon = paths.find(':', start);
        std::string dir = (colon == std::string::npos) ? paths.substr(start)
                                                       : paths.substr(start, colon - start);
        fs::path cand = fs::path(dir) / cmd;
        if (access(cand.c_str(), X_OK) == 0) {
            return true;
        }
        if (colon == std::string::npos) {
            break;
        }
        start = colon + 1;
    }
    return false;
}

static std::string to_file_uri(const std::string &path) {
    std::error_code ec;
    std::string abs = fs::absolute(path, ec).string();
    std::string uri = "file://";
    for (unsigned char c : abs) {
        if (std::isalnum(c) || c == '/' || c == '-' || c == '_' || c == '.' || c == '~') {
            uri.push_back(static_cast<char>(c));
        } else {
            char hex[4];
            std::snprintf(hex, sizeof(hex), "%%%02X", c);
            uri.append(hex);
        }
    }
    return uri;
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
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

int run_streaming(const std::vector<std::string> &argv,
                  const std::function<void(const std::string &)> &on_line,
                  std::atomic<pid_t> *child_pid) {
    return run_streaming_muxed(
        argv,
        [&on_line](StreamChannel, const std::string &line) {
            if (on_line) {
                on_line(line);
            }
        },
        child_pid);
}

namespace {

struct MuxState {
    const std::function<void(StreamChannel, const std::string &)> *on_line;
    std::string pending_out;
    std::string pending_err;

    void feed(StreamChannel ch, const char *data, size_t len) {
        std::string &buf = (ch == StreamChannel::Stderr) ? pending_err : pending_out;
        for (size_t i = 0; i < len; ++i) {
            char c = data[i];
            if (c == '\n' || c == '\r') {
                std::string clean = strip_ansi(buf);
                buf.clear();
                if (!clean.empty() && on_line && *on_line) {
                    (*on_line)(ch, clean);
                }
            } else {
                buf.push_back(c);
            }
        }
    }

    void flush() {
        if (!pending_out.empty()) {
            std::string clean = strip_ansi(pending_out);
            pending_out.clear();
            if (!clean.empty() && on_line && *on_line) {
                (*on_line)(StreamChannel::Stdout, clean);
            }
        }
        if (!pending_err.empty()) {
            std::string clean = strip_ansi(pending_err);
            pending_err.clear();
            if (!clean.empty() && on_line && *on_line) {
                (*on_line)(StreamChannel::Stderr, clean);
            }
        }
    }
};

int fdm_record_cb(const fdm_rec *rec, void *user) {
    auto *st = static_cast<MuxState *>(user);
    StreamChannel ch =
        (rec->channel == FDM_CHAN_ERR) ? StreamChannel::Stderr : StreamChannel::Stdout;
    st->feed(ch, reinterpret_cast<const char *>(rec->data), rec->length);
    return 0;
}

} // namespace

int run_streaming_muxed(const std::vector<std::string> &argv,
                        const std::function<void(StreamChannel, const std::string &)> &on_line,
                        std::atomic<pid_t> *child_pgid) {
    if (argv.empty()) {
        return -1;
    }

    int pipefd[2] = {-1, -1};
    if (pipe(pipefd) != 0) {
        if (on_line) {
            on_line(StreamChannel::Stderr, std::string("pipe failed: ") + std::strerror(errno));
        }
        return -1;
    }

    pid_t pid = fork();
    if (pid < 0) {
        if (on_line) {
            on_line(StreamChannel::Stderr, std::string("fork failed: ") + std::strerror(errno));
        }
        close(pipefd[0]);
        close(pipefd[1]);
        return -1;
    }

    if (pid == 0) {
        (void)setpgid(0, 0);
        close(pipefd[0]);
        FILE *wfp = fdopen(pipefd[1], "w");
        if (!wfp) {
            close(pipefd[1]);
            _exit(127);
        }
        setvbuf(wfp, nullptr, _IONBF, 0);

        auto c_argv = make_c_argv(argv);
        fdmux_opts opts{};
        opts.binary = 0;
        opts.timestamps = 0;
        opts.preserve = 1;
        opts.argv0 = nullptr;

        int cmd_rc = -1;
        int rc = fdmux_capture_fp(wfp, c_argv.data(), &opts, nullptr, &cmd_rc);
        std::fflush(wfp);
        std::fclose(wfp);
        if (rc != 0 && cmd_rc == -1) {
            _exit(127);
        }
        _exit(cmd_rc >= 0 ? (cmd_rc & 0xff) : 127);
    }

    (void)setpgid(pid, pid);
    close(pipefd[1]);
    if (child_pgid) {
        child_pgid->store(pid);
    }

    fdm_text_stream stream;
    fdm_text_stream_init(&stream);
    MuxState state{&on_line, {}, {}};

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
        fdm_text_stream_push(&stream, buf, static_cast<size_t>(n), 0, fdm_record_cb, &state);
    }
    fdm_text_stream_push(&stream, nullptr, 0, 1, fdm_record_cb, &state);
    state.flush();
    fdm_text_stream_free(&stream);
    close(pipefd[0]);

    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    if (child_pgid) {
        child_pgid->store(0);
    }
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    if (WIFSIGNALED(status)) {
        return 128 + WTERMSIG(status);
    }
    return -1;
}

void pause_process_group(pid_t pgid) {
    if (pgid > 0) {
        kill(-pgid, SIGSTOP);
    }
}

void resume_process_group(pid_t pgid) {
    if (pgid > 0) {
        kill(-pgid, SIGCONT);
    }
}

void cancel_process_group(pid_t pgid) {
    if (pgid > 0) {
        kill(-pgid, SIGCONT);
        kill(-pgid, SIGTERM);
    }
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

bool reveal_in_file_manager(const std::string &file_path) {
    if (file_path.empty()) {
        return false;
    }
    std::error_code ec;
    fs::path abs = fs::absolute(file_path, ec);
    if (has_executable("gdbus")) {
        std::string uri = to_file_uri(abs.string());
        std::string arg = "['" + uri + "']";
        std::string out, err;
        int rc = run_capture({"gdbus", "call", "--session", "--dest",
                              "org.freedesktop.FileManager1", "--object-path",
                              "/org/freedesktop/FileManager1", "--method",
                              "org.freedesktop.FileManager1.ShowItems", arg, ""},
                             out, err);
        if (rc == 0) {
            return true;
        }
    }
    if (has_executable("nemo")) {
        return spawn_detached({"nemo", abs.string()});
    }
    if (has_executable("caja")) {
        return spawn_detached({"caja", "--select", abs.string()});
    }
    return open_folder_in_file_manager(abs.parent_path().string());
}

bool open_folder_in_file_manager(const std::string &dir_path) {
    if (dir_path.empty()) {
        return false;
    }
    if (has_executable("xdg-open")) {
        return spawn_detached({"xdg-open", dir_path});
    }
    if (has_executable("nemo")) {
        return spawn_detached({"nemo", dir_path});
    }
    if (has_executable("caja")) {
        return spawn_detached({"caja", dir_path});
    }
    return false;
}

bool open_in_terminal(const std::string &dir_path) {
    if (dir_path.empty()) {
        return false;
    }
    if (has_executable("gnome-terminal")) {
        return spawn_detached({"gnome-terminal", "--working-directory=" + dir_path});
    }
    if (has_executable("mate-terminal")) {
        return spawn_detached({"mate-terminal", "--working-directory=" + dir_path});
    }
    if (has_executable("xfce4-terminal")) {
        return spawn_detached({"xfce4-terminal", "--working-directory=" + dir_path});
    }
    if (has_executable("konsole")) {
        return spawn_detached({"konsole", "--workdir", dir_path});
    }
    if (has_executable("x-terminal-emulator")) {
        return spawn_detached({"sh", "-c", "cd \"$1\" && exec x-terminal-emulator", "_", dir_path});
    }
    if (has_executable("xterm")) {
        return spawn_detached({"sh", "-c", "cd \"$1\" && exec xterm", "_", dir_path});
    }
    return false;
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
