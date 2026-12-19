/*
 * Copyright (C) 2026 Lenik <dwarfs-utils@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef DWARFS_GUI_PROCESS_HPP
#define DWARFS_GUI_PROCESS_HPP

#include <atomic>
#include <functional>
#include <string>
#include <sys/types.h>
#include <vector>

namespace dwarfs_gui {

enum class StreamChannel {
    Info = 0,
    Stdout = 1,
    Stderr = 2,
};

// Strip ANSI CSI escape sequences and carriage returns from process output.
std::string strip_ansi(const std::string &s);

// Pretty-print a JSON string with 2-space indentation; returns input if invalid.
std::string pretty_json(const std::string &raw);

// Run argv synchronously and capture stdout/stderr. Returns exit code (or -1).
int run_capture(const std::vector<std::string> &argv, std::string &out_stdout,
                std::string &out_stderr);

// Run argv synchronously with merged stdout/stderr streamed line-by-line.
int run_streaming(const std::vector<std::string> &argv,
                  const std::function<void(const std::string &)> &on_line,
                  std::atomic<pid_t> *child_pid = nullptr);

// Run argv synchronously via libfdmux, preserving write order and distinguishing
// stdout (StreamChannel::Stdout) from stderr (StreamChannel::Stderr).
// Stores the child process group ID in child_pgid while active so callers can
// pause (SIGSTOP), resume (SIGCONT), or cancel (SIGTERM) the whole job group.
int run_streaming_muxed(const std::vector<std::string> &argv,
                        const std::function<void(StreamChannel, const std::string &)> &on_line,
                        std::atomic<pid_t> *child_pgid = nullptr);

// Process-group job control helpers (no-op if pgid <= 0).
void pause_process_group(pid_t pgid);
void resume_process_group(pid_t pgid);
void cancel_process_group(pid_t pgid);

// Spawn a detached background process (setsid + execvp). Returns true on fork ok.
bool spawn_detached(const std::vector<std::string> &argv);

// Open containing directory in the system file manager and select/highlight file_path.
bool reveal_in_file_manager(const std::string &file_path);

// Open directory in the system file manager.
bool open_folder_in_file_manager(const std::string &dir_path);

// Open a terminal emulator at dir_path.
bool open_in_terminal(const std::string &dir_path);

// Format a byte count into a human-readable string.
std::string format_bytes(unsigned long long bytes);

// Strip compound .tar.* or last extension from an archive path.
std::string strip_archive_ext(const std::string &path);

} // namespace dwarfs_gui

#endif // DWARFS_GUI_PROCESS_HPP
