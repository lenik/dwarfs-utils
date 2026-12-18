/*
 * Copyright (C) 2026 Lenik <dwarfs-utils@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "viewer_frame.hpp"

#include "process.hpp"

extern "C" {
#include "paths.h"
}

#include <wx/button.h>
#include <wx/gauge.h>
#include <wx/listctrl.h>
#include <wx/msgdlg.h>
#include <wx/notebook.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <limits.h>
#include <signal.h>

namespace fs = std::filesystem;

namespace dwarfs_gui {

void ViewerFrame::load_metadata() {
    if (m_image.empty()) {
        return;
    }
    if (m_meta_thread.joinable()) {
        m_meta_thread.join();
    }
    m_meta_text->SetValue("Loading metadata...");
    std::string img = m_image;
    m_meta_thread = std::thread([this, img]() {
        std::string out, err;
        int rc = run_capture(
            {"dwarfsck", "-i", img, "-j", "-d", "version,history,metadata_summary"}, out, err);
        std::string display;
        if (rc == 0) {
            display = pretty_json(out);
        } else {
            display = "dwarfsck failed (exit " + std::to_string(rc) + "):\n" +
                      strip_ansi(err.empty() ? out : err);
        }
        if (!m_alive.load()) {
            return;
        }
        CallAfter([this, display, rc]() {
            m_meta_text->SetValue(wxString::FromUTF8(display));
            if (rc == 0) {
                m_meta_loaded = true;
            }
        });
    });
}

bool ViewerFrame::ensure_mounted() {
    if (m_image.empty()) {
        return false;
    }
    char sib[PATH_MAX];
    if (sibling_mount_path(m_image.c_str(), sib, sizeof(sib)) != 0) {
        wxMessageBox("Cannot derive sibling mount directory for this image.", "Mount Error",
                     wxOK | wxICON_ERROR, this);
        return false;
    }
    if (is_dwarfs_mount_dir(sib)) {
        m_mount_path = sib;
        update_mount_ui();
        return true;
    }

    std::error_code ec;
    bool created = false;
    if (!fs::exists(sib, ec)) {
        if (!fs::create_directory(sib, ec)) {
            wxMessageBox(wxString::Format("Failed to create mount directory %s: %s",
                                          wxString::FromUTF8(sib),
                                          wxString::FromUTF8(ec.message())),
                         "Mount Error", wxOK | wxICON_ERROR, this);
            return false;
        }
        created = true;
    } else if (!fs::is_directory(sib, ec)) {
        wxMessageBox(wxString::Format("Mount path exists and is not a directory: %s",
                                      wxString::FromUTF8(sib)),
                     "Mount Error", wxOK | wxICON_ERROR, this);
        return false;
    }

    if (!spawn_detached({"dwarfs", m_image, sib})) {
        if (created) {
            fs::remove(sib, ec);
        }
        wxMessageBox("Failed to launch dwarfs FUSE daemon.", "Mount Error", wxOK | wxICON_ERROR,
                     this);
        return false;
    }

    for (int i = 0; i < 30; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        if (is_dwarfs_mount_dir(sib)) {
            m_mount_path = sib;
            update_mount_ui();
            return true;
        }
    }

    if (created) {
        fs::remove(sib, ec);
    }
    wxMessageBox("Timed out waiting for dwarfs FUSE mount.", "Mount Error", wxOK | wxICON_ERROR,
                 this);
    return false;
}

void ViewerFrame::do_mount() {
    if (ensure_mounted() && m_notebook->GetSelection() == 1) {
        load_directory(m_cwd);
    }
}

void ViewerFrame::do_unmount() {
    if (m_mount_path.empty()) {
        return;
    }
    std::string out, err;
    int rc = run_capture({"fusermount3", "-u", m_mount_path}, out, err);
    if (rc != 0) {
        rc = run_capture({"fusermount", "-u", m_mount_path}, out, err);
    }
    if (rc != 0) {
        wxMessageBox(
            wxString::Format("Unmount failed:\n%s", wxString::FromUTF8(err.empty() ? out : err)),
            "Unmount Error", wxOK | wxICON_ERROR, this);
        return;
    }
    std::error_code ec;
    fs::remove(m_mount_path, ec);
    m_mount_path.clear();
    m_cwd.clear();
    m_entries.clear();
    m_dir_list->DeleteAllItems();
    m_nav_path->SetValue("");
    m_nav_up_btn->Enable(false);
    update_mount_ui();
}

void ViewerFrame::load_directory(const std::string &rel) {
    if (m_mount_path.empty() && !ensure_mounted()) {
        return;
    }
    fs::path target = rel.empty() ? fs::path(m_mount_path) : (fs::path(m_mount_path) / rel);
    std::error_code ec;
    std::vector<DirEntry> list;
    for (const auto &it : fs::directory_iterator(target, ec)) {
        std::error_code mec;
        auto st = it.symlink_status(mec);
        bool is_link = fs::is_symlink(st);
        bool is_dir = it.is_directory(mec);
        unsigned long long sz = 0;
        if (!is_dir && !is_link) {
            sz = static_cast<unsigned long long>(it.file_size(mec));
        }
        fs::path rel_p = fs::relative(it.path(), m_mount_path, mec);
        list.push_back(DirEntry{
            it.path().filename().string(),
            rel_p.string(),
            is_dir,
            is_link,
            sz,
        });
    }
    if (ec) {
        wxMessageBox(wxString::Format("Cannot read directory %s: %s",
                                      wxString::FromUTF8(target.string()),
                                      wxString::FromUTF8(ec.message())),
                     "Navigation Error", wxOK | wxICON_ERROR, this);
        return;
    }

    std::sort(list.begin(), list.end(), [](const DirEntry &a, const DirEntry &b) {
        if (a.is_dir != b.is_dir) {
            return a.is_dir > b.is_dir;
        }
        return a.name < b.name;
    });

    m_cwd = rel;
    m_entries = std::move(list);
    m_nav_path->SetValue(wxString::FromUTF8(target.string()));
    m_nav_up_btn->Enable(!m_cwd.empty());

    m_dir_list->Freeze();
    m_dir_list->DeleteAllItems();
    for (size_t i = 0; i < m_entries.size(); ++i) {
        const auto &e = m_entries[i];
        long row = m_dir_list->InsertItem(static_cast<long>(i), wxString::FromUTF8(e.name));
        m_dir_list->SetItem(row, 1, e.is_dir ? "DIR" : (e.is_symlink ? "LINK" : "FILE"));
        m_dir_list->SetItem(row, 2, e.is_dir ? "" : wxString::FromUTF8(format_bytes(e.size)));
    }
    m_dir_list->Thaw();
}

void ViewerFrame::nav_up() {
    if (m_cwd.empty()) {
        return;
    }
    fs::path p(m_cwd);
    fs::path parent = p.parent_path();
    load_directory(parent == "." ? "" : parent.string());
}

void ViewerFrame::start_integrity() {
    if (m_image.empty() || m_integrity_running.load()) {
        return;
    }
    if (m_integrity_thread.joinable()) {
        m_integrity_thread.join();
    }
    m_integrity_running.store(true);
    m_integrity_run_btn->Enable(false);
    m_integrity_stop_btn->Enable(true);
    m_integrity_status->SetLabel("Checking integrity...");
    m_integrity_status->SetForegroundColour(wxNullColour);
    m_integrity_log->Clear();
    m_integrity_log->AppendText(
        wxString::Format("$ dwarfsck -i %s --check-integrity -v\n", wxString::FromUTF8(m_image)));
    m_pulse_timer.Start(120);

    std::string img = m_image;
    m_integrity_thread = std::thread([this, img]() {
        int rc = run_streaming(
            {"dwarfsck", "-i", img, "--check-integrity", "-v"},
            [this](const std::string &line) {
                if (!m_alive.load()) {
                    return;
                }
                CallAfter([this, line]() {
                    m_integrity_log->AppendText(wxString::FromUTF8(line + "\n"));
                });
            },
            &m_integrity_pid);

        if (!m_alive.load()) {
            return;
        }
        CallAfter([this, rc]() {
            m_pulse_timer.Stop();
            m_integrity_running.store(false);
            m_integrity_run_btn->Enable(!m_image.empty());
            m_integrity_stop_btn->Enable(false);
            m_integrity_gauge->SetValue(rc == 0 ? 100 : 0);
            if (rc == 0) {
                m_integrity_status->SetLabel("OK (exit 0)");
                m_integrity_status->SetForegroundColour(wxColour(22, 130, 60));
            } else {
                m_integrity_status->SetLabel(wxString::Format("Failed (exit %d)", rc));
                m_integrity_status->SetForegroundColour(wxColour(190, 35, 35));
            }
            m_integrity_status->Refresh();
        });
    });
}

void ViewerFrame::stop_integrity() {
    pid_t pid = m_integrity_pid.load();
    if (pid > 0) {
        kill(pid, SIGTERM);
    }
}

} // namespace dwarfs_gui
