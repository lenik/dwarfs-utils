/*
 * Copyright (C) 2026 Lenik <dwarfs-utils@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef DWARFS_GUI_VIEWER_FRAME_HPP
#define DWARFS_GUI_VIEWER_FRAME_HPP

#include <wx/frame.h>
#include <wx/timer.h>
#include <wx/treectrl.h>

#include <atomic>
#include <ctime>
#include <string>
#include <sys/types.h>
#include <thread>
#include <vector>

class wxButton;
class wxCheckBox;
class wxGauge;
class wxImageList;
class wxListCtrl;
class wxNotebook;
class wxPanel;
class wxSearchCtrl;
class wxSplitterWindow;
class wxStaticText;
class wxTextCtrl;
class wxToolBar;

namespace dwarfs_gui {

enum FileViewMode {
    VIEW_ICON = 0,
    VIEW_LIST = 1,
    VIEW_COMPACT = 2,
};

enum SortColumn {
    SORT_NAME = 0,
    SORT_SIZE = 1,
    SORT_TYPE = 2,
    SORT_MTIME = 3,
};

struct DirEntry {
    std::string name;
    std::string rel_path;
    std::string full_path;
    std::string type_label;
    bool is_dir = false;
    bool is_symlink = false;
    unsigned long long size = 0;
    time_t mtime = 0;
};

class ViewerFrame : public wxFrame {
  public:
    ViewerFrame(const std::string &initial_image, int initial_tab);
    ~ViewerFrame() override;

  private:
    void build_ui();
    void build_content_tab();
    void build_metadata_tab(const wxFont &mono);
    void build_integrity_tab(const wxFont &mono);
    void bind_events();
    void show_about();
    void sync_toolbar_tab(int idx);
    void select_tab(int idx);
    void pick_image();
    void open_image(const std::string &path, bool auto_integrity);
    void update_mount_ui();
    void reload_current_tab();
    void on_tab_activated(int sel);

    // Mount & DwarFS operations (viewer_ops.cpp)
    void load_metadata();
    bool ensure_mounted();
    void unmount_current(bool silent);
    void do_mount();
    void do_unmount();
    void start_integrity();
    void stop_integrity();

    // Nemo-style browser navigation & actions (viewer_nav.cpp)
    void bind_tree_events();
    void init_tree();
    void populate_tree_children(const wxTreeItemId &parent_id, const std::string &rel);
    void sync_tree_selection(const std::string &rel);
    void navigate_to(const std::string &rel, bool record_history = true);
    void load_directory(const std::string &rel);
    void run_search_filter();
    void render_file_list();
    void set_view_mode(FileViewMode mode);
    void set_sort(SortColumn col);
    void nav_back();
    void nav_forward();
    void nav_up();
    void nav_home();
    void nav_location_entered();
    void update_nav_buttons();
    void update_selection_status();
    std::vector<DirEntry> selected_entries() const;
    void open_selected();
    void copy_selected_files();
    void copy_selected_paths();
    void extract_selected_to();
    void show_selected_properties();
    void open_current_in_fm();
    void open_current_in_terminal();
    void show_list_context_menu(const wxPoint &pos);
    void toggle_search_bar(bool show);
    void toggle_sidebar();

    wxToolBar *m_toolbar = nullptr;
    wxNotebook *m_notebook = nullptr;

    // Content browser widgets
    wxButton *m_back_btn = nullptr;
    wxButton *m_fwd_btn = nullptr;
    wxButton *m_up_btn = nullptr;
    wxButton *m_home_btn = nullptr;
    wxTextCtrl *m_location_bar = nullptr;
    wxButton *m_view_icon_btn = nullptr;
    wxButton *m_view_list_btn = nullptr;
    wxButton *m_view_compact_btn = nullptr;
    wxPanel *m_search_panel = nullptr;
    wxSearchCtrl *m_search_ctrl = nullptr;
    wxCheckBox *m_search_recursive_cb = nullptr;
    wxSplitterWindow *m_splitter = nullptr;
    wxTreeCtrl *m_dir_tree = nullptr;
    wxListCtrl *m_file_list = nullptr;
    wxImageList *m_small_icons = nullptr;
    wxImageList *m_large_icons = nullptr;

    // Metadata & Integrity widgets
    wxTextCtrl *m_meta_text = nullptr;
    wxButton *m_integrity_run_btn = nullptr;
    wxButton *m_integrity_stop_btn = nullptr;
    wxGauge *m_integrity_gauge = nullptr;
    wxStaticText *m_integrity_status = nullptr;
    wxTextCtrl *m_integrity_log = nullptr;
    wxTimer m_pulse_timer;

    // State
    std::string m_image;
    std::string m_mount_path;
    std::string m_cwd;
    std::vector<std::string> m_history;
    int m_history_pos = -1;
    std::vector<DirEntry> m_entries;
    FileViewMode m_view_mode = VIEW_LIST;
    SortColumn m_sort_col = SORT_NAME;
    bool m_sort_asc = true;
    bool m_dirs_first = true;
    bool m_show_hidden = false;
    bool m_sidebar_visible = true;
    int m_sash_pos = 240;
    bool m_meta_loaded = false;
    bool m_syncing_tree = false;

    std::atomic<bool> m_alive{true};
    std::atomic<bool> m_integrity_running{false};
    std::atomic<pid_t> m_integrity_pgid{0};
    std::thread m_meta_thread;
    std::thread m_integrity_thread;
};

} // namespace dwarfs_gui

#endif // DWARFS_GUI_VIEWER_FRAME_HPP
