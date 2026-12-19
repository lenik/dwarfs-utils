/*
 * Copyright (C) 2026 Lenik <dwarfs-utils@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "archiver_frame.hpp"

#include "process.hpp"

#include <wx/button.h>
#include <wx/stattext.h>

#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <unistd.h>

namespace fs = std::filesystem;

namespace dwarfs_gui {

namespace {

bool ends_with_ci(const std::string &s, const std::string &suf) {
    if (s.size() < suf.size()) {
        return false;
    }
    size_t off = s.size() - suf.size();
    for (size_t i = 0; i < suf.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(s[off + i])) !=
            std::tolower(static_cast<unsigned char>(suf[i]))) {
            return false;
        }
    }
    return true;
}

bool command_exists(const char *cmd) {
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

std::string join_argv(const std::vector<std::string> &argv) {
    std::string out;
    for (size_t i = 0; i < argv.size(); ++i) {
        if (i > 0) {
            out.push_back(' ');
        }
        out += argv[i];
    }
    return out;
}

} // namespace

int ArchiverFrame::run_mkdwarfs(const std::string &input_dir, const std::string &input_list_file,
                                const std::string &output, int level, const std::string &map_uid,
                                const std::string &map_gid) {
    std::vector<std::string> args = {"mkdwarfs", "-i", input_dir};
    if (!input_list_file.empty()) {
        args.push_back("--input-list");
        args.push_back(input_list_file);
    }
    args.push_back("-o");
    args.push_back(output);
    args.push_back("-l");
    args.push_back(std::to_string(level));
    if (!map_uid.empty()) {
        args.push_back("--set-owner");
        args.push_back(map_uid);
        args.push_back("--set-group");
        args.push_back(map_gid);
    }
    args.push_back("--log-level");
    args.push_back("verbose");
    args.push_back("--progress");
    args.push_back("simple");
    args.push_back("-f");

    emit_ui_line(StreamChannel::Info, "$ " + join_argv(args));
    return run_streaming_muxed(
        args, [this](StreamChannel ch, const std::string &l) { emit_ui_line(ch, l); },
        &m_child_pgid);
}

int ArchiverFrame::execute_archive(const std::vector<std::string> &sources,
                                   const std::string &output, int level,
                                   const std::string &map_uid, const std::string &map_gid) {
    std::error_code ec;
    if (sources.size() == 1 && fs::is_directory(sources[0], ec)) {
        return run_mkdwarfs(sources[0], "", output, level, map_uid, map_gid);
    }

    fs::path root = fs::absolute(sources[0], ec).parent_path();
    std::string tmpl = "/tmp/dwarfs-archiver-list-XXXXXX";
    std::vector<char> lbuf(tmpl.begin(), tmpl.end());
    lbuf.push_back('\0');
    int lfd = mkstemp(lbuf.data());
    if (lfd < 0) {
        emit_ui_line(StreamChannel::Stderr, "Failed to create temporary input list.");
        return -1;
    }
    close(lfd);
    std::string list_path(lbuf.data());
    {
        std::ofstream ofs(list_path);
        if (!ofs) {
            emit_ui_line(StreamChannel::Stderr,
                         "Failed to open temporary input list: " + list_path);
            fs::remove(list_path, ec);
            return -1;
        }
        for (const auto &s : sources) {
            fs::path abs_p = fs::absolute(s, ec);
            fs::path rel_p = fs::relative(abs_p, root, ec);
            if (ec || rel_p.empty() || rel_p.string().rfind("..", 0) == 0) {
                emit_ui_line(StreamChannel::Stderr,
                             "All selected files must share a common parent folder.");
                fs::remove(list_path, ec);
                return -1;
            }
            ofs << rel_p.string() << "\n";
        }
    }
    int rc = run_mkdwarfs(root.string(), list_path, output, level, map_uid, map_gid);
    fs::remove(list_path, ec);
    return rc;
}

int ArchiverFrame::execute_unarchive(const std::string &image, const std::string &output_dir) {
    std::error_code ec;
    fs::create_directories(output_dir, ec);
    std::vector<std::string> args = {"dwarfsextract", "-i", image, "-o", output_dir};
    emit_ui_line(StreamChannel::Info, "$ " + join_argv(args));
    return run_streaming_muxed(
        args, [this](StreamChannel ch, const std::string &l) { emit_ui_line(ch, l); },
        &m_child_pgid);
}

int ArchiverFrame::execute_convert(const std::string &archive, const std::string &output,
                                   int level, const std::string &map_uid,
                                   const std::string &map_gid) {
    std::string tmpl = "/tmp/dwarfs-convert-XXXXXX";
    std::vector<char> buf(tmpl.begin(), tmpl.end());
    buf.push_back('\0');
    char *made = mkdtemp(buf.data());
    if (!made) {
        emit_ui_line(StreamChannel::Stderr, "Failed to create temporary directory.");
        return -1;
    }
    fs::path tmp_dir(made);

    std::vector<std::string> ext_args;
    if (ends_with_ci(archive, ".sqfs") || ends_with_ci(archive, ".sqxz") ||
        ends_with_ci(archive, ".squashfs")) {
        ext_args = {"unsquashfs", "-f", "-d", tmp_dir.string(), archive};
    } else if (ends_with_ci(archive, ".tar") || ends_with_ci(archive, ".tgz") ||
               ends_with_ci(archive, ".tbz") || ends_with_ci(archive, ".tbz2") ||
               ends_with_ci(archive, ".txz") || ends_with_ci(archive, ".tzst") ||
               ends_with_ci(archive, ".tar.gz") || ends_with_ci(archive, ".tar.bz2") ||
               ends_with_ci(archive, ".tar.xz") || ends_with_ci(archive, ".tar.zst")) {
        ext_args = {"tar", "-xf", archive, "-C", tmp_dir.string()};
    } else if ((ends_with_ci(archive, ".rar") || ends_with_ci(archive, ".cbr")) &&
               command_exists("unrar")) {
        ext_args = {"unrar", "x", "-o+", archive, tmp_dir.string() + "/"};
    } else if (command_exists("7z")) {
        ext_args = {"7z", "x", "-y", "-o" + tmp_dir.string(), archive};
    } else if (command_exists("bsdtar")) {
        ext_args = {"bsdtar", "-xf", archive, "-C", tmp_dir.string()};
    } else {
        emit_ui_line(StreamChannel::Stderr,
                     "No extractor found (install 7z, tar, unrar, or unsquashfs).");
        std::error_code ec;
        fs::remove_all(tmp_dir, ec);
        return -1;
    }

    emit_ui_line(StreamChannel::Info, "$ " + join_argv(ext_args));
    int rc = run_streaming_muxed(
        ext_args, [this](StreamChannel ch, const std::string &l) { emit_ui_line(ch, l); },
        &m_child_pgid);
    if (rc != 0) {
        std::error_code ec;
        fs::remove_all(tmp_dir, ec);
        return rc;
    }

    fs::path input_dir = tmp_dir;
    std::error_code ec;
    std::vector<fs::path> entries;
    for (const auto &e : fs::directory_iterator(tmp_dir, ec)) {
        entries.push_back(e.path());
    }
    if (entries.size() == 1 && fs::is_directory(entries[0], ec)) {
        input_dir = entries[0];
    }

    rc = run_mkdwarfs(input_dir.string(), "", output, level, map_uid, map_gid);
    fs::remove_all(tmp_dir, ec);
    return rc;
}

void ArchiverFrame::toggle_pause() {
    if (!m_running.load()) {
        return;
    }
    pid_t pgid = m_child_pgid.load();
    if (pgid <= 0) {
        return;
    }
    if (!m_paused.load()) {
        pause_process_group(pgid);
        m_paused.store(true);
        m_pause_btn->SetLabel("Resume");
        m_last_line_label->SetLabel("Paused (click Resume to continue)");
        SetStatusText("Paused");
    } else {
        resume_process_group(pgid);
        m_paused.store(false);
        m_pause_btn->SetLabel("Pause");
        m_last_line_label->SetLabel("Resumed...");
        SetStatusText("Running...");
    }
}

void ArchiverFrame::cancel_job() {
    cancel_process_group(m_child_pgid.load());
}

} // namespace dwarfs_gui
