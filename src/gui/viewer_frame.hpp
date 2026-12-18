/*
 * Copyright (C) 2026 Lenik <dwarfs-utils@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef DWARFS_GUI_VIEWER_FRAME_HPP
#define DWARFS_GUI_VIEWER_FRAME_HPP

#include <wx/frame.h>
#include <wx/timer.h>

#include <atomic>
#include <string>
#include <sys/types.h>
#include <thread>
#include <vector>

class wxButton;
class wxGauge;
class wxListCtrl;
class wxNotebook;
class wxStaticText;
class wxTextCtrl;
class wxToolBar;

namespace dwarfs_gui {

struct DirEntry {
    std::string name;
    std::string rel_path;
    bool is_dir;
    bool is_symlink;
    unsigned long long size;
};

class ViewerFrame : public wxFrame {
  public:
    ViewerFrame(const std::string &initial_image, int initial_tab);
    ~ViewerFrame() override;

  private:
    void build_ui();
    void bind_events();
    void show_about();
    void sync_toolbar_tab(int idx);
    void select_tab(int idx);
    void pick_image();
    void open_image(const std::string &path, bool auto_integrity);
    void update_mount_ui();
    void reload_current_tab();
    void on_tab_activated(int sel);
    void load_metadata();
    bool ensure_mounted();
    void do_mount();
    void do_unmount();
    void load_directory(const std::string &rel);
    void nav_up();
    void start_integrity();
    void stop_integrity();

    wxToolBar *m_toolbar = nullptr;
    wxNotebook *m_notebook = nullptr;
    wxTextCtrl *m_meta_text = nullptr;
    wxButton *m_nav_up_btn = nullptr;
    wxTextCtrl *m_nav_path = nullptr;
    wxButton *m_nav_open_btn = nullptr;
    wxListCtrl *m_dir_list = nullptr;
    wxButton *m_integrity_run_btn = nullptr;
    wxButton *m_integrity_stop_btn = nullptr;
    wxGauge *m_integrity_gauge = nullptr;
    wxStaticText *m_integrity_status = nullptr;
    wxTextCtrl *m_integrity_log = nullptr;
    wxTimer m_pulse_timer;

    std::string m_image;
    std::string m_mount_path;
    std::string m_cwd;
    std::vector<DirEntry> m_entries;
    bool m_meta_loaded = false;

    std::atomic<bool> m_alive{true};
    std::atomic<bool> m_integrity_running{false};
    std::atomic<pid_t> m_integrity_pid{0};
    std::thread m_meta_thread;
    std::thread m_integrity_thread;
};

} // namespace dwarfs_gui

#endif // DWARFS_GUI_VIEWER_FRAME_HPP
