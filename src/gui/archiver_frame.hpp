/*
 * Copyright (C) 2026 Lenik <dwarfs-utils@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef DWARFS_GUI_ARCHIVER_FRAME_HPP
#define DWARFS_GUI_ARCHIVER_FRAME_HPP

#include <wx/frame.h>
#include <wx/timer.h>

#include <atomic>
#include <string>
#include <sys/types.h>
#include <thread>
#include <vector>

class wxButton;
class wxCheckBox;
class wxListBox;
class wxSpinCtrl;
class wxStaticText;
class wxTextCtrl;
class wxToolBar;

namespace dwarfs_gui {

class ProgressDialog;

enum ArchiverMode {
    MODE_ARCHIVE = 0,
    MODE_UNARCHIVE = 1,
    MODE_CONVERT = 2,
};

struct ArchiverLaunchOptions {
    ArchiverMode mode = MODE_ARCHIVE;
    std::vector<std::string> sources;
    std::string output;
    bool auto_start = false;
    bool open_viewer = true;
    bool quit_on_done = false;
    int *exit_code_out = nullptr;
};

class ArchiverFrame : public wxFrame {
  public:
    explicit ArchiverFrame(const ArchiverLaunchOptions &opts);
    ~ArchiverFrame() override;
    int last_exit_code() const { return m_last_exit_code; }

  private:
    void build_ui();
    void bind_events();
    void show_about();
    void set_mode(ArchiverMode m);
    void refresh_sources_list();
    void add_folder();
    void add_files();
    void remove_selected_source();
    void browse_output();
    void show_progress_dialog();
    void emit_ui_line(const std::string &line);
    void start_job();
    void cancel_job();

    int run_mkdwarfs(const std::string &input_dir, const std::string &input_list_file,
                     const std::string &output, int level, const std::string &map_uid,
                     const std::string &map_gid);
    int execute_archive(const std::vector<std::string> &sources, const std::string &output,
                        int level, const std::string &map_uid, const std::string &map_gid);
    int execute_unarchive(const std::string &image, const std::string &output_dir);
    int execute_convert(const std::string &archive, const std::string &output, int level,
                        const std::string &map_uid, const std::string &map_gid);

    ArchiverMode m_mode;
    wxToolBar *m_toolbar = nullptr;
    wxButton *m_add_folder_btn = nullptr;
    wxButton *m_add_files_btn = nullptr;
    wxButton *m_remove_btn = nullptr;
    wxButton *m_clear_btn = nullptr;
    wxListBox *m_sources_list = nullptr;
    wxStaticText *m_output_label = nullptr;
    wxTextCtrl *m_output_ctrl = nullptr;
    wxButton *m_browse_out_btn = nullptr;
    wxStaticText *m_level_label = nullptr;
    wxSpinCtrl *m_level_spin = nullptr;
    wxStaticText *m_map_user_label = nullptr;
    wxTextCtrl *m_map_user_ctrl = nullptr;
    wxCheckBox *m_open_viewer_cb = nullptr;
    wxButton *m_start_btn = nullptr;
    wxButton *m_cancel_btn = nullptr;
    wxButton *m_progress_btn = nullptr;
    wxStaticText *m_status_label = nullptr;
    wxTextCtrl *m_log = nullptr;
    ProgressDialog *m_progress_dlg = nullptr;
    wxTimer m_pulse_timer;

    std::vector<std::string> m_sources;
    bool m_quit_on_done = false;
    int m_last_exit_code = 0;
    int *m_exit_code_out = nullptr;
    std::atomic<bool> m_alive{true};
    std::atomic<bool> m_running{false};
    std::atomic<pid_t> m_child_pid{0};
    std::thread m_job_thread;
};

} // namespace dwarfs_gui

#endif // DWARFS_GUI_ARCHIVER_FRAME_HPP
