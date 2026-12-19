/*
 * Copyright (C) 2026 Lenik <dwarfs-utils@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "archiver_frame.hpp"

#include "config.h"
#include "output_dialog.hpp"
#include "process.hpp"

extern "C" {
#include "paths.h"
}

#include <wx/artprov.h>
#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/dirdlg.h>
#include <wx/filedlg.h>
#include <wx/gauge.h>
#include <wx/listbox.h>
#include <wx/menu.h>
#include <wx/msgdlg.h>
#include <wx/panel.h>
#include <wx/sizer.h>
#include <wx/spinctrl.h>
#include <wx/statbox.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/toolbar.h>

#include <cstdlib>
#include <filesystem>
#include <limits.h>
#include <pwd.h>
#include <regex>

namespace fs = std::filesystem;

namespace dwarfs_gui {

namespace {

enum {
    ID_MODE_ARCHIVE = wxID_HIGHEST + 1,
    ID_MODE_UNARCHIVE,
    ID_MODE_CONVERT,
    ID_ADD_FOLDER,
    ID_ADD_FILES,
    ID_REMOVE_SOURCE,
    ID_CLEAR_SOURCES,
    ID_BROWSE_OUT,
    ID_START_JOB,
    ID_PAUSE_JOB,
    ID_CANCEL_JOB,
    ID_SHOW_OUTPUT,
    ID_OPEN_FOLDER,
    ID_PULSE_TIMER,
};

std::string trim_trailing_slashes(std::string s) {
    while (s.size() > 1 && s.back() == '/') {
        s.pop_back();
    }
    return s;
}

std::string default_output_for(ArchiverMode mode, const std::vector<std::string> &sources) {
    if (sources.empty()) {
        return "";
    }
    const std::string &first = trim_trailing_slashes(sources[0]);
    if (mode == MODE_ARCHIVE) {
        if (sources.size() == 1) {
            return first + ".dwarfs";
        }
        return (fs::path(first).parent_path() / "archive.dwarfs").string();
    }
    if (mode == MODE_UNARCHIVE) {
        char sib[PATH_MAX];
        if (sibling_mount_path(first.c_str(), sib, sizeof(sib)) == 0) {
            return sib;
        }
        return strip_archive_ext(first);
    }
    return strip_archive_ext(first) + ".dwarfs";
}

int parse_mkdwarfs_progress(const std::string &line) {
    static const std::regex re(R"(==>\s*(\d+)%\s*done)");
    std::smatch m;
    if (std::regex_search(line, m, re)) {
        int pct = std::atoi(m[1].str().c_str());
        if (pct < 0) {
            pct = 0;
        }
        if (pct > 100) {
            pct = 100;
        }
        return pct;
    }
    return -1;
}

} // namespace

ArchiverFrame::ArchiverFrame(const ArchiverLaunchOptions &opts)
    : wxFrame(nullptr, wxID_ANY, "DwarFS Archiver", wxDefaultPosition, wxSize(780, 580)),
      m_mode(opts.mode),
      m_pulse_timer(this, ID_PULSE_TIMER),
      m_open_folder_override(opts.open_folder_override),
      m_open_folder_override_val(opts.open_folder_value),
      m_exit_code_out(opts.exit_code_out) {
    build_ui();
    bind_events();

    m_keep_open_cb->SetValue(opts.keep_open);
    set_mode(opts.mode);

    if (!opts.sources.empty()) {
        m_sources = opts.sources;
        refresh_sources_list();
        m_output_ctrl->SetValue(wxString::FromUTF8(
            opts.output.empty() ? default_output_for(m_mode, m_sources) : opts.output));
    } else if (!opts.output.empty()) {
        m_output_ctrl->SetValue(wxString::FromUTF8(opts.output));
    }

    if (opts.auto_start && !m_sources.empty() && !m_output_ctrl->GetValue().IsEmpty()) {
        CallAfter([this]() { start_job(); });
    }
}

ArchiverFrame::~ArchiverFrame() {
    cancel_job();
    m_alive.store(false);
    if (m_job_thread.joinable()) {
        m_job_thread.join();
    }
}

void ArchiverFrame::build_ui() {
    CreateStatusBar(1);
    SetStatusText("Ready");

    auto *menu_bar = new wxMenuBar();
    auto *file_menu = new wxMenu();
    file_menu->Append(ID_ADD_FOLDER, "Add &Folder...\tCtrl+D");
    file_menu->Append(ID_ADD_FILES, "Add &Files...\tCtrl+O");
    file_menu->AppendSeparator();
    file_menu->Append(ID_SHOW_OUTPUT, "View &Output Log...\tCtrl+L");
    file_menu->AppendSeparator();
    file_menu->Append(wxID_EXIT, "E&xit\tCtrl+Q");
    menu_bar->Append(file_menu, "&File");

    auto *mode_menu = new wxMenu();
    mode_menu->Append(ID_MODE_ARCHIVE, "&Archive\tCtrl+1");
    mode_menu->Append(ID_MODE_UNARCHIVE, "&Unarchive\tCtrl+2");
    mode_menu->Append(ID_MODE_CONVERT, "&Convert\tCtrl+3");
    menu_bar->Append(mode_menu, "&Mode");

    auto *help_menu = new wxMenu();
    help_menu->Append(wxID_ABOUT, "&About DwarFS Archiver");
    menu_bar->Append(help_menu, "&Help");
    SetMenuBar(menu_bar);

    m_toolbar = CreateToolBar(wxTB_HORIZONTAL | wxTB_TEXT | wxTB_FLAT);
    m_toolbar->AddRadioTool(ID_MODE_ARCHIVE, "Archive",
                            wxArtProvider::GetBitmap(wxART_NEW_DIR, wxART_TOOLBAR), wxNullBitmap,
                            "Create DwarFS image from directory/files");
    m_toolbar->AddRadioTool(ID_MODE_UNARCHIVE, "Unarchive",
                            wxArtProvider::GetBitmap(wxART_FOLDER_OPEN, wxART_TOOLBAR),
                            wxNullBitmap, "Extract DwarFS image");
    m_toolbar->AddRadioTool(ID_MODE_CONVERT, "Convert",
                            wxArtProvider::GetBitmap(wxART_REDO, wxART_TOOLBAR), wxNullBitmap,
                            "Convert zip/7z/rar/tar/squashfs/iso to DwarFS");
    m_toolbar->AddSeparator();
    m_toolbar->AddTool(ID_START_JOB, "Start",
                       wxArtProvider::GetBitmap(wxART_GO_FORWARD, wxART_TOOLBAR),
                       "Start operation");
    m_toolbar->AddTool(ID_SHOW_OUTPUT, "Output",
                       wxArtProvider::GetBitmap(wxART_LIST_VIEW, wxART_TOOLBAR),
                       "View full colored stdout/stderr log");
    m_toolbar->Realize();

    auto *root = new wxPanel(this);
    auto *root_sizer = new wxBoxSizer(wxVERTICAL);

    // Sources
    auto *src_box = new wxStaticBoxSizer(wxVERTICAL, root, "Sources");
    auto *src_btns = new wxBoxSizer(wxHORIZONTAL);
    m_add_folder_btn = new wxButton(root, ID_ADD_FOLDER, "Add Folder...");
    m_add_files_btn = new wxButton(root, ID_ADD_FILES, "Add Files...");
    m_remove_btn = new wxButton(root, ID_REMOVE_SOURCE, "Remove");
    m_clear_btn = new wxButton(root, ID_CLEAR_SOURCES, "Clear");
    src_btns->Add(m_add_folder_btn, 0, wxRIGHT, 6);
    src_btns->Add(m_add_files_btn, 0, wxRIGHT, 6);
    src_btns->Add(m_remove_btn, 0, wxRIGHT, 6);
    src_btns->Add(m_clear_btn, 0);
    src_box->Add(src_btns, 0, wxALL, 6);

    m_sources_list = new wxListBox(root, wxID_ANY, wxDefaultPosition, wxSize(-1, 130));
    m_sources_list->SetMinSize(wxSize(-1, 130));
    src_box->Add(m_sources_list, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 6);
    root_sizer->Add(src_box, 1, wxEXPAND | wxALL, 8);

    // Options
    auto *opt_box = new wxStaticBoxSizer(wxVERTICAL, root, "Options");

    auto *out_row = new wxBoxSizer(wxHORIZONTAL);
    m_output_label =
        new wxStaticText(root, wxID_ANY, "Output image:", wxDefaultPosition, wxSize(110, -1));
    m_output_ctrl = new wxTextCtrl(root, wxID_ANY);
    m_browse_out_btn = new wxButton(root, ID_BROWSE_OUT, "Browse...");
    out_row->Add(m_output_label, 0, wxRIGHT | wxALIGN_CENTER_VERTICAL, 6);
    out_row->Add(m_output_ctrl, 1, wxRIGHT | wxALIGN_CENTER_VERTICAL, 6);
    out_row->Add(m_browse_out_btn, 0, wxALIGN_CENTER_VERTICAL);
    opt_box->Add(out_row, 0, wxEXPAND | wxALL, 6);

    auto *params_row = new wxBoxSizer(wxHORIZONTAL);
    m_level_label = new wxStaticText(root, wxID_ANY, "Compress level:");
    m_level_spin = new wxSpinCtrl(root, wxID_ANY, "7", wxDefaultPosition, wxSize(75, -1),
                                  wxSP_ARROW_KEYS, 0, 9, 7);
    m_map_user_label = new wxStaticText(root, wxID_ANY, "Map UID/GID user:");
    m_map_user_ctrl = new wxTextCtrl(root, wxID_ANY, "", wxDefaultPosition, wxSize(130, -1));
    m_map_user_ctrl->SetHint("optional");
    params_row->Add(m_level_label, 0, wxRIGHT | wxALIGN_CENTER_VERTICAL, 6);
    params_row->Add(m_level_spin, 0, wxRIGHT | wxALIGN_CENTER_VERTICAL, 16);
    params_row->Add(m_map_user_label, 0, wxRIGHT | wxALIGN_CENTER_VERTICAL, 6);
    params_row->Add(m_map_user_ctrl, 0, wxALIGN_CENTER_VERTICAL);
    opt_box->Add(params_row, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 6);

    auto *checks_row = new wxBoxSizer(wxHORIZONTAL);
    m_open_folder_cb = new wxCheckBox(root, wxID_ANY, "Open containing folder when done");
    m_keep_open_cb = new wxCheckBox(root, wxID_ANY, "Keep open after completion");
    checks_row->Add(m_open_folder_cb, 0, wxRIGHT | wxALIGN_CENTER_VERTICAL, 18);
    checks_row->Add(m_keep_open_cb, 0, wxALIGN_CENTER_VERTICAL);
    opt_box->Add(checks_row, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 6);

    root_sizer->Add(opt_box, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);

    // Inline Progress & Controls
    auto *prog_box = new wxStaticBoxSizer(wxVERTICAL, root, "Progress");

    auto *bar_row = new wxBoxSizer(wxHORIZONTAL);
    m_gauge = new wxGauge(root, wxID_ANY, 100, wxDefaultPosition, wxDefaultSize,
                          wxGA_HORIZONTAL | wxGA_SMOOTH);
    m_percent_label = new wxStaticText(root, wxID_ANY, "", wxDefaultPosition, wxSize(46, -1),
                                       wxALIGN_RIGHT | wxST_NO_AUTORESIZE);
    bar_row->Add(m_gauge, 1, wxRIGHT | wxALIGN_CENTER_VERTICAL, 8);
    bar_row->Add(m_percent_label, 0, wxALIGN_CENTER_VERTICAL);
    prog_box->Add(bar_row, 0, wxEXPAND | wxALL, 6);

    m_last_line_label = new wxStaticText(
        root, wxID_ANY, "Idle (click here or 'View Output...' to inspect full log)",
        wxDefaultPosition, wxDefaultSize, wxST_ELLIPSIZE_END | wxST_NO_AUTORESIZE);
    m_last_line_label->SetCursor(wxCursor(wxCURSOR_HAND));
    m_last_line_label->SetToolTip("Click to open full stdout/stderr output window");
    prog_box->Add(m_last_line_label, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 6);

    auto *ctrl_row = new wxBoxSizer(wxHORIZONTAL);
    m_start_btn = new wxButton(root, ID_START_JOB, "Start");
    m_pause_btn = new wxButton(root, ID_PAUSE_JOB, "Pause");
    m_pause_btn->Enable(false);
    m_cancel_btn = new wxButton(root, ID_CANCEL_JOB, "Cancel");
    m_cancel_btn->Enable(false);
    m_output_btn = new wxButton(root, ID_SHOW_OUTPUT, "View Output...");
    m_open_folder_btn = new wxButton(root, ID_OPEN_FOLDER, "Open Folder");
    m_open_folder_btn->Enable(false);

    ctrl_row->Add(m_start_btn, 0, wxRIGHT, 6);
    ctrl_row->Add(m_pause_btn, 0, wxRIGHT, 6);
    ctrl_row->Add(m_cancel_btn, 0, wxRIGHT, 6);
    ctrl_row->AddStretchSpacer(1);
    ctrl_row->Add(m_open_folder_btn, 0, wxRIGHT, 6);
    ctrl_row->Add(m_output_btn, 0);
    prog_box->Add(ctrl_row, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 6);

    root_sizer->Add(prog_box, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);
    root->SetSizer(root_sizer);

    m_output_dlg = new OutputDialog(this, "DwarFS Archiver - Output Log");
}

void ArchiverFrame::bind_events() {
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { set_mode(MODE_ARCHIVE); }, ID_MODE_ARCHIVE);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { set_mode(MODE_UNARCHIVE); }, ID_MODE_UNARCHIVE);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { set_mode(MODE_CONVERT); }, ID_MODE_CONVERT);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { add_folder(); }, ID_ADD_FOLDER);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { add_files(); }, ID_ADD_FILES);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { start_job(); }, ID_START_JOB);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { show_output_dialog(); }, ID_SHOW_OUTPUT);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { Close(true); }, wxID_EXIT);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { show_about(); }, wxID_ABOUT);

    m_add_folder_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { add_folder(); });
    m_add_files_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { add_files(); });
    m_remove_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { remove_selected_source(); });
    m_clear_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) {
        m_sources.clear();
        refresh_sources_list();
    });
    m_browse_out_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { browse_output(); });
    m_start_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { start_job(); });
    m_pause_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { toggle_pause(); });
    m_cancel_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { cancel_job(); });
    m_output_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { show_output_dialog(); });
    m_open_folder_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { open_output_location(); });
    m_last_line_label->Bind(wxEVT_LEFT_UP, [this](wxMouseEvent &) { show_output_dialog(); });

    Bind(
        wxEVT_TIMER,
        [this](wxTimerEvent &) {
            if (m_running.load() && !m_paused.load() && !m_has_percent) {
                m_gauge->Pulse();
            }
        },
        ID_PULSE_TIMER);
}

void ArchiverFrame::show_about() {
    wxMessageBox(wxString::Format("DwarFS Archiver %s\n\n"
                                  "Native wxWidgets GUI for creating, extracting, and "
                                  "converting DwarFS images.\n"
                                  "Copyright (C) %d %s <%s>\n"
                                  "License: AGPL-3.0-or-later",
                                  PROJECT_VERSION, PROJECT_YEAR, PROJECT_AUTHOR, PROJECT_EMAIL),
                 "About DwarFS Archiver", wxOK | wxICON_INFORMATION, this);
}

void ArchiverFrame::set_mode(ArchiverMode m) {
    m_mode = m;
    if (m == MODE_ARCHIVE) {
        m_toolbar->ToggleTool(ID_MODE_ARCHIVE, true);
        m_output_label->SetLabel("Output image:");
        m_open_folder_cb->SetLabel("Open containing folder when done");
        m_open_folder_btn->SetLabel("Open Containing Folder");
    } else if (m == MODE_UNARCHIVE) {
        m_toolbar->ToggleTool(ID_MODE_UNARCHIVE, true);
        m_output_label->SetLabel("Output folder:");
        m_open_folder_cb->SetLabel("Open extracted folder when done");
        m_open_folder_btn->SetLabel("Open Extracted Folder");
    } else {
        m_toolbar->ToggleTool(ID_MODE_CONVERT, true);
        m_output_label->SetLabel("Output image:");
        m_open_folder_cb->SetLabel("Open containing folder when done");
        m_open_folder_btn->SetLabel("Open Containing Folder");
    }

    if (m_open_folder_override) {
        m_open_folder_cb->SetValue(m_open_folder_override_val);
    } else {
        m_open_folder_cb->SetValue(m == MODE_UNARCHIVE);
    }

    bool creating = (m == MODE_ARCHIVE || m == MODE_CONVERT);
    m_level_label->Enable(creating);
    m_level_spin->Enable(creating);
    m_map_user_label->Enable(creating);
    m_map_user_ctrl->Enable(creating);

    if (!m_sources.empty()) {
        m_output_ctrl->SetValue(wxString::FromUTF8(default_output_for(m_mode, m_sources)));
    }
    Layout();
}

void ArchiverFrame::refresh_sources_list() {
    m_sources_list->Clear();
    for (const auto &s : m_sources) {
        m_sources_list->Append(wxString::FromUTF8(s));
    }
}

void ArchiverFrame::add_folder() {
    wxDirDialog dlg(this, "Select Folder", "", wxDD_DEFAULT_STYLE | wxDD_DIR_MUST_EXIST);
    if (dlg.ShowModal() == wxID_OK) {
        m_sources.push_back(dlg.GetPath().ToUTF8().data());
        refresh_sources_list();
        if (m_output_ctrl->GetValue().IsEmpty() || m_sources.size() == 1) {
            m_output_ctrl->SetValue(wxString::FromUTF8(default_output_for(m_mode, m_sources)));
        }
    }
}

void ArchiverFrame::add_files() {
    wxString filter = "All files (*)|*";
    if (m_mode == MODE_UNARCHIVE) {
        filter = "DwarFS Images (*.dwarfs;*.dwfs;*.dw)|*.dwarfs;*.dwfs;*.dw|All files (*)|*";
    } else if (m_mode == MODE_CONVERT) {
        filter = "Archives (*.zip;*.7z;*.rar;*.tar*;*.tgz;*.txz;*.tbz2;*.sqfs;*.sqxz;*.iso)|"
                 "*.zip;*.7z;*.rar;*.tar;*.tar.gz;*.tgz;*.tar.xz;*.txz;*.tar.bz2;*.tbz2;"
                 "*.tar.zst;*.sqfs;*.sqxz;*.squashfs;*.iso|All files (*)|*";
    }
    wxFileDialog dlg(this, "Select File(s)", "", "", filter,
                     wxFD_OPEN | wxFD_FILE_MUST_EXIST | wxFD_MULTIPLE);
    if (dlg.ShowModal() == wxID_OK) {
        wxArrayString paths;
        dlg.GetPaths(paths);
        for (const auto &p : paths) {
            m_sources.push_back(p.ToUTF8().data());
        }
        refresh_sources_list();
        if (m_output_ctrl->GetValue().IsEmpty() || m_sources.size() == 1) {
            m_output_ctrl->SetValue(wxString::FromUTF8(default_output_for(m_mode, m_sources)));
        }
    }
}

void ArchiverFrame::remove_selected_source() {
    int sel = m_sources_list->GetSelection();
    if (sel != wxNOT_FOUND && static_cast<size_t>(sel) < m_sources.size()) {
        m_sources.erase(m_sources.begin() + sel);
        refresh_sources_list();
    }
}

void ArchiverFrame::browse_output() {
    if (m_mode == MODE_UNARCHIVE) {
        wxDirDialog dlg(this, "Select Output Directory", m_output_ctrl->GetValue());
        if (dlg.ShowModal() == wxID_OK) {
            m_output_ctrl->SetValue(dlg.GetPath());
        }
    } else {
        wxFileDialog dlg(this, "Save DwarFS Image", "", m_output_ctrl->GetValue(),
                         "DwarFS Images (*.dwarfs;*.dwfs;*.dw)|*.dwarfs;*.dwfs;*.dw|All files (*)|*",
                         wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
        if (dlg.ShowModal() == wxID_OK) {
            m_output_ctrl->SetValue(dlg.GetPath());
        }
    }
}

void ArchiverFrame::show_output_dialog() {
    if (m_output_dlg) {
        m_output_dlg->Show();
        m_output_dlg->Raise();
    }
}

void ArchiverFrame::open_output_location() {
    std::string target = m_last_output.empty()
                             ? std::string(m_output_ctrl->GetValue().ToUTF8().data())
                             : m_last_output;
    if (target.empty()) {
        return;
    }
    if (m_last_job_mode == MODE_UNARCHIVE) {
        open_folder_in_file_manager(target);
    } else {
        reveal_in_file_manager(target);
    }
}

void ArchiverFrame::emit_ui_line(StreamChannel channel, const std::string &line) {
    if (!m_alive.load()) {
        return;
    }
    int pct = parse_mkdwarfs_progress(line);
    CallAfter([this, channel, line, pct]() {
        if (m_output_dlg) {
            m_output_dlg->append_line(channel, line);
        }
        m_last_line_label->SetLabel(wxString::FromUTF8(line));
        SetStatusText(wxString::FromUTF8(line));
        if (pct >= 0) {
            m_has_percent = true;
            m_gauge->SetValue(pct);
            m_percent_label->SetLabel(wxString::Format("%d%%", pct));
        }
    });
}

void ArchiverFrame::start_job() {
    if (m_running.load()) {
        return;
    }
    std::string output = m_output_ctrl->GetValue().ToUTF8().data();
    if (m_sources.empty()) {
        wxMessageBox("Please add at least one source.", "Missing Source", wxOK | wxICON_WARNING,
                     this);
        return;
    }
    if (output.empty()) {
        wxMessageBox("Please specify an output path.", "Missing Output", wxOK | wxICON_WARNING,
                     this);
        return;
    }

    std::string map_uid, map_gid;
    std::string map_user = m_map_user_ctrl->GetValue().ToUTF8().data();
    if ((m_mode == MODE_ARCHIVE || m_mode == MODE_CONVERT) && !map_user.empty()) {
        struct passwd *pw = getpwnam(map_user.c_str());
        if (!pw) {
            wxMessageBox(wxString::Format("Unknown user for UID/GID mapping: %s",
                                          wxString::FromUTF8(map_user)),
                         "Invalid User", wxOK | wxICON_ERROR, this);
            return;
        }
        map_uid = std::to_string(pw->pw_uid);
        map_gid = std::to_string(pw->pw_gid);
    }

    if (m_job_thread.joinable()) {
        m_job_thread.join();
    }

    ArchiverMode job_mode = m_mode;
    std::vector<std::string> job_sources = m_sources;
    int job_level = m_level_spin->GetValue();

    m_last_output = output;
    m_last_job_mode = job_mode;
    m_has_percent = false;
    m_paused.store(false);
    m_running.store(true);

    m_start_btn->Enable(false);
    m_pause_btn->SetLabel("Pause");
    m_pause_btn->Enable(true);
    m_cancel_btn->Enable(true);
    m_open_folder_btn->Enable(false);
    m_toolbar->EnableTool(ID_START_JOB, false);
    m_gauge->SetValue(0);
    m_percent_label->SetLabel("");
    m_last_line_label->SetForegroundColour(wxNullColour);
    m_last_line_label->SetLabel("Running...");
    SetStatusText("Running...");
    if (m_output_dlg) {
        m_output_dlg->clear_log();
    }
    m_pulse_timer.Start(120);

    m_job_thread = std::thread(
        [this, job_mode, job_sources, output, job_level, map_uid, map_gid]() {
            int rc = -1;
            if (job_mode == MODE_ARCHIVE) {
                rc = execute_archive(job_sources, output, job_level, map_uid, map_gid);
            } else if (job_mode == MODE_UNARCHIVE) {
                rc = execute_unarchive(job_sources[0], output);
            } else {
                rc = execute_convert(job_sources[0], output, job_level, map_uid, map_gid);
            }

            if (!m_alive.load()) {
                return;
            }
            CallAfter([this, rc, job_mode, output]() {
                m_pulse_timer.Stop();
                m_running.store(false);
                m_paused.store(false);
                m_start_btn->Enable(true);
                m_pause_btn->SetLabel("Pause");
                m_pause_btn->Enable(false);
                m_cancel_btn->Enable(false);
                m_toolbar->EnableTool(ID_START_JOB, true);
                m_last_exit_code = rc;
                if (m_exit_code_out) {
                    *m_exit_code_out = rc;
                }

                if (rc == 0) {
                    m_gauge->SetValue(100);
                    m_percent_label->SetLabel("100%");
                    m_last_line_label->SetLabel("Completed successfully (click to view output).");
                    m_last_line_label->SetForegroundColour(wxColour(22, 130, 60));
                    SetStatusText("Done (exit 0)");
                    m_open_folder_btn->Enable(true);

                    if (m_open_folder_cb->GetValue()) {
                        if (job_mode == MODE_UNARCHIVE) {
                            open_folder_in_file_manager(output);
                        } else {
                            reveal_in_file_manager(output);
                        }
                    }

                    if (!m_keep_open_cb->GetValue()) {
                        Close(true);
                        return;
                    }
                } else {
                    m_last_line_label->SetLabel(
                        wxString::Format("Failed (exit %d) - click to view output.", rc));
                    m_last_line_label->SetForegroundColour(wxColour(190, 35, 35));
                    SetStatusText(wxString::Format("Failed (exit %d)", rc));
                }
                m_last_line_label->Refresh();
            });
        });
}

} // namespace dwarfs_gui
