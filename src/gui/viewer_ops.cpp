/*
 * Copyright (C) 2026 Lenik <dwarfs-utils@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "viewer_frame.hpp"

#include "process.hpp"
#include "properties_dialog.hpp"

extern "C" {
#include "paths.h"
}

#include <wx/button.h>
#include <wx/dirdlg.h>
#include <wx/gauge.h>
#include <wx/listctrl.h>
#include <wx/menu.h>
#include <wx/msgdlg.h>
#include <wx/notebook.h>
#include <wx/settings.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/toolbar.h>

#include <chrono>
#include <filesystem>
#include <limits.h>

namespace fs = std::filesystem;

namespace dwarfs_gui {

void ViewerFrame::open_image(const std::string &path, bool auto_integrity) {
    std::error_code ec;
    if (!fs::is_regular_file(path, ec)) {
        wxMessageBox(wxString::Format("Not a regular file: %s", wxString::FromUTF8(path)), "Error",
                     wxOK | wxICON_ERROR, this);
        return;
    }

    if (!m_mount_path.empty() && m_image != fs::absolute(path, ec).string()) {
        unmount_current(true);
    }

    m_image = fs::absolute(path, ec).string();
    m_cwd.clear();
    m_history.clear();
    m_history_pos = -1;
    m_meta_loaded = false;

    char sib[PATH_MAX];
    if (sibling_mount_path(m_image.c_str(), sib, sizeof(sib)) == 0 && is_dwarfs_mount_dir(sib)) {
        m_mount_path = sib;
    } else {
        m_mount_path.clear();
    }

    SetTitle(wxString("DwarFS Viewer - ") +
             wxString::FromUTF8(fs::path(m_image).filename().string()));
    SetStatusText(wxString::FromUTF8(m_image), 1);

    m_integrity_log->SetValue("Click 'Run dwarfsck --check-integrity' to verify all blocks.");
    m_integrity_status->SetLabel("Idle");
    m_integrity_gauge->SetValue(0);

    // Auto-mount on open so the image is immediately browsable
    if (ensure_mounted()) {
        init_tree();
        navigate_to("", true);
    }
    update_mount_ui();

    int sel = m_notebook->GetSelection();
    if (sel == 1) {
        load_metadata();
    } else if (auto_integrity && sel == 2) {
        start_integrity();
    }
}

void ViewerFrame::update_mount_ui() {
    bool has_img = !m_image.empty();
    bool mounted = !m_mount_path.empty() && is_dwarfs_mount_dir(m_mount_path.c_str());
    if (!mounted) {
        m_mount_path.clear();
    }
    m_toolbar->EnableTool(wxID_HIGHEST + 5, has_img && !mounted); // ID_MOUNT
    m_toolbar->EnableTool(wxID_HIGHEST + 6, has_img && mounted);  // ID_UNMOUNT
    m_toolbar->EnableTool(wxID_HIGHEST + 7, has_img);             // ID_REFRESH
    m_integrity_run_btn->Enable(has_img && !m_integrity_running.load());
    if (mounted) {
        SetStatusText(wxString("Mounted: ") + wxString::FromUTF8(m_mount_path), 2);
    } else {
        SetStatusText("Unmounted", 2);
    }
}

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

    for (int i = 0; i < 40; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(75));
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

void ViewerFrame::unmount_current(bool silent) {
    if (m_mount_path.empty()) {
        return;
    }
    std::string mp = m_mount_path;
    if (!is_dwarfs_mount_dir(mp.c_str())) {
        m_mount_path.clear();
        return;
    }
    std::string out, err;
    int rc = run_capture({"fusermount3", "-u", mp}, out, err);
    if (rc != 0) {
        rc = run_capture({"fusermount", "-u", mp}, out, err);
    }
    if (rc != 0) {
        if (!silent) {
            wxMessageBox(wxString::Format("Unmount failed:\n%s",
                                          wxString::FromUTF8(err.empty() ? out : err)),
                         "Unmount Error", wxOK | wxICON_ERROR, this);
        }
        return;
    }
    std::error_code ec;
    fs::remove(mp, ec);
    m_mount_path.clear();
    m_cwd.clear();
    m_entries.clear();
    if (!silent) {
        m_dir_tree->DeleteAllItems();
        m_file_list->DeleteAllItems();
        m_location_bar->SetValue("/");
        update_nav_buttons();
        update_selection_status();
        update_mount_ui();
    }
}

void ViewerFrame::do_mount() {
    if (ensure_mounted()) {
        init_tree();
        navigate_to(m_cwd, false);
    }
}

void ViewerFrame::do_unmount() {
    unmount_current(false);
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
    m_integrity_log->SetDefaultStyle(wxTextAttr(wxColour(25, 95, 180)));
    m_integrity_log->AppendText(
        wxString::Format("$ dwarfsck -i %s --check-integrity -v\n", wxString::FromUTF8(m_image)));
    m_pulse_timer.Start(120);

    std::string img = m_image;
    m_integrity_thread = std::thread([this, img]() {
        int rc = run_streaming_muxed(
            {"dwarfsck", "-i", img, "--check-integrity", "-v"},
            [this](StreamChannel ch, const std::string &line) {
                if (!m_alive.load()) {
                    return;
                }
                CallAfter([this, ch, line]() {
                    wxColour color = (ch == StreamChannel::Stderr)
                                         ? wxColour(185, 30, 30)
                                         : wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOWTEXT);
                    m_integrity_log->SetDefaultStyle(wxTextAttr(color));
                    m_integrity_log->AppendText(wxString::FromUTF8(line + "\n"));
                });
            },
            &m_integrity_pgid);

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
    cancel_process_group(m_integrity_pgid.load());
}

void ViewerFrame::extract_selected_to() {
    auto sel = selected_entries();
    if (sel.empty()) {
        return;
    }
    wxDirDialog dlg(this, "Extract / Copy Selected Items To...", "",
                    wxDD_DEFAULT_STYLE | wxDD_DIR_MUST_EXIST);
    if (dlg.ShowModal() != wxID_OK) {
        return;
    }
    fs::path dest_root(dlg.GetPath().ToUTF8().data());
    std::error_code ec;
    for (const auto &e : sel) {
        fs::path dst = dest_root / e.name;
        fs::copy(e.full_path, dst,
                 fs::copy_options::recursive | fs::copy_options::overwrite_existing |
                     fs::copy_options::copy_symlinks,
                 ec);
        if (ec) {
            wxMessageBox(wxString::Format("Failed to copy %s: %s", wxString::FromUTF8(e.name),
                                          wxString::FromUTF8(ec.message())),
                         "Extract Error", wxOK | wxICON_ERROR, this);
            return;
        }
    }
    SetStatusText("Extracted to " + dlg.GetPath(), 0);
}

void ViewerFrame::show_selected_properties() {
    if (m_mount_path.empty()) {
        return;
    }
    auto sel = selected_entries();
    std::string full = m_cwd.empty() ? m_mount_path : (fs::path(m_mount_path) / m_cwd).string();
    std::string rel = m_cwd;
    if (!sel.empty()) {
        full = sel[0].full_path;
        rel = sel[0].rel_path;
    }
    PropertiesDialog dlg(this, full, rel);
    dlg.ShowModal();
}

void ViewerFrame::open_current_in_fm() {
    if (m_mount_path.empty()) {
        return;
    }
    auto sel = selected_entries();
    if (!sel.empty() && !sel[0].is_dir) {
        reveal_in_file_manager(sel[0].full_path);
    } else if (!sel.empty() && sel[0].is_dir) {
        open_folder_in_file_manager(sel[0].full_path);
    } else {
        fs::path p = m_cwd.empty() ? fs::path(m_mount_path) : (fs::path(m_mount_path) / m_cwd);
        open_folder_in_file_manager(p.string());
    }
}

void ViewerFrame::open_current_in_terminal() {
    if (m_mount_path.empty()) {
        return;
    }
    auto sel = selected_entries();
    fs::path dir = m_cwd.empty() ? fs::path(m_mount_path) : (fs::path(m_mount_path) / m_cwd);
    if (!sel.empty() && sel[0].is_dir) {
        dir = sel[0].full_path;
    }
    open_in_terminal(dir.string());
}

void ViewerFrame::show_list_context_menu(const wxPoint &pos) {
    if (m_mount_path.empty()) {
        return;
    }
    auto sel = selected_entries();
    wxMenu menu;
    enum {
        CTX_OPEN = 1,
        CTX_EXTRACT,
        CTX_COPY,
        CTX_COPY_PATH,
        CTX_OPEN_FM,
        CTX_OPEN_TERM,
        CTX_PROPS,
    };
    if (!sel.empty()) {
        menu.Append(CTX_OPEN, "&Open");
        menu.Append(CTX_EXTRACT, "&Extract / Copy To...");
        menu.AppendSeparator();
        menu.Append(CTX_COPY, "&Copy\tCtrl+C");
        menu.Append(CTX_COPY_PATH, "Copy &Path");
        menu.AppendSeparator();
    }
    menu.Append(CTX_OPEN_FM, "Open in System &File Manager");
    menu.Append(CTX_OPEN_TERM, "Open in &Terminal");
    menu.AppendSeparator();
    menu.Append(CTX_PROPS, "&Properties\tAlt+Return");

    menu.Bind(wxEVT_MENU, [this](wxCommandEvent &ev) {
        switch (ev.GetId()) {
        case CTX_OPEN:
            open_selected();
            break;
        case CTX_EXTRACT:
            extract_selected_to();
            break;
        case CTX_COPY:
            copy_selected_files();
            break;
        case CTX_COPY_PATH:
            copy_selected_paths();
            break;
        case CTX_OPEN_FM:
            open_current_in_fm();
            break;
        case CTX_OPEN_TERM:
            open_current_in_terminal();
            break;
        case CTX_PROPS:
            show_selected_properties();
            break;
        default:
            break;
        }
    });
    m_file_list->PopupMenu(&menu, pos);
}

} // namespace dwarfs_gui
