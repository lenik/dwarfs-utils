/*
 * Copyright (C) 2026 Lenik <dwarfs-utils@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef DWARFS_GUI_OUTPUT_DIALOG_HPP
#define DWARFS_GUI_OUTPUT_DIALOG_HPP

#include "process.hpp"

#include <wx/dialog.h>

#include <string>

class wxTextCtrl;

namespace dwarfs_gui {

// Non-modal window displaying full fdmux-captured stdout/stderr with distinct colors.
class OutputDialog : public wxDialog {
  public:
    explicit OutputDialog(wxWindow *parent, const std::string &title = "Output Log");

    void clear_log();
    void append_line(StreamChannel channel, const std::string &line);

  private:
    wxTextCtrl *m_log = nullptr;
};

} // namespace dwarfs_gui

#endif // DWARFS_GUI_OUTPUT_DIALOG_HPP
