/*
 * Copyright (C) 2026 Lenik <dwarfs-utils@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "archiver_frame.hpp"

#include "config.h"
#include "process.hpp"
#include "progress_dialog.hpp"

extern "C" {
#include "paths.h"
}

#include <wx/artprov.h>
#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/dirdlg.h>
#include <wx/filedlg.h>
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
    ID_SHOW_PROGRESS,
    ID_CANCEL_JOB,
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
    : wxFrame(nullptr, wxID_ANY, "DwarFS Archiver", wxDefaultPosition, wxSize(900, 680)),
      m_mode(opts.mode),
      m_pulse_timer(this, ID_PULSE_TIMER),
      m_quit_on_done(opts.quit_on_done),
      m_exit_code_out(opts.exit_code_out) {
    build_ui();
    bind_events();

    set_mode(opts.mode);
    m_open_viewer_cb->SetValue(opts.open_viewer);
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
    m_toolbar->AddTool(ID_SHOW_PROGRESS, "Progress",
                       wxArtProvider::GetBitmap(wxART_INFORMATION, wxART_TOOLBAR),
                       "Show progress dialog");
    m_toolbar->Realize();

    auto *root = new wxPanel(this);
    auto *root_sizer = new wxBoxSizer(wxVERTICAL);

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

    m_sources_list = new wxListBox(root, wxID_ANY, wxDefaultPosition, wxSize(-1, 110));
    src_box->Add(m_sources_list, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 6);
    root_sizer->Add(src_box, 0, wxEXPAND | wxALL, 8);

    auto *opt_box = new wxStaticBoxSizer(wxVERTICAL, root, "Options");

    auto *out_row = new wxBoxSizer(wxHORIZONTAL);
    m_output_label =
        new wxStaticText(root, wxID_ANY, "Output image:", wxDefaultPosition, wxSize(120, -1));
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
    m_open_viewer_cb = new wxCheckBox(root, wxID_ANY, "Open in Viewer when done");
    m_open_viewer_cb->SetValue(true);

    params_row->Add(m_level_label, 0, wxRIGHT | wxALIGN_CENTER_VERTICAL, 6);
    params_row->Add(m_level_spin, 0, wxRIGHT | wxALIGN_CENTER_VERTICAL, 16);
    params_row->Add(m_map_user_label, 0, wxRIGHT | wxALIGN_CENTER_VERTICAL, 6);
    params_row->Add(m_map_user_ctrl, 0, wxRIGHT | wxALIGN_CENTER_VERTICAL, 16);
    params_row->Add(m_open_viewer_cb, 0, wxALIGN_CENTER_VERTICAL);
    opt_box->Add(params_row, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 6);

    auto *act_row = new wxBoxSizer(wxHORIZONTAL);
    m_start_btn = new wxButton(root, ID_START_JOB, "Start");
    m_cancel_btn = new wxButton(root, ID_CANCEL_JOB, "Cancel");
    m_cancel_btn->Enable(false);
    m_progress_btn = new wxButton(root, ID_SHOW_PROGRESS, "Show Progress Dialog");
    m_status_label = new wxStaticText(root, wxID_ANY, "Idle");
    act_row->Add(m_start_btn, 0, wxRIGHT | wxALIGN_CENTER_VERTICAL, 6);
    act_row->Add(m_cancel_btn, 0, wxRIGHT | wxALIGN_CENTER_VERTICAL, 6);
    act_row->Add(m_progress_btn, 0, wxRIGHT | wxALIGN_CENTER_VERTICAL, 12);
    act_row->Add(m_status_label, 1, wxALIGN_CENTER_VERTICAL);
    opt_box->Add(act_row, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 6);

    root_sizer->Add(opt_box, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);

    wxFont mono(9, wxFONTFAMILY_TELETYPE, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL);
    m_log = new wxTextCtrl(root, wxID_ANY, "Progress and logs appear here.\n", wxDefaultPosition,
                           wxDefaultSize, wxTE_MULTILINE | wxTE_READONLY | wxTE_DONTWRAP);
    m_log->SetFont(mono);
    root_sizer->Add(m_log, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);

    root->SetSizer(root_sizer);

    m_progress_dlg = new ProgressDialog(this, [this]() { cancel_job(); });
}

void ArchiverFrame::bind_events() {
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { set_mode(MODE_ARCHIVE); }, ID_MODE_ARCHIVE);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { set_mode(MODE_UNARCHIVE); }, ID_MODE_UNARCHIVE);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { set_mode(MODE_CONVERT); }, ID_MODE_CONVERT);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { add_folder(); }, ID_ADD_FOLDER);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { add_files(); }, ID_ADD_FILES);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { start_job(); }, ID_START_JOB);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { show_progress_dialog(); }, ID_SHOW_PROGRESS);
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
    m_cancel_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { cancel_job(); });
    m_progress_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { show_progress_dialog(); });

    Bind(
        wxEVT_TIMER,
        [this](wxTimerEvent &) {
            if (m_running.load() && m_progress_dlg && m_progress_dlg->IsShown()) {
                m_progress_dlg->pulse_if_indeterminate();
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
    } else if (m == MODE_UNARCHIVE) {
        m_toolbar->ToggleTool(ID_MODE_UNARCHIVE, true);
        m_output_label->SetLabel("Output folder:");
    } else {
        m_toolbar->ToggleTool(ID_MODE_CONVERT, true);
        m_output_label->SetLabel("Output image:");
    }
    bool creating = (m == MODE_ARCHIVE || m == MODE_CONVERT);
    m_level_label->Enable(creating);
    m_level_spin->Enable(creating);
    m_map_user_label->Enable(creating);
    m_map_user_ctrl->Enable(creating);
    m_open_viewer_cb->Enable(creating);

    if (!m_sources.empty()) {
        m_output_ctrl->SetValue(wxString::FromUTF8(default_output_for(m_mode, m_sources)));
    }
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

void ArchiverFrame::show_progress_dialog() {
    if (m_progress_dlg) {
        m_progress_dlg->Show();
        m_progress_dlg->Raise();
    }
}

void ArchiverFrame::emit_ui_line(const std::string &line) {
    if (!m_alive.load()) {
        return;
    }
    int pct = parse_mkdwarfs_progress(line);
    CallAfter([this, line, pct]() {
        m_log->AppendText(wxString::FromUTF8(line + "\n"));
        m_status_label->SetLabel(wxString::FromUTF8(line));
        SetStatusText(wxString::FromUTF8(line));
        if (m_progress_dlg) {
            m_progress_dlg->append_line(line, pct);
        }
    });
}

void ArchiverFrame::start_job() {
    if (m_running.load()) {
        show_progress_dialog();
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
    bool job_open_viewer = m_open_viewer_cb->GetValue();

    m_running.store(true);
    m_start_btn->Enable(false);
    m_cancel_btn->Enable(true);
    m_toolbar->EnableTool(ID_START_JOB, false);
    m_log->Clear();
    m_status_label->SetLabel("Running...");
    m_status_label->SetForegroundColour(wxNullColour);
    SetStatusText("Running...");

    std::string dlg_title = (job_mode == MODE_ARCHIVE)     ? "Archiving to DwarFS..."
                            : (job_mode == MODE_UNARCHIVE) ? "Extracting DwarFS..."
                                                           : "Converting to DwarFS...";
    m_progress_dlg->reset(dlg_title);
    m_progress_dlg->Show();
    m_pulse_timer.Start(120);

    m_job_thread = std::thread(
        [this, job_mode, job_sources, output, job_level, job_open_viewer, map_uid, map_gid]() {
            int rc = -1;
            if (job_mode == MODE_ARCHIVE) {
                rc = execute_archive(job_sources, output, job_level, map_uid, map_gid);
            } else if (job_mode == MODE_UNARCHIVE) {
                rc = execute_unarchive(job_sources[0], output);
            } else {
                rc = execute_convert(job_sources[0], output, job_level, map_uid, map_gid);
            }

            if (rc == 0 && job_open_viewer &&
                (job_mode == MODE_ARCHIVE || job_mode == MODE_CONVERT)) {
                spawn_detached({"dwarfs-viewer", output});
            }

            if (!m_alive.load()) {
                return;
            }
            CallAfter([this, rc]() {
                m_pulse_timer.Stop();
                m_running.store(false);
                m_start_btn->Enable(true);
                m_cancel_btn->Enable(false);
                m_toolbar->EnableTool(ID_START_JOB, true);
                if (m_progress_dlg) {
                    m_progress_dlg->finish(rc);
                }
                m_last_exit_code = rc;
                if (m_exit_code_out) {
                    *m_exit_code_out = rc;
                }
                if (rc == 0) {
                    m_status_label->SetLabel("Done (exit 0)");
                    m_status_label->SetForegroundColour(wxColour(22, 130, 60));
                    SetStatusText("Done (exit 0)");
                } else {
                    m_status_label->SetLabel(wxString::Format("Failed (exit %d)", rc));
                    m_status_label->SetForegroundColour(wxColour(190, 35, 35));
                    SetStatusText(wxString::Format("Failed (exit %d)", rc));
                }
                m_status_label->Refresh();
                if (m_quit_on_done) {
                    Close(true);
                }
            });
        });
}

} // namespace dwarfs_gui
