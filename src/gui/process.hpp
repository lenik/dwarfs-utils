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

// Strip ANSI CSI escape sequences and carriage returns from process output.
std::string strip_ansi(const std::string &s);

// Pretty-print a JSON string with 2-space indentation; returns input if invalid.
std::string pretty_json(const std::string &raw);

// Run argv synchronously and capture stdout/stderr. Returns exit code (or -1).
int run_capture(const std::vector<std::string> &argv, std::string &out_stdout,
                std::string &out_stderr);

// Run argv synchronously with merged stdout/stderr streamed line-by-line.
// If child_pid is provided, stores the running PID while active (and resets to 0).
// Returns exit code (or -1).
int run_streaming(const std::vector<std::string> &argv,
                  const std::function<void(const std::string &)> &on_line,
                  std::atomic<pid_t> *child_pid = nullptr);

// Spawn a detached background process (setsid + execvp). Returns true on fork ok.
bool spawn_detached(const std::vector<std::string> &argv);

// Format a byte count into a human-readable string.
std::string format_bytes(unsigned long long bytes);

// Strip compound .tar.* or last extension from an archive path.
std::string strip_archive_ext(const std::string &path);

} // namespace dwarfs_gui

#endif // DWARFS_GUI_PROCESS_HPP
