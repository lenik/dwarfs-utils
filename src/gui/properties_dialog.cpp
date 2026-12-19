/*
 * Copyright (C) 2026 Lenik <dwarfs-utils@bodz.net>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "properties_dialog.hpp"

#include "process.hpp"

#include <wx/button.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>

#include <cstdio>
#include <ctime>
#include <filesystem>
#include <grp.h>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

namespace fs = std::filesystem;

namespace dwarfs_gui {

namespace {

std::string format_mode(mode_t m) {
    char s[11];
    s[0] = S_ISDIR(m) ? 'd' : (S_ISLNK(m) ? 'l' : '-');
    s[1] = (m & S_IRUSR) ? 'r' : '-';
    s[2] = (m & S_IWUSR) ? 'w' : '-';
    s[3] = (m & S_IXUSR) ? 'x' : '-';
    s[4] = (m & S_IRGRP) ? 'r' : '-';
    s[5] = (m & S_IWGRP) ? 'w' : '-';
    s[6] = (m & S_IXGRP) ? 'x' : '-';
    s[7] = (m & S_IROTH) ? 'r' : '-';
    s[8] = (m & S_IWOTH) ? 'w' : '-';
    s[9] = (m & S_IXOTH) ? 'x' : '-';
    s[10] = '\0';
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%s (0%03o)", s, static_cast<unsigned>(m & 07777));
    return buf;
}

std::string format_time(time_t t) {
    struct tm tm_buf{};
    localtime_r(&t, &tm_buf);
    char buf[64];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tm_buf);
    return buf;
}

} // namespace

PropertiesDialog::PropertiesDialog(wxWindow *parent, const std::string &full_path,
                                   const std::string &rel_path)
    : wxDialog(parent, wxID_ANY, "Properties", wxDefaultPosition, wxSize(520, 380),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER) {
    struct stat st{};
    bool has_st = (lstat(full_path.c_str(), &st) == 0);

    std::string name = fs::path(full_path).filename().string();
    if (name.empty()) {
        name = "/";
    }
    SetTitle(wxString("Properties - ") + wxString::FromUTF8(name));

    std::string type_str = "Unknown";
    std::string size_str = "-";
    std::string link_target;
    if (has_st) {
        if (S_ISDIR(st.st_mode)) {
            type_str = "Directory (read-only)";
            std::error_code ec;
            size_t count = 0;
            for (const auto &it : fs::directory_iterator(full_path, ec)) {
                (void)it;
                ++count;
            }
            size_str = std::to_string(count) + (count == 1 ? " item" : " items");
        } else if (S_ISLNK(st.st_mode)) {
            type_str = "Symbolic link";
            char lbuf[4096];
            ssize_t ln = readlink(full_path.c_str(), lbuf, sizeof(lbuf) - 1);
            if (ln >= 0) {
                lbuf[ln] = '\0';
                link_target = lbuf;
            }
            size_str = format_bytes(static_cast<unsigned long long>(st.st_size));
        } else if (S_ISREG(st.st_mode)) {
            type_str = "Regular file (read-only)";
            size_str = format_bytes(static_cast<unsigned long long>(st.st_size)) + " (" +
                       std::to_string(static_cast<unsigned long long>(st.st_size)) + " bytes)";
        }
    }

    std::string owner_str = "-";
    if (has_st) {
        struct passwd *pw = getpwuid(st.st_uid);
        struct group *gr = getgrgid(st.st_gid);
        std::string u = pw ? pw->pw_name : std::to_string(st.st_uid);
        std::string g = gr ? gr->gr_name : std::to_string(st.st_gid);
        owner_str = u + ":" + g + " (" + std::to_string(st.st_uid) + ":" +
                    std::to_string(st.st_gid) + ")";
    }

    auto *root = new wxBoxSizer(wxVERTICAL);
    auto *grid = new wxFlexGridSizer(2, 6, 12);
    grid->AddGrowableCol(1, 1);

    auto add_row = [&](const std::string &label, const std::string &val, bool selectable = false) {
        auto *lbl = new wxStaticText(this, wxID_ANY, wxString::FromUTF8(label + ":"));
        wxFont bf = lbl->GetFont();
        bf.MakeBold();
        lbl->SetFont(bf);
        grid->Add(lbl, 0, wxALIGN_RIGHT | wxALIGN_CENTER_VERTICAL);
        if (selectable) {
            auto *tc = new wxTextCtrl(this, wxID_ANY, wxString::FromUTF8(val), wxDefaultPosition,
                                      wxDefaultSize, wxTE_READONLY | wxBORDER_NONE);
            tc->SetBackgroundColour(GetBackgroundColour());
            grid->Add(tc, 1, wxEXPAND | wxALIGN_CENTER_VERTICAL);
        } else {
            grid->Add(new wxStaticText(this, wxID_ANY, wxString::FromUTF8(val)), 1,
                      wxEXPAND | wxALIGN_CENTER_VERTICAL);
        }
    };

    add_row("Name", name, true);
    add_row("Type", type_str);
    add_row("Image Path", "/" + rel_path, true);
    add_row("Mounted Path", full_path, true);
    add_row("Size", size_str);
    if (!link_target.empty()) {
        add_row("Link Target", link_target, true);
    }
    if (has_st) {
        add_row("Permissions", format_mode(st.st_mode));
        add_row("Owner / Group", owner_str);
        add_row("Modified", format_time(st.st_mtime));
    }

    root->Add(grid, 1, wxEXPAND | wxALL, 14);
    auto *btn_row = new wxBoxSizer(wxHORIZONTAL);
    btn_row->AddStretchSpacer(1);
    auto *close_btn = new wxButton(this, wxID_OK, "Close");
    btn_row->Add(close_btn, 0);
    root->Add(btn_row, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);

    SetSizer(root);
    close_btn->SetDefault();
}

} // namespace dwarfs_gui
