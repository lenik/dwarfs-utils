/*
 * Copyright (C) 2026 Lenik <dwarfs-utils@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "viewer_frame.hpp"

#include "config.h"
#include "process.hpp"

extern "C" {
#include "paths.h"
}

#include <wx/artprov.h>
#include <wx/button.h>
#include <wx/filedlg.h>
#include <wx/gauge.h>
#include <wx/listctrl.h>
#include <wx/menu.h>
#include <wx/msgdlg.h>
#include <wx/notebook.h>
#include <wx/panel.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/toolbar.h>
#include <wx/utils.h>

#include <filesystem>
#include <limits.h>

namespace fs = std::filesystem;

namespace dwarfs_gui {

namespace {

enum {
    ID_OPEN = wxID_HIGHEST + 1,
    ID_TAB_META,
    ID_TAB_CONTENT,
    ID_TAB_INTEGRITY,
    ID_MOUNT,
    ID_UNMOUNT,
    ID_REFRESH,
    ID_NAV_UP,
    ID_NAV_OPEN_DIR,
    ID_RUN_INTEGRITY,
    ID_STOP_INTEGRITY,
    ID_PULSE_TIMER,
};

} // namespace

ViewerFrame::ViewerFrame(const std::string &initial_image, int initial_tab)
    : wxFrame(nullptr, wxID_ANY, "DwarFS Viewer", wxDefaultPosition, wxSize(980, 700)),
      m_pulse_timer(this, ID_PULSE_TIMER) {
    build_ui();
    bind_events();

    if (initial_tab >= 0 && initial_tab < 3) {
        m_notebook->SetSelection(static_cast<size_t>(initial_tab));
        sync_toolbar_tab(initial_tab);
    }

    if (!initial_image.empty()) {
        open_image(initial_image, initial_tab == 2);
    }
}

ViewerFrame::~ViewerFrame() {
    stop_integrity();
    m_alive.store(false);
    if (m_meta_thread.joinable()) {
        m_meta_thread.join();
    }
    if (m_integrity_thread.joinable()) {
        m_integrity_thread.join();
    }
}

void ViewerFrame::build_ui() {
    CreateStatusBar(2);
    int widths[] = {-3, -1};
    SetStatusWidths(2, widths);
    SetStatusText("No image open", 0);
    SetStatusText("Unmounted", 1);

    auto *menu_bar = new wxMenuBar();
    auto *file_menu = new wxMenu();
    file_menu->Append(ID_OPEN, "&Open Image...\tCtrl+O");
    file_menu->AppendSeparator();
    file_menu->Append(ID_MOUNT, "&Mount");
    file_menu->Append(ID_UNMOUNT, "&Unmount");
    file_menu->AppendSeparator();
    file_menu->Append(wxID_EXIT, "E&xit\tCtrl+Q");
    menu_bar->Append(file_menu, "&File");

    auto *view_menu = new wxMenu();
    view_menu->Append(ID_TAB_META, "&Metadata\tCtrl+1");
    view_menu->Append(ID_TAB_CONTENT, "&Content\tCtrl+2");
    view_menu->Append(ID_TAB_INTEGRITY, "&Integrity\tCtrl+3");
    view_menu->AppendSeparator();
    view_menu->Append(ID_REFRESH, "&Refresh\tF5");
    menu_bar->Append(view_menu, "&View");

    auto *help_menu = new wxMenu();
    help_menu->Append(wxID_ABOUT, "&About DwarFS Viewer");
    menu_bar->Append(help_menu, "&Help");
    SetMenuBar(menu_bar);

    m_toolbar = CreateToolBar(wxTB_HORIZONTAL | wxTB_TEXT | wxTB_FLAT);
    m_toolbar->AddTool(ID_OPEN, "Open",
                       wxArtProvider::GetBitmap(wxART_FILE_OPEN, wxART_TOOLBAR),
                       "Open a DwarFS image");
    m_toolbar->AddSeparator();
    m_toolbar->AddRadioTool(ID_TAB_META, "Metadata",
                            wxArtProvider::GetBitmap(wxART_INFORMATION, wxART_TOOLBAR),
                            wxNullBitmap, "Image metadata (dwarfsck -j)");
    m_toolbar->AddRadioTool(ID_TAB_CONTENT, "Content",
                            wxArtProvider::GetBitmap(wxART_FOLDER_OPEN, wxART_TOOLBAR),
                            wxNullBitmap, "Browse mounted contents");
    m_toolbar->AddRadioTool(ID_TAB_INTEGRITY, "Integrity",
                            wxArtProvider::GetBitmap(wxART_TICK_MARK, wxART_TOOLBAR),
                            wxNullBitmap, "Check block integrity (dwarfsck)");
    m_toolbar->AddSeparator();
    m_toolbar->AddTool(ID_MOUNT, "Mount",
                       wxArtProvider::GetBitmap(wxART_HARDDISK, wxART_TOOLBAR),
                       "FUSE-mount image at sibling directory");
    m_toolbar->AddTool(ID_UNMOUNT, "Unmount",
                       wxArtProvider::GetBitmap(wxART_DELETE, wxART_TOOLBAR),
                       "Unmount sibling directory");
    m_toolbar->AddTool(ID_REFRESH, "Refresh",
                       wxArtProvider::GetBitmap(wxART_REDO, wxART_TOOLBAR),
                       "Reload current tab");
    m_toolbar->Realize();

    auto *root = new wxPanel(this);
    auto *root_sizer = new wxBoxSizer(wxVERTICAL);
    m_notebook = new wxNotebook(root, wxID_ANY);

    wxFont mono(10, wxFONTFAMILY_TELETYPE, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL);

    // Tab 0: Metadata
    {
        auto *panel = new wxPanel(m_notebook);
        auto *sizer = new wxBoxSizer(wxVERTICAL);
        m_meta_text = new wxTextCtrl(panel, wxID_ANY,
                                     "Open a .dwarfs / .dwfs / .dw image to inspect metadata.",
                                     wxDefaultPosition, wxDefaultSize,
                                     wxTE_MULTILINE | wxTE_READONLY | wxTE_DONTWRAP);
        m_meta_text->SetFont(mono);
        sizer->Add(m_meta_text, 1, wxEXPAND | wxALL, 6);
        panel->SetSizer(sizer);
        m_notebook->AddPage(panel, "Metadata", true);
    }

    // Tab 1: Content / Navigator
    {
        auto *panel = new wxPanel(m_notebook);
        auto *sizer = new wxBoxSizer(wxVERTICAL);

        auto *nav_bar = new wxBoxSizer(wxHORIZONTAL);
        m_nav_up_btn = new wxButton(panel, ID_NAV_UP, "Up");
        m_nav_up_btn->Enable(false);
        m_nav_path = new wxTextCtrl(panel, wxID_ANY, "", wxDefaultPosition, wxDefaultSize,
                                    wxTE_READONLY);
        m_nav_open_btn = new wxButton(panel, ID_NAV_OPEN_DIR, "Open in FM");
        m_nav_open_btn->Enable(false);
        nav_bar->Add(m_nav_up_btn, 0, wxRIGHT | wxALIGN_CENTER_VERTICAL, 6);
        nav_bar->Add(m_nav_path, 1, wxRIGHT | wxALIGN_CENTER_VERTICAL, 6);
        nav_bar->Add(m_nav_open_btn, 0, wxALIGN_CENTER_VERTICAL);
        sizer->Add(nav_bar, 0, wxEXPAND | wxALL, 6);

        m_dir_list = new wxListCtrl(panel, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                                    wxLC_REPORT | wxLC_SINGLE_SEL);
        m_dir_list->InsertColumn(0, "Name", wxLIST_FORMAT_LEFT, 480);
        m_dir_list->InsertColumn(1, "Type", wxLIST_FORMAT_LEFT, 80);
        m_dir_list->InsertColumn(2, "Size", wxLIST_FORMAT_RIGHT, 140);
        sizer->Add(m_dir_list, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 6);

        panel->SetSizer(sizer);
        m_notebook->AddPage(panel, "Content", false);
    }

    // Tab 2: Integrity / fsck
    {
        auto *panel = new wxPanel(m_notebook);
        auto *sizer = new wxBoxSizer(wxVERTICAL);

        auto *ctrl_bar = new wxBoxSizer(wxHORIZONTAL);
        m_integrity_run_btn =
            new wxButton(panel, ID_RUN_INTEGRITY, "Run dwarfsck --check-integrity");
        m_integrity_stop_btn = new wxButton(panel, ID_STOP_INTEGRITY, "Stop");
        m_integrity_stop_btn->Enable(false);
        m_integrity_gauge = new wxGauge(panel, wxID_ANY, 100, wxDefaultPosition,
                                        wxSize(180, -1), wxGA_HORIZONTAL | wxGA_SMOOTH);
        m_integrity_status = new wxStaticText(panel, wxID_ANY, "Idle");

        ctrl_bar->Add(m_integrity_run_btn, 0, wxRIGHT | wxALIGN_CENTER_VERTICAL, 6);
        ctrl_bar->Add(m_integrity_stop_btn, 0, wxRIGHT | wxALIGN_CENTER_VERTICAL, 10);
        ctrl_bar->Add(m_integrity_gauge, 0, wxRIGHT | wxALIGN_CENTER_VERTICAL, 10);
        ctrl_bar->Add(m_integrity_status, 1, wxALIGN_CENTER_VERTICAL);
        sizer->Add(ctrl_bar, 0, wxEXPAND | wxALL, 6);

        m_integrity_log = new wxTextCtrl(
            panel, wxID_ANY, "Click 'Run dwarfsck --check-integrity' to verify all blocks.",
            wxDefaultPosition, wxDefaultSize, wxTE_MULTILINE | wxTE_READONLY | wxTE_DONTWRAP);
        m_integrity_log->SetFont(mono);
        sizer->Add(m_integrity_log, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 6);

        panel->SetSizer(sizer);
        m_notebook->AddPage(panel, "Integrity", false);
    }

    root_sizer->Add(m_notebook, 1, wxEXPAND);
    root->SetSizer(root_sizer);
    update_mount_ui();
}

void ViewerFrame::bind_events() {
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { pick_image(); }, ID_OPEN);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { select_tab(0); }, ID_TAB_META);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { select_tab(1); }, ID_TAB_CONTENT);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { select_tab(2); }, ID_TAB_INTEGRITY);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { do_mount(); }, ID_MOUNT);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { do_unmount(); }, ID_UNMOUNT);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { reload_current_tab(); }, ID_REFRESH);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { Close(true); }, wxID_EXIT);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { show_about(); }, wxID_ABOUT);

    m_notebook->Bind(wxEVT_NOTEBOOK_PAGE_CHANGED, [this](wxBookCtrlEvent &ev) {
        int sel = ev.GetSelection();
        sync_toolbar_tab(sel);
        on_tab_activated(sel);
        ev.Skip();
    });

    m_nav_up_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { nav_up(); });
    m_nav_open_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) {
        if (!m_mount_path.empty()) {
            fs::path p =
                m_cwd.empty() ? fs::path(m_mount_path) : (fs::path(m_mount_path) / m_cwd);
            wxLaunchDefaultApplication(wxString::FromUTF8(p.string()));
        }
    });
    m_dir_list->Bind(wxEVT_LIST_ITEM_ACTIVATED, [this](wxListEvent &ev) {
        long idx = ev.GetIndex();
        if (idx >= 0 && static_cast<size_t>(idx) < m_entries.size()) {
            const auto &ent = m_entries[static_cast<size_t>(idx)];
            if (ent.is_dir) {
                load_directory(ent.rel_path);
            } else if (!m_mount_path.empty()) {
                fs::path p = fs::path(m_mount_path) / ent.rel_path;
                wxLaunchDefaultApplication(wxString::FromUTF8(p.string()));
            }
        }
    });

    m_integrity_run_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { start_integrity(); });
    m_integrity_stop_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { stop_integrity(); });
    Bind(
        wxEVT_TIMER,
        [this](wxTimerEvent &) {
            if (m_integrity_running.load()) {
                m_integrity_gauge->Pulse();
            }
        },
        ID_PULSE_TIMER);
}

void ViewerFrame::show_about() {
    wxMessageBox(wxString::Format("DwarFS Viewer %s\n\n"
                                  "Native wxWidgets viewer for DwarFS filesystem images.\n"
                                  "Copyright (C) %d %s <%s>\n"
                                  "License: AGPL-3.0-or-later",
                                  PROJECT_VERSION, PROJECT_YEAR, PROJECT_AUTHOR, PROJECT_EMAIL),
                 "About DwarFS Viewer", wxOK | wxICON_INFORMATION, this);
}

void ViewerFrame::sync_toolbar_tab(int idx) {
    if (idx == 0) {
        m_toolbar->ToggleTool(ID_TAB_META, true);
    } else if (idx == 1) {
        m_toolbar->ToggleTool(ID_TAB_CONTENT, true);
    } else if (idx == 2) {
        m_toolbar->ToggleTool(ID_TAB_INTEGRITY, true);
    }
}

void ViewerFrame::select_tab(int idx) {
    m_notebook->SetSelection(static_cast<size_t>(idx));
    sync_toolbar_tab(idx);
}

void ViewerFrame::pick_image() {
    wxFileDialog dlg(this, "Open DwarFS Image", "", "",
                     "DwarFS Images (*.dwarfs;*.dwfs;*.dw)|*.dwarfs;*.dwfs;*.dw|All files (*)|*",
                     wxFD_OPEN | wxFD_FILE_MUST_EXIST);
    if (dlg.ShowModal() == wxID_OK) {
        open_image(dlg.GetPath().ToUTF8().data(), false);
    }
}

void ViewerFrame::open_image(const std::string &path, bool auto_integrity) {
    std::error_code ec;
    if (!fs::is_regular_file(path, ec)) {
        wxMessageBox(wxString::Format("Not a regular file: %s", wxString::FromUTF8(path)), "Error",
                     wxOK | wxICON_ERROR, this);
        return;
    }
    m_image = fs::absolute(path, ec).string();
    m_cwd.clear();
    m_mount_path.clear();
    m_meta_loaded = false;

    char sib[PATH_MAX];
    if (sibling_mount_path(m_image.c_str(), sib, sizeof(sib)) == 0 && is_dwarfs_mount_dir(sib)) {
        m_mount_path = sib;
    }

    SetTitle(wxString::Format("DwarFS Viewer — %s",
                              wxString::FromUTF8(fs::path(m_image).filename().string())));
    SetStatusText(wxString::FromUTF8(m_image), 0);
    update_mount_ui();

    m_integrity_log->SetValue("Click 'Run dwarfsck --check-integrity' to verify all blocks.");
    m_integrity_status->SetLabel("Idle");
    m_integrity_gauge->SetValue(0);

    int sel = m_notebook->GetSelection();
    on_tab_activated(sel);
    if (auto_integrity && sel == 2) {
        start_integrity();
    }
}

void ViewerFrame::update_mount_ui() {
    bool has_img = !m_image.empty();
    bool mounted = !m_mount_path.empty() && is_dwarfs_mount_dir(m_mount_path.c_str());
    if (!mounted) {
        m_mount_path.clear();
    }
    m_toolbar->EnableTool(ID_MOUNT, has_img && !mounted);
    m_toolbar->EnableTool(ID_UNMOUNT, has_img && mounted);
    m_toolbar->EnableTool(ID_REFRESH, has_img);
    m_nav_open_btn->Enable(mounted);
    m_integrity_run_btn->Enable(has_img && !m_integrity_running.load());
    if (mounted) {
        SetStatusText(wxString::Format("Mounted: %s", wxString::FromUTF8(m_mount_path)), 1);
    } else {
        SetStatusText("Unmounted", 1);
    }
}

void ViewerFrame::reload_current_tab() {
    if (m_image.empty()) {
        return;
    }
    int sel = m_notebook->GetSelection();
    if (sel == 0) {
        m_meta_loaded = false;
        load_metadata();
    } else if (sel == 1) {
        load_directory(m_cwd);
    } else if (sel == 2) {
        start_integrity();
    }
}

void ViewerFrame::on_tab_activated(int sel) {
    if (m_image.empty()) {
        return;
    }
    if (sel == 0 && !m_meta_loaded) {
        load_metadata();
    } else if (sel == 1) {
        if (ensure_mounted()) {
            load_directory(m_cwd);
        }
    }
}

} // namespace dwarfs_gui
