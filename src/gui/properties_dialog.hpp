/*
 * Copyright (C) 2026 Lenik <dwarfs-utils@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef DWARFS_GUI_PROPERTIES_DIALOG_HPP
#define DWARFS_GUI_PROPERTIES_DIALOG_HPP

#include <wx/dialog.h>

#include <string>

namespace dwarfs_gui {

// Read-only Nemo-style Properties dialog for a file or directory inside a mounted DwarFS image.
class PropertiesDialog : public wxDialog {
  public:
    PropertiesDialog(wxWindow *parent, const std::string &full_path, const std::string &rel_path);
};

} // namespace dwarfs_gui

#endif // DWARFS_GUI_PROPERTIES_DIALOG_HPP
