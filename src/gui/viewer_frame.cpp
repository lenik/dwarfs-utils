/*
 * Copyright (C) 2026 Lenik <dwarfs-utils@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "viewer_frame.hpp"

#include "config.h"
#include "process.hpp"

#include <wx/artprov.h>
#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/filedlg.h>
#include <wx/gauge.h>
#include <wx/imaglist.h>
#include <wx/listctrl.h>
#include <wx/menu.h>
#include <wx/msgdlg.h>
#include <wx/notebook.h>
#include <wx/panel.h>
#include <wx/sizer.h>
#include <wx/splitter.h>
#include <wx/srchctrl.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/toolbar.h>

namespace dwarfs_gui {

namespace {

enum {
    ID_OPEN = wxID_HIGHEST + 1,
    ID_TAB_CONTENT,
    ID_TAB_META,
    ID_TAB_INTEGRITY,
    ID_MOUNT,
    ID_UNMOUNT,
    ID_REFRESH,
    ID_NAV_BACK,
    ID_NAV_FWD,
    ID_NAV_UP,
    ID_NAV_HOME,
    ID_FOCUS_LOC,
    ID_VIEW_ICON,
    ID_VIEW_LIST,
    ID_VIEW_COMPACT,
    ID_TOGGLE_HIDDEN,
    ID_TOGGLE_SIDEBAR,
    ID_TOGGLE_SEARCH,
    ID_SORT_NAME,
    ID_SORT_SIZE,
    ID_SORT_TYPE,
    ID_SORT_MTIME,
    ID_SORT_DIRS_FIRST,
    ID_SELECT_ALL,
    ID_COPY_FILES,
    ID_COPY_PATH,
    ID_EXTRACT_TO,
    ID_OPEN_IN_FM,
    ID_OPEN_IN_TERM,
    ID_PROPERTIES,
    ID_RUN_INTEGRITY,
    ID_STOP_INTEGRITY,
    ID_PULSE_TIMER,
};

} // namespace

ViewerFrame::ViewerFrame(const std::string &initial_image, int initial_tab)
    : wxFrame(nullptr, wxID_ANY, "DwarFS Viewer", wxDefaultPosition, wxSize(1100, 740)),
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
    unmount_current(true);
    delete m_small_icons;
    delete m_large_icons;
}

void ViewerFrame::build_ui() {
    CreateStatusBar(3);
    int widths[] = {-2, -2, -1};
    SetStatusWidths(3, widths);
    SetStatusText("0 items", 0);
    SetStatusText("No image open", 1);
    SetStatusText("Unmounted", 2);

    auto *menu_bar = new wxMenuBar();

    auto *file_menu = new wxMenu();
    file_menu->Append(ID_OPEN, "&Open Image...\tCtrl+O");
    file_menu->AppendSeparator();
    file_menu->Append(ID_EXTRACT_TO, "&Extract / Copy To...");
    file_menu->Append(ID_OPEN_IN_FM, "Open in System &File Manager");
    file_menu->Append(ID_OPEN_IN_TERM, "Open in &Terminal");
    file_menu->Append(ID_PROPERTIES, "&Properties\tAlt+Return");
    file_menu->AppendSeparator();
    file_menu->Append(ID_MOUNT, "&Mount");
    file_menu->Append(ID_UNMOUNT, "&Unmount");
    file_menu->AppendSeparator();
    file_menu->Append(wxID_EXIT, "E&xit\tCtrl+Q");
    menu_bar->Append(file_menu, "&File");

    auto *edit_menu = new wxMenu();
    edit_menu->Append(ID_COPY_FILES, "&Copy\tCtrl+C");
    edit_menu->Append(ID_COPY_PATH, "Copy &Path\tCtrl+Shift+C");
    edit_menu->AppendSeparator();
    edit_menu->Append(ID_SELECT_ALL, "Select &All\tCtrl+A");
    edit_menu->Append(ID_TOGGLE_SEARCH, "&Find / Filter...\tCtrl+F");
    menu_bar->Append(edit_menu, "&Edit");

    auto *view_menu = new wxMenu();
    view_menu->AppendRadioItem(ID_VIEW_ICON, "&Icon View\tCtrl+1");
    view_menu->AppendRadioItem(ID_VIEW_LIST, "&List View\tCtrl+2");
    view_menu->AppendRadioItem(ID_VIEW_COMPACT, "&Compact View\tCtrl+3");
    view_menu->Check(ID_VIEW_LIST, true);
    view_menu->AppendSeparator();
    view_menu->AppendCheckItem(ID_TOGGLE_HIDDEN, "Show &Hidden Files\tCtrl+H");
    view_menu->AppendCheckItem(ID_TOGGLE_SIDEBAR, "Show &Directory Tree\tF9");
    view_menu->Check(ID_TOGGLE_SIDEBAR, true);
    view_menu->AppendSeparator();
    auto *sort_menu = new wxMenu();
    sort_menu->AppendRadioItem(ID_SORT_NAME, "By &Name");
    sort_menu->AppendRadioItem(ID_SORT_SIZE, "By &Size");
    sort_menu->AppendRadioItem(ID_SORT_TYPE, "By &Type");
    sort_menu->AppendRadioItem(ID_SORT_MTIME, "By &Modified Date");
    sort_menu->AppendSeparator();
    sort_menu->AppendCheckItem(ID_SORT_DIRS_FIRST, "&Folders First");
    sort_menu->Check(ID_SORT_DIRS_FIRST, true);
    view_menu->AppendSubMenu(sort_menu, "&Sort");
    view_menu->AppendSeparator();
    view_menu->Append(ID_REFRESH, "&Refresh\tF5");
    menu_bar->Append(view_menu, "&View");

    auto *go_menu = new wxMenu();
    go_menu->Append(ID_NAV_BACK, "&Back\tAlt+Left");
    go_menu->Append(ID_NAV_FWD, "&Forward\tAlt+Right");
    go_menu->Append(ID_NAV_UP, "&Parent Folder\tAlt+Up");
    go_menu->Append(ID_NAV_HOME, "&Root Folder\tAlt+Home");
    go_menu->AppendSeparator();
    go_menu->Append(ID_FOCUS_LOC, "&Location Bar\tCtrl+L");
    menu_bar->Append(go_menu, "&Go");

    auto *tools_menu = new wxMenu();
    tools_menu->Append(ID_TAB_CONTENT, "&Content Browser");
    tools_menu->Append(ID_TAB_META, "Image &Metadata (dwarfsck -j)");
    tools_menu->Append(ID_TAB_INTEGRITY, "&Integrity Check (dwarfsck)");
    menu_bar->Append(tools_menu, "&Tools");

    auto *help_menu = new wxMenu();
    help_menu->Append(wxID_ABOUT, "&About DwarFS Viewer");
    menu_bar->Append(help_menu, "&Help");
    SetMenuBar(menu_bar);

    m_toolbar = CreateToolBar(wxTB_HORIZONTAL | wxTB_TEXT | wxTB_FLAT);
    m_toolbar->AddTool(ID_OPEN, "Open", wxArtProvider::GetBitmap(wxART_FILE_OPEN, wxART_TOOLBAR),
                       "Open a DwarFS image");
    m_toolbar->AddSeparator();
    m_toolbar->AddRadioTool(ID_TAB_CONTENT, "Browse",
                            wxArtProvider::GetBitmap(wxART_FOLDER_OPEN, wxART_TOOLBAR),
                            wxNullBitmap, "Browse mounted filesystem");
    m_toolbar->AddRadioTool(ID_TAB_META, "Metadata",
                            wxArtProvider::GetBitmap(wxART_INFORMATION, wxART_TOOLBAR),
                            wxNullBitmap, "Image metadata (dwarfsck -j)");
    m_toolbar->AddRadioTool(ID_TAB_INTEGRITY, "Integrity",
                            wxArtProvider::GetBitmap(wxART_TICK_MARK, wxART_TOOLBAR),
                            wxNullBitmap, "Check block integrity (dwarfsck)");
    m_toolbar->AddSeparator();
    m_toolbar->AddTool(ID_MOUNT, "Mount", wxArtProvider::GetBitmap(wxART_HARDDISK, wxART_TOOLBAR),
                       "FUSE-mount image at sibling directory");
    m_toolbar->AddTool(ID_UNMOUNT, "Unmount", wxArtProvider::GetBitmap(wxART_DELETE, wxART_TOOLBAR),
                       "Unmount sibling directory");
    m_toolbar->AddTool(ID_REFRESH, "Refresh", wxArtProvider::GetBitmap(wxART_REDO, wxART_TOOLBAR),
                       "Reload current view");
    m_toolbar->Realize();

    m_small_icons = new wxImageList(16, 16, true);
    m_small_icons->Add(wxArtProvider::GetBitmap(wxART_FOLDER, wxART_LIST, wxSize(16, 16)));
    m_small_icons->Add(wxArtProvider::GetBitmap(wxART_NORMAL_FILE, wxART_LIST, wxSize(16, 16)));
    m_small_icons->Add(wxArtProvider::GetBitmap(wxART_GO_FORWARD, wxART_LIST, wxSize(16, 16)));

    m_large_icons = new wxImageList(48, 48, true);
    m_large_icons->Add(wxArtProvider::GetBitmap(wxART_FOLDER, wxART_OTHER, wxSize(48, 48)));
    m_large_icons->Add(wxArtProvider::GetBitmap(wxART_NORMAL_FILE, wxART_OTHER, wxSize(48, 48)));
    m_large_icons->Add(wxArtProvider::GetBitmap(wxART_GO_FORWARD, wxART_OTHER, wxSize(48, 48)));

    auto *root = new wxPanel(this);
    auto *root_sizer = new wxBoxSizer(wxVERTICAL);
    m_notebook = new wxNotebook(root, wxID_ANY);

    wxFont mono(10, wxFONTFAMILY_TELETYPE, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL);
    build_content_tab();
    build_metadata_tab(mono);
    build_integrity_tab(mono);

    root_sizer->Add(m_notebook, 1, wxEXPAND);
    root->SetSizer(root_sizer);
    update_mount_ui();
    update_nav_buttons();
}

void ViewerFrame::build_content_tab() {
    auto *panel = new wxPanel(m_notebook);
    auto *sizer = new wxBoxSizer(wxVERTICAL);

    // Navigation & View-mode bar
    auto *nav_bar = new wxBoxSizer(wxHORIZONTAL);
    m_back_btn = new wxButton(panel, ID_NAV_BACK, wxString::FromUTF8("\xe2\x97\x80"),
                              wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
    m_back_btn->SetToolTip("Back (Alt+Left)");
    m_fwd_btn = new wxButton(panel, ID_NAV_FWD, wxString::FromUTF8("\xe2\x96\xb6"),
                             wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
    m_fwd_btn->SetToolTip("Forward (Alt+Right)");
    m_up_btn = new wxButton(panel, ID_NAV_UP, wxString::FromUTF8("\xe2\x96\xb2"),
                            wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
    m_up_btn->SetToolTip("Parent Folder (Alt+Up)");
    m_home_btn = new wxButton(panel, ID_NAV_HOME, "Root", wxDefaultPosition, wxDefaultSize,
                              wxBU_EXACTFIT);
    m_home_btn->SetToolTip("Image Root (Alt+Home)");

    m_location_bar =
        new wxTextCtrl(panel, wxID_ANY, "/", wxDefaultPosition, wxDefaultSize, wxTE_PROCESS_ENTER);
    m_location_bar->SetToolTip("Location inside image (Ctrl+L)");

    m_view_icon_btn = new wxButton(panel, ID_VIEW_ICON, "Icon", wxDefaultPosition, wxSize(56, -1));
    m_view_list_btn = new wxButton(panel, ID_VIEW_LIST, "List", wxDefaultPosition, wxSize(52, -1));
    m_view_compact_btn =
        new wxButton(panel, ID_VIEW_COMPACT, "Compact", wxDefaultPosition, wxSize(76, -1));

    nav_bar->Add(m_back_btn, 0, wxRIGHT | wxALIGN_CENTER_VERTICAL, 3);
    nav_bar->Add(m_fwd_btn, 0, wxRIGHT | wxALIGN_CENTER_VERTICAL, 3);
    nav_bar->Add(m_up_btn, 0, wxRIGHT | wxALIGN_CENTER_VERTICAL, 3);
    nav_bar->Add(m_home_btn, 0, wxRIGHT | wxALIGN_CENTER_VERTICAL, 6);
    nav_bar->Add(m_location_bar, 1, wxRIGHT | wxALIGN_CENTER_VERTICAL, 6);
    nav_bar->Add(m_view_icon_btn, 0, wxRIGHT | wxALIGN_CENTER_VERTICAL, 3);
    nav_bar->Add(m_view_list_btn, 0, wxRIGHT | wxALIGN_CENTER_VERTICAL, 3);
    nav_bar->Add(m_view_compact_btn, 0, wxALIGN_CENTER_VERTICAL);
    sizer->Add(nav_bar, 0, wxEXPAND | wxALL, 6);

    // Toggleable Search / Filter bar (Ctrl+F)
    m_search_panel = new wxPanel(panel);
    auto *search_row = new wxBoxSizer(wxHORIZONTAL);
    m_search_ctrl = new wxSearchCtrl(m_search_panel, wxID_ANY, "", wxDefaultPosition,
                                     wxDefaultSize, wxTE_PROCESS_ENTER);
    m_search_ctrl->ShowSearchButton(true);
    m_search_ctrl->ShowCancelButton(true);
    m_search_ctrl->SetDescriptiveText("Filter / search files...");
    m_search_recursive_cb = new wxCheckBox(m_search_panel, wxID_ANY, "Recursive");
    auto *close_search_btn =
        new wxButton(m_search_panel, wxID_ANY, "Close", wxDefaultPosition, wxSize(60, -1));
    close_search_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { toggle_search_bar(false); });
    search_row->Add(m_search_ctrl, 1, wxRIGHT | wxALIGN_CENTER_VERTICAL, 8);
    search_row->Add(m_search_recursive_cb, 0, wxRIGHT | wxALIGN_CENTER_VERTICAL, 8);
    search_row->Add(close_search_btn, 0, wxALIGN_CENTER_VERTICAL);
    m_search_panel->SetSizer(search_row);
    m_search_panel->Hide();
    sizer->Add(m_search_panel, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 6);

    // Split pane: DirTree (left) + FileList (right)
    m_splitter = new wxSplitterWindow(panel, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                                      wxSP_LIVE_UPDATE | wxSP_3DSASH);
    m_splitter->SetMinimumPaneSize(140);

    m_dir_tree = new wxTreeCtrl(m_splitter, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                                wxTR_DEFAULT_STYLE | wxTR_HIDE_ROOT | wxTR_SINGLE);
    m_dir_tree->SetImageList(m_small_icons);

    m_file_list =
        new wxListCtrl(m_splitter, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxLC_REPORT);
    m_file_list->SetImageList(m_small_icons, wxIMAGE_LIST_SMALL);
    m_file_list->SetImageList(m_large_icons, wxIMAGE_LIST_NORMAL);
    m_file_list->InsertColumn(0, "Name", wxLIST_FORMAT_LEFT, 360);
    m_file_list->InsertColumn(1, "Size", wxLIST_FORMAT_RIGHT, 110);
    m_file_list->InsertColumn(2, "Type", wxLIST_FORMAT_LEFT, 110);
    m_file_list->InsertColumn(3, "Modified", wxLIST_FORMAT_LEFT, 165);

    m_splitter->SplitVertically(m_dir_tree, m_file_list, m_sash_pos);
    sizer->Add(m_splitter, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 6);

    panel->SetSizer(sizer);
    m_notebook->AddPage(panel, "Browse", true);
}

void ViewerFrame::build_metadata_tab(const wxFont &mono) {
    auto *panel = new wxPanel(m_notebook);
    auto *sizer = new wxBoxSizer(wxVERTICAL);
    m_meta_text = new wxTextCtrl(panel, wxID_ANY,
                                 "Open a .dwarfs / .dwfs / .dw image to inspect metadata.",
                                 wxDefaultPosition, wxDefaultSize,
                                 wxTE_MULTILINE | wxTE_READONLY | wxTE_DONTWRAP);
    m_meta_text->SetFont(mono);
    sizer->Add(m_meta_text, 1, wxEXPAND | wxALL, 6);
    panel->SetSizer(sizer);
    m_notebook->AddPage(panel, "Metadata", false);
}

void ViewerFrame::build_integrity_tab(const wxFont &mono) {
    auto *panel = new wxPanel(m_notebook);
    auto *sizer = new wxBoxSizer(wxVERTICAL);

    auto *ctrl_bar = new wxBoxSizer(wxHORIZONTAL);
    m_integrity_run_btn = new wxButton(panel, ID_RUN_INTEGRITY, "Run dwarfsck --check-integrity");
    m_integrity_stop_btn = new wxButton(panel, ID_STOP_INTEGRITY, "Stop");
    m_integrity_stop_btn->Enable(false);
    m_integrity_gauge = new wxGauge(panel, wxID_ANY, 100, wxDefaultPosition, wxSize(180, -1),
                                    wxGA_HORIZONTAL | wxGA_SMOOTH);
    m_integrity_status = new wxStaticText(panel, wxID_ANY, "Idle");

    ctrl_bar->Add(m_integrity_run_btn, 0, wxRIGHT | wxALIGN_CENTER_VERTICAL, 6);
    ctrl_bar->Add(m_integrity_stop_btn, 0, wxRIGHT | wxALIGN_CENTER_VERTICAL, 10);
    ctrl_bar->Add(m_integrity_gauge, 0, wxRIGHT | wxALIGN_CENTER_VERTICAL, 10);
    ctrl_bar->Add(m_integrity_status, 1, wxALIGN_CENTER_VERTICAL);
    sizer->Add(ctrl_bar, 0, wxEXPAND | wxALL, 6);

    m_integrity_log = new wxTextCtrl(
        panel, wxID_ANY, "Click 'Run dwarfsck --check-integrity' to verify all blocks.",
        wxDefaultPosition, wxDefaultSize,
        wxTE_MULTILINE | wxTE_READONLY | wxTE_RICH2 | wxTE_DONTWRAP);
    m_integrity_log->SetFont(mono);
    sizer->Add(m_integrity_log, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 6);

    panel->SetSizer(sizer);
    m_notebook->AddPage(panel, "Integrity", false);
}

void ViewerFrame::bind_events() {
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { pick_image(); }, ID_OPEN);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { select_tab(0); }, ID_TAB_CONTENT);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { select_tab(1); }, ID_TAB_META);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { select_tab(2); }, ID_TAB_INTEGRITY);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { do_mount(); }, ID_MOUNT);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { do_unmount(); }, ID_UNMOUNT);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { reload_current_tab(); }, ID_REFRESH);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { Close(true); }, wxID_EXIT);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { show_about(); }, wxID_ABOUT);

    Bind(wxEVT_MENU, [this](wxCommandEvent &) { nav_back(); }, ID_NAV_BACK);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { nav_forward(); }, ID_NAV_FWD);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { nav_up(); }, ID_NAV_UP);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { nav_home(); }, ID_NAV_HOME);
    Bind(
        wxEVT_MENU,
        [this](wxCommandEvent &) {
            select_tab(0);
            m_location_bar->SetFocus();
            m_location_bar->SelectAll();
        },
        ID_FOCUS_LOC);

    Bind(wxEVT_MENU, [this](wxCommandEvent &) { set_view_mode(VIEW_ICON); }, ID_VIEW_ICON);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { set_view_mode(VIEW_LIST); }, ID_VIEW_LIST);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { set_view_mode(VIEW_COMPACT); }, ID_VIEW_COMPACT);
    Bind(
        wxEVT_MENU,
        [this](wxCommandEvent &ev) {
            m_show_hidden = ev.IsChecked();
            load_directory(m_cwd);
        },
        ID_TOGGLE_HIDDEN);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { toggle_sidebar(); }, ID_TOGGLE_SIDEBAR);
    Bind(
        wxEVT_MENU,
        [this](wxCommandEvent &) {
            select_tab(0);
            toggle_search_bar(!m_search_panel->IsShown());
        },
        ID_TOGGLE_SEARCH);

    Bind(wxEVT_MENU, [this](wxCommandEvent &) { set_sort(SORT_NAME); }, ID_SORT_NAME);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { set_sort(SORT_SIZE); }, ID_SORT_SIZE);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { set_sort(SORT_TYPE); }, ID_SORT_TYPE);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { set_sort(SORT_MTIME); }, ID_SORT_MTIME);
    Bind(
        wxEVT_MENU,
        [this](wxCommandEvent &ev) {
            m_dirs_first = ev.IsChecked();
            render_file_list();
        },
        ID_SORT_DIRS_FIRST);

    Bind(
        wxEVT_MENU,
        [this](wxCommandEvent &) {
            for (long i = 0; i < m_file_list->GetItemCount(); ++i) {
                m_file_list->SetItemState(i, wxLIST_STATE_SELECTED, wxLIST_STATE_SELECTED);
            }
            update_selection_status();
        },
        ID_SELECT_ALL);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { copy_selected_files(); }, ID_COPY_FILES);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { copy_selected_paths(); }, ID_COPY_PATH);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { extract_selected_to(); }, ID_EXTRACT_TO);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { open_current_in_fm(); }, ID_OPEN_IN_FM);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { open_current_in_terminal(); }, ID_OPEN_IN_TERM);
    Bind(wxEVT_MENU, [this](wxCommandEvent &) { show_selected_properties(); }, ID_PROPERTIES);

    m_back_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { nav_back(); });
    m_fwd_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { nav_forward(); });
    m_up_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { nav_up(); });
    m_home_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { nav_home(); });
    m_location_bar->Bind(wxEVT_TEXT_ENTER, [this](wxCommandEvent &) { nav_location_entered(); });

    m_view_icon_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { set_view_mode(VIEW_ICON); });
    m_view_list_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { set_view_mode(VIEW_LIST); });
    m_view_compact_btn->Bind(wxEVT_BUTTON,
                             [this](wxCommandEvent &) { set_view_mode(VIEW_COMPACT); });

    m_search_ctrl->Bind(wxEVT_TEXT, [this](wxCommandEvent &) { run_search_filter(); });
    m_search_ctrl->Bind(wxEVT_SEARCHCTRL_CANCEL_BTN, [this](wxCommandEvent &) {
        m_search_ctrl->Clear();
        load_directory(m_cwd);
    });
    m_search_recursive_cb->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent &) { run_search_filter(); });

    m_notebook->Bind(wxEVT_NOTEBOOK_PAGE_CHANGED, [this](wxBookCtrlEvent &ev) {
        int sel = ev.GetSelection();
        sync_toolbar_tab(sel);
        on_tab_activated(sel);
        ev.Skip();
    });

    bind_tree_events();
    m_file_list->Bind(wxEVT_LIST_ITEM_ACTIVATED, [this](wxListEvent &) { open_selected(); });
    m_file_list->Bind(wxEVT_LIST_ITEM_SELECTED,
                      [this](wxListEvent &) { update_selection_status(); });
    m_file_list->Bind(wxEVT_LIST_ITEM_DESELECTED,
                      [this](wxListEvent &) { update_selection_status(); });
    m_file_list->Bind(wxEVT_LIST_COL_CLICK, [this](wxListEvent &ev) {
        int c = ev.GetColumn();
        if (c >= 0 && c <= 3) {
            set_sort(static_cast<SortColumn>(c));
        }
    });
    m_file_list->Bind(wxEVT_LIST_ITEM_RIGHT_CLICK,
                      [this](wxListEvent &ev) { show_list_context_menu(ev.GetPoint()); });
    m_file_list->Bind(wxEVT_CONTEXT_MENU, [this](wxContextMenuEvent &ev) {
        wxPoint pt = ev.GetPosition();
        if (pt == wxDefaultPosition) {
            pt = wxPoint(20, 20);
        } else {
            pt = m_file_list->ScreenToClient(pt);
        }
        show_list_context_menu(pt);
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
                                  "Native wxWidgets read-only file browser for DwarFS images.\n"
                                  "Copyright (C) %d %s <%s>\n"
                                  "License: AGPL-3.0-or-later",
                                  PROJECT_VERSION, PROJECT_YEAR, PROJECT_AUTHOR, PROJECT_EMAIL),
                 "About DwarFS Viewer", wxOK | wxICON_INFORMATION, this);
}

void ViewerFrame::sync_toolbar_tab(int idx) {
    if (idx == 0) {
        m_toolbar->ToggleTool(ID_TAB_CONTENT, true);
    } else if (idx == 1) {
        m_toolbar->ToggleTool(ID_TAB_META, true);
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

void ViewerFrame::reload_current_tab() {
    if (m_image.empty()) {
        return;
    }
    int sel = m_notebook->GetSelection();
    if (sel == 0) {
        load_directory(m_cwd);
    } else if (sel == 1) {
        m_meta_loaded = false;
        load_metadata();
    } else if (sel == 2) {
        start_integrity();
    }
}

void ViewerFrame::on_tab_activated(int sel) {
    if (m_image.empty()) {
        return;
    }
    if (sel == 0) {
        if (ensure_mounted()) {
            load_directory(m_cwd);
        }
    } else if (sel == 1 && !m_meta_loaded) {
        load_metadata();
    }
}

} // namespace dwarfs_gui
