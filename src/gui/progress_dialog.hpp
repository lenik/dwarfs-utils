/*
 * Copyright (C) 2026 Lenik <dwarfs-utils@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef DWARFS_GUI_PROGRESS_DIALOG_HPP
#define DWARFS_GUI_PROGRESS_DIALOG_HPP

#include <wx/dialog.h>

#include <functional>
#include <string>

class wxButton;
class wxGauge;
class wxStaticText;
class wxTextCtrl;

namespace dwarfs_gui {

class ProgressDialog : public wxDialog {
  public:
    ProgressDialog(wxWindow *parent, const std::function<void()> &on_cancel);

    void reset(const std::string &title);
    void append_line(const std::string &line, int pct);
    void pulse_if_indeterminate();
    void finish(int exit_code);

  private:
    std::function<void()> m_on_cancel;
    wxStaticText *m_status = nullptr;
    wxGauge *m_gauge = nullptr;
    wxStaticText *m_percent = nullptr;
    wxTextCtrl *m_log = nullptr;
    wxButton *m_cancel_btn = nullptr;
    wxButton *m_close_btn = nullptr;
    bool m_has_percent = false;
};

} // namespace dwarfs_gui

#endif // DWARFS_GUI_PROGRESS_DIALOG_HPP
